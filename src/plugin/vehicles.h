#pragma once
#include "core/wheel_sample.h"

// The film's vehicles in the game: the ones this director made.
//
// A vehicle is asked for from any thread and made on the game's script thread over some frames
// (plugin/spawn.h). Once it is there it is made the director's own, put over its mark, let down
// on its wheels and then held where it came to rest. Places are in the director's space
// (plugin/game.h), headings in radians; a mark is the ground under the vehicle's middle.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/car_tune.h"
#include "core/city_back.h"
#include "core/left_behind.h"
#include "core/vehicle_damage.h"
#include "core/vehicle_kinds.h"
#include "core/vehicle_parts.h"
#include "core/vehicle_switches.h"
#include "plugin/natives.h"

namespace gta6d::vehicles {

struct Vehicle {
  uint64_t id = 0;            // the director's own number for it, never used twice
  uint64_t tag = 0;           // what the asker gave with it (the film's item)
  uint64_t ask = 0;           // the number Make gave the ask it was made for; 0 for one that was adopted
  std::string model;          // the model's name, such as "banshee"
  uint32_t preset = 0;        // the version put on it; 0 for the model as it comes
  natives::Entity entity;
  float mark[3] = {};         // the ground under its middle, where the director keeps it
  float heading = 0;
  float position[3] = {};     // where the game has its origin now
  float lift = 0;             // how far its origin rests above its mark, measured when it landed
  float length = 0, width = 0;   // the model's box, metres; 0 when the game did not say
  float floor = 0;            // how far its origin is over its box's floor; 0 when the game did not say
  bool settled = false;       // it is held now (not falling onto its mark)
  bool landed = false;        // it came to rest on its wheels there; false: it was stood there exactly
  bool hung = false;          // it could not fall there (the world stood, or the camera was far): stood there till it can
  bool visible = true;
  bool engine = false;        // its engine runs
  bool there = false;         // the game still has it
  bool of_the_game = false;   // the game's own, which the person drove (Adopt)
  bool wrecked = false;       // blown up (Wreck): the game's physics have it, or the rows of its recording (Going::wreck)
  // What it has, read once it is there (kit_known): a bit a door (core/vehicle_switches.h's numbers), a roof that
  // comes down.
  bool kit_known = false;
  uint8_t doors_had = 0;
  bool convertible = false;
};

// How the asks went.
struct Making {
  bool can = false;           // the game's scripts run and this build can make vehicles
  size_t waiting = 0;         // asked for and not made yet
  uint64_t serial = 0;        // counts finished asks
  bool failed = false;        // the last one failed
  std::string note;
  uint64_t tag = 0;           // the last one's
};

// Adds the vehicles' step to the script tick. Before script_tick::Install, and after actors::Init
// (which steps the spawner). Reads the list of kinds the plugin carries (data/vehicles.txt).
void Init();
// Adds the step that takes the vehicles along their drives. After fly::Init, whose step moves the film on.
void InitDrives();
// The kinds the picker offers (core/vehicle_kinds.h ParseVehicleList).
const std::vector<VehicleKind>& Kinds();
// Asks for a vehicle of this model with the ground under its middle at `mark`. Returns at once;
// asks are made in turn, one at a time. `tag` comes back with it (List, State). A `ghost` is made out of the
// scene (SetGhost): stood on its mark and held, hidden and hitting nothing, with no drop.
// `look`: the parts it is to have (core/vehicle_parts.h), fitted once it is made; none: the game's own pick,
// which LookOf has once it is read. `asked`: the ask's own number, for Failed. `paint`, with no look asked for: parts
// put on over the game's own pick, which are in what LookOf has. `plain`: its colours are its paints' alone, so they
// go on over a black coat and look the same each time it is made (core/car_paint.h).
bool Make(const std::string& model, uint32_t preset, const float mark[3], float heading, uint64_t tag, std::string* error,
          bool ghost = false, const std::vector<VehiclePart>& look = {}, uint64_t* asked = nullptr,
          const std::vector<VehiclePart>& paint = {}, bool plain = false);
Making State();
// Whether one near the camera was let go to fall onto its mark and is not down yet: with the world standing, a film has to
// run it until then.
bool Falling();
// On the script thread: those that hung are let go again where they can fall now.
void LetFall();
std::vector<Vehicle> List();
bool Find(uint64_t id, Vehicle* out);
// Whether this entity of the game's is one of the director's vehicles.
bool Owns(const natives::Entity& entity);
// Whether it is out of sight for good or on its way there: sunk, leaving the film, or a wreck of the film's.
bool OutOfSight(const natives::Entity& entity);
// Whether the person's character has sat in this vehicle of the game's since the plugin came, or it is one of those made
// again (its `model` near where one was last seen; `place` as game::Where has it). Never to be deleted: see Sink.
bool SatIn(const natives::Entity& entity, uint64_t model, const float place[3]);
// On the script thread: the director's vehicle this one of the game's stands in (`box`: its size 0 when the game does not say), 0
// for none. The person's to drive is met by what it drives into. `driven`: somebody is at its wheel. `touches`: the game says they
// touch; else their boxes say it (core/city_back.h StandsInAFilms).
uint64_t Meets(const natives::Entity& entity, const SolidBox& box, bool driven, bool* touches);
// Where the director's vehicles are that something of the game's may stand in. Nothing here asks the game.
void Footings(std::vector<FilmsFooting>* out);
// How the director has this one now, and whether it has one so still, or is to make it again (core/city_back.h IsTheSameStay).
FilmsStay StayOf(uint64_t id);
bool Keeps(const FilmsStay& was);
// On the script thread. What stood in it is gone: one that could not come to rest on its wheels there is let down again (LetFall),
// and one still on its way down at once, a few times (core/vehicle_fall.h FallsAgain).
void LandAgain(uint64_t id);
// Why this ask (Make's `asked`) made no vehicle, told once; false when it did, or is still to be made. `late`: spawn::Ticket's.
bool Failed(uint64_t ask, std::string* note, uint32_t* late = nullptr);
// The box of a model as the game has it, in metres (its length, its width, how far its origin is
// over its floor), without making one. On the script thread, waiting for it; false with the reason.
bool Size(const std::string& model, float* length, float* width, float* floor, std::string* error);
// A new mark: it is carried there and, once the mark stays, let down on its wheels and held again.
bool Move(uint64_t id, const float mark[3], float heading);
bool SetVisible(uint64_t id, bool visible);
// Its look as the game has it (paint, livery, roof...; core/vehicle_parts.h): false until it has been read
// (some frames after it is made or adopted) and while parts asked for are still being fitted. Not for a wreck.
bool LookOf(uint64_t id, std::vector<VehiclePart>* look);
// What is on it of the version of its model that it was made in (core/worn_version.h VersionComesOn). `came`: something is;
// `whole`: nothing more is to come; `may_come`: nothing is, and it is looked for yet. One that was made in none is whole.
struct VersionNow {
  bool came = false, whole = true, may_come = false;
};
VersionNow VersionOn(uint64_t id);
// Reads its look once more, a moment from now, unless it is about to be: LookOf has the old one until then.
void ReadLookAgain(uint64_t id);
// Fits the parts of `look` on it, as the game's mod shop does: what is in a slot off, the part on, checked some
// frames later and tried again where it did not take. Nothing for the look it was last asked for. `version_adds`: the look is
// of a time before the vehicle was made in its version, and what that brought into the slots of an emergency vehicle (a light
// bar) stays on though the look has nothing there.
bool SetLook(uint64_t id, const std::vector<VehiclePart>& look, bool version_adds = false);
// On the script thread, each tick the place is loaded: a second livery layer lately put on is taken off and put on again, some
// times. The first in a run of the game goes on before its picture is in memory: the game says it is on and never draws it, and
// a two-tone sedan, tan with a black top, was all black (seen 2026-12-24). Nothing the game says tells the two apart.
void FitLayersAgain();
// ... and once more now, before a video's pictures.
void AskLayersAgain();
// One that is there is still to be fitted, or fitted again.
bool LooksToCome();
// Its switches (headlights, doors, cabin light, siren, roof; core/vehicle_switches.h): told to the game on the next
// tick, what changed only; open doors are opened again now and then, as the game lets them swing. Nothing for the
// switches it has already been told. A wreck is not switched.
bool SetSwitches(uint64_t id, const VehicleSwitches& switches);
// What the game was last told; false before anything was.
bool SwitchesOf(uint64_t id, VehicleSwitches* switches);
// On the script thread: a vehicle's look read now (one of the game's, a recording's passer-by).
std::vector<VehiclePart> ReadLook(const natives::Entity& vehicle);
// ... and which version of its model it is (core/worn_version.h), a preset; 0 for the plain one. `look`: read in this tick.
uint32_t ReadVersion(const natives::Entity& vehicle, uint64_t model, const std::vector<VehiclePart>& look);
// ... which doors it has, a bit each (core/vehicle_switches.h), and how far those (`had`) are open now. False when the game
// did not say.
uint8_t DoorsHad(const natives::Entity& vehicle);
bool ReadDoors(const natives::Entity& vehicle, uint8_t had, DoorsOpen* doors);
// Blows the vehicle up (EXPLODE_VEHICLE, as Kerosene's src/sandbox.cpp does): with `seen` the game's own blast
// and its sound, without it a silent one that only leaves the wreck (the playhead put past an Explode cue).
// A wreck is the game's from then on: no mark holds it, and no drive but one that says it is a wreck's (Going::wreck). It cannot
// be made whole: Remove it and make another. False for no such vehicle.
bool Wreck(uint64_t id, bool seen);
// On the script thread: a wreck that was taken along is the game's again, and goes on as it went.
void LetWreckGo(uint64_t id);
// On the script thread: a wreck, or one the world blew up, lies still where it is, or where it was last told to be (Going::wreck),
// and is met by nothing, while another is made in its place; and is the film's again.
void HoldWreck(uint64_t id, bool held);
// On the script thread: whether one that the game's physics have lies by now, and neither flies nor rolls.
bool WreckRests(uint64_t id);
// Out of the scene without leaving it (a passer-by of a recording outside its take, core/recorded_scene.h):
// not drawn and met by nothing; and back, drawn as SetVisible has it. Held where it is only by its drive:
// the director has it stand (Go, not moving) while it is out. A wreck, which has none, is frozen meanwhile.
bool SetGhost(uint64_t id, bool gone);
// Where a vehicle is on a drive at one moment: its origin, its turn as the game has it (nose up,
// leaning, heading; radians), how fast it goes (metres a second, the director's axes) and how fast its
// heading turns (radians a second).
struct Going {
  double scene_seconds = 0;
  std::shared_ptr<const void> track;   // the drive itself: another one once somebody has changed it
  // Where the drive has it now, and the speeds that take it through the game's next frame (core/drive_plan.h StepAlong).
  float place[3] = {};
  float turn[3] = {};
  float velocity[3] = {};
  float spin = 0;
  // The spin of its whole attitude, about the game's axes, and whether it is taken along by that (core/whole_turn.h): what
  // leans, rears up or flies. A car keeps the lean and the rise its springs give it.
  float turning[3] = {};
  bool whole = false;
  bool flies = false;
  bool taken = false;   // recorded, on the ground (core/drive_hold.h DriveClear)
  // How fast its rotors turn, 0 (its engine off) to 1 (core/drive_plan.h RotorSpeed); -1 leaves them to the
  // game. Also while the film stands.
  float rotor = -1;
  float travel = 0;   // cumulative signed forward metres along the drive (for direct wheel spin)
  WheelSample wheels{};
  bool burnout = false;
  // False while the film stands: the vehicle is stood there exactly and held. True: it is given the
  // speed that takes it there and left to the game's physics, so its wheels turn and its springs work.
  bool moving = false;
  // Whether the drive itself goes at this moment. A film that plays while the drive stands (before it
  // sets off, between two drives, after its end) lets the vehicle arrive and then holds it, as when the
  // film stands: left to the game there it comes to rest, and a vehicle at rest takes no velocity.
  bool rolling = false;
  // The world stands while the film runs: a video's picture is made (core/exact_step.h). It is put exactly where the
  // drive has it, and left to go.
  bool shown = false;
  // In a scene of the game (core/scene_clock.h InAScene), whose lens has its place by the world: it is put where the drive has it
  // in every tick, also as high and as leaning. Left to its springs a bus went up and down by centimetres before a lens two metres
  // from somebody in it.
  bool staged = false;
  // A boat: the game anchors one far from the camera, which then takes no speed (core/drive_hold.h
  // kDriveAnchoredShare): it is put along its drive tick by tick while that lasts.
  bool afloat = false;
  // How far its front wheels are turned for the drive's curve, -1 (full right) to +1 (full left)
  // (core/drive_plan.h TrackSteering); posted as its steering while it goes (plugin/steering.h).
  float steer = 0;
  // How far its doors, bonnet and boot are open, when the recording says (core/door_track.h). Those switched by hand
  // (SetSwitches) stay as they were switched.
  bool has_doors = false;
  DoorsOpen doors;
  DoorRatios door_ratios;
  bool doors_move = false;   // the film runs and the world with it, also at another speed, where `moving` is false
  // The tyres as the recording has them now, when it says anything of them, and the game's note of how damaged the vehicle
  // was when that began (Drive::condition, Drive::found); 0: none.
  bool has_tyres = false;
  TyresBurst tyres;
  bool has_windows = false;    // ... and which of its windows are broken, of them those that just broke
  uint16_t windows = 0, windows_now = 0;
  int condition = 0;
  DamageLook found;
  // It is a wreck, and these are the rows its recording has of it (core/wreck_lead.h): it is put there in every frame of the
  // game's. Of all the others only its speeds, `moving` and `rolling` count.
  bool wreck = false;
};
// Steering a drive's front wheels: the sign the game takes TrackSteering's +1 with, 0 for none (car steering).
void SetSteering(float sign, bool follow = false, float gain = 1.0f);
float Steering();
// Where the film is, each tick it has the scene, on the script thread: seconds, whether it plays with the world, and whether
// it runs at all, at whatever speed. The damage a vehicle took while it played goes when it is put back to before that came
// (core/vehicle_damage.h).
void FilmAt(double seconds, bool plays, bool runs);
// On the script thread: a vehicle a plugin before this one left in the game with its tyres held, or without its shield
// (core/left_behind.h).
void GiveTyresBack(const natives::Entity& entity, bool tyres, bool shield);
// ... or with the film's siren, radio or horn on.
void SirenOff(const natives::Entity& entity);
// One of them is still being made whole for where the film is, or has a tyre to be put flat.
bool MendsToCome();
// How far one that was made has come: its look is on, and so is the damage its recording began with (once it is on its drive).
struct LooksNow {
  bool look = false, damage = false;
  bool layer = false;   // its second livery layer is not to go on again now (FitLayersAgain)
};
LooksNow HowItLooks(uint64_t id);
// The vehicle is on a drive from now on: no longer held on its mark, it is taken along the places
// given, one with every tick of the game (the latest one stays until the next). Move ends it.
bool Go(uint64_t id, const Going& going);
// On the script thread: how fast the game has an entity go (metres a second; -1 when it does not say), and a
// vehicle's forward speed set as a drive sets it (car push).
float SpeedOf(const natives::Entity& entity);
void ForwardSpeed(const natives::Entity& entity, float speed);
// The person's to drive: no longer held, its brake off and its engine startable, until Move or Go.
bool Release(uint64_t id);
// Whether the game is the person's own: the director's camera is off and no take is recorded. One of the film's vehicles whose
// wheel they take then is lent to them (core/lent_car.h), theirs to drive as after Release.
void PersonPlays(bool plays);
// On the script thread, as the film has its things again: every one lent is back on its mark, or on its drive with the next Go.
void TakeBack();
// Puts a ped on one of its seats at once (-1 the driver's).
bool Seat(uint64_t id, const natives::Entity& ped, int seat);
// On the script thread: the person's character out of this vehicle and beside it, when it sits in it (one
// of the film's people has the seat). True when it was in it. The vehicle is one the character sat in
// from then on (it is never deleted).
bool PersonOut(uint64_t id);
// The same for a game-owned vehicle (e.g. a hidden recorded script vehicle the player is still seated in). Script thread.
bool PersonOutEntity(const natives::Entity& entity);
// How fast its drive has it go at this moment, over the ground or off it, metres a second: 0 when the film stands,
// when it is on no drive, and for one that is not the director's.
float DriveSpeed(uint64_t id);
// A vehicle of the game's that the person drove becomes one of the director's (a recording's,
// core/recording.h): kept by the game from now on, not held anywhere until Go or Move. `lift`: how far
// its origin rests over the ground. It is never taken out of the game by the director: Remove and the
// plugin's leaving only let it go, but for one that is `wrecked`, burnt out: Remove takes it away. Returns its id; the id it
// has when it is the director's already.
uint64_t Adopt(const natives::Entity& entity, const std::string& model, uint32_t preset, uint64_t tag, float lift, bool wrecked = false);
// The model's box as the game has it: its length, its width, and how far its origin is over its floor, in metres. False when
// it does not say. Script thread.
bool BoxOf(uint64_t model, float* length, float* width, float* floor);
// How far a model's origin is over its lowest point, as the game has the model; 0 when it does not say. Script thread.
float FloorOf(uint64_t model);
// The director's vehicle this entity is; 0 for none.
uint64_t IdOf(const natives::Entity& entity);
// How a drive goes, for the commands' state.
struct Driven {
  bool on = false;
  bool moving = false;
  float off = 0;        // metres between where it is and where the drive has it, at the last tick
  float worst = 0;      // the most that was while it moved, since the drive began
  float speed = 0;      // metres a second along the ground, measured from its places
  int placed = 0;       // ticks it was put along its drive since the drive began (the game took no speed from it)
  bool left = false;    // the game leaves it standing: it was put along its drive in the last tick
  int shown_put = 0;    // pictures it was put on its drive for, on its way (the game's physics had left it a little off)
  // The last tick of the film's it was put anywhere in, as game_clock::Ticks counts, and where: the picture made then has it
  // there.
  uint64_t put_tick = 0;
  float put[3] = {0, 0, 0};
  float put_heading = 0;
};
Driven DriveOf(uint64_t id);
// Takes the vehicles that are on drives along, for this tick: by the director once it has said where they go, before its camera:
// one that is put on its drive takes who is in it along at once, and a camera on their eyes is where they are only after that. In
// a tick the film was left out of it is a step of its own.
void DriveOnNow();
// Writes the last ticks of the drives into the log, one line each (what was done, how far off, the
// drive's speed, the game's speed before and after), and forgets them. How many there were: none the first time, from which
// on they are kept.
int LogTheTrace();
bool SetEngine(uint64_t id, bool on);
bool SetRadio(uint64_t id, bool on);
bool SetHorn(uint64_t id, bool on);   // core/horn_told.h
void Tune(uint64_t id, CarTune tune, bool preview = false);
// Batched state sync: equivalent to SetSwitches + Tune + SetEngine + SetRadio + SetHorn under a single lock.
bool SyncState(uint64_t id, const VehicleSwitches& switches, CarTune tune, bool engine, bool radio, bool horn);
// Exact predicted end-of-frame render pose for a driven vehicle (origin + applied velocity * step_dt when moving
// unfrozen under physics, or exact frozen origin/turn when paused/stationary). Used by HoldAlong & HoldOnTheSeat
// so carried actors match the car at render time with zero 1-frame phase lag or frame-time jitter. Script thread.
bool RenderPose(uint64_t id, float origin[3], float turn[3], double coming = -1);
void HideAt(const float from[3], const float to[3]);
int HideResult();
// Takes it out of the game. Done on a later tick: one made less than two seconds ago waits. `at_once`, on the script thread: the
// next picture is without it.
bool Remove(uint64_t id, bool at_once = false);
// An ask not yet made is dropped. False when there is none with this tag.
bool Forget(uint64_t tag);
// Takes every vehicle out, on the script thread, waiting for it (the plugin is leaving). Those it could not take
// out (the game's scripts stood) are added to `left`, for the next plugin (core/left_behind.h): never one the
// character sat in, nor the game's own the person drove.
void RemoveAllNow(std::vector<LeftEntity>* left);

}  // namespace gta6d::vehicles
