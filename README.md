# Alpine Linux on the TP-Link OC200

Run Alpine Linux on the TP-Link Omada OC200 as a small ARM64 Linux system.
This is an independent firmware port for the **Marvell Armada 3720 / Atheros
AR8236** board, not an Omada Controller upgrade or an official TP-Link
firmware. The tested unit reports **Product Version 1.0**; other revisions
are not verified.

- **Persistent Alpine:** one F2FS filesystem on partitionless eMMC holds
  `lower.erofs` and the writable overlay. Factory reset clears the overlay.
- **Linux 7.3 LTS** with the drivers the board needs built in.
- [USB peripheral support](build/kernel/BUILD_CONFIG.md#usb-peripherals) includes
  storage, networking, serial adapters, audio, printers and UVC cameras. Some adapters need
  additional firmware packages.
- **Two 10/100 Ethernet ports:** `swp1` uses DHCP and SLAAC. `swp2` has
  `172.16.0.100/24` and `fc00::100/64` for direct access.
- **Reset button:** release within 15 seconds to reboot. Holding for more
  than 15 and up to 60 seconds erases the writable overlay on restart.
  Hold longer than 60 seconds to cancel before releasing.

## Get the firmware

Download the [persistent firmware](https://github.com/im-yuuki/omada-oc200-alpinelinux/releases/latest)
and `oc200-recovery.bin` from the **OC200 RAM recovery** entry in
[Releases](https://github.com/im-yuuki/omada-oc200-alpinelinux/releases).
The firmware manifest identifies the partitionless layout as `OC200F2FS1`.

Both images build from `main`. Changes to `build/ci/` trigger the
[firmware workflow](docs/guides/GUIDE-CI-BUILD.md), changes to `build/recovery/`
trigger the [recovery workflow](build/recovery/README.md#build), and changes to
`build/kernel/` trigger both. You can also run either workflow from **Actions**.

## Install

You need a USB-to-UART adapter and a computer serving files over TFTP.
Before connecting, [check the UART voltage](docs/guides/GUIDE-NORMAL-BOOT.md#serial-console):
the SoC side uses 1.8 V, and the header may have a level shifter.

1. Back up the board. Installing the full image **erases the eMMC user area**.
2. Follow the [recovery and installation guide](docs/guides/GUIDE-RECOVERY.md).
   Boot `oc200-recovery.bin` over TFTP and flash the `.img.zst` in the web UI.
3. Boot from eMMC with the [normal boot guide](docs/guides/GUIDE-NORMAL-BOOT.md).
4. Log in as `root` with password `alpine` over serial or SSH, and change the
   password with `passwd`.

Do not upload the image through the stock Omada firmware updater, and do not
write SPI-NOR, the eMMC boot partitions or RPMB.

## Status

As of 2026-12-31, the persistent firmware is considered **stable** on the
tested OC200.
In a 10-second bidirectional TCP test, receivers measured 91.1 Mbps from the
OC200 and 91.2 Mbps to it. Neither sender reported retransmissions. See the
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
