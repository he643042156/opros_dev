/* SPDX-License-Identifier: GPL-2.0 */
/*
 * en7581_slots_logic.h - pure decision/encode helpers for the four backend
 * slots implemented by the backend_slots_vlan_20261211 wave.
 *
 * Deliberately free of kernel headers: the same code is compiled into
 * en7581_gsw.c and into the host harness (harness/en7581_slots_harness.c)
 * so the slot arg mapping and the VTU VAWD1/VAWD2 encoding are unit-tested
 * without the EN7581 GSW.  en7581_gsw.c static_asserts the constants below
 * against the real register macros.
 *
 * Official semantics anchors (REA of the RouterOS 7.26beta7 arm64 modules;
 * "slot" numbers are the struct switch_type offsets in switch/switch.h):
 *
 *   +0x68 set_mac_address  mv88e6xxx_set_mac_address (REA 0x100d88) is
 *                          mv88e6xxx_g2_set_switch_mac(): the chip-global
 *                          6-byte G2 SWITCH_MAC register, one byte per
 *                          indexed write.  Param is (port, addr) and the
 *                          port id is not used.
 *   +0x98 set_bridge       mv88e6xxx_set_bridge (REA 0x101e18): bridge_id
 *                          bit16 = attached; bit19 = port CTL0
 *                          IGMP_MLD_SNOOP (0x400); bits20..22 drive the
 *                          6393X L2 policy pointers; bit16 clear resets
 *                          the port VLAN context; bit23 gates the core's
 *                          bond add/flush calls.
 *   +0xd0 flush_vlan       mv88e6xxx_msti_set (REA 0x101b40): record
 *                          VID -> MSTI/STID in the FDB array, then commit
 *                          the VTU entry's 6-bit SID with VTU_LOAD_PURGE.
 *   +0x190 self_test       mv88e6xxx_debug (REA 0x1035d8): test flags
 *                          bit4 = register poke (reserved selects the
 *                          register, len the write value); bit3 = full
 *                          chip diagnostic dump; output is printk.
 */
#ifndef _EN7581_SLOTS_LOGIC_H
#define _EN7581_SLOTS_LOGIC_H

/* ----------------------------------------------------- set_bridge bits */
/*
 * MediaTek MT753x bridge word (mediatek_switch.ko, RouterOS 7.26beta7
 * mmips).  nova/bin/bridge2 (mmips) FUN_004199b4 builds the 32-bit word and
 * sends it through switch_ioctl 0x89fe sub 2; the frozen core stores it in
 * mac->bridge_id and calls this slot.  Backend-consumed bits, recovered
 * from mtk_set_bridge (REA 0x11858) and the user-space builder
 * (REA 0x4199b4 / FUN_004199b4):
 *
 *   bit16  bridge attached (user-space sets it unconditionally)
 *   bit17  bridge flag at +0x28         - not consumed by the backend
 *   bit18  vlan-filtering (+0x68)       - PCR CHECK mode, PVC EG_TAG
 *                                         switch, VTU enable entry
 *   bit19  bridge flag at +0x32         - not consumed by the backend
 *   bit20  bridge flag at +0x84         - not consumed by the backend
 *   bit21  L2 policy / ACL update       - official ACL entries 3..5
 *   bit22  derived from +0xfa/+0xfb     - not consumed by the backend
 *   bit23  derived flag; the frozen core also uses it as the bond gate
 *
 * The earlier Peridot mapping (bit19 IGMP snoop, bits20..22 policy) belongs
 * to a different switch family and is not the MT753x ABI.
 */
#define EN7581_BRIDGE_BIT_ATTACHED	16	/* 0x00010000 */
#define EN7581_BRIDGE_BIT_VLAN_FILTERING 18	/* 0x00040000 */
#define EN7581_BRIDGE_BIT_POLICY_ACL	21	/* 0x00200000 */
#define EN7581_BRIDGE_BIT_BOND_GATE	23	/* 0x00800000 (core-only) */

struct en7581_bridge_decoded {
	bool	attached;
	bool	vlan_filtering;
	bool	policy_acl;
	bool	bond_gated;
	unsigned char reserved_bits;	/* bits 17/19/20/22, diagnostics */
};

static inline struct en7581_bridge_decoded
en7581_bridge_decode(unsigned int bridge_id)
{
	struct en7581_bridge_decoded d;

	d.attached = !!(bridge_id & (1u << EN7581_BRIDGE_BIT_ATTACHED));
	d.vlan_filtering = !!(bridge_id &
			      (1u << EN7581_BRIDGE_BIT_VLAN_FILTERING));
	d.policy_acl = !!(bridge_id & (1u << EN7581_BRIDGE_BIT_POLICY_ACL));
	d.bond_gated = !!(bridge_id & (1u << EN7581_BRIDGE_BIT_BOND_GATE));
	d.reserved_bits = (unsigned char)
		(((bridge_id >> 17) & 1u) |
		 (((bridge_id >> 19) & 1u) << 1) |
		 (((bridge_id >> 20) & 1u) << 2) |
		 (((bridge_id >> 22) & 1u) << 3));
	return d;
}

/*
 * VLAN-unaware PVC restore value (mt7530_port_set_vlan_unaware()):
 * VLAN_ATTR = TRANSPARENT (3), EG_TAG = CONSISTENT (1), ACC_FRM = ALL (0).
 * Used when the bridge word reports a detached bridge (word 0), restoring
 * the pre-bridge port defaults.
 */
#define EN7581_PVC_VLAN_UNAWARE		((3u << 6) | (1u << 8))

static inline unsigned int en7581_pvc_vlan_unaware(void)
{
	return EN7581_PVC_VLAN_UNAWARE;
}

/*
 * PCR.PORT_VLAN mode selected by the MT753x bridge word bit18
 * (mtk_set_bridge REA 0x11858): 2 = CHECK mode, 0 = Port Matrix mode.
 */
static inline unsigned int en7581_port_vlan_mode(bool vlan_filtering)
{
	return vlan_filtering ? 2u : 0u;
}

/*
 * PVC value for a VLAN-aware user port: VLAN_ATTR = USER (0),
 * EG_TAG = disabled (0, the VTU VAWD2 egress tag decides), ACC_FRM = all.
 */
static inline unsigned int en7581_pvc_vlan_aware(void)
{
	return 0u;
}

/* ------------------------------------------------------- flush_vlan arg */
/*
 * MT753x binds a VID to a filtering database (FID) so that the per-FID STP
 * state applies to it.  mtk_flush_vlan (REA 0x10a7c) rewrites VAWD1 bits
 * [3:1] (FID) to the MSTI value and commits the VTU entry; mtk_set_stp
 * (REA 0x10b40) rejects MSTI > 7.  0x89fe sub 7 carries the MSTI in
 * bits 24..31.  Our bridged filtering database is FID 1, so MSTI 0 maps
 * onto it and MSTI 1..7 use their numeric FID; set_stp() uses the same
 * mapping so the STP state and the VID binding stay coherent.
 */
#define EN7581_MSTI_MAX			7u
#define EN7581_VTU_FID_BRIDGED		1u	/* our bridged FID */

static inline unsigned int en7581_msti_from_bond(unsigned int bond)
{
	return bond & EN7581_MSTI_MAX;
}

/* 0x89fe sub 4/5 flag word (arg >> 24): bit1 = PVID, bit2 = untagged. */
static inline bool en7581_vlan_flag_pvid(unsigned int flags)
{
	return !!(flags & (1u << 1));
}

static inline bool en7581_vlan_flag_untagged(unsigned int flags)
{
	return !!(flags & (1u << 2));
}

static inline unsigned int en7581_fid_from_msti(unsigned int msti)
{
	msti &= EN7581_MSTI_MAX;
	return msti ? msti : EN7581_VTU_FID_BRIDGED;
}

static inline unsigned int
en7581_vtu_vawd1_set_fid(unsigned int vawd1, unsigned int fid)
{
	return (vawd1 & ~0x0eu) | ((fid & 0x7u) << 1);
}

static inline unsigned int en7581_vlan_range_start(unsigned int arg)
{
	return arg & 0xfffu;
}

static inline unsigned int en7581_vlan_range_end(unsigned int arg)
{
	return (arg >> 12) & 0xfffu;
}

/* ---------------------------------------------------------- self_test */
/* EN7581 GSW is a flat 0x8000 MMIO window (en7581_gsw.h REG_MAX 0x7ffc). */
#define EN7581_GSW_WINDOW_LIMIT		0x8000u

static inline bool en7581_selftest_poke_valid(unsigned int reserved)
{
	return (reserved & 0xffff0000u) == 0 &&
	       (reserved & 0xffffu) < EN7581_GSW_WINDOW_LIMIT;
}

/* ----------------------------------------------------- set_mac_address */
static inline bool en7581_mac_usable(const unsigned char *addr)
{
	unsigned int i;
	unsigned char acc = 0;

	if (!addr)
		return false;
	if (addr[0] & 1)	/* multicast/broadcast */
		return false;
	for (i = 0; i < 6; i++)
		acc |= addr[i];
	return acc != 0;
}

/* ------------------------------------------------------ VTU encoding */
/*
 * MT7531 VAWD1 (0x94) add-path composition, identical to the field order
 * in en7581_gsw_regs.h: IVL_MAC BIT(30), VTAG_EN BIT(28), PORT_MEM
 * [23:16], FID [3:1] (3 bits), VALID BIT(0).  Kept here so the harness can
 * assert the exact word the backend writes.
 */
#define EN7581_VTU_IVL_MAC		(1u << 30)
#define EN7581_VTU_VTAG_EN		(1u << 28)
/* EN7581_VTU_FID_BRIDGED is defined with the MSTI helpers above. */

static inline unsigned int
en7581_vtu_vawd1(unsigned int members, unsigned int fid, bool valid)
{
	return EN7581_VTU_IVL_MAC | EN7581_VTU_VTAG_EN |
	       ((members & 0xffu) << 16) | ((fid & 0x7u) << 1) |
	       (valid ? 1u : 0u);
}

/*
* MTK add/del VAWD1 composition (mtk_port_add_vlan REA 0x13714): keep
* S_TAG1/FID/high bits, replace PORT_MEM, force IVL_MAC|VTAG_EN|VALID.
*/
static inline unsigned int
en7581_vtu_member_vawd1(unsigned int vawd1, unsigned int members)
{
	return (vawd1 & 0xff00ffffu) | ((members & 0xffu) << 16) |
	       EN7581_VTU_IVL_MAC | EN7581_VTU_VTAG_EN | 1u;
}

/* VAWD2 (0x98): two egress-tag bits per port. */
static inline unsigned int
en7581_vtu_vawd2_member(unsigned int vawd2, unsigned int port,
			unsigned int egress)
{
	unsigned int shift = (port & 0x7u) << 1;

	return (vawd2 & ~(0x3u << shift)) | ((egress & 0x3u) << shift);
}


/* ------------------------------------ arm64 VLAN request cache/replay */
/*
 * RouterOS 7.26beta7 arm64 REA (nova/bin/bridge2): FUN_000286f4 (vtable at
 * 0x54780) emits 0x89fe sub 5-flag VLAN range add/del and FUN_00028640
 * (vtable slot 0x54b00) emits sub 6 port VLAN options; FUN_00028694 emits
 * sub 8 and FUN_00028608 sub 1.  FUN_00029078 (set_bridge, 0x89fe sub 2) is
 * reached only through the HW-object slot invoked from "HW: switchEnable"
 * (FUN_0002d6b0).  The backend therefore keeps every port_add_vlan request
 * while vlan-filtering is off and applies them either when a set_bridge
 * bit18 word arrives or when the arm64 per-port sub 6 call carries
 * ingress-filtering (frozen core port->opts bit 7).
 */
#define EN7581_VLAN_CACHE_MAX		64
#define EN7581_PORT_OPTS_INGRESS	(1u << 7)

struct en7581_vlan_cache_entry {
	unsigned short	vid;
	unsigned short	mask;		/* PORT_MEM bits */
	unsigned short	egress2;	/* VAWD2: 2 bits/port */
};

static inline int
en7581_vlan_cache_find(const struct en7581_vlan_cache_entry *cache,
		       int count, unsigned short vid)
{
	int i;

	for (i = 0; i < count; i++)
		if (cache[i].vid == vid)
			return i;
	return -1;
}

/* Merge one add request.  Returns false only when the cache is full. */
static inline bool
en7581_vlan_cache_merge(struct en7581_vlan_cache_entry *cache, int *count,
			unsigned short vid, unsigned short add_mask,
			unsigned int egress)
{
	struct en7581_vlan_cache_entry *e;
	unsigned int port;
	int i;

	if (!vid)
		return false;
	i = en7581_vlan_cache_find(cache, *count, vid);
	if (i >= 0) {
		e = &cache[i];
	} else {
		if (*count >= EN7581_VLAN_CACHE_MAX)
			return false;
		e = &cache[(*count)++];
		e->vid = vid;
		e->mask = 0;
		e->egress2 = 0;
	}
	e->mask = (e->mask | add_mask) & 0xffu;
	for (port = 0; port < 8; port++) {
		if (add_mask & (1u << port))
			e->egress2 = en7581_vtu_vawd2_member(e->egress2, port,
							     egress);
	}
	return true;
}

static inline void
en7581_vlan_cache_remove(struct en7581_vlan_cache_entry *cache, int *count,
			 unsigned short vid, unsigned short del_mask)
{
	struct en7581_vlan_cache_entry *e;
	unsigned int port;
	int i;

	if (!vid)
		return;
	i = en7581_vlan_cache_find(cache, *count, vid);
	if (i < 0)
		return;
	e = &cache[i];
	e->mask = (e->mask & ~del_mask) & 0xffu;
	for (port = 0; port < 8; port++) {
		if (del_mask & (1u << port))
			e->egress2 = en7581_vtu_vawd2_member(e->egress2, port,
							     0);
	}
	if (!e->mask) {
		cache[i] = cache[*count - 1];
		(*count)--;
	}
}

/*
 * Arm64 trigger predicate: the synchronous per-port sub 6 call reports
 * ingress-filtering while the bridge is transitioning to vlan-filtering.
 * Require a programmed PVID and at least one cached VLAN so a stray option
 * update cannot flip an unprepared port into CHECK mode.
 */
static inline bool
en7581_arm64_filter_enable(unsigned int port_opts, unsigned int pvid,
			   bool already_filtering, int cache_count)
{
	return !already_filtering && (port_opts & EN7581_PORT_OPTS_INGRESS) &&
	       pvid && cache_count > 0;
}

#endif /* _EN7581_SLOTS_LOGIC_H */
