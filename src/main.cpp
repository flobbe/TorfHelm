// LED viking helmet - Seeed Studio XIAO ESP32-C3/-C6, LiPo powered.
// Requirements: ANFORDERUNGEN.md, BLE protocol: PROTOKOLL.md
//
// Power notes (NF-STROM-*):
//  - Light sleep does not work with an active BLE connection, so the loop
//    waits with vTaskDelayUntil() and the CPU idles in the FreeRTOS idle task.
//  - A long advertising interval keeps the radio share low.

#include <Arduino.h>

#include "animation_store.h"
#include "ble_service.h"
#include "config.h"
#include "effect_registry.h"
#include "led_output.h"
#include "ota_update.h"
#include "renderer.h"
#include "scene_store.h"
#include "storage.h"

namespace {

LedOutput leds;
Renderer renderer;
SceneStore sceneStore;
OtaUpdate otaUpdate;
AnimationStore animationStore;
LogicalFrame frame;

constexpr Rgb OTA_PROGRESS_COLOR{0, 64, 255};
constexpr Rgb OTA_DONE_COLOR{0, 255, 0};

// Which animation is loaded into the renderer's buffer of each layer.
constexpr uint8_t NOTHING_LOADED = 0xFF;
uint8_t loadedSlot[HORN_COUNT] = {NOTHING_LOADED, NOTHING_LOADED};
uint32_t loadedGeneration[HORN_COUNT] = {};

// Loads animations from flash where needed; a missing one turns its layer off.
void loadAnimations(Scene& scene) {
  for (uint8_t i = 0; i < activeLayerCount(scene); ++i) {
    Layer& layer = scene.layers[i];
    if (layer.source != LayerSource::ANIMATION) {
      loadedSlot[i] = NOTHING_LOADED;
      continue;
    }
    const uint32_t generation = animationStore.generation();
    if (loadedSlot[i] == layer.id && loadedGeneration[i] == generation) continue;
    if (animationStore.load(layer.id, renderer.animation(i))) {
      loadedSlot[i] = layer.id;
      loadedGeneration[i] = generation;
    } else {
      layer.source = LayerSource::EFFECT;
      layer.id = static_cast<uint8_t>(EffectId::OFF);
      loadedSlot[i] = NOTHING_LOADED;
    }
  }
}

void applyScene(Scene scene) {
  sanitizeScene(scene);
  loadAnimations(scene);
  renderer.setScene(scene);
  leds.setBrightness(scene.brightness);
}

// F-PERS-3: start scene if valid and all its animations exist, else the default.
Scene startScene() {
  Scene scene;
  if (!loadStartScene(scene)) return defaultScene();
  for (uint8_t i = 0; i < activeLayerCount(scene); ++i) {
    const Layer& layer = scene.layers[i];
    if (layer.source == LayerSource::ANIMATION && !animationStore.exists(layer.id)) {
      return defaultScene();
    }
  }
  return scene;
}

void renderFrame() {
  if (otaUpdate.isActive()) {
    // F-BLE-3, F-OTA-5: simplified display while updating.
    renderProgressBar(otaUpdate.progressPerMille(),
                      otaUpdate.isDone() ? OTA_DONE_COLOR : OTA_PROGRESS_COLOR, frame);
  } else {
    renderer.render(millis(), frame);
  }
  leds.show(frame);
}

}  // namespace

void setup() {
  // No boot delay: the helmet lights up immediately (F-PERS-5). Flash via
  // USB by holding the BOOT button while plugging in or resetting.
  Serial.begin(115200);
  setCpuFrequencyMhz(CPU_FREQ_MHZ);
  Serial.printf("Helmet firmware %s\n", FIRMWARE_VERSION);
  leds.begin();

  // NVS and LittleFS are fast to mount; only the very first boot formats LittleFS.
  storageBegin();
  animationStore.begin();

  const Scene scene = startScene();
  applyScene(scene);
  renderFrame();  // light up before the slow BLE initialization
  sceneStore.set(scene);

  bleBegin(sceneStore, otaUpdate, animationStore);

  enableLoopWDT();  // NF-ROB-4: loop() feeds the watchdog after every iteration
}

void loop() {
  static TickType_t lastWake = xTaskGetTickCount();

  Scene scene;
  if (sceneStore.takeIfChanged(scene)) applyScene(scene);

  otaUpdate.poll();
  renderFrame();
  blePoll();

  // Fixed frame rate (F-LED-2) without busy waiting (NF-STROM-3).
  vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(FRAME_MS));
}
