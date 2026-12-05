// List of all built-in effects (NF-WART-2).
#pragma once

#include <stdint.h>

#include "effect.h"

// Effect IDs are stored in the start scene and sent over BLE. Append new
// effects at the end and never reorder or reuse IDs.
enum class EffectId : uint8_t {
  OFF = 0,
  SOLID = 1,
  CHASE = 2,
  BREATHE = 3,
  FIRE = 4,
  RAINBOW = 5,
  TWO_COLORS = 6,
  SPARKLE = 7,
  FILL = 8,
};

uint8_t effectCount();
bool isValidEffectId(uint8_t id);
// Returns the "off" effect for unknown IDs.
const Effect& effectById(uint8_t id);

// Fills params[0..MAX_PARAMS) with the effect's default values (unused slots = 0).
void defaultParams(uint8_t id, uint32_t* params);
// Clamps params into the effect's declared ranges. Returns false if any value was changed.
bool clampParams(uint8_t id, uint32_t* params);
