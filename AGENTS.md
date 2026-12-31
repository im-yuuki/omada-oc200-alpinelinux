# OC200 development rules

Check the target branch before editing. Read [Firmware and recovery](docs/notes/FIRMWARE-RECOVERY.md) before changing kernel configuration, DTS, boot, storage or image generation.

- Both images build from `main`. Persistent Alpine (`build/ci/`) must keep MTD and the Armada SPI controller disabled. Preserve the GPIO reset button and LED through kernel drivers.
- RAM recovery (`build/recovery/`) keeps SPI-NOR available to the root shell only. Never add bootloader writes to the web interface, startup or factory reset.
- The shared `build/kernel/armada-3720-oc200.dts` disables SPI0. Only recovery adds `build/recovery/spi-nor.dtsi`. Test both resolved kernel configs and compiled DTBs after shared changes.
- Keep source, UI text and project documentation in English. Test destructive operations only on disposable images unless explicitly authorized for a specific board.
