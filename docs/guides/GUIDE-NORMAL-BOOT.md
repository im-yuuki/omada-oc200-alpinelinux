# OC200 normal boot guide

This guide assumes that a CI image is installed on the eMMC. If it is not, use
the [recovery and installation guide](GUIDE-RECOVERY.md) first.

## Layout

| Region | eMMC LBA (512 B) | Content |
|---|---|---|
| Layout marker | 0 | `OC200F2FS1`, no MBR or GPT |
| DTB | 0x380 (896) | `oc200.dtb`, up to 25 sectors |
| Kernel | 0x400 (1024) | `oc200-linux-*-Image`, up to 0x1fc00 sectors |
| F2FS (`userdata`) | 0x20000 (131072) | `lower.erofs`, `upper/` and `work/` |

Exact sizes and hashes are in the release's `build-manifest.json`.
The initramfs maps `/dev/mmcblk0` at a 64 MiB offset with `losetup` to skip
the boot area. Never format or mount the whole device directly. The EROFS
file supplies the read-only lower layer of `/`. The kernel mounts it directly
with `CONFIG_EROFS_FS_BACKED_BY_FILE=y`, leaving only the F2FS loop mapping
on a fresh boot. The patched U-Boot can keep its old `root=` argument: `/init`
selects the layout from the disk header.

## Serial console

- 115200 baud, 8N1, no flow control. Press **Ctrl-B** to stop autoboot at
  `Marvell>>`.
- The board UART runs at 2.5 V. Use a level shifter and check TX, RX and GND
  before wiring. Never connect a 5 V signal.

## Boot from eMMC

Stock U-Boot reads only part of the kernel, so set the boot commands by hand:

```text
setenv loadkernel 'mmc dev 0; mmc read ${kernel_addr} 0x400 0x1fc00'
setenv loadfdt 'mmc dev 0; mmc read ${fdt_addr} 0x380 0x19'
setenv bootargs 'console=ttyMV0,115200 earlycon=ar3700_uart,0xd0012000 rdinit=/init rw'
run loadfdt
run loadkernel
booti ${kernel_addr} - ${fdt_addr}
```

These settings are lost at power-off. The development board boots by itself
because it uses a [patched bootloader](../../bootloader/README.md).
That is not part of installation and can brick the board.

Never run `mmc write` or `sf write` from this prompt.

## Check the system

Log in as `root` / `alpine` over serial, or SSH to the address from DHCP.

```sh
uname -r                     # matches the release, for example 7.3.11
grep ' / overlay ' /proc/mounts
losetup -a                   # F2FS mapping starts at byte 67108864
touch /etc/.probe && rm /etc/.probe   # /etc is writable
rc-status -a                 # swclock, syslog, networking, sshd, ntpd and crond are started
rc-update show shutdown      # killprocs is registered
ip -br addr                  # a cabled swp1 or swp2 has a DHCP address
free -m                      # zero swap on a fresh installation
dmesg | grep -iE 'ar8236|mvneta|mmc'
```

Also try each Ethernet port and the USB port. Reboot once and check that
changes in `/etc` are still there.

To check for frame loss when the board sends, use the
[Ethernet test](../notes/OC200_AR8236_IPERF_INVESTIGATION.md#miirgmii-mismatch--2026-12-30).

If the board does not boot, use the [recovery guide](GUIDE-RECOVERY.md).
