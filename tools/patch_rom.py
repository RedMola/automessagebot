#!/usr/bin/env python3
"""Put an Arduboy game into the firmware .bin.

Usage: patch_rom.py <rom.hex|rom.arduboy|rom.bin> <firmware.bin>

The firmware keeps a ROM slot at a fixed layout: the 8 byte magic "ARDUBOY1",
a 4 byte length, then 32 KiB of space. The same thing happens in the browser
tool in web/. The .arduboy format saved by current Arduboy tools is a ZIP file;
export the game to Intel HEX first.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from embed_rom import FLASH_SIZE, load_arduboy, load_intel_hex  # noqa: E402

MAGIC = b'ARDUBOY1'


def load_rom(path):
    lower = path.lower()
    if lower.endswith('.hex'):
        return load_intel_hex(path)
    if lower.endswith('.arduboy'):
        return load_arduboy(path)
    with open(path, 'rb') as f:
        blob = f.read()
    if len(blob) > FLASH_SIZE:
        raise SystemExit('binary is larger than 32 KiB')
    flash = bytearray(b'\xff' * FLASH_SIZE)
    flash[:len(blob)] = blob
    return flash, len(blob)


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    rom_path, fw_path = sys.argv[1], sys.argv[2]

    flash, size = load_rom(rom_path)
    if size == 0:
        raise SystemExit('the ROM is empty')

    with open(fw_path, 'rb') as f:
        fw = bytearray(f.read())

    at = fw.find(MAGIC)
    if at < 0:
        raise SystemExit('no ROM slot in %s: build it with "make"' % fw_path)
    if fw.find(MAGIC, at + 1) >= 0:
        raise SystemExit('more than one ROM slot in %s' % fw_path)
    if at + 12 + FLASH_SIZE > len(fw):
        raise SystemExit('the ROM slot is cut short in %s' % fw_path)

    fw[at + 8:at + 12] = struct.pack('<I', size)
    fw[at + 12:at + 12 + FLASH_SIZE] = flash

    with open(fw_path, 'wb') as f:
        f.write(fw)
    print('patched %s with %s (%d bytes of ROM)' % (fw_path, rom_path, size))


if __name__ == '__main__':
    main()
