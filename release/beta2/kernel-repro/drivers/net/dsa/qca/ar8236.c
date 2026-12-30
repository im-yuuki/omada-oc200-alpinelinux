// SPDX-License-Identifier: GPL-2.0-only
/* Minimal modern DSA port of the TP-Link AR8236 driver. */

#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/etherdevice.h>
#include <linux/ethtool.h>
#include <linux/if_bridge.h>
#include <linux/iopoll.h>
#include <linux/list.h>
#include <linux/mdio.h>
#include <linux/module.h>
#include <linux/of_mdio.h>
#include <linux/phy.h>
#include <linux/phylink.h>
#include <net/dsa.h>

#include "ar8236.h"

#define AR8236_MIB_DESC(_s, _o, _n) { .size = (_s), .offset = (_o), .name = (_n) }

static const struct ar8236_mib_desc ar8236_mibs[] = {
	AR8236_MIB_DESC(1, AR8236_STATS_RXBROAD, "RxBroad"),
	AR8236_MIB_DESC(1, AR8236_STATS_RXPAUSE, "RxPause"),
	AR8236_MIB_DESC(1, AR8236_STATS_RXMULTI, "RxMulti"),
	AR8236_MIB_DESC(1, AR8236_STATS_RXFCSERR, "RxFcsErr"),
	AR8236_MIB_DESC(1, AR8236_STATS_RXALIGNERR, "RxAlignErr"),
	AR8236_MIB_DESC(1, AR8236_STATS_RXRUNT, "RxRunt"),
	AR8236_MIB_DESC(1, AR8236_STATS_RXFRAGMENT, "RxFragment"),
	AR8236_MIB_DESC(1, AR8236_STATS_RX64BYTE, "Rx64Byte"),
	AR8236_MIB_DESC(1, AR8236_STATS_RX128BYTE, "Rx128Byte"),
	AR8236_MIB_DESC(1, AR8236_STATS_RX256BYTE, "Rx256Byte"),
	AR8236_MIB_DESC(1, AR8236_STATS_RX512BYTE, "Rx512Byte"),
	AR8236_MIB_DESC(1, AR8236_STATS_RX1024BYTE, "Rx1024Byte"),
	AR8236_MIB_DESC(1, AR8236_STATS_RX1518BYTE, "Rx1518Byte"),
	AR8236_MIB_DESC(1, AR8236_STATS_RXMAXBYTE, "RxMaxByte"),
	AR8236_MIB_DESC(1, AR8236_STATS_RXTOOLONG, "RxTooLong"),
	AR8236_MIB_DESC(2, AR8236_STATS_RXGOODBYTE, "RxGoodByte"),
	AR8236_MIB_DESC(2, AR8236_STATS_RXBADBYTE, "RxBadByte"),
	AR8236_MIB_DESC(1, AR8236_STATS_RXOVERFLOW, "RxOverFlow"),
	AR8236_MIB_DESC(1, AR8236_STATS_FILTERED, "Filtered"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXBROAD, "TxBroad"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXPAUSE, "TxPause"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXMULTI, "TxMulti"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXUNDERRUN, "TxUnderRun"),
	AR8236_MIB_DESC(1, AR8236_STATS_TX64BYTE, "Tx64Byte"),
	AR8236_MIB_DESC(1, AR8236_STATS_TX128BYTE, "Tx128Byte"),
	AR8236_MIB_DESC(1, AR8236_STATS_TX256BYTE, "Tx256Byte"),
	AR8236_MIB_DESC(1, AR8236_STATS_TX512BYTE, "Tx512Byte"),
	AR8236_MIB_DESC(1, AR8236_STATS_TX1024BYTE, "Tx1024Byte"),
	AR8236_MIB_DESC(1, AR8236_STATS_TX1518BYTE, "Tx1518Byte"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXMAXBYTE, "TxMaxByte"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXOVERSIZE, "TxOverSize"),
	AR8236_MIB_DESC(2, AR8236_STATS_TXBYTE, "TxByte"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXCOLLISION, "TxCollision"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXABORTCOL, "TxAbortCol"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXMULTICOL, "TxMultiCol"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXSINGLECOL, "TxSingleCol"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXEXCDEFER, "TxExcDefer"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXDEFER, "TxDefer"),
	AR8236_MIB_DESC(1, AR8236_STATS_TXLATECOL, "TxLateCol"),
};

static int ar8236_select_page(struct mii_bus *bus, u32 word)
{
	int ret;

	ret = __mdiobus_write(bus, 0x18, 0, (word >> 8) & 0x1ff);
	if (!ret)
		udelay(5);
	return ret;
}

/* The MDIO bus lock must cover page selection and all data transfers. */
static int ar8236_read32(struct mii_bus *bus, u32 word, u32 *val)
{
	int phy = 0x10 | ((word >> 5) & 7);
	int reg = word & 0x1f;
	int lo, hi;

	/* For clear-on-read MIB counters, read the low half first. */
	lo = __mdiobus_read(bus, phy, reg);
	if (lo < 0)
		return lo;
	hi = __mdiobus_read(bus, phy, reg + 1);
	if (hi < 0)
		return hi;
	*val = (u32)hi << 16 | lo;
	return 0;
}

static int ar8236_reg_read(struct ar8236_priv *priv, u32 reg_addr, u32 *val)
{
	struct mii_bus *bus = priv->bus;
	u32 word = (reg_addr & ~3) >> 1;
	int ret;

	mutex_lock_nested(&bus->mdio_lock, MDIO_MUTEX_NESTED);
	ret = ar8236_select_page(bus, word);
	if (!ret)
		ret = ar8236_read32(bus, word, val);
	mutex_unlock(&bus->mdio_lock);
	return ret;
}

static int ar8236_reg_write(struct ar8236_priv *priv, u32 reg_addr, u32 value)
{
	struct mii_bus *bus = priv->bus;
	u32 word = (reg_addr & ~3) >> 1;
	int phy = 0x10 | ((word >> 5) & 7);
	int reg = word & 0x1f;
	int ret;

	mutex_lock_nested(&bus->mdio_lock, MDIO_MUTEX_NESTED);
	ret = ar8236_select_page(bus, word);
	if (!ret)
		ret = __mdiobus_write(bus, phy, reg + 1, value >> 16);
	if (!ret)
		ret = __mdiobus_write(bus, phy, reg, value & 0xffff);
	mutex_unlock(&bus->mdio_lock);
	return ret;
}

static int ar8236_reg_rmw(struct ar8236_priv *priv, u32 reg_addr, u32 mask,
			  u32 set)
{
	u32 val;
	int ret;

	mutex_lock(&priv->reg_mutex);
	ret = ar8236_reg_read(priv, reg_addr, &val);
	if (!ret)
		ret = ar8236_reg_write(priv, reg_addr, (val & ~mask) | set);
	mutex_unlock(&priv->reg_mutex);
	return ret;
}

static int ar8236_busy_wait(struct ar8236_priv *priv, u32 reg_addr, u32 busy,
			    u32 *val)
{
	int ret, err;

	ret = read_poll_timeout(ar8236_reg_read, err, err || !(*val & busy),
				10, 20000, false, priv, reg_addr, val);
	return err ? err : ret;
}

static int ar8236_get_sset_count(struct dsa_switch *ds, int port, int sset)
{
	return sset == ETH_SS_STATS ? ARRAY_SIZE(ar8236_mibs) : 0;
}

static void ar8236_get_strings(struct dsa_switch *ds, int port, u32 sset,
			       u8 *data)
{
	int i;

	if (sset != ETH_SS_STATS)
		return;

	for (i = 0; i < ARRAY_SIZE(ar8236_mibs); i++)
		ethtool_puts(&data, ar8236_mibs[i].name);
}

static void ar8236_get_ethtool_stats(struct dsa_switch *ds, int port, u64 *data)
{
	struct ar8236_priv *priv = ds->priv;
	struct mii_bus *bus = priv->bus;
	u32 base = AR8236_REG_PORT_MIB(port);
	u64 *totals = priv->mib_stats + port * ARRAY_SIZE(ar8236_mibs);
	int i, ret, err;

	/* The entire per-port block is on one page. Keep the same lock while
	 * accumulating clear-on-read counters, so readers see monotonic totals.
	 */
	mutex_lock_nested(&bus->mdio_lock, MDIO_MUTEX_NESTED);
	err = ar8236_select_page(bus, base >> 1);
	if (err)
		goto out;

	for (i = 0; i < ARRAY_SIZE(ar8236_mibs); i++) {
		const struct ar8236_mib_desc *mib = &ar8236_mibs[i];
		u32 word = (base + mib->offset) >> 1;
		u32 lo, hi = 0;

		ret = ar8236_read32(bus, word, &lo);
		if (!ret && mib->size == 2)
			ret = ar8236_read32(bus, word + 2, &hi);
		if (ret) {
			if (!err)
				err = ret;
			continue;
		}
		totals[i] += (u64)hi << 32 | lo;
	}

out:
	memcpy(data, totals, sizeof(*totals) * ARRAY_SIZE(ar8236_mibs));
	mutex_unlock(&bus->mdio_lock);
	/* The ethtool callback cannot return an error; retain cached values
	 * for unread counters and report the failed sample.
	 */
	if (err)
		dev_warn_ratelimited(priv->dev, "port %d MIB read failed: %d\n",
				     port, err);
}

static int ar8236_phy_read_raw(struct ar8236_priv *priv, int phy, int regnum)
{
	return mdiobus_read_nested(priv->bus, priv->sw_addr + phy, regnum);
}

static int ar8236_phy_write_raw(struct ar8236_priv *priv, int phy,
				int regnum, u16 val)
{
	return mdiobus_write_nested(priv->bus, priv->sw_addr + phy, regnum, val);
}

static int ar8236_phy_read(struct dsa_switch *ds, int port, int regnum)
{
	struct ar8236_priv *priv = ds->priv;
	int phy = port ? port - 1 : 0;

	return ar8236_phy_read_raw(priv, phy, regnum);
}

static int ar8236_phy_write(struct dsa_switch *ds, int port, int regnum, u16 val)
{
	struct ar8236_priv *priv = ds->priv;
	int phy = port ? port - 1 : 0;

	return ar8236_phy_write_raw(priv, phy, regnum, val);
}

static int ar8236_phy_poll_reset(struct dsa_switch *ds, int phy)
{
	struct ar8236_priv *priv = ds->priv;
	int ret, retries = 12;
	while (retries--) {
		msleep(50);
		ret = ar8236_phy_read_raw(priv, phy, MII_BMCR);
		if (ret < 0)
			return ret;
		if (!(ret & BMCR_RESET))
			return 0;
	}
	return -ETIMEDOUT;
}

static void ar8236_phylink_mac_config(struct phylink_config *config,
				       unsigned int mode,
				       const struct phylink_link_state *state)
{
}

static void ar8236_phylink_mac_link_down(struct phylink_config *config,
					 unsigned int mode,
					 phy_interface_t interface)
{
	struct dsa_port *dp = dsa_phylink_to_port(config);
	struct ar8236_priv *priv = dp->ds->priv;
	u32 val;

	if (!ar8236_reg_read(priv, AR8236_REG_PORT_STATUS(dp->index), &val))
		ar8236_reg_write(priv, AR8236_REG_PORT_STATUS(dp->index),
				 val & ~(AR8236_PORT_STATUS_LINK_UP |
					  AR8236_PORT_STATUS_TXMAC |
					  AR8236_PORT_STATUS_RXMAC));
}

static void ar8236_phylink_mac_link_up(struct phylink_config *config,
					 struct phy_device *phy,
					 unsigned int mode,
					 phy_interface_t interface,
					 int speed, int duplex,
					 bool tx_pause, bool rx_pause)
{
	struct dsa_port *dp = dsa_phylink_to_port(config);
	struct ar8236_priv *priv = dp->ds->priv;
	u32 val;

	if (ar8236_reg_read(priv, AR8236_REG_PORT_STATUS(dp->index), &val))
		return;

	val |= AR8236_PORT_STATUS_LINK_UP |
	       AR8236_PORT_STATUS_TXMAC |
	       AR8236_PORT_STATUS_RXMAC;
	/* With LINK_FLOW_EN clear, phylink alone controls pause. */
	val &= ~(AR8236_PORT_STATUS_DUPLEX |
		 AR8236_PORT_STATUS_TXFLOW |
		 AR8236_PORT_STATUS_RXFLOW |
		 AR8236_PORT_STATUS_TX_HALF_FLOW |
		 AR8236_PORT_STATUS_LINK_FLOW_EN);
	if (duplex == DUPLEX_FULL)
		val |= AR8236_PORT_STATUS_DUPLEX;
	if (speed == SPEED_100)
		val = (val & ~AR8236_PORT_STATUS_SPEED) |
		      AR8236_PORT_SPEED_100M;
	else if (speed == SPEED_10)
		val = (val & ~AR8236_PORT_STATUS_SPEED) |
		      AR8236_PORT_SPEED_10M;
	if (tx_pause)
		val |= AR8236_PORT_STATUS_TXFLOW;
	if (rx_pause)
		val |= AR8236_PORT_STATUS_RXFLOW;

	ar8236_reg_write(priv, AR8236_REG_PORT_STATUS(dp->index), val);
}

static const struct phylink_mac_ops ar8236_phylink_mac_ops = {
	.mac_config = ar8236_phylink_mac_config,
	.mac_link_down = ar8236_phylink_mac_link_down,
	.mac_link_up = ar8236_phylink_mac_link_up,
};

static int ar8236_port_enable(struct dsa_switch *ds, int port, struct phy_device *phy)
{
	struct ar8236_priv *priv = ds->priv;
	int ret, phy_id, bmcr;

	/* setup() leaves the CPU port forwarding; the DSA core sets the state
	 * of user ports through port_stp_state_set().
	 */
	if (dsa_is_cpu_port(ds, port))
		return 0;

	phy_id = port - AR8236_CPU_PORT - 1;
	bmcr = mdiobus_read_nested(priv->bus, priv->sw_addr + phy_id, MII_BMCR);
	if (bmcr < 0)
		return bmcr;
	bmcr &= ~BMCR_PDOWN;
	bmcr |= BMCR_ANENABLE | BMCR_RESET;
	ar8236_phy_write_raw(priv, phy_id, MII_ADVERTISE,
			      ADVERTISE_ALL | ADVERTISE_PAUSE_CAP |
			      ADVERTISE_PAUSE_ASYM);
	ret = ar8236_phy_write_raw(priv, phy_id, MII_BMCR, bmcr);
	if (ret)
		return ret;
	return ar8236_phy_poll_reset(ds, phy_id);
}

static void ar8236_port_disable(struct dsa_switch *ds, int port)
{
	if (!dsa_is_cpu_port(ds, port))
		ar8236_reg_rmw(ds->priv, AR8236_REG_PORT_CTRL(port),
			       AR8236_PORT_CTRL_STATE, 0);
}

static int ar8236_atu_op(struct ar8236_priv *priv, u32 func0, u32 func1,
			 u32 func2, u32 op)
{
	u32 val;
	int ret;

	mutex_lock(&priv->reg_mutex);
	ret = ar8236_reg_write(priv, AR8236_REG_ATU_FUNC1, func1);
	if (!ret)
		ret = ar8236_reg_write(priv, AR8236_REG_ATU_FUNC2, func2);
	if (!ret)
		ret = ar8236_reg_write(priv, AR8236_REG_ATU_FUNC0,
				       func0 | AR8236_ATU_BUSY | op);
	if (!ret)
		ret = ar8236_busy_wait(priv, AR8236_REG_ATU_FUNC0,
				       AR8236_ATU_BUSY, &val);
	if (!ret && (val & AR8236_ATU_FULL_VIO)) {
		/* Write one to clear. Purging an absent entry also sets it. */
		ret = ar8236_reg_write(priv, AR8236_REG_ATU_FUNC0,
				       AR8236_ATU_FULL_VIO);
		if (!ret && op == AR8236_ATU_OP_LOAD)
			ret = -ENOSPC;
	}
	mutex_unlock(&priv->reg_mutex);
	return ret;
}

static int ar8236_atu_write(struct ar8236_priv *priv, const u8 *mac, int port,
			    u32 op)
{
	return ar8236_atu_op(priv,
			     FIELD_PREP(AR8236_ATU_ADDR4, mac[4]) |
			     FIELD_PREP(AR8236_ATU_ADDR5, mac[5]),
			     FIELD_PREP(AR8236_ATU_ADDR0, mac[0]) |
			     FIELD_PREP(AR8236_ATU_ADDR1, mac[1]) |
			     FIELD_PREP(AR8236_ATU_ADDR2, mac[2]) |
			     FIELD_PREP(AR8236_ATU_ADDR3, mac[3]),
			     FIELD_PREP(AR8236_ATU_STATUS,
					AR8236_ATU_STATUS_STATIC) |
			     BIT(port), op);
}

static int ar8236_vtu_op(struct ar8236_priv *priv, u32 op)
{
	u32 val;
	int ret;

	mutex_lock(&priv->reg_mutex);
	ret = ar8236_reg_write(priv, AR8236_REG_VTU_FUNC0,
			       AR8236_VTU_BUSY | op);
	if (!ret)
		ret = ar8236_busy_wait(priv, AR8236_REG_VTU_FUNC0,
				       AR8236_VTU_BUSY, &val);
	if (!ret && (val & AR8236_VTU_FULL_VIO)) {
		ret = ar8236_reg_write(priv, AR8236_REG_VTU_FUNC0,
				       AR8236_VTU_FULL_VIO);
		if (!ret && (op & 7) == AR8236_VTU_OP_LOAD)
			ret = -ENOSPC;
	}
	mutex_unlock(&priv->reg_mutex);
	return ret;
}

static int ar8236_vtu_write(struct ar8236_priv *priv, u16 vid, u8 members)
{
	u32 func0 = FIELD_PREP(AR8236_VTU_VID, vid);
	int ret;

	ret = ar8236_reg_write(priv, AR8236_REG_VTU_FUNC1,
			       members ? AR8236_VTU_VALID | members : 0);
	if (ret)
		return ret;
	return ar8236_vtu_op(priv, func0 | (members ? AR8236_VTU_OP_LOAD :
						      AR8236_VTU_OP_PURGE));
}

static int ar8236_set_ageing_time(struct dsa_switch *ds, unsigned int msecs)
{
	return ar8236_reg_rmw(ds->priv, AR8236_REG_ATU_CTRL,
			      AR8236_ATU_CTRL_AGE_TIME,
			      DIV_ROUND_UP(msecs, AR8236_AGE_UNIT_MS));
}

static void ar8236_port_stp_state_set(struct dsa_switch *ds, int port, u8 state)
{
	struct ar8236_priv *priv = ds->priv;
	u32 val;
	int ret;

	switch (state) {
	case BR_STATE_DISABLED:
		val = AR8236_PORT_STATE_DISABLED;
		break;
	case BR_STATE_BLOCKING:
		val = AR8236_PORT_STATE_BLOCKING;
		break;
	case BR_STATE_LISTENING:
		val = AR8236_PORT_STATE_LISTENING;
		break;
	case BR_STATE_LEARNING:
		val = AR8236_PORT_STATE_LEARNING;
		break;
	default:
		val = AR8236_PORT_STATE_FORWARD;
		break;
	}

	ret = ar8236_reg_rmw(priv, AR8236_REG_PORT_CTRL(port),
			     AR8236_PORT_CTRL_STATE, val);
	if (ret)
		dev_err(priv->dev, "port %d: failed to set STP state: %d\n",
			port, ret);
}

static void ar8236_port_fast_age(struct dsa_switch *ds, int port)
{
	struct ar8236_priv *priv = ds->priv;
	int ret;

	ret = ar8236_atu_op(priv, FIELD_PREP(AR8236_ATU_PORT_NUM, port), 0, 0,
			    AR8236_ATU_OP_FLUSH_PORT);
	if (ret)
		dev_err(priv->dev, "port %d: failed to flush addresses: %d\n",
			port, ret);
}

static int ar8236_port_pre_bridge_flags(struct dsa_switch *ds, int port,
					struct switchdev_brport_flags flags,
					struct netlink_ext_ack *extack)
{
	return flags.mask & ~BR_LEARNING ? -EINVAL : 0;
}

static int ar8236_port_bridge_flags(struct dsa_switch *ds, int port,
				    struct switchdev_brport_flags flags,
				    struct netlink_ext_ack *extack)
{
	if (!(flags.mask & BR_LEARNING))
		return 0;
	return ar8236_reg_rmw(ds->priv, AR8236_REG_PORT_CTRL(port),
			      AR8236_PORT_CTRL_LEARN,
			      flags.val & BR_LEARNING ?
			      AR8236_PORT_CTRL_LEARN : 0);
}

/* Unknown unicast, multicast and broadcast only go to the CPU, which floods
 * them in software. The switch itself forwards known unicast between members.
 */
static int ar8236_update_members(struct dsa_switch *ds, int port,
				 const struct net_device *br, bool join)
{
	struct ar8236_priv *priv = ds->priv;
	u32 members = BIT(AR8236_CPU_PORT);
	struct dsa_port *other;
	int ret;

	dsa_switch_for_each_user_port(other, ds) {
		if (other->index == port || !dsa_port_offloads_bridge_dev(other, br))
			continue;
		if (join)
			members |= BIT(other->index);
		ret = ar8236_reg_rmw(priv, AR8236_REG_PORT_VLAN2(other->index),
				     FIELD_PREP(AR8236_PORT_VLAN2_MEMBER, BIT(port)),
				     join ? FIELD_PREP(AR8236_PORT_VLAN2_MEMBER,
						       BIT(port)) : 0);
		if (ret)
			return ret;
	}

	return ar8236_reg_rmw(priv, AR8236_REG_PORT_VLAN2(port),
			      AR8236_PORT_VLAN2_MEMBER,
			      FIELD_PREP(AR8236_PORT_VLAN2_MEMBER, members));
}

static int ar8236_port_bridge_join(struct dsa_switch *ds, int port,
				   struct dsa_bridge bridge,
				   bool *tx_fwd_offload,
				   struct netlink_ext_ack *extack)
{
	return ar8236_update_members(ds, port, bridge.dev, true);
}

static void ar8236_port_bridge_leave(struct dsa_switch *ds, int port,
				     struct dsa_bridge bridge)
{
	struct ar8236_priv *priv = ds->priv;
	int ret;

	ret = ar8236_update_members(ds, port, bridge.dev, false);
	if (ret)
		dev_err(priv->dev, "port %d: failed to leave bridge: %d\n",
			port, ret);
}

/* Egress tagging is a per-port mode, not a per-VLAN one. Return the mode that
 * implements the VLANs of a port, or -EOPNOTSUPP if there is none.
 */
static int ar8236_egress_mode(struct dsa_switch *ds,
			      const struct ar8236_vlan *vlans, int port,
			      u16 pvid)
{
	bool tagged = false, untagged = false, other_untagged = false;
	u8 user = dsa_user_ports(ds) & ~BIT(port);
	int i;

	for (i = 0; i < AR8236_NUM_VLANS; i++) {
		if (!vlans[i].vid || !(vlans[i].members & BIT(port)))
			continue;
		if (!(vlans[i].untagged & BIT(port))) {
			tagged = true;
			/* Untagged on another port, so frames may arrive here
			 * without a tag, and hybrid mode may not add one.
			 */
			if (vlans[i].untagged & user)
				other_untagged = true;
		} else if (vlans[i].vid == pvid) {
			untagged = true;
		} else {
			untagged = true;
			other_untagged = true;
		}
	}

	if (!tagged)
		return AR8236_EGRESS_UNTAG;
	if (!untagged)
		return AR8236_EGRESS_TAG;
	return other_untagged ? -EOPNOTSUPP : AR8236_EGRESS_HYBRID;
}

static int ar8236_port_apply_vlan(struct dsa_switch *ds, int port,
				  bool filtering)
{
	struct ar8236_priv *priv = ds->priv;
	u16 pvid = priv->pvid[port];
	int ret, egress = AR8236_EGRESS_UNMODIFIED;
	u32 vlan2 = 0;

	if (filtering) {
		egress = ar8236_egress_mode(ds, priv->vlans, port, pvid);
		if (egress < 0)
			return egress;
		vlan2 = FIELD_PREP(AR8236_PORT_VLAN2_VLAN_MODE,
				   AR8236_VLAN_MODE_SECURE) |
			FIELD_PREP(AR8236_PORT_VLAN2_INGRESS,
				   pvid ? AR8236_INGRESS_ALL :
					  AR8236_INGRESS_TAGGED_ONLY);
	}

	ret = ar8236_reg_rmw(priv, AR8236_REG_PORT_VLAN(port),
			     AR8236_PORT_VLAN_DEFAULT_ID,
			     FIELD_PREP(AR8236_PORT_VLAN_DEFAULT_ID, pvid));
	if (ret)
		return ret;
	ret = ar8236_reg_rmw(priv, AR8236_REG_PORT_CTRL(port),
			     AR8236_PORT_CTRL_VLAN_MODE,
			     FIELD_PREP(AR8236_PORT_CTRL_VLAN_MODE, egress));
	if (ret)
		return ret;
	return ar8236_reg_rmw(priv, AR8236_REG_PORT_VLAN2(port),
			      AR8236_PORT_VLAN2_VLAN_MODE |
			      AR8236_PORT_VLAN2_INGRESS, vlan2);
}

static int ar8236_port_vlan_filtering(struct dsa_switch *ds, int port,
				      bool filtering,
				      struct netlink_ext_ack *extack)
{
	/* The CPU port always sends and receives frames unmodified. */
	if (dsa_is_cpu_port(ds, port))
		return 0;
	return ar8236_port_apply_vlan(ds, port, filtering);
}

static int ar8236_port_vlan_add(struct dsa_switch *ds, int port,
				const struct switchdev_obj_port_vlan *vlan,
				struct netlink_ext_ack *extack)
{
	struct ar8236_priv *priv = ds->priv;
	struct ar8236_vlan vlans[AR8236_NUM_VLANS];
	struct ar8236_vlan *entry = NULL, old;
	u16 old_pvid = priv->pvid[port], pvid = old_pvid;
	struct dsa_port *dp;
	int i, ret;

	if (!vlan->vid)
		return 0;

	memcpy(vlans, priv->vlans, sizeof(vlans));
	for (i = 0; i < AR8236_NUM_VLANS; i++) {
		if (vlans[i].vid == vlan->vid) {
			entry = &vlans[i];
			break;
		}
		if (!vlans[i].vid && !entry)
			entry = &vlans[i];
	}
	if (!entry) {
		NL_SET_ERR_MSG_MOD(extack, "Only 16 VLANs are supported");
		return -ENOSPC;
	}

	entry->vid = vlan->vid;
	entry->members |= BIT(port);
	if (vlan->flags & BRIDGE_VLAN_INFO_UNTAGGED)
		entry->untagged |= BIT(port);
	else
		entry->untagged &= ~BIT(port);
	if (vlan->flags & BRIDGE_VLAN_INFO_PVID)
		pvid = vlan->vid;
	else if (pvid == vlan->vid)
		pvid = 0;

	dsa_switch_for_each_user_port(dp, ds) {
		ret = ar8236_egress_mode(ds, vlans, dp->index,
					 dp->index == port ? pvid :
					 priv->pvid[dp->index]);
		if (ret < 0) {
			NL_SET_ERR_MSG_MOD(extack,
					   "Unsupported mix of tagged and untagged VLANs");
			return ret;
		}
	}

	i = entry - vlans;
	old = priv->vlans[i];
	ret = ar8236_vtu_write(priv, vlan->vid, entry->members);
	if (ret)
		return ret;

	priv->vlans[i] = *entry;
	if (dsa_is_cpu_port(ds, port))
		return 0;

	priv->pvid[port] = pvid;
	ret = ar8236_port_apply_vlan(ds, port,
				     dsa_port_is_vlan_filtering(dsa_to_port(ds, port)));
	if (ret) {
		priv->vlans[i] = old;
		priv->pvid[port] = old_pvid;
		ar8236_vtu_write(priv, vlan->vid, old.members);
	}
	return ret;
}

static int ar8236_port_vlan_del(struct dsa_switch *ds, int port,
				const struct switchdev_obj_port_vlan *vlan)
{
	struct ar8236_priv *priv = ds->priv;
	struct ar8236_vlan *entry = NULL;
	int i, ret;

	for (i = 0; vlan->vid && i < AR8236_NUM_VLANS; i++)
		if (priv->vlans[i].vid == vlan->vid)
			entry = &priv->vlans[i];
	if (!entry || !(entry->members & BIT(port)))
		return 0;

	ret = ar8236_vtu_write(priv, vlan->vid, entry->members & ~BIT(port));
	if (ret)
		return ret;

	entry->members &= ~BIT(port);
	entry->untagged &= ~BIT(port);
	if (!entry->members)
		entry->vid = 0;
	if (dsa_is_cpu_port(ds, port))
		return 0;

	if (priv->pvid[port] == vlan->vid)
		priv->pvid[port] = 0;
	return ar8236_port_apply_vlan(ds, port,
				      dsa_port_is_vlan_filtering(dsa_to_port(ds, port)));
}

static struct ar8236_fdb *ar8236_fdb_find(struct ar8236_priv *priv,
					  const u8 *mac, int vid)
{
	struct ar8236_fdb *fdb;

	list_for_each_entry(fdb, &priv->fdb, list)
		if (ether_addr_equal(fdb->mac, mac) &&
		    (vid < 0 || fdb->vid == vid))
			return fdb;
	return NULL;
}

static int ar8236_port_fdb_add(struct dsa_switch *ds, int port,
			       const unsigned char *addr, u16 vid,
			       struct dsa_db db)
{
	struct ar8236_priv *priv = ds->priv;
	struct ar8236_fdb *fdb, *new;
	int ret;

	new = kzalloc(sizeof(*new), GFP_KERNEL);
	if (!new)
		return -ENOMEM;

	mutex_lock(&priv->fdb_mutex);
	ret = ar8236_atu_write(priv, addr, port, AR8236_ATU_OP_LOAD);
	if (ret) {
		kfree(new);
		goto out;
	}

	fdb = ar8236_fdb_find(priv, addr, vid);
	if (fdb) {
		kfree(new);
		list_del(&fdb->list);
	} else {
		fdb = new;
		ether_addr_copy(fdb->mac, addr);
		fdb->vid = vid;
	}
	/* Newest first: the head entry for a MAC is the one in hardware. */
	fdb->port = port;
	list_add(&fdb->list, &priv->fdb);
out:
	mutex_unlock(&priv->fdb_mutex);
	return ret;
}

static int ar8236_port_fdb_del(struct dsa_switch *ds, int port,
			       const unsigned char *addr, u16 vid,
			       struct dsa_db db)
{
	struct ar8236_priv *priv = ds->priv;
	struct ar8236_fdb *fdb, *left;
	int ret = 0;

	mutex_lock(&priv->fdb_mutex);
	fdb = ar8236_fdb_find(priv, addr, vid);
	/* The address may already have moved to another port. */
	if (!fdb || fdb->port != port)
		goto out;

	list_del(&fdb->list);
	left = ar8236_fdb_find(priv, addr, -1);
	ret = ar8236_atu_write(priv, addr, left ? left->port : port,
			       left ? AR8236_ATU_OP_LOAD : AR8236_ATU_OP_PURGE);
	if (ret)
		list_add(&fdb->list, &priv->fdb);
	else
		kfree(fdb);
out:
	mutex_unlock(&priv->fdb_mutex);
	return ret;
}

static int ar8236_port_fdb_dump(struct dsa_switch *ds, int port,
				dsa_fdb_dump_cb_t *cb, void *data)
{
	struct ar8236_priv *priv = ds->priv;
	u32 func0 = 0, func1 = 0, func2 = 0;
	int i, ret = 0;
	u8 mac[ETH_ALEN];

	mutex_lock(&priv->reg_mutex);
	for (i = 0; i < AR8236_ARL_ENTRY; i++) {
		/* The previous result is the search key for the next entry. */
		ret = ar8236_reg_write(priv, AR8236_REG_ATU_FUNC1, func1);
		if (!ret)
			ret = ar8236_reg_write(priv, AR8236_REG_ATU_FUNC2, func2);
		if (!ret)
			ret = ar8236_reg_write(priv, AR8236_REG_ATU_FUNC0,
					       (func0 & (AR8236_ATU_ADDR4 |
							 AR8236_ATU_ADDR5)) |
					       AR8236_ATU_BUSY |
					       AR8236_ATU_OP_GET_NEXT);
		if (!ret)
			ret = ar8236_busy_wait(priv, AR8236_REG_ATU_FUNC0,
					       AR8236_ATU_BUSY, &func0);
		if (!ret)
			ret = ar8236_reg_read(priv, AR8236_REG_ATU_FUNC1, &func1);
		if (!ret)
			ret = ar8236_reg_read(priv, AR8236_REG_ATU_FUNC2, &func2);
		if (ret || !(func2 & AR8236_ATU_STATUS))
			break;
		if (!(func2 & BIT(port)))
			continue;

		mac[0] = FIELD_GET(AR8236_ATU_ADDR0, func1);
		mac[1] = FIELD_GET(AR8236_ATU_ADDR1, func1);
		mac[2] = FIELD_GET(AR8236_ATU_ADDR2, func1);
		mac[3] = FIELD_GET(AR8236_ATU_ADDR3, func1);
		mac[4] = FIELD_GET(AR8236_ATU_ADDR4, func0);
		mac[5] = FIELD_GET(AR8236_ATU_ADDR5, func0);
		ret = cb(mac, 0, FIELD_GET(AR8236_ATU_STATUS, func2) ==
				 AR8236_ATU_STATUS_STATIC, data);
		if (ret)
			break;
	}
	mutex_unlock(&priv->reg_mutex);
	return ret;
}

static void ar8236_teardown(struct dsa_switch *ds)
{
	struct ar8236_priv *priv = ds->priv;
	struct ar8236_fdb *fdb, *tmp;

	list_for_each_entry_safe(fdb, tmp, &priv->fdb, list) {
		list_del(&fdb->list);
		kfree(fdb);
	}
}

static int ar8236_setup(struct dsa_switch *ds)
{
	struct ar8236_priv *priv = ds->priv;
	int ret, i;
	u32 val;

	dev_info(priv->dev, "Setup driver for AR8236\n");
	ret = ar8236_reg_write(priv, AR8236_REG_CTRL, AR8236_CTRL_RESET);
	if (ret)
		return ret;
	for (i = 0; i < 100; i++) {
		udelay(10);
		ret = ar8236_reg_read(priv, AR8236_REG_CTRL, &val);
		if (!ret && !(val & AR8236_CTRL_RESET))
			break;
	}
	if (i == 100)
		return -ETIMEDOUT;

	for (i = 0; i < 5; i++) {
		ar8236_phy_write_raw(priv, i, MII_ADVERTISE,
				      ADVERTISE_ALL | ADVERTISE_PAUSE_CAP |
				      ADVERTISE_PAUSE_ASYM);
		ar8236_phy_write_raw(priv, i, MII_BMCR,
				      BMCR_RESET | BMCR_ANENABLE);
		ar8236_phy_poll_reset(ds, i);
	}
	ar8236_reg_write(priv, 0x2c, 0x7e3f003f);
	ar8236_reg_write(priv, 0x4, 0x500);
	ret = ar8236_reg_read(priv, AR8236_REG_MIB_FUNC, &val);
	if (ret)
		return ret;
	ret = ar8236_reg_write(priv, AR8236_REG_MIB_FUNC, val | AR8236_MIB_EN);
	if (ret)
		return ret;
	ret = ar8236_reg_read(priv, AR8236_REG_CPU_PORT, &val);
	if (ret)
		return ret;
	ar8236_reg_write(priv, AR8236_REG_CPU_PORT, val | AR8236_CPU_PORT_EN);
	ar8236_reg_write(priv, AR8236_REG_FLOOD_MASK,
		BIT(0) << AR8236_REG_FLOOD_MASK_IGMP_DP_S |
		BIT(0) << AR8236_REG_FLOOD_MASK_BC_DP_S |
		BIT(0) << AR8236_REG_FLOOD_MASK_MC_DP_S |
		BIT(0) << AR8236_REG_FLOOD_MASK_UC_DP_S);

	/* Not fatal: standalone ports work without these tables. */
	ret = ar8236_vtu_op(priv, AR8236_VTU_OP_FLUSH);
	if (!ret)
		ret = ar8236_atu_op(priv, 0, 0, 0, AR8236_ATU_OP_FLUSH);
	if (ret)
		dev_warn(priv->dev, "failed to flush switch tables: %d\n", ret);

	for (i = 0; i < AR8236_PORTS; i++) {
		bool cpu = dsa_is_cpu_port(ds, i);
		bool user = dsa_is_user_port(ds, i);

		/* Standalone ports must not learn: the address table is shared,
		 * so an address seen on one port would misdirect or drop frames
		 * arriving on the other. The CPU port must not learn because
		 * frames the bridge floods in software carry the source address
		 * of a host behind a user port.
		 */
		ret = ar8236_reg_rmw(priv, AR8236_REG_PORT_CTRL(i),
				     AR8236_PORT_CTRL_LEARN |
				     AR8236_PORT_CTRL_STATE |
				     AR8236_PORT_CTRL_VLAN_MODE |
				     AR8236_PORT_CTRL_HEADER,
				     cpu ? AR8236_PORT_CTRL_HEADER |
					   AR8236_PORT_STATE_FORWARD :
					   AR8236_PORT_STATE_DISABLED);
		if (ret)
			return ret;

		ret = ar8236_reg_rmw(priv, AR8236_REG_PORT_VLAN2(i),
				     AR8236_PORT_VLAN2_VLAN_MODE |
				     AR8236_PORT_VLAN2_INGRESS |
				     AR8236_PORT_VLAN2_MEMBER,
				     FIELD_PREP(AR8236_PORT_VLAN2_MEMBER,
						cpu ? dsa_user_ports(ds) :
						user ? BIT(AR8236_CPU_PORT) : 0));
		if (ret)
			return ret;

		ret = ar8236_reg_write(priv, AR8236_REG_PORT_STATUS(i),
				       cpu ? AR8236_PORT_STATUS_LINK_UP |
					     AR8236_PORT_SPEED_100M |
					     AR8236_PORT_STATUS_TXMAC |
					     AR8236_PORT_STATUS_RXMAC |
					     AR8236_PORT_STATUS_DUPLEX :
					     AR8236_PORT_STATUS_LINK_AUTO);
		if (ret)
			return ret;
	}

	ds->assisted_learning_on_cpu_port = true;
	ds->ageing_time_min = AR8236_AGE_UNIT_MS;
	ds->ageing_time_max = AR8236_AGE_UNIT_MS * 0xffff;
	return 0;
}

static enum dsa_tag_protocol ar8236_get_tag_protocol(struct dsa_switch *ds, int port, enum dsa_tag_protocol mprot)
{
	return DSA_TAG_PROTO_QCA;
}

static void ar8236_phylink_get_caps(struct dsa_switch *ds, int port, struct phylink_config *config)
{
	config->mac_capabilities = MAC_10 | MAC_100 | MAC_ASYM_PAUSE | MAC_SYM_PAUSE;
	if (dsa_is_cpu_port(ds, port)) {
		__set_bit(PHY_INTERFACE_MODE_MII, config->supported_interfaces);
		/* The chip has no RGMII, but older OC200 DTBs declare it. */
		__set_bit(PHY_INTERFACE_MODE_RGMII, config->supported_interfaces);
	} else {
		__set_bit(PHY_INTERFACE_MODE_INTERNAL, config->supported_interfaces);
		__set_bit(PHY_INTERFACE_MODE_GMII, config->supported_interfaces);
	}
}

static const struct dsa_switch_ops ar8236_switch_ops = {
	.get_tag_protocol = ar8236_get_tag_protocol,
	.setup = ar8236_setup,
	.teardown = ar8236_teardown,
	.phy_read = ar8236_phy_read,
	.phy_write = ar8236_phy_write,
	.port_enable = ar8236_port_enable,
	.port_disable = ar8236_port_disable,
	.phylink_get_caps = ar8236_phylink_get_caps,
	.get_sset_count = ar8236_get_sset_count,
	.get_strings = ar8236_get_strings,
	.get_ethtool_stats = ar8236_get_ethtool_stats,
	.set_ageing_time = ar8236_set_ageing_time,
	.port_bridge_join = ar8236_port_bridge_join,
	.port_bridge_leave = ar8236_port_bridge_leave,
	.port_stp_state_set = ar8236_port_stp_state_set,
	.port_fast_age = ar8236_port_fast_age,
	.port_pre_bridge_flags = ar8236_port_pre_bridge_flags,
	.port_bridge_flags = ar8236_port_bridge_flags,
	.port_vlan_filtering = ar8236_port_vlan_filtering,
	.port_vlan_add = ar8236_port_vlan_add,
	.port_vlan_del = ar8236_port_vlan_del,
	.port_fdb_add = ar8236_port_fdb_add,
	.port_fdb_del = ar8236_port_fdb_del,
	.port_fdb_dump = ar8236_port_fdb_dump,
};

static int ar8236_probe(struct mdio_device *mdiodev)
{
	struct ar8236_priv *priv;
	struct dsa_switch *ds;
	int id1, id2, id;

	id1 = mdiobus_read_nested(mdiodev->bus, mdiodev->addr, MII_PHYSID1);
	id2 = mdiobus_read_nested(mdiodev->bus, mdiodev->addr, MII_PHYSID2);
	if (id1 < 0 || id2 < 0)
		return -ENODEV;
	id = (id1 << 16) | id2;
	if (id != AR8236_PHY_ID)
		return -ENODEV;

	priv = devm_kzalloc(&mdiodev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;
	priv->mib_stats = devm_kcalloc(&mdiodev->dev,
				      AR8236_PORTS * ARRAY_SIZE(ar8236_mibs),
				      sizeof(*priv->mib_stats), GFP_KERNEL);
	if (!priv->mib_stats)
		return -ENOMEM;
	priv->dev = &mdiodev->dev;
	priv->bus = mdiodev->bus;
	priv->sw_addr = mdiodev->addr;
	mutex_init(&priv->reg_mutex);
	mutex_init(&priv->fdb_mutex);
	INIT_LIST_HEAD(&priv->fdb);

	ds = devm_kzalloc(&mdiodev->dev, sizeof(*ds), GFP_KERNEL);
	if (!ds)
		return -ENOMEM;
	ds->dev = &mdiodev->dev;
	ds->num_ports = AR8236_PORTS;
	ds->priv = priv;
	ds->ops = &ar8236_switch_ops;
	ds->phylink_mac_ops = &ar8236_phylink_mac_ops;
	priv->ds = ds;
	dev_set_drvdata(&mdiodev->dev, ds);
	dev_info(&mdiodev->dev, "Atheros AR8236 switch ID 0x%08x\n", id);
	return dsa_register_switch(ds);
}

static void ar8236_remove(struct mdio_device *mdiodev)
{
	struct dsa_switch *ds = dev_get_drvdata(&mdiodev->dev);
	if (ds)
		dsa_unregister_switch(ds);
}

static const struct of_device_id ar8236_of_match[] = {
	{ .compatible = "qca,ar8236" },
	{ },
};
MODULE_DEVICE_TABLE(of, ar8236_of_match);

static struct mdio_driver ar8236_mdio_driver = {
	.probe = ar8236_probe,
	.remove = ar8236_remove,
	.mdiodrv.driver = {
		.name = "ar8236",
		.of_match_table = ar8236_of_match,
	},
};
mdio_module_driver(ar8236_mdio_driver);

MODULE_DESCRIPTION("Atheros AR8236 DSA switch driver");
MODULE_LICENSE("GPL");
