#pragma once

// Which of the vehicles around it one of a recording ran into, or was run into by, read from how both went.
//
// The film has room for so many of the traffic, those first that were near for long. One the person drove into and left behind was
// near for a moment: it was left out, and the film stopped the person's vehicle at nothing, or had it push one of the city's that
// happened to stand there, as if that weighed nothing. So it comes before the others (core/recorded_scene.h KeptOthers).
// Nothing here knows the game.

#include <vector>

#include "core/walk_plan.h"

namespace gta6d {

// So much of its speed one loses or gains by it, metres a second, and within how long. The hardest braking is just below.
inline constexpr float kKnocked = 3.0f;
inline constexpr double kKnockTakes = 0.3;   // seconds
// The other's own speed changes too, by more than this within half a second: one that is only passed at that moment is none.
inline constexpr float kShoved = 1.0f;
inline constexpr double kShovedWithin = 0.5;
// Their middles are no farther from each other than both half lengths and this, metres.
inline constexpr float kTouching = 1.0f;

// Its speed over the ground at that second, metres a second, by where it was just before and after; below 0 when it was not seen then.
float SpeedThen(const std::vector<BodySample>& way, double seconds);

// When it was knocked: from when to when its speed changed so much.
struct Knock {
  double from = 0, until = 0;
};
std::vector<Knock> KnocksOf(const std::vector<BodySample>& way);

// The second at which `other` was hit at one of the `knocks` of `way`; below 0: at none. `reach`: how far their middles are from each
// other at most. Both on one clock, in the order of time.
double HitAt(const std::vector<BodySample>& way, const std::vector<Knock>& knocks, const std::vector<BodySample>& other, float reach);

// The same while it is recorded, for who is to be followed then: whether the vehicle the person is in was knocked a moment ago.
class KnockWatch {
 public:
  static constexpr double kLatelyIs = 0.5;    // seconds
  static constexpr float kWithin = 10.0f;     // metres from the person: whichever vehicle is so near then may be the other one

  void Add(double seconds, const float place[3]);
  void Clear() { *this = KnockWatch{}; }      // they are in none, or in another
  bool Lately(double seconds) const { return knocked_ >= 0 && seconds - knocked_ <= kLatelyIs; }

 private:
  std::vector<BodySample> way_;   // the last half second
  double knocked_ = -1;
};

}  // namespace gta6d
