#include "scene.h"

#include <Arduino.h>

#include "crc32.h"
#include "effect_registry.h"

Scene defaultScene() {
  Scene scene{};
  scene.mode = HornMode::MIRRORED;
  scene.brightness = BRIGHTNESS_DEFAULT;
  scene.tempoPercent = TEMPO_DEFAULT_PERCENT;
  for (Layer& layer : scene.layers) {
    layer.source = LayerSource::EFFECT;
    layer.id = static_cast<uint8_t>(EffectId::CHASE);
    defaultParams(layer.id, layer.params);
  }
  return scene;
}

bool sanitizeScene(Scene& scene) {
  bool unchanged = true;

  if (static_cast<uint8_t>(scene.mode) > static_cast<uint8_t>(HornMode::CONTINUOUS)) {
    scene.mode = HornMode::MIRRORED;
    unchanged = false;
  }

  const uint8_t brightness = constrain(scene.brightness, BRIGHTNESS_MIN, BRIGHTNESS_MAX);
  const uint16_t tempo = constrain(scene.tempoPercent, TEMPO_MIN_PERCENT, TEMPO_MAX_PERCENT);
  if (brightness != scene.brightness || tempo != scene.tempoPercent) {
    scene.brightness = brightness;
    scene.tempoPercent = tempo;
    unchanged = false;
  }

  for (Layer& layer : scene.layers) {
    const bool validSource = layer.source == LayerSource::EFFECT ||
                             (layer.source == LayerSource::ANIMATION && layer.id < MAX_ANIMATIONS);
    if (!validSource || (layer.source == LayerSource::EFFECT && !isValidEffectId(layer.id))) {
      layer.source = LayerSource::EFFECT;
      layer.id = static_cast<uint8_t>(EffectId::OFF);
      unchanged = false;
    }
    if (layer.source == LayerSource::EFFECT) {
      if (!clampParams(layer.id, layer.params)) unchanged = false;
    } else {
      for (uint32_t& p : layer.params) {
        if (p != 0) unchanged = false;
        p = 0;
      }
    }
  }
  return unchanged;
}

uint8_t activeLayerCount(const Scene& scene) { return scene.mode == HornMode::SEPARATE ? 2 : 1; }

void encodeScene(const Scene& scene, uint8_t (&out)[SCENE_WIRE_LEN]) {
  out[0] = SCENE_FORMAT_VERSION;
  out[1] = static_cast<uint8_t>(scene.mode);
  out[2] = scene.brightness;
  writeU16Le(&out[3], scene.tempoPercent);
  uint8_t* p = &out[5];
  for (const Layer& layer : scene.layers) {
    p[0] = static_cast<uint8_t>(layer.source);
    p[1] = layer.id;
    for (uint8_t i = 0; i < MAX_PARAMS; ++i) writeU32Le(&p[2 + 4 * i], layer.params[i]);
    p += SCENE_LAYER_WIRE_LEN;
  }
}

bool decodeScene(const uint8_t* data, size_t len, Scene& out) {
  if (len != SCENE_WIRE_LEN || data[0] != SCENE_FORMAT_VERSION) return false;
  Scene scene{};
  scene.mode = static_cast<HornMode>(data[1]);
  scene.brightness = data[2];
  scene.tempoPercent = readU16Le(&data[3]);
  const uint8_t* p = &data[5];
  for (Layer& layer : scene.layers) {
    layer.source = static_cast<LayerSource>(p[0]);
    layer.id = p[1];
    for (uint8_t i = 0; i < MAX_PARAMS; ++i) layer.params[i] = readU32Le(&p[2 + 4 * i]);
    p += SCENE_LAYER_WIRE_LEN;
  }
  // NF-ROB-1: reject instead of silently correcting.
  if (!sanitizeScene(scene)) return false;
  out = scene;
  return true;
}
