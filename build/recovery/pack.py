"""TFTP at 0x04ff0000: DTB first, ARM64 Image aligned at 0x05000000."""
from pathlib import Path
from struct import unpack_from
import sys

boot = Path(sys.argv[1])
dtb = (boot / 'dts/marvell/armada-3720-oc200.dtb').read_bytes()
kernel = (boot / 'Image').read_bytes()
if len(dtb) > 65536 or unpack_from('>II', dtb) != (0xd00dfeed, len(dtb)):
    raise SystemExit('Invalid or oversized DTB')
if kernel[56:60] != b'ARM\x64' or b'oc200-recovery' not in kernel:
    raise SystemExit('Expected an OC200 recovery ARM64 Image')
image = Path('oc200-recovery.bin')
size = image.write_bytes(dtb.ljust(65536, b'\0') + kernel)
print(f'{image}: {size} bytes ({size:x} hex)')
