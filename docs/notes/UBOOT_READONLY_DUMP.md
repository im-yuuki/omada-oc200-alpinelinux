# OC200 U-Boot read-only dump

Collected: 2026-10-31

The board was rebooted through the userspace CLI, the reboot confirmation was accepted, and Ctrl-B was sent on the U-Boot one-second countdown. The capture was taken at `Marvell>>`.

## Captured command outputs

```text
uboot-printenv.txt
uboot-mmc-list.txt
uboot-mmc-info.txt
uboot-part-list.txt
uboot-sf-probe.txt
uboot-bdinfo.txt
uboot-version.txt
```

## U-Boot facts

```text
U-Boot 2017.03-armada-17.10.1 (Jan 25 2024 - 14:42:29 +0800)
Model: Marvell Armada 3720 ECK Board
DRAM: 1 GiB
MMC: sdhci@d8000: 0
SPI NOR: gd25lq80, 1 MiB, 256-byte page, 4 KiB erase
```

The stored environment has a bad CRC and U-Boot uses built-in defaults. The dangerous default write commands are not evidence of the real layout:

```text
burnfdt   -> mmc write block 0x380
burnkernel -> mmc write block 0x400
burnrootfs -> mmc write block 0x10400
```

No write command was issued.

## eMMC identity

```text
Manufacturer ID: 15
OEM: 100
Name: 4FTE4
Tran Speed: 52000000
MMC version 5.1
Capacity: 3.6 GiB
Bus Width: 8-bit
Erase Group Size: 512 KiB
HC WP Group Size: 8 MiB
Boot Capacity: 4 MiB ENH
RPMB Capacity: 512 KiB ENH
```

## Factory DOS/MBR partition map

```text
Part  Start Sector  Num Sectors
  1       66560       1047552
  2     1114112          1024
  3     1115136          2048
  4     1117184       7200768
```

Sector size is 512 bytes. Converted ranges:

```text
p1: sectors 66560..1114111, 536346624 bytes (~511.4 MiB)
p2: sectors 1114112..1115135, 524288 bytes
p3: sectors 1115136..1117183, 1048576 bytes
p4: sectors 1117184..8317951, 3686793216 bytes (~3.43 GiB)
```

The factory p4 entry exceeds the reported eMMC capacity. See the
[backup record](backup-2026-11-01/README.md) for actual read lengths.
These offsets apply only to the factory dump. See the [Alpine layout](../guides/GUIDE-NORMAL-BOOT.md#layout)
for the installed system and the [recovery guide](../guides/GUIDE-RECOVERY.md)
for TFTP settings.
