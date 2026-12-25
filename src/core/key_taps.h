#pragma once

// Keys and clicks that came and went between two frames of the editor. It reads the keyboard and the mouse where a frame
// is drawn: with a slow frame (a place that loads, a weak machine) a short press was over before anyone looked, and was
// lost. The raw input hears every press; what no frame saw is given to the editor afterwards, in order.

#include <array>
#include <cstdint>
#include <vector>

namespace gta6d {

// One whole press. Times are the system's milliseconds (GetTickCount), which go round after 49 days.
struct KeyTap {
  int key = 0;             // a virtual key, the left mouse button's too
  uint32_t down_ms = 0;
  bool ctrl = false, shift = false, alt = false;   // held as it went down
  long x = 0, y = 0;       // where the cursor was then, on the screen
};

class KeyTaps {
 public:
  // More than anyone types within a frame: a machine that stood for seconds does not play back a minute of keys.
  static constexpr size_t kMost = 24;

  // A key went down (its repeats while held may come too) and up again.
  void Down(const KeyTap& tap);
  void Up(int key);
  void Clear();
  // The whole presses since the last call.
  std::vector<KeyTap> Take();

 private:
  std::array<KeyTap, 256> held_{};   // key 0: up
  std::vector<KeyTap> done_;
};

// What the frames saw of each key.
class SeenKeys {
 public:
  void Saw(int key, uint32_t now_ms);
  // Whether no frame saw this press: the last one that saw the key down was before it.
  bool Missed(const KeyTap& tap) const;

 private:
  std::array<uint32_t, 256> at_{};
  std::array<bool, 256> ever_{};
};

}  // namespace gta6d
