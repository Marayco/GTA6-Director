#pragma once

// Whose hands a recording looks at next (plugin/body_capture.cpp). A look goes through all the game's objects, so there is one
// at a time and everybody has to wait: with twelve people for a second, with more for longer, and who takes a phone out
// meanwhile has it too late in the film, or never. Nobody takes or puts away anything without moving a hand, though, and how
// the hands are held is known of everybody in each tick. Where many move theirs at the same time they still wait for each other:
// only a look that served everybody at once would end that. Nothing here touches the game.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/body_channels.h"

namespace gta6d {

// The bones that tell it: both hands, the forearms they hang on, and the fingers and all else of a hand. The upper arms do not:
// they swing with every step. `hands`: a bit each, as HandsOf gives them; `palms`: the hands themselves, below 0 for none.
std::vector<int> BonesOfTheHands(const int16_t* parents, const uint8_t* hands, size_t count, const int palms[2]);
// How those are turned on what they hang on, one after the other; not a number where nothing moves one.
using HandTurns = std::vector<std::array<float, 4>>;
HandTurns TurnsOf(const RawBone* bones, size_t count, const std::vector<int>& of);
// How far they have turned since, in degrees, the most of any; 0 where that cannot be said.
float DegreesMoved(const HandTurns& then, const HandTurns& now);

// Somebody who is followed.
struct HandsDue {
  double looked = -1;   // the second their hands were last looked at; below 0: never
  float moved = 0;      // DegreesMoved since
  bool walks = false;   // on their feet and on their way
  bool falls = false;   // limp or dying: they let go, and their pose does not say it
  float away = 0;       // metres from the person's character
  bool takes = false;   // a thing of the scene is fastened to them, or was a moment ago, that was not at the last look
};
inline constexpr float kHandsMoved = 10.0f, kWalkingHandsMoved = 30.0f;   // degrees: less is no sign, for the arms of who walks swing
inline constexpr float kNearHands = 6.0f;                                 // metres: these wait half as long
// Which of them is next, -1 for nobody. Who `takes` something comes first, the longest waiting of several, for the thing itself is gone
// from where it lay by then; whoever was never looked at after that; then by turns, in the order of `turn`, those
// whose hands moved, the most before the others, and whoever waited longest.
int WhoseHandsNext(const std::vector<HandsDue>& all, double now, uint64_t turn);

}  // namespace gta6d
