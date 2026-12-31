# Advanced: SPI-NOR from the root shell

This procedure requires the recovery kernel and its matching DTB. See the
[kernel and storage policy](../../docs/notes/FIRMWARE-RECOVERY.md) for the
differences between firmware and recovery.

Recovery exposes the entire SPI-NOR through Linux MTD. Root can replace the
whole chip with `flashcp` or work at any erase-block offset with `mtd_debug`.

`/dev/mtdblock0` exposes the same flash as `/dev/mtd0` for tools that require
a block device. Use `/dev/mtd0ro` for backups and `/dev/mtd0` for flashing.
There is no sector allowlist, custom flasher or web endpoint for SPI-NOR.
Anyone who can reach passwordless SSH has this access.

An interrupted or incompatible write can disable U-Boot, serial recovery and
TFTP. Use stable power and have an external programmer and a backup available.
A full-chip write replaces the board identity at `0xe0000` too. The
[repository image](../../bootloader/README.md) contains the development unit's
identity. Use an image prepared for your unit. See the [hardware record](../../docs/notes/OC200_BOOTLOADER_INTERVENTION_2026-11-01.md).

## Identify and back up

From the computer, in a fresh directory:

```sh
umask 077
ssh root@172.16.0.100 'cat /proc/mtd; mtd_debug info /dev/mtd0'
ssh root@172.16.0.100 'cat /dev/mtd0ro' > original.bin
wc -c original.bin
```

The examples assume `/dev/mtd0` is the whole 1 MiB NOR with 4 KiB erase
blocks. Check the device and geometry first. Keep `original.bin` off-board.
Use one of the following methods. Stage the file in RAM before erasing.

## Whole chip

On the computer:

```sh
scp candidate.bin root@172.16.0.100:/run/
ssh root@172.16.0.100
```

In the recovery shell:

```sh
flashcp -v /run/candidate.bin /dev/mtd0
```

`flashcp` starts at offset zero and verifies its writes. For a complete
replacement the input must be the full chip size. To restore, use your own
`original.bin` instead of `candidate.bin`.

## Selected range

Copy `region.bin` into `/run` the same way. Set `offset` in bytes to the start
of the desired erase block. The file must cover whole erase blocks, including
any unchanged bytes within those blocks. Example for a range starting at
`0xa3000`:

```sh
offset=$((0xa3000))
length=$(wc -c < /run/region.bin)
mtd_debug erase /dev/mtd0 "$offset" "$length" &&
  mtd_debug write /dev/mtd0 "$offset" "$length" /run/region.bin &&
  mtd_debug read /dev/mtd0ro "$offset" "$length" /run/readback.bin &&
  cmp /run/region.bin /run/readback.bin
```

The example illustrates addressing. A working bootloader may need coordinated
changes in other blocks. If a write fails, keep RAM recovery powered and restore
the backup before rebooting. The recovery image never writes SPI-NOR on startup.
