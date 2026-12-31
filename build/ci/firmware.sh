#!/bin/bash
set -euo pipefail

here=$(cd -- "$(dirname -- "$0")" && pwd)
repo=$(git -C "$here" rev-parse --show-toplevel)
bundle="$repo/build/kernel"
upstream=$(realpath "$1")
downloads=$(realpath "$2")
work=$(realpath -m "$3")
dist=$(realpath -m "$4")
linux=$(jq -r .linux.version "$upstream")
alpine=$(jq -r .alpine.version "$upstream")
branch=$(jq -r .alpine.branch "$upstream")
name="oc200-alpine-$alpine-linux-$linux"
src="$work/linux-$linux"
out="$work/kbuild"
jobs=${JOBS:-$(nproc)}

[ "$(uname -m)" = aarch64 ] || { echo "Use a native ARM64 runner" >&2; exit 1; }
mkdir "$work" "$dist"
sudo bash "$here/rootfs.sh" "$downloads/$(jq -r .alpine.file "$upstream")" "$branch" "$work"

tar -xJf "$downloads/$(jq -r .linux.file "$upstream")" -C "$work"
cp "$bundle/drivers/net/dsa/qca/"ar8236.[ch] "$src/drivers/net/dsa/qca/"
cp "$bundle/armada-3720-oc200.dts" "$src/arch/arm64/boot/dts/marvell/"
for patch in "$bundle"/patches/*.patch; do
    patch --batch --forward --fuzz=0 -p1 -d "$src" < "$patch" ||
        { echo "OC200 patch $(basename "$patch") needs updating for Linux $linux" >&2; exit 1; }
done

mkdir "$out"
cp "$bundle/oc200-alpine-full.config" "$out/.config"
"$src/scripts/config" --file "$out/.config" --set-str INITRAMFS_SOURCE "$work/erofs-initramfs.cpio"
# The base config uses PREEMPT_VOLUNTARY, which Linux 7.x no longer offers on arm64.
"$src/scripts/config" --file "$out/.config" --disable PREEMPT_VOLUNTARY --enable PREEMPT_LAZY
kmake=(make -C "$src" O="$out" ARCH=arm64 "CC=${KERNEL_CC:-ccache gcc}")
"${kmake[@]}" olddefconfig
# Check the resolved configuration: dependencies can override the input.
if grep -Eq '^CONFIG_(NET_SCHED|IFB)=[ym]$' "$out/.config"; then
    echo 'Unexpected traffic control or IFB support' >&2
    exit 1
fi
for symbol in MTD MTD_BLOCK MTD_SPI_NOR SPI_ARMADA_3700 SPI_SPIDEV SPI_CH341 DEVMEM DEVPORT \
    GPIO_SYSFS GPIO_CDEV MODULES KEXEC KEXEC_FILE HID USB_HID HIDRAW USB_KBD USB_MOUSE; do
    if grep -Eq "^CONFIG_${symbol}=[ym]$" "$out/.config"; then
        echo "Persistent firmware must not enable CONFIG_$symbol" >&2
        exit 1
    fi
done
for symbol in ARCH_MVEBU BLK_DEV_INITRD DEVTMPFS MSDOS_PARTITION PROC_FS SYSFS TMPFS IPV6 \
    MMC MMC_BLOCK MMC_SDHCI MMC_SDHCI_PLTFM MMC_SDHCI_XENON BLK_DEV_LOOP EROFS_FS EROFS_FS_ZIP EROFS_FS_ZIP_LZMA \
    EROFS_FS_BACKED_BY_FILE F2FS_FS F2FS_FS_XATTR F2FS_FS_SECURITY OVERLAY_FS ZRAM ZRAM_BACKEND_LZO \
    NET_DSA_AR8236 NET_DSA_TAG_QCA MVNETA MVMDIO SERIAL_MVEBU_CONSOLE \
    ARMADA_37XX_WATCHDOG IKCONFIG IKCONFIG_PROC CHR_DEV_SG \
    INET_DIAG INET_TCP_DIAG INET_UDP_DIAG UNIX_DIAG MACVLAN IPVLAN VXLAN PPPOE \
    TCP_CONG_BBR NF_FLOW_TABLE NF_FLOW_TABLE_INET NFT_FLOW_OFFLOAD \
    NFS_FS NFS_V3 NFS_V4 CIFS BLK_DEV_DM DM_CRYPT CRYPTO_AES CRYPTO_XTS \
    USBIP_CORE USBIP_HOST USBIP_VHCI_HCD \
    USB_XHCI_MVEBU USB_EHCI_HCD_ORION USB_STORAGE USB_UAS VFAT_FS EXFAT_FS NTFS3_FS \
    USB_PRINTER USB_VIDEO_CLASS SND_USB_AUDIO SND_PCM SND_RAWMIDI BT_HCIBTUSB BT_HCIBTUSB_MTK \
    WWAN PPP PPP_ASYNC \
    USB_SERIAL_CH341 USB_SERIAL_CP210X USB_SERIAL_FTDI_SIO USB_SERIAL_PL2303 USB_ACM \
    USB_RTL8152 USB_NET_AX8817X USB_NET_AX88179_178A USB_NET_CDC_MBIM USB_NET_QMI_WWAN \
    ATH9K_HTC RT2800USB RTL8XXXU RTW88_8812AU MT7601U MT76x2U MT7921U \
    LEDS_GPIO LEDS_TRIGGER_DISK KEYBOARD_GPIO INPUT_EVDEV PREEMPT_LAZY; do
    grep -qx "CONFIG_$symbol=y" "$out/.config" ||
        { echo "Linux $linux is missing required CONFIG_$symbol=y" >&2; exit 1; }
done
grep -Fxq "CONFIG_INITRAMFS_SOURCE=\"$work/erofs-initramfs.cpio\"" "$out/.config"
"${kmake[@]}" -j"$jobs" Image marvell/armada-3720-oc200.dtb
sh "$bundle/check-spi.sh" firmware "$out/arch/arm64/boot/dts/marvell/armada-3720-oc200.dtb"

# BusyBox modprobe expects this directory even with all board drivers built in.
sudo mkdir -p "$work/rootfs/lib/modules/$(cat "$out/include/config/kernel.release")"
mkdir -p "$work/store/upper" "$work/store/work"
# erofs-utils encodes LZMA extreme as 100 + preset. Linux allows 1 MiB pclusters.
sudo mkfs.erofs -z lzma,109 -C1048576 -Efragments,dedupe,ztailpacking \
    -L rootfs "$work/store/lower.erofs" "$work/rootfs" | tail -12
fsck.erofs --extract "$work/store/lower.erofs"
truncate -s "$(( (7631744 - 131072) * 512 ))" "$work/userdata.f2fs"
mkfs.f2fs -f -l userdata "$work/userdata.f2fs"
sload.f2fs -f "$work/store" "$work/userdata.f2fs"
fsck.f2fs -f "$work/userdata.f2fs"
check_fs() {
    local path=$1 type=$2 label=$3
    if [[ "$(blkid -p -s TYPE -o value "$path")" != "$type" ||
          "$(blkid -p -s LABEL -o value "$path")" != "$label" ]]; then
        echo "Unexpected filesystem type/label for $path (expected $type/$label)" >&2
        exit 1
    fi
}
check_fs "$work/store/lower.erofs" erofs rootfs
check_fs "$work/userdata.f2fs" f2fs userdata

image="$work/$name-emmc.img"
kernel="$out/arch/arm64/boot/Image"
dtb="$out/arch/arm64/boot/dts/marvell/armada-3720-oc200.dtb"
cp "$dtb" "$dist/oc200.dtb"
cp "$out/.config" "$dist/kernel.config"
cp "$work/alpine-packages.txt" "$dist/alpine-packages.txt"
python3 "$here/image.py" --commit "$(git -C "$repo" rev-parse HEAD)" --upstream "$upstream" \
    --dtb "$dtb" --kernel "$kernel" --rootfs "$work/store/lower.erofs" \
    --userdata "$work/userdata.f2fs" --image "$image" --manifest "$dist/build-manifest.json"

zstd -T2 -10 "$image" -o "$dist/$(basename "$image").zst"
zstd -T2 -10 "$kernel" -o "$dist/oc200-linux-$linux-Image.zst"
zstd -t "$dist/"*.zst
for asset in "$dist/"*; do
    [ "$(stat -c %s "$asset")" -lt "$((2 * 1024 * 1024 * 1024))" ] ||
        { echo "Asset exceeds GitHub's size limit: $asset" >&2; exit 1; }
done
(cd "$dist" && sha256sum ./* > "$work/SHA256SUMS.txt")
mv "$work/SHA256SUMS.txt" "$dist/"
