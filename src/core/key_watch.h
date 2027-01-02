#pragma once

// Which keys of the film were just added or updated, for the flash the editor gives them (core/key_flash.h). Told by
// comparing the film's keys with those before its last change, so every way to set a key counts and none has to say so.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/film.h"
#include "core/own_light.h"

namespace gta6d {

// The number of a list of keys: one for each row of the timeline that has keys. 0 is none.
inline int TrackKeyList(int item) { return -item; }   // a camera's, or a light's on and off
inline int LookKeyList(LookChannel channel) { return 1 + static_cast<int>(channel); }
inline int LightKeyList(int item, LightValue value) { return 1000 + item * 4 + static_cast<int>(value); }
inline int FaceKeyList(int item) { return 500000 + item; }
inline int PoseKeyList(int item) { return 600000 + item; }
inline int OverlayKeyList(int overlay) { return 700000 + overlay; }
inline int GaitKeyList(int item) { return 800000 + item; }
inline int TransformKeyList(int item) { return 900000 + item; }
inline int SpeedKeyList() { return 999; }

struct WatchedKeys {
  int list = 0;
  std::vector<int> frames;      // ascending
  std::vector<uint64_t> held;   // what each of the first of them holds, as one number; its ease and handles are left out
  uint64_t since = 0;           // the step of Undo the list came with
  uint64_t quiet = 0;           // the last step that took keys of it away or moved them in time: it sets none
  float settled = 1e6f;         // seconds since such a change, with what followed on it without a pause
};

// Every list of the shot, those without keys too. A camera made from a recording takes no keys and is left out.
std::vector<WatchedKeys> KeysToWatch(const Shot& shot);

class KeyWatch {
 public:
  // Of a longer list only the new keys are found, not those that changed.
  static constexpr size_t kMostHeld = 2048;
  // More keys than this set at once were not set by hand: none of them flashes.
  static constexpr size_t kMostAtOnce = 64;
  // Changes closer together than this many seconds are one, whatever their steps: a window that makes its keys anew while
  // a slider of it is dragged opens a step each time.
  static constexpr float kOneChangeSeconds = 0.25f;

  // Once a frame, `dt` seconds after the last. The keys are looked at only when the film has changed. A key counts when it
  // is new or holds something else, once for each step of Undo and for changes that follow each other without a pause, so a
  // slider dragged over it is one flash. None does when the
  // film or its shot is another one, after an undo or a redo, when keys of its list went away or were moved in time, when
  // the list came with the same step, and after a frame so long that it would be old news. Without `tell` nothing counts.
  void Follow(const Document& doc, float dt, bool tell);
  // How long ago the key at `frame` was set, in seconds; below 0 when it was not, or longer ago than anything shows.
  float Since(int list, int frame) const;

 private:
  struct Set {
    int list = 0;
    int frame = 0;
    uint64_t step = 0;
    float seconds = 0;
    float still = 0;   // since it last changed
  };
  void Compare(std::vector<WatchedKeys>* now, uint64_t step);

  std::vector<WatchedKeys> lists_;
  std::vector<Set> set_;
  uint64_t serial_ = 0;
  int shot_ = -1;
  uint64_t revision_ = 0;
  uint64_t newest_ = 0;   // the highest revision seen: an undo and a redo go back to one at or below it
};

}  // namespace gta6d
