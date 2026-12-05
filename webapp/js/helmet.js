// BLE access to one helmet (NF-STIL-18). The UI never touches GATT directly.
//
// Events: 'change' (status, info, animations, ...), 'scene' (scene changed by
// another client), 'progress' (firmware update, detail = 0..1).

import * as P from './protocol.js';

const COMMAND_TIMEOUT_MS = 5000;
const RECONNECT_DELAYS_MS = [1000, 2000, 4000, 8000, 15000];
// Scene notifications shortly after a local change are echoes of our own writes.
const LOCAL_SCENE_HOLD_MS = 1000;
const DOWNLOAD_SELECT_LEN = 4;

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

function copyView(view) {
  return new DataView(view.buffer.slice(view.byteOffset, view.byteOffset + view.byteLength));
}

export class Helmet extends EventTarget {
  constructor(device) {
    super();
    this.device = device;
    this.id = device.id;
    this.name = device.name || 'Helm';
    // disconnected | connecting | connected | reconnecting | locked | error
    this.status = 'disconnected';
    this.error = '';
    this.info = null;
    this.incompatible = false;  // F-BLE-6
    this.catalog = [];
    this.scene = null;
    this.animations = [];
    this.lock = P.LOCK_STATE.UNLOCKED;
    this.busy = '';  // e.g. running firmware update

    this._chr = {};
    this._queue = Promise.resolve();
    this._userDisconnect = false;
    this._reconnecting = false;
    this._pendingScene = null;
    this._sceneWriteQueued = false;
    this._lastLocalSceneMs = 0;
    this._waiter = null;
    this._otaHandler = null;

    this._onSceneNotify = this._onSceneNotify.bind(this);
    this._onCommandNotify = this._onCommandNotify.bind(this);
    this._onTransferNotify = this._onTransferNotify.bind(this);
    this._onOtaNotify = e => this._otaHandler?.(copyView(e.target.value));
    device.addEventListener('gattserverdisconnected', () => this._onDisconnected());
  }

  get connected() {
    return this.status === 'connected';
  }

  effect(id) {
    return this.catalog.find(e => e.id === id);
  }

  // ---------------- Connection ----------------

  async connect() {
    this._userDisconnect = false;
    this._queue = Promise.resolve();
    this._setStatus(this._reconnecting ? 'reconnecting' : 'connecting');
    try {
      const server = await this.device.gatt.connect();
      const service = await server.getPrimaryService(P.SERVICE_UUID);
      for (const [key, uuid] of Object.entries(P.CHR)) {
        this._chr[key] = await service.getCharacteristic(uuid);
      }

      // F-APP-5: key and client ID right after connecting.
      const auth = new Uint8Array(32);
      auth.set(P.AUTH_KEY);
      auth.set(P.clientId(), 16);
      await this._chr.auth.writeValueWithResponse(auth);
      const authStatus = (await this._chr.auth.readValue()).getUint8(0);
      if (authStatus === P.AUTH_STATUS.LOCKED) {
        // F-APP-12: the helmet closes the connection itself.
        this._userDisconnect = true;
        this._setStatus('locked', 'Helm ist von einem anderen Handy gesperrt');
        return;
      }
      if (authStatus !== P.AUTH_STATUS.GRANTED) throw new Error('Schlüssel abgelehnt');

      this.info = JSON.parse(P.decodeText(await this._chr.info.readValue()));
      this.lock = this.info.lock;
      this.name = P.decodeText(await this._chr.name.readValue());
      this.incompatible = this.info.proto !== P.PROTOCOL_VERSION;
      if (!this.incompatible) {
        await this._readCatalog();
        this.scene = P.decodeScene(await this._chr.scene.readValue());
        await this._subscribe(this._chr.scene, this._onSceneNotify);
        await this._subscribe(this._chr.command, this._onCommandNotify);
        await this._subscribe(this._chr.transfer, this._onTransferNotify);
        this.animations = await this._listAnimations();
      }
      await this._subscribe(this._chr.ota, this._onOtaNotify);
      this._setStatus('connected');
    } catch (e) {
      if (this.device.gatt.connected) {
        this._userDisconnect = true;  // keep _onDisconnected from starting a second retry loop
        this.device.gatt.disconnect();
      }
      this._setStatus('error', e.message);
      throw e;
    }
  }

  disconnect() {
    this._userDisconnect = true;
    if (this.device.gatt.connected) this.device.gatt.disconnect();
    else this._setStatus('disconnected');
  }

  _onDisconnected() {
    this._rejectWaiter(new Error('Verbindung getrennt'));
    if (this.status === 'locked') return;
    if (this._userDisconnect || this.status !== 'connected') {
      if (this.status === 'connected') this._setStatus('disconnected');
      return;
    }
    this._reconnect();  // F-APP-4
  }

  async _reconnect() {
    if (this._reconnecting) return;
    this._reconnecting = true;
    try {
      for (const delay of RECONNECT_DELAYS_MS) {
        this._setStatus('reconnecting', 'Verbindung unterbrochen');
        await sleep(delay);
        if (this._userDisconnect) return;
        try {
          await this.connect();
          return;
        } catch {
          if (this.status === 'locked') return;
          this._userDisconnect = false;
        }
      }
      this._setStatus('disconnected', 'Verbindung verloren');
    } finally {
      this._reconnecting = false;
    }
  }

  async _subscribe(chr, handler) {
    chr.removeEventListener('characteristicvaluechanged', handler);
    chr.addEventListener('characteristicvaluechanged', handler);
    await chr.startNotifications();
  }

  async _readCatalog() {
    this.catalog = [];
    for (let id = 0; id < this.info.effects; id++) {
      await this._chr.catalog.writeValueWithResponse(new Uint8Array([id]));
      this.catalog.push(JSON.parse(P.decodeText(await this._chr.catalog.readValue())));
    }
  }

  // ---------------- Scene ----------------

  // F-APP-8: only the newest scene is sent when changes come in fast.
  setScene(scene) {
    this.scene = P.cloneScene(scene);
    this._pendingScene = P.encodeScene(scene);
    this._lastLocalSceneMs = Date.now();
    if (this._sceneWriteQueued) return;
    this._sceneWriteQueued = true;
    this._enqueue(async () => {
      this._sceneWriteQueued = false;
      const data = this._pendingScene;
      this._pendingScene = null;
      if (data && this.connected) await this._chr.scene.writeValueWithoutResponse(data);
    }).catch(e => console.warn(`${this.name}: scene write failed`, e));
  }

  _onSceneNotify(e) {
    if (Date.now() - this._lastLocalSceneMs < LOCAL_SCENE_HOLD_MS) return;
    const scene = P.decodeScene(copyView(e.target.value));
    if (!scene) return;
    this.scene = scene;
    this.dispatchEvent(new Event('scene'));
  }

  // ---------------- Commands ----------------

  async saveStartScene() {
    await this._enqueue(() => this._command(P.CMD.SAVE_START_SCENE));
  }

  async setLocked(locked) {
    await this._enqueue(() => this._command(locked ? P.CMD.LOCK : P.CMD.UNLOCK));
    this.lock = locked ? P.LOCK_STATE.MINE : P.LOCK_STATE.UNLOCKED;
    this._changed();
  }

  async rename(name) {
    const bytes = P.encodeText(name.trim());
    if (bytes.length === 0 || bytes.length > P.MAX_NAME_BYTES) {
      throw new Error(`Name muss 1–${P.MAX_NAME_BYTES} Byte lang sein`);
    }
    await this._enqueue(async () => {
      await this._chr.name.writeValueWithResponse(bytes);
      this.name = P.decodeText(await this._chr.name.readValue());
    });
    this._changed();
    if (this.name !== name.trim()) throw new Error('Name wurde abgelehnt');
  }

  async refreshAnimations() {
    this.animations = await this._enqueue(() => this._listAnimations());
    this._changed();
  }

  async deleteAnimation(slot) {
    await this._enqueue(() => this._command(P.CMD.DELETE_ANIMATION, [slot]));
    await this.refreshAnimations();
  }

  async renameAnimation(slot, name) {
    const bytes = P.encodeText(name.trim());
    if (bytes.length === 0 || bytes.length > P.MAX_NAME_BYTES) {
      throw new Error(`Name muss 1–${P.MAX_NAME_BYTES} Byte lang sein`);
    }
    await this._enqueue(() => this._command(P.CMD.RENAME_ANIMATION, [slot, ...bytes]));
    await this.refreshAnimations();
  }

  async _listAnimations() {
    const items = await this._command(P.CMD.LIST_ANIMATIONS);
    return items.map(v => ({
      slot: v.getUint8(2),
      keyframes: v.getUint8(3),
      name: P.decodeText(new Uint8Array(v.buffer, 5, v.getUint8(4))),
    }));
  }

  // Sends a command and waits for its notification. Must run inside the queue.
  async _command(op, payload = []) {
    const response = this._expect('command', op);
    await this._chr.command.writeValueWithResponse(new Uint8Array([op, ...payload]));
    return response;
  }

  _onCommandNotify(e) {
    const v = copyView(e.target.value);
    const w = this._waiter;
    if (!w || w.source !== 'command' || v.getUint8(0) !== w.op) return;
    const result = v.getUint8(1);
    if (w.op === P.CMD.LIST_ANIMATIONS && result === 0) {
      if (v.byteLength === 3 && v.getUint8(2) === P.LIST_END) this._resolveWaiter(w.items);
      else w.items.push(v);
      return;
    }
    if (result !== 0) this._rejectWaiter(new Error(P.RESULT_TEXT[result] ?? `Fehler ${result}`));
    else this._resolveWaiter(v);
  }

  // ---------------- Animation transfer (F-KEY-6) ----------------

  // Returns the slot the helmet stored the animation in.
  async uploadAnimation(animation, slot = P.ANY_FREE_SLOT) {
    const stored = await this._enqueue(async () => {
      const blob = P.encodeAnimation(animation);
      const begin = new DataView(new ArrayBuffer(8));
      begin.setUint8(0, P.XFER.UPLOAD_BEGIN);
      begin.setUint8(1, slot);
      begin.setUint16(2, blob.length, true);
      begin.setUint32(4, P.crc32(blob), true);

      const result = this._expect('transfer', P.XFER.UPLOAD_BEGIN);
      result.catch(() => {});  // awaited below; avoid an unhandled rejection meanwhile
      await this._chr.transfer.writeValueWithResponse(begin.buffer);

      const chunk = P.BLOCK_BYTES - 3;
      for (let offset = 0; offset < blob.length && this._waiter; offset += chunk) {
        const part = blob.subarray(offset, offset + chunk);
        const block = new Uint8Array(3 + part.length);
        block.set([P.XFER.UPLOAD_DATA, offset & 0xFF, offset >> 8]);
        block.set(part, 3);
        await this._chr.transfer.writeValueWithoutResponse(block);
      }
      return (await result).getUint8(2);
    });
    await this.refreshAnimations();
    return stored;
  }

  async downloadAnimation(slot) {
    const file = await this._enqueue(async () => {
      let data = new Uint8Array(0);
      let size = Infinity;
      while (data.length < size) {
        const select = new Uint8Array(DOWNLOAD_SELECT_LEN);
        select.set([P.XFER.DOWNLOAD_SELECT, slot, data.length & 0xFF, data.length >> 8]);
        await this._chr.transfer.writeValueWithResponse(select);
        const v = await this._chr.transfer.readValue();
        size = v.getUint16(0, true);
        if (size === 0 || v.byteLength <= 2) throw new Error('Animation nicht gefunden');
        const next = new Uint8Array(data.length + v.byteLength - 2);
        next.set(data);
        next.set(new Uint8Array(v.buffer, v.byteOffset + 2, v.byteLength - 2), data.length);
        data = next;
      }
      return data;
    });
    const blob = file.subarray(0, file.length - 4);
    const crc = new DataView(file.buffer, file.length - 4).getUint32(0, true);
    if (P.crc32(blob) !== crc) throw new Error('Prüfsumme der Animation falsch');
    return P.decodeAnimation(blob);
  }

  _onTransferNotify(e) {
    const v = copyView(e.target.value);
    const w = this._waiter;
    if (!w || w.source !== 'transfer' || v.getUint8(0) !== w.op) return;
    const result = v.getUint8(1);
    if (result !== 0) this._rejectWaiter(new Error(P.RESULT_TEXT[result] ?? `Fehler ${result}`));
    else this._resolveWaiter(v);
  }

  // ---------------- Firmware update (F-OTA-*) ----------------

  async updateFirmware(image) {
    if (image[0] !== 0xE9) throw new Error('Das ist kein ESP32-Firmware-Image');
    this.busy = 'Firmware-Update';
    this._changed();
    try {
      await this._enqueue(() => this._runOta(image));
    } catch (e) {
      if (this.device.gatt.connected) {
        try {
          await this._chr.ota.writeValueWithResponse(new Uint8Array([P.OTA.ABORT]));
        } catch { /* connection may be gone */ }
      }
      throw e;
    } finally {
      this._otaHandler = null;
      this.busy = '';
      this._changed();
    }
  }

  async _runOta(image) {
    let acked = 0;
    let done = false;
    let failure = null;
    let wake = null;
    const wait = () => new Promise(resolve => { wake = resolve; });
    this._otaHandler = v => {
      const status = v.getUint8(0);
      if (status in P.OTA_ERROR_TEXT) failure = new Error(P.OTA_ERROR_TEXT[status]);
      else if (status === P.OTA.PROGRESS) acked = v.getUint32(1, true);
      else if (status === P.OTA.DONE) done = true;
      wake?.();
    };
    const check = () => {
      if (failure) throw failure;
      if (!this.device.gatt.connected) throw new Error('Verbindung getrennt');
    };

    const start = new DataView(new ArrayBuffer(9));
    start.setUint8(0, P.OTA.START);
    start.setUint32(1, image.length, true);
    start.setUint32(5, P.crc32(image), true);
    const ready = wait();
    await this._chr.ota.writeValueWithResponse(start.buffer);
    await Promise.race([ready, sleep(COMMAND_TIMEOUT_MS)]);
    check();

    const chunk = P.BLOCK_BYTES - 5;
    let sent = 0;
    while (sent < image.length) {
      // Flow control: stay within the window beyond the last acknowledged offset.
      while (sent - acked >= P.OTA.WINDOW && !failure) {
        await Promise.race([wait(), sleep(COMMAND_TIMEOUT_MS)]);
        check();
      }
      check();
      const n = Math.min(chunk, image.length - sent);
      const block = new Uint8Array(5 + n);
      block[0] = P.OTA.DATA;
      new DataView(block.buffer).setUint32(1, sent, true);
      block.set(image.subarray(sent, sent + n), 5);
      await this._chr.ota.writeValueWithoutResponse(block);
      sent += n;
      this.dispatchEvent(new CustomEvent('progress', { detail: acked / image.length }));
    }
    // Writing and checking the last part takes a moment.
    const deadline = Date.now() + 30000;
    while (!done && Date.now() < deadline) {
      check();
      await Promise.race([wait(), sleep(500)]);
    }
    check();
    if (!done) throw new Error('Keine Bestätigung vom Helm');
    this.dispatchEvent(new CustomEvent('progress', { detail: 1 }));
  }

  // ---------------- Internals ----------------

  // Serializes GATT operations: only one may run at a time.
  _enqueue(fn) {
    const run = this._queue.then(fn);
    this._queue = run.catch(() => {});
    return run;
  }

  _expect(source, op) {
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        if (this._waiter?.timer === timer) this._rejectWaiter(new Error('Keine Antwort vom Helm'));
      }, COMMAND_TIMEOUT_MS);
      this._waiter = { source, op, resolve, reject, timer, items: [] };
    });
  }

  _resolveWaiter(value) {
    const w = this._waiter;
    if (!w) return;
    this._waiter = null;
    clearTimeout(w.timer);
    w.resolve(value);
  }

  _rejectWaiter(error) {
    const w = this._waiter;
    if (!w) return;
    this._waiter = null;
    clearTimeout(w.timer);
    w.reject(error);
  }

  _setStatus(status, error = '') {
    this.status = status;
    this.error = error;
    this._changed();
  }

  _changed() {
    this.dispatchEvent(new Event('change'));
  }
}
