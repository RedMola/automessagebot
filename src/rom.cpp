#include "rom.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace abe {
namespace {

int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool readByte(const char* text, size_t len, size_t& pos, uint8_t& value) {
  if (pos + 2 > len) return false;
  const int hi = hexNibble(text[pos]);
  const int lo = hexNibble(text[pos + 1]);
  if (hi < 0 || lo < 0) return false;
  value = (uint8_t)((hi << 4) | lo);
  pos += 2;
  return true;
}

bool readAll(const char* path, uint8_t** data, size_t* size) {
  FILE* f = fopen(path, "rb");
  if (!f) return false;
  if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return false; }
  const long len = ftell(f);
  if (len < 0) { fclose(f); return false; }
  rewind(f);
  uint8_t* buf = (uint8_t*)malloc((size_t)len + 1);
  if (!buf) { fclose(f); return false; }
  const size_t got = fread(buf, 1, (size_t)len, f);
  fclose(f);
  buf[got] = 0;
  *data = buf;
  *size = got;
  return true;
}

}  // namespace

RomFormat detectFormat(const char* path, const uint8_t* head, size_t len) {
  if (head && len >= 7 && memcmp(head, "ARDUBOY", 7) == 0) return ROM_ARDUBOY;
  const char* dot = strrchr(path, '.');
  if (dot) {
    if (strcmp(dot, ".hex") == 0 || strcmp(dot, ".HEX") == 0) return ROM_HEX;
    if (strcmp(dot, ".arduboy") == 0 || strcmp(dot, ".ARDUBOY") == 0) return ROM_ARDUBOY;
    if (strcmp(dot, ".bin") == 0 || strcmp(dot, ".BIN") == 0) return ROM_BIN;
  }
  if (head && len && head[0] == ':') return ROM_HEX;
  return ROM_UNKNOWN;
}

bool parseIntelHex(const char* text, size_t len, uint8_t* out, size_t cap,
                   size_t* highWater) {
  size_t pos = 0;
  uint32_t base = 0;
  size_t high = 0;
  bool sawEof = false;

  while (pos < len) {
    while (pos < len && (text[pos] == '\r' || text[pos] == '\n' ||
                         text[pos] == ' ' || text[pos] == '\t'))
      pos++;
    if (pos >= len) break;
    if (text[pos] != ':') return false;
    pos++;

    uint8_t count = 0, addrHi = 0, addrLo = 0, type = 0, sum = 0;
    if (!readByte(text, len, pos, count) || !readByte(text, len, pos, addrHi) ||
        !readByte(text, len, pos, addrLo) || !readByte(text, len, pos, type))
      return false;
    sum = (uint8_t)(count + addrHi + addrLo + type);

    uint8_t data[256];
    if (count > 0) {
      for (int i = 0; i < count; i++) {
        if (!readByte(text, len, pos, data[i])) return false;
        sum = (uint8_t)(sum + data[i]);
      }
    }
    uint8_t checksum = 0;
    if (!readByte(text, len, pos, checksum)) return false;
    if ((uint8_t)(sum + checksum) != 0) return false;

    const uint32_t address = (uint32_t)((addrHi << 8) | addrLo);
    switch (type) {
      case 0x00:
        for (int i = 0; i < count; i++) {
          const uint32_t addr = base + address + (uint32_t)i;
          if (addr < cap) out[addr] = data[i];
          if (addr + 1 > high) high = addr + 1;
        }
        break;
      case 0x01:
        sawEof = true;
        break;
      case 0x02:
        if (count != 2) return false;
        base = (uint32_t)((data[0] << 8) | data[1]) << 4;
        break;
      case 0x04:
        if (count != 2) return false;
        base = (uint32_t)((data[0] << 8) | data[1]) << 16;
        break;
      case 0x03:
      case 0x05:
        break;
      default:
        return false;
    }
    if (sawEof) break;
  }

  if (highWater) *highWater = high;
  return high > 0;
}

bool loadRomFile(const char* path, uint8_t* out, size_t cap, size_t* loaded) {
  uint8_t* data = nullptr;
  size_t size = 0;
  if (!readAll(path, &data, &size)) return false;

  const RomFormat fmt = detectFormat(path, data, size);
  bool ok = false;
  size_t high = 0;

  if (fmt == ROM_HEX) {
    ok = parseIntelHex((const char*)data, size, out, cap, &high);
  } else if (fmt == ROM_ARDUBOY) {
    // 256-byte package header, then the raw flash image.
    if (size > 256) {
      size_t imageLen = size - 256;
      if (imageLen > cap) imageLen = cap;
      memcpy(out, data + 256, imageLen);
      high = imageLen;
      ok = imageLen > 0;
    }
  } else if (fmt == ROM_BIN) {
    const size_t copy = size < cap ? size : cap;
    memcpy(out, data, copy);
    high = copy;
    ok = copy > 0;
  } else if (size && size <= cap) {
    memcpy(out, data, size);
    high = size;
    ok = true;
  }

  free(data);
  if (ok && loaded) *loaded = high;
  return ok;
}

}  // namespace abe
