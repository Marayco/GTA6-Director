#pragma once

// What the game is told of a film vehicle's radio.
//
// It is on or off as the film has it at this moment. The game puts one on by itself for whoever sits in a vehicle, so while
// the film has it off the game is asked, and told again. One the person drives is theirs, and one that is given back is not
// left with the film's music.

namespace gta6d {

class RadioTold {
 public:
  static constexpr int kAskEvery = 15;   // frames, while the film has it off

  // Each: 1 and 0 to tell the game, -1 for nothing to tell.
  // The film has the vehicle; `has`, what the game says of it, null when it was not asked. The first word is told whatever it
  // is: one of the game's own may have come with its radio on.
  int Film(bool wanted, const bool* has) {
    const bool tell = !known_ || wanted != on_ || (!wanted && has && *has);
    known_ = true;
    on_ = wanted;
    return tell ? (wanted ? 1 : 0) : -1;
  }
  void Person() { known_ = on_ = false; }
  // The film has it no more, and it stays in the game, or it is a wreck.
  int Away() {
    const bool was = on_;
    on_ = false;
    return was ? 0 : -1;
  }
  // One that stays in the game would go on with the film's music.
  bool on() const { return on_; }

 private:
  bool known_ = false, on_ = false;
};

}  // namespace gta6d
