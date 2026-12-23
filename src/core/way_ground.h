#pragma once

// The ground under the ways performances take the film's actors over (core/performance_carry.h). The game places the body of
// such a clip by the clip alone, at the height it was told at: on a slope or over a kerb it would float or sink. So the ground
// is read along the way beforehand, once, in short steps from the place the actor stands on, each looked for near the height
// of the last (someone led down a slope is not lost, and a roof or a table over the way is not taken for the ground). Played,
// sought or exported, a frame then has the body at the same height.

#include <cstdint>
#include <functional>
#include <list>
#include <mutex>
#include <vector>

#include "core/performance_carry.h"

namespace gta6d {

// An actor whose place is this far over or under what one could stand on there (or over nothing) is not on the ground: a clip
// then keeps the height it begins at, wherever it goes.
inline constexpr float kOffTheGround = 0.06f;
inline constexpr float kWayGroundStep = 0.1f;    // metres along the ground from one look to the next, at the most

class WayGrounds {
 public:
  // The height of the ground under the body `into` the carry's performance. False while it is not read yet (it is asked for by
  // that), and for an actor who is not on the ground as it begins.
  bool At(const Carried& carry, double into, float* height);
  // On the thread that may ask the game: reads on for what was asked, `casts` looks at the most. `ground` finds what one could
  // stand on near a place, up and down; false for nothing there. Returns how many it made.
  int Read(int casts, const std::function<bool(const float place[3], float* height)>& ground);
  // Another number each time more is known: what was worked out with At is worked out again.
  uint64_t serial() const;

 private:
  struct Profile {
    Carried carry;
    double wanted = 0;            // read up to here (into the performance)
    std::vector<double> into;     // how far from carry.into it was looked for, rising, and what was found
    std::vector<float> heights;
    float seen[2] = {};           // the last look's place, along the ground
    bool off = false;             // the actor is not on the ground there
    int waits = 0;                // rounds to leave it alone: nothing was found there (not streamed in yet)
    int misses = 0;               // looks for that place so far
  };
  Profile* Find(const Carried& carry);

  mutable std::mutex mutex_;
  std::list<Profile> profiles_;   // the last used first
  uint64_t serial_ = 0;
};

}  // namespace gta6d
