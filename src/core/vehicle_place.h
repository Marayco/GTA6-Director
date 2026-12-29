#pragma once

// A place on a film's vehicle in the vehicle's own axes (core/film.h VehiclePlace): where somebody sat in a recording. The
// game counts some places on a vehicle as seats that it may not put anybody on, such as the ones in the bed of a pickup;
// they are fastened to the vehicle there instead, and go where it goes.

#include <array>
#include <string>
#include <utility>
#include <vector>

#include "core/film.h"
#include "core/recording.h"
#include "core/vehicle_kinds.h"
#include "core/walk_plan.h"

namespace gta6d {

// The axes are taken from a point so far over the ground under the vehicle's origin, metres, about as high as the game has
// that origin: a vehicle on a slope is turned about it, and not about the ground.
inline constexpr float kOriginOverGround = 0.6f;

// Where somebody with their feet at `feet` who faces `heading` (radians) is on a vehicle: `ground` the ground under its
// origin, as the keys of a drive have it, and `turn` its nose up, its lean and its heading (radians).
VehiclePlace PlaceOnVehicle(const float ground[3], const float turn[3], const WalkPoint& feet, float heading);
// Where in the film's axes a place in a vehicle's own is: what core/seat_watch.h WithinVehicle does, the other way round.
std::array<float, 3> OutOfVehicle(const float vehicle[3], const float turn[3], const std::array<float, 3>& within);

// Somebody and the vehicle at one moment. `speed`: the vehicle's along the way it points, metres a second, below 0 backwards.
struct VehicleLook {
  VehiclePlace at;
  float speed = 0;
};
// Where they are on it, out of many looks: the middle one of each, and along as while it stands. The game may take somebody
// along a part of one of its frames late, and then they are further back the faster it goes: 2.15 m behind the middle of a
// Schafter as it stood, 3.4 m at 35 m/s. `late`: gets by how many seconds, 0 to kMostLate. False without a look.
inline constexpr float kMostLate = 0.08f;
bool PlaceAtAStand(const std::vector<VehicleLook>& looks, VehiclePlace* out, float* late = nullptr);

// Whether a place is on a vehicle or in it, seen from above, with `room` metres beside it to spare; `size` as VehicleSizeOf has it.
bool IsOnVehicle(const VehiclePlace& place, VehicleSize size, float room = 0);

// Where somebody sat on `seat` (core/ride.h) of the film's `vehicle`, as far as the film tells. It is kept with the vehicle
// since 0.3.0 (Item::seat_places). A film from before has it where a recorded walk ends as somebody gets onto that seat or
// begins as they leave it, on this vehicle or on another of its kind. And a few places are known. False when nothing tells.
bool SeatPlaceOf(const Shot& shot, const Item& vehicle, int seat, int fps, VehiclePlace* out);

// Writes the places of the seats somebody had in a recording, the driver's left out, into the film's vehicles, in the step
// under way. `cars` and `others`: which item of the document each vehicle of the recording is, by its key (OtherSample::car).
void KeepSeatPlaces(Document* doc, const Recording& recording, const std::vector<std::pair<int, int>>& cars,
                    const std::vector<std::pair<int, int>>& others, const std::string& label, const char* gesture);

}  // namespace gta6d
