// Persistent settings in NVS (F-PERS-*).
//
// Writes to flash are slow: never call these from a BLE callback (NF-ROB-3).
#pragma once

#include <string>

#include "scene.h"

void storageBegin();

// Returns DEFAULT_NAME if no valid name is stored (F-PERS-4).
std::string loadDeviceName();
void saveDeviceName(const std::string& name);

// F-PERS-2, F-PERS-3: returns false if no valid start scene is stored.
// Whether referenced animations still exist is checked by the caller.
bool loadStartScene(Scene& out);
bool saveStartScene(const Scene& scene);
