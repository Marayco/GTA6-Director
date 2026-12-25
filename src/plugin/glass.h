#pragma once

// The real lens of the still or video being made (core/real_lens.h): how many frames it takes through the glass, and the
// glass the film's lens is at this moment. The script thread measures it with the lens it keeps (director.cpp KeepLens),
// the export's thread reads it for each frame's place.

#include <algorithm>
#include <atomic>
#include <mutex>

#include "core/real_lens.h"

namespace gta6d::glass {

inline std::atomic<int> g_frames{0};
inline std::mutex g_mutex;
inline Glass g_now;

// 0 outside of an export through the glass.
inline int Frames() { return g_frames.load(std::memory_order_acquire); }

inline void Set(const Glass& glass) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_now = glass;
}
inline Glass Now() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_now;
}

// An export takes its pictures through the glass while this lives.
class InUse {
 public:
  explicit InUse(int frames) {
    Set({});
    g_frames.store(frames, std::memory_order_release);
  }
  ~InUse() { g_frames.store(0, std::memory_order_release); }
  InUse(const InUse&) = delete;
  InUse& operator=(const InUse&) = delete;
};

// `view` seen from the `index`th of the glass's points.
inline GlassLook Look(const LensView& shot, const LensView& view, int index, int blades, float aspect, uint32_t height) {
  return LookThroughGlass(shot, view, Now(), GlassPointOf(index, Frames(), blades), aspect, height);
}

}  // namespace gta6d::glass
