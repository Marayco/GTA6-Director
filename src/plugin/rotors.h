#pragma once

// A helicopter's rotors. The game gives them no speed of their own: in each tick a rotor turns at its full speed times its
// engine's (the engine's speed at +0x34 of its data over the most it runs at, +0x70; build 1.0.2.1, 0x05057030 and
// 0x050563D0). Its blades are bent up by the lift, 0.05 radians a second at most, as far as a limit that is widest with the
// rotor standing and closes with its speed (0x050572F0). So one that is carried through the air with its engine at rest or
// idling holds its blades far up. Two natives set the engine's speed for a helicopter or a blimp, and do nothing to
// anything else: 0xEF04CB3267A60B06 (vehicle) to the full, 0xA8495F4E84092CC4 (vehicle, 0 to 1) to a share of it, both
// through 0x05A52A20, which writes that same engine speed.

#include "plugin/natives.h"

namespace gta6d::rotors {

struct State {
  bool engine = false;   // it runs
  bool held = false;     // the game leaves the rotors as they are (+0x10 of their data, bit 0)
  int count = 0;         // rotors
  float speed = 0;       // the engine's: 0 to 1
  float turning = 0;     // the first rotor's, and the speed the game takes for its full one
  float full = 0;
  float bent = 0;        // how far its blades are up, and the most they may be at that speed, radians (-1 unread)
  float bent_most = -1;
};

// On the script thread: what the game has now. False for one without rotors, one that is neither a helicopter nor a
// blimp, and when it cannot be read.
bool Read(const natives::Entity& vehicle, State* state);
// On the script thread: the rotors at `speed`, 0 to 1, until the engine's own tick changes it: to be told in each.
bool Turn(const natives::Entity& vehicle, float speed);

}  // namespace gta6d::rotors
