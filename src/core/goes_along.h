#pragma once

// Who goes along with one of the film's vehicles without a seat in it: in its boot, on its bed, on its step. The film has only
// their way over the ground, as of anybody on foot. That way is the vehicle's, read a part of a tick late (core/vehicle_place.h
// PlaceAtAStand): played as it is, somebody lying in the boot of a car slides out behind it as it drives, a metre and a half at
// 38 m/s, and one the game walks runs after it. So they are fastened to the vehicle where they are on it as it stands. It is
// told from the walks and the drives, so films made before go by it too.

#include <cstdint>
#include <vector>

#include "core/drive_plan.h"
#include "core/film.h"
#include "core/vehicle_place.h"
#include "core/walk_plan.h"

namespace gta6d {

struct ActorPlan;

// Nobody on foot stays in one place on something this fast without being on it, metres a second; and they have to be there for
// so long, seconds, while it is that fast.
inline constexpr float kFasterThanAlong = 3.0f;
inline constexpr double kAlongAtLeast = 2.0;
// How far off that place they may seem, metres and radians. Along the vehicle it is more the faster it goes, for they are not
// late by the same time in every tick.
inline constexpr float kSamePlaceOn = 0.25f;
inline constexpr float kSameTurnOn = 0.35f;
inline constexpr float kLateVaries = 0.015f;   // seconds
// They are over the vehicle, or no further beside it than this: a step, a ladder. Who runs beside a car is further off.
inline constexpr float kOnItWithin = 0.25f;

// A stretch of one of their walks, in frames of the film, also while the vehicle stands before it drives or in between.
struct AlongWith {
  struct Key {
    double frame = 0;
    VehiclePlace at;
  };
  int vehicle = 0;   // the item
  double from = 0, until = 0;
  VehiclePlace at;
  // Where the film has them on it as it begins and ends: `at` is a little off that when they have just come there, or turn to
  // go. As `at` along it where it goes too fast for that to tell anything.
  VehiclePlace begins, ends;
  // Non-empty when the actor walks, crouches, or turns inside a moving vehicle (e.g. bus cabin):
  // smoothly sampled local vehicle-relative poses instead of a single fixed spot.
  std::vector<Key> keys;
};
// The stretches in which the actor goes along with a vehicle of the shot, in the order of their frames and apart. `blocks`: their
// walks' (core/performance_carry.h BlocksByPlan); `tracks`: the vehicles' as they are played. None while they have a seat.
std::vector<AlongWith> GoesAlongWith(const Shot& shot, const Item& actor, const std::vector<WalkBlock>& blocks, const DriveTracks& tracks, int fps);
// What an actor's stretches are told from besides the tracks, as one number: a plan is made anew at every edit of the film,
// and they are looked for again only when this is another. `plan`: the actor's own (core/performance_carry.h).
uint64_t AlongMadeOf(const Item& actor, const ActorPlan& plan);
// The one at `frame`; null when they go by themselves.
const AlongWith* AlongAt(const std::vector<AlongWith>& stretches, double frame);
// Where on the vehicle they are at a frame of a stretch: at its place, but for its first and its last moment, in which they go
// over from where the film has them and back to that. Nobody is put round in one tick as they are fastened or let go of.
inline constexpr double kGoesOverIn = 0.3;   // seconds
VehiclePlace PlaceAlong(const AlongWith& with, double frame, int fps);

}  // namespace gta6d
