// Writes logical frames to the two physical strips (F-LED-*, F-MAP-*).
//
// All LED output must go through this class so the mapping and the
// brightness limit always apply (F-MAP-5).
#pragma once

#include <Adafruit_NeoPixel.h>
#include <stdint.h>

#include "renderer.h"

class LedOutput {
 public:
  LedOutput();

  void begin();
  // Global brightness 1..100 (F-LED-4), gamma corrected (F-LED-5).
  void setBrightness(uint8_t percent);
  void show(const LogicalFrame& frame);

 private:
  Adafruit_NeoPixel m_strips[HORN_COUNT];
  // Per physical LED: brightness * mapping factor as 16.16 fixed point.
  uint32_t m_factors[N_PHYSICAL]{};
  // Last bytes sent per strip; unchanged frames are not sent again.
  uint8_t m_lastSent[HORN_COUNT][N_PHYSICAL * 3]{};
  uint32_t m_lastShowMs[HORN_COUNT]{};
  bool m_started[HORN_COUNT]{};
};
