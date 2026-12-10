#!/usr/bin/env python3
"""Turn the firmware .bin into a UF2 file for the Meowbit bootloader.

Usage: bin2uf2.py <firmware.bin> <out.uf2> [base address]

       bin2uf2.py --multi <out.uf2> [--no-family] <bin[@base]> [<bin[@base]> ...]

The Meowbit bootloader only flashes .uf2 files that are copied to its drive.
The app address depends on the bootloader: 0x08010000 on newer boards, and
0x08008000 or 0x08004000 on older ones. --multi puts several copies in one
file, so the copy that matches the bootloader is the one that runs.

The bootloader itself refuses blocks below its own app address, so a copy at a
low address can never overwrite the bootloader.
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


def to_uf2(blob, base=APP_BASE, flags=FLAG_FAMILY_PRESENT, family=FAMILY_MEOWBIT,
           first=0, total=None):
    count = (len(blob) + PAYLOAD - 1) // PAYLOAD
    if total is None:
        total = count
    out = bytearray()
    for index in range(count):
        chunk = blob[index * PAYLOAD:(index + 1) * PAYLOAD]
        block = bytearray(512)
        struct.pack_into('<IIIIIIII', block, 0, MAGIC_START0, MAGIC_START1,
                         flags, base + index * PAYLOAD, len(chunk),
                         first + index, total, family)
        block[32:32 + len(chunk)] = chunk
        struct.pack_into('<I', block, 508, MAGIC_END)
        out += block
    return bytes(out)


def multi(out_path, specs, family=True):
    parts = []
    for spec in specs:
        path, _, base = spec.partition('@')
        with open(path, 'rb') as f:
            blob = f.read()
        if not blob:
            raise SystemExit('the .bin is empty: %s' % path)
        parts.append((int(base, 0) if base else APP_BASE, blob))
    parts.sort(key=lambda p: p[0])
    total = sum((len(blob) + PAYLOAD - 1) // PAYLOAD for _, blob in parts)
    flags = FLAG_FAMILY_PRESENT if family else 0
    data = bytearray()
    first = 0
    for base, blob in parts:
        data += to_uf2(blob, base, flags, FAMILY_MEOWBIT, first, total)
        first += (len(blob) + PAYLOAD - 1) // PAYLOAD
    with open(out_path, 'wb') as f:
        f.write(data)
    print('wrote %s (%d blocks: %s)' % (out_path, len(data) // 512, ', '.join(
        '0x%08X..0x%08X' % (b, b + len(x) - 1) for b, x in parts)))


def main():
    args = sys.argv[1:]
    if args and args[0] == '--multi':
        family = '--no-family' not in args
        args = [a for a in args[1:] if a != '--no-family']
        if len(args) < 2:
            raise SystemExit(__doc__)
        multi(args[0], args[1:], family)
        return
    if len(args) < 2:
        raise SystemExit(__doc__)
    src, dst = args[0], args[1]
    base = int(args[2], 0) if len(args) > 2 else APP_BASE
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
