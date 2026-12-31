#pragma once

// The clock of the game's own scenes. While one runs, everything in it (vehicles, people, props, the camera) moves by a clock that
// goes in steps of 256 samples at 48 kHz, 5.333 ms, so the sound's; a recording has the time its frame timer said. Each row is so up
// to some ms early or late, and all rows of one tick by the same. A bus that went evenly at 20 m/s is recorded at 12 and at 27, and
// played back so it shakes against everything that is not told by the same row (measured in a tester's heist 2026-12-30: the ways
// of all vehicles fall on whole steps to a hundredth of a step, in play on the street on none).
//
// Here the ticks get the time the scene gave them: found by the vehicles, which are fast enough to tell, and given to every row of the
// recording. In play nothing is changed. Pure logic.

#include <array>
#include <cstddef>
#include <vector>

namespace gta6d {

struct Shot;

inline constexpr double kSceneStep = 256.0 / 48000.0;   // seconds

// The way of something that is seen in every tick: seconds and places, and the rows it cuts to.
struct ClockWay {
  std::vector<double> seconds;
  std::vector<std::array<double, 3>> places;
  std::vector<size_t> cuts;   // in order: the rows at which it is elsewhere all at once
};
// A tick of a recording: the second it was stamped with, and by how much later (below 0: sooner) it was in the scene.
struct ClockTick {
  double stamped = 0, moves = 0;
  double is() const { return stamped + moves; }
  bool operator==(const ClockTick& other) const { return stamped == other.stamped && moves == other.moves; }
};
// Those ticks that are moved, each stretch of them with the ticks before and after it, which are not. In order, and `is()` too.
// `ticks`: all there are, in order.
std::vector<ClockTick> SceneClockOf(const std::vector<double>& ticks, const std::vector<ClockWay>& ways);

// When something stamped so was, and the other way round: what stamp shows the scene as it is at a second. The same for a time
// outside of the stretches.
double WhenItWas(const std::vector<ClockTick>& clock, double stamped);
double StampedThen(const std::vector<ClockTick>& clock, double is);
// Whether a second of the film is in one of the stretches: in a scene of the game.
bool InAScene(const std::vector<ClockTick>& clock, double is);

// By how much all of these seconds are later than the ticks they belong to: a take that begins at a whole frame of the film counts from
// there, up to 8 ms beside its first tick. 0 when they are none of these ticks.
double LaterThanTheTicks(const std::vector<double>& ticks, const std::vector<double>& seconds);

// The film is cut to these seconds of its scene: the clock counts from the first.
void ShiftTheScenesClock(std::vector<ClockTick>* clock, double first, double end);

// The whole of a shot as it is recorded: the rows of its vehicles, people, props and of the player's view get the time the scene gave
// them, and Shot::scene_clock what the bodies' own tracks (core/body_play.h) go by. True when anything moved. Done once for each
// recording: a shot with a clock is left as it is.
bool MendTheScenesClock(Shot* shot, int fps);

}  // namespace gta6d
