#pragma once

// The people and the traffic around the person while they recorded (record mode). On the recording's limits: the
// traffic and the people of a recording were not in it. The
// recorder follows the vehicles with a driver and the people on foot near the person (plugin/record.h);
// when the recording becomes the film, those kept here become the film's own, each in the scene only while
// its take plays (Item::passing): a vehicle with its drive and an actor of its driver's model at the
// wheel, and a person an actor with its walk. So the film plays the street as it was, as the Rockstar
// Editor's replays do, while the city's own traffic is held back (World > Game people).

#include <string>
#include <vector>

#include "core/film.h"
#include "core/gunplay.h"
#include "core/walk_plan.h"

namespace gta6d {

// One tick of one of them: as Recording::car has a vehicle (the ground under its origin, its heading,
// pitch and roll) or Recording::body a person (the feet and the heading), the seconds counted from the
// recording's start. `seated`: a person in a vehicle at the time.
struct OtherSample {
  BodySample body;
  bool seated = false;
};

struct OtherTrack {
  bool vehicle = false;
  std::string kit;        // a vehicle's kind (its path, core/vehicle_kinds.h); a person's model
  std::string name;       // the item's name: a vehicle's title, an actor's name
  std::string detail;     // its line: a vehicle's version, a person's model as shown
  // A vehicle's: the one at its wheel, an actor of the film from then on. An empty kit: none known.
  std::string driver_kit;
  std::string driver_name;
  std::string driver_detail;
  std::vector<VehiclePart> parts;     // a vehicle's look as it was seen (core/vehicle_parts.h); none: unknown
  std::vector<OtherSample> samples;   // in the order of their seconds
  // Who it is to the recording's gun (core/gunplay.h GunSample::target); -1: none.
  int key = -1;
  // A person's: the seconds it was first seen dead or dying; below 0: it lived. Its walk ends there, and the
  // film has it die at that moment (Item::dies_at).
  double died = -1;
  // A person's movement, when it was captured (core/recording.h Recording::movement): its track, -1 for none, and what
  // makes a sample's seconds that track's.
  int movement = -1;
  double movement_from = 0;
};

// What a track has to be for the film to keep it, and how many.
inline constexpr double kOtherLeastSeconds = 1.0;     // followed at least this long, in one piece
inline constexpr double kOtherMostGap = 0.75;         // seconds between two samples of one piece
inline constexpr float kPersonFastest = 10.0f;        // m/s: faster is the game putting it elsewhere
inline constexpr float kVehicleFastest = 70.0f;
inline constexpr int kMostKeptVehicles = 8;
inline constexpr int kMostKeptPeople = 10;

// The part of a track the film can play: for a person only the ticks on foot; then the longest piece
// with no gap and no jump. Empty when no piece is kOtherLeastSeconds long.
std::vector<BodySample> PlayablePart(const OtherTrack& track);

// The tracks the film keeps, each with only its playable part (a person who died, up to its death): at most
// kMostKeptVehicles vehicles and kMostKeptPeople people, those the person aimed at or shot (`gun`) and those who
// died first, then those that came nearest the way the person went (`path`: where they were, on foot and in
// their vehicle).
struct KeptOther {
  const OtherTrack* track = nullptr;
  std::vector<BodySample> part;
  float nearest = 0;   // metres from the person's way at the closest
};
std::vector<KeptOther> KeptOthers(const std::vector<OtherTrack>& tracks, const std::vector<BodySample>& path,
                                  const std::vector<GunSample>& gun = {});

// Whether `item` is in the scene at `frame` of `shot`: always, but one Item::passing only while one of its
// walks or drives plays (from its start to its end), or, one who dies (Item::dies_at), from its first walk's
// start to the film's end (it lies where it fell); and an actor riding a vehicle, from the frame it rides it
// on, while that vehicle is.
bool InScene(const Shot& shot, const Item& item, double frame, int fps, const GaitTable& gaits);

}  // namespace gta6d
