# Firmware and recovery: kernel and storage policy

The OC200 stores U-Boot and board identity on a separate 1 MiB SPI-NOR chip.
Linux, its DTB and the persistent root live on eMMC. These are separate update
targets. Routine firmware installation must leave SPI-NOR untouched.

| Property | `main` | `recovery` |
| --- | --- | --- |
| Build entry point | `build/ci/firmware.sh` | `build/recovery/image.sh` |
| Kernel input | `build/kernel/oc200-alpine-full.config` | `build/recovery/recovery.config` |
| Boot | Persistent `OC200F2FS1` on eMMC | TFTP `oc200-recovery.bin`, runs in RAM |
| SPI0 in board DTS | Disabled, no NOR child | Enabled, `jedec,spi-nor` on CS0 |
| Linux MTD | Disabled | Built-in character and block access |
| Login | Root password, Bash | Passwordless root console and SSH, BusyBox shell |
| Factory reset | GPIO button requests cleanup on restart | Web UI clears the offline overlay |

Both use `swp1` for DHCPv4/SLAAC and `swp2` for `172.16.0.100/24` and
`fc00::100/64`. Recovery has no network authentication. Run it only on a
trusted maintenance network; SSH clients have root access to the entire NOR.

## Preserve the separation

Both builds copy the DTS from the same relative path on **different branches**.
Port shared fixes selectively. Keep the branch-specific SPI0 node, kernel input
and post-`olddefconfig` checks together. Never pair a kernel with another
branch's DTB. The generic SPI core alone does not drive the Armada controller.

On `main`, disable `MTD`, `MTD_BLOCK`, `MTD_SPI_NOR`, `SPI_ARMADA_3700` and
`SPI_SPIDEV`. Also exclude `/dev/mem`, `/dev/port`, userspace GPIO control,
loadable modules and kexec to reduce privileged userspace access. Keep pinctrl,
GPIO keys, evdev and GPIO LEDs built in. The reset listener reads `KEY_RESTART`
through evdev. It does not need `/dev/gpiochip*` or GPIO sysfs export.

On `recovery`, require `MTD`, `MTD_BLOCK`, `MTD_SPI_NOR`, 4 KiB erase support
and `SPI_ARMADA_3700`. The operator can use `mtd_debug` or `flashcp` in a root
shell. Web uploads target `/dev/mmcblk0` only. Reset removes `upper/` and
`work/` from F2FS at offset 64 MiB. Preserve `lower.erofs`, boot slots,
eMMC hardware boot areas, RPMB and NOR during reset.

## Verification after a kernel or DTS change

1. Inspect the resolved `.config` (`kernel.config` in the firmware artifact).
   Forbidden symbols must be absent or disabled, never `y` or `m`. Required
   drivers must be `y`. The config preparation helper is not the CI input.
2. Decompile the built board DTB with `dtc -I dtb -O dts oc200.dtb` and check
   `spi@10600` and its children. For recovery inspect the build's
   `out/arch/arm64/boot/dts/marvell/armada-3720-oc200.dtb` before packing.
3. On hardware, inspect `/proc/mtd` and `/dev/mtd*` without writing. Expect no
   MTD devices on `main`. Recovery should report the NOR as `mtd0`, with
   `/dev/mtd0`, `/dev/mtd0ro` and `/dev/mtdblock0`. QEMU virt cannot verify
   the physical chip. Check the reset button and LED separately on `main`.

This limits direct access from the running Linux firmware. It does not enforce
verified boot or hardware write protection. Privileged userspace can still
replace the eMMC kernel or DTB and compromise the next boot. U-Boot and
physical programming access are outside this policy.
