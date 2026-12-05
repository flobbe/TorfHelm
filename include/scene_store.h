// Thread-safe exchange of the scene between the NimBLE task and the render loop (NF-ROB-3).
//
// SHARED between tasks: only access the scene through these methods.
#pragma once

#include <mutex>

#include "scene.h"

class SceneStore {
 public:
  Scene get() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_scene;
  }

  void set(const Scene& scene) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_scene = scene;
    m_dirty = true;
  }

  // Modifies the scene in place under the lock, e.g. from a BLE callback.
  template <typename Fn>
  void update(Fn&& fn) {
    std::lock_guard<std::mutex> lock(m_mutex);
    fn(m_scene);
    m_dirty = true;
  }

  // Forces the render loop to re-apply the scene, e.g. after an animation changed on flash.
  void touch() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_dirty = true;
  }

  // Render loop: copies the scene into `out` if it changed since the last call.
  bool takeIfChanged(Scene& out) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_dirty) return false;
    out = m_scene;
    m_dirty = false;
    return true;
  }

 private:
  mutable std::mutex m_mutex;
  Scene m_scene{};
  bool m_dirty = false;
};
