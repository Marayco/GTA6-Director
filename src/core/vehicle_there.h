#pragma once

// When the game had a vehicle that somebody who goes with the person was in. Such a vehicle is in the film as an item of its own and
// not as one that passes by (core/recording.h), so it stood there from the first frame to the last: a car a mission made at 953 s
// stood in the one before it from the start, and that one stayed where it was left after the game had taken it away. The stretches
// without it are its Item::away.

#include <vector>

#include "core/film.h"
#include "core/walk_plan.h"
#include "core/wipes.h"

namespace gta6d {

// What the recorder knows of it beside its samples, on their clock.
struct VehicleThere {
  double seen = -1;    // since when it was within reach; below 0: not known
  bool came = false;   // it came into being then (core/street_watch.h Since)
  double gone = -1;    // since when the game had it no more, up to the recording's end; below 0: it had it until then
};
// The same on a clock that begins at `first`.
VehicleThere Since(VehicleThere there, double first);

// Seen from the first moments on, it was there before the recording.
inline constexpr double kThereFromTheStart = 1.0;   // seconds
// Gone for less than this before the end is no reason to take it out.
inline constexpr double kGoneForAtLeast = 1.0;      // seconds
// It went this fast in the first moments it was seen: on its way, it had not stood there before.
inline constexpr float kOnItsWay = 3.0f;            // metres a second
inline constexpr double kOnItsWayFor = 0.5;         // seconds

// The frames in which a vehicle that `there` and its `samples` tell of was not in the game: both, and the wipes, by the seconds from the
// start of a recording that lasted for `seconds`. What is not known is no reason to take it out: then it is there, or, first seen after
// the scene was cleared for another try, from that try on.
std::vector<Away> WhenItWasNot(const VehicleThere& there, const std::vector<BodySample>& samples, const std::vector<Wipe>& wipes, double seconds,
                               int fps);
// The person's own `ride` in it, up to the frame they are seen somewhere else in: a tick or a loading time after the game took it away.
// They are always in the scene, so until then it is too. Not seen any more after it, they are gone with it as anybody is.
void ThereWithThePerson(std::vector<Away>* vehicle, const Ride& ride);

// A film of before 0.3.0 says nothing of it. There such vehicles of one kind with the very same parts, in one recording and never two of
// them on a drive at one time, are one that the game made again: each is there from where its drive begins, the first from the start, to
// where the next one's does. Not to the end of its own: in some of these films that is where the person got out of it.
void MendTwins(Shot* shot, int fps);

// The game has some vehicles twice while it changes how damaged they are: a bus of a mission as bus2_frag and as bus2_dmg went the same
// way for 25 s, one in the other, and the recorder kept both. Played back they are two solid buses in one place that push each other
// about, with the driver on the one and the passengers on the other. For as long as two of one make go as one, the one that only passes
// by (or the later one) is not in the scene, and who rides in it rides in the other. True when there were any.
bool MendDoubles(Shot* shot, int fps);

}  // namespace gta6d
