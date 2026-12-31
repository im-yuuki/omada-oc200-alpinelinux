# OC200 kernel sources

Read the [firmware and recovery policy](../../docs/notes/FIRMWARE-RECOVERY.md)
before porting changes between branches. Only recovery enables SPI-NOR access.

`build/ci/firmware.sh` combines these files with an upstream Linux tree. It
does not use any other kernel source.

| Path | Purpose |
| --- | --- |
| `oc200-alpine-full.config` | Input config; CI runs `olddefconfig` on it |
| `armada-3720-oc200.dts` | Board DTS |
| `drivers/net/dsa/qca/` | AR8236 DSA driver |
| `patches/` | Changes to upstream files, applied in name order without fuzz |

Patches: AR8236 Kconfig and Makefile entries (0001, 0002), eMMC activity on the
system LED (0003), DTB Makefile entry (0004), and MII support for Armada 3700
in `mvneta` (0005).

The DTS uses MII for the switch link, so its DTB needs a kernel with patch
0005. Install both files from the same build.

## Changing the config

Edit `oc200-alpine-full.config`. Drivers must be built in (`=y`): the image has
an empty `/lib/modules/<kernel-release>` directory for BusyBox modprobe.
CI sets the initramfs path and `PREEMPT_LAZY`, and fails
if a required option is missing. Each build publishes its resolved config as
`kernel.config`.

The kernel must fit between LBA `0x400` and `0x20000` (66,584,576 bytes), and
the DTB in 25 sectors (12,800 bytes).

## Moving to another kernel series

Set `LINUX_SERIES` in `build/ci/upstream.py`, then check that the patches apply
and verify the resolved config against the required built-in drivers.

Use `kernel.config` from the firmware artifact to inspect the effective settings.
