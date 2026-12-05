// Access protection with a fixed key (F-SEC-*) and the lock (F-LOCK-*).
//
// Not meant to withstand a targeted attack: it only keeps people with a
// generic BLE app (e.g. nRF Connect) from changing a helmet by accident.
// Thread-safe: used from the NimBLE task and the main loop.
#pragma once

#include <sdkconfig.h>
#include <stddef.h>
#include <stdint.h>

#include <mutex>

constexpr size_t AUTH_KEY_LEN = 16;
constexpr size_t CLIENT_ID_LEN = 16;

// Value of the auth characteristic when read (per connection).
enum class AuthStatus : uint8_t {
  DENIED = 0,   // no or wrong key
  GRANTED = 1,  // may write
  LOCKED = 2,   // locked by another phone, the connection will be closed (F-APP-12)
};

// Lock state from the point of view of one connection.
enum class LockState : uint8_t { UNLOCKED = 0, MINE = 1, OTHER = 2 };

class AccessControl {
 public:
  static constexpr size_t MAX_CONNECTIONS = CONFIG_BT_NIMBLE_MAX_CONNECTIONS;

  AccessControl();

  void onConnect(uint16_t connHandle, uint32_t nowMs);
  void onDisconnect(uint16_t connHandle);

  // Auth write: 16-byte key, optionally followed by the 16-byte client ID (F-LOCK-2).
  AuthStatus authenticate(uint16_t connHandle, const uint8_t* data, size_t len, uint32_t nowMs);
  AuthStatus status(uint16_t connHandle) const;
  bool isAuthorized(uint16_t connHandle) const;
  LockState lockState(uint16_t connHandle) const;

  // F-LOCK-1: requires an authorized connection with client ID. Connections
  // of other phones are scheduled for disconnection (F-LOCK-3).
  bool lock(uint16_t connHandle, uint32_t nowMs);
  // F-LOCK-4: only the phone holding the lock may unlock.
  bool unlock(uint16_t connHandle);

  // Main loop: collects connections that must be closed now. Returns the count.
  size_t takeExpired(uint32_t nowMs, uint16_t* out, size_t maxCount);

 private:
  struct Connection {
    uint16_t handle;
    AuthStatus status;
    bool hasClientId;
    uint8_t clientId[CLIENT_ID_LEN];
    bool hasDeadline;
    uint32_t deadlineMs;  // close the connection at this time
  };

  Connection* find(uint16_t connHandle);
  const Connection* find(uint16_t connHandle) const;
  bool isLockOwner(const Connection& c) const;

  mutable std::mutex m_mutex;
  Connection m_connections[MAX_CONNECTIONS];
  // RAM only: a restart always unlocks (F-PERS-6, F-LOCK-5).
  bool m_locked = false;
  uint8_t m_lockOwner[CLIENT_ID_LEN]{};
};
