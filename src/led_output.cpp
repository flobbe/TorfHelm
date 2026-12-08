#include "led_output.h"

#include <math.h>
#include <string.h>

namespace {

struct MapEntry {
  int8_t logical;     // logical LED shown by this physical LED, SKIPPED = always off
  uint8_t factorPct;  // brightness compensation, 0..100
};

constexpr int8_t SKIPPED = -1;

// F-MAP-7: physical LED index 0 = base. The wide base needs fewer LEDs; LEDs
// near the thin tip sit close to the wall and look brighter, so they are dimmed.
// The dimming factors are starting values and may be tuned on the real horns.
constexpr MapEntry HORN_MAP[N_PHYSICAL] = {
    {0, 85},
    {1, 80},
    {2, 80},
    {3, 50},
    {4, 45},
    {5, 45},
    {6, 45},
    {7, 40},
    {8, 35},
    {9, 25},
};

// Every logical LED must appear exactly once, in order base -> tip.
constexpr bool isValidMap() {
  int expected = 0;
  for (const MapEntry& e : HORN_MAP) {
    if (e.logical == SKIPPED) continue;
    if (e.logical != expected || e.factorPct > 100) return false;
    ++expected;
  }
  return expected == N_LOGICAL;
}
static_assert(isValidMap(), "HORN_MAP does not match N_LOGICAL");

constexpr uint32_t ONE_Q16 = 1u << 16;
// WS2812 keep their color, so static frames need no transfer. Still refresh
// regularly in case a disturbance on the data line changed an LED.
constexpr uint32_t REFRESH_MS = 1000;

// F-MAP-3: scale with 16 fractional bits and round only at the end.
inline uint8_t scaleChannel(uint8_t value, uint32_t factorQ16) {
  return static_cast<uint8_t>((value * factorQ16 + ONE_Q16 / 2) >> 16);
}

}  // namespace

LedOutput::LedOutput()
    : m_strips{Adafruit_NeoPixel(N_PHYSICAL, LEFT_HORN_PIN, NEO_GRB + NEO_KHZ800),
               Adafruit_NeoPixel(N_PHYSICAL, RIGHT_HORN_PIN, NEO_GRB + NEO_KHZ800)} {}

void LedOutput::begin() {
  for (Adafruit_NeoPixel& strip : m_strips) {
    strip.begin();
    strip.clear();
    strip.show();
  }
}

void LedOutput::setBrightness(uint8_t percent) {
  percent = constrain(percent, 1, 100);
  // 1 -> MIN_BRIGHTNESS, 100 -> MAX_BRIGHTNESS, perceptually even in between.
  const float linear = (percent - 1) / 99.0f;
  const float level =
      MIN_BRIGHTNESS + (MAX_BRIGHTNESS - MIN_BRIGHTNESS) * powf(linear, BRIGHTNESS_GAMMA);
  const uint32_t brightnessQ16 = static_cast<uint32_t>(level / 255.0f * ONE_Q16 + 0.5f);

  for (uint16_t i = 0; i < N_PHYSICAL; ++i) {
    m_factors[i] = brightnessQ16 * HORN_MAP[i].factorPct / 100;
  }
}

void LedOutput::show(const LogicalFrame& frame) {
  for (uint8_t horn = 0; horn < HORN_COUNT; ++horn) {
    Adafruit_NeoPixel& strip = m_strips[horn];
    for (uint16_t i = 0; i < N_PHYSICAL; ++i) {
      const MapEntry& entry = HORN_MAP[i];
      if (entry.logical == SKIPPED) {
        strip.setPixelColor(i, 0);
        continue;
      }
      const Rgb c = frame.horns[horn][entry.logical];
      const uint32_t f = m_factors[i];
      strip.setPixelColor(i, scaleChannel(c.r, f), scaleChannel(c.g, f), scaleChannel(c.b, f));
    }
    // Skipping unchanged frames saves CPU time and lets the core idle longer
    // during static scenes (NF-STROM-3).
    const uint32_t now = millis();
    const bool unchanged = m_started[horn] && memcmp(strip.getPixels(), m_lastSent[horn],
                                                     sizeof(m_lastSent[horn])) == 0;
    if (unchanged && now - m_lastShowMs[horn] < REFRESH_MS) continue;
    memcpy(m_lastSent[horn], strip.getPixels(), sizeof(m_lastSent[horn]));
    m_lastShowMs[horn] = now;
    m_started[horn] = true;
    strip.show();  // blocks for ~0.3 ms per strip
  }
}
