// BLE GATT service, protocol v1. The protocol is documented in PROTOKOLL.md.
//
// Callbacks run in the NimBLE task and only validate and hand over data.
// Everything slow (flash writes) happens in blePoll() in the main loop (NF-ROB-3).
#pragma once

#include "animation_store.h"
#include "ota_update.h"
#include "scene_store.h"

void bleBegin(SceneStore& sceneStore, OtaUpdate& ota, AnimationStore& animations);

// Call regularly from the main loop: device name changes, commands, finished
// uploads and disconnecting connections rejected by the lock.
void blePoll();
