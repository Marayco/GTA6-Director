#include "core/key_taps.h"

#include <utility>

namespace gta6d {
namespace {

bool Fits(int key) { return key > 0 && key < 256; }

}  // namespace

void KeyTaps::Down(const KeyTap& tap) {
  if (!Fits(tap.key) || held_[tap.key].key != 0) return;
  held_[tap.key] = tap;
}

void KeyTaps::Up(int key) {
  if (!Fits(key) || held_[key].key == 0) return;
  if (done_.size() < kMost) done_.push_back(held_[key]);
  held_[key] = KeyTap{};
}

void KeyTaps::Clear() {
  held_.fill(KeyTap{});
  done_.clear();
}

std::vector<KeyTap> KeyTaps::Take() { return std::exchange(done_, {}); }

void SeenKeys::Saw(int key, uint32_t now_ms) {
  if (!Fits(key)) return;
  at_[key] = now_ms;
  ever_[key] = true;
}

bool SeenKeys::Missed(const KeyTap& tap) const {
  if (!Fits(tap.key)) return false;
  return !ever_[tap.key] || static_cast<int32_t>(tap.down_ms - at_[tap.key]) > 0;
}

}  // namespace gta6d
