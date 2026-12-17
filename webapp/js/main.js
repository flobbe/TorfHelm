// UI of the helmet app. All BLE access goes through Helmet (helmet.js).

import * as P from './protocol.js';
import { Helmet } from './helmet.js';
import { loadImage, loadManifest } from './firmware.js';
import { $, fill, h, initTouchSliders, toast } from './ui.js';
import { addToEditor, initEditor, showEditor, targetsChanged } from './editor.js';
import { initUsbPanel, usbPanel } from './usb-panel.js';
import { colorPicker } from './color-picker.js';
import { changelogView, loadChangelog } from './changelog.js';

const helmets = new Map();  // device id -> Helmet
const selected = new Set();  // device ids for (group) control, F-APP-7
let manifest = {};
let controlKey = '';
let maintenanceKey = '';

const STATUS_TEXT = {
  disconnected: 'getrennt',
  connecting: 'verbinde …',
  connected: 'verbunden',
  reconnecting: 'verbinde neu …',
  locked: 'gesperrt',
  error: 'Fehler',
};
const MODE_LABELS = ['Gespiegelt', 'Getrennt', 'Durchgehend'];

// Connected helmets selected for control; the first one provides the displayed state.
function targets() {
  return [...selected]
    .map(id => helmets.get(id))
    .filter(helmet => helmet?.connected && !helmet.incompatible && helmet.scene);
}

// ---------------- Helmets ----------------

function addHelmetObject(device) {
  let helmet = helmets.get(device.id);
  if (helmet) return helmet;
  helmet = new Helmet(device);
  let wasConnected = false;
  helmet.addEventListener('change', () => {
    // Select a helmet automatically when it connects and nothing is selected yet.
    if (helmet.connected && !wasConnected && selected.size === 0) selected.add(helmet.id);
    wasConnected = helmet.connected;
    renderAll();
  });
  helmet.addEventListener('scene', () => renderControl());
  helmets.set(device.id, helmet);
  return helmet;
}

async function connectHelmet(helmet) {
  try {
    await helmet.connect();
    if (helmet.status === 'locked') toast(`${helmet.name}: Helm ist gesperrt`, true);
  } catch (e) {
    toast(`${helmet.name}: ${e.message}`, true);
  }
}

// F-APP-3: every helmet has to be picked once per session in the browser dialog.
async function addHelmet() {
  let device;
  try {
    device = await navigator.bluetooth.requestDevice({ filters: [{ services: [P.SERVICE_UUID] }] });
  } catch (e) {
    if (e.name !== 'NotFoundError') toast(e.message, true);  // NotFoundError = dialog cancelled
    return;
  }
  await connectHelmet(addHelmetObject(device));
}

// F-APP-3: reconnect helmets the browser still knows, where supported.
async function restoreKnownHelmets() {
  if (!navigator.bluetooth.getDevices) return;
  let devices = [];
  try {
    devices = await navigator.bluetooth.getDevices();
  } catch {
    return;
  }
  for (const device of devices) {
    const helmet = addHelmetObject(device);
    if (device.watchAdvertisements) {
      // Connecting works only once the helmet has been seen nearby.
      const abort = new AbortController();
      device.addEventListener('advertisementreceived', () => {
        abort.abort();
        connectHelmet(helmet);
      }, { once: true });
      device.watchAdvertisements({ signal: abort.signal }).catch(() => {});
    } else {
      helmet.connect().catch(() => {});
    }
  }
  renderAll();
}

async function toggleLock(helmet, locked) {
  try {
    await helmet.setLocked(locked);
    toast(locked ? `${helmet.name} ist jetzt für andere gesperrt (bis zum Ausschalten)`
                 : `${helmet.name} ist wieder für alle steuerbar`);
  } catch (e) {
    toast(`${helmet.name}: ${e.message}`, true);
    renderHelmets();
  }
}

function renderHelmets() {
  const section = $('helmets');
  section.replaceChildren();
  if (helmets.size === 0) {
    section.append(h('p', { class: 'muted' }, 'Noch kein Helm verbunden. Tippe auf „+ Helm“.'));
    return;
  }
  section.append(h('h2', {}, 'Helme'));
  for (const helmet of helmets.values()) {
    const active = ['connected', 'connecting', 'reconnecting'].includes(helmet.status);
    section.append(h('div', { class: 'helmet stack' },
      h('div', { class: 'helmet-row' },
        h('input', {
          type: 'checkbox',
          'aria-label': `${helmet.name} steuern`,
          checked: selected.has(helmet.id),
          disabled: !helmet.connected || helmet.incompatible,
          onchange: e => {
            if (e.target.checked) selected.add(helmet.id);
            else selected.delete(helmet.id);
            renderAll();
          },
        }),
        h('div', { class: 'name' }, helmet.name),
        active
          ? h('button', { class: 'small', onclick: () => helmet.disconnect() }, 'Trennen')
          : h('button', { class: 'small', onclick: () => connectHelmet(helmet) }, 'Verbinden'),
        h('div', { class: 'meta' },
          h('span', { class: `badge ${helmet.status}` }, STATUS_TEXT[helmet.status]),
          // F-APP-11: lock switch right next to the status, saves a line
          helmet.connected && !helmet.incompatible
            ? h('label', { class: 'switch' },
              h('input', {
                type: 'checkbox',
                role: 'switch',
                checked: helmet.lock === P.LOCK_STATE.MINE,
                onchange: e => toggleLock(helmet, e.target.checked),
              }),
              'für andere sperren')
            : null,
          helmet.busy ? h('span', { class: 'muted' }, `${helmet.busy} …`) : null),
        helmet.error && helmet.status !== 'connected'
          ? h('div', { class: 'meta muted' }, helmet.error) : null),
      helmet.incompatible
        ? h('p', { class: 'warn' },
          `Die Firmware (Protokoll ${helmet.info.proto}) passt nicht zu dieser App ` +
          `(Protokoll ${P.PROTOCOL_VERSION}). Bitte unter „Wartung“ aktualisieren.`)
        : null));
  }
}

// ---------------- Scene control ----------------

function changeScene(modify) {
  const list = targets();
  if (list.length === 0) return;
  const scene = P.cloneScene(list[0].scene);
  modify(scene);
  for (const helmet of list) helmet.setScene(scene);  // same scene for all, F-APP-7
}

// Effect parameter bindings look like "L1p2": layer 1 (right horn in "separate" mode), parameter 2.
const paramBinding = (layer, index) => `L${layer}p${index}`;

function parseParamBinding(binding) {
  const [, layer, index] = binding.match(/^L(\d)p(\d)$/);
  return [Number(layer), Number(index)];
}

function readBinding(scene, binding) {
  if (binding === 'brightness') return scene.brightness;
  if (binding === 'tempo') return scene.tempo;
  const [layer, index] = parseParamBinding(binding);
  return scene.layers[layer].params[index];
}

function writeBinding(scene, binding, value) {
  if (binding === 'brightness') scene.brightness = value;
  else if (binding === 'tempo') scene.tempo = value;
  else {
    const [layer, index] = parseParamBinding(binding);
    scene.layers[layer].params[index] = value;
  }
}

function formatBinding(binding, value, param) {
  if (binding === 'brightness') return `${value} %`;
  if (binding === 'tempo') return `${value} %`;
  return param?.type === 'number' ? String(value) : '';
}

function segmented(options, current, onSelect, binding) {
  return h('div', { class: 'segmented', role: 'group' },
    options.map((label, index) => h('button', {
      'aria-pressed': String(index === current),
      'data-bind': binding,
      'data-value': index,
      onclick: () => onSelect(index),
    }, label)));
}

function rangeField(label, binding, min, max, value, param) {
  const output = h('span', { class: 'muted', 'data-out': binding }, formatBinding(binding, value, param));
  return h('div', { class: 'field' },
    h('label', {}, h('span', {}, label), output),
    h('input', {
      type: 'range', min, max, value, 'data-bind': binding,
      oninput: e => {
        const v = Number(e.target.value);
        output.textContent = formatBinding(binding, v, param);
        changeScene(scene => writeBinding(scene, binding, v));
      },
    }));
}

function paramField(param, layer, index, value) {
  const binding = paramBinding(layer, index);
  if (param.type === 'color') {
    const picker = colorPicker({
      value,
      key: `control-${binding}`,
      onChange: color => changeScene(scene => writeBinding(scene, binding, color)),
    });
    picker.dataset.bind = binding;
    return h('div', { class: 'field' }, h('label', {}, param.name), picker);
  }
  if (param.type === 'choice') {
    return h('div', { class: 'field' },
      h('label', {}, param.name),
      segmented(param.choices, value, choice => {
        changeScene(scene => writeBinding(scene, binding, choice));
        renderControl(true);
      }, binding));
  }
  return rangeField(param.name, binding, param.min, param.max, value, param);
}

function sourceSelect(helmet, layerIndex) {
  const layer = helmet.scene.layers[layerIndex];
  const value = `${layer.source === P.SOURCE.EFFECT ? 'e' : 'a'}:${layer.id}`;
  return h('select', {
    'aria-label': 'Effekt oder Animation',
    onchange: e => {
      const [kind, id] = e.target.value.split(':');
      changeScene(scene => {
        const target = scene.layers[layerIndex];
        target.source = kind === 'e' ? P.SOURCE.EFFECT : P.SOURCE.ANIMATION;
        target.id = Number(id);
        target.params = kind === 'e' ? P.defaultParams(helmet.effect(target.id))
                                     : new Array(P.MAX_PARAMS).fill(0);
      });
      renderControl(true);
    },
  },
  h('optgroup', { label: 'Effekte' },
    helmet.catalog.map(effect => h('option', { value: `e:${effect.id}`, selected: value === `e:${effect.id}` },
      effect.name))),
  helmet.animations.length
    ? h('optgroup', { label: 'Eigene Animationen' },
      helmet.animations.map(a => h('option', { value: `a:${a.slot}`, selected: value === `a:${a.slot}` },
        a.name)))
    : null);
}

// Updates input values without rebuilding, so a slider being dragged keeps working.
function updateControlValues(scene) {
  const section = $('control');
  for (const el of section.querySelectorAll('[data-bind]')) {
    const binding = el.dataset.bind;
    if (binding === 'mode') {
      el.setAttribute('aria-pressed', String(Number(el.dataset.value) === scene.mode));
      continue;
    }
    const value = readBinding(scene, binding);
    if (el.setColor) {
      el.setColor(value);
    } else if (el.tagName === 'BUTTON') {
      el.setAttribute('aria-pressed', String(Number(el.dataset.value) === value));
    } else if (el !== document.activeElement) {
      el.value = value;
    }
  }
  for (const out of section.querySelectorAll('[data-out]')) {
    if (out.dataset.out === 'brightness' || out.dataset.out === 'tempo') {
      out.textContent = formatBinding(out.dataset.out, readBinding(scene, out.dataset.out));
    }
  }
}

// Effect or animation of one layer with its parameters.
function layerControls(helmet, layerIndex, list) {
  const scene = helmet.scene;
  const layer = scene.layers[layerIndex];
  const effect = layer.source === P.SOURCE.EFFECT ? helmet.effect(layer.id) : null;
  return [
    sourceSelect(helmet, layerIndex),
    layer.source === P.SOURCE.ANIMATION && scene.mode === P.HORN_MODE.CONTINUOUS
      ? h('p', { class: 'hint' }, 'Im Modus „Durchgehend“ läuft die Animation auf beiden Hörnern gespiegelt.')
      : null,
    layer.source === P.SOURCE.ANIMATION && list.length > 1
      ? h('p', { class: 'hint' }, 'Die Animation muss auf allen ausgewählten Helmen vorhanden sein.')
      : null,
    (effect?.params ?? []).map((param, i) => paramField(param, layerIndex, i, layer.params[i])),
  ];
}

function renderControl(force = false) {
  const section = $('control');
  const list = targets();
  if (list.length === 0) {
    section.replaceChildren();
    controlKey = '';
    return;
  }
  const helmet = list[0];
  const scene = helmet.scene;
  const separate = scene.mode === P.HORN_MODE.SEPARATE;
  const shownLayers = separate ? [0, 1] : [0];

  const key = JSON.stringify([list.map(t => t.id), scene.mode,
    shownLayers.map(i => [scene.layers[i].source, scene.layers[i].id]),
    helmet.catalog.length, helmet.animations]);
  if (key === controlKey && !force) {
    updateControlValues(scene);
    return;
  }
  controlKey = key;

  fill(section,
    h('h2', {}, list.length === 1 ? `Steuerung – ${helmet.name}` : `Steuerung – ${list.length} Helme`),
    list.length > 1 ? h('p', { class: 'hint' }, 'Änderungen gehen an alle ausgewählten Helme.') : null,
    h('div', { class: 'stack' },
      h('h3', {}, 'Horn-Modus'),
      segmented(MODE_LABELS, scene.mode, mode => {
        changeScene(s => { s.mode = mode; });
        renderControl(true);
      }, 'mode'),
      separate
        // Both horns side by side, so there is nothing to switch (F-APP-6).
        ? h('div', { class: 'horn-columns' },
          ['Linkes Horn', 'Rechtes Horn'].map((title, i) => h('div', { class: 'stack' },
            h('h3', {}, title),
            layerControls(helmet, i, list))))
        : [h('h3', {}, 'Anzeige'), layerControls(helmet, 0, list)],
      h('h3', {}, 'Allgemein'),
      rangeField('Helligkeit', 'brightness', P.BRIGHTNESS.min, P.BRIGHTNESS.max, scene.brightness),
      rangeField('Tempo', 'tempo', P.TEMPO.min, P.TEMPO.max, scene.tempo),
      h('div', { class: 'save-row' },
        h('button', { class: 'small accent', onclick: saveStartScene }, 'Als Start-Szene speichern'),
        h('p', { class: 'hint' }, 'Ohne Speichern gelten Änderungen nur bis zum Ausschalten.'))));
}

// F-APP-9
async function saveStartScene() {
  const list = targets();
  const results = await Promise.allSettled(list.map(helmet => helmet.saveStartScene()));
  const failed = results
    .map((r, i) => (r.status === 'rejected' ? `${list[i].name}: ${r.reason.message}` : null))
    .filter(Boolean);
  if (failed.length) toast(`Nicht gespeichert – ${failed.join(', ')}`, true);
  else toast(list.length === 1 ? 'Start-Szene gespeichert' : `Start-Szene auf ${list.length} Helmen gespeichert`);
}

// ---------------- Custom animations ----------------

// Copies an animation from the helmet into the editor (e.g. to change it).
async function openInEditor(helmet, animation) {
  try {
    addToEditor(await helmet.downloadAnimation(animation.slot));
    showView('editor');
    toast(`„${animation.name}“ in den Editor geladen`);
  } catch (e) {
    toast(`${helmet.name}: ${e.message}`, true);
  }
}

async function renameAnimation(helmet, animation) {
  const name = prompt('Neuer Name der Animation', animation.name);
  if (name === null) return;
  try {
    await helmet.renameAnimation(animation.slot, name);
  } catch (e) {
    toast(e.message, true);
  }
}

async function deleteAnimation(helmet, animation) {
  if (!confirm(`„${animation.name}“ auf ${helmet.name} löschen?`)) return;
  try {
    await helmet.deleteAnimation(animation.slot);
  } catch (e) {
    toast(e.message, true);
  }
}

function renderAnimations() {
  const section = $('animations');
  const list = targets();
  if (list.length === 0) {
    section.replaceChildren();
    return;
  }
  const helmet = list[0];
  fill(section,
    h('h2', {}, list.length === 1 ? 'Eigene Animationen' : `Eigene Animationen – ${helmet.name}`),
    helmet.animations.length === 0 ? h('p', { class: 'muted' }, 'Noch keine Animationen gespeichert.') : null,
    helmet.animations.map(animation => h('div', { class: 'animation' },
      h('div', { class: 'grow' }, animation.name,
        h('div', { class: 'muted' }, `${animation.keyframes} Keyframes · Platz ${animation.slot + 1}`)),
      h('div', { class: 'actions' },
        h('button', { class: 'small', onclick: () => openInEditor(helmet, animation) }, 'Editor'),
        h('button', { class: 'small', onclick: () => renameAnimation(helmet, animation) }, 'Umbenennen'),
        h('button', { class: 'small danger', onclick: () => deleteAnimation(helmet, animation) }, 'Löschen')))),
    h('p', { class: 'muted' },
      `${helmet.animations.length} von ${helmet.info.maxAnims} Plätzen belegt`),
    h('p', { class: 'hint' }, 'Neue Animationen gestaltest du im Editor (oben).'));
}

// ---------------- Maintenance (F-APP-10, F-APP-18, F-USB-*) ----------------

function warnUnload(e) {
  e.preventDefault();
  e.returnValue = '';
}

// F-OTA-*, F-APP-19
async function updateFirmware(helmet, getImage, version) {
  const installed = helmet.info.fw;
  if (version && P.compareVersions(version, installed) < 0 &&
      !confirm(`Achtung: ${version} ist älter als die installierte Version ${installed}. Trotzdem installieren?`)) {
    return;
  }
  if (!confirm('Während des Updates die Seite offen lassen, das Display nicht sperren und den Helm ' +
               'nicht ausschalten. Das dauert 1 bis 5 Minuten. Jetzt starten?')) {
    return;
  }
  let wakeLock = null;
  try {
    wakeLock = await navigator.wakeLock?.request('screen');
  } catch { /* not supported, the warning above has to do */ }
  window.addEventListener('beforeunload', warnUnload);

  const started = performance.now();
  const onProgress = e => {
    const bar = document.querySelector(`[data-progress="${helmet.id}"]`);
    const text = document.querySelector(`[data-progress-text="${helmet.id}"]`);
    const done = e.detail;
    if (bar) bar.value = done;
    if (text) {
      const seconds = (performance.now() - started) / 1000;
      const rest = done > 0.02 ? Math.round(seconds * (1 - done) / done) : null;
      text.textContent = `${Math.round(done * 100)} %` + (rest !== null ? `, noch ca. ${rest} s` : '');
    }
  };
  helmet.addEventListener('progress', onProgress);
  try {
    const image = await getImage();
    await helmet.updateFirmware(image);
    toast(`${helmet.name}: Update fertig, der Helm startet neu`);
  } catch (e) {
    toast(`${helmet.name}: Update fehlgeschlagen – ${e.message}`, true);
  } finally {
    helmet.removeEventListener('progress', onProgress);
    window.removeEventListener('beforeunload', warnUnload);
    wakeLock?.release().catch(() => {});
  }
}

function firmwareBlock(helmet) {
  const entry = manifest[helmet.info.chip];
  const busy = Boolean(helmet.busy);
  const newer = entry && P.compareVersions(entry.version, helmet.info.fw) > 0;
  const fileInput = h('input', {
    type: 'file', accept: '.bin', hidden: true,
    onchange: e => {
      const file = e.target.files[0];
      if (file) updateFirmware(helmet, async () => new Uint8Array(await file.arrayBuffer()), null);
      e.target.value = '';
    },
  });
  return h('div', { class: 'stack' },
    h('div', {}, `Firmware ${helmet.info.fw} (${helmet.info.chip})`,
      entry ? h('div', { class: newer ? 'warn' : 'muted' },
        newer ? `Update verfügbar: ${entry.version}` : `Aktuell (verfügbare Version: ${entry.version})`)
        : h('div', { class: 'muted' }, 'Keine Firmware für diesen Chip auf dem Server')),
    changelogView(helmet.info.fw),
    busy
      ? h('div', {},
        h('progress', { max: 1, value: 0, 'data-progress': helmet.id }),
        h('div', { class: 'muted', 'data-progress-text': helmet.id }, 'Starte …'))
      : h('div', { class: 'row' },
        h('button', {
          class: newer ? 'primary grow' : 'grow',
          disabled: !entry,
          onclick: () => updateFirmware(helmet, () => loadImage(entry), entry.version),
        }, newer ? 'Aktualisieren' : 'Neu installieren'),
        h('button', { onclick: () => fileInput.click() }, 'Datei …'),
        fileInput));
}

function renderMaintenance(force = false) {
  const connected = [...helmets.values()].filter(helmet => helmet.connected);
  const key = JSON.stringify([connected.map(t => [t.id, t.name, t.info?.fw, t.busy]), manifest]);
  if (key === maintenanceKey && !force) return;
  maintenanceKey = key;

  const body = $('maintenance-body');
  if (connected.length === 0) {
    // USB flashing (F-USB-1) needs no Bluetooth connection.
    fill(body, h('p', { class: 'muted' }, 'Kein Helm per Bluetooth verbunden.'), usbPanel());
    return;
  }
  fill(body, connected.map(helmet => {
    const nameInput = h('input', { type: 'text', value: helmet.name, maxlength: P.MAX_NAME_BYTES });
    const rename = async () => {
      try {
        await helmet.rename(nameInput.value);
        toast('Name gespeichert');
      } catch (e) {
        toast(e.message, true);
      }
    };
    nameInput.addEventListener('keydown', e => { if (e.key === 'Enter') rename(); });
    return h('div', { class: 'helmet stack' },
      h('h3', {}, helmet.name),
      h('div', { class: 'row' }, h('div', { class: 'grow' }, nameInput),
        h('button', { onclick: rename }, 'Umbenennen')),
      h('p', { class: 'hint' }, '1–20 Byte, Umlaute zählen doppelt. Wird auf dem Helm gespeichert.'),
      h('hr', { class: 'sep' }),
      firmwareBlock(helmet));
  }), usbPanel());
}

// ---------------- Start ----------------

function renderAll() {
  renderHelmets();
  renderControl();
  renderAnimations();
  renderMaintenance();
  targetsChanged();
}

function showView(name) {
  for (const view of ['control', 'editor']) {
    $(`view-${view}`).hidden = view !== name;
    $(`tab-${view}`).setAttribute('aria-selected', String(view === name));
  }
  showEditor(name === 'editor');
  window.scrollTo(0, 0);
}

// F-APP-20: offline use and installation as PWA where supported. Not an error otherwise.
// Skipped on localhost, where cached files would get in the way of development.
function registerServiceWorker() {
  if (!('serviceWorker' in navigator) || !window.isSecureContext) return;
  if (['localhost', '127.0.0.1'].includes(location.hostname)) return;
  navigator.serviceWorker.register('sw.js').catch(e => console.info('No service worker:', e.message));
}

initEditor({ targets });
initTouchSliders();
initUsbPanel(() => manifest);
$('tab-control').addEventListener('click', () => showView('control'));
$('tab-editor').addEventListener('click', () => showView('editor'));
registerServiceWorker();

if (!navigator.bluetooth) {
  $('unsupported').hidden = false;  // F-APP-23
  $('add').disabled = true;
} else {
  $('add').addEventListener('click', addHelmet);
  restoreKnownHelmets();
}
Promise.all([loadManifest(), loadChangelog()]).then(([m]) => {
  manifest = m;
  renderMaintenance(true);
});
renderAll();
