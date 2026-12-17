// Built-in effects and the effect registry (F-EFF-*, NF-WART-2).
//
// Adding an effect: write a class derived from Effect, add an EffectId and
// append an instance to EFFECTS at the bottom of this file.

#include <Arduino.h>
#include <math.h>

#include "effect_registry.h"

namespace {

constexpr uint32_t RED = 0xFF0000;  // default color of all effects (F-EFF-5)

// ---------------- Off ----------------

class OffEffect : public Effect {
 public:
  constexpr OffEffect() : Effect("Aus", nullptr, 0) {}

  void render(const RenderContext&, Rgb* leds, uint16_t count) const override {
    for (uint16_t i = 0; i < count; ++i) leds[i] = BLACK;
  }
};

// ---------------- Solid color ----------------

constexpr ParamDesc SOLID_PARAMS[] = {
    {"Farbe", ParamType::COLOR, 0, 0xFFFFFF, RED, nullptr},
};

class SolidEffect : public Effect {
 public:
  constexpr SolidEffect() : Effect("Statische Farbe", SOLID_PARAMS, 1) {}

  void render(const RenderContext& ctx, Rgb* leds, uint16_t count) const override {
    const Rgb color = rgbFromHex(ctx.params[0]);
    for (uint16_t i = 0; i < count; ++i) leds[i] = color;
  }
};

// ---------------- Chase (running light) ----------------

constexpr ParamDesc CHASE_PARAMS[] = {
    {"Farbe", ParamType::COLOR, 0, 0xFFFFFF, RED, nullptr},
    {"Schrittdauer (ms)", ParamType::NUMBER, 20, 1000, 120, nullptr},
    {"Schweiflänge", ParamType::NUMBER, 0, N_CONTINUOUS - 1, 2, nullptr},
    {"Richtung", ParamType::CHOICE, 0, 2, 0, "Aufwärts|Abwärts|Hin und Her"},
};

class ChaseEffect : public Effect {
 public:
  constexpr ChaseEffect() : Effect("Lauflicht", CHASE_PARAMS, 4) {}

  void render(const RenderContext& ctx, Rgb* leds, uint16_t count) const override {
    const Rgb color = rgbFromHex(ctx.params[0]);
    const uint32_t stepMs = ctx.params[1];
    const uint32_t tail = min<uint32_t>(ctx.params[2], count - 1);
    const uint32_t step = ctx.timeMs / stepMs;

    uint16_t head;
    bool downwards;
    bool wraps;  // up/down run around the ends, so the tail continues at the other end
    switch (ctx.params[3]) {
      case 1:  // down
        head = count - 1 - step % count;
        downwards = true;
        wraps = true;
        break;
      case 2: {  // back and forth: 0 .. count-1 .. 1, the tail never wraps
        const uint32_t period = count > 1 ? 2u * (count - 1) : 1;
        const uint32_t pos = step % period;
        downwards = pos >= count;
        head = pos < count ? pos : period - pos;
        wraps = false;
        break;
      }
      default:  // up
        head = step % count;
        downwards = false;
        wraps = true;
        break;
    }

    for (uint16_t i = 0; i < count; ++i) {
      // Distance behind the head, against the running direction.
      int32_t dist = downwards ? static_cast<int32_t>(i) - head : static_cast<int32_t>(head) - i;
      if (dist < 0) {
        if (!wraps) {
          leds[i] = BLACK;
          continue;
        }
        dist += count;
      }
      if (static_cast<uint32_t>(dist) > tail) {
        leds[i] = BLACK;
        continue;
      }
      const uint8_t level = 255 - dist * 255 / (tail + 1);
      leds[i] = scaleColor(color, level);
    }
  }
};

// ---------------- Breathe ----------------

constexpr ParamDesc BREATHE_PARAMS[] = {
    {"Farbe", ParamType::COLOR, 0, 0xFFFFFF, RED, nullptr},
    {"Periode (ms)", ParamType::NUMBER, 500, 10000, 3000, nullptr},
};

class BreatheEffect : public Effect {
 public:
  constexpr BreatheEffect() : Effect("Pulsieren", BREATHE_PARAMS, 2) {}

  void render(const RenderContext& ctx, Rgb* leds, uint16_t count) const override {
    const Rgb color = rgbFromHex(ctx.params[0]);
    const uint32_t periodMs = ctx.params[1];
    const float phase = static_cast<float>(ctx.timeMs % periodMs) / periodMs;
    // sin^2 gives a soft fade in and out with a short dark moment.
    const float s = sinf(phase * PI);
    const uint8_t level = static_cast<uint8_t>(s * s * 255.0f + 0.5f);
    const Rgb out = scaleColor(color, level);
    for (uint16_t i = 0; i < count; ++i) leds[i] = out;
  }
};

// ---------------- Fire / flicker ----------------

constexpr ParamDesc FIRE_PARAMS[] = {
    {"Palette", ParamType::CHOICE, 0, 2, 0, "Feuer|Eis|Gift"},
    {"Intensität", ParamType::NUMBER, 1, 100, 60, nullptr},
};

// Per-LED flicker without a direction, so it looks the same in every horn mode.
class FireEffect : public Effect {
 public:
  constexpr FireEffect() : Effect("Feuer", FIRE_PARAMS, 2) {}

  void render(const RenderContext& ctx, Rgb* leds, uint16_t count) const override {
    const uint8_t palette = ctx.params[0];
    const uint32_t intensity = ctx.params[1];

    // Layout of the scratch memory: [0..3] time accumulator, then one heat byte per LED.
    uint8_t* bytes = ctx.state->bytes;
    uint32_t accMs;
    memcpy(&accMs, bytes, sizeof(accMs));
    uint8_t* heat = bytes + sizeof(accMs);
    static_assert(sizeof(uint32_t) + N_CONTINUOUS <= sizeof(EffectState::bytes),
                  "EffectState too small for fire");

    // Simulate in fixed steps so the look does not depend on the frame rate.
    accMs += ctx.deltaMs;
    while (accMs >= STEP_MS) {
      accMs -= STEP_MS;
      step(heat, count, intensity);
    }
    memcpy(bytes, &accMs, sizeof(accMs));

    for (uint16_t i = 0; i < count; ++i) leds[i] = heatColor(heat[i], palette);
  }

 private:
  static constexpr uint32_t STEP_MS = 30;

  static void step(uint8_t* heat, uint16_t count, uint32_t intensity) {
    for (uint16_t i = 0; i < count; ++i) {
      // Cool down, occasionally flare up.
      const uint8_t cooling = random(8, 30);
      heat[i] = heat[i] > cooling ? heat[i] - cooling : 0;
      if (static_cast<uint32_t>(random(100)) < intensity / 3 + 5) {
        heat[i] = max<uint8_t>(heat[i], random(160, 256));
      }
    }
    // Smooth with neighbors so the LEDs do not flicker independently.
    uint8_t prev = heat[0];
    for (uint16_t i = 1; i + 1 < count; ++i) {
      const uint8_t current = heat[i];
      heat[i] = (prev + 2 * current + heat[i + 1]) / 4;
      prev = current;
    }
    // Keep a minimal glow so the horn never goes completely dark.
    const uint8_t floorHeat = 40 + intensity / 2;
    for (uint16_t i = 0; i < count; ++i) heat[i] = max(heat[i], floorHeat);
  }

  // Heat 0..255 -> color: dark -> primary channel -> primary + half secondary.
  static Rgb heatColor(uint8_t heat, uint8_t palette) {
    const uint8_t primary = heat < 128 ? heat * 2 : 255;
    const uint8_t secondary = heat < 128 ? 0 : (heat - 128);
    switch (palette) {
      case 1:  // ice: blue with cyan tips
        return {0, secondary, primary};
      case 2:  // poison: green with yellow tips
        return {secondary, primary, 0};
      default:  // fire: red with orange tips
        return {primary, static_cast<uint8_t>(secondary / 2), 0};
    }
  }
};

// ---------------- Rainbow ----------------

constexpr ParamDesc RAINBOW_PARAMS[] = {
    {"Umlaufzeit (ms)", ParamType::NUMBER, 500, 20000, 4000, nullptr},
    {"Breite (%)", ParamType::NUMBER, 0, 400, 100, nullptr},
    {"Richtung", ParamType::CHOICE, 0, 1, 0, "Aufwärts|Abwärts"},
};

class RainbowEffect : public Effect {
 public:
  constexpr RainbowEffect() : Effect("Regenbogen", RAINBOW_PARAMS, 3) {}

  void render(const RenderContext& ctx, Rgb* leds, uint16_t count) const override {
    const uint32_t periodMs = ctx.params[0];
    const uint32_t widthPercent = ctx.params[1];  // 100 = one full color wheel over the strip
    const bool downwards = ctx.params[2] == 1;

    const uint8_t phase = (ctx.timeMs % periodMs) * 256 / periodMs;
    for (uint16_t i = 0; i < count; ++i) {
      // Wraps around the color wheel; values above 255 are intended.
      const uint32_t offset = i * 256 * widthPercent / 100 / count;
      // Subtracting the position makes the colors travel towards higher indices.
      const uint8_t hue = static_cast<uint8_t>(downwards ? 0u - phase - offset : phase - offset);
      leds[i] = hueToRgb(hue);
    }
  }
};

// ---------------- Two colors / blink ----------------

constexpr ParamDesc TWO_COLORS_PARAMS[] = {
    {"Farbe 1", ParamType::COLOR, 0, 0xFFFFFF, RED, nullptr},
    {"Farbe 2", ParamType::COLOR, 0, 0xFFFFFF, 0x000000, nullptr},
    {"Periode (ms)", ParamType::NUMBER, 100, 10000, 1000, nullptr},
    {"Übergang", ParamType::CHOICE, 0, 1, 0, "Hart|Weich"},
};

class TwoColorsEffect : public Effect {
 public:
  constexpr TwoColorsEffect() : Effect("Zwei Farben", TWO_COLORS_PARAMS, 4) {}

  void render(const RenderContext& ctx, Rgb* leds, uint16_t count) const override {
    const Rgb first = rgbFromHex(ctx.params[0]);
    const Rgb second = rgbFromHex(ctx.params[1]);
    const uint32_t periodMs = ctx.params[2];
    const bool soft = ctx.params[3] == 1;

    const float phase = static_cast<float>(ctx.timeMs % periodMs) / periodMs;
    Rgb out;
    if (soft) {
      const float blend = (1.0f - cosf(phase * 2.0f * PI)) * 0.5f;  // 0 -> 1 -> 0
      out = lerpColor(first, second, static_cast<uint8_t>(blend * 255.0f + 0.5f));
    } else {
      out = phase < 0.5f ? first : second;
    }
    for (uint16_t i = 0; i < count; ++i) leds[i] = out;
  }
};

// ---------------- Sparkle ----------------

constexpr ParamDesc SPARKLE_PARAMS[] = {
    {"Grundfarbe", ParamType::COLOR, 0, 0xFFFFFF, 0x400000, nullptr},
    {"Funkelfarbe", ParamType::COLOR, 0, 0xFFFFFF, 0xFFC080, nullptr},
    {"Dichte", ParamType::NUMBER, 1, 100, 30, nullptr},
};

class SparkleEffect : public Effect {
 public:
  constexpr SparkleEffect() : Effect("Funkeln", SPARKLE_PARAMS, 3) {}

  void render(const RenderContext& ctx, Rgb* leds, uint16_t count) const override {
    const Rgb base = rgbFromHex(ctx.params[0]);
    const Rgb sparkle = rgbFromHex(ctx.params[1]);
    const uint32_t density = ctx.params[2];

    // Scratch memory: [0..3] time accumulator, then one sparkle level per LED.
    uint8_t* bytes = ctx.state->bytes;
    uint32_t accMs;
    memcpy(&accMs, bytes, sizeof(accMs));
    uint8_t* level = bytes + sizeof(accMs);
    static_assert(sizeof(uint32_t) + N_CONTINUOUS <= sizeof(EffectState::bytes),
                  "EffectState too small for sparkle");

    accMs += ctx.deltaMs;
    while (accMs >= STEP_MS) {
      accMs -= STEP_MS;
      for (uint16_t i = 0; i < count; ++i) {
        level[i] = level[i] > FADE_PER_STEP ? level[i] - FADE_PER_STEP : 0;
      }
      // Density 100 = on average one new sparkle per step on a 7-LED horn.
      if (static_cast<uint32_t>(random(100 * N_LOGICAL)) < density * count) {
        level[random(count)] = 255;
      }
    }
    memcpy(bytes, &accMs, sizeof(accMs));

    for (uint16_t i = 0; i < count; ++i) leds[i] = lerpColor(base, sparkle, level[i]);
  }

 private:
  static constexpr uint32_t STEP_MS = 20;
  static constexpr uint8_t FADE_PER_STEP = 18;  // a sparkle fades out in ~0.3 s
};

// ---------------- Fill from bottom or top ----------------

constexpr ParamDesc FILL_PARAMS[] = {
    {"Farbe", ParamType::COLOR, 0, 0xFFFFFF, RED, nullptr},
    {"Dauer (ms)", ParamType::NUMBER, 200, 10000, 1500, nullptr},
    {"Ablauf", ParamType::CHOICE, 0, 1, 0, "Füllen, dann neu|Füllen und leeren"},
    {"Richtung", ParamType::CHOICE, 0, 1, 0, "Von unten|Von oben"},
};

class FillEffect : public Effect {
 public:
  constexpr FillEffect() : Effect("Füllen", FILL_PARAMS, 4) {}

  bool isPerHorn() const override { return true; }

  void render(const RenderContext& ctx, Rgb* leds, uint16_t count) const override {
    const Rgb color = rgbFromHex(ctx.params[0]);
    const uint32_t durationMs = ctx.params[1];
    const bool emptyAgain = ctx.params[2] == 1;
    const bool fromTop = ctx.params[3] == 1;

    // Fill level in 1/256 LED steps for a smooth front.
    uint32_t level;
    if (emptyAgain) {
      const uint32_t t = ctx.timeMs % (2 * durationMs);
      const uint32_t up = t < durationMs ? t : 2 * durationMs - t;
      level = up * count * 256 / durationMs;
    } else {
      // Stay full for a quarter of the duration before starting over.
      const uint32_t t = ctx.timeMs % (durationMs + durationMs / 4);
      level = min(t, durationMs) * count * 256 / durationMs;
    }
    for (uint16_t i = 0; i < count; ++i) {
      const uint32_t start = i * 256u;
      const uint8_t l = level >= start + 255 ? 255 : (level > start ? level - start : 0);
      leds[fromTop ? count - 1 - i : i] = scaleColor(color, l);
    }
  }
};

// ---------------- Registry ----------------

const OffEffect OFF_EFFECT;
const SolidEffect SOLID_EFFECT;
const ChaseEffect CHASE_EFFECT;
const BreatheEffect BREATHE_EFFECT;
const FireEffect FIRE_EFFECT;
const RainbowEffect RAINBOW_EFFECT;
const TwoColorsEffect TWO_COLORS_EFFECT;
const SparkleEffect SPARKLE_EFFECT;
const FillEffect FILL_EFFECT;

// Index = EffectId.
const Effect* const EFFECTS[] = {
    &OFF_EFFECT,     &SOLID_EFFECT,      &CHASE_EFFECT,   &BREATHE_EFFECT, &FIRE_EFFECT,
    &RAINBOW_EFFECT, &TWO_COLORS_EFFECT, &SPARKLE_EFFECT, &FILL_EFFECT,
};
constexpr uint8_t EFFECT_COUNT = sizeof(EFFECTS) / sizeof(EFFECTS[0]);
static_assert(static_cast<uint8_t>(EffectId::FILL) == EFFECT_COUNT - 1,
              "EffectId and EFFECTS are out of sync");

}  // namespace

uint8_t effectCount() { return EFFECT_COUNT; }

bool isValidEffectId(uint8_t id) { return id < EFFECT_COUNT; }

const Effect& effectById(uint8_t id) {
  return isValidEffectId(id) ? *EFFECTS[id] : OFF_EFFECT;
}

void defaultParams(uint8_t id, uint32_t* params) {
  const Effect& effect = effectById(id);
  for (uint8_t i = 0; i < MAX_PARAMS; ++i) {
    params[i] = i < effect.paramCount() ? effect.param(i).defaultValue : 0;
  }
}

bool clampParams(uint8_t id, uint32_t* params) {
  const Effect& effect = effectById(id);
  bool unchanged = true;
  for (uint8_t i = 0; i < MAX_PARAMS; ++i) {
    uint32_t value = 0;
    if (i < effect.paramCount()) {
      const ParamDesc& desc = effect.param(i);
      value = constrain(params[i], desc.min, desc.max);
    }
    if (value != params[i]) {
      params[i] = value;
      unchanged = false;
    }
  }
  return unchanged;
}
