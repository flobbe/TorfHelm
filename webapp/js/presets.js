// Predefined animations for the editor. Each preset is built for the LED count of the
// connected helmet (index 0 = base), so it fits whatever mapping the firmware uses.

const RED = 0xFF0000;
const DARK_RED = 0x300000;
const WHITE = 0xFFFFFF;
const GREEN = 0x00C000;
const BLUE = 0x0040FF;
const OFF = 0x000000;

const frame = (colors, holdMs, fadeMs) => ({ colors, holdMs, fadeMs });
const all = (n, color) => new Array(n).fill(color);
const each = (n, colorAt) => Array.from({ length: n }, (_, i) => colorAt(i));

// hue 0..360 at full saturation and brightness -> 0xRRGGBB
function hue(degrees) {
  const channel = k => {
    const x = (k + degrees / 60) % 6;
    return Math.round(255 * (1 - Math.max(0, Math.min(x, 4 - x, 1))));
  };
  return (channel(5) << 16) | (channel(3) << 8) | channel(1);
}

const scale = (color, level) =>
  (Math.round(((color >> 16) & 0xFF) * level) << 16) |
  (Math.round(((color >> 8) & 0xFF) * level) << 8) |
  Math.round((color & 0xFF) * level);

export const PRESETS = [
  {
    name: 'Zuckerstange',
    // Red and white stripes moving up the horn.
    build: n => [0, 1, 2, 3].map(step => frame(each(n, i => ((i - step + 4) % 4 < 2 ? RED : WHITE)), 150, 150)),
  },
  {
    name: 'Weihnachtslichter',
    build: n => [
      frame(each(n, i => (i % 2 ? GREEN : RED)), 600, 400),
      frame(each(n, i => (i % 2 ? RED : GREEN)), 600, 400),
    ],
  },
  {
    name: 'Herzschlag',
    build: n => [
      frame(all(n, RED), 100, 150),
      frame(all(n, DARK_RED), 50, 100),
      frame(all(n, RED), 100, 400),
      frame(all(n, OFF), 700, 0),
    ],
  },
  {
    name: 'Glut',
    // Slowly glowing embers: every LED wanders between dim and bright red.
    build: n => [0, 1, 2, 3].map(step => frame(
      each(n, i => scale(i % 3 === 2 ? 0xFF3000 : RED, [0.25, 1, 0.5, 0.8][(i + step * 3) % 4])), 0, 700)),
  },
  {
    name: 'Blaulicht',
    // Double flash on the lower half, then on the upper half.
    build: n => {
      const lower = each(n, i => (i < n / 2 ? BLUE : OFF));
      const upper = each(n, i => (i >= n / 2 ? BLUE : OFF));
      return [
        frame(lower, 80, 0), frame(all(n, OFF), 60, 0), frame(lower, 80, 0), frame(all(n, OFF), 60, 0),
        frame(upper, 80, 0), frame(all(n, OFF), 60, 0), frame(upper, 80, 0), frame(all(n, OFF), 300, 0),
      ];
    },
  },
  {
    name: 'Regenbogen-Treppe',
    // Fills up LED by LED in rainbow colours, shows the full rainbow, then starts over.
    build: n => {
      const rainbow = each(n, i => hue((i * 300) / Math.max(1, n - 1)));
      return [
        ...Array.from({ length: n }, (_, k) => frame(each(n, i => (i <= k ? rainbow[i] : OFF)), 120, 0)),
        frame(rainbow, 600, 300),
        frame(all(n, OFF), 300, 0),
      ];
    },
  },
  {
    name: 'Blitz',
    build: n => [
      frame(all(n, WHITE), 50, 0),
      frame(all(n, OFF), 80, 0),
      frame(all(n, WHITE), 50, 0),
      frame(all(n, OFF), 1500, 0),
    ],
  },
];
