// Flashing a helmet over USB with esptool-js and Web Serial (F-USB-*).
// The UI never touches the serial port directly, like with Helmet for BLE (NF-STIL-18).

import { ESPLoader, Transport } from '../vendor/esptool-js/esptool.js';
import { loadImage } from './firmware.js';
import { md5Hex } from './md5.js';

// Vendor ID of the native USB-Serial-JTAG of the ESP32-C3/-C6: the port dialog only lists Espressif boards.
const ESPRESSIF_USB_VENDOR_ID = 0x303A;
// USB-Serial-JTAG ignores the baud rate. Equal rates keep esptool-js from reopening the port.
const BAUD_RATE = 115200;

// Technical details only go to the console (NF-STIL-19).
const CONSOLE_TERMINAL = {
  clean() {},
  write(text) { console.debug('[esptool]', text); },
  writeLine(text) { console.debug('[esptool]', text); },
};

// Error with a message for the user. bootHelp: show how to enter download mode by hand (F-USB-3).
export class UsbError extends Error {
  constructor(message, { bootHelp = false } = {}) {
    super(message);
    this.bootHelp = bootHelp;
  }
}

function explain(error, phase) {
  console.warn(`USB ${phase} failed`, error);
  if (error instanceof UsbError) return error;
  const text = String(error?.message ?? error);
  if (phase === 'connect' && (error?.name === 'NetworkError' || error?.name === 'InvalidStateError' ||
                              /open serial port/i.test(text))) {
    return new UsbError('Die USB-Schnittstelle lässt sich nicht öffnen. Läuft noch ein anderes Programm darauf ' +
                        '(z. B. pio device monitor)? Unter Linux muss dein Benutzer in der Gruppe „dialout“ sein.');
  }
  if (phase === 'connect') {
    return new UsbError('Der Helm hat nicht geantwortet. Bring ihn von Hand in den Download-Modus.',
                        { bootHelp: true });
  }
  if (/md5/i.test(text)) return new UsbError('Die Prüfung nach dem Schreiben ist fehlgeschlagen. Bitte erneut versuchen.');
  if (error?.name === 'NetworkError') {
    return new UsbError('Die Verbindung zum Helm ist abgerissen (Kabel?). Bitte erneut versuchen.');
  }
  return new UsbError(text);
}

// "ESP32-C6" (esptool-js) -> "esp32c6" (key in firmware.json)
function manifestKey(chipName) {
  return chipName.toLowerCase().replace(/-/g, '');
}

export class UsbFlasher {
  constructor() {
    this.chip = '';
    this._transport = null;
    this._loader = null;
  }

  // Lets the user pick the port, resets the helmet into download mode and detects the chip.
  // Returns the chip name (e.g. "ESP32-C6"), or null if the port dialog was cancelled.
  async connect() {
    let port;
    try {
      port = await navigator.serial.requestPort({ filters: [{ usbVendorId: ESPRESSIF_USB_VENDOR_ID }] });
    } catch (e) {
      if (e.name === 'NotFoundError') return null;  // dialog cancelled
      throw explain(e, 'connect');
    }
    this._transport = new Transport(port, false);
    this._loader = new ESPLoader({
      transport: this._transport,
      baudrate: BAUD_RATE,
      romBaudrate: BAUD_RATE,
      terminal: CONSOLE_TERMINAL,
    });
    try {
      // F-USB-3: "default_reset" uses the USB-Serial-JTAG reset sequence on these chips.
      await this._loader.main();
    } catch (e) {
      await this._close();
      throw explain(e, 'connect');
    }
    this.chip = this._loader.chip.CHIP_NAME;
    return this.chip;
  }

  // F-USB-4: the firmware.json entry for the connected chip, or null if there is none for USB.
  entryFor(manifest) {
    const entry = manifest[manifestKey(this.chip)];
    return entry?.usb?.length ? entry : null;
  }

  // Leaves download mode without writing anything.
  async cancel() {
    try {
      await this._loader?.after('hard_reset');
    } catch (e) {
      console.warn('USB reset failed', e);
    }
    await this._close();
  }

  // Writes every image of entry.usb at its offset, verifies it and restarts the helmet (F-USB-5, F-USB-7).
  // onStatus(text) reports the current step, onProgress(0..1) the share already written.
  async flash(entry, { eraseAll = false, onStatus = () => {}, onProgress = () => {} } = {}) {
    try {
      onStatus('Lade die Firmware …');
      const images = [];
      for (const item of entry.usb) {
        images.push({ data: await loadImage(item), address: item.offset });  // checks size and CRC32
      }
      if (eraseAll) {
        onStatus('Lösche den Flash …');  // F-USB-6
        await this._loader.eraseFlash();
      }

      onStatus('Schreibe die Firmware …');
      const sizes = images.map(image => image.data.length);
      const total = sizes.reduce((sum, size) => sum + size, 0);
      const before = sizes.map((_, i) => sizes.slice(0, i).reduce((sum, size) => sum + size, 0));
      onProgress(0);
      await this._loader.writeFlash({
        fileArray: images,
        // The build already wrote the right flash settings into the bootloader header.
        flashMode: 'keep',
        flashFreq: 'keep',
        flashSize: 'keep',
        eraseAll: false,
        compress: true,
        reportProgress: (index, written, size) => {
          onProgress((before[index] + sizes[index] * (size ? written / size : 1)) / total);
        },
        calculateMD5Hash: md5Hex,
      });
      onStatus('Starte den Helm neu …');
      await this._loader.after('hard_reset');
      onProgress(1);
    } catch (e) {
      throw explain(e, 'flash');
    } finally {
      await this._close();
    }
  }

  async _close() {
    try {
      await this._transport?.disconnect();
    } catch (e) {
      console.warn('USB disconnect failed', e);
    }
    this._transport = null;
    this._loader = null;
  }
}
