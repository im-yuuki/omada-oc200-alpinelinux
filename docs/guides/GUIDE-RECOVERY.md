# OC200 recovery and installation guide

## Partitionless installation and factory reset

Use the [single-file RAM recovery](https://github.com/im-yuuki/omada-oc200-alpinelinux/blob/recovery/build/recovery/README.md)
with `OC200F2FS1` support. Older web writers expect an MBR and cannot install
this layout. The single-file recovery has passwordless root SSH and an open
web UI. Boot it on a trusted network.

1. Back up your files off-board. Changing the layout requires **Full eMMC**
   and erases existing data. A kernel-only update leaves an old disk partitioned.
2. Select the `.img.zst` or raw `.img` in recovery. Reboot after completion.
   Do not restore an old kernel on the new layout: its initramfs expects p1/p2.
3. Factory reset removes only `upper/` and `work/`. It preserves `lower.erofs`,
   DTB, kernel and SPI-NOR. The next boot restores the default Alpine login.

## Alternative: older RAM recovery over SSH

Two ways to boot over TFTP without writing the kernel or DTB to eMMC:

- **Trial boot:** a new kernel with the Alpine system already on eMMC. Use it
  to test a build before installing it.
- **RAM recovery:** a separate system in RAM. Use it to install or repair.

See the [normal boot guide](GUIDE-NORMAL-BOOT.md) for the serial console and
the eMMC layout.

## Files

From the [release](https://github.com/im-yuuki/omada-oc200-alpinelinux/releases) you want to install:

| File | Purpose |
|---|---|
| `oc200-linux-*-Image.zst` | kernel |
| `oc200.dtb` | DTB; always use it with the kernel of the same release |
| `oc200-alpine-*-emmc.img.zst` | full eMMC image |
| `build-manifest.json`, `SHA256SUMS.txt` | sizes and hashes |

CI does not build the RAM recovery system. These older files are still needed:

| File | Purpose |
|---|---|
| [`oc200-recovery-initramfs.uImage.zst`](https://github.com/im-yuuki/omada-oc200-alpinelinux/releases/download/beta2-data/oc200-recovery-initramfs.uImage.zst) | RAM recovery system |
| [`oc200-linux-6.18.59-Image.zst`](https://github.com/im-yuuki/omada-oc200-alpinelinux/releases/download/beta2-data/oc200-linux-6.18.59-Image.zst) | kernel it was made with |
| [`oc200-patched.dtb`](https://github.com/im-yuuki/omada-oc200-alpinelinux/raw/cdf3c9d5682dca7d435f62cc42e0082aac119584/release/beta2/oc200-patched.dtb) | DTB for that kernel |
| [`tftp_compat_server.py`](https://github.com/im-yuuki/omada-oc200-alpinelinux/raw/cdf3c9d5682dca7d435f62cc42e0082aac119584/tools/oc200-rfc2217/tftp_compat_server.py) | TFTP server |

Keep local copies. Check and unpack the downloads:

```sh
sha256sum -c SHA256SUMS.txt
zstd -d oc200-*.zst
```

SHA-256 of the unpacked recovery files:

```text
0d488e66bcb0fc50ca02e1e51de2c85dc7c4883a92e5fff71e4cc992a21b8af2  oc200-linux-6.18.59-Image
9b9955f746ffe2fba8d8f698876af4cedbed0adf1a6f08dd54819d549aeeb42b  oc200-patched.dtb
3e92f81a46030a28bd0c0bfdda0b5022c17312c876feb009a2e14fdc3a5ae950  oc200-recovery-initramfs.uImage
fa47cf4f655625e48518b590c2d2ea5d0b50ae54974fa4dbc6ca54432ddcba2b  tftp_compat_server.py
```

## Step 1 — start the TFTP server

The board's U-Boot does not work with `tftpd-hpa` or `dnsmasq`; it repeats
`T #` forever. Use `tftp_compat_server.py`:

```sh
mkdir -p tftp-root
cp oc200-linux-*-Image oc200.dtb oc200-patched.dtb \
   oc200-recovery-initramfs.uImage tftp-root/
sudo python3 tftp_compat_server.py --bind <YOUR-LAN-IP> --port 69 \
  --root ./tftp-root
```

Transfers run at about 512 KiB/s, so a kernel takes about two minutes.

Stop autoboot with **Ctrl-B** and set addresses for your network:

```text
setenv ipaddr 192.168.12.240
setenv serverip <YOUR-LAN-IP>
setenv netmask 255.255.255.0
ping ${serverip}
```

## Step 2 — trial boot (existing installations)

This needs an Alpine system from this project on eMMC. It uses that system and
its data as usual, but does not change the installed kernel or DTB.

```text
tftpboot 0x05000000 oc200-linux-7.3.11-Image
tftpboot 0x04f00000 oc200.dtb
setenv bootargs 'console=ttyMV0,115200 earlycon=ar3700_uart,0xd0012000 rdinit=/init rw'
booti 0x05000000 - 0x04f00000
```

Run the [system checks](GUIDE-NORMAL-BOOT.md#check-the-system). If something
fails, power-cycle to return to the installed kernel.

## Step 3 — boot RAM recovery

```text
tftpboot 0x05000000 oc200-linux-6.18.59-Image
tftpboot 0x20000000 oc200-recovery-initramfs.uImage
setenv initrd_size ${filesize}
tftpboot 0x04f00000 oc200-patched.dtb
setenv bootargs console=ttyMV0,115200 earlycon=ar3700_uart,0xd0012000 rdinit=/init loglevel=7
booti 0x05000000 0x20000000:${initrd_size} 0x04f00000
```

Do not pair the 6.18.59 kernel with the new `oc200.dtb`: Ethernet will not work.

Log in with SSH as `root` / `alpine`, using the board's DHCP address. Use a
trusted network because the password is public. Check that nothing on eMMC is
mounted; this must print nothing:

```sh
ssh root@<board-ip> 'grep mmcblk0 /proc/mounts; losetup -a | grep mmcblk0'
```

## Step 4 — write to eMMC

### Update only the kernel and DTB

This keeps the installed Alpine system and all data. First save the current
kernel and DTB so you can go back:

```sh
ssh root@<board-ip> 'dd if=/dev/mmcblk0 bs=512 skip=896 count=130176' > old-boot.bin
```

Write both files from the same release:

```sh
ssh root@<board-ip> 'dd of=/dev/mmcblk0 bs=512 seek=896 conv=fsync' < oc200.dtb
ssh root@<board-ip> 'dd of=/dev/mmcblk0 bs=512 seek=1024 conv=fsync' \
  < oc200-linux-7.3.11-Image
```

Read them back and compare with the originals:

```sh
for item in "896 oc200.dtb" "1024 oc200-linux-7.3.11-Image"; do
  set -- $item
  size=$(stat -c %s "$2")
  ssh -n root@<board-ip> "dd if=/dev/mmcblk0 bs=512 skip=$1 count=$(( (size + 511) / 512 ))" |
    head -c "$size" | cmp - "$2" && echo "$2 OK"
done
```

To go back, boot RAM recovery and write the saved copy:

```sh
ssh root@<board-ip> 'dd of=/dev/mmcblk0 bs=512 seek=896 conv=fsync' < old-boot.bin
```

### Install the full image

This replaces the eMMC layout and **erases all user data**. Use it for a
first installation or to get the new Alpine base system.

```sh
ssh root@<board-ip> 'dd of=/dev/mmcblk0 bs=4M conv=fsync' < oc200-alpine-<version>-emmc.img
ssh root@<board-ip> 'dd if=/dev/mmcblk0 bs=1M' | head -c 3907452928 | sha256sum
```

Compare the result with `image.sha256` in `build-manifest.json`.

The recovery system also has a web page for writing images. It was made for
older builds and warns that newer kernels and DTBs have the wrong size, so
this guide uses SSH.

Then reboot and follow the [normal boot guide](GUIDE-NORMAL-BOOT.md).

## Safety rules

- Write only to `/dev/mmcblk0`. Never write to `mmcblk0boot0`, `mmcblk0boot1`,
  RPMB or SPI-NOR.
- Never run `mmc write`, `sf write` or `sf erase` in U-Boot.
- Write only from RAM recovery, with no eMMC partition mounted.
