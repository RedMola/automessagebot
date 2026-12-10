// Place of the game ROM inside the firmware.
//
// The ROM sits in the .rom section, which keeps it in flash with a fixed
// layout: 8 byte magic, a 4 byte length, then 32 KiB of ROM space. A small
// tool can find the magic in the built .bin and write a game into it, so no
// compiler is needed to change the game. See tools/patch_rom.py and web/.
#pragma once
#include <stdint.h>

static const int kRomMaxBytes = 32768;

struct RomSlot {
  char magic[8];  // "ARDUBOY1"
  uint32_t size;  // bytes used in data
  uint8_t data[kRomMaxBytes];
};
