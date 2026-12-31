# OC200 kernel sources

Read the [firmware and recovery policy](../../docs/notes/FIRMWARE-RECOVERY.md)
before editing shared sources. Only recovery enables SPI-NOR access.

`build/ci/firmware.sh` combines these files with an upstream Linux tree. It
does not use any other kernel source.

| Path | Purpose |
| --- | --- |
| `oc200-alpine-full.config` | Input config; CI runs `olddefconfig` on it |
| `armada-3720-oc200.dts` | Board DTS |
| `drivers/net/dsa/qca/` | AR8236 DSA driver |
| `patches/` | Changes to upstream files, applied in name order without fuzz |

Patches: AR8236 Kconfig and Makefile entries (0001, 0002), eMMC activity on the
system LED (0003), DTB Makefile entry (0004), and MII support for Armada 3700
in `mvneta` (0005).

The DTS uses MII for the switch link, so its DTB needs a kernel with patch
0005. Install both files from the same build.

## Changing the config

Edit `oc200-alpine-full.config`. Drivers must be built in (`=y`): the image has
an empty `/lib/modules/<kernel-release>` directory for BusyBox modprobe.
CI sets the initramfs path and `PREEMPT_LAZY`, and fails
if a required option is missing. Each build publishes its resolved config as
`kernel.config`.

The kernel must fit between LBA `0x400` and `0x20000` (66,584,576 bytes), and
the DTB in 25 sectors (12,800 bytes).

## Optional services and networking

The persistent kernel includes these drivers and protocols. Install the
userspace tools you need with `apk`. The build does not start a watchdog
daemon, share USB devices, mount network drives or apply traffic policies.

| Kernel support | Optional tools or usage |
| --- | --- |
| Embedded kernel configuration | `zcat /proc/config.gz` |
| TCP, UDP and Unix socket diagnostics | `iproute2-ss` |
| MACVLAN, IPVLAN, VXLAN, PPPoE | `iproute2`, `ppp-pppoe` |
| FQ, FQ-CoDel, CAKE, HTB, ingress, u32, mirred and IFB | `iproute2-tc` |
| TCP BBR | CUBIC remains the default; inspect `/proc/sys/net/ipv4/tcp_available_congestion_control` |
| IPv4/IPv6 flow tables | `nftables`; configure flow offload explicitly |
| NFSv3/v4 and SMB2/3 clients | `nfs-utils`, `cifs-utils`; insecure legacy SMB is disabled |
| Device Mapper and dm-crypt with AES-XTS | `cryptsetup` for encrypted volumes |
| SCSI generic | `/dev/sg*` for supported storage devices |
| USB/IP host and virtual host controller | `linux-tools-usbip` for exporting and attaching devices; use a trusted network |

The Armada 37xx hardware watchdog is built in. Check the device identity
under `/sys/class/watchdog/watchdog*/identity` before configuring a watchdog
service. Opening a watchdog device can arm its timer and cause a reboot if
the system stops sending keepalives.

## USB peripherals

The persistent kernel includes xHCI and Armada EHCI host support. Check the
resolved `kernel.config` for the exact drivers. A device's USB ID and chipset
determine compatibility; retail model names may span different chipsets.

| Peripheral | Built-in support |
| --- | --- |
| Storage | Mass storage, UAS, Realtek card readers, FAT/VFAT, exFAT, NTFS3, ext4 |
| Ethernet | RTL8152/8153, ASIX AX8817x and AX88179, LAN78xx, SMSC75xx/95xx, AQC111, CDC and RNDIS |
| Wi-Fi | ath9k_htc, rt73usb, rt2800usb, rtl8xxxu, rtw88 USB, MT7601U, MT76x0U/MT76x2U, MT7663U, MT7921U/MT7925U |
| Modems and serial | CDC ACM, MBIM, QMI, Huawei NCM, Option, Sierra, CH341 UART, CP210x, FTDI, PL2303, Fintek, Exar |
| Multimedia | UVC cameras, USB Audio Class playback and capture, USB MIDI, Bluetooth HCI |
| Printing | USB printer class (`usblp`) |

Install `alsa-utils` for `aplay`, `arecord` and `alsamixer`, or `cups` for
printing. Some printers require `cups-filters` or a model-specific driver.
These packages are optional and no print or audio service is preconfigured.
USB HID and hidraw are disabled, including keyboards, mice and HID-based UPS
interfaces. The physical reset button uses GPIO keys and evdev independently.

USB cellular modems can use QMI or MBIM via `cdc-wdm`, or expose network
interfaces via CDC NCM, ECM or RNDIS. Option, Qualcomm and Sierra drivers also
provide serial ports. The Linux WWAN core and asynchronous serial PPP are
built in. Install `ppp` for serial PPP, or `libqmi`, `libmbim` and
`usb-modeswitch` as appropriate for the device.

USB Bluetooth supports Classic and LE, including RFCOMM and BNEP. Install
`bluez` and `bluez-openrc` to manage adapters. Check the chipset and firmware
requirements. MediaTek USB initialization is built in; adapters may also
require firmware from `linux-firmware-mediatek`.

Peripheral firmware and management tools are installed separately. For Wi-Fi,
install `iw`, `wireless-regdb`, a client such as `wpa_supplicant` and the
firmware for the chipset. Check `dmesg` for missing firmware paths. Alpine
packages include `linux-firmware-ath9k_htc`, `linux-firmware-mediatek`,
`linux-firmware-rtw88` and `linux-firmware-rtlwifi`. Reconnect the adapter after
installing firmware. No USB network interface is configured automatically.

### External SPI programmers

For a supported external USB programmer, install `flashrom` with `apk` and
check `flashrom -L`. The `ch341a_spi` and `ft2232_spi` backends use USB from
userspace. A CH341 UART adapter is not necessarily a CH341A SPI programmer.
Keep `SPI_CH341` disabled to avoid binding its SPI interface in the kernel.
No onboard SPI controller, `spidev` or MTD support is required. This boundary
does not protect a chip physically wired to an external programmer.

## Moving to another kernel series

Set `LINUX_SERIES` in `build/ci/upstream.py`, then check that the patches apply
and verify the resolved config against the required built-in drivers.

Use `kernel.config` from the firmware artifact to inspect the effective settings.
