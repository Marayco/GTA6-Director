#include "core/key_taps.h"

#include <algorithm>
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

std::vector<int> KeyTaps::Held() const {
  std::vector<int> keys;
  for (const KeyTap& tap : held_) {
    if (tap.key != 0) keys.push_back(tap.key);
  }
  return keys;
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

std::vector<int> HeldKeys::Read(const bool (&now)[256], bool (&down)[256], const std::vector<int>& fresh) {
  std::vector<int> held;
  if (!away_) return held;
  away_ = false;
  for (int key = 1; key < 256; ++key) {
    const bool modifier = (key >= 0x10 && key <= 0x12) || (key >= 0xA0 && key <= 0xA5);
    if (!now[key] || down[key] || modifier || std::find(fresh.begin(), fresh.end(), key) != fresh.end()) continue;
    down[key] = true;
    held.push_back(key);
  }
  return held;
}

}  // namespace gta6d
