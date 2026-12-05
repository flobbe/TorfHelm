#include "storage.h"

#include <LittleFS.h>
#include <Preferences.h>

#include "config.h"

namespace {

constexpr char NAMESPACE[] = "helm";
constexpr char KEY_NAME[] = "name";
constexpr char KEY_START_SCENE[] = "scene";
constexpr char KEY_LEGACY_BRIGHTNESS[] = "bright";  // written by the proof of concept

Preferences prefs;

}  // namespace

void storageBegin() {
  prefs.begin(NAMESPACE, false);
  if (prefs.isKey(KEY_LEGACY_BRIGHTNESS)) prefs.remove(KEY_LEGACY_BRIGHTNESS);

  // Custom animations live here (F-KEY-4). Formats an empty or damaged
  // partition; if even that fails, the helmet runs without it (NF-ROB-2).
  if (LittleFS.begin(true)) {
    Serial.printf("LittleFS: %u of %u bytes used\n", LittleFS.usedBytes(), LittleFS.totalBytes());
  } else {
    Serial.println("LittleFS not available");
  }
}

std::string loadDeviceName() {
  std::string name = prefs.getString(KEY_NAME, DEFAULT_NAME).c_str();
  if (name.empty() || name.size() > MAX_NAME_LEN) name = DEFAULT_NAME;
  return name;
}

void saveDeviceName(const std::string& name) { prefs.putString(KEY_NAME, name.c_str()); }

bool loadStartScene(Scene& out) {
  uint8_t wire[SCENE_WIRE_LEN];
  if (prefs.getBytesLength(KEY_START_SCENE) != sizeof(wire)) return false;
  prefs.getBytes(KEY_START_SCENE, wire, sizeof(wire));
  return decodeScene(wire, sizeof(wire), out);
}

bool saveStartScene(const Scene& scene) {
  uint8_t wire[SCENE_WIRE_LEN];
  encodeScene(scene, wire);
  return prefs.putBytes(KEY_START_SCENE, wire, sizeof(wire)) == sizeof(wire);
}
