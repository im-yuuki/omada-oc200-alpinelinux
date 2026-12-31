# OC200 RAM recovery

This branch builds `oc200-recovery.bin`, a single TFTP image for the TP-Link
OC200. It runs in RAM. The web interface installs `OC200F2FS1` firmware,
updates the kernel and DTB, and resets the writable root overlay.

**Use a trusted network.** Recovery grants passwordless root SSH access and
opens the web interface on both Ethernet ports. Reboot after maintenance.

1. Download `oc200-recovery.bin` from the **OC200 RAM recovery** entry on
   [Releases](https://github.com/im-yuuki/omada-oc200-alpinelinux/releases).
2. Follow the [single-file boot instructions](build/recovery/README.md#boot).
3. Open the dashboard at the DHCP address on `swp1` or `http://172.16.0.100/`
   on `swp2`. See the [installation guide](docs/guides/GUIDE-RECOVERY.md)
   for file selection and data-loss warnings.

## Documentation

- [Recovery build, networking and installation log](build/recovery/README.md)
- [Persistent Alpine firmware on main](https://github.com/im-yuuki/omada-oc200-alpinelinux/blob/main/README.md)
- [Normal boot and eMMC layout](docs/guides/GUIDE-NORMAL-BOOT.md)
- [Engineering notes](docs/notes/README.md)
- [Advanced SPI-NOR maintenance](build/recovery/BOOTLOADER.md) — separate from web flashing
