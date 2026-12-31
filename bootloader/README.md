# OC200 patched bootloader

`oc200-spi-nor-bootloader-patched.bin` is a full 1 MiB dump of the development
board's SPI-NOR, with the built-in U-Boot defaults changed to boot this
project's eMMC layout. Without it, stock U-Boot needs the boot commands from
the [normal boot guide](../docs/guides/GUIDE-NORMAL-BOOT.md) at every power-on.

```text
size:    1,048,576 bytes
SHA-256: 3e0da3d8051f3934fead5f8d43782c3b4ad3c3edb851288ece42697be1f4ec18
```

It reads the DTB from LBA `0x380` (25 sectors) and the kernel from LBA `0x400`
(`0x1fc00` sectors), the same limits CI enforces. It does not need to change
for a new CI build unless that layout changes.

**Do not write this file to another board.** It holds the development board's
MAC address and device identity at `0xe0000`, and would overwrite the other
board's own. A bad SPI-NOR write can also leave a board unable to start. Only
the 4 KiB sectors at `0x000000` and `0xa3000` differ from the original dump.

The [intervention record](../docs/notes/OC200_BOOTLOADER_INTERVENTION_2026-11-01.md)
describes the change, how it was written, and what went wrong. This is not part
of installing or updating a CI build.
