// Custom keyframe animations (F-KEY-*): binary format and player.
//
// Blob format (upload, storage and download; see PROTOKOLL.md), little-endian:
//   u8  formatVersion (= ANIMATION_FORMAT_VERSION)
//   u8  ledCount       logical LEDs per horn at creation time (F-KEY-5a)
//   u8  keyframeCount  1..MAX_KEYFRAMES
//   u8  nameLen        1..MAX_ANIMATION_NAME_LEN
//   u8  name[MAX_ANIMATION_NAME_LEN]  UTF-8, zero padded
//   keyframeCount x { u8 rgb[ledCount * 3], u16 holdMs, u16 fadeMs }
// On flash the blob is followed by its CRC-32 (u32).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "color.h"
#include "config.h"
#include "result_code.h"

constexpr uint8_t ANIMATION_FORMAT_VERSION = 1;
constexpr size_t ANIMATION_HEADER_LEN = 4 + MAX_ANIMATION_NAME_LEN;
constexpr size_t KEYFRAME_WIRE_LEN = N_LOGICAL * 3 + 4;
constexpr size_t MAX_ANIMATION_BLOB_LEN = ANIMATION_HEADER_LEN + MAX_KEYFRAMES * KEYFRAME_WIRE_LEN;

struct Keyframe {
  Rgb leds[N_LOGICAL];
  uint16_t holdMs;
  uint16_t fadeMs;  // 0 = hard switch to the next keyframe (F-KEY-2)
};

struct Animation {
  uint8_t keyframeCount;
  Keyframe keyframes[MAX_KEYFRAMES];
};

struct AnimationInfo {
  bool used;
  uint8_t keyframeCount;
  uint8_t nameLen;
  char name[MAX_ANIMATION_NAME_LEN];  // not zero terminated
};

// Validates a blob (without CRC). `animation` and `info` may be nullptr.
ResultCode parseAnimation(const uint8_t* blob, size_t len, Animation* animation,
                          AnimationInfo* info);

// Renders the animation at the given (tempo scaled) time; loops endlessly (F-KEY-3).
void renderAnimation(const Animation& animation, uint32_t timeMs, Rgb* leds);
