#pragma once
#include "core/rotor_track.h"
#include "core/wheel_sample.h"

// A film vehicle's drive, as the film keeps it. How long it
// lasts, where the vehicle is along it and how it leans: core/drive_plan.h.

#include <string>
#include <vector>

#include "core/door_track.h"
#include "core/vehicle_damage.h"
#include "core/walk.h"

namespace gta6d {

// How round a new drive's corners are (Drive::curve): rounder than a walk's, as a vehicle cannot turn
// on the spot. Flights use an even rounder curve by default for smooth sweeping 3D arcs.
inline constexpr float kDriveCurve = 0.6f;
inline constexpr float kFlightCurve = 0.90f;

// A path a vehicle goes from the frame `start`: it sets off from where it stands then (its mark, or
// where the drive before left it), along the way it faces, so the first point of the path is never
// stored, and goes through `points` in order. The points are absolute, as Item::position is: on the
// ground and on the water the floor under the point (the vehicle's own rest above it is added when it
// is placed), in the air the height it flies at. Its length on the timeline follows from the path and
// the speed.
struct Drive {
  int start = 0;
  std::vector<WalkPoint> points;
  // How round its corners are: 0 straight through each point, 1 as round as the legs allow
  // (core/walk_plan.h RoundedPath).
  float curve = kDriveCurve;
  // How fast it goes once under way, in metres a second; 0 for its kind's own speed. Kept inside its
  // kind's range when it is used (core/drive_plan.h DriveSpeed).
  float speed = 0;
  // Whether it is already at speed when the drive begins, and still at speed when it ends: a jet's
  // drive starts and ends in flight.
  bool rolling_start = false;
  bool rolling_end = false;
  // Drawn with a director up to 0.2.9 for one of the police's or the army's helicopters, jets and boats, which it took for
  // cars (core/vehicle_kinds.h ListedAmongCars): a drive along the ground, at a car's speeds. It stays what it was drawn as,
  // and is held to it as a car's is; for a boat the water is the ground where there is some (DriveTiming::on_water).
  bool as_a_car = false;
  // A drive recorded by hand (not built yet; the place is kept as a walk's take is, core/walk.h): the
  // way the vehicle went, at the pace it went it, played from where it stands when it begins. When it
  // has keys, the drive is the take: points, curve, speed and the rolling ends are not used.
  std::string name;
  std::vector<BodyKey> take;
  // Alternating start/end times in seconds on this drive's own clock.
  std::vector<float> burnouts;
  // The same of when its engine was off. Off from the first second it was off before the drive too, off to the last it
  // stays off after it. Empty: it runs, as in every film made before this was recorded.
  std::vector<float> engine_off;
  // Alternating start/end times (seconds on this drive's clock) when its siren or radio was on.
  std::vector<float> siren_on;
  std::vector<float> radio_on;
  std::vector<float> horn_on;   // ... or its horn sounded (core/horn_told.h)
  std::vector<WheelSample> wheels;
  // A take's: how its doors, bonnet and boot moved (core/door_track.h). Empty: they stayed shut, or nobody looked.
  std::vector<DoorKey> doors;
  // A take's: which tyre was flat from when on (core/vehicle_damage.h). Empty: nobody looked.
  std::vector<TyreKey> tyres;
  std::vector<WindowKey> windows;   // ... and which window broke when. Empty: none did, or nobody looked
  // A take's: the game's own note of how damaged the vehicle was when its recording began, which the game keeps for as long
  // as it runs. 0: it was whole, or nobody looked.
  int condition = 0;
  DamageLook found;   // how damaged the game said it was then
  // The same at later looks, on the drive's own clock: for a cut that begins after one (core/trim.h). Nothing else goes by them.
  std::vector<DamageNote> later_damage;
  std::vector<RotorKey> rotors;   // a helicopter's
  // A take's: the second of it at which the recording saw the vehicle blow up; what comes after is the way of its wreck
  // (core/wreck_lead.h). Below 0: it did not. 0: it had by then, and the film was cut after it (core/trim.cpp).
  float blown = -1;
};
// Drive::blown of one that blows up in the very frame its film begins with: that is seen, where one at 0 went up before.
inline constexpr float kGoesUpAtOnce = 0.001f;
// ... and of one that went up before the film too, but whose recording ended while it was still thrown: where it lies nobody knows.
inline constexpr float kNotSeenToLie = -0.5f;
inline bool WentUp(const Drive& drive) { return drive.blown >= 0 || drive.blown == kNotSeenToLie; }
// Whether a recording says when a door of a vehicle with these drives was open.
inline bool HasRecordedDoors(const std::vector<Drive>& drives) {
  for (const Drive& drive : drives) {
    if (!drive.doors.empty()) return true;
  }
  return false;
}

}  // namespace gta6d
