#include "ota_update.h"

#include <Arduino.h>
#include <string.h>

#include "crc32.h"

using ota::Status;

namespace {

// Received but not yet written data. Holds the flow control window plus margin.
constexpr size_t BUFFER_SIZE = 2 * ota::WINDOW;
constexpr size_t WRITE_CHUNK = 1024;
constexpr size_t MAX_BYTES_PER_POLL = 16 * 1024;  // keeps the progress display alive
constexpr size_t START_LEN = 9;
constexpr size_t DATA_HEADER_LEN = 5;

constexpr uint32_t TIMEOUT_MS = 15000;
constexpr uint32_t RESTART_DELAY_MS = 1500;  // lets the DONE notification go out
// F-OTA-6: a new firmware counts as working once it has run this long. If it
// crashes or hangs before, the bootloader returns to the previous version.
constexpr uint32_t APP_CONFIRM_DELAY_MS = 10000;

}  // namespace

// Called by the Arduino core at boot: we confirm the app ourselves in confirmRunningApp().
extern "C" bool verifyRollbackLater() { return true; }

void OtaUpdate::begin(NotifyFn notify) {
  m_notify = notify;
  m_buffer = xStreamBufferCreate(BUFFER_SIZE, 1);
}

// ---------------- NimBLE task ----------------

void OtaUpdate::onWrite(uint16_t connHandle, bool authorized, const uint8_t* data, size_t len) {
  if (len == 0) return;
  switch (data[0]) {
    case ota::OP_START:
      if (!authorized) {
        notify(Status::ERR_NOT_AUTHORIZED, 0);  // F-OTA-2
        return;
      }
      handleStart(connHandle, data, len);
      break;
    case ota::OP_DATA:
      handleData(connHandle, data, len);
      break;
    case ota::OP_ABORT:
      if (m_state != State::IDLE && connHandle == m_ownerConn) {
        m_abortRequest = static_cast<uint8_t>(Status::ERR_ABORTED);
      }
      break;
    default:
      notify(Status::ERR_BAD_REQUEST, 0);
      break;
  }
}

void OtaUpdate::onDisconnect(uint16_t connHandle) {
  const State state = m_state;
  if ((state == State::STARTING || state == State::RECEIVING) && connHandle == m_ownerConn) {
    m_abortRequest = static_cast<uint8_t>(Status::ERR_ABORTED);
  }
}

void OtaUpdate::handleStart(uint16_t connHandle, const uint8_t* data, size_t len) {
  if (m_state != State::IDLE || m_abortRequest != 0) {
    notify(Status::ERR_BUSY, 0);
    return;
  }
  const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
  const uint32_t size = len == START_LEN ? readU32Le(data + 1) : 0;
  if (target == nullptr || size == 0 || size > target->size) {
    notify(Status::ERR_BAD_REQUEST, 0);
    return;
  }
  m_ownerConn = connHandle;
  m_imageSize = size;
  m_expectedCrc = readU32Le(data + 5);
  m_receivedOffset = 0;
  m_state = State::STARTING;  // poll() opens the partition and answers READY
}

void OtaUpdate::handleData(uint16_t connHandle, const uint8_t* data, size_t len) {
  // Late blocks after an abort are dropped silently.
  if (m_state != State::RECEIVING || connHandle != m_ownerConn || m_abortRequest != 0) return;

  if (len < DATA_HEADER_LEN) {
    m_abortRequest = static_cast<uint8_t>(Status::ERR_BAD_REQUEST);
    return;
  }
  const uint32_t offset = readU32Le(data + 1);
  const uint8_t* payload = data + DATA_HEADER_LEN;
  const size_t payloadLen = len - DATA_HEADER_LEN;

  if (offset != m_receivedOffset) {
    m_abortRequest = static_cast<uint8_t>(Status::ERR_SEQUENCE);
    return;
  }
  if (payloadLen > m_imageSize - m_receivedOffset) {
    m_abortRequest = static_cast<uint8_t>(Status::ERR_BAD_REQUEST);
    return;
  }
  // Check first: a partial send would corrupt the stream.
  if (xStreamBufferSpacesAvailable(m_buffer) < payloadLen) {
    m_abortRequest = static_cast<uint8_t>(Status::ERR_OVERFLOW);
    return;
  }
  xStreamBufferSend(m_buffer, payload, payloadLen, 0);
  m_receivedOffset += payloadLen;
}

// ---------------- Main loop ----------------

void OtaUpdate::poll() {
  confirmRunningApp();

  const uint8_t abortRequest = m_abortRequest;
  if (abortRequest != 0) {
    const State state = m_state;
    if (state == State::STARTING || state == State::RECEIVING) {
      abortUpdate(static_cast<Status>(abortRequest));
    }
    m_abortRequest = 0;
    return;
  }

  switch (m_state) {
    case State::IDLE:
      break;
    case State::STARTING:
      startUpdate();
      break;
    case State::RECEIVING:
      writeReceived();
      if (m_state != State::RECEIVING) break;  // aborted while writing
      if (m_writtenOffset == m_imageSize) {
        finishUpdate();
      } else if (millis() - m_lastActivityMs > TIMEOUT_MS) {
        abortUpdate(Status::ERR_TIMEOUT);
      }
      break;
    case State::DONE:
      if (static_cast<int32_t>(millis() - m_restartAtMs) >= 0) esp_restart();
      break;
  }
}

bool OtaUpdate::isActive() const { return m_state != State::IDLE; }

bool OtaUpdate::isDone() const { return m_state == State::DONE; }

uint16_t OtaUpdate::progressPerMille() const {
  if (m_imageSize == 0) return 0;
  return static_cast<uint16_t>(static_cast<uint64_t>(m_writtenOffset) * 1000 / m_imageSize);
}

void OtaUpdate::startUpdate() {
  m_partition = esp_ota_get_next_update_partition(nullptr);
  m_writtenOffset = 0;
  m_crc = 0;
  xStreamBufferReset(m_buffer);

  // Sequential writes erase sector by sector instead of the whole slot up front.
  if (esp_ota_begin(m_partition, OTA_WITH_SEQUENTIAL_WRITES, &m_handle) != ESP_OK) {
    abortUpdate(Status::ERR_FLASH);
    return;
  }
  m_handleOpen = true;
  m_lastActivityMs = millis();
  Serial.printf("OTA started: %u bytes -> %s\n", m_imageSize, m_partition->label);
  m_state = State::RECEIVING;
  notify(Status::READY, 0);
}

void OtaUpdate::writeReceived() {
  static uint8_t chunk[WRITE_CHUNK];
  size_t budget = MAX_BYTES_PER_POLL;

  while (budget > 0) {
    const size_t n = xStreamBufferReceive(m_buffer, chunk, sizeof(chunk), 0);
    if (n == 0) return;
    budget -= min(budget, n);

    const esp_err_t err = esp_ota_write(m_handle, chunk, n);
    if (err != ESP_OK) {
      // The first block is checked against the image header (magic byte, chip type).
      abortUpdate(err == ESP_ERR_OTA_VALIDATE_FAILED ? Status::ERR_VERIFY : Status::ERR_FLASH);
      return;
    }
    m_crc = crc32(chunk, n, m_crc);

    const uint32_t before = m_writtenOffset / ota::ACK_INTERVAL;
    m_writtenOffset += n;
    m_lastActivityMs = millis();
    if (m_writtenOffset / ota::ACK_INTERVAL != before && m_writtenOffset != m_imageSize) {
      notify(Status::PROGRESS, m_writtenOffset);
    }
  }
}

void OtaUpdate::finishUpdate() {
  if (m_crc != m_expectedCrc) {
    abortUpdate(Status::ERR_VERIFY);
    return;
  }
  // esp_ota_end() validates the complete image (F-OTA-4).
  const esp_err_t endErr = esp_ota_end(m_handle);
  m_handleOpen = false;
  if (endErr != ESP_OK) {
    abortUpdate(Status::ERR_VERIFY);
    return;
  }
  if (esp_ota_set_boot_partition(m_partition) != ESP_OK) {
    abortUpdate(Status::ERR_FLASH);
    return;
  }
  Serial.println("OTA done, restarting");
  notify(Status::DONE, m_writtenOffset);
  m_restartAtMs = millis() + RESTART_DELAY_MS;
  m_state = State::DONE;
}

void OtaUpdate::abortUpdate(Status status) {
  if (m_handleOpen) {
    esp_ota_abort(m_handle);
    m_handleOpen = false;
  }
  Serial.printf("OTA aborted: status 0x%02X at %u bytes\n", static_cast<uint8_t>(status),
                m_writtenOffset);
  notify(status, m_writtenOffset);
  m_state = State::IDLE;
}

void OtaUpdate::notify(Status status, uint32_t offset) {
  const uint8_t msg[ota::NOTIFY_LEN] = {
      static_cast<uint8_t>(status),          static_cast<uint8_t>(offset),
      static_cast<uint8_t>(offset >> 8),     static_cast<uint8_t>(offset >> 16),
      static_cast<uint8_t>(offset >> 24),
  };
  if (m_notify != nullptr) m_notify(msg, sizeof(msg));
}

void OtaUpdate::confirmRunningApp() {
  if (m_appConfirmed || millis() < APP_CONFIRM_DELAY_MS) return;
  m_appConfirmed = true;

  esp_ota_img_states_t state;
  if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
      state == ESP_OTA_IMG_PENDING_VERIFY) {
    esp_ota_mark_app_valid_cancel_rollback();
    Serial.println("New firmware confirmed");
  }
}
