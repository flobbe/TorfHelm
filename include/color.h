// RGB color type and small color helpers shared by effects and output.
#pragma once

#include <stdint.h>

struct Rgb {
  uint8_t r;
  uint8_t g;
  uint8_t b;
};

constexpr Rgb BLACK{0, 0, 0};

// Colors are passed around as 0xRRGGBB in effect parameters.
constexpr Rgb rgbFromHex(uint32_t hex) {
  return {static_cast<uint8_t>(hex >> 16), static_cast<uint8_t>(hex >> 8),
          static_cast<uint8_t>(hex)};
}

// Scales a color by level / 255.
constexpr Rgb scaleColor(Rgb c, uint8_t level) {
  return {static_cast<uint8_t>((c.r * level + 127) / 255),
          static_cast<uint8_t>((c.g * level + 127) / 255),
          static_cast<uint8_t>((c.b * level + 127) / 255)};
}

// Linear blend from a (t = 0) to b (t = 255).
constexpr uint8_t lerp8(uint8_t a, uint8_t b, uint8_t t) {
  return static_cast<uint8_t>(a + ((static_cast<int>(b) - a) * t + 127) / 255);
}

constexpr Rgb lerpColor(Rgb a, Rgb b, uint8_t t) {
  return {lerp8(a.r, b.r, t), lerp8(a.g, b.g, t), lerp8(a.b, b.b, t)};
}

// Color wheel without white: 0 = red, 85 = green, 170 = blue.
constexpr Rgb hueToRgb(uint8_t hue) {
  const uint16_t scaled = hue * 3;  // three sectors of 256 steps
  const uint8_t pos = static_cast<uint8_t>(scaled & 0xFF);
  const uint8_t inv = static_cast<uint8_t>(255 - pos);
  const uint8_t sector = scaled >> 8;
  return sector == 0 ? Rgb{inv, pos, 0} : sector == 1 ? Rgb{0, inv, pos} : Rgb{pos, 0, inv};
}
