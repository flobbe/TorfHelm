// Keyframe playback for the preview (F-APP-15). Same rules as renderAnimation()
// in src/animation.cpp: hold, then blend linearly to the next keyframe, loop.

function lerp8(a, b, t) {
  return a + Math.trunc(((b - a) * t + 127) / 255);
}

function lerpColor(a, b, t) {
  return (lerp8(a >> 16, b >> 16, t) << 16) |
         (lerp8((a >> 8) & 0xFF, (b >> 8) & 0xFF, t) << 8) |
         lerp8(a & 0xFF, b & 0xFF, t);
}

export function totalDuration(animation) {
  return animation.keyframes.reduce((sum, kf) => sum + kf.holdMs + kf.fadeMs, 0);
}

// Returns the colors (0xRRGGBB, base first) at the given time.
export function renderAnimation(animation, timeMs) {
  const keyframes = animation.keyframes;
  if (keyframes.length === 0) return new Array(animation.leds).fill(0);
  const total = totalDuration(animation);
  if (total === 0) return [...keyframes[0].colors];

  let t = timeMs % total;
  for (let k = 0; k < keyframes.length; k++) {
    const kf = keyframes[k];
    if (t < kf.holdMs) return [...kf.colors];
    t -= kf.holdMs;
    if (t < kf.fadeMs) {
      const next = keyframes[(k + 1) % keyframes.length];
      const blend = Math.floor(t * 255 / kf.fadeMs);
      return kf.colors.map((c, i) => lerpColor(c, next.colors[i], blend));
    }
    t -= kf.fadeMs;
  }
  return [...keyframes[0].colors];
}
