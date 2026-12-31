# Install or restore Alpine on the OC200

Boot `oc200-recovery.bin` over TFTP, then use the web interface to install
firmware, update the kernel or reset the writable overlay. The recovery image
runs in RAM. **Never flash `oc200-recovery.bin` to eMMC or SPI-NOR.**

Use a trusted network. Recovery provides passwordless root SSH and an
unauthenticated web interface. Anyone who can reach the device can erase it.

## Choose the files

Download the **OC200 RAM recovery** asset `oc200-recovery.bin` from
[Releases](https://github.com/im-yuuki/omada-oc200-alpinelinux/releases).
Put only that file in your TFTP server's root directory. If using an Actions
artifact, extract the ZIP first. For build instructions see the
[recovery branch](https://github.com/im-yuuki/omada-oc200-alpinelinux/blob/recovery/build/recovery/README.md).

Keep the [firmware files](https://github.com/im-yuuki/omada-oc200-alpinelinux/releases/latest)
on the computer running your browser. Check that `build-manifest.json` lists
`OC200F2FS1`. Choose one operation:

| Operation | Files to select | What changes |
| --- | --- | --- |
| Full eMMC | `oc200-alpine-*-emmc.img.zst` or raw `.img` | Replaces the system and **erases user data**. Use for first installation. |
| Boot area | `oc200-linux-*-Image.zst` or raw `Image`, plus `oc200.dtb` from the same build | Replaces kernel and DTB. Keeps Alpine, packages and settings. |
| Factory reset | None | Deletes `upper/` and `work/`. Restores the installed Alpine base and default login. |

Boot area updates and factory reset require an existing `OC200F2FS1` system.
The web interface accepts `.zst` files up to 192 MiB. For larger compressed
files, decompress with `zstd -d` before upload. The writer checks headers and
sizes only. It does not verify checksums or read the written image back.

## Boot recovery

[Check the UART connection and logic level](GUIDE-NORMAL-BOOT.md#serial-console)
before wiring. Use 115200 baud, 8N1, no flow control. Press **Ctrl-B** during
autoboot to reach `Marvell>>`. Substitute
an unused board IP and your computer's TFTP server IP on the same subnet:

```text
setenv ipaddr 192.168.12.6
setenv serverip 192.168.12.22
setenv netmask 255.255.255.0
tftpboot 0x04ff0000 oc200-recovery.bin
```

Wait for a successful transfer. The DTB starts at the load address and the
kernel starts 64 KiB later. Use these exact addresses in this order:

```text
setenv bootargs 'console=ttyMV0,115200 earlycon=ar3700_uart,0xd0012000 rdinit=/init loglevel=6'
booti 0x05000000 - 0x04ff0000
```

## Open the dashboard

- **swp1:** use the DHCP address printed on serial, or check `ip addr show dev swp1` for DHCPv4 and SLAAC addresses.
- **swp2:** set your computer to `172.16.0.22/24` and open `http://172.16.0.100/`. IPv6: `http://[fc00::100]/`.

Fresh firmware uses the same network defaults. Recovery SSH host keys are
temporary and differ from those of the installed system.

## Write or reset

1. Back up your data off-board. **Download boot area** saves the first 64 MiB
   only. It excludes `lower.erofs`, user data and the separate SPI-NOR chip.
2. For an installation or update, select the target and files, then click
   **Flash**. For a reset, click **Factory reset**. Both actions begin immediately.
3. Keep power and networking connected. Watch **Installation Log** and wait
   for completion. If interrupted, clear the incomplete upload and repeat the
   operation before rebooting. Cancelling does not undo writes.
4. Download any logs you need, click **Reboot**, then follow the
   [normal boot guide](GUIDE-NORMAL-BOOT.md). Change the initial `root` password
   with `passwd` after a full installation or reset.

The web writer targets the eMMC user area. U-Boot and device information on
SPI-NOR, the eMMC boot partitions and RPMB remain untouched.
