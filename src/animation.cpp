#include "animation.h"

#include <string.h>

#include "crc32.h"

ResultCode parseAnimation(const uint8_t* blob, size_t len, Animation* animation,
                          AnimationInfo* info) {
  if (len < ANIMATION_HEADER_LEN || blob[0] != ANIMATION_FORMAT_VERSION) {
    return ResultCode::BAD_FORMAT;
  }
  const uint8_t ledCount = blob[1];
  const uint8_t keyframeCount = blob[2];
  const uint8_t nameLen = blob[3];
  if (ledCount != N_LOGICAL) return ResultCode::LED_COUNT_MISMATCH;
  if (keyframeCount == 0 || keyframeCount > MAX_KEYFRAMES || nameLen == 0 ||
      nameLen > MAX_ANIMATION_NAME_LEN ||
      len != ANIMATION_HEADER_LEN + keyframeCount * KEYFRAME_WIRE_LEN) {
    return ResultCode::BAD_FORMAT;
  }

  if (info != nullptr) {
    info->used = true;
    info->keyframeCount = keyframeCount;
    info->nameLen = nameLen;
    memcpy(info->name, &blob[4], MAX_ANIMATION_NAME_LEN);
  }
  if (animation != nullptr) {
    animation->keyframeCount = keyframeCount;
    const uint8_t* p = &blob[ANIMATION_HEADER_LEN];
    for (uint8_t k = 0; k < keyframeCount; ++k) {
      Keyframe& kf = animation->keyframes[k];
      for (uint16_t i = 0; i < N_LOGICAL; ++i) kf.leds[i] = {p[3 * i], p[3 * i + 1], p[3 * i + 2]};
      kf.holdMs = readU16Le(&p[N_LOGICAL * 3]);
      kf.fadeMs = readU16Le(&p[N_LOGICAL * 3 + 2]);
      p += KEYFRAME_WIRE_LEN;
    }
  }
  return ResultCode::OK;
}

void renderAnimation(const Animation& animation, uint32_t timeMs, Rgb* leds) {
  const uint8_t count = animation.keyframeCount;
  uint32_t totalMs = 0;
  for (uint8_t k = 0; k < count; ++k) {
    totalMs += animation.keyframes[k].holdMs + animation.keyframes[k].fadeMs;
  }
  if (count == 0) {
    for (uint16_t i = 0; i < N_LOGICAL; ++i) leds[i] = BLACK;
    return;
  }
  if (totalMs == 0) {  // all times 0: show the first keyframe
    memcpy(leds, animation.keyframes[0].leds, sizeof(animation.keyframes[0].leds));
    return;
  }

  uint32_t t = timeMs % totalMs;
  for (uint8_t k = 0; k < count; ++k) {
    const Keyframe& kf = animation.keyframes[k];
    if (t < kf.holdMs) {
      memcpy(leds, kf.leds, sizeof(kf.leds));
      return;
    }
    t -= kf.holdMs;
    if (t < kf.fadeMs) {
      // F-KEY-2: linear blend towards the next keyframe (wraps to the first).
      const Keyframe& next = animation.keyframes[(k + 1) % count];
      const uint8_t blend = t * 255 / kf.fadeMs;
      for (uint16_t i = 0; i < N_LOGICAL; ++i) leds[i] = lerpColor(kf.leds[i], next.leds[i], blend);
      return;
    }
    t -= kf.fadeMs;
  }
}
