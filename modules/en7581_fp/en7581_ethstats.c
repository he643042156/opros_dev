// SPDX-License-Identifier: GPL-2.0
/*
 * en7581_ethstats.c - RouterOS ethernet statistics for the EN7581 GDM
 * netdevs (eth0 = GDM1, eth1 = GDM4, eth5 = GDM2/PON).
 *
 * REA derivation (official RouterOS 7.26beta7 ARM32 `net`, sha256
 * fc7ab1e5a2ac23ad363a9239bd15ca71440932f12adda264653d894be9029c95):
 *
 *   FUN_00036814 @0x36814  issues ETHTOOL_GSSET_INFO (cmd 0x37, sset_mask
 *                          bit 1 = ETH_SS_STATS) on the interface name and
 *                          then ETHTOOL_GSTATS (cmd 0x1d).  It accepts the
 *                          reply only when the driver's statistic count
 *                          equals block_bytes / 8.
 *   FUN_00036914 @0x36914  walks the 0x3f0-byte block returned for one
 *                          stat group: flags[0] at +0x00, flags[1] at
 *                          +0x08, value[i] at +0x10 + i*8 for i = 0..123.
 *                          For every valid bit i it inserts the 64-bit
 *                          value under message id (0x44c + i), which is
 *                          exactly the Q44c..Q4c7 family in the v18 JG
 *                          (Q45c = Rx Bytes = index 16, Q469 = Tx Bytes =
 *                          index 29, Q478 = Rx Packets = index 44,
 *                          Q480 = Tx Packets = index 52).
 *
 * The frozen switch.ko port netdevs answer that ABI with
 * switch_port_get_sset_count() = 0x7e (126 u64: 2 flag words + 124
 * values) and switch_port_get_ethtool_stats() =
 * struct en7581_gsw_stat_block { u64 flags[2]; u64 value[124]; }.
 * lan2/lan3/lan4 already show statistics because they implement it; the
 * GDM netdevs did not, which is why ether2/ether3/pon1 were blank.
 *
 * This file makes the three backend GDM netdevs answer the same ABI,
 * filling the 124-slot table from the FE GDM MIB (en7581_regs.h).  The
 * slot numbering is the frozen switch.ko table (switch_port.c
 * switch_stat_names[]); the register choice follows the upstream
 * airoha_eth GDM MIB mapping (airoha_update_hw_stats).  Slots with no
 * GDM counterpart stay invalid (their flags bit is clear) and are
 * therefore omitted by net, exactly like an absent hardware counter.
 *
 * There is NO raw 0x89f8/0x89f9 per-port MIB read in the official net:
 * those ioctls carry switch configuration only (LEARN: the previous
 * campaign's "net computes a MIB address from the port id" hypothesis is
 * disproved; see the S-11 report).
 */
#include <linux/ethtool.h>
#include <linux/kernel.h>
#include <linux/netdevice.h>
#include <linux/string.h>
#include <linux/types.h>

#include "en7581_dp.h"
#include "en7581_fp.h"

/*
 * RouterOS statistic block contract.  0x7e u64 values per interface:
 * two validity words followed by the 124 named counters of switch.ko's
 * table.  0x3f0 == 0x7e * 8 is the size net compares against the
 * GSSET_INFO count.  Do not change either number.
 */
#define EN7581_ETHSTATS_NUM	0x7e
#define GDM_STAT_NAMES_NUM	124

struct en7581_gdm_stat_block {
	u64	flags[2];
	u64	value[GDM_STAT_NAMES_NUM];
};

static_assert(sizeof(struct en7581_gdm_stat_block) == 0x3f0);

/* Register offsets below are relative to GDM_BASE(n); every GDM block has
 * the same layout, so the GDM1 expansion of each macro is the offset used
 * for GDM1, GDM2 and GDM4 alike.
 */
#define GDM_REL(reg)	((u16)((reg(1)) - GDM1_BASE))
#define GDM_NO_HI	0xffff

/*
 * struct en7581_gdm_stat - one RouterOS stat slot fed by one GDM MIB
 * counter.  @idx is the switch_stat_names[] index (net id 0x44c + idx),
 * @lo/@hi are GDM-relative register offsets.  @hi == GDM_NO_HI marks a
 * 32-bit counter.
 */
struct en7581_gdm_stat {
	u8	idx;
	u16	lo;
	u16	hi;
};

/*
 * GDM MIB -> switch.ko 124-slot table.  Slot semantics follow
 * switch_stat_names[]; the register for each slot follows the upstream
 * airoha_eth mapping (RX/TX OK totals for the packet/byte totals, ETH
 * counters for the per-type and length-bucket rows).  Unlisted slots have
 * no GDM hardware counterpart and stay invalid:
 *
 *   rx pause (1), rx align err (4), rx too long (14), tx pause (18),
 *   tx underrun (20), tx too long (28), every collision/deferred row
 *   (30..36), rx control (45), rx unknown op (46), rx length err (47),
 *   rx code err (48), rx carrier err (49), tx total col (53), tx pause
 *   honored (54), tx jabber (56), tx fcs err (57), tx control (58),
 *   tx fragment (60), driver-* fast-path counters (61..64), checksum
 *   rows (66..68), queue rows (69..90), learned counts (93..94),
 *   rx/tx unicast (95..96), 1024-max aggregates (98..100), FEC (101..107),
 *   per-queue drops (108..123).
 *
 * rx unicast / tx unicast are deliberately NOT synthesized from
 * total-bc-mc: the GDM multicast counter's inclusion of broadcast is not
 * proven on this silicon, so a derived value could underflow.  The board
 * step decides whether that row is acceptable as absent.
 */
static const struct en7581_gdm_stat en7581_gdm_stats[] = {
	/* idx  reg-low					reg-high */
	{  0, GDM_REL(REG_FE_GDM_RX_ETH_BC_CNT),		GDM_NO_HI },
	{  2, GDM_REL(REG_FE_GDM_RX_ETH_MC_CNT),		GDM_NO_HI },
	{  3, GDM_REL(REG_FE_GDM_RX_ETH_CRC_ERR_CNT),		GDM_NO_HI },
	{  5, GDM_REL(REG_FE_GDM_RX_ETH_RUNT_CNT),		GDM_NO_HI },
	{  6, GDM_REL(REG_FE_GDM_RX_ETH_FRAG_CNT),		GDM_NO_HI },
	{  7, GDM_REL(REG_FE_GDM_RX_ETH_E64_CNT_L),
	      GDM_REL(REG_FE_GDM_RX_ETH_E64_CNT_H) },
	{  8, GDM_REL(REG_FE_GDM_RX_ETH_L64_CNT_L),
	      GDM_REL(REG_FE_GDM_RX_ETH_L64_CNT_H) },
	{  9, GDM_REL(REG_FE_GDM_RX_ETH_L127_CNT_L),
	      GDM_REL(REG_FE_GDM_RX_ETH_L127_CNT_H) },
	{ 10, GDM_REL(REG_FE_GDM_RX_ETH_L255_CNT_L),
	      GDM_REL(REG_FE_GDM_RX_ETH_L255_CNT_H) },
	{ 11, GDM_REL(REG_FE_GDM_RX_ETH_L511_CNT_L),
	      GDM_REL(REG_FE_GDM_RX_ETH_L511_CNT_H) },
	{ 12, GDM_REL(REG_FE_GDM_RX_ETH_L1023_CNT_L),
	      GDM_REL(REG_FE_GDM_RX_ETH_L1023_CNT_H) },
	{ 13, GDM_REL(REG_FE_GDM_RX_ETH_LONG_CNT),		GDM_NO_HI },
	{ 15, GDM_REL(REG_FE_GDM_RX_OVERFLOW_DROP_CNT),	GDM_NO_HI },
	{ 16, GDM_REL(REG_FE_GDM_RX_OK_BYTE_CNT_L),
	      GDM_REL(REG_FE_GDM_RX_OK_BYTE_CNT_H) },
	{ 17, GDM_REL(REG_FE_GDM_TX_ETH_BC_CNT),		GDM_NO_HI },
	{ 19, GDM_REL(REG_FE_GDM_TX_ETH_MC_CNT),		GDM_NO_HI },
	{ 21, GDM_REL(REG_FE_GDM_TX_ETH_E64_CNT_L),
	      GDM_REL(REG_FE_GDM_TX_ETH_E64_CNT_H) },
	{ 22, GDM_REL(REG_FE_GDM_TX_ETH_L64_CNT_L),
	      GDM_REL(REG_FE_GDM_TX_ETH_L64_CNT_H) },
	{ 23, GDM_REL(REG_FE_GDM_TX_ETH_L127_CNT_L),
	      GDM_REL(REG_FE_GDM_TX_ETH_L127_CNT_H) },
	{ 24, GDM_REL(REG_FE_GDM_TX_ETH_L255_CNT_L),
	      GDM_REL(REG_FE_GDM_TX_ETH_L255_CNT_H) },
	{ 25, GDM_REL(REG_FE_GDM_TX_ETH_L511_CNT_L),
	      GDM_REL(REG_FE_GDM_TX_ETH_L511_CNT_H) },
	{ 26, GDM_REL(REG_FE_GDM_TX_ETH_L1023_CNT_L),
	      GDM_REL(REG_FE_GDM_TX_ETH_L1023_CNT_H) },
	{ 27, GDM_REL(REG_FE_GDM_TX_ETH_LONG_CNT),		GDM_NO_HI },
	{ 29, GDM_REL(REG_FE_GDM_TX_OK_BYTE_CNT_L),
	      GDM_REL(REG_FE_GDM_TX_OK_BYTE_CNT_H) },
	{ 44, GDM_REL(REG_FE_GDM_RX_OK_PKT_CNT_L),
	      GDM_REL(REG_FE_GDM_RX_OK_PKT_CNT_H) },
	{ 50, GDM_REL(REG_FE_GDM_RX_ETH_JABBER_CNT),		GDM_NO_HI },
	{ 51, GDM_REL(REG_FE_GDM_RX_ETH_DROP_CNT),		GDM_NO_HI },
	{ 52, GDM_REL(REG_FE_GDM_TX_OK_PKT_CNT_L),
	      GDM_REL(REG_FE_GDM_TX_OK_PKT_CNT_H) },
	{ 55, GDM_REL(REG_FE_GDM_TX_ETH_DROP_CNT),		GDM_NO_HI },
	{ 59, GDM_REL(REG_FE_GDM_TX_ETH_RUNT_CNT),		GDM_NO_HI },
	{ 97, GDM_REL(REG_FE_GDM_RX_ERROR_DROP_CNT),		GDM_NO_HI },
};

/* Same spellings as switch.ko switch_port.c switch_stat_names[] so an
 * ethtool -S on a GDM port matches lan2/lan3/lan4 column for column.
 */
static const char * const en7581_gdm_stat_names[GDM_STAT_NAMES_NUM] = {
	"rx broadcast",
	"rx pause",
	"rx multicast",
	"rx fcs err",
	"rx align err",
	"rx too short",
	"rx fragment",
	"rx 64",
	"rx 65-127",
	"rx 128-255",
	"rx 256-511",
	"rx 512-1023",
	"rx 1024-1518",
	"rx 1519-max",
	"rx too long",
	"rx overrun",
	"rx byte",
	"tx broadcast",
	"tx pause",
	"tx multicast",
	"tx underrun",
	"tx 64",
	"tx 65-127",
	"tx 128-255",
	"tx 256-511",
	"tx 512-1023",
	"tx 1024-1518",
	"tx 1519-max",
	"tx too long",
	"tx byte",
	"tx collison",
	"tx excessive col",
	"tx multi col",
	"tx single col",
	"tx excessive deferred",
	"tx deferred",
	"tx late col",
	"tx/rx 64",
	"tx/rx 65-127",
	"tx/rx 128-255",
	"tx/rx 256-511",
	"tx/rx 512-1023",
	"tx/rx 1024-1518",
	"tx/rx 1519-max",
	"rx packet",
	"rx control",
	"rx unknown op",
	"rx length err",
	"rx code err",
	"rx carrier err",
	"rx jabber",
	"rx drop",
	"tx packet",
	"tx total col",
	"tx pause honored",
	"tx drop",
	"tx jabber",
	"tx fcs err",
	"tx control",
	"tx too short",
	"tx fragment",
	"driver rx packet",
	"driver rx byte",
	"driver tx packet",
	"driver tx byte",
	"tx carrier sense err",
	"rx ip hdr csum err",
	"rx tcp csum err",
	"rx udp csum err",
	"tx queue0 packet",
	"tx queue0 byte",
	"tx queue1 packet",
	"tx queue1 byte",
	"tx queue2 packet",
	"tx queue2 byte",
	"tx queue3 packet",
	"tx queue3 byte",
	"tx queue4 packet",
	"tx queue4 byte",
	"tx queue5 packet",
	"tx queue5 byte",
	"tx queue6 packet",
	"tx queue6 byte",
	"tx queue7 packet",
	"tx queue7 byte",
	"tx queue all drop packet",
	"tx queue all drop byte",
	"tx queue custom0 drop packet",
	"tx queue custom0 drop byte",
	"tx queue custom1 drop packet",
	"tx queue custom1 drop byte",
	"policy drop packet",
	"custom drop packet",
	"current learned count",
	"learn failed count",
	"rx unicast",
	"tx unicast",
	"rx error events",
	"tx/rx 1024-max",
	"rx 1024-max",
	"tx 1024-max",
	"rs-fec corrected codeword",
	"rs-fec uncorrected codeword",
	"rs-fec sym err",
	"fc-fec rx block",
	"fc-fec rx block corrected",
	"fc-fec rx block uncorrected",
	"rs-fec correct codeword",
	"tx drop queue0 packet",
	"tx drop queue0 byte",
	"tx drop queue1 packet",
	"tx drop queue1 byte",
	"tx drop queue2 packet",
	"tx drop queue2 byte",
	"tx drop queue3 packet",
	"tx drop queue3 byte",
	"tx drop queue4 packet",
	"tx drop queue4 byte",
	"tx drop queue5 packet",
	"tx drop queue5 byte",
	"tx drop queue6 packet",
	"tx drop queue6 byte",
	"tx drop queue7 packet",
	"tx drop queue7 byte",
};

/*
 * en7581_ethstats_read64 - read a GDM H:L counter without a torn carry.
 * The high word is sampled around the low word; a changed high word means
 * the low word wrapped in between, so it is re-read once.
 */
static u64 en7581_ethstats_read64(struct en7581_fp *fp, u32 base,
				  u16 lo, u16 hi)
{
	u32 h1, h2, l;

	h1 = en7581_fe_rr(fp, base + hi);
	l = en7581_fe_rr(fp, base + lo);
	h2 = en7581_fe_rr(fp, base + hi);
	if (h1 != h2) {
		l = en7581_fe_rr(fp, base + lo);
		h1 = h2;
	}

	return ((u64)h1 << 32) | l;
}

/*
 * en7581_ethstats_fill - snapshot one GDM's MIB into the RouterOS block.
 * The block is zeroed first: an absent counter must read as invalid even
 * across repeated calls.
 */
static void en7581_ethstats_fill(struct en7581_fp *fp, u32 gdm,
				 struct en7581_gdm_stat_block *blk)
{
	u32 base = GDM_BASE(gdm);
	size_t i;

	memset(blk, 0, sizeof(*blk));

	for (i = 0; i < ARRAY_SIZE(en7581_gdm_stats); i++) {
		const struct en7581_gdm_stat *st = &en7581_gdm_stats[i];

		if (st->hi == GDM_NO_HI)
			blk->value[st->idx] = en7581_fe_rr(fp, base + st->lo);
		else
			blk->value[st->idx] =
				en7581_ethstats_read64(fp, base, st->lo,
						       st->hi);
		blk->flags[st->idx >> 6] |= BIT_ULL(st->idx & 63);
	}
}

void en7581_ethstats_get_strings(struct net_device *dev, u32 stringset,
				 u8 *data)
{
	size_t i;

	(void)dev;

	if (stringset != ETH_SS_STATS || !data)
		return;

	memset(data, 0, ETH_GSTRING_LEN);
	strscpy((char *)data, "flags_0", ETH_GSTRING_LEN);
	data += ETH_GSTRING_LEN;
	strscpy((char *)data, "flags_1", ETH_GSTRING_LEN);
	data += ETH_GSTRING_LEN;

	for (i = 0; i < GDM_STAT_NAMES_NUM; i++) {
		strscpy((char *)data, en7581_gdm_stat_names[i],
			ETH_GSTRING_LEN);
		data += ETH_GSTRING_LEN;
	}
}

int en7581_ethstats_get_sset_count(struct net_device *dev, int sset)
{
	(void)dev;

	/* net queries only ETH_SS_STATS (sset_mask bit 1). */
	if (sset == ETH_SS_STATS)
		return EN7581_ETHSTATS_NUM;

	return -EOPNOTSUPP;
}

void en7581_ethstats_get_stats(struct net_device *dev,
			       struct ethtool_stats *stats, u64 *data)
{
	struct en7581_gdm_priv *priv = netdev_priv(dev);
	struct en7581_gdm_stat_block blk;
	struct en7581_fp *fp;

	(void)stats;

	if (!data)
		return;

	memset(data, 0, EN7581_ETHSTATS_NUM * sizeof(u64));
	if (!priv || !priv->fp)
		return;

	fp = priv->fp;
	if (!fp->fe_base)
		return;
	if (priv->gdm_id != EN7581_GDM1_IDX &&
	    priv->gdm_id != EN7581_GDM2_IDX &&
	    priv->gdm_id != EN7581_GDM4_IDX)
		return;

	en7581_ethstats_fill(fp, priv->gdm_id, &blk);

	data[0] = blk.flags[0];
	data[1] = blk.flags[1];
	memcpy(&data[2], blk.value, sizeof(blk.value));
}
