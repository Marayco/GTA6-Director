#pragma once

// The game keeps the references scripts have of its people, vehicles and things in a store of 1850 (plugin/pools.h), and with none left
// it ends itself, whoever asks for one. Some of its natives need one for each call or for what they answer. The plugin leaves those
// uncalled while few are left, and goes on as it does when the game has no answer.

#include <cstddef>
#include <cstdint>
#include <iterator>

namespace gta6d {

// What is no longer asked as less is left, the first of them first.
enum class RoomStep : size_t { Single, Always };
// ... each while no more than so many are left, by RoomStep.
inline constexpr uint32_t kLeftAt[] = {100};
static_assert(std::size(kLeftAt) == static_cast<size_t>(RoomStep::Always));
inline constexpr uint32_t kOpensAbove = 50;   // more than that again before it is asked again: not on and off with each that comes and goes

inline RoomStep StepOf(uint64_t native) {
  switch (native) {
    // A line through the world needs one while it runs, and leaves one with what it struck. Its answer (0xAEF704E212175383) is not
    // here: a line that was begun is always asked for, or its place among the game's tests stays taken.
    case 0x5CE1AA79C886F927ull: return RoomStep::Single;
    default: return RoomStep::Always;
  }
}

class ReferenceRoom {
 public:
  // With so many left now. Whether that shut or opened a step.
  bool Look(uint32_t left) {
    const size_t before = shut_;
    while (shut_ < std::size(kLeftAt) && left <= kLeftAt[shut_]) ++shut_;
    while (shut_ > 0 && left > kLeftAt[shut_ - 1] + kOpensAbove) --shut_;
    return shut_ != before;
  }
  bool Allows(RoomStep step) const { return static_cast<size_t>(step) >= shut_; }
  size_t shut() const { return shut_; }

 private:
  size_t shut_ = 0;   // steps
};

}  // namespace gta6d
