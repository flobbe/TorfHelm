#include "renderer.h"

#include <Arduino.h>
#include <string.h>

#include "effect_registry.h"

void Renderer::setScene(const Scene& scene) {
  const bool modeChanged = scene.mode != m_scene.mode;
  for (uint8_t i = 0; i < HORN_COUNT; ++i) {
    const Layer& next = scene.layers[i];
    const Layer& prev = m_scene.layers[i];
    if (modeChanged || next.source != prev.source || next.id != prev.id) {
      memset(&m_states[i], 0, sizeof(m_states[i]));
      m_layerStartMs[i] = m_effectTimeMs;
    }
  }
  m_scene = scene;
}

void Renderer::render(uint32_t nowMs, LogicalFrame& out) {
  // Unsigned difference stays correct across the millis() overflow (NF-STIL-12).
  const uint32_t realDeltaMs = m_started ? nowMs - m_lastMs : 0;
  m_lastMs = nowMs;
  m_started = true;

  const uint32_t scaled = realDeltaMs * m_scene.tempoPercent + m_tempoRemainder;
  const uint32_t deltaMs = scaled / 100;
  m_tempoRemainder = scaled % 100;
  m_effectTimeMs += deltaMs;

  Rgb (&left)[N_LOGICAL] = out.horns[static_cast<uint8_t>(Horn::LEFT)];
  Rgb (&right)[N_LOGICAL] = out.horns[static_cast<uint8_t>(Horn::RIGHT)];

  switch (m_scene.mode) {
    case HornMode::MIRRORED:
      renderLayer(0, left, N_LOGICAL, deltaMs);
      memcpy(right, left, sizeof(left));
      break;

    case HornMode::SEPARATE:
      renderLayer(0, left, N_LOGICAL, deltaMs);
      renderLayer(1, right, N_LOGICAL, deltaMs);
      break;

    case HornMode::CONTINUOUS: {
      // Animations (F-KEY-1) and per-horn effects are shown mirrored here.
      const Layer& layer = m_scene.layers[0];
      if (layer.source == LayerSource::ANIMATION || effectById(layer.id).isPerHorn()) {
        renderLayer(0, left, N_LOGICAL, deltaMs);
        memcpy(right, left, sizeof(left));
        break;
      }
      // Strip runs left tip -> left base -> right base -> right tip, but both
      // horns are indexed base -> tip, so the left half is reversed.
      Rgb strip[N_CONTINUOUS];
      renderLayer(0, strip, N_CONTINUOUS, deltaMs);
      for (uint16_t i = 0; i < N_LOGICAL; ++i) {
        left[i] = strip[N_LOGICAL - 1 - i];
        right[i] = strip[N_LOGICAL + i];
      }
      break;
    }
  }
}

void Renderer::renderLayer(uint8_t layer, Rgb* leds, uint16_t count, uint32_t deltaMs) {
  const Layer& l = m_scene.layers[layer];
  const uint32_t timeMs = m_effectTimeMs - m_layerStartMs[layer];
  if (l.source == LayerSource::ANIMATION) {
    renderAnimation(m_animations[layer], timeMs, leds);  // count is always N_LOGICAL here
    return;
  }
  const RenderContext ctx{timeMs, deltaMs, l.params, &m_states[layer]};
  effectById(l.id).render(ctx, leds, count);
}

void renderProgressBar(uint16_t perMille, Rgb color, LogicalFrame& out) {
  // Position in 1/255 LED steps, so the next LED fades in smoothly.
  const uint32_t clamped = min<uint16_t>(perMille, 1000);
  const uint32_t filled = clamped * N_LOGICAL * 255 / 1000;
  for (uint16_t i = 0; i < N_LOGICAL; ++i) {
    const uint32_t start = i * 255u;
    const uint8_t level = filled >= start + 255 ? 255 : (filled > start ? filled - start : 0);
    const Rgb c = scaleColor(color, level);
    for (Rgb(&horn)[N_LOGICAL] : out.horns) horn[i] = c;
  }
}
