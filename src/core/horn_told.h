#pragma once

// A vehicle's horn, as the recorder hears it and as the game is told of a film vehicle's.
//
// No native says whether a horn sounds. The game's own question for it is asked (plugin/game.h HornOn), whoever sounds it: the
// person, a driver of the street, one who lies dead on the wheel. A film vehicle has it held down by a native for so many
// milliseconds, and stopped by another: while the film runs and has it on, and never while it stands. It ends by itself after
// kHeldMs, so that one nobody ends any more is quiet soon; a longer one is told again. The game is asked now and then: it
// refuses one while a siren wails, and may stop it. A horn does not outlast the drive it was recorded on, as a siren does.

namespace gta6d {

// Not heard in the game yet, neither read nor sounded. Off: nothing is asked, recorded or told, and a film that has horns is quiet.
inline constexpr bool kHorns = false;

class HornTold {
 public:
  static constexpr int kAskEvery = 30;     // frames since it was told or asked last: the game takes some to begin
  static constexpr int kHeldMs = 60000;

  // Each tick the film has the vehicle: whether the game is to be asked this time.
  bool Asks() { return on_ && ++since_ >= kAskEvery; }
  // Each: 1 and 0 to tell the game, -1 for nothing to tell.
  // `wanted`: the film runs and has it on now; `has`, what the game says of it, null when it was not asked.
  int Film(bool wanted, const bool* has) {
    const bool tell = wanted != on_ || (wanted && has && !*has);
    if (tell || has) since_ = 0;
    on_ = wanted;
    return tell ? (wanted ? 1 : 0) : -1;
  }
  // The film has it no more: the person drives it, it stays in the game, or it is a wreck.
  int Away() { return Film(false, nullptr); }
  bool on() const { return on_; }

 private:
  bool on_ = false;
  int since_ = 0;
};

}  // namespace gta6d
