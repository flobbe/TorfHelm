// Animations kept in the browser (F-APP-16) and file export/import (F-APP-17).

import { MAX_NAME_BYTES, utf8Length } from './protocol.js';

const STORAGE_KEY = 'helm.animations';
const FILE_TYPE = 'helm-animation';
const FILE_VERSION = 1;
export const MAX_KEYFRAMES = 64;
export const MAX_TIME_MS = 65535;
export const DEFAULT_LEDS = 10;

// animation = { id, name, leds, keyframes: [{ colors: [0xRRGGBB, ...], holdMs, fadeMs }] }

export function loadLibrary() {
  try {
    const list = JSON.parse(localStorage.getItem(STORAGE_KEY) ?? '[]');
    return Array.isArray(list) ? list.filter(isValidAnimation) : [];
  } catch {
    return [];
  }
}

export function saveLibrary(list) {
  localStorage.setItem(STORAGE_KEY, JSON.stringify(list));
}

export function newId() {
  return crypto.randomUUID ? crypto.randomUUID() : String(Date.now() + Math.random());
}

export function blankKeyframe(leds) {
  return { colors: new Array(leds).fill(0), holdMs: 100, fadeMs: 500 };
}

export function createAnimation(name, leds) {
  return { id: newId(), name, leds, keyframes: [blankKeyframe(leds)] };
}

export function isValidAnimation(a) {
  const isTime = v => Number.isInteger(v) && v >= 0 && v <= MAX_TIME_MS;
  return Boolean(a) && typeof a.name === 'string' && a.name.length > 0 &&
    utf8Length(a.name) <= MAX_NAME_BYTES &&
    Number.isInteger(a.leds) && a.leds > 0 && a.leds <= 255 &&
    Array.isArray(a.keyframes) && a.keyframes.length > 0 && a.keyframes.length <= MAX_KEYFRAMES &&
    a.keyframes.every(kf => Array.isArray(kf.colors) && kf.colors.length === a.leds &&
      kf.colors.every(c => Number.isInteger(c) && c >= 0 && c <= 0xFFFFFF) &&
      isTime(kf.holdMs) && isTime(kf.fadeMs));
}

export function exportFile(animation) {
  const { name, leds, keyframes } = animation;
  const json = JSON.stringify({ type: FILE_TYPE, version: FILE_VERSION, name, leds, keyframes }, null, 1);
  const url = URL.createObjectURL(new Blob([json], { type: 'application/json' }));
  const link = document.createElement('a');
  link.href = url;
  link.download = `${name.replace(/[^\p{L}\p{N} _-]/gu, '_')}.helm.json`;
  link.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export async function importFile(file) {
  let data;
  try {
    data = JSON.parse(await file.text());
  } catch {
    throw new Error('Die Datei ist keine Animation');
  }
  if (data?.type !== FILE_TYPE || data.version !== FILE_VERSION) throw new Error('Die Datei ist keine Animation');
  const animation = { id: newId(), name: data.name, leds: data.leds, keyframes: data.keyframes };
  if (!isValidAnimation(animation)) throw new Error('Die Animation in der Datei ist ungültig');
  return animation;
}
