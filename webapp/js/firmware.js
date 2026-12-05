// Firmware images offered next to the app (F-OTA-1), written by scripts/export_firmware.py.

import { crc32 } from './protocol.js';

const MANIFEST_URL = 'firmware/firmware.json';

// Returns { esp32c6: { version, file, size, crc32 }, ... } or {} if unavailable.
export async function loadManifest() {
  try {
    const response = await fetch(MANIFEST_URL, { cache: 'no-cache' });
    return response.ok ? await response.json() : {};
  } catch {
    return {};
  }
}

export async function loadImage(entry) {
  const response = await fetch(`firmware/${entry.file}`, { cache: 'no-cache' });
  if (!response.ok) throw new Error(`Firmware nicht ladbar (${response.status})`);
  const image = new Uint8Array(await response.arrayBuffer());
  if (image.length !== entry.size || crc32(image) !== entry.crc32) {
    throw new Error('Firmware-Datei ist beschädigt');
  }
  return image;
}
