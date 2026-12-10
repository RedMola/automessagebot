#!/usr/bin/env python3
"""Turn the firmware .bin into a UF2 file for the Meowbit bootloader.

Usage: bin2uf2.py <firmware.bin> <out.uf2> [base address]

The Meowbit bootloader only flashes .uf2 files that are copied to its drive,
and it expects the app at 0x08010000 (the first 64 KiB hold the bootloader).
The family value is the one KittenBot uses.
"""
import struct
import sys

MAGIC_START0 = 0x0A324655
MAGIC_START1 = 0x9E5D5157
MAGIC_END = 0x0AB16F30
FLAG_FAMILY_PRESENT = 0x00002000
FAMILY_MEOWBIT = 0x57755A57
APP_BASE = 0x08010000
PAYLOAD = 256


def to_uf2(blob, base=APP_BASE):
    count = (len(blob) + PAYLOAD - 1) // PAYLOAD
    out = bytearray()
    for index in range(count):
        chunk = blob[index * PAYLOAD:(index + 1) * PAYLOAD]
        block = bytearray(512)
        struct.pack_into('<IIIIIIII', block, 0, MAGIC_START0, MAGIC_START1,
                         FLAG_FAMILY_PRESENT, base + index * PAYLOAD, len(chunk),
                         index, count, FAMILY_MEOWBIT)
        block[32:32 + len(chunk)] = chunk
        struct.pack_into('<I', block, 508, MAGIC_END)
        out += block
    return bytes(out)


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    src, dst = sys.argv[1], sys.argv[2]
    base = int(sys.argv[3], 0) if len(sys.argv) > 3 else APP_BASE
    with open(src, 'rb') as f:
        blob = f.read()
    if not blob:
        raise SystemExit('the .bin is empty')
    if base + len(blob) > 0x08080000:
        raise SystemExit('the firmware does not fit in flash')
    uf2 = to_uf2(blob, base)
    with open(dst, 'wb') as f:
        f.write(uf2)
    print('wrote %s (%d blocks, 0x%08X..0x%08X)' %
          (dst, len(uf2) // 512, base, base + len(blob) - 1))


if __name__ == '__main__':
    main()
