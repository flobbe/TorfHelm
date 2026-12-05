// BLE protocol v1 of the helmets. Documented in PROTOKOLL.md; keep both in sync (NF-STIL-4).

export const PROTOCOL_VERSION = 1;

export const SERVICE_UUID = '1fb6c830-ebb2-4534-aa90-33e320ae3658';
export const CHR = {
  info: '399e1084-3a36-4f7c-afb5-42d69c1bba45',
  catalog: '11b34987-3b2d-4afc-bb4e-129f77c3b87b',
  scene: '6e6024c4-84eb-4e0f-85cf-5a9d90fe480c',
  command: '35765ed4-a2b2-4789-b0f1-2ef95ad7b635',
  transfer: 'dfdb8933-6cdc-438c-b485-b49e38297aeb',
  auth: '1f1c2387-c20c-4d55-b2a6-515eb7eeaddd',
  ota: '020664ea-6536-414e-b95a-73e25361bb78',
  name: '3c1d9d6b-8a4e-4d2f-9b7a-5e0f2c6a1d48',
};

// F-SEC-2: fixed key, identical to AUTH_KEY in src/access_control.cpp.
export const AUTH_KEY = new Uint8Array([
  0xCE, 0xEA, 0xB0, 0x6D, 0x6A, 0xC8, 0x8A, 0x0B,
  0xEC, 0x12, 0x4C, 0xB3, 0x34, 0xAA, 0xF0, 0xF4,
]);

export const AUTH_STATUS = { DENIED: 0, GRANTED: 1, LOCKED: 2 };
export const LOCK_STATE = { UNLOCKED: 0, MINE: 1, OTHER: 2 };

export const HORN_MODE = { MIRRORED: 0, SEPARATE: 1, CONTINUOUS: 2 };
export const SOURCE = { EFFECT: 0, ANIMATION: 1 };
export const MAX_PARAMS = 4;
export const BRIGHTNESS = { min: 1, max: 100 };
export const TEMPO = { min: 25, max: 400 };
export const MAX_NAME_BYTES = 20;

export const CMD = {
  SAVE_START_SCENE: 0x01,
  LIST_ANIMATIONS: 0x02,
  DELETE_ANIMATION: 0x03,
  RENAME_ANIMATION: 0x04,
  LOCK: 0x05,
  UNLOCK: 0x06,
};
export const LIST_END = 0xFF;

export const XFER = { UPLOAD_BEGIN: 0x01, UPLOAD_DATA: 0x02, DOWNLOAD_SELECT: 0x03 };
export const ANY_FREE_SLOT = 0xFF;
export const BLOCK_BYTES = 180;  // per write, fits the smallest common MTU (185)

export const RESULT_TEXT = {
  0: 'OK',
  1: 'nicht authentifiziert',
  2: 'ungültige Anfrage',
  3: 'nicht gefunden',
  4: 'Speicherfehler',
  5: 'Helm ist von einem anderen Handy gesperrt',
  6: 'Helm ist beschäftigt',
  7: 'Prüfsumme falsch',
  8: 'ungültiges Animationsformat',
  9: 'Animation passt nicht zur LED-Anzahl des Helms',
  10: 'kein Platz mehr',
};

export const OTA = {
  START: 0x01, DATA: 0x02, ABORT: 0x03,
  READY: 0x00, PROGRESS: 0x01, DONE: 0x02,
  WINDOW: 8192,
};
export const OTA_ERROR_TEXT = {
  0xE1: 'nicht authentifiziert',
  0xE2: 'ein anderes Update läuft',
  0xE3: 'ungültige Anfrage',
  0xE4: 'Reihenfolgefehler',
  0xE5: 'Pufferüberlauf',
  0xE6: 'Flash-Fehler',
  0xE7: 'Prüfung fehlgeschlagen (falsche Datei oder falscher Chip?)',
  0xE8: 'Zeitüberschreitung',
  0xE9: 'abgebrochen',
};

// ---------------- Scene (41 bytes) ----------------

const SCENE_FORMAT_VERSION = 1;
const LAYER_LEN = 2 + 4 * MAX_PARAMS;
export const SCENE_LEN = 5 + 2 * LAYER_LEN;

export function encodeScene(scene) {
  const view = new DataView(new ArrayBuffer(SCENE_LEN));
  view.setUint8(0, SCENE_FORMAT_VERSION);
  view.setUint8(1, scene.mode);
  view.setUint8(2, scene.brightness);
  view.setUint16(3, scene.tempo, true);
  scene.layers.forEach((layer, i) => {
    const o = 5 + i * LAYER_LEN;
    view.setUint8(o, layer.source);
    view.setUint8(o + 1, layer.id);
    for (let p = 0; p < MAX_PARAMS; p++) view.setUint32(o + 2 + 4 * p, layer.params[p] ?? 0, true);
  });
  return new Uint8Array(view.buffer);
}

export function decodeScene(view) {
  if (view.byteLength !== SCENE_LEN || view.getUint8(0) !== SCENE_FORMAT_VERSION) return null;
  const layers = [0, 1].map(i => {
    const o = 5 + i * LAYER_LEN;
    const params = [];
    for (let p = 0; p < MAX_PARAMS; p++) params.push(view.getUint32(o + 2 + 4 * p, true));
    return { source: view.getUint8(o), id: view.getUint8(o + 1), params };
  });
  return { mode: view.getUint8(1), brightness: view.getUint8(2), tempo: view.getUint16(3, true), layers };
}

export function cloneScene(scene) {
  return { ...scene, layers: scene.layers.map(l => ({ ...l, params: [...l.params] })) };
}

// Parameter values for an effect from its catalog entry (unused slots = 0).
export function defaultParams(effect) {
  const params = new Array(MAX_PARAMS).fill(0);
  (effect?.params ?? []).forEach((p, i) => { params[i] = p.default; });
  return params;
}

// ---------------- Custom animations ----------------

const ANIMATION_FORMAT_VERSION = 1;
const ANIMATION_HEADER_LEN = 4 + MAX_NAME_BYTES;

const encoder = new TextEncoder();
const decoder = new TextDecoder();

// animation = { name, leds, keyframes: [{ colors: [0xRRGGBB, ...], holdMs, fadeMs }] }
export function encodeAnimation(animation) {
  const name = encoder.encode(animation.name).slice(0, MAX_NAME_BYTES);
  const kfLen = animation.leds * 3 + 4;
  const bytes = new Uint8Array(ANIMATION_HEADER_LEN + animation.keyframes.length * kfLen);
  const view = new DataView(bytes.buffer);
  bytes.set([ANIMATION_FORMAT_VERSION, animation.leds, animation.keyframes.length, name.length]);
  bytes.set(name, 4);
  animation.keyframes.forEach((kf, k) => {
    const o = ANIMATION_HEADER_LEN + k * kfLen;
    kf.colors.forEach((c, i) => bytes.set([(c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF], o + 3 * i));
    view.setUint16(o + animation.leds * 3, kf.holdMs, true);
    view.setUint16(o + animation.leds * 3 + 2, kf.fadeMs, true);
  });
  return bytes;
}

export function decodeAnimation(bytes) {
  if (bytes.length < ANIMATION_HEADER_LEN || bytes[0] !== ANIMATION_FORMAT_VERSION) return null;
  const [, leds, count, nameLen] = bytes;
  const kfLen = leds * 3 + 4;
  if (bytes.length !== ANIMATION_HEADER_LEN + count * kfLen) return null;
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const keyframes = [];
  for (let k = 0; k < count; k++) {
    const o = ANIMATION_HEADER_LEN + k * kfLen;
    const colors = [];
    for (let i = 0; i < leds; i++) {
      colors.push((bytes[o + 3 * i] << 16) | (bytes[o + 3 * i + 1] << 8) | bytes[o + 3 * i + 2]);
    }
    keyframes.push({ colors, holdMs: view.getUint16(o + leds * 3, true),
                     fadeMs: view.getUint16(o + leds * 3 + 2, true) });
  }
  return { name: decoder.decode(bytes.subarray(4, 4 + nameLen)), leds, keyframes };
}

// ---------------- Helpers ----------------

const CRC_TABLE = (() => {
  const table = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1;
    table[n] = c >>> 0;
  }
  return table;
})();

// Standard CRC-32 (as zlib), matches crc32() in the firmware.
export function crc32(bytes) {
  let c = 0xFFFFFFFF;
  for (let i = 0; i < bytes.length; i++) c = CRC_TABLE[(c ^ bytes[i]) & 0xFF] ^ (c >>> 8);
  return (c ^ 0xFFFFFFFF) >>> 0;
}

export function utf8Length(text) {
  return encoder.encode(text).length;
}

export function encodeText(text) {
  return encoder.encode(text);
}

export function decodeText(view) {
  return decoder.decode(view);
}

// F-LOCK-2: random ID created once per browser and kept in local storage.
export function clientId() {
  const KEY = 'helm.clientId';
  let hex = localStorage.getItem(KEY);
  if (!hex || hex.length !== 32) {
    const bytes = crypto.getRandomValues(new Uint8Array(16));
    hex = [...bytes].map(b => b.toString(16).padStart(2, '0')).join('');
    localStorage.setItem(KEY, hex);
  }
  return new Uint8Array(hex.match(/../g).map(h => parseInt(h, 16)));
}

// Compares "1.2.3" style versions: < 0 if a is older than b.
export function compareVersions(a, b) {
  const pa = String(a).split('.').map(Number);
  const pb = String(b).split('.').map(Number);
  for (let i = 0; i < Math.max(pa.length, pb.length); i++) {
    const d = (pa[i] || 0) - (pb[i] || 0);
    if (d !== 0) return d;
  }
  return 0;
}
