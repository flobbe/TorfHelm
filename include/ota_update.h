// Firmware update over BLE (F-OTA-*).
//
// Protocol on the OTA characteristic, all integers little-endian:
//   App -> helmet (write):
//     0x01 START  u32 imageSize, u32 crc32       (write with response)
//     0x02 DATA   u32 offset, payload bytes      (write without response)
//     0x03 ABORT
//   Helmet -> app (notify): u8 status, u32 offset
//     READY     after START: send data from offset 0
//     PROGRESS  offset = bytes written to flash, sent every ACK_INTERVAL bytes.
//               The app must not send more than WINDOW bytes beyond the last
//               acknowledged offset (flow control).
//     DONE      image verified and activated, the helmet restarts
//     ERR_*     update aborted, offset = bytes written so far; the old
//               firmware keeps running (F-OTA-4)
//
// Threads: onWrite()/onDisconnect() run in the NimBLE task, poll() in the
// main loop. Flash access only happens in poll() (NF-ROB-3).
#pragma once

#include <esp_ota_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/stream_buffer.h>
#include <stddef.h>
#include <stdint.h>

#include <atomic>

namespace ota {

constexpr uint8_t OP_START = 0x01;
constexpr uint8_t OP_DATA = 0x02;
constexpr uint8_t OP_ABORT = 0x03;

enum class Status : uint8_t {
  READY = 0x00,
  PROGRESS = 0x01,
  DONE = 0x02,
  ERR_NOT_AUTHORIZED = 0xE1,
  ERR_BUSY = 0xE2,         // another update is running
  ERR_BAD_REQUEST = 0xE3,  // malformed message or invalid size
  ERR_SEQUENCE = 0xE4,     // unexpected offset in a DATA block
  ERR_OVERFLOW = 0xE5,     // app ignored the flow control window
  ERR_FLASH = 0xE6,
  ERR_VERIFY = 0xE7,       // CRC mismatch or invalid image (e.g. wrong chip)
  ERR_TIMEOUT = 0xE8,
  ERR_ABORTED = 0xE9,      // aborted by the app or by disconnecting
};

constexpr uint32_t ACK_INTERVAL = 2048;
constexpr uint32_t WINDOW = 8192;
constexpr size_t NOTIFY_LEN = 5;

}  // namespace ota

class OtaUpdate {
 public:
  using NotifyFn = void (*)(const uint8_t* data, size_t len);

  void begin(NotifyFn notify);

  // NimBLE task.
  void onWrite(uint16_t connHandle, bool authorized, const uint8_t* data, size_t len);
  void onDisconnect(uint16_t connHandle);

  // Main loop: writes received data to flash, finishes or aborts the update.
  void poll();

  // Main loop: true while an update is running or the restart is pending.
  bool isActive() const;
  bool isDone() const;
  uint16_t progressPerMille() const;

 private:
  enum class State : uint8_t { IDLE, STARTING, RECEIVING, DONE };

  void handleStart(uint16_t connHandle, const uint8_t* data, size_t len);
  void handleData(uint16_t connHandle, const uint8_t* data, size_t len);
  void startUpdate();
  void writeReceived();
  void finishUpdate();
  void abortUpdate(ota::Status status);
  void notify(ota::Status status, uint32_t offset);
  void confirmRunningApp();

  NotifyFn m_notify = nullptr;
  StreamBufferHandle_t m_buffer = nullptr;

  // SHARED between NimBLE task and main loop.
  std::atomic<State> m_state{State::IDLE};
  std::atomic<uint8_t> m_abortRequest{0};  // ota::Status, 0 = none
  // Written by the NimBLE task before m_state becomes STARTING, read-only afterwards.
  uint16_t m_ownerConn = 0;
  uint32_t m_imageSize = 0;
  uint32_t m_expectedCrc = 0;

  // NimBLE task only.
  uint32_t m_receivedOffset = 0;

  // Main loop only.
  const esp_partition_t* m_partition = nullptr;
  esp_ota_handle_t m_handle = 0;
  bool m_handleOpen = false;
  uint32_t m_writtenOffset = 0;
  uint32_t m_crc = 0;
  uint32_t m_lastActivityMs = 0;
  uint32_t m_restartAtMs = 0;
  bool m_appConfirmed = false;
};
