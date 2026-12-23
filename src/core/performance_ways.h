#pragma once

// Where a clip of the game carries the body over the ground: someone who storms off is three metres away at its end. The
// game's own list has 7,165 clips (core/game_performances.h); the way of each that goes anywhere was measured in the game
// (`anim ways`, plugin/clip_ways.h) and is in data/performance_ways.txt, a line "<dictionary>|<clip>|<way>" each. So the
// film knows where an actor is after a clip without having played it.

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gta6d {

// The body at a moment of a clip, from the place the clip is told at: metres to its right and ahead, and radians turned to
// its left. The same for a tall body and a short one: the game places them alike.
struct WaySpot {
  float phase = 0;
  float across = 0, along = 0, turned = 0;
  // How far the floor the clip was made on is over where it began: a clip out of the story may go up a stage's steps. The film
  // takes it off, for the feet to stay on the ground they are on.
  float up = 0;
};
// From phase 0 to 1, the phases rising. Empty: it goes nowhere. Most begin where they are told, all 0; one made for a place
// (a chair, a car's door) may begin beside it (0.9 m, "sit lean, hard exit").
using PerformanceWay = std::vector<WaySpot>;

WaySpot SpotAt(const PerformanceWay& way, double phase);
// How far a clip has carried the body when it is `into` it, 1 being its whole length, from the place it was told at: one
// that loops goes its way again from where that took it.
WaySpot GoneBy(const PerformanceWay& way, double into);
// How far the place a clip is told at moves on from one round of it to the next, for the body to go on where it was.
WaySpot RoundOf(const PerformanceWay& way);
// `by`, reckoned from where `first` leaves the body; and the way back from a spot.
WaySpot Then(const WaySpot& first, const WaySpot& by);
WaySpot Back(const WaySpot& spot);
// The same way with the spots left out that lie on the line between their neighbours, to within `metres` and `radians`.
// Empty when no spot is that far from the place it was told at.
PerformanceWay ThinnedWay(const PerformanceWay& way, float metres, float radians);

// "250:0,-310,-45;1000:...": the phase in thousandths, millimetres and tenths of a degree; and the millimetres
// up where the clip's floor rises. A start of all 0 is left out.
std::string FormatWay(const PerformanceWay& way);
bool ParseWay(std::string_view text, PerformanceWay* way);

// Moves a place of the director's space and a heading (radians) by a spot.
void CarryBy(const WaySpot& spot, float place[3], float* heading);

class PerformanceWays {
 public:
  // Lines that are empty, begin with '#' or cannot be read are left out.
  void Parse(std::string_view text);
  // The way of a clip; empty for one that goes nowhere.
  const PerformanceWay& Of(const std::string& dict, const std::string& clip) const;
  size_t size() const { return ways_.size(); }

 private:
  std::unordered_map<std::string, PerformanceWay> ways_;
};

}  // namespace gta6d
