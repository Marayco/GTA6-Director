#pragma once

// How far a recorded vehicle's doors, bonnet and boot were open, and when: kept with its drive (core/drive.h Drive::doors)
// and played back with it. A percentage a door, by core/vehicle_switches.h's numbers; 0 is shut. Nothing here knows the
// game.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

#include "core/vehicle_switches.h"

namespace gta6d {

struct DoorsOpen {
  std::array<uint8_t, kVehicleDoors> open{};
  bool AllShut() const { return open == decltype(open){}; }
  bool operator==(const DoorsOpen& other) const { return open == other.open; }
  bool operator!=(const DoorsOpen& other) const { return open != other.open; }
};

struct DoorRatios {
  std::array<float, kVehicleDoors> open{};
  bool AllShut() const {
    return std::all_of(open.begin(), open.end(), [](float r) { return !(r > 0.001f); });
  }
};

// How far the game says a door is open, 0 to 1, as a percentage: one that rattles in its lock is shut.
inline uint8_t PercentOpen(float ratio) {
  if (!(ratio > 0.02f)) return 0;
  return ratio > 0.98f ? uint8_t{100} : static_cast<uint8_t>(ratio * 100.0f + 0.5f);
}

// The doors at one moment of a recording, on the recorder's clock.
struct DoorSample {
  double seconds = 0;
  DoorsOpen doors;
};
// ... and of a drive, in seconds on the drive's own clock: before 0 when a door moved before the drive begins, past its
// end when one was shut after it.
struct DoorKey {
  float time = 0;
  DoorsOpen doors;
};
inline bool operator==(const DoorKey& a, const DoorKey& b) { return a.time == b.time && a.doors == b.doors; }

inline constexpr int kDoorStep = 4;             // percent: a smaller move is no move
inline constexpr double kDoorsUnseenFor = 1.0;  // seconds without a look
inline constexpr double kDoorSwings = 0.25;     // seconds a door takes that moved meanwhile
inline constexpr double kDoorStood = 0.1;       // seconds: for longer than this it stood before it moved
inline constexpr float kDoorSnapMaxSeconds = 0.08f;  // 0 -> 100% in <= 80 ms that never moves again: broken/glitched door

// Filters physically impossible single-tick 0 -> 100% door snaps that stay permanently at 100% (such as a torn-off bonnet
// or a damaged bus reporting all doors at 100% on one tick). Real multi-step swings and doors that move again are kept.
inline std::vector<DoorKey> CleanDoorKeys(std::vector<DoorKey> keys) {
  if (keys.size() < 2) return keys;
  bool changed = false;
  for (size_t door = 0; door < kVehicleDoors; ++door) {
    for (size_t i = 1; i < keys.size(); ++i) {
      if (keys[i - 1].doors.open[door] != 0 || keys[i].doors.open[door] != 100) continue;
      const float dt = keys[i].time - keys[i - 1].time;
      if (!(dt > 0.0f && dt <= kDoorSnapMaxSeconds)) continue;
      bool stuck = true;
      for (size_t j = i + 1; j < keys.size(); ++j) {
        if (keys[j].doors.open[door] != 100) {
          stuck = false;
          break;
        }
      }
      if (!stuck) continue;
      for (size_t j = i; j < keys.size(); ++j) keys[j].doors.open[door] = 0;
      changed = true;
      break;
    }
  }
  if (!changed) return keys;
  if (std::all_of(keys.begin(), keys.end(), [](const DoorKey& key) { return key.doors.AllShut(); })) return {};
  std::vector<DoorKey> out;
  out.reserve(keys.size());
  for (size_t i = 0; i < keys.size(); ++i) {
    const bool same_prev = !out.empty() && out.back().doors == keys[i].doors;
    const bool same_next = i + 1 < keys.size() && keys[i].doors == keys[i + 1].doors;
    if (same_prev && (same_next || i + 1 == keys.size())) continue;
    out.push_back(keys[i]);
  }
  return out;
}

// What a recorder saw of one vehicle's doors, only where they moved: shut or open all along is one sample.
class DoorLog {
 public:
  void Add(double seconds, const DoorsOpen& now) {
    if (!kept_.empty() && !(seconds > last_.seconds)) return;
    if (kept_.empty()) {
      kept_.push_back({seconds, now});
    } else if (Moved(kept_.back().doors, now)) {
      // They stood as they were until the last look; what moved while nobody looked, at the end of that.
      if (seconds - last_.seconds > kDoorsUnseenFor) last_.seconds = seconds - kDoorSwings;
      if (last_.seconds > kept_.back().seconds + kDoorStood) kept_.push_back(last_);
      kept_.push_back({seconds, now});
    }
    last_ = {seconds, now};
  }
  const std::vector<DoorSample>& samples() const { return kept_; }
  // Whether one stood open at the last look.
  bool open() const { return !kept_.empty() && !last_.doors.AllShut(); }

 private:
  static bool Moved(const DoorsOpen& a, const DoorsOpen& b) {
    for (size_t i = 0; i < a.open.size(); ++i) {
      if (std::abs(static_cast<int>(a.open[i]) - b.open[i]) >= kDoorStep || (a.open[i] == 0) != (b.open[i] == 0) ||
          (a.open[i] == 100) != (b.open[i] == 100)) {
        return true;
      }
    }
    return false;
  }
  std::vector<DoorSample> kept_;
  DoorSample last_;
};

// The same as a drive's keys, `zero` the moment on the recorder's clock the drive begins at. None when no door was ever
// open.
inline std::vector<DoorKey> KeysOfDoors(const std::vector<DoorSample>& samples, double zero) {
  std::vector<DoorKey> keys;
  if (std::all_of(samples.begin(), samples.end(), [](const DoorSample& sample) { return sample.doors.AllShut(); })) return keys;
  for (const DoorSample& sample : samples) {
    const float time = static_cast<float>(sample.seconds - zero);
    if (keys.empty() || time > keys.back().time) keys.push_back({time, sample.doors});
  }
  return CleanDoorKeys(std::move(keys));
}

// Continuous door open ratios (0.0 shut to 1.0 wide open) interpolated at `time`, for direct hinge-ratio playback
// without integer quantization or SET_VEHICLE_DOOR_CONTROL physics snaps.
inline DoorRatios DoorRatiosAt(const std::vector<DoorKey>& keys, float time) {
  DoorRatios now;
  if (keys.empty()) return now;
  const auto after = std::upper_bound(keys.begin(), keys.end(), time, [](float at, const DoorKey& key) { return at < key.time; });
  if (after == keys.begin()) {
    for (size_t i = 0; i < now.open.size(); ++i) now.open[i] = static_cast<float>(keys.front().doors.open[i]) / 100.0f;
    return now;
  }
  if (after == keys.end()) {
    for (size_t i = 0; i < now.open.size(); ++i) now.open[i] = static_cast<float>(keys.back().doors.open[i]) / 100.0f;
    return now;
  }
  const DoorKey& a = *(after - 1);
  const float share = (time - a.time) / (after->time - a.time);
  for (size_t i = 0; i < now.open.size(); ++i) {
    const float from = static_cast<float>(a.doors.open[i]) / 100.0f;
    const float to = static_cast<float>(after->doors.open[i]) / 100.0f;
    now.open[i] = std::clamp(from + (to - from) * share, 0.0f, 1.0f);
  }
  return now;
}

// The doors at `time`: between two keys on the way from the one to the other, before the first as at the first, after the
// last as at the last.
inline DoorsOpen DoorsAt(const std::vector<DoorKey>& keys, float time) {
  if (keys.empty()) return {};
  const auto after = std::upper_bound(keys.begin(), keys.end(), time, [](float at, const DoorKey& key) { return at < key.time; });
  if (after == keys.begin()) return keys.front().doors;
  if (after == keys.end()) return keys.back().doors;
  const DoorKey& a = *(after - 1);
  const float share = (time - a.time) / (after->time - a.time);
  DoorsOpen now;
  for (size_t i = 0; i < now.open.size(); ++i) {
    const float from = a.doors.open[i], to = after->doors.open[i];
    now.open[i] = static_cast<uint8_t>(from + (to - from) * share + 0.5f);
  }
  return now;
}

// The swing destination for each door while the film plays: GTA VI's SET_VEHICLE_DOOR_CONTROL starts a smooth swing
// toward a target and resets the rendered hinge for one frame each time it is re-invoked, so feeding every 1%
// intermediate sample causes continuous flickering. Look ahead along any active monotonic swing (gaps <= 0.35 s,
// duration <= 2.5 s) and return its destination angle so each opening/closing swing is issued once. Long holds with
// minor settle drift (<= 4%) stay constant, and small mid-swing wobbles or 3% frame rattles do not re-trigger control.
inline DoorsOpen DoorSwingTargetsAt(const std::vector<DoorKey>& keys, float time) {
  DoorsOpen now = DoorsAt(keys, time);
  if (keys.size() < 2) return now;
  const auto after = std::upper_bound(keys.begin(), keys.end(), time, [](float at, const DoorKey& key) { return at < key.time; });
  if (after == keys.begin() || after == keys.end()) return now;
  const size_t next_idx = static_cast<size_t>(after - keys.begin());
  const DoorKey& prev = keys[next_idx - 1];
  const DoorKey& next = keys[next_idx];
  constexpr float kMaxSwingGap = 0.35f;
  constexpr float kMaxSwingLook = 2.5f;
  constexpr int kWobble = kDoorStep;
  const bool long_gap = (next.time - prev.time) > kMaxSwingGap;
  for (size_t d = 0; d < kVehicleDoors; ++d) {
    const int p = prev.doors.open[d];
    const int n = next.doors.open[d];
    if (long_gap) {
      // Holding between swings: never look across a long pause into a future close/open, and hold tiny drift steady.
      now.open[d] = static_cast<uint8_t>(std::abs(n - p) <= kWobble ? p : n);
      continue;
    }
    // Shut door staying shut on this step: never open early just because another door has dense keys nearby.
    if (p == 0 && n == 0) {
      now.open[d] = 0;
      continue;
    }
    // Determine swing direction across the local dense burst (ignoring brief plateaus and <= kWobble physics wobble).
    int dir = 0;
    if (std::abs(n - p) > kWobble) {
      dir = n > p ? 1 : -1;
    } else {
      size_t scan = next_idx;
      while (scan + 1 < keys.size()) {
        const float dt = keys[scan + 1].time - keys[scan].time;
        if (dt > kMaxSwingGap || keys[scan + 1].time - time > kMaxSwingLook) break;
        const int v = keys[scan + 1].doors.open[d];
        if (std::abs(v - p) > kWobble) {
          dir = v > p ? 1 : -1;
          break;
        }
        ++scan;
      }
      if (dir == 0) {
        // End of a ramp (e.g. 3 -> 0 -> 0 or 96 -> 100) or tiny rattle (0 -> 3 -> 0): settle at the burst's endpoint.
        now.open[d] = keys[scan].doors.open[d];
        continue;
      }
    }
    int target = (dir > 0) ? std::max(p, n) : std::min(p, n);
    size_t cur = next_idx;
    while (cur + 1 < keys.size()) {
      const float dt = keys[cur + 1].time - keys[cur].time;
      if (dt > kMaxSwingGap || keys[cur + 1].time - time > kMaxSwingLook) break;
      const int v_nxt = keys[cur + 1].doors.open[d];
      if ((dir > 0 && v_nxt < target - kWobble) || (dir < 0 && v_nxt > target + kWobble)) break;
      if ((dir > 0 && v_nxt > target) || (dir < 0 && v_nxt < target)) target = v_nxt;
      ++cur;
    }
    now.open[d] = static_cast<uint8_t>(target);
  }
  return now;
}

// The keys of a drive cut so that it begins `from` seconds into it.
inline std::vector<DoorKey> CutDoors(const std::vector<DoorKey>& keys, float from) {
  if (keys.empty() || !(from > 0)) return keys;
  std::vector<DoorKey> cut = {{0, DoorsAt(keys, from)}};
  for (DoorKey key : keys) {
    key.time -= from;
    if (key.time > 0) cut.push_back(key);
  }
  if (std::all_of(cut.begin(), cut.end(), [](const DoorKey& key) { return key.doors.AllShut(); })) cut.clear();
  return cut;
}

// --- what the game is told ---

// How the game has one door follow what was recorded. At once it can only be wide open or shut; a share of the way is
// told as where the door is to go, and the game's physics take it there while the world runs.
struct DoorOrder {
  enum class Now { Nothing, Open, Shut } now = Now::Nothing;
  bool go = false;
  float share = 0;   // where to: 0 shut to 1 wide open
};
struct DoorTold {
  int percent = -1;  // what was told last; below 0, nothing yet
  int still = 0;     // ticks since
};
inline constexpr int kDoorJump = 40;         // percent in one tick, faster than a door moves: the playhead was put elsewhere
inline constexpr int kDoorHalf = 50;         // from here on wide open, where it is told at once
inline constexpr int kDoorLocksAfter = 24;   // ticks after it was told to shut, it is put in its lock
// `wanted`: percent. `moves`: the film runs and the world does not stand, at any speed; else it stands or is moved by hand.
inline DoorOrder NextDoorOrder(int wanted, bool moves, DoorTold* told) {
  DoorOrder order;
  order.share = static_cast<float>(wanted) / 100.0f;
  const int before = told->percent;
  if (wanted == before) {
    ++told->still;
    // Do NOT re-call SET_VEHICLE_DOOR_CONTROL on steady open doors: in GTA VI each call resets the door's
    // rendered hinge for one frame, causing continuous flickering.
    if (wanted == 0 && told->still == kDoorLocksAfter) order.now = DoorOrder::Now::Shut;
    return order;
  }
  told->percent = wanted;
  told->still = 0;
  // When `moves` is true and a door transitions cleanly from 0 -> target or target -> 0 (e.g. a swing target from
  // DoorSwingTargetsAt like 0 -> 100%), let SET_VEHICLE_DOOR_CONTROL swing it smoothly instead of snapping via Open.
  if (before < 0 || !moves) {
    const bool open = wanted >= kDoorHalf;
    if (before < 0 || wanted == 0 || open != (before >= kDoorHalf)) order.now = open ? DoorOrder::Now::Open : DoorOrder::Now::Shut;
    order.go = wanted > 0;   // wide open too, or it goes back to where it was sent last
    if (order.now == DoorOrder::Now::Shut && !order.go) told->still = kDoorLocksAfter;   // in its lock
    return order;
  }
  order.go = true;
  return order;
}

}  // namespace gta6d
