#include "access_control.h"

#include <string.h>

namespace {

// F-SEC-2: fixed key, identical in firmware and app (webapp/js/protocol.js).
constexpr uint8_t AUTH_KEY[AUTH_KEY_LEN] = {
    0xCE, 0xEA, 0xB0, 0x6D, 0x6A, 0xC8, 0x8A, 0x0B,
    0xEC, 0x12, 0x4C, 0xB3, 0x34, 0xAA, 0xF0, 0xF4,
};

constexpr uint16_t NO_CONN = 0xFFFF;
// F-LOCK-3: time a new connection has to prove its client ID while locked.
constexpr uint32_t LOCKED_AUTH_TIMEOUT_MS = 2000;
// Time a rejected connection stays open so the app can read the reason.
constexpr uint32_t REJECT_GRACE_MS = 1000;

}  // namespace

AccessControl::AccessControl() {
  for (Connection& c : m_connections) c = {NO_CONN, AuthStatus::DENIED, false, {}, false, 0};
}

void AccessControl::onConnect(uint16_t connHandle, uint32_t nowMs) {
  std::lock_guard<std::mutex> lock(m_mutex);
  for (Connection& c : m_connections) {
    if (c.handle != NO_CONN) continue;
    c = {connHandle, AuthStatus::DENIED, false, {}, m_locked, nowMs + LOCKED_AUTH_TIMEOUT_MS};
    return;
  }
}

void AccessControl::onDisconnect(uint16_t connHandle) {
  std::lock_guard<std::mutex> lock(m_mutex);
  Connection* c = find(connHandle);
  if (c != nullptr) c->handle = NO_CONN;  // the lock itself stays (F-LOCK-5)
}

AuthStatus AccessControl::authenticate(uint16_t connHandle, const uint8_t* data, size_t len,
                                       uint32_t nowMs) {
  std::lock_guard<std::mutex> lock(m_mutex);
  Connection* c = find(connHandle);
  if (c == nullptr) return AuthStatus::DENIED;

  const bool keyValid = len >= AUTH_KEY_LEN && memcmp(data, AUTH_KEY, AUTH_KEY_LEN) == 0;
  c->hasClientId = len >= AUTH_KEY_LEN + CLIENT_ID_LEN;
  if (c->hasClientId) memcpy(c->clientId, data + AUTH_KEY_LEN, CLIENT_ID_LEN);

  if (!keyValid) {
    c->status = AuthStatus::DENIED;
  } else if (m_locked && !isLockOwner(*c)) {
    c->status = AuthStatus::LOCKED;
    c->hasDeadline = true;
    c->deadlineMs = nowMs + REJECT_GRACE_MS;
  } else {
    c->status = AuthStatus::GRANTED;
    c->hasDeadline = false;
  }
  return c->status;
}

AuthStatus AccessControl::status(uint16_t connHandle) const {
  std::lock_guard<std::mutex> lock(m_mutex);
  const Connection* c = find(connHandle);
  return c != nullptr ? c->status : AuthStatus::DENIED;
}

bool AccessControl::isAuthorized(uint16_t connHandle) const {
  return status(connHandle) == AuthStatus::GRANTED;
}

LockState AccessControl::lockState(uint16_t connHandle) const {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (!m_locked) return LockState::UNLOCKED;
  const Connection* c = find(connHandle);
  return c != nullptr && isLockOwner(*c) ? LockState::MINE : LockState::OTHER;
}

bool AccessControl::lock(uint16_t connHandle, uint32_t nowMs) {
  std::lock_guard<std::mutex> lock(m_mutex);
  const Connection* owner = find(connHandle);
  if (owner == nullptr || owner->status != AuthStatus::GRANTED || !owner->hasClientId) return false;

  m_locked = true;
  memcpy(m_lockOwner, owner->clientId, CLIENT_ID_LEN);
  for (Connection& c : m_connections) {
    if (c.handle == NO_CONN || isLockOwner(c)) continue;
    c.status = AuthStatus::LOCKED;
    c.hasDeadline = true;
    c.deadlineMs = nowMs + REJECT_GRACE_MS;
  }
  return true;
}

bool AccessControl::unlock(uint16_t connHandle) {
  std::lock_guard<std::mutex> lock(m_mutex);
  const Connection* c = find(connHandle);
  if (!m_locked) return c != nullptr && c->status == AuthStatus::GRANTED;
  if (c == nullptr || !isLockOwner(*c)) return false;
  m_locked = false;
  return true;
}

size_t AccessControl::takeExpired(uint32_t nowMs, uint16_t* out, size_t maxCount) {
  std::lock_guard<std::mutex> lock(m_mutex);
  size_t n = 0;
  for (Connection& c : m_connections) {
    if (c.handle == NO_CONN || !c.hasDeadline || n == maxCount) continue;
    if (static_cast<int32_t>(nowMs - c.deadlineMs) < 0) continue;
    c.hasDeadline = false;  // report once; the disconnect callback frees the entry
    out[n++] = c.handle;
  }
  return n;
}

AccessControl::Connection* AccessControl::find(uint16_t connHandle) {
  for (Connection& c : m_connections) {
    if (c.handle == connHandle) return &c;
  }
  return nullptr;
}

const AccessControl::Connection* AccessControl::find(uint16_t connHandle) const {
  for (const Connection& c : m_connections) {
    if (c.handle == connHandle) return &c;
  }
  return nullptr;
}

bool AccessControl::isLockOwner(const Connection& c) const {
  return c.hasClientId && memcmp(c.clientId, m_lockOwner, CLIENT_ID_LEN) == 0;
}
