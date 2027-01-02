#pragma once

// How a film vehicle's drives (core/drive.h) go: how fast its kind goes, the path it takes from where
// it stands, how long each drive lasts on the timeline, and where the vehicle is, how high and how it
// leans at every frame of the film (its DriveTrack). Nothing here knows the game: the ground under a
// path is read by the host (plugin/director.cpp, through the game's ray cast) and handed in as a
// GroundProfile, and the host's keeper places the vehicle at its track's pose.
//
// The track is baked once for the whole film, frame by frame, and is the same for a scrub, a play and a
// video export: two of the film's vehicles never pass through each other (the later one holds where it
// last was clear), nor through the person's own soldier.

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/drive.h"
#include "core/film.h"
#include "core/game_performances.h"
#include "core/vehicle_kinds.h"
#include "core/walk.h"

namespace gta6d {

// --- how a kind of vehicle goes ---

// How fast a kind goes once under way (`cruise`, metres a second, the speed a drive of speed 0 takes),
// the slowest and fastest a drive may ask of it, how quickly it gathers and loses speed (metres a second
// each second), whether a new drive of its starts and ends at speed (a jet's), the most it banks into a
// turn and leans (radians; 0: it never does), how far forward it leans at its cruise (a helicopter's
// nose down), and whether it pitches with its path's climb (a jet) rather than with how it gathers and
// loses speed (a helicopter, a drone).
struct DriveTiming {
  VehicleMover mover = VehicleMover::Ground;
  float cruise = 14.0f;
  float slowest = 1.0f;
  float fastest = 33.0f;
  float accel = 3.0f;
  float decel = 6.0f;
  bool rolling = false;
  float bank_cap = 0.0f;
  float cruise_lean = 0.0f;
  bool climbs = false;
  // A first drive at speed where it begins sets off at its first point's height over the mark, when that is
  // higher, and the vehicle waits there for it: the city's planes, which are put down on the ground and drawn
  // a flight in the air (a war game's jet sets off from its mark, climbing at speed).
  bool starts_aloft = false;
  // The ground of its drives is the water's surface where there is water over it: a boat's drawn along the ground
  // (Drive::as_a_car), which went to the bottom.
  bool on_water = false;
};
// The timing of the kind a vehicle's kit path names (Item::kit): tanks their own, every other vehicle on
// the ground a car's, helicopters, jets (and the city's planes, slower), boats and drones each theirs. A gun (VehicleMover::Fixed) never
// moves: its timing is a car's, but it has no track (BakeDrives).
DriveTiming DriveTimingOf(const std::string& path);
// The timing of one drive of a vehicle of this kind: its kind's, but a car's for one drawn when it was taken for a car
// (Drive::as_a_car), on the water too for a boat.
DriveTiming DriveTimingOf(const std::string& path, const Drive& drive);
// The speed a drive goes at (m/s): its own inside its kind's range, its kind's cruise when it asks none
// (0) or no number.
float DriveSpeed(const Drive& drive, const DriveTiming& timing);
// A new drive for a vehicle of this kind: its curve, its kind's own speed, and a jet's rolling ends.
Drive NewDrive(const DriveTiming& timing);

// A drive's run along its path: the speed it holds, how it gathers and loses it, and whether it is at
// that speed already when it begins and still when it ends.
struct DriveRun {
  double speed = 14.0;
  double accel = 3.0;
  double decel = 6.0;
  bool rolling_start = false;
  bool rolling_end = false;
};
DriveRun RunOf(const Drive& drive, const DriveTiming& timing);
// The seconds a run of `metres` takes. It gathers speed in an S (the share of the stretch it covers by
// the share x of its time is 2x^3 - x^4: no jolt as it sets off or reaches its speed) but in the time an
// even gathering would take (speed / accel), so its length on the timeline is the trapezoid's: speed /
// (2 accel) + metres / speed + speed / (2 decel) from a stand to a stand. A run too short for its speed
// peaks lower (it never reaches it); one that starts at speed and must stop in too short a stretch goes
// at the speed it can stop from. 0 for no length.
double DriveSeconds(double metres, const DriveRun& run);
// How far along it is `seconds` after it begins: never back, all of it at DriveSeconds and after.
double DriveDistanceAt(double seconds, double metres, const DriveRun& run);
// Its speed then (m/s).
double DriveSpeedAt(double seconds, double metres, const DriveRun& run);
// The speed (m/s, inside the drive's kind's range) at which a drive of `metres` lasts `seconds`, for the
// end of its bar dragged on the timeline: the slowest whose run takes no longer than `seconds`. A time
// longer than its slowest takes gives the slowest; one shorter than it can make gives the slowest speed
// that comes nearest.
float SpeedForSeconds(double metres, double seconds, const Drive& drive, const DriveTiming& timing);

// --- the path ---

// Its length front to back (VehicleSizeOf) and the share of it that is the stretch its heading is taken
// over: the line from its back wheels to its front ones, both on the path. So it turns into a corner as
// a car does, never on the spot (over kCornerTurn at least, for the smallest).
inline constexpr double kDriveWheelbase = 0.6;
// Extra height above flat kVehicleRest at the end of a helicopter spin-out so a banked/pitched
// fuselage touches down on top of the terrain without dipping its lower skid or cabin underground
// before native wreck physics takes over at touchdown.
inline constexpr float kSpinOutClearance = 0.65f;
// The lead-in: a vehicle sets off along the way it faces, min(length / 2, the first leg / 2) ahead, then
// turns for the first point; none when that is under kDriveLeadIn.
inline constexpr double kDriveLeadIn = 0.02;
// The path from `from`, with corners rounded by the drive's curve. Ground vehicles and jets use a
// lead-in along the heading. Helicopters and drones go directly toward their first point.
std::vector<WalkPoint> DrivePath(const WalkPoint& from, float from_heading, const Drive& drive, float length,
                                const DriveTiming& timing = DriveTiming());

// --- blocks on the timeline ---

// A drive as the timeline shows it: from its start for `frames` (at least one), `metres` long, set off
// from `from` facing `from_heading` (radians), and where it ends and the way it faces then.
struct DriveBlock {
  int start = 0;
  int frames = 1;
  double metres = 0;
  double seconds = 0;
  WalkPoint from{};
  float from_heading = 0;
  WalkPoint to{};
  float to_heading = 0;
};
// Each of a vehicle's drives, in the order of their starts, each setting off where the one before left
// it; the first from its mark, facing its heading. Frames: max(1, ceil(seconds * fps)).
std::vector<DriveBlock> DriveBlocks(const Item& item, int fps);
// When each of them begins and how long it lasts, as DriveBlocks has it. Of these blocks only start, frames and seconds
// are to be read: where every drive is a take, neither its way nor its places are worked out.
std::vector<DriveBlock> DriveTimes(const Item& item, int fps);
// The drives' blocks of a film's vehicles, worked out once and kept while the document, the vehicle's drives, mark and kind,
// what is known of its size, and the film's frames a second stay as they are.
class KeptDriveBlocks {
 public:
  std::vector<DriveBlock> Of(const Document& doc, const Item& item, int fps);
  // How many times they were worked out (for tests).
  uint64_t made() const { return made_; }

 private:
  struct Kept {
    uint64_t made_of = 0;
    std::vector<DriveBlock> blocks;
  };
  std::map<int, Kept> kept_;   // by item
  uint64_t serial_ = 0;
  uint64_t revision_ = 0;
  int shot_ = -1;
  uint64_t made_ = 0;
};
// The frame after its last drive ends (the shot must be at least that long); 0 for none.
int DrivesEnd(const std::vector<DriveBlock>& blocks);
// The drive the time (frames) is in, from its start up to, not including, its end; -1 for none.
int DriveAt(const std::vector<DriveBlock>& blocks, double time);
// Keeps a vehicle's drives in the order of their starts and apart: one that would set off before the one
// before it has ended sets off where that ends. One that grows pushes those after it along; one that
// shrinks leaves them where they are.
void SettleDrives(Item* item, int fps);
// Puts a drive among a vehicle's by its start, settled. Returns its index afterwards; -1 for no item.
int PlaceDrive(Item* item, Drive drive, int fps);

// --- the ground under a path ---

// The ground is read every kProfileStep metres along a path (and half the vehicle's length past each
// end): each cast looks down from kProfileOver above the higher of the path's own height there and the
// ground found last, down to kProfileDepth - kProfileOver under the path; one that finds nothing looks
// again from kProfileRetry above. A flight's casts look from kAirLookOver above, so that a roof or a
// ridge it would fly into is found rather than the floor inside it, and a miss is nothing near under it
// (no second look). So a flight under a bridge less than about kAirLookOver over its way is lifted over.
inline constexpr float kProfileStep = 1.0f;
inline constexpr float kProfileOver = 1.5f;
inline constexpr float kProfileRetry = 6.0f;
inline constexpr float kProfileDepth = 60.0f;
inline constexpr float kAirLookOver = 30.0f;
// A flight never goes lower than this over the ground found under it, and climbs to that no more steeply
// than kMostAirPitch: it rises before a cliff in its way.
inline constexpr float kAirClearance = 2.0f;
// The steepest a vehicle on the ground pitches with it.
inline constexpr float kMostLandPitch = 0.6108652f;   // 35 degrees
// The steepest a jet climbs or dives (its path's slope), and the most a helicopter or drone leans.
inline constexpr float kMostAirPitch = 0.7853982f;    // 45 degrees

// Which path a profile is of: the vehicle (item id), its drive (index), and a hash of the path itself
// (its points, where it sets off, the vehicle's length): a path that changed needs its ground read anew.
struct ProfileKey {
  int item = 0;
  int drive = 0;
  uint64_t path_hash = 0;
  bool operator<(const ProfileKey& other) const;
  bool operator==(const ProfileKey& other) const;
};
// The ground under a path: heights (NaN where nothing was found) every `step` metres along it from
// `begins` (negative: behind where it sets off).
struct GroundProfile {
  float begins = 0;
  float step = kProfileStep;
  std::vector<float> heights;
};
// A path whose ground is to be read: where to look, in order (x, z, and the path's own height there), and
// how far over it a cast looks from, the first time and again after a miss (0: no second look).
struct ProfileWant {
  ProfileKey key;
  float begins = 0;
  float step = kProfileStep;
  std::vector<std::array<float, 3>> probes;
  float over = kProfileOver;
  float retry = kProfileRetry;
  bool water = false;   // the water's surface counts as ground (DriveTiming::on_water)
};

// What the film's vehicles move through, as the host sees it: the ground read under their paths, where
// the person's own soldier stands (quantized, OwnSoldierSpot), whether vehicles tilt at all (a switch of
// the director's, never saved), and a number the host changes with any of it.
struct DriveWorld {
  std::map<ProfileKey, GroundProfile> profiles;
  bool has_own = false;
  float own[3] = {0, 0, 0};
  bool tilt = true;
  uint64_t serial = 0;
  PerformanceFor performance_for;   // the actors' performances: where one leaves its actor, a drive may meet them
};
// The person's soldier as a drive sees it: kept to whole metres, so that a soldier who shuffles does not
// bake the film's drives anew.
void OwnSoldierSpot(const float raw[3], float out[3]);
inline constexpr float kOwnSoldierRadius = 0.5f;

// The paths of the shot's vehicles whose ground is not in `world` yet (ground and air vehicles; a boat
// keeps to its points' heights).
std::vector<ProfileWant> ProfilesWanted(const std::vector<Item>& items, int fps, const DriveWorld& world);

// The profile of a path of which these `heights` were found (NaN for nothing), a single miss between two finds filled with their mean.
GroundProfile ProfileOf(const ProfileWant& want, const std::vector<float>& heights);

// Reads a profile cast by cast, as the host's budget allows (a few dozen casts a frame): where the next
// cast looks from, and what it found.
class ProfileReader {
 public:
  explicit ProfileReader(ProfileWant want);
  // Reads on: only the probes `look` (rising), the rest is `heights` as it was found before (core/drive_ground.h), and `joined`. One that
  // has a height may have a wrong one, as those before it: the street over a garage whose floor was not there yet, and from over the
  // street the street is met again. So it is looked for from over ground that goes on from the path, or else from the path's own
  // height, and from over the height it has only where nothing is met.
  ProfileReader(ProfileWant want, std::vector<float> heights, std::vector<size_t> look, std::vector<uint8_t> joined);
  struct Cast {
    float x = 0;
    float z = 0;
    float from_y = 0;   // looks down from this height
    float depth = kProfileDepth;
  };
  // The next cast to make; false once every probe is read.
  bool NextCast(Cast* out) const;
  // What it found: the ground's height, or nothing (`hit` false). `water`, for a path on the water too (ProfileWant::water): how
  // high the surface over that ground is. It counts only where ground was found: a place that is not loaded yet has none, and the
  // sea's level is under every hill.
  static constexpr float kNoWater = -1e9f;
  void Took(bool hit, float y, float water = kNoWater);
  bool Done() const;
  const ProfileKey& key() const { return want_.key; }
  const ProfileWant& want() const { return want_; }
  // What was found, NaN for nothing, and the probes this one looks at.
  const std::vector<float>& heights() const { return heights_; }
  const std::vector<size_t>& looked() const { return look_; }
  // Of each, whether the ground there goes on from the path's own height without a step. A flyover's does, however high it climbs
  // between two points of the path; the street's does not over a garage, nor what is met under a bridge that is not there yet.
  const std::vector<uint8_t>& joined() const { return joined_; }
  // The profile read so far.
  GroundProfile Profile() const { return ProfileOf(want_, heights_); }

 private:
  static constexpr size_t kNextTo = 3;   // probes: a joint in a bridge ends nothing
  void Before();         // the ground found last before the probe that is next
  bool GoesOn() const;   // ... is next to it, and joined
  float Base() const;    // what the next cast looks from over

  ProfileWant want_;
  std::vector<float> heights_;
  std::vector<size_t> look_;
  std::vector<uint8_t> joined_;
  size_t next_ = 0;    // in look_
  size_t passed_ = 0;  // of heights_, by Before
  int attempt_ = 0;
  bool found_any_ = false;
  size_t last_ = 0;    // the one found last
};

// Its height `metres` along a profile, between its readings; NaN where it has none.
float ProfileHeight(const GroundProfile& profile, double metres);
// Where a vehicle `length` long rides over the ground at `metres` along it: on the ground under it, or
// on the higher of the ground under its front and its back (it spans a ditch shorter than itself). NaN
// where the profile has nothing.
float RideHeight(const GroundProfile& profile, double metres, float length);
// How steeply it pitches there (radians, nose up positive): the slope from its back to its front, inside
// kMostLandPitch.
float LandPitch(const GroundProfile& profile, double metres, float length);

// --- the track ---

// Where a vehicle is at a frame: its origin (the floor under it + kVehicleRest on the ground and the
// water; in the air the height flown + kVehicleRest), its rotation (x y z w, VehicleAttitude), and the
// heading, pitch and bank that make it (radians).
struct VehiclePose {
  float position[3] = {0, 0, 0};
  float rotation[4] = {0, 0, 0, 1};
  float heading = 0;
  float pitch = 0;
  float bank = 0;
};
// Why a vehicle stops where it does: it would run into `blocker` (an item of the film; kOwnSoldier, the
// person's own soldier) at `frame`. `still`: it would at once, so it stays on its mark.
inline constexpr int kOwnSoldier = -1;
struct DriveClash {
  int item = 0;
  int frame = -1;
  int blocker = 0;
  bool still = false;
};
// A moment at which a recorded vehicle stands elsewhere from one row to the next, as it does where a scene of the game cuts.
// The rows of a vehicle's take it cuts to so.
std::vector<size_t> TakeCuts(const std::vector<BodyKey>& take);
struct DriveCut {
  double since = 0;   // the frame of the last row before it: it stays there until `frame`...
  double frame = 0;   // ...the first row after, from which on it is there
  VehiclePose before, after;
};
// A vehicle's poses, one a frame from frame 0 (its mark) to the end of its last drive: before its first
// drive it stands on its mark, between two drives where the one before left it. `clash.frame` >= 0: it
// holds there from that frame on.
struct DriveTrack {
  std::vector<WheelSample> wheels;
  std::vector<double> burnout_frames;
  std::vector<DoorKey> doors;   // on the scene's clock, seconds; none when nothing was recorded of them
  std::vector<TyreKey> tyres;   // on the scene's clock, seconds; none when no recording says anything of them
  std::vector<WindowKey> windows;   // the same
  int condition = 0;            // Drive::condition of its first take, and Drive::found
  DamageLook found;
  std::vector<RotorKey> rotors;   // recorded, on the scene's clock
  bool Burning(double frame) const;
  std::vector<double> engine_off_frames;   // alternating: off from, on again from (Drive::engine_off)
  bool EngineOff(double frame) const;
  std::vector<double> siren_on_frames;     // alternating: on from, off again from (Drive::siren_on)
  bool SirenOn(double frame) const;
  std::vector<double> radio_on_frames;     // alternating: on from, off again from (Drive::radio_on)
  bool RadioOn(double frame) const;
  std::vector<double> horn_on_frames;      // alternating: on from, off again from (Drive::horn_on)
  bool HornOn(double frame) const;
  int item = 0;
  int fps = 60;
  std::vector<VehiclePose> poses;
  std::vector<DriveCut> cuts;   // in turn
  std::vector<float> travel;   // cumulative signed forward metres from frame 0, one per pose
  bool profiled = true;   // false while the ground under one of its drives is not read (heights are its points')
  DriveClash clash;
  int moves_from = 0;     // its first drive's start
  int touchdown = -1;     // actual spin-out contact, not the end of the keyed route
  std::vector<VehicleCue> impact;  // derived, never written into the film
  double blown = -1;      // the frame a recording of it saw it blow up at (Drive::blown), and the last one of that drive: the
  int blown_last = -1;    // rows of its wreck (core/wreck_lead.h), which one that nobody saw come to rest has none of
  float RotorDrive(double frame) const {
    return touchdown < 0 || frame < touchdown ? 1.0f : 0.0f;
  }
  // How fast a helicopter's rotors turn at `frame`, 0 to 1: as they were recorded, or full. -1 where the drive says nothing
  // of them: before it sets off (it is parked), after its impact, and for what does not fly.
  float RotorSpeed(double frame) const;
  bool taken = false;     // all of it was recorded, and no part drawn: its heights are the vehicle's own
  bool keyed = false;     // driven by explicit 6-DOF transform keyframes (Item::transform_keys)
  bool flies = false;     // a helicopter's, a jet's or a drone's (VehicleMover::Air): held all along (HoldWayOf)
  // Whether it flies at `frame`: not on a drive that was drawn along the ground (Drive::as_a_car), nor where that left it.
  bool FliesAt(double frame) const;
  std::vector<double> grounded_frames;     // alternating: on the ground from, in the air again from
};
// The pose at `frame` (with a part of a frame): between the frames' poses, the position straight and
// the rotation the short way; before the first and after the last, those. Never between the two sides of a cut.
VehiclePose TrackAt(const DriveTrack& track, double frame);
// Cumulative signed forward travel in metres along `track` at `frame` (for exact wheel spin).
float TrackTravelAt(const DriveTrack& track, double frame);
// How fast it goes at `frame` (metres a second, x y z) and turns (radians a second about x y z, the world's
// axes), the film's clock running at `rate` frames a second (positive forward, negative reverse scrubbing):
// the difference of its poses half a frame either side (within the track). Nothing before its first pose,
// at or after its last, or while the film stands (`rate == 0`).
void TrackMotion(const DriveTrack& track, double frame, double rate, float velocity[3], float spin[3]);
// One of the game's frames on a drive: where it has the vehicle as that frame begins and as it ends, and the speeds
// (a second of the world's) that take it from the one to the other.
struct DriveStep {
  VehiclePose from, to;
  float velocity[3] = {0, 0, 0};
  float spin = 0;   // of its heading
  float turning[3] = {0, 0, 0};   // of all of it, about the game's axes (core/vehicle_kinds.h TurnBetween)
};
// The step that ends at `frame` of the film (with a part of a frame): the film moves `film_frames` in it and the world
// `world_seconds`. A film that does not move in it (it has just been told to play) has the vehicle where it is, at the
// speed it goes with there. A step over a cut is one of the side it ends on: `from` is where it would have come from there.
DriveStep StepAlong(const DriveTrack& track, double frame, double film_frames, double world_seconds, int fps);
// Rotates a world-space vector into a vehicle's local frame (+Z forward, +X left, +Y up, matching
// VehicleAttitude) using the conjugate of `rotation` (x y z w). Frostbite's MotionMachine
// LinearVelocity and AngularVelocity are vehicle-local (verified live 2026-12-10 on Marauders facing -X/+Z
// and an M1 Abrams: local (0, 0, +5) rolls all four wheels at +7.08 rad/s and both tracks at +15.66 rad/s).
void WorldToVehicleLocal(const float rotation[4], const float world[3], float local[3]);
// Front-wheel steering along the track at `frame`, normalized to [-1, 1] (+1 full left, -1 full right,
// matching heading's CCW convention). Computed from the path's curvature (dHeading / ds) with an Ackermann
// bicycle model of `wheelbase` metres and max lock `kMaxSteerRadians`, independent of playback speed so
// scrubbing, slow-mo and frame-by-frame video export steer identically.
inline constexpr float kMaxSteerRadians = 0.610865f;   // 35 degrees
float TrackSteering(const DriveTrack& track, double frame, float wheelbase = 3.5f);
// Converts TrackSteering (+1 left, -1 right) to Frostbite's MotionMachine "SteeringAngle" parameter, which
// uses the opposite sign (-1.0 = full left, +1.0 = full right; verified visually on Marauder & Flyer 60).
float MachineSteeringAngle(float track_steer);

// An actor of the film whose place at some frame is inside a moving vehicle's ground: not held, only
// told (the person may mean it: a vehicle driving past a soldier who steps aside).
struct DriveWarning {
  int item = 0;
  int frame = 0;
  int actor = 0;
};
// The film's vehicles' tracks, by item. A vehicle without drives (or a gun) has none: it stands on its
// mark as before.
struct DriveTracks {
  std::map<int, std::shared_ptr<const DriveTrack>> by_item;
  std::vector<DriveClash> clashes;
  std::vector<DriveWarning> warnings;
  bool profiled = true;
};
// The prompt and the reaction must agree on range, including the height of aircraft.
inline constexpr float kBlastRange = 12.0f;
// Additional displacement for a death by explosion beside a timed vehicle blast.
void BlastReaction(const std::vector<Item>& items, const DriveTracks* tracks, const Clip& death,
                   double frame, int fps, float position[3]);

// Walks and surface drives need the game's motion machines awake even in slow motion.
bool NeedsMotionClock(const std::vector<Item>& items, const DriveTracks* tracks);

// The track of `item`, or none.
std::shared_ptr<const DriveTrack> TrackOf(const DriveTracks& tracks, int item);

// All destruction consumers share the same first event. An authored earlier
// blast wins, while a later one cannot destroy the same wreck twice.
inline const std::vector<VehicleCue>& PlaybackCues(const Item& item, const DriveTrack* track) {
  if (track && !track->impact.empty()) {
    const int authored = FirstExplodeFrame(item.cues);
    if (authored < 0 || track->touchdown < authored) return track->impact;
  }
  return item.cues;
}

// Bakes the tracks of the shot's vehicles at `fps`, from the ground and the person's soldier in `world`.
// Pure: the same items and world give the same tracks. Frame by frame each moving vehicle is checked, in
// the order of the items' ids, against the person's soldier, the vehicles that stand still, and the
// other vehicles that move (those of a lower id where they are at that frame, the others where they
// were the frame before); one that would run into any of them holds where it was last clear for the rest
// of its track (DriveTrack::clash), one that would at once stays on its mark and has no track (a
// DriveTracks::clashes entry with `still`). Actors in its way are only told of (DriveTracks::warnings).
DriveTracks BakeDrives(const std::vector<Item>& items, int fps, const DriveWorld& world);

// The baker the director and the editor share: the tracks of the document's shot, baked again only when
// the film or the world changed, and an item whose poses came out the same keeps the track it had (the
// same object), so the keeper sees no change for a vehicle the edit did not touch.
class DriveBakery {
 public:
  std::shared_ptr<const DriveTracks> Get(const Document& doc, const DriveWorld& world);
  // How many times it baked (for tests).
  uint64_t bakes() const;

 private:
  mutable std::mutex mutex_;
  std::shared_ptr<const DriveTracks> tracks_;
  uint64_t serial_ = 0;
  uint64_t revision_ = 0;
  int shot_ = -1;
  uint64_t world_serial_ = 0;
  bool tilt_ = true;
  uint64_t fingerprint_ = 0;
  bool baked_ = false;
  uint64_t bakes_ = 0;
};

// --- the picture ---

// Where a point of a flight is put when the pointer is at (u, v) in the picture seen through `view`
// (core/cast.h GroundAt): over the ground the pointer is on (`ground_y`), `height` metres up. False when
// the pointer is not on the ground within `farthest` metres.
bool AirPointAt(const CameraView& view, float aspect, float u, float v, float ground_y, float height, float farthest,
                float out[3]);

}  // namespace gta6d
