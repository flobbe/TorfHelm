// Lauflicht in Rot auf 5x WS2812 – Seeed Studio XIAO ESP32-C6, LiPo-Betrieb
// Helligkeit und Gerätename per Bluetooth LE einstellbar (z.B. über Web
// Bluetooth im Browser).
//
// BLE-Schnittstelle:
//   Service        1fb6c830-ebb2-4534-aa90-33e320ae3658
//   Characteristic 77901a9d-957d-4f34-91ca-58c36c5a6424  "Helligkeit"
//     - 1 Byte (uint8, 0..255), READ / WRITE / WRITE_NR / NOTIFY
//     - wird NICHT gespeichert: nach einem Neustart gilt DEFAULT_RED
//   Characteristic 3c1d9d6b-8a4e-4d2f-9b7a-5e0f2c6a1d48  "Gerätename"
//     - UTF-8-Text, 1..MAX_NAME_LEN Byte, READ / WRITE
//     - wird im NVS gespeichert und für das Advertising verwendet
//
// Stromspar-Hinweis:
//  - Light-Sleep (esp_light_sleep_start) verträgt sich nicht mit einer aktiven
//    BLE-Verbindung, deshalb wird zwischen den Schritten nur noch mit delay()
//    gewartet. Die CPU idlet dann im FreeRTOS-Idle-Task.
//  - Ein langes Advertising-Intervall hält den Funk-Anteil gering.

#include <Arduino.h>
#include <Adafruit_NeoPixel.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <mutex>
#include <string>

// ---------------- Konfiguration ----------------
constexpr uint8_t  LED_PIN        = D0;    // Datenleitung des Streifens (GPIO0)
constexpr uint16_t LED_COUNT      = 5;
constexpr uint8_t  DEFAULT_RED    = 28;    // Helligkeit nach jedem Start
constexpr uint32_t STEP_MS        = 120;   // Zeit pro Lauflicht-Schritt
constexpr uint32_t BOOT_DELAY_MS  = 3000;  // Zeitfenster zum Flashen nach Reset

constexpr char   DEFAULT_NAME[]   = "Helm";
// Legacy-Scan-Response fasst 31 Byte, davon 2 Byte Header für den Namen.
// 20 Byte lassen Luft und reichen für sprechende Namen.
constexpr size_t MAX_NAME_LEN     = 20;

constexpr char SERVICE_UUID[]     = "1fb6c830-ebb2-4534-aa90-33e320ae3658";
constexpr char BRIGHTNESS_UUID[]  = "77901a9d-957d-4f34-91ca-58c36c5a6424";
constexpr char NAME_UUID[]        = "3c1d9d6b-8a4e-4d2f-9b7a-5e0f2c6a1d48";
constexpr uint8_t ADV_INSTANCE    = 0;
// ------------------------------------------------

Adafruit_NeoPixel strip(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);
Preferences prefs;
uint8_t pos = 0;

// Wird aus dem NimBLE-Task geschrieben und in loop() gelesen.
volatile uint8_t brightness = DEFAULT_RED;

std::string deviceName = DEFAULT_NAME;  // aktuell verwendeter Name
std::mutex  nameMutex;                  // schützt pendingName
std::string pendingName;                // neuer Name aus dem BLE-Callback
volatile bool nameDirty = false;

NimBLECharacteristic* nameChr = nullptr;

// ---------------- BLE ----------------
class BrightnessCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    NimBLEAttValue v = chr->getValue();
    if (v.size() < 1) return;
    brightness = v.data()[0];
    chr->notify();  // andere verbundene Clients informieren
  }
};

class NameCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* chr, NimBLEConnInfo& connInfo) override {
    NimBLEAttValue v = chr->getValue();
    std::string name(reinterpret_cast<const char*>(v.data()), v.size());

    // Leerzeichen am Rand entfernen
    const auto first = name.find_first_not_of(' ');
    const auto last  = name.find_last_not_of(' ');
    name = (first == std::string::npos) ? "" : name.substr(first, last - first + 1);

    if (name.empty() || name.size() > MAX_NAME_LEN) {
      // Ungültig: alten Namen wiederherstellen, damit ein Lesen ihn liefert.
      std::lock_guard<std::mutex> lock(nameMutex);
      chr->setValue(nameDirty ? pendingName : deviceName);
      return;
    }

    chr->setValue(name);
    std::lock_guard<std::mutex> lock(nameMutex);
    pendingName = name;
    nameDirty   = true;  // Speichern/Advertising-Update erledigt loop()
  }
};

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* server, NimBLEConnInfo& connInfo) override {
    Serial.printf("BLE verbunden: %s\n", connInfo.getAddress().toString().c_str());
  }
  void onDisconnect(NimBLEServer* server, NimBLEConnInfo& connInfo, int reason) override {
    Serial.printf("BLE getrennt (Grund %d)\n", reason);
    NimBLEDevice::startAdvertising(ADV_INSTANCE);  // wieder sichtbar werden
  }
};

static BrightnessCallbacks brightnessCallbacks;
static NameCallbacks       nameCallbacks;
static ServerCallbacks     serverCallbacks;

// Scan-Response (enthält den Gerätenamen) setzen bzw. aktualisieren.
static void updateScanResponse() {
  NimBLEExtAdvertisement scanResp;
  scanResp.setLegacyAdvertising(true);
  scanResp.setName(deviceName);
  NimBLEDevice::getAdvertising()->setScanResponseData(ADV_INSTANCE, scanResp);
}

static void setupBle() {
  NimBLEDevice::init(deviceName);
  NimBLEDevice::setPower(3);  // dBm – reicht für Smartphone in der Nähe

  NimBLEServer* server = NimBLEDevice::createServer();
  server->setCallbacks(&serverCallbacks);

  NimBLEService* service = server->createService(SERVICE_UUID);

  NimBLECharacteristic* brightChr = service->createCharacteristic(
      BRIGHTNESS_UUID,
      NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE |
      NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::NOTIFY);
  brightChr->setCallbacks(&brightnessCallbacks);
  brightChr->setValue(static_cast<uint8_t>(brightness));

  nameChr = service->createCharacteristic(
      NAME_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE, MAX_NAME_LEN);
  nameChr->setCallbacks(&nameCallbacks);
  nameChr->setValue(deviceName);

  server->start();

  // Der vorkompilierte BLE-Stack des ESP32-C6 (Arduino-Core 3.x) hat Extended
  // Advertising fest aktiviert. Wir senden trotzdem klassisches ("legacy")
  // Advertising, damit jedes Smartphone/jeder Browser das Gerät findet.
  // Legacy-Pakete fassen nur 31 Byte: Service-UUID ins Advertising,
  // Gerätename in die Scan-Response.
  NimBLEExtAdvertisement advData;
  advData.setLegacyAdvertising(true);
  advData.setConnectable(true);
  advData.setScannable(true);
  advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  advData.addServiceUUID(SERVICE_UUID);  // damit der Browser per Service-Filter findet
  advData.setMinInterval(320);  // 320 * 0,625 ms = 200 ms
  advData.setMaxInterval(800);  // 800 * 0,625 ms = 500 ms

  NimBLEExtAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->setInstanceData(ADV_INSTANCE, advData);
  updateScanResponse();
  adv->start(ADV_INSTANCE);
}

// Neuen Namen übernehmen: speichern, GAP-Name und Advertising aktualisieren.
static void applyPendingName() {
  {
    std::lock_guard<std::mutex> lock(nameMutex);
    deviceName = pendingName;
    nameDirty  = false;
  }
  prefs.putString("name", deviceName.c_str());
  NimBLEDevice::setDeviceName(deviceName);

  NimBLEExtAdvertising* adv = NimBLEDevice::getAdvertising();
  const bool wasActive = adv->isActive(ADV_INSTANCE);
  if (wasActive) adv->stop(ADV_INSTANCE);
  updateScanResponse();
  // Bei bestehender Verbindung läuft kein Advertising – es startet beim
  // Trennen automatisch wieder (siehe onDisconnect) mit dem neuen Namen.
  if (wasActive) adv->start(ADV_INSTANCE);

  Serial.printf("Gerätename geändert: %s\n", deviceName.c_str());
}
// -------------------------------------

void setup() {
  // Nach dem Reset kurz wach bleiben: so bleibt USB erreichbar und das
  // Flashen klappt ohne BOOT-Taste.
  delay(BOOT_DELAY_MS);
  Serial.begin(115200);

  setCpuFrequencyMhz(80);  // Minimum für den Funk-Betrieb, spart trotzdem Strom

  prefs.begin("helm", false);
  prefs.remove("bright");  // Altlast der Vorversion: Helligkeit wird nicht mehr gespeichert
  deviceName = prefs.getString("name", DEFAULT_NAME).c_str();
  if (deviceName.empty() || deviceName.size() > MAX_NAME_LEN) deviceName = DEFAULT_NAME;

  strip.begin();
  strip.clear();
  strip.show();

  setupBle();
  Serial.printf("BLE gestartet als \"%s\"\n", deviceName.c_str());
}

void loop() {
  strip.clear();
  strip.setPixelColor(pos, strip.Color(brightness, 0, 0));
  strip.show();  // blockiert, bis die Übertragung fertig ist

  pos = (pos + 1) % LED_COUNT;

  if (nameDirty) applyPendingName();

  delay(STEP_MS);
}
