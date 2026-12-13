// Animation editor with live preview (F-APP-13 .. F-APP-17).

import * as P from './protocol.js';
import { $, fill, h, toHex, toast } from './ui.js';
import { PRESETS, colorPicker } from './color-picker.js';
import {
  DEFAULT_LEDS, MAX_KEYFRAMES, MAX_TIME_MS, blankKeyframe, createAnimation, exportFile, importFile,
  loadLibrary, newId, saveLibrary,
} from './library.js';
import { renderAnimation, totalDuration } from './player.js';
import { PRESETS as ANIMATION_PRESETS } from './presets.js';

const SAVE_DELAY_MS = 300;

let getTargets = () => [];
let library = [];
let currentId = null;
let kfIndex = 0;
let paintColor = PRESETS[0];
let playing = true;
let previewStart = 0;
let pausedAt = 0;
let frameRequest = null;
let saveTimer = null;
let painting = false;
let uploading = false;
let visible = false;

// ---------------- Public API ----------------

export function initEditor({ targets }) {
  getTargets = targets;
  library = loadLibrary();
  currentId = library[0]?.id ?? null;
  window.addEventListener('pointerup', () => { painting = false; });
  window.addEventListener('pointercancel', () => { painting = false; });
}

export function showEditor(show) {
  visible = show;
  if (show) {
    render();
    startPreview();
  } else {
    stopPreview();
  }
}

// Adds an animation (e.g. downloaded from a helmet) and opens it.
export function addToEditor(animation) {
  const copy = { ...animation, id: newId() };
  library.push(copy);
  currentId = copy.id;
  kfIndex = 0;
  saveNow();
}

// Helmets were connected, disconnected or (de)selected.
export function targetsChanged() {
  if (visible) $('editor-upload')?.replaceWith(uploadSection(current()));
}

// ---------------- State helpers ----------------

function current() {
  return library.find(a => a.id === currentId) ?? null;
}

function saveNow() {
  clearTimeout(saveTimer);
  saveLibrary(library);
}

function changed() {
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => saveLibrary(library), SAVE_DELAY_MS);
  updateInfo();
}

function defaultLeds() {
  return getTargets()[0]?.info?.leds ?? DEFAULT_LEDS;
}

function ledStyle(color) {
  return color
    ? { background: toHex(color), boxShadow: `0 0 14px ${toHex(color)}` }
    : { background: '#222', boxShadow: 'none' };
}

// ---------------- Rendering ----------------

function render() {
  const anim = current();
  if (anim) kfIndex = Math.min(kfIndex, anim.keyframes.length - 1);
  fill($('view-editor'),
    librarySection(anim),
    anim ? editSection(anim) : null,
    anim ? uploadSection(anim) : null);
}

function librarySection(anim) {
  const fileInput = h('input', {
    type: 'file', accept: '.json,application/json', hidden: true,
    onchange: async e => {
      const file = e.target.files[0];
      e.target.value = '';
      if (!file) return;
      try {
        addToEditor(await importFile(file));
        render();
        toast('Animation importiert');
      } catch (err) {
        toast(err.message, true);
      }
    },
  });
  return h('section', {},
    h('h2', {}, 'Meine Animationen'),
    library.length
      ? h('select', {
        id: 'editor-select',
        'aria-label': 'Animation wählen',
        onchange: e => {
          currentId = e.target.value;
          kfIndex = 0;
          render();
        },
      }, library.map(a => h('option', { value: a.id, selected: a.id === currentId }, a.name)))
      : h('p', { class: 'muted' }, 'Noch keine Animation. Lege eine neue an oder nimm eine Vorlage.'),
    h('div', { class: 'row wrap', style: { marginTop: '10px' } },
      h('button', { class: 'primary', onclick: newAnimation }, 'Neu'),
      anim ? h('button', { onclick: duplicateAnimation }, 'Duplizieren') : null,
      anim ? h('button', { onclick: () => exportFile(anim) }, 'Exportieren') : null,
      h('button', { onclick: () => fileInput.click() }, 'Importieren'),
      fileInput,
      anim ? h('button', { class: 'danger', onclick: deleteAnimation }, 'Löschen') : null),
    h('select', {
      'aria-label': 'Vorlage hinzufügen',
      style: { marginTop: '10px' },
      onchange: e => {
        const preset = ANIMATION_PRESETS[Number(e.target.value)];
        e.target.value = '';
        if (preset) addPreset(preset);
      },
    },
    h('option', { value: '', selected: true }, 'Vorlage hinzufügen …'),
    ANIMATION_PRESETS.map((preset, i) => h('option', { value: i }, preset.name))),
    h('p', { class: 'hint' },
      'Animationen werden in diesem Browser gespeichert. Mit Exportieren und Importieren ' +
      'kommen sie auf andere Handys.'));
}

function editSection(anim) {
  const kf = anim.keyframes[kfIndex];
  const nameInput = h('input', {
    type: 'text', value: anim.name, 'aria-label': 'Name der Animation',
    oninput: e => {
      const name = e.target.value.trim();
      const valid = name.length > 0 && P.utf8Length(name) <= P.MAX_NAME_BYTES;
      e.target.classList.toggle('invalid', !valid);
      if (!valid) return;
      anim.name = name;
      const option = $('editor-select')?.querySelector(`option[value="${anim.id}"]`);
      if (option) option.textContent = name;
      changed();
    },
  });

  return h('section', { class: 'stack' },
    h('h2', {}, 'Bearbeiten'),
    nameInput,
    h('p', { class: 'hint' }, `1–${P.MAX_NAME_BYTES} Byte, Umlaute zählen doppelt.`),
    h('div', { class: 'horns' },
      h('div', { class: 'horn-box' },
        h('div', { class: 'muted' }, `Keyframe ${kfIndex + 1}`),
        hornView(kf.colors, true)),
      h('div', { class: 'horn-box' },
        h('div', { class: 'muted' }, 'Vorschau'),
        hornView(renderAnimation(anim, 0), false),
        h('button', { onclick: togglePlay }, playing ? 'Pause' : 'Abspielen'))),
    paletteRow(),
    h('div', { class: 'row' },
      h('button', { class: 'grow', onclick: () => setAll(paintColor) }, 'Alle in dieser Farbe'),
      h('button', { class: 'grow', onclick: () => setAll(0) }, 'Alle aus')),
    h('h3', {}, 'Keyframes'),
    timeline(anim),
    h('div', { class: 'row wrap' },
      h('button', { onclick: () => insertKeyframe(true), disabled: anim.keyframes.length >= MAX_KEYFRAMES },
        '+ Kopie'),
      h('button', { onclick: () => insertKeyframe(false), disabled: anim.keyframes.length >= MAX_KEYFRAMES },
        '+ Leer'),
      h('button', { onclick: () => moveKeyframe(-1), disabled: kfIndex === 0, 'aria-label': 'nach vorne' }, '◀'),
      h('button', {
        onclick: () => moveKeyframe(1), disabled: kfIndex === anim.keyframes.length - 1, 'aria-label': 'nach hinten',
      }, '▶'),
      h('button', { class: 'danger', onclick: deleteKeyframe, disabled: anim.keyframes.length === 1 }, 'Löschen')),
    timeField('Halten (ms)', kf.holdMs, v => { kf.holdMs = v; }),
    timeField('Übergang zum nächsten (ms)', kf.fadeMs, v => { kf.fadeMs = v; }),
    h('p', { class: 'hint' }, 'Übergang 0 = hart umschalten. Nach dem letzten Keyframe geht es mit dem ersten weiter.'),
    h('p', { class: 'muted', id: 'editor-info' }, infoText(anim)));
}

function hornView(colors, editable) {
  const horn = h('div', { class: editable ? 'horn editable' : 'horn', id: editable ? 'editor-horn' : 'preview' },
    colors.map((c, i) => h('div', {
      class: 'led', 'data-index': i, style: ledStyle(c), 'aria-label': `LED ${i + 1}`,
    })));
  if (editable) {
    // Tap or drag over the horn to paint (F-APP-13). Any point inside the horn
    // paints the vertically nearest LED, so the whole width is a touch target.
    const paintAt = e => {
      const box = horn.getBoundingClientRect();
      if (e.clientX < box.left || e.clientX > box.right || e.clientY < box.top || e.clientY > box.bottom) {
        return;
      }
      let nearest = null;
      let nearestDistance = Infinity;
      for (const led of horn.children) {
        const r = led.getBoundingClientRect();
        const distance = Math.abs(e.clientY - (r.top + r.height / 2));
        if (distance < nearestDistance) {
          nearest = led;
          nearestDistance = distance;
        }
      }
      if (nearest) setLed(Number(nearest.dataset.index), nearest);
    };
    horn.addEventListener('pointerdown', e => {
      painting = true;
      e.preventDefault();
      paintAt(e);
    });
    horn.addEventListener('pointermove', e => { if (painting) paintAt(e); });
  }
  return h('div', { class: 'horn-frame' },
    h('div', { class: 'hint' }, 'Spitze'), horn, h('div', { class: 'hint' }, 'Basis'));
}

function paletteRow() {
  return colorPicker({
    value: paintColor,
    key: 'editor',
    withOff: true,
    withBrightness: true,
    onChange: color => { paintColor = color; },
  });
}

function timeline(anim) {
  return h('div', { class: 'timeline', id: 'editor-timeline' },
    anim.keyframes.map((k, i) => h('button', {
      class: i === kfIndex ? 'thumb active' : 'thumb',
      'aria-label': `Keyframe ${i + 1}`,
      onclick: () => {
        kfIndex = i;
        render();
      },
    },
    h('span', { class: 'mini' }, k.colors.map(c => h('i', { style: { background: c ? toHex(c) : '#222' } }))),
    h('small', {}, i + 1))));
}

function timeField(label, value, set) {
  return h('div', { class: 'field' },
    h('label', {}, label),
    h('input', {
      type: 'number', min: 0, max: MAX_TIME_MS, step: 50, value, inputmode: 'numeric',
      oninput: e => {
        const v = Number(e.target.value);
        const valid = Number.isInteger(v) && v >= 0 && v <= MAX_TIME_MS;
        e.target.classList.toggle('invalid', !valid);
        if (!valid) return;
        set(v);
        changed();
      },
    }));
}

function uploadSection(anim) {
  const list = getTargets();
  const mismatch = anim ? list.filter(helmet => helmet.info.leds !== anim.leds) : [];
  return h('section', { id: 'editor-upload' },
    h('h2', {}, 'Auf Helme laden'),
    list.length
      ? h('p', { class: 'muted' }, `Ziel: ${list.map(helmet => helmet.name).join(', ')}`)
      : h('p', { class: 'muted' }, 'Unter „Steuerung“ einen oder mehrere Helme verbinden und auswählen.'),
    mismatch.length
      ? h('p', { class: 'warn' },
        `Diese Animation hat ${anim.leds} LEDs pro Horn, ${mismatch.map(m => m.name).join(', ')} ` +
        `aber ${mismatch[0].info.leds}. Dort kann sie nicht abgespielt werden.`)
      : null,
    h('button', { class: 'primary', disabled: !anim || list.length === 0 || uploading, onclick: upload },
      uploading ? 'Lade hoch …' : 'Hochladen und abspielen'),
    h('p', { class: 'hint' }, 'Eine Animation mit gleichem Namen wird auf dem Helm ersetzt.'));
}

function infoText(anim) {
  const seconds = (totalDuration(anim) / 1000).toFixed(1);
  return `${anim.keyframes.length} von ${MAX_KEYFRAMES} Keyframes · ${seconds} s pro Durchlauf · ` +
         `${anim.leds} LEDs pro Horn`;
}

function updateInfo() {
  const anim = current();
  const info = $('editor-info');
  if (anim && info) info.textContent = infoText(anim);
}

function refreshTimeline() {
  const old = $('editor-timeline');
  if (!old) return;
  const next = timeline(current());
  old.replaceWith(next);
  next.scrollLeft = old.scrollLeft;
}

// ---------------- Preview (F-APP-15) ----------------

function startPreview() {
  if (frameRequest !== null) return;
  previewStart = performance.now() - pausedAt;
  const step = now => {
    frameRequest = requestAnimationFrame(step);
    const anim = current();
    const preview = $('preview');
    if (!anim || !preview) return;
    const colors = renderAnimation(anim, playing ? now - previewStart : pausedAt);
    [...preview.children].forEach((led, i) => Object.assign(led.style, ledStyle(colors[i])));
  };
  frameRequest = requestAnimationFrame(step);
}

function stopPreview() {
  if (frameRequest !== null) cancelAnimationFrame(frameRequest);
  frameRequest = null;
  if (playing) pausedAt = performance.now() - previewStart;
}

function togglePlay(e) {
  const now = performance.now();
  if (playing) pausedAt = now - previewStart;
  else previewStart = now - pausedAt;
  playing = !playing;
  e.target.textContent = playing ? 'Pause' : 'Abspielen';
}

// ---------------- Editing actions ----------------

function setLed(index, element) {
  const kf = current().keyframes[kfIndex];
  if (kf.colors[index] === paintColor) return;
  kf.colors[index] = paintColor;
  Object.assign(element.style, ledStyle(paintColor));
  refreshTimeline();
  changed();
}

function setAll(color) {
  const kf = current().keyframes[kfIndex];
  kf.colors.fill(color);
  [...$('editor-horn').children].forEach(led => Object.assign(led.style, ledStyle(color)));
  refreshTimeline();
  changed();
}

function insertKeyframe(copy) {
  const anim = current();
  const source = anim.keyframes[kfIndex];
  const kf = copy ? { ...source, colors: [...source.colors] } : blankKeyframe(anim.leds);
  anim.keyframes.splice(kfIndex + 1, 0, kf);
  kfIndex += 1;
  changed();
  render();
}

function moveKeyframe(direction) {
  const keyframes = current().keyframes;
  const target = kfIndex + direction;
  [keyframes[kfIndex], keyframes[target]] = [keyframes[target], keyframes[kfIndex]];
  kfIndex = target;
  changed();
  render();
}

function deleteKeyframe() {
  current().keyframes.splice(kfIndex, 1);
  kfIndex = Math.max(0, kfIndex - 1);
  changed();
  render();
}

function newAnimation() {
  const anim = createAnimation(`Animation ${library.length + 1}`, defaultLeds());
  library.push(anim);
  currentId = anim.id;
  kfIndex = 0;
  saveNow();
  render();
}

// Adds a copy of a predefined animation, built for the LED count of the connected helmet.
function addPreset(preset) {
  const leds = defaultLeds();
  const keyframes = preset.build(leds).slice(0, MAX_KEYFRAMES);
  library.push({ id: newId(), name: preset.name, leds, keyframes });
  currentId = library[library.length - 1].id;
  kfIndex = 0;
  saveNow();
  render();
  toast(`Vorlage „${preset.name}“ hinzugefügt`);
}

function duplicateAnimation() {
  const source = current();
  const name = `${source.name} 2`;
  addToEditor({
    ...structuredClone(source),
    name: P.utf8Length(name) <= P.MAX_NAME_BYTES ? name : source.name,
  });
  render();
}

function deleteAnimation() {
  const anim = current();
  if (!confirm(`„${anim.name}“ aus diesem Browser löschen? Auf den Helmen bleibt sie erhalten.`)) return;
  library = library.filter(a => a !== anim);
  currentId = library[0]?.id ?? null;
  kfIndex = 0;
  saveNow();
  render();
}

// F-APP-16: upload to all selected helmets and play it there.
async function upload() {
  const anim = current();
  saveNow();
  uploading = true;
  targetsChanged();
  let ok = 0;
  for (const helmet of getTargets()) {
    if (helmet.info.leds !== anim.leds) {
      toast(`${helmet.name}: passt nicht (LED-Anzahl)`, true);
      continue;
    }
    try {
      const existing = helmet.animations.find(a => a.name === anim.name);
      const slot = await helmet.uploadAnimation(anim, existing ? existing.slot : P.ANY_FREE_SLOT);
      const scene = P.cloneScene(helmet.scene);
      const layers = scene.mode === P.HORN_MODE.SEPARATE ? scene.layers : [scene.layers[0]];
      for (const layer of layers) {
        layer.source = P.SOURCE.ANIMATION;
        layer.id = slot;
        layer.params = new Array(P.MAX_PARAMS).fill(0);
      }
      helmet.setScene(scene);
      ok += 1;
    } catch (e) {
      toast(`${helmet.name}: ${e.message}`, true);
    }
  }
  uploading = false;
  targetsChanged();
  if (ok > 0) toast(ok === 1 ? 'Animation hochgeladen' : `Animation auf ${ok} Helme geladen`);
}
