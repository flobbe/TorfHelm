// Base class for built-in effects (F-EFF-*).
//
// An effect renders one frame into a buffer of logical LEDs. It does not know
// about horns, mapping or global brightness: the renderer passes N_LOGICAL
// LEDs (mirrored/separate mode) or N_CONTINUOUS LEDs (continuous mode).
#pragma once

#include <stdint.h>

#include "color.h"
#include "config.h"

constexpr uint8_t MAX_PARAMS = 4;

enum class ParamType : uint8_t {
  COLOR,   // value is 0xRRGGBB
  NUMBER,  // value is in [min, max]
  CHOICE,  // value is an index into the '|'-separated choices
};

// Self-description of one parameter, read by the app to build its controls (F-EFF-2).
struct ParamDesc {
  const char* name;     // shown in the app (German UI text)
  ParamType type;
  uint32_t min;
  uint32_t max;
  uint32_t defaultValue;
  const char* choices;  // CHOICE only, e.g. "Aufwärts|Abwärts"; nullptr otherwise
};

// Per-layer scratch memory for effects that need state between frames (e.g. fire).
// The renderer zeroes it whenever the effect of a layer changes.
struct EffectState {
  uint8_t bytes[4 * N_CONTINUOUS];
};

struct RenderContext {
  uint32_t timeMs;       // effect time, already scaled by the global tempo factor
  uint32_t deltaMs;      // scaled time since the previous frame
  const uint32_t* params;  // MAX_PARAMS values, validated against the ParamDesc ranges
  EffectState* state;
};

class Effect {
 public:
  constexpr Effect(const char* name, const ParamDesc* params, uint8_t paramCount)
      : m_name(name), m_params(params), m_paramCount(paramCount) {}
  virtual ~Effect() = default;

  const char* name() const { return m_name; }
  uint8_t paramCount() const { return m_paramCount; }
  const ParamDesc& param(uint8_t index) const { return m_params[index]; }

  virtual void render(const RenderContext& ctx, Rgb* leds, uint16_t count) const = 0;

  // True for effects that only make sense along one horn from base to tip
  // (e.g. "fill from bottom"). In continuous mode the renderer then shows
  // them mirrored on both horns instead of running over the whole strip.
  virtual bool isPerHorn() const { return false; }

 private:
  const char* m_name;  // shown in the app (German UI text)
  const ParamDesc* m_params;
  uint8_t m_paramCount;
};
