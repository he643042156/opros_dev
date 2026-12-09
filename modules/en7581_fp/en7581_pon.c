// SPDX-License-Identifier: GPL-2.0
/*
 * en7581_pon.c - Phase B PON provider and QDMA1/GDM2 data path.
 *
 * This translation unit implements the PON side of the EN7581 fast-path
 * backend:
 *
 *   - struct en7581_pon_provider_ops (shared contract with airoha-xpon):
 *     configure / replace_flows / configure_epon / xmit_control /
 *     get_datapath_stats / register_controller / unregister_controller,
 *     plus the owns_netdev() pointer-identity check.  Semantics are a
 *     one-to-one copy of the in-tree airoha_eth PON API
 *     (drivers/net/ethernet/airoha/airoha_eth.c:4140-4390), with the
 *     netdev_ops/airoha_gdm_dev triple check replaced by owns_netdev().
 *
 *   - the software flow table (RCU replaced + synchronize_net(), one
 *     VALID|TCONT|GEM|PBIT tag per entry, 32-entry limit, duplicate
 *     VID/P-bit rejection) used by the PON TX movers;
 *
 *   - the PON TX movers on QDMA1: ndo_start_xmit (skb copy) and
 *     ndo_fast_path_xmit (packet_hook fp_buf), tag synthesis matching
 *     airoha_dev_xmit_common(), control-frame descriptors for OMCI and
 *     EPON OAM, ETH_ZLEN padding, CHECKSUM_PARTIAL/TSO descriptor bits,
 *     and per-frame/per-channel accounting;
 *
 *   - the PON RX mover called from en7581_qdma_rx_process() for QDMA1:
 *     control frames are classified exactly like airoha_qdma_is_pon_control()
 *     (OAM descriptor bit or link_ops->match_control()) and copied into a
 *     raw PDU skb for link_ops->rx_control(); data frames are built around
 *     the skb_bin buffer and delivered through eth_type_trans() +
 *     napi_gro_receive(), i.e. the standard netif_receive_skb path that
 *     packet_hook's RX hook and per-device struct fp_dev already cover.
 *
 * Evidence: design §3.2-§3.6; airoha_eth.c cited per block; the PONWRT
 * vendor patches 922 (PON data/control paths), 925 (PPE metadata, not used
 * here - PPE stays disabled) and 608 (PON PCS line modes).
 */
#include <linux/atomic.h>
#include <linux/bitfield.h>
#include <linux/bits.h>
#include <linux/compiler.h>
#include <linux/dma-mapping.h>
#include <linux/etherdevice.h>
#include <linux/if_ether.h>
#include <linux/if_vlan.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/overflow.h>
#include <linux/rcupdate.h>
#include <linux/rtnetlink.h>
#include <linux/skbuff.h>
#include <linux/string.h>
#include <linux/tcp.h>
#include <linux/types.h>
#include <linux/unaligned.h>

#include <linux/airoha-eth.h>

#include "airoha-pon-provider.h"
#include "en7581_dp.h"
#include "en7581_fp.h"
#include "en7581_qdma.h"
#include "en7581_txrx.h"

/*
 * PON flow tag bits.  The in-tree driver keeps these in its private
 * drivers/net/ethernet/airoha/airoha_eth.h:630-634; they are repeated here
 * with the backend prefix so this module never includes a driver-private
 * header.  Values are identical to the vendor/in-tree definitions.
 */
#define EN7581_PON_TAG_GEM_MASK		GENMASK(15, 0)
#define EN7581_PON_TAG_TCONT_MASK	GENMASK(20, 16)
#define EN7581_PON_TAG_PBIT_MASK	GENMASK(28, 21)
#define EN7581_PON_TAG_EPON		BIT(30)
#define EN7581_PON_TAG_VALID		BIT(31)

/* VLAN TPID offset in an Ethernet frame (identical to EN7581_MTK_TPID_OFFSET). */
#define EN7581_PON_TPID_OFFSET		12

/* GDM2 is WAN: its PSE destination is CDM2, the QDMA1 CPU queue. */
#define EN7581_PON_PSE_PORT		EN7581_PSE_PORT_CDM2

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

static struct en7581_fp *en7581_pon_fp(void)
{
	return READ_ONCE(en7581_fp);
}

/* Pointer-identity ownership test (design §3.2.2; replaces airoha_eth's
 * netdev_ops + airoha_gdm_dev + AIROHA_DEV_F_PON triple check). */
bool en7581_pon_owns_netdev(const struct net_device *ndev)
{
	struct en7581_fp *fp = en7581_pon_fp();

	return fp && ndev && ndev == READ_ONCE(fp->pon_dev);
}

static unsigned int en7581_pon_max_len(void)
{
	unsigned int max_len = READ_ONCE(skb_bin_state.max_len);

	return max_len ? max_len : EN7581_SKB_BIN_MIN_PAYLOAD;
}

static unsigned int en7581_pon_data_qid(void)
{
	return raw_smp_processor_id() & (EN7581_ACTIVE_TX_RINGS - 1);
}

static u32 en7581_pon_msg1(u8 nboq)
{
	/* airoha_dev_xmit_common(): METER=0x7f, both accounting groups 0x1f. */
	return FIELD_PREP(QDMA_ETH_TXMSG_NBOQ_MASK, nboq) |
	       FIELD_PREP(QDMA_ETH_TXMSG_FPORT_MASK, EN7581_PON_PSE_PORT) |
	       FIELD_PREP(QDMA_ETH_TXMSG_METER_MASK,
			  EN7581_QDMA_METER_NONE) |
	       FIELD_PREP(QDMA_ETH_TXMSG_ACNT_G0_MASK, 0x1f) |
	       FIELD_PREP(QDMA_ETH_TXMSG_ACNT_G1_MASK, 0x1f);
}

/* ---------------------------------------------------------------- */
/* Flow table (RCU)                                                 */
/* ---------------------------------------------------------------- */

/*
 * en7581_pon_select_flow - airoha_pon_select_flow() equivalent.
 * Called with the frame VLAN/P-bit already decoded; returns 0 when no
 * entry matches.
 */
static u32 en7581_pon_select_flow(struct en7581_fp *fp, u16 vlan_id, u8 pbit)
{
	struct en7581_pon_flow_table *table;
	const struct en7581_pon_flow_entry *fallback = NULL;
	u32 result = 0;
	unsigned int i;

	rcu_read_lock();
	table = rcu_dereference(fp->pon.flow_table);
	if (!table)
		goto out;

	for (i = 0; i < table->count; i++) {
		const struct en7581_pon_flow_entry *entry = &table->entries[i];

		if (!(entry->pbit_mask & BIT(pbit)))
			continue;
		if (entry->vlan_id == vlan_id) {
			result = entry->tag;
			goto out;
		}
		if (entry->vlan_id == AIROHA_PON_VID_ANY && !fallback)
			fallback = entry;
	}

	if (fallback)
		result = fallback->tag;
out:
	rcu_read_unlock();
	return result;
}

/*
 * Replace the table and the EPON tag in one critical section, then drain
 * software readers exactly like airoha_eth_pon_commit_config().  PPE/FOE
 * is disabled in this backend, so there is no FOE removal step (design
 * §3.6; patch 925 is deferred to WP-B10).
 */
static void en7581_pon_commit(struct en7581_fp *fp,
			      struct en7581_pon_flow_table *table, u32 tag)
{
	struct en7581_pon_flow_table *old;

	mutex_lock(&fp->pon.flow_lock);
	old = rcu_replace_pointer(fp->pon.flow_table, table,
				  lockdep_is_held(&fp->pon.flow_lock));
	WRITE_ONCE(fp->pon.qdma_tag, tag);
	mutex_unlock(&fp->pon.flow_lock);

	synchronize_net();
	kfree(old);
}

/* ---------------------------------------------------------------- */
/* VLAN / P-bit decoding (airoha_pon_skb_vlan / airoha_pon_skb_vlan) */
/* ---------------------------------------------------------------- */

static void en7581_pon_buf_vlan(const void *frame, unsigned int len,
				u16 *vlan_id, u8 *pbit)
{
	const u8 *p = frame;
	__be16 proto;
	u16 tci;

	*vlan_id = AIROHA_PON_VID_ANY;
	*pbit = 0;

	if (len < EN7581_PON_TPID_OFFSET + 2)
		return;
	proto = get_unaligned_be16(p + EN7581_PON_TPID_OFFSET);
	if (proto != htons(ETH_P_8021Q) && proto != htons(ETH_P_8021AD))
		return;
	if (len < EN7581_PON_TPID_OFFSET + 4)
		return;

	tci = get_unaligned_be16(p + EN7581_PON_TPID_OFFSET + 2);
	*vlan_id = tci & VLAN_VID_MASK;
	*pbit = (tci & VLAN_PRIO_MASK) >> VLAN_PRIO_SHIFT;
}

static void en7581_pon_skb_vlan(const struct sk_buff *skb, u16 *vlan_id,
				u8 *pbit)
{
	struct vlan_ethhdr vlan_header;
	const struct vlan_ethhdr *header;
	u16 tci;

	*vlan_id = AIROHA_PON_VID_ANY;
	*pbit = 0;
	if (skb_vlan_tag_present(skb)) {
		*vlan_id = skb_vlan_tag_get_id(skb);
		*pbit = skb_vlan_tag_get_prio(skb);
		return;
	}

	header = skb_header_pointer(skb, 0, sizeof(vlan_header), &vlan_header);
	if (!header || !eth_type_vlan(header->h_vlan_proto))
		return;

	tci = ntohs(header->h_vlan_TCI);
	*vlan_id = tci & VLAN_VID_MASK;
	*pbit = (tci & VLAN_PRIO_MASK) >> VLAN_PRIO_SHIFT;
}

/* ---------------------------------------------------------------- */
/* TX enqueue                                                       */
/* ---------------------------------------------------------------- */

/*
 * en7581_pon_enqueue - build one QDMA1 TX descriptor and ring the doorbell.
 *
 * @owner is the netdev whose queue owns the frame (eth5 for data,
 * omci0/oam0 for control).  @base is the exact skb_bin allocation base;
 * the buffer is consumed on every path.  @msg0/@msg1 are the already
 * composed PON descriptor words.  Port bookkeeping uses the
 * "unaccounted" marker so the shared completion walker never calls
 * switch_tx() for PON frames.
 */
static int en7581_pon_enqueue(struct en7581_fp *fp, struct net_device *owner,
			      void *addr, unsigned int len, void *base,
			      u32 msg0, u32 msg1, unsigned int qid,
			      bool control)
{
	struct en7581_pon_stats *st;
	struct en7581_qdma *q;
	struct en7581_tx_ring *tx;
	struct en7581_tx_buf *b;
	struct en7581_qdma_desc *desc;
	unsigned int max_len, idx, channel;
	struct device *dma_dev;
	dma_addr_t dma;

	if (!fp || !owner || !addr || !base || !len || len > 0xffff)
		goto drop_nofp;

	st = &fp->pon.stats;
	max_len = en7581_pon_max_len();
	if (len > max_len)
		goto drop;

	q = &fp->qdma[EN7581_QDMA1];
	if (!q->fp)
		goto drop;
	tx = &q->tx[qid];
	if (!tx->ndesc)
		goto drop;

	spin_lock_bh(&tx->lock);
	if (en7581_tx_ring_free(tx) == 0) {
		spin_unlock_bh(&tx->lock);
		atomic64_inc(&st->tx_busy);
		goto drop;
	}

	idx = tx->head;
	desc = &tx->desc[idx];

	dma_dev = fp->dev;
	dma = dma_map_single(dma_dev, addr, len, DMA_TO_DEVICE);
	if (dma_mapping_error(dma_dev, dma) || upper_32_bits(dma)) {
		spin_unlock_bh(&tx->lock);
		goto drop;
	}

	b = &tx->bufs[idx];
	memset(b, 0, sizeof(*b));
	b->base = base;
	b->dma = dma;
	b->len = (u16)len;
	b->port = EN7581_TX_PORT_UNACCOUNTED;
	b->tpid = 0;
	b->pon = true;

	WRITE_ONCE(desc->tcp_ts_reply, 0);
	WRITE_ONCE(desc->addr, cpu_to_le32(lower_32_bits(dma)));
	WRITE_ONCE(desc->data,
		   cpu_to_le32(FIELD_PREP(QDMA_DESC_NEXT_ID_MASK,
					  (idx + 1) & (tx->ndesc - 1))));
	WRITE_ONCE(desc->msg0, cpu_to_le32(msg0));
	WRITE_ONCE(desc->msg1, cpu_to_le32(msg1));
	WRITE_ONCE(desc->msg2, cpu_to_le32(0xffff));
	WRITE_ONCE(desc->msg3, 0);
	WRITE_ONCE(desc->ctrl,
		   cpu_to_le32(FIELD_PREP(QDMA_DESC_LEN_MASK, len)));

	tx->head = (idx + 1) & (tx->ndesc - 1);
	tx->queued++;

	en7581_qdma_tx_kick(q, qid);
	spin_unlock_bh(&tx->lock);

	WRITE_ONCE(st->last_tx_msg0, msg0);
	WRITE_ONCE(st->last_tx_msg1, msg1);
	atomic64_inc(&st->tx_packets_submitted);
	atomic64_add(len, &st->tx_bytes_submitted);
	channel = FIELD_GET(QDMA_ETH_TXMSG_CHAN_MASK, msg0);
	if (channel < AIROHA_PON_MAX_QDMA_CHANNELS)
		atomic64_inc(&st->tx_channel_packets[channel]);
	dev_sw_netstats_tx_add(owner, 1, len);
	(void)control;
	return 1;

drop:
	if (base)
		skb_bin_free_buffer(base);
	atomic64_inc(&st->tx_dropped);
	return -ENOSPC;

drop_nofp:
	if (base)
		skb_bin_free_buffer(base);
	return -ENODEV;
}

/* ---------------------------------------------------------------- */
/* TX: packet_hook fast path (fp_buf)                               */
/* ---------------------------------------------------------------- */

int en7581_pon_xmit_fast(struct net_device *dev, struct fp_buf *fpb)
{
	struct en7581_fp *fp = en7581_pon_fp();
	struct en7581_pon_stats *st;
	unsigned int len, qid;
	u32 tag, msg0, msg1;
	u16 vlan_id;
	u8 pbit, channel;
	void *base, *addr;

	if (!fpb || !(fpb->buf & FP_BUF_ADDR_MASK))
		return -EINVAL;

	base = en7581_fp_buf_base(fpb);
	if (unlikely(!fp)) {
		skb_bin_free_buffer(base);
		return -ENODEV;
	}
	st = &fp->pon.stats;

	if (!en7581_pon_owns_netdev(dev)) {
		skb_bin_free_buffer(base);
		atomic64_inc(&st->tx_dropped);
		return -EINVAL;
	}

	addr = fp_buf_addr(fpb);
	len = fp_buf_len(fpb);
	if (len < ETH_HLEN || len > 0xffff) {
		skb_bin_free_buffer(base);
		atomic64_inc(&st->tx_dropped);
		return -ENOSPC;
	}

	en7581_pon_buf_vlan(addr, len, &vlan_id, &pbit);

	tag = READ_ONCE(fp->pon.qdma_tag);
	if (!(tag & EN7581_PON_TAG_EPON))
		tag = en7581_pon_select_flow(fp, vlan_id, pbit);
	if (!(tag & EN7581_PON_TAG_VALID)) {
		atomic64_inc(&st->tx_no_mapping);
		skb_bin_free_buffer(base);
		atomic64_inc(&st->tx_dropped);
		return -ENOSPC;
	}

	channel = FIELD_GET(EN7581_PON_TAG_TCONT_MASK, tag);
	if (channel >= AIROHA_PON_MAX_QDMA_CHANNELS) {
		skb_bin_free_buffer(base);
		atomic64_inc(&st->tx_dropped);
		return -ENOSPC;
	}

	if (len < ETH_ZLEN) {
		memset((u8 *)addr + len, 0, ETH_ZLEN - len);
		len = ETH_ZLEN;
	}

	qid = en7581_pon_data_qid();
	msg0 = FIELD_PREP(QDMA_ETH_TXMSG_CHAN_MASK, channel) |
	       FIELD_PREP(QDMA_ETH_TXMSG_QUEUE_MASK,
			  qid % EN7581_NUM_QOS_QUEUES);
	if (!(tag & EN7581_PON_TAG_EPON))
		msg0 |= FIELD_PREP(QDMA_ETH_TXMSG_SP_TAG_MASK,
				   FIELD_GET(EN7581_PON_TAG_GEM_MASK, tag));
	msg1 = en7581_pon_msg1(channel);

	return en7581_pon_enqueue(fp, dev, addr, len, base, msg0, msg1, qid,
				  false);
}

/* ---------------------------------------------------------------- */
/* TX: slow skb path (ndo_start_xmit)                               */
/* ---------------------------------------------------------------- */

int en7581_pon_start_xmit(struct net_device *dev, struct sk_buff *skb)
{
	struct en7581_fp *fp = en7581_pon_fp();
	struct en7581_pon_stats *st;
	unsigned int len, qid, th_off;
	u32 tag, msg0, msg1;
	u16 vlan_id;
	u8 pbit, channel;
	void *base;

	if (!skb)
		return -EINVAL;
	if (!fp || !en7581_pon_owns_netdev(dev))
		goto drop_skb;
	st = &fp->pon.stats;

	len = skb->len;
	if (len < ETH_HLEN || len > 0xffff || len > en7581_pon_max_len())
		goto drop;

	en7581_pon_skb_vlan(skb, &vlan_id, &pbit);
	tag = READ_ONCE(fp->pon.qdma_tag);
	if (!(tag & EN7581_PON_TAG_EPON))
		tag = en7581_pon_select_flow(fp, vlan_id, pbit);
	if (!(tag & EN7581_PON_TAG_VALID)) {
		atomic64_inc(&st->tx_no_mapping);
		goto drop;
	}

	channel = FIELD_GET(EN7581_PON_TAG_TCONT_MASK, tag);
	if (channel >= AIROHA_PON_MAX_QDMA_CHANNELS)
		goto drop;

	base = skb_bin_alloc_buffer(GFP_ATOMIC | __GFP_NOWARN);
	if (!base)
		goto drop;
	if (skb_copy_bits(skb, 0, (u8 *)base + EN7581_RX_DATA_OFFSET, len) < 0) {
		skb_bin_free_buffer(base);
		goto drop;
	}

	/*
	 * Descriptor offload bits match airoha_dev_xmit_common().  The PON
	 * netdev does not advertise TSO/checksum features, so these paths
	 * only trigger if a stacked device forwards such an skb; keep the
	 * encoding faithful for that case.
	 */
	qid = en7581_pon_data_qid();
	msg0 = FIELD_PREP(QDMA_ETH_TXMSG_CHAN_MASK, channel) |
	       FIELD_PREP(QDMA_ETH_TXMSG_QUEUE_MASK,
			  qid % EN7581_NUM_QOS_QUEUES);
	if (!(tag & EN7581_PON_TAG_EPON))
		msg0 |= FIELD_PREP(QDMA_ETH_TXMSG_SP_TAG_MASK,
				   FIELD_GET(EN7581_PON_TAG_GEM_MASK, tag));

	if (skb->ip_summed == CHECKSUM_PARTIAL)
		msg0 |= FIELD_PREP(QDMA_ETH_TXMSG_TCO_MASK, 1) |
			FIELD_PREP(QDMA_ETH_TXMSG_UCO_MASK, 1) |
			FIELD_PREP(QDMA_ETH_TXMSG_ICO_MASK, 1);

	if (skb_is_gso(skb) &&
	    (skb_shinfo(skb)->gso_type & (SKB_GSO_TCPV4 | SKB_GSO_TCPV6))) {
		th_off = skb_transport_offset(skb);
		if (th_off + sizeof(struct tcphdr) <= len) {
			__be16 gso = cpu_to_be16(skb_shinfo(skb)->gso_size);

			memcpy((u8 *)base + EN7581_RX_DATA_OFFSET + th_off +
			       offsetof(struct tcphdr, check), &gso,
			       sizeof(gso));
			msg0 |= FIELD_PREP(QDMA_ETH_TXMSG_TSO_MASK, 1);
		}
	}

	msg1 = en7581_pon_msg1(channel);

	if (len < ETH_ZLEN) {
		memset((u8 *)base + EN7581_RX_DATA_OFFSET + len, 0,
		       ETH_ZLEN - len);
		len = ETH_ZLEN;
	}

	dev_kfree_skb_any(skb);
	return en7581_pon_enqueue(fp, dev,
				  (u8 *)base + EN7581_RX_DATA_OFFSET, len,
				  base, msg0, msg1, qid, false);

drop:
	atomic64_inc(&st->tx_dropped);
drop_skb:
	if (skb) {
		dev->stats.tx_dropped++;
		dev_kfree_skb_any(skb);
	}
	return -ENOSPC;
}

/* ---------------------------------------------------------------- */
/* TX: control frames (OMCI / EPON OAM)                             */
/* ---------------------------------------------------------------- */

static int en7581_pon_xmit_control(struct net_device *pon_ndev,
				   struct net_device *ctrl_ndev,
				   struct sk_buff *skb,
				   const struct airoha_pon_ctrl_tx_info *info)
{
	struct en7581_fp *fp = en7581_pon_fp();
	const struct airoha_pon_link_ops *ops;
	struct en7581_pon_stats *st = fp ? &fp->pon.stats : NULL;
	unsigned int len, qid = 0;
	u32 msg0;
	u8 nboq;
	void *base;

	if (!fp || !en7581_pon_owns_netdev(pon_ndev) || !ctrl_ndev ||
	    !skb || !info)
		goto drop;

	if (!netif_running(pon_ndev))
		goto drop;

	rcu_read_lock();
	ops = READ_ONCE(fp->pon.link_ops);
	rcu_read_unlock();
	if (!ops)
		goto drop;

	if (info->type != AIROHA_PON_CTRL_OMCI &&
	    info->type != AIROHA_PON_CTRL_EPON_OAM)
		goto drop;
	if (info->channel >= AIROHA_PON_MAX_QDMA_CHANNELS ||
	    info->key_index >= 2)
		goto drop;
	if (info->type == AIROHA_PON_CTRL_OMCI && info->channel)
		goto drop;

	len = skb->len;
	if (!len || len > 0xffff || len > en7581_pon_max_len())
		goto drop;

	base = skb_bin_alloc_buffer(GFP_ATOMIC | __GFP_NOWARN);
	if (!base)
		goto drop;
	if (skb_copy_bits(skb, 0, (u8 *)base + EN7581_RX_DATA_OFFSET,
			  len) < 0) {
		skb_bin_free_buffer(base);
		goto drop;
	}

	msg0 = FIELD_PREP(QDMA_ETH_TXMSG_QUEUE_MASK,
			  qid % EN7581_NUM_QOS_QUEUES) |
	       QDMA_ETH_TXMSG_OAM_MASK;
	if (info->type == AIROHA_PON_CTRL_OMCI) {
		/* OMCI: OMCC ID in SP_TAG, OIK group in MIC_IDX, NBOQ=0. */
		msg0 |= FIELD_PREP(QDMA_ETH_TXMSG_SP_TAG_MASK, info->id) |
			FIELD_PREP(QDMA_ETH_TXMSG_MIC_IDX_MASK,
				   info->key_index);
		nboq = 0;
	} else {
		/* EPON OAM: LLID table index in CHAN and NBOQ. */
		msg0 |= FIELD_PREP(QDMA_ETH_TXMSG_CHAN_MASK,
				   info->channel);
		nboq = info->channel;
	}

	dev_kfree_skb_any(skb);
	en7581_pon_enqueue(fp, ctrl_ndev,
			   (u8 *)base + EN7581_RX_DATA_OFFSET, len, base,
			   msg0, en7581_pon_msg1(nboq) |
			   QDMA_ETH_TXMSG_NO_DROP, qid, true);
	/* airoha_eth_pon_xmit_control() always returns NETDEV_TX_OK. */
	return 0;

drop:
	if (st)
		atomic64_inc(&st->tx_dropped);
	if (skb)
		dev_kfree_skb_any(skb);
	if (ctrl_ndev)
		ctrl_ndev->stats.tx_dropped++;
	return 0;
}

/* ---------------------------------------------------------------- */
/* RX mover (called by en7581_qdma_rx_process for QDMA1)            */
/* ---------------------------------------------------------------- */

static void en7581_pon_rx_drop(struct en7581_pon_stats *st)
{
	atomic64_inc(&st->rx_descriptors_dropped);
}

void en7581_pon_rx_desc(struct en7581_fp *fp, struct en7581_qdma *q,
			unsigned int qid, void *base, unsigned int len,
			u32 ctrl, u32 msg0, u32 msg1)
{
	const struct airoha_pon_link_ops *ops;
	struct airoha_pon_ctrl_rx_info info;
	struct net_device *dev;
	struct sk_buff *skb;
	unsigned int sport, channel, cap;
	void *priv;
	bool control;

	if (unlikely(!fp || !q || !base)) {
		if (base)
			skb_bin_free_buffer(base);
		return;
	}

	WRITE_ONCE(fp->pon.stats.last_rx_msg0, msg0);
	WRITE_ONCE(fp->pon.stats.last_rx_msg1, msg1);

	dev = READ_ONCE(fp->pon_dev);
	if (!dev) {
		skb_bin_free_buffer(base);
		en7581_pon_rx_drop(&fp->pon.stats);
		return;
	}

	/*
	 * QDMA1 serves GDM2 only.  airoha_qdma_get_gdm_dev() maps source
	 * ports 0x02..0x04 to GDM2; anything else on this engine is a
	 * descriptor we cannot attribute and must be dropped honestly.
	 */
	sport = FIELD_GET(QDMA_ETH_RXMSG_SPORT_MASK, msg1);
	if (sport < EN7581_SPORT_GDM2_MIN || sport > EN7581_SPORT_GDM2_MAX) {
		skb_bin_free_buffer(base);
		en7581_pon_rx_drop(&fp->pon.stats);
		return;
	}

	if (ctrl & (QDMA_DESC_DROP_MASK | QDMA_DESC_MORE_MASK)) {
		skb_bin_free_buffer(base);
		en7581_pon_rx_drop(&fp->pon.stats);
		return;
	}

	cap = (unsigned int)ksize(base);
	if (cap <= EN7581_RX_DATA_OFFSET) {
		skb_bin_free_buffer(base);
		en7581_pon_rx_drop(&fp->pon.stats);
		return;
	}
	cap -= EN7581_RX_DATA_OFFSET;
	if (!len || len > cap) {
		skb_bin_free_buffer(base);
		en7581_pon_rx_drop(&fp->pon.stats);
		return;
	}

	channel = FIELD_GET(QDMA_ETH_RXMSG_CHANNEL_MASK, msg0);
	if (channel >= AIROHA_PON_MAX_QDMA_CHANNELS)
		channel = 0;

	/* Error bits are counted, not dropped: AN7581 marks valid 44/48-byte
	 * OMCI PDUs as Ethernet runts (airoha_qdma_rx_process PON branch). */
	if (msg0 & QDMA_ETH_RXMSG_CRC_ERR_MASK)
		atomic64_inc(&fp->pon.stats.rx_crc_errors);
	if (msg0 & QDMA_ETH_RXMSG_RUNT_MASK)
		atomic64_inc(&fp->pon.stats.rx_runt_frames);
	if (msg0 & QDMA_ETH_RXMSG_LONG_MASK)
		atomic64_inc(&fp->pon.stats.rx_long_frames);

	info.id = FIELD_GET(QDMA_ETH_RXMSG_GEM_MASK, msg0);
	info.channel = (u8)channel;
	info.oam = !!(msg0 & QDMA_ETH_RXMSG_OAM_MASK);
	info.no_mic = !!(msg0 & QDMA_ETH_RXMSG_NO_MIC_MASK);

	control = info.oam;
	if (!control) {
		/* ITU-T path also matches the active OMCC ID (protocol fallback). */
		rcu_read_lock();
		ops = READ_ONCE(fp->pon.link_ops);
		priv = READ_ONCE(fp->pon.link_priv);
		if (ops && ops->match_control && priv)
			control = ops->match_control(priv, &info);
		rcu_read_unlock();
	}

	if (control) {
		atomic64_inc(&fp->pon.stats.rx_control_packets);
		atomic64_inc(&fp->pon.stats.rx_channel_packets[channel]);
		if (!info.oam)
			atomic64_inc(&fp->pon.stats.rx_control_fallback);

		/* Raw OMCI/OAM PDU: no synthetic Ethernet header. */
		skb = napi_alloc_skb(&q->rx[qid].napi, len + NET_SKB_PAD);
		if (!skb) {
			skb_bin_free_buffer(base);
			en7581_pon_rx_drop(&fp->pon.stats);
			return;
		}
		skb_reserve(skb, NET_SKB_PAD);
		memcpy(skb_put(skb, len),
		       (u8 *)base + EN7581_RX_DATA_OFFSET, len);
		skb->dev = dev;
		skb->ip_summed = CHECKSUM_UNNECESSARY;
		skb->protocol = 0;
		skb_record_rx_queue(skb, qid);

		rcu_read_lock();
		ops = READ_ONCE(fp->pon.link_ops);
		priv = READ_ONCE(fp->pon.link_priv);
		if (ops && ops->rx_control && priv)
			ops->rx_control(priv, skb, &info);
		else
			dev_kfree_skb(skb);
		rcu_read_unlock();

		skb_bin_free_buffer(base);
		return;
	}

	/*
	 * Data frame: build the skb around the skb_bin allocation.  The bin
	 * reserves 0x180 bytes beyond max_len, split into the 0x40 headroom
	 * and the skb_shared_info tail, so build_skb(ksize) always has room.
	 */
	skb = napi_build_skb(base, cap + EN7581_RX_DATA_OFFSET);
	if (!skb) {
		skb_bin_free_buffer(base);
		en7581_pon_rx_drop(&fp->pon.stats);
		return;
	}
	skb_reserve(skb, EN7581_RX_DATA_OFFSET);
	skb_put(skb, len);
	skb->dev = dev;
	skb->ip_summed = CHECKSUM_UNNECESSARY;
	skb_record_rx_queue(skb, qid);
	skb->protocol = eth_type_trans(skb, dev);

	atomic64_inc(&fp->pon.stats.rx_data_packets);
	atomic64_inc(&fp->pon.stats.rx_packets_delivered);
	atomic64_inc(&fp->pon.stats.rx_channel_packets[channel]);
	dev_sw_netstats_rx_add(dev, len);
	napi_gro_receive(&q->rx[qid].napi, skb);
}

/* ---------------------------------------------------------------- */
/* Provider ops                                                     */
/* ---------------------------------------------------------------- */

static bool en7581_pon_op_owns_netdev(const struct net_device *ndev)
{
	return en7581_pon_owns_netdev(ndev);
}

static int en7581_pon_op_configure(struct net_device *ndev, u8 tcont,
				   u16 gem_id, bool valid)
{
	struct airoha_pon_flow_config flow = {
		.tcont = tcont,
		.gem_id = gem_id,
		.vlan_id = AIROHA_PON_VID_ANY,
		.pbit_mask = 0xff,
	};
	struct en7581_fp *fp = en7581_pon_fp();
	struct en7581_pon_flow_table *table = NULL;

	if (!fp || !en7581_pon_owns_netdev(ndev))
		return -EINVAL;
	if (valid) {
		if (tcont >= AIROHA_PON_MAX_QDMA_CHANNELS)
			return -EINVAL;
		table = kzalloc(struct_size(table, entries, 1), GFP_KERNEL);
		if (!table)
			return -ENOMEM;
		table->count = 1;
		table->entries[0].vlan_id = flow.vlan_id;
		table->entries[0].pbit_mask = flow.pbit_mask;
		table->entries[0].tag = EN7581_PON_TAG_VALID |
			FIELD_PREP(EN7581_PON_TAG_TCONT_MASK, flow.tcont) |
			FIELD_PREP(EN7581_PON_TAG_GEM_MASK, flow.gem_id) |
			FIELD_PREP(EN7581_PON_TAG_PBIT_MASK, flow.pbit_mask);
	}

	en7581_pon_commit(fp, table, 0);
	return 0;
}

static int en7581_pon_op_replace_flows(struct net_device *ndev,
				       const struct airoha_pon_flow_config *flows,
				       unsigned int count)
{
	struct en7581_fp *fp = en7581_pon_fp();
	struct en7581_pon_flow_table *table = NULL;
	unsigned int i, j;

	if (!fp || !en7581_pon_owns_netdev(ndev))
		return -EINVAL;
	if (count > EN7581_PON_MAX_FLOWS || (count && !flows))
		return -EINVAL;

	if (count) {
		table = kzalloc(struct_size(table, entries, count), GFP_KERNEL);
		if (!table)
			return -ENOMEM;
		table->count = count;

		for (i = 0; i < count; i++) {
			if (flows[i].tcont >= AIROHA_PON_MAX_QDMA_CHANNELS ||
			    (flows[i].vlan_id > 4094 &&
			     flows[i].vlan_id != AIROHA_PON_VID_ANY) ||
			    !flows[i].pbit_mask) {
				kfree(table);
				return -EINVAL;
			}
			/* Duplicate VID + P-bit keys conflict (§3.2.2). */
			for (j = 0; j < i; j++) {
				if (flows[i].vlan_id == flows[j].vlan_id &&
				    (flows[i].pbit_mask & flows[j].pbit_mask)) {
					kfree(table);
					return -EINVAL;
				}
			}
			table->entries[i].vlan_id = flows[i].vlan_id;
			table->entries[i].pbit_mask = flows[i].pbit_mask;
			table->entries[i].tag = EN7581_PON_TAG_VALID |
				FIELD_PREP(EN7581_PON_TAG_TCONT_MASK,
					   flows[i].tcont) |
				FIELD_PREP(EN7581_PON_TAG_GEM_MASK,
					   flows[i].gem_id) |
				FIELD_PREP(EN7581_PON_TAG_PBIT_MASK,
					   flows[i].pbit_mask);
		}
	}

	en7581_pon_commit(fp, table, 0);
	return 0;
}

static int en7581_pon_op_configure_epon(struct net_device *ndev, u8 channel,
					bool valid)
{
	struct en7581_fp *fp = en7581_pon_fp();
	u32 tag = 0;

	if (!fp || !en7581_pon_owns_netdev(ndev))
		return -EINVAL;
	if (valid && channel >= AIROHA_PON_MAX_QDMA_CHANNELS)
		return -ERANGE;
	if (valid)
		tag = EN7581_PON_TAG_VALID | EN7581_PON_TAG_EPON |
		      FIELD_PREP(EN7581_PON_TAG_TCONT_MASK, channel);

	en7581_pon_commit(fp, NULL, tag);
	return 0;
}

static int en7581_pon_op_get_datapath_stats(struct net_device *ndev,
					    struct airoha_pon_datapath_stats *stats)
{
	struct en7581_fp *fp = en7581_pon_fp();
	struct en7581_pon_stats *st;
	unsigned int i;

	if (!fp || !stats || !en7581_pon_owns_netdev(ndev))
		return -EINVAL;

	st = &fp->pon.stats;
	memset(stats, 0, sizeof(*stats));

	stats->tx_packets_submitted = atomic64_read(&st->tx_packets_submitted);
	stats->tx_bytes_submitted = atomic64_read(&st->tx_bytes_submitted);
	stats->tx_packets_completed = atomic64_read(&st->tx_packets_completed);
	stats->tx_bytes_completed = atomic64_read(&st->tx_bytes_completed);
	stats->tx_packets_hw_dropped =
		atomic64_read(&st->tx_packets_hw_dropped);
	stats->tx_busy = atomic64_read(&st->tx_busy);
	stats->tx_dropped = atomic64_read(&st->tx_dropped);
	stats->tx_no_mapping = atomic64_read(&st->tx_no_mapping);
	stats->rx_data_packets = atomic64_read(&st->rx_data_packets);
	stats->rx_control_packets = atomic64_read(&st->rx_control_packets);
	stats->rx_control_fallback =
		atomic64_read(&st->rx_control_fallback);
	stats->rx_packets_delivered =
		atomic64_read(&st->rx_packets_delivered);
	stats->rx_descriptors_dropped =
		atomic64_read(&st->rx_descriptors_dropped);
	stats->rx_crc_errors = atomic64_read(&st->rx_crc_errors);
	stats->rx_runt_frames = atomic64_read(&st->rx_runt_frames);
	stats->rx_long_frames = atomic64_read(&st->rx_long_frames);

	for (i = 0; i < AIROHA_PON_MAX_QDMA_CHANNELS; i++) {
		stats->tx_channel_packets[i] =
			atomic64_read(&st->tx_channel_packets[i]);
		stats->rx_channel_packets[i] =
			atomic64_read(&st->rx_channel_packets[i]);
	}

	stats->last_tx_msg0 = READ_ONCE(st->last_tx_msg0);
	stats->last_tx_msg1 = READ_ONCE(st->last_tx_msg1);
	stats->last_rx_msg0 = READ_ONCE(st->last_rx_msg0);
	stats->last_rx_msg1 = READ_ONCE(st->last_rx_msg1);
	return 0;
}

static int en7581_pon_op_register_controller(
	struct net_device *ndev, const struct airoha_pon_link_ops *ops,
	void *priv)
{
	struct en7581_fp *fp = en7581_pon_fp();
	int ret = 0;

	if (!fp || !en7581_pon_owns_netdev(ndev) || !ops || !ops->start ||
	    !ops->stop || !priv)
		return -EINVAL;

	/* RTNL serialises controller registration and interface state. */
	rtnl_lock();
	if (netif_running(ndev))
		ret = -EBUSY;
	else if (READ_ONCE(fp->pon.link_ops))
		ret = -EEXIST;
	else {
		/* Publish the private context before the ops pointer. */
		WRITE_ONCE(fp->pon.link_priv, priv);
		WRITE_ONCE(fp->pon.link_ops, ops);
	}
	rtnl_unlock();

	return ret;
}

static void en7581_pon_op_unregister_controller(struct net_device *ndev,
						void *priv)
{
	struct en7581_fp *fp = en7581_pon_fp();

	if (!fp || !en7581_pon_owns_netdev(ndev))
		return;

	rtnl_lock();
	if (READ_ONCE(fp->pon.link_priv) == priv) {
		/* dev_close() completes ndo_stop before the pointers clear. */
		if (netif_running(ndev))
			dev_close(ndev);
		WRITE_ONCE(fp->pon.link_ops, NULL);
		synchronize_net();
		WRITE_ONCE(fp->pon.link_priv, NULL);
	}
	rtnl_unlock();
}

static const struct en7581_pon_provider_ops en7581_pon_ops = {
	.name			= "en7581_fp",
	.owns_netdev		= en7581_pon_op_owns_netdev,
	.configure		= en7581_pon_op_configure,
	.replace_flows		= en7581_pon_op_replace_flows,
	.configure_epon		= en7581_pon_op_configure_epon,
	.xmit_control		= en7581_pon_xmit_control,
	.get_datapath_stats	= en7581_pon_op_get_datapath_stats,
	.register_controller	= en7581_pon_op_register_controller,
	.unregister_controller	= en7581_pon_op_unregister_controller,
};

const struct en7581_pon_provider_ops *en7581_pon_provider_get(void)
{
	struct en7581_fp *fp = en7581_pon_fp();

	if (!fp || !smp_load_acquire(&fp->pon.ready))
		return NULL;
	if (!test_bit(EN7581_STATE_PON_QDMA, &fp->state))
		return NULL;
	return &en7581_pon_ops;
}
EXPORT_SYMBOL_GPL(en7581_pon_provider_get);

/* ---------------------------------------------------------------- */
/* Lifecycle                                                        */
/* ---------------------------------------------------------------- */

int en7581_pon_init(struct en7581_fp *fp)
{
	if (!fp)
		return -EINVAL;

	mutex_init(&fp->pon.flow_lock);
	RCU_INIT_POINTER(fp->pon.flow_table, NULL);
	WRITE_ONCE(fp->pon.qdma_tag, 0);
	WRITE_ONCE(fp->pon.link_ops, NULL);
	WRITE_ONCE(fp->pon.link_priv, NULL);
	smp_store_release(&fp->pon.ready, false);
	return 0;
}

void en7581_pon_cleanup(struct en7581_fp *fp)
{
	struct en7581_pon_flow_table *table;

	if (!fp)
		return;

	smp_store_release(&fp->pon.ready, false);
	synchronize_net();
	table = rcu_dereference_protected(fp->pon.flow_table, 1);
	RCU_INIT_POINTER(fp->pon.flow_table, NULL);
	kfree(table);
	WRITE_ONCE(fp->pon.qdma_tag, 0);
	WRITE_ONCE(fp->pon.link_ops, NULL);
	WRITE_ONCE(fp->pon.link_priv, NULL);
}

/*
 * en7581_pon_open - eth5 ndo_open body: start QDMA1/NAPI first, then hand
 * line ownership to the registered controller (design §3.3.4).  Carrier
 * and TX queues stay down until airoha-xpon reports O5 / LLID readiness
 * through netif_carrier_on + netif_tx_wake_all_queues.
 */
int en7581_pon_open(struct en7581_fp *fp)
{
	const struct airoha_pon_link_ops *ops;
	struct net_device *dev;
	void *priv;
	int ret;

	if (!fp)
		return -EINVAL;
	dev = fp->pon_dev;
	if (!dev)
		return -ENODEV;

	netif_carrier_off(dev);
	netif_tx_disable(dev);

	skb_bin_request(dev->name, (int)dev->l2mtu + EN7581_SKB_BIN_HEADROOM);
	en7581_dp_program_gdm(fp, EN7581_GDM2_IDX, dev->l2mtu);
	/* airoha_dev_open(): port id <= 2 clears the special-tag enable. */
	en7581_fe_rmw(fp, REG_GDM_INGRESS_CFG(EN7581_GDM2_IDX),
		      GDM_STAG_EN_MASK, 0);

	ret = en7581_qdma_start_one(fp, EN7581_QDMA1);
	if (ret)
		return ret;

	/*
	 * ndo_open runs under RTNL, which also serialises controller
	 * registration; the callback may sleep (mutexes/workqueues), so it
	 * must not run under rcu_read_lock.
	 */
	ops = READ_ONCE(fp->pon.link_ops);
	priv = READ_ONCE(fp->pon.link_priv);
	if (ops && ops->start)
		ret = ops->start(priv);
	else
		ret = -ENODEV;

	if (ret) {
		en7581_qdma_stop_one(fp, EN7581_QDMA1);
		return ret;
	}

	return 0;
}

void en7581_pon_stop(struct en7581_fp *fp)
{
	const struct airoha_pon_link_ops *ops;
	struct net_device *dev;
	void *priv;

	if (!fp)
		return;
	dev = fp->pon_dev;

	if (dev) {
		netif_tx_disable(dev);
		netif_carrier_off(dev);
	}

	/*
	 * Stop the controller before tearing down the shared QDMA (§3.3.4).
	 * ndo_stop runs under RTNL and the callback sleeps, so no RCU read
	 * section here; unregister_controller() uses synchronize_net() for
	 * the NAPI-side readers.
	 */
	ops = READ_ONCE(fp->pon.link_ops);
	priv = READ_ONCE(fp->pon.link_priv);
	if (ops && ops->stop)
		ops->stop(priv);

	en7581_qdma_stop_one(fp, EN7581_QDMA1);
}
