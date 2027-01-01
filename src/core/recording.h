#pragma once

// A recording (record mode): the person plays the game, and what their character did is the film. So a recording is
// one bar on the timeline, as long as the
// recording, on the row of what the person drove (a vehicle's drive, core/drive.h Drive::take) or, on
// foot all along, of an actor that stands in for their character (a walk, core/walk.h Walk::take); the
// film is as long as the recording; and no camera with a key for every movement is made of it.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/film.h"
#include "core/performance_carry.h"
#include "core/recorded_scene.h"
#include "core/recorded_sky.h"
#include "core/recorded_wind.h"
#include "core/thing_ways.h"
#include "core/vegetation_track.h"
#include "core/wheel_fx.h"
#include "core/walk_plan.h"
#include "core/world_blasts.h"
#include "core/world_doors.h"
#include "core/world_things.h"

namespace gta6d {

// Another vehicle the person was in during a recording: they got out of one and into this one. Its samples
// are as Recording::car's, on the same clock; which of the director's vehicles it is, or the film's vehicle
// it already was (`item`, 0: none).
struct RecordedCar {
  int key = -1;   // which it is to the seats of the people around (core/recorded_scene.h OtherSample::car)
  std::vector<BodySample> samples;
  std::vector<DoorSample> doors;
  RecordedDamage damage;
  double blown = -1;   // the second it blew up (Recording::car_blown)
  int item = 0;
  std::string kit;
  std::string title;
  std::string version;
  std::vector<VehiclePart> parts;   // its look as it was seen (core/vehicle_parts.h); none: unknown
  VehicleThere there;               // when the game had it, on the samples' clock
};

// The person's character on a seat of a vehicle at one tick, on the clock of Recording::car.
struct RecordedSeat {
  double seconds = 0;
  int car = -1;    // -1: Recording::car, else the index of one of Recording::other_cars
  int seat = -1;   // core/ride.h; -1: not known at that tick
  bool off = false;   // OtherSample::off
  bool placed = false;   // where they were on it was read: their feet, and the way they faced
  WalkPoint place{};
  float heading = 0;
};

struct Recording {
  double seconds = 0;             // from Record to the stop
  // The person's character with each tick it was on foot: its feet and the way it faced.
  std::vector<BodySample> body;
  // The vehicle it drove with each tick it was in one: the ground under the vehicle's origin, its heading
  // and how it rose and leaned; `car_from`: how far into the recording its first sample is.
  std::vector<BodySample> car;
  double car_from = 0;
  std::vector<DoorSample> car_doors;   // its doors, bonnet and boot (core/door_track.h), on the clock of `car`
  RecordedDamage car_damage;   // its tyres and how it was found (core/vehicle_damage.h), on the clock of `car`
  double car_blown = -1;   // the second it blew up, on the clock of `car`; below 0: it did not
  int car_key = -1;   // which it is to the seats of the people around (OtherSample::car)
  std::string car_kit;   // its kind, for how long it is; empty: not said
  std::vector<VehiclePart> car_parts;   // its look, as RecordedCar::parts
  VehicleThere car_there;   // when the game had it, on the clock of `car`
  // When they were in which of the vehicles, and on which seat. Empty: at the wheel at each tick a vehicle has a sample
  // (a vehicle may have some from before they got in and after they got out: it was seen like the others around).
  std::vector<RecordedSeat> seats;
  bool seats_known = false;   // it was read when they were on a seat: with none in `seats` they were on none all along
  // Which the person's character is to the guns of the others (core/gunplay.h GunSample::target); -1: none.
  int body_key = -1;
  // The other vehicles they were in, each with its samples (RecordedCar).
  std::vector<RecordedCar> other_cars;
  // The outfit the person's character wore, as an actor's outfit is counted (Item::outfit: from 1, 0 as the
  // game dressed it): the actor that walks a recording on foot wears the same.
  int outfit = 0;
  // The look they were seen in (core/look_worn.h), counted the same; 0: not read. For an actor nobody chose one for.
  int seen_outfit = 0;
  // Their clothes and hair as they were seen (core/dress.h), over that outfit; none: unknown.
  std::vector<DressPiece> dress;
  std::vector<DressPart> dress_parts;   // of those the wardrobe does not list (Item::dress_parts)
  // And what they changed into (Item::dress_sets, core/dress_times.h): a `frame` here is the seconds into the recording.
  std::vector<DressSet> dress_sets;
  std::vector<DressTime> dress_at;
  // The people and the traffic around them (core/recorded_scene.h), their seconds counted from the
  // recording's start: those KeptOthers keeps come into the film with it, in the same undo step.
  std::vector<OtherTrack> others;
  // What the game showed them while they played, a moment each tick: its `frame` here is the seconds into the
  // recording (on the clock of `body`). Two or more make a player view, a camera of the film in the same undo
  // step (core/film.h PlayedView).
  std::vector<PlayedView> views;
  // What the person's character did with a weapon, a sample each tick on foot (core/gunplay.h), seconds from the
  // recording's start as `others`' are: the actor that plays the character holds, aims and fires as they did,
  // and those of `others` who died (OtherTrack::died) die at that moment in the film.
  std::vector<GunSample> gun;
  // The explosions there were (core/world_blasts.h), seconds as `others`': the shot has those that nothing thrown by somebody
  // in the film leaves, and no vehicle that goes up in it.
  std::vector<RecordedBlast> blasts;
  // The things of the map that moved or stood near a lead (core/world_things.h), on the same clock.
  std::vector<RecordedThing> things;
  // Loose mission/script props and elevator cabs recorded as pose paths (core/thing_ways.h).
  std::vector<ThingWay> thing_ways;
  // The world's doors that moved or were passed (core/world_doors.h), on the same clock.
  std::vector<RecordedDoor> doors;
  // The hour and the weather it was in (core/recorded_sky.h), on the same clock.
  RecordedSky sky;
  RecordedWind wind;
  std::vector<RecordedVegetation> vegetation;
  std::vector<RecordedWheelFx> wheel_fx;
  std::vector<RecordedPedStains> ped_stains;
  std::vector<RecordedVehicleDirt> vehicle_dirt;
  // Which of the game's map pieces and insides were switched on meanwhile (core/place_state.h), on the same clock; null: not read.
  std::shared_ptr<const PlaceRecord> place;
  // How everyone moved, when it was captured (core/body_file.h): the movement file, the track of the person's character
  // in it (-1: none), and the second on the clock of `body` that the tracks count from. Those of the others:
  // OtherTrack::movement.
  std::string movement;
  int movement_track = -1;
  double movement_from = 0;
  // Entity caps active when this recording was made (core/recorded_scene.h).
  RecordingBudget budget;
};

// Whether it is a drive: the person was in a vehicle at some time in it. Else it is their walk.
bool IsRecordedDrive(const Recording& recording);
// The frames it takes on a film at `fps`: at least two.
int RecordingFrames(double seconds, int fps);
// Those of its `others` who come into `shot` with it, the people, as their place in it: in the order of KeptOthers, those the
// film can least do without first. `again`: the items the recording is put into, the person's actor and vehicles, which may have
// passed by in an earlier one and take no room of these any more.
std::vector<size_t> PeopleForTheFilm(const Recording& recording, const Shot& shot, const std::vector<int>& again = {});
// "Recording N", N one more than the highest among the shot's takes (walks and drives).
std::string NextRecordingName(const Shot& shot);
// What is said of a recording that did not come into the film, and `why` (without its full stop). `recorded`: there was something of it.
inline std::string NotInTheFilmText(bool recorded, const std::string& why) {
  return (recorded ? "The recording could not be put into the film: " : "Nothing was recorded: ") + why + ".";
}
// How long the shot is once `item` has a recording of `frames`: that long, or as long as the walks and
// drives of its other items take, when those end later. Camera keys and clips do not hold it: the
// recording is what the timeline's length is based on. In the film's own frames: where it freezes the scene it is longer.
int LengthAfterRecording(const Shot& shot, int item, int frames, int fps, const GaitTable& gaits, const PlanFor& plan_for = {});

struct Recorded {
  int item = 0;        // 0, and nothing changed: the recording had nothing to keep
  int player_view = 0; // the camera of what the game showed (Recording::views); 0: none
  int driver = 0;      // the actor at the wheel of a recorded drive (AddRecordedDrive with a driver); 0: none
  int start = 0;       // the frame its bar begins at
  int frames = 0;      // the recording's, which the shot is now at least
  std::string name;    // "Recording 3"
  std::vector<int> others;   // the items made of the people and the traffic around (Recording::others)
  KeptCount kept;            // ... how many of them, and why the rest were left out
  std::vector<int> cars;     // the vehicles of Recording::other_cars, in their order (0: it had too little)
  std::vector<Wipe> wipes;   // where the game cleared the scene in it (core/wipes.h)
  // The items made of Recording::others, each with its track's key (OtherTrack::key).
  std::vector<std::pair<int, int>> by_key;
  int Of(int key) const {   // 0: none
    for (const auto& [its, made] : by_key) {
      if (its == key) return made;
    }
    return 0;
  }
};
// Puts a recorded drive in the document, one undo step, the film stopped and the playhead at its start:
// the vehicle `item` stands where the drive began and has this drive and no other; 0 makes a new vehicle
// of `kit` named `title` (`version` its detail). The shot gets LengthAfterRecording, or stays longer with a RecordedDriver::picked: a
// take is something in the film, and not what the film is made of.
//
// With a `driver`, an actor that stands in for the person's character is at its wheel, in the same step
// (core/ride.h): the actor `driver->item`, or a new one of `driver->kit` when that is no actor of the
// shot. It wears the recording's outfit and rides in the vehicle from the frame the drive begins at. What
// the person did on foot before they got in is its walk from the film's start, and it stands where they
// began; when they were in the vehicle from the start, or only stood, it has no walk. When they got out
// before the recording ended it gets out at that frame (Item::rides_until), and what they walked then is
// its walk from there. Each time they got in again, the same vehicle or another of Recording::other_cars, it rides
// again from that frame (Item::later_rides), and so on. Who rode on one of those
// seats before is on foot again there.
struct RecordedDriver {
  int item = 0;
  std::string kit;      // the model of the person's character
  std::string name;     // a new actor's name
  std::string detail;   // and its line
  // The actor a take was recorded for (Actor page, Record a take): it drives in its own model and look, whatever
  // the person's character is.
  bool picked = false;
};
// What is said of a take in which that actor drove, as they were before it (`actor`), when that replaced something they did or was
// not begun at the film's first frame (`playhead`): it begins there all the same. Empty when there is nothing to say.
inline std::string DrivenTakeText(const Item& actor, int playhead) {
  if (playhead <= 0 && actor.walks.empty() && actor.rides == 0) return {};
  return "The drive begins with the film: what " + actor.name + " did before is replaced. Ctrl+Z brings it back.";
}
// How far the person must have gone on foot before they got in (or after they got out) for it to be a walk
// of the film, metres.
inline constexpr float kWalkedToTheVehicle = 0.5f;
// The times the person was in a vehicle during a recording, in order: `car` -1 for Recording::car, else
// the index of one of Recording::other_cars; the seat; the first and the last of its samples then (seconds on their
// clock). Getting in is on the seat they get to; with no seat known all that time they only tried a door, and it is none.
// A recording without Recording::seats has them at the wheel. One tick in a vehicle is none; on foot for less than
// kOutOfItAtLeast is no getting out.
struct RecordedRide {
  int car = -1;
  double first = 0;
  double last = 0;
  int seat = 0;
};
std::vector<RecordedRide> RecordedRides(const Recording& recording);
Recorded AddRecordedDrive(Document* doc, int item, const std::string& kit, const std::string& title, const std::string& version,
                          const Recording& recording, const GaitTable& gaits, const RecordedDriver* driver = nullptr, const PlanFor& plan_for = {});
// What a person did on foot in these samples, as a take: its keys, jumps, climbs and parachute. Where it begins in the film,
// its name and its movement file are the caller's.
Walk TakeOf(const std::vector<BodySample>& samples);
// The same as AddRecordedDrive for a recording on foot: the actor `item` stands where the person began and has this walk and
// no other; 0 makes a new actor of `kit` named `name` (`detail` its line).
Recorded AddRecordedWalk(Document* doc, int item, const std::string& kit, const std::string& name, const std::string& detail,
                         const Recording& recording, const GaitTable& gaits, const PlanFor& plan_for = {});

// The samples of the vehicles that can be in the film, out of all a recording has (`Sample`: plugin/record.h
// CarSample, with its `car` and its `model`): a vehicle of a model the director does not have (`known`) or with a
// single sample is left out, and the rest of the recording is kept without it. `left_out`: those models, each once.
template <typename Sample, typename Known>
std::vector<Sample> CarsForTheFilm(const std::vector<Sample>& samples, const Known& known, std::vector<uint64_t>* left_out) {
  struct Seen {
    const Sample* first;
    size_t count;
    bool ours;
  };
  std::vector<Seen> cars;
  const auto find = [&cars](const Sample& sample) {
    return std::find_if(cars.begin(), cars.end(), [&sample](const Seen& seen) { return seen.first->car == sample.car; });
  };
  for (const Sample& sample : samples) {
    const auto at = find(sample);
    if (at != cars.end()) {
      ++at->count;
      continue;
    }
    cars.push_back({&sample, 1, static_cast<bool>(known(sample.model))});
    if (!cars.back().ours && std::find(left_out->begin(), left_out->end(), sample.model) == left_out->end()) {
      left_out->push_back(sample.model);
    }
  }
  std::vector<Sample> kept;
  for (const Sample& sample : samples) {
    const auto at = find(sample);
    if (at->ours && at->count >= 2) kept.push_back(sample);
  }
  return kept;
}

// Whoever was in a vehicle that is left out waits where they got in, until they are seen on foot or in another: the
// recorder follows them in a vehicle too, and they would run its whole way at its speed. No sample goes, so the clock of
// the recording stays. `samples` are all the vehicles', `kept` those of CarsForTheFilm; one tick has one time for all.
template <typename Sample>
void StandWhileLeftOut(const std::vector<Sample>& samples, const std::vector<Sample>& kept, std::vector<BodySample>* body) {
  std::set<double> rode;
  for (const Sample& sample : samples) rode.insert(sample.seconds);
  for (const Sample& sample : kept) rode.erase(sample.seconds);
  if (rode.empty() || body->empty()) return;
  BodySample stands = body->front();
  for (BodySample& sample : *body) {
    if (rode.count(sample.seconds) == 0) {
      stands = sample;
      continue;
    }
    const double at = sample.seconds;
    sample = stands;
    sample.seconds = at;
    sample.jumping = sample.climbing = false;
  }
}

}  // namespace gta6d
