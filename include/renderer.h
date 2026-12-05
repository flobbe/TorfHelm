// Turns the current scene into one frame of logical LED colors per horn (F-HORN-*).
#pragma once

#include <stdint.h>

#include "animation.h"
#include "color.h"
#include "config.h"
#include "effect.h"
#include "scene.h"

// Logical LEDs of both horns, index 0 = base (F-LED-3).
struct LogicalFrame {
  Rgb horns[HORN_COUNT][N_LOGICAL];
};

// F-OTA-5: fills both horns from base to tip, perMille = 0..1000.
void renderProgressBar(uint16_t perMille, Rgb color, LogicalFrame& out);

class Renderer {
 public:
  // Takes over a new (sanitized) scene. A layer restarts only if its effect or
  // animation changed, so parameter changes do not restart it. Animations must
  // have been loaded into animation(layer) before.
  void setScene(const Scene& scene);

  // Playback buffer of a layer, filled by the caller (main loop) from flash.
  Animation& animation(uint8_t layer) { return m_animations[layer]; }

  void render(uint32_t nowMs, LogicalFrame& out);

 private:
  void renderLayer(uint8_t layer, Rgb* leds, uint16_t count, uint32_t deltaMs);

  Scene m_scene{};
  EffectState m_states[HORN_COUNT]{};
  Animation m_animations[HORN_COUNT]{};
  uint32_t m_layerStartMs[HORN_COUNT]{};  // effect time when the layer (re)started
  uint32_t m_lastMs = 0;
  bool m_started = false;
  // Effect time scaled by the tempo factor; the remainder keeps the scaling exact.
  uint32_t m_effectTimeMs = 0;
  uint32_t m_tempoRemainder = 0;
};
