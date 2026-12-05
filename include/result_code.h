// Result codes of commands and transfers on BLE, see PROTOKOLL.md.
#pragma once

#include <stdint.h>

enum class ResultCode : uint8_t {
  OK = 0,
  NOT_AUTHORIZED = 1,
  BAD_REQUEST = 2,
  NOT_FOUND = 3,
  STORAGE_ERROR = 4,
  LOCKED = 5,  // locked by another phone
  BUSY = 6,
  CRC_MISMATCH = 7,
  BAD_FORMAT = 8,
  LED_COUNT_MISMATCH = 9,  // F-KEY-5a
  NO_SPACE = 10,
};
