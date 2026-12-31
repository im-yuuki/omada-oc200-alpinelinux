# OC200 RAM recovery

`oc200-recovery.bin` combines the board device tree, ARM64 Linux 7.3.11 and
an embedded Alpine initramfs. It boots from RAM without an installed system.
It is **only for TFTP**. Never write the bundle to eMMC or SPI-NOR.

**Everyone with network access to the board has root access.** Both network
ports are enabled. Serial and SSH have no password, and the web UI has no
login or session code. Use a trusted maintenance network. Reboot after use.

## Build

Push changes to `build/recovery/`, `build/kernel/` or `.github/workflows/recovery.yml`
on `main` to trigger **Build OC200 RAM recovery**.
Include `[publish-recovery]` in the pushed tip commit message to publish a
prerelease after the smoke test. Ordinary pushes only upload artifacts.
Manual runs on `main` can also publish by selecting the `publish` input.
Download the artifact
after the QEMU smoke test passes. The separate firmware workflow builds the
persistent eMMC system.

For a local build on Linux with Docker, install the tools listed in the
[workflow](../../.github/workflows/recovery.yml). On x86-64 also install
`gcc-aarch64-linux-gnu` and export `CROSS_COMPILE=aarch64-linux-gnu-`.
From the repository root:

```sh
work=$(mktemp -d)
build/recovery/rootfs.sh "$work"
curl -fSL https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-7.3.11.tar.xz -o "$work/linux.tar.xz"
bash build/recovery/image.sh "$work" "$work/linux.tar.xz"
python3 build/recovery/smoke.py "$work/oc200-recovery.bin"
```

## Boot

Verify the download with `sha256sum -c SHA256SUMS.txt` and put only
`oc200-recovery.bin` in the TFTP root. If using an Actions artifact, extract
the ZIP first. [Check the UART logic level](../../docs/guides/GUIDE-NORMAL-BOOT.md#serial-console)
before wiring. Stop U-Boot with Ctrl-B on the serial console (115200 8N1).
Adjust the IPs below. Check that the transfer completes before continuing.

```text
setenv ipaddr 192.168.12.6
setenv serverip 192.168.12.22
setenv netmask 255.255.255.0
tftpboot 0x04ff0000 oc200-recovery.bin
setenv bootargs 'console=ttyMV0,115200 earlycon=ar3700_uart,0xd0012000 rdinit=/init loglevel=6'
booti 0x05000000 - 0x04ff0000
```

The first 64 KiB hold the DTB and padding. The kernel starts 64 KiB later.
Passing the TFTP address as the first argument to `booti` produces a bad
ARM64 magic error. Leave the middle argument as `-`. No `saveenv` is needed.

Linux configures the ports independently of U-Boot:

- `swp1`: DHCPv4 and IPv6 SLAAC. Check the address on serial.
- `swp2`: `172.16.0.100/24` and `fc00::100/64`. For a direct connection set
  the computer to `172.16.0.22/24`, then open `http://172.16.0.100/` or run
  `ssh root@172.16.0.100`. The IPv6 URL is `http://[fc00::100]/`.
Recovery host keys are temporary. Verify changed keys on serial before trusting
them. Rebooting discards RAM state, including logs, but not writes to eMMC.

## Web recovery

The dashboard shows addresses, link counters, memory, switch statistics,
partitions, eMMC health data, kernel messages and recovery events.

Download the first 64 MiB before changing anything. This saves the layout
header, kernel and DTB. Back up the Alpine base and user data separately.

Recovery supports the partitionless `OC200F2FS1` layout. For a first
installation, back up your data and select Full eMMC. The
writer checks the incoming layout, so the existing disk can also be blank.

- **Kernel and DTB:** select `Image` or `Image.zst` and the matching raw
  `oc200.dtb` from one partitionless firmware build. This requires an existing
  `OC200F2FS1` installation.
- **Full eMMC:** select `.img` or `.img.zst`. This overwrites the user area,
  including the layout header, kernel, DTB, Alpine base and user data. SPI-NOR,
  eMMC boot partitions and RPMB are separate and remain untouched.

The writer checks sizes and headers and streams 4 MiB chunks. Compressed files
up to 192 MiB are staged in RAM and decoded once to validate the output size,
then decoded to disk. For larger files decompress on the computer first.
There is no manifest, SHA-256 or readback step. The writer does not preflight
capacity, mounts or swap. Ensure the eMMC user area is unused and fits the CI
image (7,631,744 sectors of 512 bytes). Trailing sectors remain untouched.
The writer only opens `/dev/mmcblk0` (eMMC user area).
The OC200 stores U-Boot on separate SPI-NOR. Neither web flash mode writes
U-Boot. [Advanced SPI-NOR maintenance](BOOTLOADER.md) requires a root shell.
Anyone with network access to passwordless SSH has that capability.

Writes are not atomic. If interrupted, keep power on, clear the pending upload
and repeat the entire operation. Cancelling cannot undo written bytes. Wait for
Flash complete before rebooting. Do not run other disk operations over SSH
while using the web writer.

## Installation Log

The dashboard polls `/run/oc200-events` through the recovery API every second.
Compressed uploads report transfer to RAM separately from writes to eMMC.
Write progress advances after each synced block (16 MiB when decompressing,
4 MiB for raw uploads). Rates and ETA use the average since the phase began.
For raw files this includes network transfer time.

Scroll up to pause automatic scrolling. Copy, download or clear the displayed
history from the log panel. Up to 1,500 recent entries survive page reloads;
download `oc200-install.log` before rebooting to keep them.

## Factory reset

Reset checks the first sector for `OC200F2FS1` followed by 502 zero bytes.
It maps F2FS at 64 MiB with a temporary loop device and requires a regular
`lower.erofs` file at the filesystem root.

Factory reset immediately deletes only `upper/` and `work/` from F2FS.
This removes installed packages, settings, passwords and files in the writable
root overlay. The Alpine base and other files survive. The next
boot recreates the overlay with the installed Alpine base and its default login.
This does not restore Omada firmware. Reboot after the operation completes.

## Testing

QEMU checks the embedded kernel and userspace on a virtual machine with two
virtual NICs. It substitutes a virtual DTB and has no eMMC. Test TFTP, serial,
both physical ports and backup on the actual board before attempting writes.
