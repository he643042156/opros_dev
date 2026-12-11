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
/* Positions consumed by the official Peridot implementation. */
#define EN7581_BRIDGE_BIT_BRIDGED	16	/* 0x00010000 */
#define EN7581_BRIDGE_BIT_IGMP_SNOOP	19	/* 0x00080000 */
#define EN7581_BRIDGE_BIT_POLICY_LO	20	/* 0x00100000 */
#define EN7581_BRIDGE_BIT_POLICY_MID	21	/* 0x00200000 */
#define EN7581_BRIDGE_BIT_POLICY_HI	22	/* 0x00400000 */
#define EN7581_BRIDGE_BIT_BOND_GATE	23	/* 0x00800000 (core-only) */
#define EN7581_BRIDGE_POLICY_MASK	0x00700000u

struct en7581_bridge_decoded {
	bool	bridged;
	bool	igmp_snoop;
	bool	policy_update;
	bool	bond_gated;
	unsigned char policy_bits;	/* bits 20..22, diagnostics only */
};

static inline struct en7581_bridge_decoded
en7581_bridge_decode(unsigned int bridge_id)
{
	struct en7581_bridge_decoded d;

	d.bridged = !!(bridge_id & (1u << EN7581_BRIDGE_BIT_BRIDGED));
	d.igmp_snoop = !!(bridge_id & (1u << EN7581_BRIDGE_BIT_IGMP_SNOOP));
	d.policy_update = !!(bridge_id & EN7581_BRIDGE_POLICY_MASK);
	d.bond_gated = !!(bridge_id & (1u << EN7581_BRIDGE_BIT_BOND_GATE));
	d.policy_bits = (unsigned char)((bridge_id >>
					 EN7581_BRIDGE_BIT_POLICY_LO) & 0x7);
	return d;
}

/*
 * VLAN-unaware PVC restore value (mt7530_port_set_vlan_unaware()):
 * VLAN_ATTR = TRANSPARENT (3), EG_TAG = CONSISTENT (1), ACC_FRM = ALL (0).
 */
#define EN7581_PVC_VLAN_UNAWARE		((3u << 6) | (1u << 8))

static inline unsigned int en7581_pvc_vlan_unaware(void)
{
	return EN7581_PVC_VLAN_UNAWARE;
}

/* ------------------------------------------------------- flush_vlan arg */
/* Marvell VTU SID field is 6 bits; 0x89fe sub 7 carries it in bits 24..31. */
#define EN7581_MSTI_MAX			0x3fu

static inline unsigned char en7581_msti_from_bond(unsigned int bond)
{
	return (unsigned char)(bond & EN7581_MSTI_MAX);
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
#define EN7581_VTU_FID_BRIDGED		1u

static inline unsigned int
en7581_vtu_vawd1(unsigned int members, unsigned int fid, bool valid)
{
	return EN7581_VTU_IVL_MAC | EN7581_VTU_VTAG_EN |
	       ((members & 0xffu) << 16) | ((fid & 0x7u) << 1) |
	       (valid ? 1u : 0u);
}

/* VAWD2 (0x98): two egress-tag bits per port. */
static inline unsigned int
en7581_vtu_vawd2_member(unsigned int vawd2, unsigned int port,
			unsigned int egress)
{
	unsigned int shift = (port & 0x7u) << 1;

	return (vawd2 & ~(0x3u << shift)) | ((egress & 0x3u) << shift);
}

#endif /* _EN7581_SLOTS_LOGIC_H */
