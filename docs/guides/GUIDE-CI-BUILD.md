# Build OC200 firmware in GitHub Actions

Pushes to `main` that change `build/ci/`, `build/kernel/` or
`.github/workflows/firmware.yml` trigger a firmware build. Shared kernel changes
also trigger the [RAM recovery workflow](../../build/recovery/README.md#build).
For a manual build, select **Actions → Build OC200 firmware → Run workflow**.
The firmware is always attached to
the run as an artifact. Tick **Upload to GitHub Releases as a new prerelease**
to publish the same files under a run-specific tag. Publishing works only
from the default branch and never marks the build as the latest
GitHub Release.

## Inputs and outputs

The ARM64 runner resolves the latest Linux 7.3 LTS release from kernel.org
(`LINUX_SERIES` in [`upstream.py`](../../build/ci/upstream.py)) and the latest stable Alpine aarch64 minirootfs from Alpine's
release metadata. It checks SHA-256 before using either archive, including on
cache hits. The download cache is keyed by upstream digests; a separate
`ccache` directory caches kernel compilation. Alpine packages are installed
fresh from the resolved stable branch with APK signature checks and triggers
enabled. Their versions, the resolved kernel config, source revision and
payload hashes accompany each image.

The build applies the OC200 patches from the repository, including AR8236
MIB diagnostics. Always install the kernel and DTB from the same build.
Compatibility with future Linux releases is not guaranteed:
the workflow fails instead of silently skipping patches, switching kernels,
or packaging a DTB, kernel or filesystem that exceeds the fixed image
limits. To adapt to an upstream change, use the error and resolved version in
the run log.

The main artifact is `oc200-alpine-*-linux-*-emmc.img.zst`, a compressed eMMC
**user-area** image with an embedded persistent initramfs. `sload.f2fs` puts
the EROFS base file and both OverlayFS directories in a single F2FS filesystem
starting 64 MiB into the disk. There is no partition table. The manifest's
`rootfs.path` within `components` refers to the file inside `userdata`.
The read-only `lower.erofs` uses LZMA preset 9 extreme (`lzma,109`), up to
1 MiB per compressed cluster, fragment packing, deduplication and tail packing.
This favors space savings over build time and random-read latency. CI checks
the kernel LZMA decoder and decompresses the filesystem with `fsck.erofs`.
The initramfs maps F2FS with one loop device. A static helper mounts
`lower.erofs` directly using the kernel's file-backed EROFS support.
The initramfs mounts `/sys` before starting Alpine.
The archive also contains a separate compressed
ARM64 `Image`, `oc200.dtb`, `kernel.config`, `alpine-packages.txt`,
`build-manifest.json` and `SHA256SUMS.txt`. Check the downloaded files with
`sha256sum -c SHA256SUMS.txt`; the manifest also records the raw image hash.

## Boot and safety

CI does not test each build on hardware. These images are not vendor updates. The
full eMMC image replaces the previous layout, including userdata. It
contains no SPI-NOR, bootloader, eMMC boot partition, or RAM recovery image.
Read [the recovery guide](GUIDE-RECOVERY.md) before any device operation.

On a fresh image, log in as `root` with password `alpine` via serial
(`ttyMV0`, 115200 8N1) or SSH. Change the default password with `passwd`
before connecting the board to an untrusted network. SSH host keys are
generated on the device, not included in the image. `swp1` uses DHCPv4 and
SLAAC. `swp2` uses static `172.16.0.100/24` and `fc00::100/64` without a
gateway. Docker userspace is not bundled.

The `reset-button` OpenRC service reads `KEY_RESTART` from the platform
GPIO keys via evdev. See [button timings](GUIDE-NORMAL-BOOT.md#reset-button).
Install the full image to get the listener, initramfs reset handler and network
defaults together. Updating only the kernel leaves the installed rootfs intact.

OpenRC uses `swclock` to restore the last saved shutdown time without probing
an RTC. BusyBox `ntpd` runs as a client after networking starts, using Alpine's
default `pool.ntp.org` setting in `/etc/conf.d/ntpd`. A kernel-only update
does not change the installed time services. Direct serial and
SSH login are enabled. Fresh images have no swap configured. The kernel
includes the ZRAM driver for optional use, but no ZRAM service is installed.

OpenRC starts BusyBox `syslog` at boot and `crond` in the default runlevel.
`killprocs` terminates remaining processes during shutdown. The image includes
OpenSSH, Bash, Vim, curl, ethtool and F2FS tools. Root uses `/bin/bash` for
serial and SSH logins. `/bin/sh` remains BusyBox ash. Install extra diagnostics with `apk`
as needed.

## Run locally

On a native ARM64 Ubuntu 24.04 host, install the tools listed in
[`firmware.yml`](../../.github/workflows/firmware.yml), then:

```sh
work=$(mktemp -d "$HOME/oc200-build.XXXXXX")
python3 build/ci/upstream.py "$work/upstream.json"
python3 build/ci/upstream.py "$work/upstream.json" --fetch "$work/downloads"
bash build/ci/firmware.sh "$work/upstream.json" "$work/downloads" "$work/build" "$work/dist"
```

The scripts use `sudo` to prepare the chroot and preserve rootfs ownership
and permissions. Use a build filesystem that permits device nodes for the
chroot, not a `nodev` mount. The scripts assemble image files only and never
write to a board or a block device.
