// Custom animations in LittleFS, one file per slot (F-KEY-4 .. F-KEY-7).
//
// Thread-safe: the index is read from the NimBLE task (scene validation,
// info, download), files are written from the main loop only.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <atomic>
#include <mutex>

#include "animation.h"

constexpr uint8_t ANY_FREE_SLOT = 0xFF;

class AnimationStore {
 public:
  // Scans all slots and deletes damaged files (NF-ROB-2). Requires a mounted LittleFS.
  void begin();

  // Main loop only (flash writes). The blob is checked against `crc` and
  // parsed before anything is written (F-KEY-7). `slot` = ANY_FREE_SLOT picks
  // the first free slot; the used slot is returned in `slot`.
  ResultCode save(uint8_t& slot, const uint8_t* blob, size_t len, uint32_t crc);
  ResultCode remove(uint8_t slot);
  ResultCode rename(uint8_t slot, const char* name, size_t nameLen);

  // Main loop: loads a slot for playback.
  bool load(uint8_t slot, Animation& out);

  // Any task.
  bool exists(uint8_t slot) const;
  AnimationInfo info(uint8_t slot) const;
  uint8_t count() const;
  // Increases whenever an animation is saved or removed, so players know to reload.
  uint32_t generation() const { return m_generation; }
  // Reads the stored file (blob + CRC) for download. Returns bytes read; `fileSize` = total size.
  size_t readFile(uint8_t slot, size_t offset, uint8_t* buf, size_t maxLen, size_t& fileSize) const;

 private:
  ResultCode writeFile(uint8_t slot, const uint8_t* blob, size_t len);
  bool readBlob(uint8_t slot, uint8_t* buf, size_t& len) const;

  mutable std::mutex m_mutex;
  bool m_available = false;
  std::atomic<uint32_t> m_generation{0};
  AnimationInfo m_index[MAX_ANIMATIONS]{};
};
