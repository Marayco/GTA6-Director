#pragma once

// Tracks when destroyed world scenery (broken props, scorch marks, fires) should be restored on film rewind, loop, or
// export start. Pure logic; nothing here touches the game (plugin/scenery.h does).

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gta6d {

// How far an intact world object may shift (metres) or tilt (radians) before it counts as disturbed.
inline constexpr float kSceneryMoved = 0.15f;
inline constexpr float kSceneryTilted = 0.10f;
inline constexpr float kSceneryIntactHealth = 0.99f;
inline constexpr uint64_t kSceneryScrubCooldownMs = 400;

inline bool SceneryObjectDisturbed(bool broken, float frag_health, bool has_snapshot, const float orig_at[3], const float cur_at[3],
                                   const float orig_turn[3], const float cur_turn[3]) {
  if (broken) return true;
  if (frag_health >= 0.0f && frag_health < kSceneryIntactHealth) return true;
  if (!has_snapshot) return false;
  const float dx = cur_at[0] - orig_at[0];
  const float dy = cur_at[1] - orig_at[1];
  const float dz = cur_at[2] - orig_at[2];
  if (dx * dx + dy * dy + dz * dz > kSceneryMoved * kSceneryMoved) return true;
  for (int i = 0; i < 3; ++i) {
    const float diff = std::fabs(std::remainder(cur_turn[i] - orig_turn[i], 6.28318531f));
    if (diff > kSceneryTilted) return true;
  }
  return false;
}

class SceneryWatch {
 public:
  void Reset() {
    film_ = 0;
    last_frame_ = -1.0;
    furthest_frame_ = -1.0;
    cooldown_until_ms_ = 0;
  }

  // Called once per director tick. Returns true when scenery around the film should be restored.
  bool Step(uint64_t film_id, double frame, bool playing, bool exporting, uint64_t now_ms) {
    if (film_id != film_ || last_frame_ < 0.0) {
      film_ = film_id;
      last_frame_ = frame;
      furthest_frame_ = frame;
      return false;
    }
    if (playing || exporting) {
      furthest_frame_ = (std::max)(furthest_frame_, frame);
    }
    const bool rewound = frame + 0.5 < last_frame_;
    const bool had_played_past = furthest_frame_ > frame + 1.0;
    last_frame_ = frame;
    if (!rewound || !had_played_past) return false;
    // Loop wraps while playing restore immediately; manual backward scrubbing uses a short cooldown.
    if (!playing && now_ms < cooldown_until_ms_) return false;
    cooldown_until_ms_ = now_ms + kSceneryScrubCooldownMs;
    furthest_frame_ = frame;
    return true;
  }

  bool OnExportStart(uint64_t now_ms) {
    cooldown_until_ms_ = now_ms + kSceneryScrubCooldownMs;
    return true;
  }

 private:
  uint64_t film_ = 0;
  double last_frame_ = -1.0;
  double furthest_frame_ = -1.0;
  uint64_t cooldown_until_ms_ = 0;
};

}  // namespace gta6d
