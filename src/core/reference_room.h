#pragma once

// The game keeps the references scripts have of its people, vehicles and things in a store of 1850 (plugin/pools.h), and with none left
// it ends itself, whoever asks for one. Some of its natives need one for each call or for what they answer. The plugin leaves those
// uncalled while few are left, and goes on as it does when the game has no answer.

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <tuple>
#include <utility>

namespace gta6d {

// What is no longer asked as less is left, the first of them first.
enum class RoomStep : size_t { Many, Single, Held, Always };
// ... each while no more than so many are left, by RoomStep.
inline constexpr uint32_t kLeftAt[] = {300, 100, 30};
static_assert(std::size(kLeftAt) == static_cast<size_t>(RoomStep::Always));
inline constexpr uint32_t kOpensAbove = 50;   // more than that again before it is asked again: not on and off with each that comes and goes

inline RoomStep StepOf(uint64_t native) {
  switch (native) {
    // One for each on a list of who or what is near somebody, and one for each cloud of smoke that stays. pools.h leaves as many.
    case 0x8173B594DC070A03ull:
    case 0x05DEF27D30079634ull:
    case 0x98DF1D7AC33CD18Cull: return RoomStep::Many;
    // A line through the world needs one while it runs, and leaves one with what it struck. Its answer (0xAEF704E212175383) is not
    // here: a line that was begun is always asked for, or its place among the game's tests stays taken.
    case 0x5CE1AA79C886F927ull:
    // One of what they answer: the object of a weapon, whom the person aims at, what was thrown.
    case 0x650F4A03C4C6F56Cull:
    case 0xF47CF152597E83EEull:
    case 0x9EFA59526A876795ull: return RoomStep::Single;
    // The same: who sits there, whose vehicle, the last one, the weapon a shot goes off from. The game has one of nearly all of them already,
    // and without an answer somebody would stand beside their car: these are left to the very last, and LastAnswers has what they said.
    case 0x8F49AC9944BF22DDull:
    case 0xE5D157829F6B52FEull:
    case 0xF4F4E615D069188Dull:
    case 0xEAAB194FB3A80D82ull: return RoomStep::Held;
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

// What natives answered about somebody while few were left, for when they are no longer called.
class LastAnswers {
 public:
  using Key = std::tuple<uint64_t, uint64_t, uint64_t, int>;   // the native, whom or what it was asked about, and a seat
  using Reference = std::pair<uint64_t, uint64_t>;
  static constexpr size_t kMost = 4096;

  // `few`: they may soon be needed. With enough left nothing is kept.
  void Tell(const Key& asked, const Reference& answer, bool few) {
    if (!few || kept_.size() >= kMost) kept_.clear();
    if (few) kept_[asked] = answer;
  }
  // None where it was not asked.
  Reference Of(const Key& asked) const {
    const auto it = kept_.find(asked);
    return it == kept_.end() ? Reference{} : it->second;
  }

 private:
  std::map<Key, Reference> kept_;
};

}  // namespace gta6d
