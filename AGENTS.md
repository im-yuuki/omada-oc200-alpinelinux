# OC200 development rules

Check the target branch before editing. Read [Firmware and recovery](docs/notes/FIRMWARE-RECOVERY.md) before changing kernel configuration, DTS, boot, storage or image generation.

- `main` builds persistent Alpine. Keep MTD and the Armada SPI controller disabled. Preserve the GPIO reset button and LED through kernel drivers.
- `recovery` builds a standalone RAM image. Keep SPI-NOR available to the root shell only. Never add bootloader writes to the web interface, startup or factory reset.
- The two branches intentionally differ in `build/kernel/armada-3720-oc200.dts`. Review changes to `&spi0` when merging or cherry-picking. Test the resolved kernel config and DTB for the target branch.
- Keep source, UI text and project documentation in English. Test destructive operations only on disposable images unless explicitly authorized for a specific board.
