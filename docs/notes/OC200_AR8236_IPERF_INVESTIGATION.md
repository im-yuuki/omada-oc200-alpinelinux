# OC200 Ethernet performance

## Bidirectional TCP test (2026-12-31)

The OC200 ran `iperf3 -c 192.168.12.3 --bidir` for 10 seconds. Both senders
reported **zero TCP retransmissions** in every interval.

| Direction | Sender MiB | Sender Mbps | Receiver MiB | Receiver Mbps |
| --- | ---: | ---: | ---: | ---: |
| From OC200 (TX-C) | 109 | 91.7 | 109 | 91.1 |
| To OC200 (RX-C) | 110 | 92.5 | 109 | 91.2 |

The report did not identify the Ethernet port or firmware revision. This
single run cannot establish performance on both ports, measure UDP loss,
or isolate the effect of the MII configuration.

## CPU link and clocking

The [AR8236 switch](OC200_AR8236_DSA.md) supports 10/100 Ethernet. Its CPU
port supports MII and RMII. The [device tree](../../build/kernel/armada-3720-oc200.dts)
sets both ends of the link to `phy-mode = "mii"` at 100 Mbps full duplex.
Deploy the kernel and DTB together.

The [switch driver](../../build/kernel/drivers/net/dsa/qca/ar8236.c) writes
`0x500` to register `0x4` to select MII PHY mode. The switch supplies TXCLK
and samples the SoC's transmit data against it. Selecting RGMII on the SoC
would use a different transmit clock and could cause frame errors at switch
port 0. The [mvneta patch](../../build/kernel/patches/0005-mvneta-armada3700-mii.patch)
clears the RGMII bit and sets bits 28–30 of register `0x243c` for MII.
The function of those three bits is undocumented.

## Repeat the test

Install `iperf3` with `apk add iperf3` on the OC200. Run `iperf3 -s` on a wired peer. On the OC200, replace the example address
with the peer's address and check which port the route uses. Test `swp1`
and `swp2` separately and record the firmware revision with each result.

```sh
peer=192.168.12.3
ip route get "$peer"
ethtool swp1  # Use swp2 if that is the active port.
ethtool eth0
iperf3 -c "$peer" -t 10
iperf3 -c "$peer" -t 10 -R
iperf3 -c "$peer" -t 10 --bidir
```

For UDP loss, run `iperf3 -c "$peer" -u -b 40M -l 1200 -t 10` in each
direction, adding `-R` for traffic to the OC200.

## Check switch counters

Take snapshots immediately before and after each run:

```sh
ethtool -S eth0 | grep -E 's00_p00_Rx(FcsErr|AlignErr|TooLong|OverFlow)'
ethtool -S swp1 | grep -E 'RxPause|TxPause|TxUnderRun'
```

Use `swp2` for the second port. The `s00_p00_` counters cover switch port 0:
its receive errors apply to traffic **from** the OC200. The driver accumulates
clear-on-read counters on demand. Long intervals risk counter wrap or
saturation. An MDIO read failure leaves the cached total unchanged, so check
the kernel log for warnings before interpreting a zero delta. Counter
reporting still needs hardware verification.
