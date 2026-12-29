#pragma once

// What the game is told of a film vehicle's siren.
//
// The game has three switches for one: the siren itself, its lights and its wail; whether it is heard with nobody at the
// wheel; and a mute that leaves the lights on. The film's vehicle has its siren as the film has it at this moment, heard
// while the film runs and only seen while it stands: a paused film would wail for as long as somebody works on it. The
// police at the wheel switch it off by themselves now and then, so the game is asked how it is. One the person drives is
// theirs. And nothing of it is left on a vehicle that stays in the game: it would wail out of sight, for good.

namespace gta6d {

// Whether a film vehicle's siren and radio go on at all, whatever the film has them at: not of one that is hidden or not in the
// scene yet, nor of one that burnt out in the game's own way, without the film having it blow up.
constexpr bool MaySound(bool hidden, bool in_the_scene, bool burnt_out) { return !hidden && in_the_scene && !burnt_out; }

// 1 and 0 to tell the game, -1 for nothing to tell.
struct SirenTell {
  int siren = -1;
  int alone = -1;   // heard with nobody at the wheel
  int muted = -1;
  bool any() const { return siren >= 0 || alone >= 0 || muted >= 0; }
};

class SirenTold {
 public:
  static constexpr int kAskEvery = 45;   // frames

  // Nobody knows how it is: one of the game's own that came into the film, one the person had, one the game repaired.
  // A vehicle just made has it off.
  void Unknown() { known_ = false; }
  // The film has the vehicle: `stands` while it does not run; `has`, what the game says of it, null when it was not asked.
  SirenTell Film(bool wanted, bool stands, const bool* has) {
    SirenTell tell;
    const bool mute = wanted && stands;
    // Muted before it goes on, and heard again only once it is off.
    if (!known_ || mute != muted_) tell.muted = mute ? 1 : 0;
    if (!known_ || wanted != on_ || (has && *has != wanted)) tell.siren = tell.alone = wanted ? 1 : 0;
    known_ = true;
    on_ = wanted;
    muted_ = mute;
    touched_ = touched_ || tell.any();
    return tell;
  }
  // The person has it: their siren is as it is, with nothing of the film's on it.
  SirenTell Person() {
    SirenTell tell;
    if (touched_ && muted_) tell.muted = 0;
    if (touched_ && on_) tell.alone = 0;
    known_ = on_ = muted_ = touched_ = false;
    return tell;
  }
  // The film has it no more, and it stays in the game, or it is a wreck.
  SirenTell Away() {
    SirenTell tell;
    if (touched_) tell.siren = tell.alone = tell.muted = 0;
    known_ = known_ || touched_;
    on_ = muted_ = touched_ = false;
    return tell;
  }

  // One that stays in the game would keep something of the film's.
  bool touched() const { return touched_; }

 private:
  bool known_ = true;
  bool on_ = false, muted_ = false;
  bool touched_ = false;   // the game was told something that is to be taken back
};

}  // namespace gta6d
