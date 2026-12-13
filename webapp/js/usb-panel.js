// "Per USB flashen" in the maintenance section (F-USB-*).

import { fill, h, toast } from './ui.js';
import { changelogView } from './changelog.js';

// usb-flash.js pulls in esptool-js (about 300 KB). It is loaded only when needed, so phones
// without Web Serial never download it.
const loadFlasher = () => import('./usb-flash.js');
const usbSupported = () => 'serial' in navigator;

let getManifest = () => ({});
let busy = false;
let lastError = null;  // UsbError of the last attempt, shown until the next one
let lastSuccess = '';
// Built once and only refilled, so a running flash keeps its progress across re-renders.
const panel = h('div', { class: 'helmet stack' });
const eraseBox = h('input', { type: 'checkbox' });

export function initUsbPanel(manifestGetter) {
  getManifest = manifestGetter;
}

// Returns the panel element, refreshed unless a flash is running.
export function usbPanel() {
  if (!busy) renderIdle();
  return panel;
}

function offers() {
  return Object.entries(getManifest())
    .filter(([, entry]) => entry?.usb?.length)
    .map(([chip, entry]) => `${entry.version} (${chip})`);
}

function bootHelp() {
  return h('div', { class: 'warn' },
    'So bringst du den Helm von Hand in den Download-Modus:',
    h('ol', {},
      h('li', {}, 'Helm ausschalten und das USB-Kabel abziehen.'),
      h('li', {}, 'Den BOOT-Taster auf dem XIAO gedrückt halten.'),
      h('li', {}, 'USB-Kabel einstecken, dann den Taster loslassen.'),
      h('li', {}, 'Erneut auf „Helm per USB flashen“ klicken.')));
}

function renderIdle() {
  if (!usbSupported()) {
    // F-USB-9: hide the function and tell why.
    fill(panel,
      h('h3', {}, 'Per USB flashen'),
      h('p', { class: 'muted' }, 'Dieser Browser kann nicht per USB flashen. ' +
        'Dafür Chrome oder Edge auf einem Computer verwenden.'));
    return;
  }
  const offered = offers();
  fill(panel,
    h('h3', {}, 'Per USB flashen'),
    h('p', { class: 'hint' }, 'Für neue Helme oder wenn das Update per Bluetooth nicht geht: den Helm per ' +
      'USB-Kabel an diesen Computer anschließen. Name, Start-Szene und eigene Animationen bleiben erhalten.'),
    offered.length
      ? h('div', { class: 'muted' }, `Verfügbare Version: ${offered.join(', ')}`)
      : h('div', { class: 'muted' }, 'Keine Firmware für USB auf dem Server'),
    changelogView(),
    h('label', { class: 'check' }, eraseBox, 'Werkszustand',
      h('span', { class: 'muted' }, '(löscht vorher alles, auch Name, Start-Szene und Animationen)')),
    h('button', { disabled: offered.length === 0, onclick: start }, 'Helm per USB flashen'),
    lastSuccess ? h('p', { class: 'muted' }, lastSuccess) : null,
    lastError ? h('p', { class: 'error' }, lastError.message) : null,
    lastError?.bootHelp ? bootHelp() : null);
}

function renderBusy(status) {
  fill(panel,
    h('h3', {}, 'Per USB flashen'),
    h('div', {}, status),
    h('progress', { max: 1, value: 0, 'data-usb-progress': '' }),
    h('div', { class: 'muted', 'data-usb-progress-text': '' }, 'Bitte warten …'),
    h('p', { class: 'warn' }, 'USB-Kabel nicht abziehen und diese Seite offen lassen.'));
}

function warnUnload(e) {
  e.preventDefault();
  e.returnValue = '';
}

function confirmFlash(chip, entry, eraseAll) {
  // F-USB-4: chip and offered version before anything is written.
  if (!confirm(`Gefunden: ${chip}\n\nFirmware ${entry.version} per USB installieren? Das dauert etwa eine Minute. ` +
               'Währenddessen das Kabel nicht abziehen und die Seite offen lassen.')) {
    return false;
  }
  // F-USB-6: erasing everything needs its own confirmation.
  return !eraseAll || confirm('Werkszustand: Gerätename, Start-Szene und alle eigenen Animationen auf diesem ' +
                              'Helm werden gelöscht. Wirklich fortfahren?');
}

async function start() {
  const eraseAll = eraseBox.checked;
  lastError = null;
  lastSuccess = '';
  busy = true;
  renderBusy('Verbinde mit dem Helm …');
  let wakeLock = null;
  try {
    const { UsbFlasher } = await loadFlasher();
    const flasher = new UsbFlasher();
    const chip = await flasher.connect();
    if (!chip) return;  // port dialog cancelled
    const entry = flasher.entryFor(getManifest());
    if (!entry) {
      await flasher.cancel();
      throw new Error(`Für ${chip} gibt es keine Firmware auf dem Server.`);
    }
    if (!confirmFlash(chip, entry, eraseAll)) {
      await flasher.cancel();
      return;
    }

    try {
      wakeLock = await navigator.wakeLock?.request('screen');
    } catch { /* not supported, the warning has to do */ }
    window.addEventListener('beforeunload', warnUnload);  // F-USB-8
    const started = performance.now();
    await flasher.flash(entry, {
      eraseAll,
      onStatus: text => renderBusy(text),
      onProgress: done => {
        const bar = panel.querySelector('[data-usb-progress]');
        const text = panel.querySelector('[data-usb-progress-text]');
        if (bar) bar.value = done;
        if (text) {
          const seconds = (performance.now() - started) / 1000;
          const rest = done > 0.02 && done < 1 ? Math.round(seconds * (1 - done) / done) : null;
          text.textContent = `${Math.round(done * 100)} %` + (rest !== null ? `, noch ca. ${rest} s` : '');
        }
      },
    });
    lastSuccess = `Firmware ${entry.version} installiert. Der Helm startet neu und ist danach per Bluetooth erreichbar.`;
    toast('Firmware per USB installiert');
  } catch (e) {
    lastError = e;
    toast(`USB-Flashen fehlgeschlagen – ${e.message}`, true);
  } finally {
    window.removeEventListener('beforeunload', warnUnload);
    wakeLock?.release().catch(() => {});
    eraseBox.checked = false;  // the next helmet must not be erased by accident
    busy = false;
    renderIdle();
  }
}
