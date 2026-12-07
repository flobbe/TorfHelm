#include "ble_service.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <freertos/queue.h>

#include <atomic>
#include <mutex>
#include <string>

#include "access_control.h"
#include "config.h"
#include "crc32.h"
#include "effect_registry.h"
#include "result_code.h"
#include "storage.h"

namespace {

// ---------------- Protocol constants (PROTOKOLL.md) ----------------

constexpr char SERVICE_UUID[] = "1fb6c830-ebb2-4534-aa90-33e320ae3658";
constexpr char INFO_UUID[] = "399e1084-3a36-4f7c-afb5-42d69c1bba45";
constexpr char CATALOG_UUID[] = "11b34987-3b2d-4afc-bb4e-129f77c3b87b";
constexpr char SCENE_UUID[] = "6e6024c4-84eb-4e0f-85cf-5a9d90fe480c";
constexpr char COMMAND_UUID[] = "35765ed4-a2b2-4789-b0f1-2ef95ad7b635";
constexpr char TRANSFER_UUID[] = "dfdb8933-6cdc-438c-b485-b49e38297aeb";
constexpr char AUTH_UUID[] = "1f1c2387-c20c-4d55-b2a6-515eb7eeaddd";
constexpr char OTA_UUID[] = "020664ea-6536-414e-b95a-73e25361bb78";
constexpr char NAME_UUID[] = "3c1d9d6b-8a4e-4d2f-9b7a-5e0f2c6a1d48";

constexpr size_t MAX_ATTR_LEN = 512;  // largest ATT attribute value

// Command characteristic
constexpr uint8_t CMD_SAVE_START_SCENE = 0x01;
constexpr uint8_t CMD_LIST_ANIMATIONS = 0x02;
constexpr uint8_t CMD_DELETE_ANIMATION = 0x03;
constexpr uint8_t CMD_RENAME_ANIMATION = 0x04;
constexpr uint8_t CMD_LOCK = 0x05;
constexpr uint8_t CMD_UNLOCK = 0x06;
constexpr uint8_t LIST_END = 0xFF;

// Transfer characteristic
constexpr uint8_t XFER_UPLOAD_BEGIN = 0x01;
constexpr uint8_t XFER_UPLOAD_DATA = 0x02;
constexpr uint8_t XFER_DOWNLOAD_SELECT = 0x03;
constexpr size_t UPLOAD_BEGIN_LEN = 8;
constexpr size_t UPLOAD_DATA_HEADER_LEN = 3;
constexpr size_t DOWNLOAD_CHUNK_LEN = 480;

// The prebuilt BLE stack of the ESP32-C6 has extended advertising enabled, the one of the
// ESP32-C3 has not, and NimBLE-Arduino offers different advertising classes for the two.
// Both variants below send the same legacy advertising, so every phone finds the helmet
// (F-BLE-2). Legacy packets hold only 31 bytes: service UUID in the advertising data,
// name in the scan response.
#if CONFIG_BT_NIMBLE_EXT_ADV
constexpr uint8_t ADV_INSTANCE = 0;
#endif
constexpr int8_t TX_POWER_DBM = 3;  // NF-STROM-1: enough for a phone nearby
constexpr uint16_t ADV_UNIT_US = 625;
constexpr uint16_t ADV_MIN_INTERVAL = 200000 / ADV_UNIT_US;  // 200 ms
constexpr uint16_t ADV_MAX_INTERVAL = 500000 / ADV_UNIT_US;  // 500 ms

// Starts advertising again with the data set up by startAdvertising().
void resumeAdvertising() {
#if CONFIG_BT_NIMBLE_EXT_ADV
  NimBLEDevice::startAdvertising(ADV_INSTANCE);
#else
  NimBLEDevice::startAdvertising();
#endif
}

// ---------------- State ----------------

SceneStore* sceneStore = nullptr;
OtaUpdate* otaUpdate = nullptr;
AnimationStore* animationStore = nullptr;
AccessControl accessControl;

NimBLEServer* server = nullptr;
NimBLECharacteristic* sceneChr = nullptr;
NimBLECharacteristic* commandChr = nullptr;
NimBLECharacteristic* transferChr = nullptr;
NimBLECharacteristic* otaChr = nullptr;

// Commands that need flash access are queued for the main loop.
struct Command {
  uint16_t conn;
  uint8_t len;
  uint8_t data[2 + MAX_ANIMATION_NAME_LEN];
};
QueueHandle_t commandQueue = nullptr;
constexpr UBaseType_t COMMAND_QUEUE_LEN = 8;

// Per-connection read state; NimBLE task only.
struct ConnState {
  uint16_t handle;
  uint8_t catalogIndex;
  uint8_t downloadSlot;
  uint16_t downloadOffset;
};
ConnState connStates[AccessControl::MAX_CONNECTIONS];
constexpr uint16_t NO_CONN = 0xFFFF;

// Upload of one animation at a time (F-KEY-7). SHARED: the NimBLE task fills
// the buffer while RECEIVING, the main loop reads it while COMPLETE.
enum class UploadState : uint8_t { IDLE, RECEIVING, COMPLETE };
std::atomic<UploadState> uploadState{UploadState::IDLE};
uint16_t uploadConn = NO_CONN;
uint8_t uploadSlot = 0;
uint16_t uploadSize = 0;
uint16_t uploadReceived = 0;
uint32_t uploadCrc = 0;
uint8_t uploadBuffer[MAX_ANIMATION_BLOB_LEN];

// Device name. SHARED: written by the NimBLE task, applied by blePoll().
std::mutex nameMutex;
std::string pendingName;
bool nameDirty = false;
std::string deviceName;  // main loop only

// ---------------- Helpers ----------------

ConnState* connState(uint16_t conn) {
  for (ConnState& s : connStates) {
    if (s.handle == conn) return &s;
  }
  return nullptr;
}

void respond(uint16_t conn, std::initializer_list<uint8_t> bytes) {
  commandChr->notify(bytes.begin(), bytes.size(), conn);
}

void respondUpload(uint16_t conn, ResultCode code, uint8_t slot) {
  const uint8_t msg[] = {XFER_UPLOAD_BEGIN, static_cast<uint8_t>(code), slot};
  transferChr->notify(msg, sizeof(msg), conn);
}

ResultCode denyReason(uint16_t conn) {
  return accessControl.status(conn) == AuthStatus::LOCKED ? ResultCode::LOCKED
                                                          : ResultCode::NOT_AUTHORIZED;
}

std::string trimSpaces(const std::string& s) {
  const auto first = s.find_first_not_of(' ');
  if (first == std::string::npos) return "";
  const auto last = s.find_last_not_of(' ');
  return s.substr(first, last - first + 1);
}

const char* paramTypeName(ParamType type) {
  switch (type) {
    case ParamType::COLOR:
      return "color";
    case ParamType::CHOICE:
      return "choice";
    default:
      return "number";
  }
}

// F-EFF-2: self-description of one effect, e.g.
// {"id":2,"name":"Lauflicht","params":[{"name":"Farbe","type":"color","min":0,...}]}
std::string effectJson(uint8_t id) {
  const Effect& effect = effectById(id);
  std::string json = "{\"id\":" + std::to_string(id) + ",\"name\":\"" + effect.name() +
                     "\",\"params\":[";
  for (uint8_t i = 0; i < effect.paramCount(); ++i) {
    const ParamDesc& p = effect.param(i);
    if (i > 0) json += ",";
    json += "{\"name\":\"" + std::string(p.name) + "\",\"type\":\"" + paramTypeName(p.type) +
            "\",\"min\":" + std::to_string(p.min) + ",\"max\":" + std::to_string(p.max) +
            ",\"default\":" + std::to_string(p.defaultValue);
    if (p.choices != nullptr) {
      json += ",\"choices\":[\"";
      for (const char* c = p.choices; *c != '\0'; ++c) {
        json += *c == '|' ? std::string("\",\"") : std::string(1, *c);
      }
      json += "\"]";
    }
    json += "}";
  }
  return json + "]}";
}

// F-BLE-5
std::string infoJson(uint16_t conn) {
  return std::string("{\"fw\":\"") + FIRMWARE_VERSION + "\",\"proto\":" +
         std::to_string(PROTOCOL_VERSION) + ",\"chip\":\"" + CONFIG_IDF_TARGET +
         "\",\"leds\":" + std::to_string(N_LOGICAL) +
         ",\"effects\":" + std::to_string(effectCount()) +
         ",\"anims\":" + std::to_string(animationStore->count()) +
         ",\"maxAnims\":" + std::to_string(MAX_ANIMATIONS) +
         ",\"maxKeyframes\":" + std::to_string(MAX_KEYFRAMES) +
         ",\"lock\":" + std::to_string(static_cast<uint8_t>(accessControl.lockState(conn))) + "}";
}

// ---------------- Characteristic callbacks (NimBLE task) ----------------

class InfoCallbacks : public NimBLECharacteristicCallbacks {
  void onRead(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    chr->setValue(infoJson(connInfo.getConnHandle()));
  }
};

class CatalogCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    const NimBLEAttValue value = chr->getValue();
    ConnState* state = connState(connInfo.getConnHandle());
    if (state != nullptr && value.size() == 1) state->catalogIndex = value.data()[0];
  }

  void onRead(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    const ConnState* state = connState(connInfo.getConnHandle());
    const uint8_t id = state != nullptr ? state->catalogIndex : 0;
    chr->setValue(isValidEffectId(id) ? effectJson(id) : std::string("{}"));
  }
};

class SceneCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    const NimBLEAttValue value = chr->getValue();
    Scene scene;
    bool valid = accessControl.isAuthorized(connInfo.getConnHandle()) &&
                 decodeScene(value.data(), value.size(), scene);
    for (uint8_t i = 0; valid && i < activeLayerCount(scene); ++i) {
      const Layer& layer = scene.layers[i];
      if (layer.source == LayerSource::ANIMATION && !animationStore->exists(layer.id)) {
        valid = false;
      }
    }
    if (!valid) {
      // F-SEC-1, NF-ROB-1: reject and restore the current scene so a read returns it.
      uint8_t current[SCENE_WIRE_LEN];
      encodeScene(sceneStore->get(), current);
      chr->setValue(current, sizeof(current));
      return;
    }
    sceneStore->set(scene);
    chr->notify();  // F-BLE-4: inform all connected clients
  }

  void onRead(NimBLECharacteristic* chr, NimBLEConnInfo&) override {
    uint8_t current[SCENE_WIRE_LEN];
    encodeScene(sceneStore->get(), current);
    chr->setValue(current, sizeof(current));
  }
};

class CommandCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    const NimBLEAttValue value = chr->getValue();
    const uint16_t conn = connInfo.getConnHandle();
    if (value.size() == 0) return;
    const uint8_t op = value.data()[0];

    if (!accessControl.isAuthorized(conn)) {
      respond(conn, {op, static_cast<uint8_t>(denyReason(conn))});
      return;
    }
    switch (op) {
      case CMD_LOCK: {
        const bool ok = accessControl.lock(conn, millis());
        respond(conn, {op, static_cast<uint8_t>(ok ? ResultCode::OK : ResultCode::BAD_REQUEST)});
        if (ok) Serial.println("Helmet locked");
        return;
      }
      case CMD_UNLOCK: {
        const bool ok = accessControl.unlock(conn);
        respond(conn, {op, static_cast<uint8_t>(ok ? ResultCode::OK : ResultCode::LOCKED)});
        if (ok) Serial.println("Helmet unlocked");
        return;
      }
      default:
        break;
    }

    Command cmd{conn, 0, {}};
    if (value.size() > sizeof(cmd.data)) {
      respond(conn, {op, static_cast<uint8_t>(ResultCode::BAD_REQUEST)});
      return;
    }
    cmd.len = value.size();
    memcpy(cmd.data, value.data(), value.size());
    if (xQueueSend(commandQueue, &cmd, 0) != pdTRUE) {
      respond(conn, {op, static_cast<uint8_t>(ResultCode::BUSY)});
    }
  }
};

class TransferCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    const NimBLEAttValue value = chr->getValue();
    const uint16_t conn = connInfo.getConnHandle();
    const uint8_t* d = value.data();
    const size_t len = value.size();
    if (len == 0) return;

    switch (d[0]) {
      case XFER_UPLOAD_BEGIN:
        beginUpload(conn, d, len);
        break;
      case XFER_UPLOAD_DATA:
        receiveUpload(conn, d, len);
        break;
      case XFER_DOWNLOAD_SELECT: {
        ConnState* state = connState(conn);
        if (state != nullptr && len == 4) {
          state->downloadSlot = d[1];
          state->downloadOffset = readU16Le(&d[2]);
        }
        break;
      }
      default:
        break;
    }
  }

  // Download (F-KEY-6): u16 file size, then up to DOWNLOAD_CHUNK_LEN bytes from the selected offset.
  void onRead(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    const uint16_t conn = connInfo.getConnHandle();
    const ConnState* state = connState(conn);
    uint8_t buf[2 + DOWNLOAD_CHUNK_LEN];
    size_t fileSize = 0;
    size_t n = 0;
    if (state != nullptr && accessControl.isAuthorized(conn)) {
      n = animationStore->readFile(state->downloadSlot, state->downloadOffset, &buf[2],
                                   DOWNLOAD_CHUNK_LEN, fileSize);
    }
    writeU16Le(buf, fileSize);
    chr->setValue(buf, 2 + n);
  }

 private:
  static void beginUpload(uint16_t conn, const uint8_t* d, size_t len) {
    const uint8_t slot = len >= 2 ? d[1] : 0;
    if (!accessControl.isAuthorized(conn)) {
      respondUpload(conn, denyReason(conn), slot);
      return;
    }
    const uint16_t size = len == UPLOAD_BEGIN_LEN ? readU16Le(&d[2]) : 0;
    if (size == 0 || size > MAX_ANIMATION_BLOB_LEN ||
        (slot >= MAX_ANIMATIONS && slot != ANY_FREE_SLOT)) {
      respondUpload(conn, ResultCode::BAD_REQUEST, slot);
      return;
    }
    // A running upload of the same connection may be restarted.
    const UploadState state = uploadState;
    if (state == UploadState::COMPLETE || (state == UploadState::RECEIVING && uploadConn != conn)) {
      respondUpload(conn, ResultCode::BUSY, slot);
      return;
    }
    uploadConn = conn;
    uploadSlot = slot;
    uploadSize = size;
    uploadCrc = readU32Le(&d[4]);
    uploadReceived = 0;
    uploadState = UploadState::RECEIVING;
  }

  static void receiveUpload(uint16_t conn, const uint8_t* d, size_t len) {
    if (uploadState != UploadState::RECEIVING || conn != uploadConn) return;
    const size_t payloadLen = len >= UPLOAD_DATA_HEADER_LEN ? len - UPLOAD_DATA_HEADER_LEN : 0;
    if (payloadLen == 0 || readU16Le(&d[1]) != uploadReceived ||
        payloadLen > static_cast<size_t>(uploadSize - uploadReceived)) {
      uploadState = UploadState::IDLE;
      respondUpload(conn, ResultCode::BAD_REQUEST, uploadSlot);
      return;
    }
    memcpy(&uploadBuffer[uploadReceived], &d[UPLOAD_DATA_HEADER_LEN], payloadLen);
    uploadReceived += payloadLen;
    if (uploadReceived == uploadSize) uploadState = UploadState::COMPLETE;  // blePoll() stores it
  }
};

class NameCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    const NimBLEAttValue value = chr->getValue();
    const std::string name =
        trimSpaces(std::string(reinterpret_cast<const char*>(value.data()), value.size()));

    std::lock_guard<std::mutex> lock(nameMutex);
    if (!accessControl.isAuthorized(connInfo.getConnHandle()) || name.empty() ||
        name.size() > MAX_NAME_LEN) {
      chr->setValue(nameDirty ? pendingName : deviceName);  // reject, keep old name
      return;
    }
    chr->setValue(name);
    pendingName = name;
    nameDirty = true;
  }
};

// NimBLE cannot reject a write with an ATT error, so the app reads this
// characteristic after writing the key and gets an AuthStatus byte back.
class AuthCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    const NimBLEAttValue value = chr->getValue();
    accessControl.authenticate(connInfo.getConnHandle(), value.data(), value.size(), millis());
    chr->setValue(static_cast<uint8_t>(0));  // never keep the key readable
  }

  void onRead(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    chr->setValue(static_cast<uint8_t>(accessControl.status(connInfo.getConnHandle())));
  }
};

class OtaCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    const NimBLEAttValue value = chr->getValue();
    const uint16_t conn = connInfo.getConnHandle();
    otaUpdate->onWrite(conn, accessControl.isAuthorized(conn), value.data(), value.size());
  }
};

void notifyOta(const uint8_t* data, size_t len) { otaChr->notify(data, len); }

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*, NimBLEConnInfo& connInfo) override {
    const uint16_t conn = connInfo.getConnHandle();
    Serial.printf("BLE connected: %s\n", connInfo.getAddress().toString().c_str());
    accessControl.onConnect(conn, millis());
    for (ConnState& s : connStates) {
      if (s.handle == NO_CONN) {
        s = {conn, 0, 0, 0};
        break;
      }
    }
    // F-BLE-4: keep advertising so more clients can connect.
    resumeAdvertising();
  }

  void onDisconnect(NimBLEServer*, NimBLEConnInfo& connInfo, int reason) override {
    const uint16_t conn = connInfo.getConnHandle();
    Serial.printf("BLE disconnected (reason %d)\n", reason);
    accessControl.onDisconnect(conn);
    otaUpdate->onDisconnect(conn);
    ConnState* state = connState(conn);
    if (state != nullptr) state->handle = NO_CONN;
    if (uploadState == UploadState::RECEIVING && uploadConn == conn) {
      uploadState = UploadState::IDLE;
    }
    resumeAdvertising();  // F-BLE-1
  }
};

InfoCallbacks infoCallbacks;
CatalogCallbacks catalogCallbacks;
SceneCallbacks sceneCallbacks;
CommandCallbacks commandCallbacks;
TransferCallbacks transferCallbacks;
NameCallbacks nameCallbacks;
AuthCallbacks authCallbacks;
OtaCallbacks otaCallbacks;
ServerCallbacks serverCallbacks;

// ---------------- Advertising ----------------

#if CONFIG_BT_NIMBLE_EXT_ADV  // ESP32-C6

void updateScanResponse() {
  NimBLEExtAdvertisement scanResponse;
  scanResponse.setLegacyAdvertising(true);
  scanResponse.setName(deviceName);
  NimBLEDevice::getAdvertising()->setScanResponseData(ADV_INSTANCE, scanResponse);
}

void startAdvertising() {
  NimBLEExtAdvertisement advData;
  advData.setLegacyAdvertising(true);
  advData.setConnectable(true);
  advData.setScannable(true);
  advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  advData.addServiceUUID(SERVICE_UUID);
  advData.setMinInterval(ADV_MIN_INTERVAL);
  advData.setMaxInterval(ADV_MAX_INTERVAL);

  NimBLEExtAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->setInstanceData(ADV_INSTANCE, advData);
  updateScanResponse();
  adv->start(ADV_INSTANCE);
}

// Changes the name in the scan response, also while advertising.
void refreshAdvertisedName() {
  NimBLEExtAdvertising* adv = NimBLEDevice::getAdvertising();
  const bool wasActive = adv->isActive(ADV_INSTANCE);
  if (wasActive) adv->stop(ADV_INSTANCE);
  updateScanResponse();
  if (wasActive) adv->start(ADV_INSTANCE);
}

#else  // ESP32-C3

void updateScanResponse() {
  NimBLEAdvertisementData scanResponse;
  scanResponse.setName(deviceName);
  NimBLEDevice::getAdvertising()->setScanResponseData(scanResponse);
}

void startAdvertising() {
  NimBLEAdvertisementData advData;
  advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  advData.addServiceUUID(SERVICE_UUID);

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->setAdvertisementData(advData);
  adv->enableScanResponse(true);
  adv->setMinInterval(ADV_MIN_INTERVAL);
  adv->setMaxInterval(ADV_MAX_INTERVAL);
  updateScanResponse();
  adv->start();
}

// Changes the name in the scan response, also while advertising.
void refreshAdvertisedName() {
  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  const bool wasActive = adv->isAdvertising();
  if (wasActive) adv->stop();
  updateScanResponse();
  if (wasActive) adv->start();
}

#endif

// ---------------- Main loop work ----------------

void applyPendingName() {
  {
    std::lock_guard<std::mutex> lock(nameMutex);
    deviceName = pendingName;
    nameDirty = false;
  }
  saveDeviceName(deviceName);
  NimBLEDevice::setDeviceName(deviceName);

  refreshAdvertisedName();

  Serial.printf("Device name changed: %s\n", deviceName.c_str());
}

void listAnimations(uint16_t conn) {
  for (uint8_t slot = 0; slot < MAX_ANIMATIONS; ++slot) {
    const AnimationInfo info = animationStore->info(slot);
    if (!info.used) continue;
    uint8_t msg[5 + MAX_ANIMATION_NAME_LEN] = {CMD_LIST_ANIMATIONS,
                                               static_cast<uint8_t>(ResultCode::OK), slot,
                                               info.keyframeCount, info.nameLen};
    memcpy(&msg[5], info.name, info.nameLen);
    commandChr->notify(msg, 5 + info.nameLen, conn);
  }
  respond(conn, {CMD_LIST_ANIMATIONS, static_cast<uint8_t>(ResultCode::OK), LIST_END});
}

void processCommand(const Command& cmd) {
  const uint8_t op = cmd.data[0];
  const uint8_t slot = cmd.len >= 2 ? cmd.data[1] : 0;
  ResultCode result = ResultCode::BAD_REQUEST;

  switch (op) {
    case CMD_SAVE_START_SCENE:  // F-PERS-2
      result = saveStartScene(sceneStore->get()) ? ResultCode::OK : ResultCode::STORAGE_ERROR;
      respond(cmd.conn, {op, static_cast<uint8_t>(result)});
      return;
    case CMD_LIST_ANIMATIONS:
      listAnimations(cmd.conn);
      return;
    case CMD_DELETE_ANIMATION:
      if (cmd.len == 2) result = animationStore->remove(slot);
      break;
    case CMD_RENAME_ANIMATION:
      if (cmd.len >= 3) {
        result = animationStore->rename(slot, reinterpret_cast<const char*>(&cmd.data[2]),
                                        cmd.len - 2);
      }
      break;
    default:
      respond(cmd.conn, {op, static_cast<uint8_t>(ResultCode::BAD_REQUEST)});
      return;
  }
  if (result == ResultCode::OK) sceneStore->touch();  // reload a changed animation
  respond(cmd.conn, {op, static_cast<uint8_t>(result), slot});
}

void finishUpload() {
  uint8_t slot = uploadSlot;
  const ResultCode result = animationStore->save(slot, uploadBuffer, uploadSize, uploadCrc);
  Serial.printf("Animation upload to slot %u: result %u\n", slot, static_cast<uint8_t>(result));
  if (result == ResultCode::OK) sceneStore->touch();
  respondUpload(uploadConn, result, slot);
  uploadState = UploadState::IDLE;
}

}  // namespace

void bleBegin(SceneStore& store, OtaUpdate& ota, AnimationStore& animations) {
  sceneStore = &store;
  otaUpdate = &ota;
  animationStore = &animations;
  deviceName = loadDeviceName();
  commandQueue = xQueueCreate(COMMAND_QUEUE_LEN, sizeof(Command));
  for (ConnState& s : connStates) s = {NO_CONN, 0, 0, 0};

  NimBLEDevice::init(deviceName);
  NimBLEDevice::setPower(TX_POWER_DBM);

  server = NimBLEDevice::createServer();
  server->setCallbacks(&serverCallbacks);
  NimBLEService* service = server->createService(SERVICE_UUID);

  service->createCharacteristic(INFO_UUID, NIMBLE_PROPERTY::READ, MAX_ATTR_LEN)
      ->setCallbacks(&infoCallbacks);
  service
      ->createCharacteristic(CATALOG_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE,
                             MAX_ATTR_LEN)
      ->setCallbacks(&catalogCallbacks);

  sceneChr = service->createCharacteristic(SCENE_UUID,
                                           NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE |
                                               NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::NOTIFY,
                                           SCENE_WIRE_LEN);
  sceneChr->setCallbacks(&sceneCallbacks);
  uint8_t current[SCENE_WIRE_LEN];
  encodeScene(store.get(), current);
  sceneChr->setValue(current, sizeof(current));

  commandChr = service->createCharacteristic(
      COMMAND_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::NOTIFY, MAX_ATTR_LEN);
  commandChr->setCallbacks(&commandCallbacks);

  transferChr = service->createCharacteristic(TRANSFER_UUID,
                                              NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE |
                                                  NIMBLE_PROPERTY::WRITE_NR |
                                                  NIMBLE_PROPERTY::NOTIFY,
                                              MAX_ATTR_LEN);
  transferChr->setCallbacks(&transferCallbacks);

  NimBLECharacteristic* authChr = service->createCharacteristic(
      AUTH_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE, AUTH_KEY_LEN + CLIENT_ID_LEN);
  authChr->setCallbacks(&authCallbacks);
  authChr->setValue(static_cast<uint8_t>(0));

  otaChr = service->createCharacteristic(
      OTA_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::NOTIFY,
      MAX_ATTR_LEN);
  otaChr->setCallbacks(&otaCallbacks);
  ota.begin(notifyOta);

  NimBLECharacteristic* nameChr = service->createCharacteristic(
      NAME_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE, MAX_NAME_LEN);
  nameChr->setCallbacks(&nameCallbacks);
  nameChr->setValue(deviceName);

  server->start();
  startAdvertising();
  Serial.printf("BLE started as \"%s\"\n", deviceName.c_str());
}

void blePoll() {
  bool dirty;
  {
    std::lock_guard<std::mutex> lock(nameMutex);
    dirty = nameDirty;
  }
  if (dirty) applyPendingName();

  // F-LOCK-3: close connections of other phones.
  uint16_t expired[AccessControl::MAX_CONNECTIONS];
  const size_t n = accessControl.takeExpired(millis(), expired, AccessControl::MAX_CONNECTIONS);
  for (size_t i = 0; i < n; ++i) server->disconnect(expired[i]);

  Command cmd;
  while (xQueueReceive(commandQueue, &cmd, 0) == pdTRUE) processCommand(cmd);

  if (uploadState == UploadState::COMPLETE) finishUpload();
}
