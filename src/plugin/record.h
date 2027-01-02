#pragma once
#include "core/wheel_sample.h"

// Record mode's recorder: while a recording runs, the person's own character and the vehicle it is in are
// sampled once in every tick of the game's scripts, with the moment by the machine's clock. Starting and
// ending it, and what the game and the editor do meanwhile, is plugin/free_camera.h's; what becomes of it
// in the film is core/recording.h's and plugin/director.h's.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/clothes_watch.h"
#include "core/door_track.h"
#include "core/film.h"
#include "core/played_people.h"
#include "core/recorded_scene.h"
#include "core/recorded_wind.h"
#include "core/thing_ways.h"
#include "core/vegetation_track.h"
#include "core/wheel_fx.h"
#include "core/vehicle_damage.h"
#include "core/vehicle_there.h"
#include "core/walk_plan.h"
#include "core/world_things.h"
#include "plugin/body_capture.h"
#include "plugin/game.h"
#include "plugin/natives.h"
#include "plugin/story.h"
#include "plugin/wardrobe.h"

namespace gta6d::record {

// The vehicle the person was in at one tick: its origin and its turn as the game has it (nose up,
// leaning, heading; radians).
struct CarSample {
  bool burnout = false;
  bool engine = true;   // it runs (game::EngineRuns)
  bool siren = false;   // emergency siren active (game::SirenOn)
  bool horn = false;    // its horn sounds (game::HornOn)
  bool radio = false;   // vehicle radio active (game::RadioOn)
  WheelSample wheels{};
  float rotor = -1;   // a helicopter's rotors, 0 to 1 (plugin/rotors.h); -1 for none
  double seconds = 0;
  natives::Entity car;
  uint64_t model = 0;
  float place[3] = {};
  float turn[3] = {};
  float lift = 0;   // how far its origin was over the ground when the recorder first measured this car; 0 unknown
  float floor = 0;  // how far its model's is over the model's lowest point; 0 unknown
  int seat = -1;    // the character's (core/ride.h: 0 the driver's); -1 on the way in or out, or not known
  bool off = false; // off that seat, though the game has them in it (core/seat_watch.h): their body has its place, and the gun is read
};

// One of the others around the person (core/recorded_scene.h): a vehicle someone drove, got into or got out of or the police
// left with its engine running, or a person,
// found in the game's own stores (core/street_watch.h) and lists (game::Nearby) of what is around the person's character and on
// the seats of the vehicles followed, and read by its handle with each tick for as long as the game has it.
struct OtherSample {
  double seconds = 0;
  float place[3] = {};   // a vehicle's origin; a person's feet
  float turn[3] = {};    // a vehicle's turn (nose up, leaning, heading); a person's heading in turn[2]
  bool put_away = false; // a lead the game has put away (core/leads.h): it stands where it last was
  bool seated = false;   // a person: in a vehicle at this tick (not walking), or getting in or out: which, and on which
  natives::Entity car;   // seat (core/ride.h; -1 not on one yet, or not known)
  int seat = -1;
  bool jumping = false;  // a person: in a jump (IS_PED_JUMPING)
  bool climbing = false; // one who goes with the person: climbing or vaulting
  ChuteState chute = ChuteState::None;   // the same: a parachute (core/chute.h); turn[0] and turn[1] are theirs with one
  bool dead = false;     // a person: dead or dying (IS_PED_DEAD_OR_DYING)
  bool engine = true;    // a vehicle's runs
  bool siren = false;    // a vehicle's emergency siren is on
  bool horn = false;     // a vehicle's horn sounds
  bool radio = false;    // a vehicle's radio is on
  bool down = false;     // a person: limp (IS_PED_RAGDOLL), or still lying since they were
  bool off = false;      // one who goes with the person: CarSample::off
};
struct GunTick;
// What somebody had on, by the seconds of the clock: each set of clothes once, as the game says it.
struct Clothes {
  WornSets seen;
  std::vector<std::vector<wardrobe::Worn>> worn;   // each of seen.sets
};
// The look of their model somebody was in, under anything put on them since (looks::Shown): from 0, or below 0 with why.
struct LookRead {
  int look = -1;
  LookSeen seen = LookSeen::Unread;
};
struct Other {
  natives::Entity entity;
  bool vehicle = false;
  bool animal = false;   // a non-human animal ped (dog, bird, alligator, etc.)
  uint64_t model = 0;
  uint64_t driver = 0;   // a vehicle's: the model of the ped first seen at its wheel; far off the game may have nobody there
  natives::Entity driver_entity;
  LookRead driver_look;
  // A person who goes with the person's character: the game's other lead (core/leads.h), who was played before, or
  // somebody in a vehicle with the character. Followed however many there are.
  bool with = false;
  bool walked = false;   // a person: seen on foot
  bool stood = false;    // a vehicle: followed from the tick somebody got into it, who had walked there
  bool came = false;     // ... or it came into being near while the recorder looked (core/street_watch.h Since): it stood nowhere before
  bool police = false;   // a person of the police (hunt::IsPolice); a vehicle one of them was in or stood by
  bool left = false;     // a vehicle: nobody was at its wheel when it was first seen, and police stood by it or it was hit (core/police_car.h)
  bool aimed = false;    // ... and the person only aimed at it
  int missed = 0;        // ticks in a row the game had it no more: after kGoneAfter it is not asked for again
  bool gave_way = false; // its place went to one much nearer (core/followed_places.h): not followed until it is near again
  bool came_near = false;   // a vehicle: it was within kCameNear once
  bool hit = false;      // ... it was beside the person's own when that was knocked (core/ran_into.h KnockWatch): it keeps its place
  double since = 0;      // since when it has its place (the clock's seconds)
  double known = -1;     // since when it was near, where it is first followed, and had no place; below 0: it had one at once
  bool lay = false;      // a person: dead or limp when they were first seen, and not on their feet
  float lift = 0;        // a vehicle's: how far its origin was over the ground when it was first seen (core/vehicle_lift.h); 0 unknown
  std::vector<VehiclePart> parts;   // a vehicle's look, read soon after it was first seen (core/vehicle_parts.h)
  uint32_t version = 0;             // ... and which version of its model it is, a preset (core/worn_version.h); 0: the plain one
  Clothes clothes;                    // what somebody who goes with the person had on (Character::clothes)
  LookRead look;                      // a person's or an animal's
  story::Read whose;                  // whether they are of the game's story or a mission's; a vehicle's: whether who drove it was, by their model
  std::vector<OtherSample> samples;
  // A person's gun, on foot and in a seat: a lead's each tick, somebody else's while they are armed (core/followed_gun.h TellsOfAGun),
  // which also says how they aim.
  std::vector<GunTick> gun;
};
// How near the person's character, or the picture while that is elsewhere (core/picture_place.h), one must be when it is
// first seen (metres): a vehicle comes from far down the street.
inline constexpr float kVehiclesWithin = 250.0f;
inline constexpr float kPeopleWithin = 80.0f;
inline constexpr float kAnimalsWithin = 50.0f;
// How many are followed at a time: what they cost is natives with each tick, about four a vehicle, six a rider and ten
// somebody on foot. Vehicles farther off than kFarOff, and riders farther than kFarRider, are read with every other tick,
// people on foot with each; those a hundred metres beyond the reach, which count no more, now and then.
inline constexpr size_t kMostVehicles = 40;
inline constexpr size_t kMostPeople = 40;   // first seen on foot
inline constexpr size_t kMostRiders = 60;   // first seen in a vehicle
inline constexpr size_t kMostAnimals = 12;  // animals followed without displacing human slots
inline constexpr float kFarOff = 140.0f;
inline constexpr float kFarRider = 30.0f;
// So often that no gap between two samples ends a track (core/recorded_scene.h kOtherMostGap) down to 14 ticks a second.
inline constexpr uint64_t kFarEvery = 2, kOutEvery = 6;
inline constexpr int kGoneAfter = 30;
// ... and over a whole recording, for its memory: with so many samples (64 MB, eleven minutes of a full street) nobody new is
// followed but the police and those who fight the person (core/police_car.h RoomInTheRecording), and the person is told; with half as
// many no traffic far off (RoomForAFarOne). The film keeps some two hundred of them all.
inline constexpr size_t kMostSamples = 1000000;
// Of so many armed people on foot beside the leads each tick is kept; of the rest those they are looked at in, and their shots
// (core/followed_gun.h ArmedInATick). And of so many who aim it is seen in a tick where that goes, by turns (LinesToFollow).
inline constexpr size_t kMostArmed = 12;
inline constexpr size_t kMostAimLines = 12;

// The doors, bonnet and boot of a vehicle the person was in or that was followed (core/door_track.h), on the samples' clock.
struct VehicleDoors {
  natives::Entity car;
  DoorLog log;
};

// The person's character with a weapon, at one tick on foot (core/gunplay.h GunSample): the weapon in its hand,
// whether the person aimed and whether a shot left the weapon, whom the aim was on (the game's aimed-at entity,
// else what the line from the camera met) and where that line met the world, or its far end when it met nothing.
struct GunTick {
  double seconds = 0;
  uint32_t weapon = 0;
  int place = 0;            // where on them it is, when one was somewhere last, and in a hand, and which (core/gun_place.h GunThere)
  double seen_at = -1;
  double had_at = -1;
  uint32_t had = 0;
  bool aiming = false;
  bool shooting = false;
  bool reloading = false;   // reloading their weapon in this tick (game::Reloading)
  bool picked_up = false;   // not on them when the recording began (core/gunplay.h GunSample::picked_up); the person's own character
  natives::Entity target;
  bool has_at = false;
  float at[3] = {};
  bool guessed = false;   // of somebody followed (core/gunplay.h GunSample::guessed)
  double line_at = -1;    // ... and when it was seen last whom the aim is on; below 0: never
  bool seat = false;      // in a vehicle's seat: only the shots are read there (core/gunplay.h GunSample::seat)
  uint32_t threw = 0;     // of the shot that begins here (core/gunplay.h GunSample::threw): the person's own and the leads'
  Landed landed;          // of the tick something was thrown in: where that went off, once it has
  uint32_t setup = 0;     // matching game setup for its attachments/suppressor (core/gunplay.h GunSample::setup)
  int tint = 0;           // weapon object paintjob / tint index (GET_OBJECT_TINT_INDEX)
  std::vector<uint32_t> parts;  // exact attached CWeaponComponentInfo hashes (GET_PARTS_OF_WEAPON_OBJECT)
};

// One of those the person played: the game has two leads and lets the person change between them at any time.
struct Character {
  natives::Entity ped;
  uint64_t model = 0;
  Clothes clothes;                // their clothes and hair, and when they were seen in others; none: not read
  LookRead look;
};

// The look of a vehicle somebody the person played sat in, read while they did: once the recording is over the game may
// have taken it away, or it has burnt out.
struct CarLook {
  natives::Entity car;
  std::vector<VehiclePart> parts;
  uint32_t version = 0;   // Other::version
};

// A vehicle's tyres, from when it was first seen on, and the game's notes of how damaged it was then (core/vehicle_damage.h).
struct VehicleDamage {
  natives::Entity car;
  DamageLog log;
};

// What was recorded.
struct Played {
  double seconds = 0;              // from Begin to End, by the clock
  double began = 0;                // the clock at Begin: a sample's seconds less this is how far in it is
  uint64_t person_model = 0;       // the person's character's model, read on the script thread; 0 unread
  // Whom the person played, in the order they first did, and from which second of the clock on which of them
  // (core/played_people.h): `body`, `car` and `gun` are of the one played at the time.
  std::vector<Character> characters;
  std::vector<PlayedSpell> spells;
  std::vector<BodySample> body;   // the character with each tick: its feet, the way it faced
  std::vector<CarSample> car;      // the vehicle it was in, with each tick it was in one
  std::vector<CarLook> looks;      // and what each of those looked like
  std::vector<VehicleDoors> doors;   // the doors of those and of the others
  // When the engine of the vehicle it was in last stopped or started after it got out.
  struct EngineTick {
    double seconds = 0;
    natives::Entity car;
    bool on = true;
  };
  std::vector<EngineTick> engines;
  bool has_view = false;
  game::View view;                 // what the game showed when it began
  // What the game showed with each tick, and when (the clock's seconds): the player view (core/film.h PlayedView).
  struct Seen {
    double seconds = 0;
    game::View view;
  };
  std::vector<Seen> views;
  // The director's own vehicles (plugin/vehicles.h ids) the person sat in: each was let go for them to
  // drive, and the film has to put it back where it belongs.
  std::vector<uint64_t> freed;
  // Of the vehicles somebody played sat in and those followed, the wrecks: burnt out before it ended, or drowned. Of two for
  // one vehicle the last counts: it drowned, and was blown up after that.
  struct Wrecked {
    natives::Entity car;
    double seconds = -1;   // of the clock, when it blew up; below 0: it was one when it came into view, or it sank
  };
  std::vector<Wrecked> wrecked;
  // The vehicles the person was in, and somebody who goes with them: when the game had each, on the clock (core/vehicle_there.h).
  struct HadVehicle {
    natives::Entity car;
    VehicleThere there;
  };
  std::vector<HadVehicle> had;
  // The explosions near the person or the picture, of any kind a film can have, whoever's (core/world_blasts.h): the clock's
  // seconds.
  std::vector<RecordedBlast> blasts;
  // The map's own things that moved or stood near a lead (core/world_things.h): the clock's seconds.
  std::vector<RecordedThing> world_things;
  // Loose mission/script props and elevator cabs recorded as pose paths (core/thing_ways.h).
  std::vector<ThingWay> thing_ways;
  // The world's doors that moved near them or were passed (core/world_doors.h): the clock's seconds.
  std::vector<RecordedDoor> world_doors;
  // The hour and the weather (core/recorded_sky.h): the clock's seconds.
  RecordedSky sky;
  // The world wind & moving gust-field state (core/recorded_wind.h): the clock's seconds.
  RecordedWind wind;
  // Interactive vegetation branch-bone transforms & damage state (core/vegetation_track.h): the clock's seconds.
  std::vector<RecordedVegetation> vegetation;
  // Surface-specific wheel FX, skid marks, ped stains, and vehicle dirt (core/wheel_fx.h).
  std::vector<RecordedWheelFx> wheel_fx;
  std::vector<RecordedPedStains> ped_stains;
  std::vector<RecordedVehicleDirt> vehicle_dirt;
  // Which of the map's pieces and insides were switched on (core/place_state.h): the clock's seconds. Null: not read.
  std::shared_ptr<const PlaceRecord> place;
  // The others around (Other), each from the tick it was first seen.
  std::vector<Other> others;
  // Seen around, but never followed as there were too many at the time.
  size_t missed_vehicles = 0;
  size_t missed_people = 0;
  // Of the people among them those of a mission (core/story.h), and those who came within kToldWithin (core/recorded_scene.h) with no
  // place for them, the nearest first: where they were then, and the clock's second.
  struct Unfollowed {
    uint64_t model = 0;
    float away = 0;
    float at[3] = {};
    double seconds = 0;
    int story = kOfTheStreet;   // core/story.h
  };
  std::vector<Unfollowed> unfollowed;
  // From when on the recording was full (kMostSamples), on the samples' clock, and who was not followed for that; below 0: never.
  double full_from = -1;
  size_t full_missed = 0;
  size_t gave_way = 0;   // how often one gave its place to one much nearer
  size_t gave_way_vehicles = 0;   // of those, vehicles
  // Vehicles near with nobody at the wheel that were not followed; those police stood by, and of these the ones whose engine did
  // not run, or the game did not say so.
  size_t nobody_in = 0, police_by = 0, police_by_off = 0;
  // The damage of the vehicles among them, and of those the person was in.
  std::vector<VehicleDamage> damage;
  // Whom the person aimed at or shot at, and who fought them: followed from that tick on, however many others there are.
  std::vector<natives::Entity> fought;
  // The gun, each tick on foot (GunTick).
  std::vector<GunTick> gun;
  // How the bodies of the person's character and of the people around moved (plugin/body_capture.h).
  body_capture::Captured movement;
  // Entity caps active when this recording ran (core/recorded_scene.h).
  RecordingBudget budget;
};

// Adds the recorder's step to the script tick. Before script_tick::Install.
void Init();
// A new recording, empty.
void Begin();
// Prunes samples older than `cutoff_s` (game_clock::FrameSeconds) while preserving active baseline appearances,
// spells, and vehicle metadata for rolling retroactive recording. Returns approximate scene RAM bytes.
size_t PruneBefore(double cutoff_s);
// Non-destructive snapshot of the active recording from `from_s` onward (including body tracks, world things,
// thing ways, doors, sky, and place state) without stopping capture.
Played Snapshot(double from_s);
// Ends it and gives what was recorded; nothing more is sampled.
Played End();

struct State {
  bool on = false;
  double elapsed = 0;      // since it began, as the game counted (plugin/game_clock.h): what the timer shows
  uint64_t ticks = 0;      // ticks of the game's scripts during it
  size_t body = 0;         // samples of the person's character so far
  size_t car = 0;          // samples of the vehicle it was in
  size_t others = 0;       // others around followed so far
};
State Get();

}  // namespace gta6d::record
