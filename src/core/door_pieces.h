#pragma once

// The leaves of doors that something drives through (core/world_doors.h DoorBreaks). The game's own door goes with the front it is part
// of, or stays on its joint: so the film has a leaf of its own fly in with what hit it, fall flat, slide and lie there. Where it is
// says the film's time alone: played, exported and rewound it is the same. Nothing here touches the game.

#include <vector>

#include "core/film.h"
#include "core/scene_props.h"
#include "core/vehicle_kinds.h"
#include "core/world_doors.h"

namespace gta6d {

inline constexpr double kLeafReady = 10.0;   // seconds before its door breaks it is asked for
inline constexpr double kLeafLies = 60.0;    // ... and after, until it goes

struct DoorLeafNow {
  bool wanted = false;      // the film has it now, also while its door is whole
  bool flies = false;       // its door is broken: it is seen
  float position[3] = {};   // its lowest point, as a prop's (core/scene_props.h); far below the ground while it is not seen
  float heading = 0;        // degrees
  float tilt[2] = {};
};

// Where a vehicle that drove through a door is, tick by tick from when the door broke, so leaves and shards fly clear of its hull.
struct HitVehicle {
  struct Sample {
    float position[3] = {};   // middle on the ground, director space
    float heading = 0;        // radians (VehicleFootprint)
  };
  VehicleSize size;           // metres: length and width
  float height = 3.2f;        // metres above its ground
  double from = 0;            // scene frame of samples[0]
  double rate = 60.0;         // samples a second
  std::vector<Sample> samples;
  bool empty() const { return samples.empty() || !(size.length > 0 && size.width > 0 && rate > 0); }
};
// Samples `vehicle`'s recorded drives from `from` for `seconds` at `rate` Hz. Empty if none.
HitVehicle SampleHitVehicle(const Shot& shot, int vehicle, double from, int fps, double seconds = 3.0, double rate = 60.0);

// A deterministic precomputed trajectory for one flying door leaf or front piece, keeping every corner clear of the hitting vehicle.
struct PiecePath {
  struct Pose {
    float position[3] = {};
    float heading = 0;
    float tilt[2] = {};
  };
  float at[3] = {};
  float heading = 0;
  double delay = 0;
  double rate = 120.0;
  std::vector<Pose> poses;   // poses[0] at seconds == delay, poses.back() at rest on the ground
  DoorLeafNow At(double seconds) const;
};

// The leaf of a door whose joint is at `at` and that faces `heading` (degrees, shut), `seconds` after it broke; `which` it is of those
// that break together, for no two fly alike.
DoorLeafNow DoorLeafAt(const DoorBreak& door, const float at[3], float heading, int which, double seconds);
// Deterministic vehicle-aware path for one broken door leaf (uses `box` and `hit` when given to guarantee zero hull clipping).
PiecePath BuildDoorLeafPath(const DoorBreak& door, const float at[3], float heading, const PropBox& box, int which,
                            const HitVehicle* hit, int fps);

// The front round doors that are broken in: pieces of its glass and frame burst from it with what hit it, tumble, come down and lie.
inline constexpr int kFrontPieces = 36;
struct Front {
  double frame = 0;         // the first of its doors breaks
  float middle[3] = {};     // on the ground, between its doors
  float along[2] = {1, 0};  // x and z, the way it runs
  float half = 0;           // metres from the middle to either end
  float push[3] = {};
  int vehicle = 0;          // Item::id of the vehicle that broke the front; 0 when none
};
struct FrontDoor {
  double frame = 0;
  float at[3] = {};
  float heading = 0;
  float push[3] = {};
  int vehicle = 0;
};
// Doors within a second and eight metres of each other, hit hard enough to break what is round them, are one front.
std::vector<Front> FrontsOf(const std::vector<FrontDoor>& doors, int fps);
// Where piece `which` is `seconds` after its front broke; the farther from the middle, the later it goes.
DoorLeafNow FrontPieceAt(const Front& front, int which, double seconds);
// Deterministic vehicle-aware path for one piece of a broken front (uses `box` and `hit` when given to guarantee zero hull clipping).
PiecePath BuildFrontPiecePath(const Front& front, const PropBox& box, int which, const HitVehicle* hit, int fps);

}  // namespace gta6d
