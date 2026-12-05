#include "animation_store.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <string.h>

#include "crc32.h"

namespace {

constexpr char DIR[] = "/anim";
constexpr size_t CRC_LEN = 4;
constexpr size_t MAX_FILE_LEN = MAX_ANIMATION_BLOB_LEN + CRC_LEN;
constexpr size_t FS_RESERVE_BYTES = 2 * 4096;  // LittleFS needs free blocks for copy-on-write

// Scratch buffer for reading and rewriting files; guarded by m_mutex.
uint8_t scratch[MAX_FILE_LEN];

String slotPath(uint8_t slot, const char* ext = "bin") {
  return String(DIR) + "/" + slot + "." + ext;
}

}  // namespace

void AnimationStore::begin() {
  std::lock_guard<std::mutex> lock(m_mutex);
  m_available = LittleFS.exists(DIR) || LittleFS.mkdir(DIR);
  if (!m_available) return;

  for (uint8_t slot = 0; slot < MAX_ANIMATIONS; ++slot) {
    m_index[slot] = {};
    LittleFS.remove(slotPath(slot, "tmp"));  // leftover of an interrupted write
    if (!LittleFS.exists(slotPath(slot))) continue;
    size_t len = 0;
    if (!readBlob(slot, scratch, len) ||
        parseAnimation(scratch, len, nullptr, &m_index[slot]) != ResultCode::OK) {
      Serial.printf("Animation %u damaged or incompatible, deleted\n", slot);
      LittleFS.remove(slotPath(slot));
      m_index[slot] = {};
    }
  }
  uint8_t used = 0;
  for (const AnimationInfo& info : m_index) used += info.used ? 1 : 0;
  Serial.printf("%u custom animations\n", used);
}

ResultCode AnimationStore::save(uint8_t& slot, const uint8_t* blob, size_t len, uint32_t crc) {
  if (crc32(blob, len) != crc) return ResultCode::CRC_MISMATCH;
  AnimationInfo info{};
  const ResultCode parsed = parseAnimation(blob, len, nullptr, &info);
  if (parsed != ResultCode::OK) return parsed;

  std::lock_guard<std::mutex> lock(m_mutex);
  if (!m_available) return ResultCode::STORAGE_ERROR;
  if (slot == ANY_FREE_SLOT) {
    for (uint8_t i = 0; i < MAX_ANIMATIONS && slot == ANY_FREE_SLOT; ++i) {
      if (!m_index[i].used) slot = i;
    }
    if (slot == ANY_FREE_SLOT) return ResultCode::NO_SPACE;
  }
  if (slot >= MAX_ANIMATIONS) return ResultCode::BAD_REQUEST;
  if (LittleFS.totalBytes() - LittleFS.usedBytes() < len + CRC_LEN + FS_RESERVE_BYTES) {
    return ResultCode::NO_SPACE;
  }
  const ResultCode written = writeFile(slot, blob, len);
  if (written == ResultCode::OK) {
    m_index[slot] = info;
    ++m_generation;
  }
  return written;
}

ResultCode AnimationStore::remove(uint8_t slot) {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (slot >= MAX_ANIMATIONS || !m_index[slot].used) return ResultCode::NOT_FOUND;
  if (!LittleFS.remove(slotPath(slot))) return ResultCode::STORAGE_ERROR;
  m_index[slot] = {};
  ++m_generation;
  return ResultCode::OK;
}

ResultCode AnimationStore::rename(uint8_t slot, const char* name, size_t nameLen) {
  if (nameLen == 0 || nameLen > MAX_ANIMATION_NAME_LEN) return ResultCode::BAD_REQUEST;
  std::lock_guard<std::mutex> lock(m_mutex);
  if (slot >= MAX_ANIMATIONS || !m_index[slot].used) return ResultCode::NOT_FOUND;

  size_t len = 0;
  if (!readBlob(slot, scratch, len)) return ResultCode::STORAGE_ERROR;
  scratch[3] = nameLen;
  memset(&scratch[4], 0, MAX_ANIMATION_NAME_LEN);
  memcpy(&scratch[4], name, nameLen);

  const ResultCode written = writeFile(slot, scratch, len);
  if (written == ResultCode::OK) {
    m_index[slot].nameLen = nameLen;
    memcpy(m_index[slot].name, &scratch[4], MAX_ANIMATION_NAME_LEN);
  }
  return written;
}

bool AnimationStore::load(uint8_t slot, Animation& out) {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (slot >= MAX_ANIMATIONS || !m_index[slot].used) return false;
  size_t len = 0;
  return readBlob(slot, scratch, len) &&
         parseAnimation(scratch, len, &out, nullptr) == ResultCode::OK;
}

bool AnimationStore::exists(uint8_t slot) const {
  std::lock_guard<std::mutex> lock(m_mutex);
  return slot < MAX_ANIMATIONS && m_index[slot].used;
}

AnimationInfo AnimationStore::info(uint8_t slot) const {
  std::lock_guard<std::mutex> lock(m_mutex);
  return slot < MAX_ANIMATIONS ? m_index[slot] : AnimationInfo{};
}

uint8_t AnimationStore::count() const {
  std::lock_guard<std::mutex> lock(m_mutex);
  uint8_t n = 0;
  for (const AnimationInfo& info : m_index) n += info.used ? 1 : 0;
  return n;
}

size_t AnimationStore::readFile(uint8_t slot, size_t offset, uint8_t* buf, size_t maxLen,
                                size_t& fileSize) const {
  std::lock_guard<std::mutex> lock(m_mutex);
  fileSize = 0;
  if (slot >= MAX_ANIMATIONS || !m_index[slot].used) return 0;
  File file = LittleFS.open(slotPath(slot), "r");
  if (!file) return 0;
  fileSize = file.size();
  if (offset >= fileSize || !file.seek(offset)) return 0;
  return file.read(buf, maxLen);
}

// Caller holds m_mutex. Writes to a temporary file first, so an interrupted
// write never leaves a broken animation behind (F-KEY-7).
ResultCode AnimationStore::writeFile(uint8_t slot, const uint8_t* blob, size_t len) {
  const String tmpPath = slotPath(slot, "tmp");
  const String path = slotPath(slot);
  uint8_t crc[CRC_LEN];
  writeU32Le(crc, crc32(blob, len));

  File file = LittleFS.open(tmpPath, "w");
  if (!file) return ResultCode::STORAGE_ERROR;
  const bool ok = file.write(blob, len) == len && file.write(crc, CRC_LEN) == CRC_LEN;
  file.close();
  if (!ok) {
    LittleFS.remove(tmpPath);
    return ResultCode::STORAGE_ERROR;
  }
  // LittleFS replaces an existing target; remove first in case the VFS layer does not.
  if (!LittleFS.rename(tmpPath, path)) {
    LittleFS.remove(path);
    if (!LittleFS.rename(tmpPath, path)) {
      LittleFS.remove(tmpPath);
      return ResultCode::STORAGE_ERROR;
    }
  }
  return ResultCode::OK;
}

// Caller holds m_mutex. Reads a file and checks its CRC; `len` = blob length without CRC.
bool AnimationStore::readBlob(uint8_t slot, uint8_t* buf, size_t& len) const {
  File file = LittleFS.open(slotPath(slot), "r");
  if (!file) return false;
  const size_t size = file.size();
  if (size <= CRC_LEN || size > MAX_FILE_LEN || file.read(buf, size) != size) return false;
  len = size - CRC_LEN;
  return crc32(buf, len) == readU32Le(&buf[len]);
}
