// ROM loaders: Intel HEX, .arduboy and raw binary. Host side only.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace abe {

enum RomFormat { ROM_UNKNOWN, ROM_HEX, ROM_ARDUBOY, ROM_BIN };

// Loads a ROM file into `out` (zero/0xFF filled by the caller).
// Returns true on success. `loaded` receives the highest written address + 1.
bool loadRomFile(const char* path, uint8_t* out, size_t cap, size_t* loaded);

// Parse Intel HEX text into `out`. Returns false on a format error.
bool parseIntelHex(const char* text, size_t len, uint8_t* out, size_t cap,
                   size_t* highWater);

// Detect by extension / magic bytes.
RomFormat detectFormat(const char* path, const uint8_t* head, size_t len);

}  // namespace abe
