# Alpine Linux on the TP-Link OC200

**Recovery branch:** [Build and boot the single-file RAM recovery image](build/recovery/README.md).
This image provides unrestricted root access over SSH, serial and a web interface
for maintenance. Anyone who can reach the board can overwrite its eMMC.
The persistent firmware below has a separate build and login policy.

Run Alpine Linux on the TP-Link Omada OC200 as a small ARM64 Linux system.
This is an independent firmware port for the **Marvell Armada 3720 / Atheros
AR8236** board, not an Omada Controller upgrade or an official TP-Link
firmware. The tested unit reports **Product Version 1.0**; other revisions
are not verified.

- **Persistent Alpine:** a read-only EROFS base and writable F2FS overlay on
  eMMC. Configuration and packages installed with `apk` survive reboot.
- **Linux 7.3 LTS** with the drivers the board needs built in.
- **Two Ethernet ports:** `swp1` and `swp2`, 10/100 Mbps, separate by default.
  They can be bridged, with VLAN support.

## Get the firmware

Download the newest build from [Releases](https://github.com/im-yuuki/omada-oc200-alpinelinux/releases). The current one has
Alpine 3.25.1 and Linux 7.3.11. Builds pass automated checks but are not tested
on a board before release.

To build it yourself, open **Actions → Build OC200 firmware → Run workflow**.
See the [build guide](docs/guides/GUIDE-CI-BUILD.md).

## Install

You need a serial adapter with a level shifter for the board's **2.5 V UART**,
and a computer on the same network to serve files over TFTP.

1. Back up the board. Installing the full image **erases the eMMC user area**.
2. Follow the [recovery and installation guide](docs/guides/GUIDE-RECOVERY.md).
   Try the new kernel over TFTP before writing it.
3. Boot from eMMC with the [normal boot guide](docs/guides/GUIDE-NORMAL-BOOT.md).
4. Log in as `root` with password `alpine` over serial or SSH, and change the
   password with `passwd`.

Do not upload the image through the stock Omada firmware updater, and do not
write SPI-NOR, the eMMC boot partitions or RPMB.

## Status

Earlier builds lost about 3% of the frames sent by the board. Linux 7.3.11
builds include a fix for the suspected cause, but no result on hardware has
been recorded yet. See the
[Ethernet investigation](docs/notes/OC200_AR8236_IPERF_INVESTIGATION.md) and the
[switch driver notes](docs/notes/OC200_AR8236_DSA.md).

When reporting a problem, include the board revision, the release name, and the
relevant serial or network logs. Remove device IDs and credentials first.

## Source and licensing

[`build/ci/`](build/ci/) builds the image from upstream Linux and Alpine.
[`build/kernel/`](build/kernel/BUILD_CONFIG.md) has the board DTS, switch driver
and kernel patches. The DTS derives from Marvell's Armada 3720 reference work;
the AR8236 driver draws on TP-Link's vendor GPL sources. See the source file
headers for attribution and licensing. There is no repository-wide license
declaration.
