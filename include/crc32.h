// Standard CRC-32 (as zlib / PNG) via the ROM implementation, plus
// little-endian helpers for the BLE wire formats.
#pragma once

#include <esp_rom_crc.h>
#include <stddef.h>
#include <stdint.h>

// Pass the previous result as `crc` to continue a running checksum.
inline uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc = 0) {
  return esp_rom_crc32_le(crc, data, len);
}

inline uint32_t readU32Le(const uint8_t* p) {
  return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline uint16_t readU16Le(const uint8_t* p) { return p[0] | (p[1] << 8); }

inline void writeU32Le(uint8_t* p, uint32_t v) {
  p[0] = v;
  p[1] = v >> 8;
  p[2] = v >> 16;
  p[3] = v >> 24;
}

inline void writeU16Le(uint8_t* p, uint16_t v) {
  p[0] = v;
  p[1] = v >> 8;
}
