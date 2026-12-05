// Scene: the complete display state of a helmet (see ANFORDERUNGEN.md, section 3).
#pragma once

#include <stdint.h>

#include "effect.h"

enum class HornMode : uint8_t {
  MIRRORED = 0,    // both horns show layer 0 in sync (F-HORN-1)
  SEPARATE = 1,    // left horn shows layer 0, right horn layer 1 (F-HORN-2)
  CONTINUOUS = 2,  // layer 0 over both horns, left tip -> right tip (F-HORN-3)
};

enum class Horn : uint8_t { LEFT = 0, RIGHT = 1 };
constexpr uint8_t HORN_COUNT = 2;

constexpr uint8_t BRIGHTNESS_MIN = 1;
constexpr uint8_t BRIGHTNESS_MAX = 100;
constexpr uint8_t BRIGHTNESS_DEFAULT = 50;

constexpr uint16_t TEMPO_MIN_PERCENT = 25;
constexpr uint16_t TEMPO_MAX_PERCENT = 400;
constexpr uint16_t TEMPO_DEFAULT_PERCENT = 100;

enum class LayerSource : uint8_t {
  EFFECT = 0,     // id = EffectId, params used
  ANIMATION = 1,  // id = animation slot (F-KEY-*), params unused (F-KEY-9)
};

// What one horn (or both, depending on the mode) shows.
struct Layer {
  LayerSource source;
  uint8_t id;
  uint32_t params[MAX_PARAMS];
};

// In-memory representation. The BLE/NVS wire format is defined separately (NF-STIL-11).
struct Scene {
  HornMode mode;
  uint8_t brightness;     // 1..100, relative to MAX_BRIGHTNESS (F-LED-4)
  uint16_t tempoPercent;  // global tempo factor (F-KEY-9)
  Layer layers[HORN_COUNT];
};

// Fallback scene when no valid start scene exists (F-PERS-3).
Scene defaultScene();

// Clamps all values into valid ranges and replaces unknown effects with "off".
// Does not check whether a referenced animation exists.
// Returns false if anything had to be changed (NF-ROB-1).
bool sanitizeScene(Scene& scene);

// Layers actually shown in the scene's mode (1 or 2).
uint8_t activeLayerCount(const Scene& scene);

// ---- Wire format (BLE scene characteristic and start scene in NVS) ----
// See PROTOKOLL.md. All integers little-endian.
constexpr uint8_t SCENE_FORMAT_VERSION = 1;
constexpr size_t SCENE_LAYER_WIRE_LEN = 2 + 4 * MAX_PARAMS;
constexpr size_t SCENE_WIRE_LEN = 5 + HORN_COUNT * SCENE_LAYER_WIRE_LEN;
static_assert(SCENE_WIRE_LEN == 41, "scene wire format changed: update PROTOKOLL.md");

void encodeScene(const Scene& scene, uint8_t (&out)[SCENE_WIRE_LEN]);
// Returns false on wrong length/version or if any value is out of range.
bool decodeScene(const uint8_t* data, size_t len, Scene& out);
