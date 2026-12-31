#!/bin/bash
# Use a fresh work directory. Reusing it relinks a changed initramfs.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
bundle=$here/../kernel
work=$(realpath "${1:?work directory with recovery.cpio}")
archive=$(realpath "${2:?linux-7.3.11.tar.xz}")
cd "$work"
cpio -it < recovery.cpio > recovery.files
for item in init bin/sh www/index.html; do
    grep -Fxq "$item" recovery.files || grep -Fxq "./$item" recovery.files || exit 1
done
echo "8113b22d40f3b971283e134e5c666b3ad7f3874d9c1e9bbc0356ca3ff6cfc65e  $archive" | sha256sum -c -
if [ ! -e src/Makefile ]; then
    mkdir unpack
    tar -xJf "$archive" -C unpack --strip-components=1
    mv unpack src
fi
for patch in "$bundle"/patches/*.patch; do
    if ! patch -s --dry-run --batch -R --force --fuzz=0 -p1 -d src < "$patch" >/dev/null; then
        patch --batch --forward --fuzz=0 -p1 -d src < "$patch"
    fi
done
cp "$bundle"/drivers/net/dsa/qca/ar8236.[ch] src/drivers/net/dsa/qca/
cat "$bundle/armada-3720-oc200.dts" "$here/spi-nor.dtsi" \
    > src/arch/arm64/boot/dts/marvell/armada-3720-oc200.dts
mkdir -p out
cp "$here/recovery.config" out/.config
src/scripts/config --file out/.config --set-str INITRAMFS_SOURCE "$work/recovery.cpio"
kmake=(make -s -C src O="$work/out" ARCH=arm64 CROSS_COMPILE="${CROSS_COMPILE:-}")
"${kmake[@]}" olddefconfig
if grep -E '^CONFIG_(DEVMEM|KEXEC|KEXEC_FILE|MODULES)=[ym]$' out/.config; then
    echo 'Unexpected low-level access enabled in recovery kernel' >&2
    exit 1
fi
for key in ARMADA_37XX_CLK PINCTRL_ARMADA_37XX SERIAL_MVEBU_CONSOLE NET_DSA_AR8236 \
    MVNETA MVMDIO NET_DSA_TAG_QCA MMC_BLOCK MMC_SDHCI_XENON DEVTMPFS UNIX98_PTYS \
    BLK_DEV_LOOP MSDOS_PARTITION PROC_FS SYSFS TMPFS BLK_DEV_INITRD INITRAMFS_COMPRESSION_GZIP \
    IPV6 SERIAL_AMBA_PL011_CONSOLE VIRTIO_NET VIRTIO_MMIO \
    SPI_ARMADA_3700 MTD_BLOCK MTD_SPI_NOR MTD_SPI_NOR_USE_4K_SECTORS F2FS_FS F2FS_FS_SECURITY VIRTIO_BLK; do
    grep -qx "CONFIG_$key=y" out/.config || { echo "Missing $key" >&2; exit 1; }
done
"${kmake[@]}" -j"${JOBS:-$(nproc)}" Image marvell/armada-3720-oc200.dtb
sh "$bundle/check-spi.sh" recovery out/arch/arm64/boot/dts/marvell/armada-3720-oc200.dtb
python3 "$here/pack.py" out/arch/arm64/boot
sha256sum oc200-recovery.bin > SHA256SUMS.txt
