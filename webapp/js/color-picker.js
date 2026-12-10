// Touch friendly colour picker (F-APP-24): preset swatches, and behind the rainbow
// swatch sliders for hue, saturation and (optionally) brightness. Replaces the native
// <input type=color>, whose dialog is fiddly on phones.

import { h, toHex } from './ui.js';

export const PRESETS = [0xFF0000, 0xFF6000, 0xFFC000, 0x00FF00, 0x00FFFF, 0x0040FF, 0xA000FF, 0xFF0080, 0xFFFFFF];

// Pickers whose slider panel is open, by key. Survives re-rendering of the views.
const openPanels = new Set();

function rgbToHsv(color) {
  const r = ((color >> 16) & 0xFF) / 255;
  const g = ((color >> 8) & 0xFF) / 255;
  const b = (color & 0xFF) / 255;
  const max = Math.max(r, g, b);
  const delta = max - Math.min(r, g, b);
  let hue = 0;
  if (delta) {
    if (max === r) hue = ((g - b) / delta + 6) % 6;
    else if (max === g) hue = (b - r) / delta + 2;
    else hue = (r - g) / delta + 4;
  }
  return {
    h: Math.round(hue * 60) % 360,
    s: max ? Math.round((delta / max) * 100) : 0,
    v: Math.round(max * 100),
  };
}

function hsvToRgb({ h: hue, s, v }) {
  const channel = n => {
    const k = (n + hue / 60) % 6;
    return Math.round((v / 100) * (1 - (s / 100) * Math.max(0, Math.min(k, 4 - k, 1))) * 255);
  };
  return (channel(5) << 16) | (channel(3) << 8) | channel(1);
}

// value: 0xRRGGBB; onChange(color) is called while the user picks.
// key: identifies the picker across re-renders (keeps the slider panel open).
// withOff: adds an "off" (black) swatch; withBrightness: adds a brightness slider.
// The returned element has setColor(color) to show a value changed elsewhere.
export function colorPicker({ value, onChange, key, withOff = false, withBrightness = false }) {
  const presets = withOff ? [...PRESETS, 0x000000] : PRESETS;
  let color = value;
  let hsv = rgbToHsv(value);

  const swatches = presets.map(c => h('button', {
    type: 'button',
    class: c ? 'swatch' : 'swatch off',
    style: { background: toHex(c) },
    'aria-label': c ? toHex(c) : 'Aus',
    onclick: () => pick(c),
  }, c ? '' : 'aus'));

  const panel = h('div', { class: 'cp-panel', hidden: !openPanels.has(key) });
  const customButton = h('button', {
    type: 'button',
    class: 'swatch custom',
    'aria-label': 'Eigene Farbe',
    onclick: () => {
      panel.hidden = !panel.hidden;
      if (panel.hidden) openPanels.delete(key);
      else openPanels.add(key);
      update();
    },
  });

  const slider = (label, channel, max) => {
    const input = h('input', {
      type: 'range', class: 'cp-range', min: 0, max, 'aria-label': label,
      oninput: e => {
        hsv = { ...hsv, [channel]: Number(e.target.value) };
        color = hsvToRgb(hsv);
        update();
        onChange(color);
      },
    });
    return { input, row: h('label', { class: 'cp-row' }, h('span', {}, label), input) };
  };
  const hue = slider('Farbton', 'h', 359);
  const saturation = slider('Sättigung', 's', 100);
  const brightness = withBrightness ? slider('Helligkeit', 'v', 100) : null;
  const preview = h('span', { class: 'cp-preview' });
  panel.append(hue.row, saturation.row, brightness ? brightness.row : '', preview);

  function update() {
    const custom = !presets.includes(color);
    swatches.forEach((swatch, i) => swatch.setAttribute('aria-pressed', String(presets[i] === color)));
    customButton.setAttribute('aria-pressed', String(custom));
    customButton.setAttribute('aria-expanded', String(!panel.hidden));
    customButton.style.background = custom ? toHex(color) : '';
    hue.input.value = hsv.h;
    saturation.input.value = hsv.s;
    saturation.input.style.backgroundImage =
      `linear-gradient(to right, ${toHex(hsvToRgb({ ...hsv, s: 0, v: 100 }))}, ${toHex(hsvToRgb({ ...hsv, s: 100, v: 100 }))})`;
    if (brightness) {
      brightness.input.value = hsv.v;
      brightness.input.style.backgroundImage =
        `linear-gradient(to right, #000, ${toHex(hsvToRgb({ ...hsv, v: 100 }))})`;
    }
    preview.style.background = toHex(color);
    preview.textContent = toHex(color).toUpperCase();
  }

  // Keeps the hue of greys and black, so the sliders do not jump.
  function adopt(c) {
    const next = rgbToHsv(c);
    hsv = next.s === 0 || next.v === 0 ? { ...next, h: hsv.h, s: next.v === 0 ? hsv.s : 0 } : next;
    color = c;
  }

  function pick(c) {
    adopt(c);
    update();
    onChange(c);
  }

  const el = h('div', { class: 'cp' }, h('div', { class: 'palette' }, swatches, customButton), panel);
  el.setColor = c => {
    if (c === color) return;
    adopt(c);
    update();
  };
  update();
  return el;
}
