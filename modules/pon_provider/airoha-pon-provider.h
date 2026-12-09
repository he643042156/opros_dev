/* SPDX-License-Identifier: GPL-2.0 */
/*
 * airoha-pon-provider.h - PON data-path provider contract shared by the
 * en7581_fp backend and the airoha-xpon PON MAC driver.
 *
 * The in-tree airoha_eth driver exports airoha_eth_pon_*() symbols and
 * validates callers with the triple netdev_ops == &airoha_netdev_ops +
 * netdev_priv type + AIROHA_DEV_F_PON check.  When en7581_fp owns the FE /
 * QDMA / GDM2 blocks the built-in driver never binds, so the same
 * operations are offered through this provider instead of re-exporting the
 * same symbol names (a module cannot export a symbol that vmlinux already
 * exports).
 *
 * The function signatures and semantics are a one-to-one copy of the
 * in-tree contract; only the netdev ownership test changes, from the
 * airoha_gdm_dev identity checks to owns_netdev() (pointer identity with
 * the backend's PON net_device).  See design section 3.2 and
 * drivers/net/ethernet/airoha/airoha_eth.c:4140-4390 (#149).
 */
#ifndef _AIROHA_PON_PROVIDER_H
#define _AIROHA_PON_PROVIDER_H

#include <linux/airoha-eth.h>
#include <linux/netdevice.h>
#include <linux/skbuff.h>
#include <linux/types.h>

struct en7581_pon_provider_ops {
	const char *name;			/* "en7581_fp" */

	/* True when @ndev is the backend-owned PON GDM2 netdev (eth5). */
	bool (*owns_netdev)(const struct net_device *ndev);

	/* airoha_eth_pon_configure() equivalent (single VID_ANY flow). */
	int (*configure)(struct net_device *ndev, u8 tcont, u16 gem_id,
			 bool valid);

	/* airoha_eth_pon_replace_flows() equivalent (RCU + synchronize_net). */
	int (*replace_flows)(struct net_device *ndev,
			     const struct airoha_pon_flow_config *flows,
			     unsigned int count);

	/* airoha_eth_pon_configure_epon() equivalent (VALID|EPON|TCONT tag). */
	int (*configure_epon)(struct net_device *ndev, u8 channel, bool valid);

	/* airoha_eth_pon_xmit_control() equivalent (OMCI / EPON OAM). */
	int (*xmit_control)(struct net_device *pon_ndev,
			    struct net_device *ctrl_ndev,
			    struct sk_buff *skb,
			    const struct airoha_pon_ctrl_tx_info *info);

	/* airoha_eth_pon_get_datapath_stats() equivalent. */
	int (*get_datapath_stats)(struct net_device *ndev,
				  struct airoha_pon_datapath_stats *stats);

	/* airoha_eth_pon_register_controller() equivalent (RTNL serialised). */
	int (*register_controller)(struct net_device *ndev,
				   const struct airoha_pon_link_ops *ops,
				   void *priv);

	/* airoha_eth_pon_unregister_controller() equivalent. */
	void (*unregister_controller)(struct net_device *ndev, void *priv);
};

/*
 * Returns the provider ops once en7581_fp owns the PON netdev and QDMA1 is
 * initialised, and NULL while the backend is not ready.  airoha-xpon uses
 * symbol_get("en7581_pon_provider_get"); a NULL return means "provider
 * present but not ready" and the caller must return -EPROBE_DEFER.
 */
const struct en7581_pon_provider_ops *en7581_pon_provider_get(void);

#endif /* _AIROHA_PON_PROVIDER_H */
