#include "plugin/vehicles.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

#include <kinhook/core/memory.hpp>

#include "core/asks_at_once.h"
#include "core/car_paint.h"
#include "core/drive_hold.h"
#include "core/lent_car.h"
#include "core/model_key.h"
#include "core/packed_resource.h"
#include "core/parked_cars.h"
#include "core/radio_told.h"
#include "core/horn_told.h"
#include "core/siren_told.h"
#include "core/stand_step.h"
#include "core/vehicle_fall.h"
#include "core/vehicle_shop.h"
#include "core/worn_version.h"
#include "core/whole_turn.h"
#include "core/wreck_motion.h"
#include "plugin/actors.h"
#include "plugin/damage.h"
#include "plugin/fly.h"
#include "plugin/film_rooms.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/game_image.h"
#include "plugin/games_cars.h"
#include "plugin/log.h"
#include "plugin/mod_shop.h"
#include "plugin/physics_rest.h"
#include "plugin/rotors.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"
#include "plugin/steering.h"
#include "plugin/wheel_feed.h"

namespace gta6d::vehicles {
namespace {

using natives::Args;
using natives::Call;

constexpr uint64_t kSetEntityAsMissionEntity = 0xF7D1A79123E63D77ull;
constexpr uint64_t kSetEntityInvincible = 0x3BD903475A3C78C9ull;
constexpr uint64_t kSetVehicleOnGroundProperly = 0xFE1F80AD8D9CCCDAull;
constexpr uint64_t kSetVehicleEngineOn = 0x3465D18749B305EBull;
constexpr uint64_t kSetVehicleBurnout = 0x72108D977846C5D0ull;   // (vehicle, on): triggers burnout rev & tire screech audio on 1.0.2.1
constexpr uint64_t kApplyVehiclePresetByHash = 0x6641A3E95C5A9BCFull;   // (vehicle, preset): Kerosene's vehpresets.cpp
constexpr uint64_t kSetVehicleHandbrake = 0x3B1668EF6E41AE51ull;
constexpr uint64_t kSetVehicleForwardSpeed = 0x60ED09180606D50Bull;   // (vehicle, metres a second, false)
constexpr uint64_t kGetModelDimensions = 0x2FAB58182347222Aull;         // (model's key, min*, max*): Kerosene's spooner.cpp
constexpr uint64_t kGetEntityRotation = 0x3CD34B701F635079ull;
constexpr uint64_t kSetEntityRotation = 0x0121BBE16337CEB2ull;
constexpr uint64_t kIsEntityInWater = 0x53BB98DC221A3EDAull;   // (entity): as Kerosene's src/vehicles.cpp asks it
constexpr uint64_t kIsEntityTouchingEntity = 0xB3C37BDC65DCFB59ull;   // (entity, entity) -> bool: Kerosene's sandbox.cpp
constexpr uint64_t kExplodeVehicle = 0x13A896288A231261ull;   // (vehicle, audible, invisible, culprit): Kerosene's sandbox.cpp
// A vehicle's switches (core/vehicle_switches.h): letilav0/VISE's trainer (MIT, plugins/vise-menu/src/trainer.cpp),
// binary-verified on 1.0.2.1, as it calls them. Kerosene has none of these.
constexpr uint64_t kSetVehicleDoorOpen = 0x5B98DBEDAAF31C6Dull;      // (vehicle, door 0..5, loose, instantly)
constexpr uint64_t kSetVehicleDoorsShut = 0xA4EE0DA55B00329Bull;     // (vehicle, instantly)
constexpr uint64_t kSetVehicleLights = 0x6AD351829D60F5F1ull;        // (vehicle, 1 off / 2 on)
constexpr uint64_t kSetVehicleFullbeam = 0x9408EC238C9C66B2ull;      // (vehicle, on)
constexpr uint64_t kSetVehicleInteriorLight = 0x0A0EB658A09199B2ull; // (vehicle, on)
// Verified GTA VI 1.0.2.1 indicator lights, searchlight, and low-grip drift natives:
constexpr uint64_t kSetVehicleIndicatorLights = 0x1561A233A564614Aull; // (vehicle, int 0=right/1=left, bool on)
constexpr uint64_t kSetVehicleSearchlight = 0x656F4E4D7BF52DB0ull;     // (vehicle, bool on, bool ai, bool force)
constexpr uint64_t kSetVehicleReduceGrip = 0x70E8DE0B9AD8EDB8ull;      // (vehicle, bool reduceGrip, bool driftFlag)
// Its siren (core/siren_told.h): the lights and the wail, the wail with nobody at the wheel, and a mute that leaves the lights.
constexpr uint64_t kSetVehicleSiren = 0x1B9107B9A2DDFF65ull;         // (vehicle, on)
constexpr uint64_t kSetSirenWithNoDriver = 0x4691430DE010F97Cull;    // (vehicle, on)
constexpr uint64_t kMuteVehicleSiren = 0xA8F21F3C1960BF50ull;        // (vehicle, muted)
constexpr uint64_t kHoldVehicleHorn = 0x73018455AC002583ull;         // (vehicle, milliseconds)
constexpr uint64_t kStopVehicleHorn = 0xF11E7CCD193A47CCull;         // (vehicle)
constexpr uint64_t kDoesVehicleHaveDoor = 0x668E1BDBC2DA5019ull;     // (vehicle, door) -> bool
// These three as the game's image has them (1.0.2.1): each finds its door as kDoesVehicleHaveDoor does, and they read, set
// and clear the one ratio that kSetVehicleDoorOpen sets.
constexpr uint64_t kGetVehicleDoorOpen = 0x098A5D55219FEBD4ull;      // (vehicle, door) -> float, 0 shut to 1 wide open
constexpr uint64_t kSetVehicleDoorControl = 0x457EB1302A80EF14ull;   // (vehicle, door, 0, how far): where it goes to
constexpr uint64_t kSetVehicleDoorShut = 0xE02F15F695C3DB46ull;      // (vehicle, door, instantly)
constexpr uint64_t kIsVehicleAConvertible = 0x4393C2F18484220Cull;   // (vehicle, false) -> bool
constexpr uint64_t kLowerConvertibleRoof = 0x2B04D92D74EB602Dull;    // (vehicle, instantly)
constexpr uint64_t kRaiseConvertibleRoof = 0x7B979FB614C5499Eull;    // (vehicle, instantly)
// A vehicle's look is mod items in slots (core/vehicle_parts.h), as Kerosene's src/vehcustom.cpp and vehshop.cpp
// call them: the item in a slot (vehicle, slot) -> item, 0 for none, the slot back when it cannot say; one put
// on (vehicle, item, false); one taken off (vehicle, item).
constexpr uint64_t kPartIn = 0x5F92584040AFFA8Bull;
constexpr uint64_t kFitPart = 0xF8D9720AB9633C40ull;
constexpr uint64_t kRemovePart = 0xBAF45734DD937C4Eull;

// A vehicle is put this far over its mark and let down: its origin is somewhere between its floor
// and its roof, which no native says. Where it comes to rest is then its `lift`.
constexpr float kDropFrom = 1.0f;
constexpr float kDropAgain = 0.15f;   // over where it rested before, once that is known
constexpr int kMostDrops = 2;
// A drop takes the world's time and the game's physics: with the world standing (a paused film), or this far from the
// camera, a vehicle hangs where it was let go. The height it hung at was taken for the one it rests at, and it floated
// 15 cm up for good, on its drives too (2026-12-22). When it is down: core/vehicle_fall.h.
constexpr int kMostWait = 120;           // frames: cap when world stands or floor is unknown
constexpr int kMostWaitWithFloor = 90;   // frames: cap when model floor height is already known
constexpr float kFallsWithin = 150.0f;   // metres
constexpr int kLetFallTimes = 2;         // near the camera, before one that hangs even there is left
// A drop went wrong when the vehicle came to rest further than this from its mark along the ground
// (it slid off something), leaning more than this (it lies on its side: seen 2026-12-15 with one
// made where a parked car stood), or at a height its model cannot rest at. It is then stood on its
// mark exactly, upright, whatever is there.
constexpr float kSlid = 0.3f;
constexpr float kMeetsWithin = 60.0f;   // metres from it: what is farther off stands in none (Meets), where a size is not known
constexpr float kTouchesWithin = 2.0f;  // ... and more than their sizes reach, where both are
constexpr float kStillAtItsStart = 1.0f;   // ... that one with a drive may be from it and still count as standing there
constexpr float kSameGround = 1.5f;     // metres in height between two that stand on one ground
constexpr float kLeaning = 0.35f;     // radians
constexpr float kRestGuess = 0.6f;    // an origin's height over the ground when nothing says it
constexpr float kAfloatLeast = 0.02f; // the least a boat's origin is held over the water's still surface
// Frames it is left to the game's physics before it is held: once VehicleFall sees it actually land and stand still
// for kStillFor (0.25 s), settle after kMinSettleFrames instead of forcing a full kSettleFrames wait.
constexpr int kMinSettleFrames = 10;
constexpr int kSettleFrames = 45;
// A vehicle made less than this many frames ago is not taken out yet: the game goes on setting a new
// one up for a while (the sibling game crashed on vehicles removed within half a second).
constexpr int kMatureFrames = 60;
// A vehicle whose mark changes (it is dragged in the picture: a new mark every frame) is carried to
// each mark held, at the height it rests at, and let down only when the mark has stood still for this
// many frames. Let down at every mark, it was thrown about by its own moves and came to rest a
// third of a metre off the last one (2026-12-15).
constexpr int kDropAfter = 10;
// A part fitted shows in its slot a moment later (Kerosene checks it 0.4 s after): the slots are read again
// this many frames after a fit, and what did not take is fitted again, this many times at most. A vehicle
// made with the game's own pick is read this long after it came, its version (a preset) on by then.
constexpr int kLookCheckFrames = 15;
constexpr uint32_t kLayerSlot = 0x46268FEEu;    // Livery Layer 2, a mask over the livery
constexpr int kLayerRounds = 2;                 // times it goes on again, and how long after each other (ms)
constexpr ULONGLONG kLayerEveryMs = 40000;
constexpr int kLookTries = 3;
constexpr int kCoatFrames = 40;   // from a coat to the paints over it (core/car_paint.h): half a second was enough
// The film's look is fitted this many frames after the vehicle came, not in the frame it came: fitted then, the
// vehicle never lit its headlights afterwards, whatever it was told (seen 2026-12-17 on two Carbonizzares of the
// film, each remade after a plugin swap; the same model made without its look, or given it a moment later, lit).
constexpr int kLookFitAfterFrames = 10;

struct Ask {
  std::string model;
  uint32_t preset = 0;
  float mark[3] = {};
  float heading = 0;
  uint64_t tag = 0;
  uint64_t number = 0;  // its own: a film's item may ask for another vehicle while this one is made
  bool ghost = false;   // made out of the scene (Make)
  std::vector<VehiclePart> look;
  std::vector<VehiclePart> paint;   // for one with no look asked for
  bool plain = false;               // Make
  uint32_t ticket = 0;              // spawn::AskVehicle ticket; 0 while waiting in queue
  uint64_t given_at = 0;            // GetTickCount64 when sent to spawn::AskVehicle
};

struct SmokePuff {
  int handle = 0;
  natives::Vec3 origin{};
  double born = -1;
  float strength = 0;
};

struct Kept {
  Vehicle vehicle;
  CarTune tune;
  static constexpr int kSmokeLayers = 4;
  int smoke[kSmokeLayers * 2] = {};
  SmokePuff trail[8] = {};
  natives::Vec3 last_patch[2] = {};
  float last_slip = 0;
  double next_puff = -1;
  int puff_index = 0;
  int smoke_setting = 0;
  double smoke_time = -1;
  bool preview = false;
  double last_flash = -10, last_sample = -1;
  float last_speed = 0;
  float last_along = 0;
  double last_along_time = -1.0;
  int rotor_ticks = 0;    // since its rotors were first turned for its flight
  bool rotors_stopped = false;   // its engine is off for as long as its flight has them stand
  bool steered = false;   // its wheels were turned by its drive and are not straight again yet
  int made_at = 0;        // the frame it came
  int put_at = -1;        // the frame it was last put over its mark; -1 once it is held
  // How high over its mark it was let go for its drop, and how often since it was last carried: one that
  // hangs there when the drop should be over did not fall, and is dropped again.
  float let_go = 0;
  int drops = 0;
  VehicleFall fall;       // since then (core/vehicle_fall.h)
  bool pushed_off = false;   // its last drop ended beside its mark: something stands there (Meets)
  int let_fall = 0;       // how often it was let go again after it hung (LetFall), since it was last carried
  FallsAgain met;         // ... and after what stood in it was hidden (LandAgain)
  int sunk_at = -1;       // the frame it was hidden and sunk at, on its way out of the game; -1 before
  int drop_at = -1;       // the frame it is to be let down at, while it is carried; -1 otherwise
  bool leave = false;     // to be taken out once it is old enough
  bool driven = false;    // on a drive (Go) or the person's (Release, Adopt): not held on its mark
  bool adopted = false;   // the game's own, which the person drove: let go, never taken out
  bool engine_known = true;   // Vehicle::engine is what the game was told last; false: not told since it was adopted
  bool sat = false;       // the person's character has sat in it: the game keeps it (see Sink), never deleted
  bool ghost = false;     // out of the scene (SetGhost)
  bool lent = false;      // the person's to drive in their own game, until TakeBack (core/lent_car.h)
  bool lent_drives = false;   // ... from a drive the film has it on
  bool was_lent = false;      // ... and back since, its damage not looked at yet
  bool stood = false;         // ... from where it had come to rest: there, for the mark and heading it had then
  float stood_at[3] = {}, stood_turn[3] = {}, stood_mark[3] = {}, stood_heading = 0;
  bool has_going = false;
  bool new_going = false;  // `going` was given since the last tick
  float untold = 0;        // the world's seconds since it was
  bool burnout = false;
  Going going;
  float given = 0;        // the speed it was given a tick ago, while it is driven
  DriveLoss loss;         // what the game made less of it
  bool was_moving = false;
  int arriving = 0;       // ticks since its drive stopped under a film that plays on
  bool as_is = false;     // held as it came to rest out of a drive, for the place and turn below
  float as_is_place[3] = {};
  float as_is_turn[3] = {};
  bool stay_held = false; // held frozen at stay_place/stay_turn (DriveHold::Put or Stay)
  float stay_place[3] = {};
  float stay_turn[3] = {};
  // Exact render-time pose prediction for HoldAlong / HoldOnTheSeat after TakeAlong runs.
  DriveClear clear;       // held on its drive while pieces of the map come in round it
  bool has_render_pose = false;
  bool render_moving = false;
  float render_origin[3] = {};
  float render_turn[3] = {};
  float render_vel[3] = {};
  float render_spin[3] = {};
  float wheel_angles[kSampledWheels] = {};
  double wheel_time = -1.0;
  WheelSlip slip;         // of its driven wheels in a burnout nothing recorded the wheels of
  int put_so = 0;         // DriveTick::put_so, and the attitude that was
  float put_turn[3] = {};
  float last[3] = {};     // where it was a tick ago, while it is driven
  bool has_last = false;
  Driven drive;
  // Its look: the one asked for (none: the game's pick), the frame its slots are next read at (-1: not again),
  // how often it has been fitted, and what was read.
  std::vector<VehiclePart> want_look;
  std::vector<VehiclePart> paint;   // to go on over the game's pick; `painted` once it has
  bool painted = false;
  bool plain = false;
  uint32_t coat = 0;                // the factory paint put on under the others, 0 for none, and the paints it set
  bool coat_read = false;
  std::vector<VehiclePart> coat_sets;
  std::vector<VehiclePart> unsaid;  // what was fitted in the slots the game never reads back (SlotReadsBack)
  int look_at = -1;
  int look_tries = 0;
  VersionComesOn version;           // its version's own parts are still to come: no look is fitted or read until then
  uint64_t version_next = 0;        // ... and none came: from this GetTickCount64 on it is looked at again
  bool version_adds = false;        // SetLook
  bool look_again = false;          // ReadLookAgain: nothing is said of it
  bool look_known = false;
  bool paints_refused = false;      // its version has no place for the look's paints (PaintOnNone): not asked for again
  bool preset_coat_tried = false;   // CoatToOpenPaint was tried once for this preset vehicle
  bool paints_unlocked = false;     // mod_shop::UnlockSlots was attempted for this preset vehicle's paint slots
  // Its second livery layer goes on again (FitLayersAgain): so many times yet, next from this GetTickCount64 on; and while
  // it is off for that, the frame it goes back on at (-1: it is not off).
  int layer_rounds = 0;
  ULONGLONG layer_next = 0;
  int layer_at = -1;
  std::vector<VehiclePart> look;
  WreckMotion wreck;      // how it moves by the world's time, once it is blown up
  int wreck_said = 0;
  bool wreck_held = false;   // it is held where it lies (TakeWreckAlong, HoldWreck)
  // Its switches (core/vehicle_switches.h): the ones asked for, the ones the game was last told (none yet: told
  // false), and the frame they are next told at (-1: nothing to tell).
  VehicleSwitches want_switches;
  VehicleSwitches told_switches;
  SirenTold siren;
  bool want_radio = false;
  RadioTold radio;
  bool want_horn = false;
  HornTold horn;
  bool switches_told = false;
  int switches_at = -1;
  // What the game was told of each door for the recording (core/door_track.h), while it is told anything.
  bool doors_played = false;
  bool doors_checked = false;
  DoorTold doors_told[kVehicleDoors];
  float doors_ratio[kVehicleDoors] = {-1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f};
  // Its damage (core/vehicle_damage.h). `found`: it came with whatever happened to it, and is no measure of whole.
  DamageWatch damage;
  bool damage_watched = false, found = false;
  bool damage_left = false;   // it was watched until the film or the person had it no more
  bool to_mend = false;    // for where the film is; `to_wash` its bullet holes only
  bool to_wash = false;
  bool mend_put_off = false;   // ... and said that it waits for the film to stand
  int mend_at = -1;        // the frame it was told to be whole; -1: it is
  DamageFrom noted;        // the condition its recording began with (Going::condition), once that is on it
  int damage_from = 0;     // the frame its damage is looked at from again
  // Its tyres, held while it is on a drive whose recording says which burst.
  TyreKeeper tyres;
  int tyres_at = 0;        // the frame of their last tick; not before `tyres_from`
  int tyres_from = 0;
  bool burst_looked = false;    // how damaged it was before one was told to burst while the film stood
  DamageLook before_burst;
  WindowKeeper windows;         // those its recording has broken, once they are
};

// How hard a vehicle that is off its drive is pulled back to it, and when it is put on it at once, let arrive or held
// instead: src/core/drive_hold.h.

std::mutex g_mutex;           // everything below
std::vector<Kept> g_fleet;
std::vector<Ask> g_asks;      // pending and in-flight vehicle spawns (nearest to camera launched first, concurrently)
// Fast lock-free idle gates for Step, DriveOn, KeepWreckMotion, and read queries when fleet/asks/sunk are empty.
std::atomic<bool> g_has_fleet{false};
std::atomic<bool> g_has_work{false};     // !g_fleet.empty() || !g_asks.empty() || !g_sunk.empty()
std::atomic<bool> g_has_wrecks{false};   // any Kept in g_fleet has vehicle.wrecked
std::atomic<bool> g_can_set{false};
struct CachedBox {
  float length = 0, width = 0, floor = 0;
};
std::unordered_map<uint64_t, CachedBox> g_box_cache;   // script thread only: model hash -> Dimensions
void UpdateFleetFlagsLocked();
// Up to 3 fast vehicle spawns at once (6 total in-flight when slow distant models take > 1 s) so one distant
// or slow vehicle never blocks the rest of the film's fleet behind it.
constexpr AsksAtOnce kVehiclesAsked{3, 6};
Making g_making;
uint64_t g_asked = 0;         // the asks so far: the last one's number
struct Failure {
  std::string why;
  uint32_t late = 0;   // spawn::Ticket::late
};
std::map<uint64_t, Failure> g_failures;   // by the ask's number: why it made nothing
CarsSatIn g_sat_in;           // what the person's character has sat in (NoteTheCharactersCars)
std::vector<VehicleKind> g_kinds;             // set once, in Init
uint64_t g_ids = 0;
int g_frame = 0;
bool g_persons_game = false;  // PersonPlays
int g_film_frame = -1000;     // the last one the film said where it is in (FilmAt), and whether it ran
bool g_film_runs = false;

bool NearTheView(const Vehicle& vehicle) {
  const fly::State view = fly::Get();
  float at[3] = {};
  if (view.flying) std::copy(view.position, view.position + 3, at);
  else if (!game::Where(game::Player(), at, nullptr)) return true;
  return std::hypot(at[0] - vehicle.mark[0], at[2] - vehicle.mark[2]) <= kFallsWithin;
}

// Upright and turned to its heading, with its origin `over` its mark.
void Stand(Vehicle* vehicle, float over) {
  const float place[3] = {vehicle->mark[0], vehicle->mark[1] + over, vehicle->mark[2]};
  // The game's rotation: about x, about y, and the heading about its up axis, z.
  natives::Vec3 turn;
  turn.z = vehicle->heading;
  Call(kSetEntityRotation, Args().E(vehicle->entity).V(turn).I(2).B(true));
  game::PutOrigin(vehicle->entity, place, vehicle->heading);
  for (int i = 0; i < 3; ++i) vehicle->position[i] = place[i];
}

void Drop(Kept* kept) {
  Vehicle& vehicle = kept->vehicle;
  const float rest = vehicle.lift > 0 ? vehicle.lift : vehicle.floor;
  kept->stay_held = false;
  // Beyond kFallsWithin (150 m), Falling() does not run the world and physics does not settle the car;
  // stand it immediately at its known floor/lift height as `hung` so PlayWaitsForTheScene (350 m) and
  // KeepDrives are not blocked for hundreds of frames. LetFall() will drop static cars once the camera nears.
  if (!NearTheView(vehicle) && rest > 0) {
    game::Freeze(vehicle.entity, true);
    Stand(&vehicle, rest);
    vehicle.landed = false;
    vehicle.hung = true;
    vehicle.settled = true;
    kept->put_at = -1;
    kept->drop_at = -1;
    return;
  }
  game::Freeze(vehicle.entity, false);
  kept->let_go = rest > 0 ? rest + kDropAgain : kDropFrom;
  ++kept->drops;
  kept->fall.Begin(kept->let_go);
  vehicle.hung = false;
  Stand(&vehicle, kept->let_go);
  Call(kSetVehicleHandbrake, Args().E(vehicle.entity).B(true));
  Call(kSetVehicleOnGroundProperly, Args().E(vehicle.entity).B(false).I(0).B(false));
  vehicle.settled = false;
  kept->put_at = g_frame;
  kept->drop_at = -1;
}

// Carried to its mark: held there at the height it rests at, to be let down when the mark stays.
void Carry(Kept* kept) {
  Vehicle& vehicle = kept->vehicle;
  const float rest = vehicle.lift > 0 ? vehicle.lift : vehicle.floor;
  kept->met = {};
  kept->stay_held = false;
  if (kept->ghost) {
    // Out of the scene nothing holds it up: stood there and held, as one that is made so (Step).
    game::Freeze(vehicle.entity, true);
    Stand(&vehicle, rest > 0 ? rest : kRestGuess);
    vehicle.settled = true;
    kept->put_at = kept->drop_at = -1;
    return;
  }
  if (!(rest > 0)) {
    Drop(kept);   // nothing says where its origin rests: only a drop finds out
    return;
  }
  game::Freeze(vehicle.entity, true);
  Stand(&vehicle, rest);
  vehicle.settled = false;
  kept->put_at = -1;
  kept->drops = 0;
  kept->let_fall = 0;
  vehicle.hung = false;
  kept->drop_at = g_frame + kDropAfter;
}

// The drop is over: held where it came to rest, or stood on its mark when the drop went wrong.
void Hold(Kept* kept) {
  Vehicle& vehicle = kept->vehicle;
  kept->stay_held = false;
  const natives::Vec3 turn = Call(kGetEntityRotation, Args().E(vehicle.entity).I(2)).Vector();
  const float along = std::hypot(vehicle.position[0] - vehicle.mark[0], vehicle.position[2] - vehicle.mark[2]);
  const float lift = vehicle.position[1] - vehicle.mark[1];
  kept->pushed_off = false;
  const bool leaning = !(std::fabs(turn.x) < kLeaning && std::fabs(turn.y) < kLeaning);
  // A boat floats where the water holds it, which its floor does not say: a Como's origin is 0.68 m over its
  // floor and floated from 0.10 m under the still surface (its mark) to 0.18 m over it, as the waves had it
  // (2026-12-16).
  const bool afloat = Call(kIsEntityInWater, Args().E(vehicle.entity)).Bool();
  const bool height_wrong = afloat ? !(lift > -1.0f && lift < 2.5f)
                            : vehicle.floor > 0 ? std::fabs(lift - vehicle.floor) > 0.5f
                                                : !(lift > 0.0f && lift < 2.5f);
  // It hangs where it was let go: the game did not let it fall (every other Banshee made right after a
  // reload stood 6 cm over where it rests, 2026-12-16, and came down those 6 cm when its drive began).
  // Or the world stood before it was down: what it hangs at then is no height to keep either.
  if (!kept->fall.fell() || !kept->fall.Over()) {
    if (kept->fall.Over() && kept->drops < kMostDrops && NearTheView(vehicle)) {
      Drop(kept);
      return;
    }
    // It cannot fall here now: stood at the height its model says, until it can (LetFall). How high it rests stays unknown.
    game::Freeze(vehicle.entity, true);
    Stand(&vehicle, vehicle.lift > 0 ? vehicle.lift : vehicle.floor > 0 ? vehicle.floor : kRestGuess);
    vehicle.landed = false;
    vehicle.hung = true;
    vehicle.settled = true;
    kept->put_at = -1;
    log::Line("vehicles: vehicle %llu hung where it was let go (%.1f s of the world's time): stood on its mark until it can fall",
              static_cast<unsigned long long>(vehicle.id), kept->fall.seconds());
    return;
  }
  if (leaning || along > kSlid || height_wrong) {
    const float rest = vehicle.lift > 0 ? vehicle.lift : vehicle.floor > 0 ? vehicle.floor : kRestGuess;
    log::Line("vehicles: vehicle %llu did not land on its mark (%.2f m off, %.2f m up, leaning %.2f %.2f%s): stood there",
              static_cast<unsigned long long>(vehicle.id), along, lift, turn.x, turn.y, afloat ? ", afloat" : "");
    game::Freeze(vehicle.entity, true);
    Stand(&vehicle, rest);
    vehicle.landed = false;
    kept->pushed_off = along > kSlid;
  } else {
    // A lift is known once it is over 0 (Vehicle::lift): one that floats lower is held a little higher.
    vehicle.lift = afloat ? std::max(lift, kAfloatLeast) : lift;
    vehicle.landed = true;
    game::Freeze(vehicle.entity, true);
    if (along > 0.02f) {
      // Back over its mark, at the height and with the lean it came to rest with.
      const float place[3] = {vehicle.mark[0], vehicle.position[1], vehicle.mark[2]};
      game::PutOrigin(vehicle.entity, place, vehicle.heading);
      vehicle.position[0] = vehicle.mark[0];
      vehicle.position[2] = vehicle.mark[2];
    }
  }
  vehicle.settled = true;
  kept->put_at = -1;
}

// The model's box around its origin, in metres; false when the game gives nothing usable.
bool Dimensions(uint64_t model, float* length, float* width, float* floor) {
  if (model == 0) return false;
  if (const auto it = g_box_cache.find(model); it != g_box_cache.end()) {
    *length = it->second.length;
    *width = it->second.width;
    *floor = it->second.floor;
    return true;
  }
  alignas(16) float low[8] = {}, high[8] = {};
  const natives::Result result = Call(kGetModelDimensions, Args().U(model).U(reinterpret_cast<uint64_t>(low)).U(reinterpret_cast<uint64_t>(high)));
  // The game's axes: x across, y along, z up.
  const float w = high[0] - low[0], l = high[1] - low[1], h = high[2] - low[2];
  const auto usable = [](float v) { return std::isfinite(v) && v > 0.05f && v < 100.0f; };
  if (!result.ok || !usable(w) || !usable(l) || !usable(h)) return false;
  *length = l;
  *width = w;
  *floor = -low[2];
  if (g_box_cache.size() < 2048) g_box_cache.emplace(model, CachedBox{l, w, -low[2]});
  return true;
}

void Done(bool failed, const std::string& note, const Ask& ask, uint32_t late = 0) {
  g_making.failed = failed;
  g_making.note = note;
  g_making.tag = ask.tag;
  ++g_making.serial;
  if (!failed) return;
  if (ask.tag) g_failures[ask.number] = {note.empty() ? std::string("the game made none") : note, late};
  log::Line("vehicles: no vehicle: %s", note.c_str());
}

// The list as it came inside the plugin's file (src/ui/assets.rc).
std::string PackedList() {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&PackedList), &own)) {
    return {};
  }
  return LoadTextResource(own, L"VEHICLES");
}

float Wrapped(float radians) {
  while (radians > 3.14159265f) radians -= 6.28318531f;
  while (radians < -3.14159265f) radians += 6.28318531f;
  return radians;
}

// The part of a velocity along the vehicle's nose, given as the vehicle's own speed before the whole
// velocity is: the game's physics take that from a vehicle at rest too, where a velocity alone is lost
// (a car with nobody in it, pushed at 8 m/s by SET_ENTITY_VELOCITY, stood; SET_VEHICLE_FORWARD_SPEED
// rolled it 13 m before its own brake stopped it, 2026-12-16).
// True when a recorded wheel sample actually contains non-zero angular velocity (e.g. burnout/wheelspin),
// so zeroed samples from stationary/scripted cars never disable Forward() or brake the wheels to 0 rad/s.
bool HasActiveWheelSpin(const WheelSample& w) {
  if (!w.valid) return false;
  for (int i = 0; i < kSampledWheels; ++i) {
    if (std::isfinite(w.omega[i]) && std::fabs(w.omega[i]) > 0.5f) return true;
  }
  return false;
}

void Forward(const natives::Entity& entity, const float velocity[3], float heading) {
  const float along = -std::sin(heading) * velocity[0] - std::cos(heading) * velocity[2];
  Call(kSetVehicleForwardSpeed, Args().E(entity).F(along).B(false));
}

constexpr uint64_t kGetEntitySpeed = 0x5ACC207E04945AEFull;         // (entity): metres a second

std::atomic<float> g_steer_sign{1.0f};
std::atomic<bool> g_steer_follow{true};
std::atomic<float> g_steer_gain{1.0f};

// The last ticks of the drives as they went, for `car trace`: what was done (DriveHold), how far the
// vehicle was from its drive, the drive's speed along the nose, and the game's speed for the vehicle
// before it was given one and after.
struct Traced {
  uint64_t vehicle = 0;
  int frame = 0;
  int what = 0;
  float off = 0;
  float along = 0;
  float before = 0;
  float after = 0;
  float ahead = 0;   // the vehicle from where its drive has it: along the drive's nose, to its side, up
  float aside = 0;
  float up = 0;
  float steer = 0;   // the drive's steering, and the game's after it (-9 unread)
  float wheels = -9;
  float step = 0;     // the world's seconds since the tick before
  float turned = 0;   // its heading from the drive's, radians
  float leans = 0;    // its nose and its side from the drive's, radians
};
std::vector<Traced> g_trace;
bool g_tracing = false;   // from the first time it is asked for: what is read for it alone is not read before
constexpr size_t kTraceTicks = 900;

// One tick of a drive: the vehicle is where the drive has it, or on its way there. `passed`: the world's seconds since the
// tick before, which the game has moved it by.
void TakeAlong(Kept* kept, float passed) {
  Vehicle& vehicle = kept->vehicle;
  if (!kept->new_going && kept->going.moving) {
    // The film's tick was left out in this frame (the editor had its lock), the world's is not: on along the drive as it
    // was told, any frame no script ran in with it. Told nothing for longer, nobody drives it.
    Going& on = kept->going;
    kept->untold += passed;
    if (on.whole) {
      float heading = 0;
      DriveGoesOn(on.place, &heading, on.velocity, on.turning[2], passed);
      TurnOn(on.turn, on.turning, passed);
    } else if (Tumbles(on.turn)) {
      const float by[3] = {on.turning[0] * passed, on.turning[1] * passed, on.turning[2] * passed};
      float turned[3];
      TurnedBy(on.turn, by, turned);
      for (int i = 0; i < 3; ++i) {
        on.turn[i] = turned[i];
        on.place[i] += on.velocity[i] * passed;
      }
    } else {
      DriveGoesOn(on.place, &on.turn[2], on.velocity, on.spin, passed);
    }
    if (kept->untold > kDriveUntoldAtMost) on.moving = on.rolling = false;
  }
  const bool by_the_film = kept->new_going;
  kept->new_going = false;
  const Going& going = kept->going;
  const natives::Entity entity = vehicle.entity;
  // Fast path: when paused/frozen and pose is unchanged, skip redundant Origin/Turn natives on 29 of 30 frames.
  if (!going.moving && !kept->was_moving && !g_tracing && (static_cast<uint64_t>(g_frame) + vehicle.id) % 30 != 0) {
    const auto same_as = [&](const float p[3], const float t[3]) {
      for (int i = 0; i < 3; ++i) {
        if (std::fabs(going.place[i] - p[i]) >= 0.001f || std::fabs(Wrapped(going.turn[i] - t[i])) >= 0.0005f) return false;
      }
      return true;
    };
    if ((kept->as_is && same_as(kept->as_is_place, kept->as_is_turn)) ||
        (kept->stay_held && same_as(kept->stay_place, kept->stay_turn))) {
      kept->drive.moving = false;
      kept->drive.left = false;
      return;
    }
  }
  float at[3] = {};
  float turn[3] = {};
  const bool read = game::Origin(entity, at) && game::Turn(entity, turn);
  if (read) {
    const float off = std::hypot(at[0] - going.place[0], at[1] - going.place[1], at[2] - going.place[2]);
    kept->drive.off = off;
    if (going.moving && kept->was_moving) kept->drive.worst = std::max(kept->drive.worst, off);
    if (kept->has_last && passed > 0.001f) kept->drive.speed = std::hypot(at[0] - kept->last[0], at[2] - kept->last[2]) / passed;
    for (int i = 0; i < 3; ++i) kept->last[i] = at[i];
    kept->has_last = true;
    if (kept->was_moving && (going.whole || !Tumbles(turn))) {
      kept->loss.Learn(at, turn[2], game_clock::LastRan(), going.whole ? turn : nullptr);
    }
  }
  kept->drive.moving = going.moving;
  DriveTick tick;
  tick.film_moves = going.moving;
  tick.drive_rolls = going.rolling;
  tick.was_taken = kept->was_moving;
  tick.read = read;
  tick.across = read ? std::hypot(at[0] - going.place[0], at[2] - going.place[2]) : 0.0f;
  tick.up = read ? std::fabs(at[1] - going.place[1]) : 0.0f;
  const bool over = Tumbles(going.turn) || (read && Tumbles(turn));
  const bool tumbles = over && !going.whole;   // what is followed by its whole attitude is so at any of them
  // One with its nose far up is off by the turn that is left to make, not by what its heading says.
  const bool steep = going.whole && std::fabs(going.turn[0]) > kRearedUp;
  if (read) {
    float lies[3];
    TurnBetween(turn, going.turn, lies);
    tick.leans = over ? std::hypot(lies[0], lies[1], lies[2]) : std::hypot(lies[0], lies[1]);
    tick.turned = tumbles ? tick.leans : going.whole ? lies[2] : Wrapped(going.turn[2] - turn[2]);
  }
  tick.arriving = kept->arriving;
  tick.as_is = kept->as_is;
  tick.same_pose = kept->as_is;
  for (int i = 0; i < 3 && tick.same_pose; ++i) {
    tick.same_pose = std::fabs(going.place[i] - kept->as_is_place[i]) < 0.001f && std::fabs(Wrapped(going.turn[i] - kept->as_is_turn[i])) < 0.0005f;
  }
  constexpr float kSoStill = 0.01f;   // radians
  for (int i = 0; i < 3; ++i) {
    if (std::fabs(Wrapped(going.turn[i] - kept->put_turn[i])) > kSoStill) kept->put_so = 0;
  }
  tick.put_so = kept->put_so;
  // What the game made of the speed it was given a tick ago: one it leaves standing is put along its drive
  // (core/drive_hold.h, kDriveStandsSpeed).
  float before = -1.0f;
  if (read && going.moving && (kept->was_moving || g_tracing)) {
    const natives::Result speed = Call(kGetEntitySpeed, Args().E(entity));
    if (speed.ok) before = speed.Float();
    tick.stands = kept->was_moving && speed.ok && DriveLeftStanding(before, kept->given, going.afloat);
  }
  tick.drive_speed = std::hypot(going.velocity[0], going.velocity[2]);
  DriveHeld held = DriveHoldOf(tick);
  if (held.what == DriveHold::HoldAsIs && (over || going.staged)) held.what = DriveHold::Put;
  if (going.moving && going.taken && !over) {
    const bool pushed = kept->was_moving && read && tick.across < kDrivePutBackBeyond && DrivePushedUp(tick.up, going.velocity[1]);
    const bool holds = kept->clear.Holds(going.scene_seconds, film_rooms::GroupsShown(), tick.drive_speed, pushed);
    if (pushed) {
      log::Line("vehicles: vehicle %llu was pushed %.2f m off its height at %.2f s of the film: it is held on its drive",
                static_cast<unsigned long long>(vehicle.id), tick.up, going.scene_seconds);
    }
    if (holds) held.what = DriveHold::Put;
  }
  kept->arriving = held.arriving;
  kept->drive.left = held.what == DriveHold::Nudge || (held.what == DriveHold::Start && kept->was_moving);
  const auto seen_there = [&](const float place[3], float heading) {
    if (!by_the_film) return;
    Driven& drive = kept->drive;
    drive.put_tick = game_clock::Ticks();
    std::copy_n(place, 3, drive.put);
    drive.put_heading = heading;
  };
  const auto planted_turn = [](const Vehicle& v, const Going& g, bool flip, float out_turn[3]) {
    std::copy_n(g.turn, 3, out_turn);
    if (g.whole || g.flies || g.afloat || flip) return;
    if (std::fabs(g.turn[0]) >= 0.38f || std::fabs(g.turn[1]) >= 0.38f) return;
    const float rest = v.lift > 0 ? v.lift : v.floor > 0 ? v.floor : 0.55f;
    float ground_y = 0.0f;
    float n[3] = {0.0f, 0.0f, 1.0f};
    if (!game::GroundSurface(g.place, &ground_y, n, g.place[1] + 1.0f)) return;
    if (std::fabs((g.place[1] - rest) - ground_y) > 0.35f || !(n[2] > 0.70f)) return;
    const float h = g.turn[2];
    const float sh = std::sin(h), ch = std::cos(h);
    // Game-space forward = (-sin h, cos h, 0), right = (cos h, sin h, 0).
    const float nf = -sh * n[0] + ch * n[1];
    const float nr = ch * n[0] + sh * n[1];
    const float road_pitch = std::atan2(-nf, n[2]);
    const float road_bank = std::atan2(nr, n[2]);
    const float dp = g.turn[0] - road_pitch;
    const float db = g.turn[1] - road_bank;
    // Only damp subtle flat-road suspension bobbing (< ~4.6 deg off the ground plane); preserve true stair
    // climbs, curb mounts, ramp transitions, and tilted crashes with a smooth blend out and zero snap.
    const float dev = (std::max)(std::fabs(dp), std::fabs(db));
    constexpr float kDampFull = 0.045f, kDampFade = 0.08f;
    if (dev >= kDampFade) return;
    const float blend = dev <= kDampFull ? 1.0f : (kDampFade - dev) / (kDampFade - kDampFull);
    const float damped_p = road_pitch + std::clamp(dp * 0.15f, -0.003f, 0.003f);
    const float damped_b = road_bank + std::clamp(db * 0.15f, -0.004f, 0.004f);
    out_turn[0] = g.turn[0] + (damped_p - g.turn[0]) * blend;
    out_turn[1] = g.turn[1] + (damped_b - g.turn[1]) * blend;
  };

  switch (held.what) {
    case DriveHold::HoldAsIs:
      // As it came to rest: how high it rides and how it leans are the game's physics'. Over the ground, and the way
      // it faces, where the film has it: left as much as 0.25 m off, it stood there for as long as the film did.
      game::Freeze(entity, true);
      {
        const float place[3] = {going.place[0], at[1], going.place[2]};
        const float faces[3] = {turn[0], turn[1], going.turn[2]};
        game::PutOrigin(entity, place, faces[2]);
        game::SetTurn(entity, faces);
        std::copy_n(place, 3, vehicle.position);
        std::copy_n(place, 3, kept->render_origin);
        std::copy_n(faces, 3, kept->render_turn);
        kept->has_render_pose = true;
        kept->render_moving = false;
        seen_there(place, faces[2]);
      }
      kept->as_is = true;
      kept->stay_held = false;
      for (int i = 0; i < 3; ++i) {
        kept->as_is_place[i] = going.place[i];
        kept->as_is_turn[i] = going.turn[i];
      }
      kept->was_moving = false;
      return;
    case DriveHold::StayAsIs:
      if (read) {
        std::copy_n(at, 3, kept->render_origin);
        std::copy_n(turn, 3, kept->render_turn);
        kept->has_render_pose = true;
      }
      kept->render_moving = false;
      kept->stay_held = false;
      kept->was_moving = false;
      return;
    case DriveHold::Put:
      // Exactly there, and held.
      game::Freeze(entity, true);
      {
        float planted[3];
        planted_turn(vehicle, going, tumbles, planted);
        game::SetTurn(entity, planted);
        game::PutOrigin(entity, going.place, planted[2]);
        game::SetTurn(entity, planted);
        std::copy_n(going.place, 3, vehicle.position);
        seen_there(going.place, planted[2]);
        if (kept->put_so++ == 0) std::copy_n(planted, 3, kept->put_turn);
        std::copy_n(planted, 3, kept->stay_turn);
        std::copy_n(planted, 3, kept->render_turn);
      }
      kept->as_is = false;
      kept->stay_held = true;
      std::copy_n(going.place, 3, kept->stay_place);
      std::copy_n(going.place, 3, kept->render_origin);
      kept->has_render_pose = true;
      kept->render_moving = false;
      kept->was_moving = false;
      return;
    case DriveHold::Stay:
      kept->as_is = false;
      kept->stay_held = true;
      std::copy_n(going.place, 3, kept->stay_place);
      std::copy_n(going.place, 3, kept->render_origin);
      kept->has_render_pose = true;
      kept->render_moving = false;
      kept->was_moving = false;
      return;
    case DriveHold::Start:
    case DriveHold::Nudge:
    case DriveHold::Along:
    case DriveHold::Arrive:
      break;
  }
  kept->as_is = false;
  kept->stay_held = false;
  kept->put_so = 0;
  if (!kept->was_moving) {
    game::Freeze(entity, false);
    Call(kSetVehicleBurnout, Args().E(entity).B(kept->burnout));
    Call(kSetVehicleHandbrake, Args().E(entity).B(false));
    kept->drive.worst = 0;
    kept->drive.placed = 0;
  } else if (kept->drive.left) {
    ++kept->drive.placed;
  }
  if (held.what == DriveHold::Start || held.what == DriveHold::Nudge) {
    // Put there with its speed: it sets off, the film was moved, or the game leaves it where it is.
    const bool nudged = held.what == DriveHold::Nudge && !over && !going.staged;
    const float place[3] = {going.place[0], nudged ? at[1] : going.place[1], going.place[2]};
    float planted[3];
    planted_turn(vehicle, going, tumbles, planted);
    const float faces[3] = {nudged ? turn[0] : planted[0], nudged ? turn[1] : planted[1], planted[2]};
    game::SetTurn(entity, faces);
    game::PutOrigin(entity, place, faces[2]);
    game::SetTurn(entity, faces);
    seen_there(place, faces[2]);
    if (!going.burnout && !HasActiveWheelSpin(going.wheels) && !tumbles) Forward(entity, going.velocity, going.turn[2]);
    game::SetVelocity(entity, going.velocity);
    kept->given = std::sqrt(going.velocity[0] * going.velocity[0] + going.velocity[1] * going.velocity[1] + going.velocity[2] * going.velocity[2]);
    DriveTold told;
    std::memcpy(told.velocity, going.velocity, sizeof(told.velocity));
    std::memcpy(told.spin, going.turning, sizeof(told.spin));
    if (!going.whole) told.spin[2] = going.spin;
    game::SetSpin(entity, told.spin);
    std::copy_n(place, 3, kept->render_origin);
    std::copy_n(faces, 3, kept->render_turn);
    std::copy_n(told.velocity, 3, kept->render_vel);
    std::copy_n(told.spin, 3, kept->render_spin);
    kept->has_render_pose = true;
    kept->render_moving = true;
    kept->loss.Forget();
    kept->loss.Told(told, going.place, going.turn[2], going.whole ? faces : nullptr);
  } else if (going.staged) {
    // Staged (cutscene/scripted) vehicles write their exact interpolated transform every game frame,
    // aligning grounded cars to the road surface normal so wheels stay planted on the asphalt.
    float planted[3];
    planted_turn(vehicle, going, tumbles, planted);
    game::Shift(entity, going.place, true);
    game::SetTurn(entity, planted);
    seen_there(going.place, planted[2]);
    kept->loss.Put();
    if (!going.burnout && !HasActiveWheelSpin(going.wheels) && !tumbles) Forward(entity, going.velocity, planted[2]);
    game::SetVelocity(entity, going.velocity);
    kept->given = std::sqrt(going.velocity[0] * going.velocity[0] + going.velocity[1] * going.velocity[1] + going.velocity[2] * going.velocity[2]);
    const float spin[3] = {going.whole ? going.turning[0] : 0.0f, going.whole ? going.turning[1] : 0.0f,
                           going.whole ? going.turning[2] : going.spin};
    game::SetSpin(entity, spin);
    std::copy_n(going.place, 3, kept->render_origin);
    std::copy_n(planted, 3, kept->render_turn);
    std::copy_n(going.velocity, 3, kept->render_vel);
    std::copy_n(spin, 3, kept->render_spin);
    kept->has_render_pose = true;
    kept->render_moving = true;
  } else {
    // Recorded drives run through RAGE's physics/wheel solver (SetVelocity + SetSpin) so all four
    // wheels maintain live ground contact (on_all_wheels == 1), suspension stays planted, engine &
    // burnout audio rev naturally, and native GTA VI burnout smoke emits directly from the tires.
    float planted[3];
    planted_turn(vehicle, going, tumbles, planted);
    const float goes_on = going.shown ? tick.drive_speed * game::SmallestStepNow() : 0.0f;
    // During a burnout, avoid snapping for minor centimetre wheel-spin drift (both live and during
    // video export) so SET_ENTITY_COORDS_NO_OFFSET doesn't reset wheel contact, burnout audio, or
    // GTA VI's native tire burnout smoke accumulation.
    const bool allow_snap = !(going.burnout && tick.across < 0.15f && std::fabs(tick.turned) < 0.05f);
    if (read && allow_snap && DriveShownOff(tick.across, tick.turned, going.shown, goes_on)) {
      const bool near_it = tick.across < kDriveAsIsAcross && !tumbles;
      at[0] = going.place[0];
      at[1] = near_it ? at[1] : going.place[1];
      at[2] = going.place[2];
      const bool as_it_leans = near_it && !steep;
      turn[0] = as_it_leans ? turn[0] : planted[0];
      turn[1] = as_it_leans ? turn[1] : planted[1];
      turn[2] = planted[2];
      game::Shift(entity, at, true);
      game::SetTurn(entity, turn);
      seen_there(at, turn[2]);
      kept->loss.Put();
      ++kept->drive.shown_put;
    }
    const float* is_at = read ? at : going.place;
    const float* lies_so = read ? turn : planted;
    const float* target_turning = (!going.whole && !going.flies && !going.afloat && !tumbles) ? nullptr : going.turning;
    DriveTold told = going.whole ? DriveTellWhole(is_at, lies_so, going.place, going.turn, going.velocity, going.turning, going.flies)
                                 : DriveTell(is_at, lies_so, going.place, planted, going.velocity, going.spin, target_turning);
    if (tumbles) {
      kept->loss.Put();   // no tyre holds it: nothing is learnt, and nothing told on top
    } else if (read) {
      kept->loss.AddTo(&told, turn[2]);
      kept->loss.Told(told, at, turn[2], going.whole ? turn : nullptr);
    }
    if (!going.burnout && !HasActiveWheelSpin(going.wheels) && !tumbles) Forward(entity, told.velocity, read ? turn[2] : planted[2]);
    game::SetVelocity(entity, told.velocity);
    kept->given = std::sqrt(told.velocity[0] * told.velocity[0] + told.velocity[1] * told.velocity[1] + told.velocity[2] * told.velocity[2]);
    game::SetSpin(entity, told.spin);
    std::copy_n(is_at, 3, kept->render_origin);
    std::copy_n(lies_so, 3, kept->render_turn);
    std::copy_n(told.velocity, 3, kept->render_vel);
    std::copy_n(told.spin, 3, kept->render_spin);
    kept->has_render_pose = true;
    kept->render_moving = true;
  }
  // The front wheels turned with the drive's curve (a vehicle without the game's control inputs is left as it is).
  // The game adds what is posted to the wheels' angle each tick (the drive's -0.02 to -0.5 ran a Banshee's wheels to
  // full lock in 20 ticks, 2026-12-17), so what is posted is how far they are from the drive's (follow, gain 1: within
  // 0.03 of it through two bends). A boat or an aircraft has no steering here (its steer stays 0, and is not posted).
  const float sign = g_steer_sign.load(std::memory_order_relaxed);
  if (sign != 0.0f && !going.afloat && (going.steer != 0.0f || kept->steered)) {
    float wheels = 0;
    const bool follow = g_steer_follow.load(std::memory_order_relaxed);
    if (!follow) {
      steering::Set(entity, sign * going.steer);
    } else if (steering::Read(entity, &wheels)) {
      steering::Set(entity, g_steer_gain.load(std::memory_order_relaxed) * (sign * going.steer - wheels));
    }
    kept->steered = going.steer != 0.0f || std::fabs(wheels) > 0.01f;
  }
  if (g_tracing && going.moving) {
    Traced traced;
    traced.vehicle = vehicle.id;
    traced.frame = g_frame;
    traced.step = passed;
    traced.what = static_cast<int>(held.what);
    traced.off = kept->drive.off;
    traced.along = -std::sin(going.turn[2]) * going.velocity[0] - std::cos(going.turn[2]) * going.velocity[2];
    traced.before = before;
    traced.steer = sign * going.steer;
    steering::Read(entity, &traced.wheels);
    if (read) {
      const float dx = kept->last[0] - going.place[0], dz = kept->last[2] - going.place[2];   // before it was put
      const float c = std::cos(going.turn[2]), n = std::sin(going.turn[2]);
      traced.ahead = -n * dx - c * dz;
      traced.aside = c * dx - n * dz;
      traced.up = at[1] - going.place[1];
      traced.turned = std::fabs(tick.turned);
      traced.leans = tick.leans;
    }
    const natives::Result speed = Call(kGetEntitySpeed, Args().E(entity));
    traced.after = speed.ok ? speed.Float() : -1.0f;
    if (g_trace.size() >= kTraceTicks) g_trace.erase(g_trace.begin(), g_trace.begin() + kTraceTicks / 3);
    g_trace.push_back(traced);
  }
  kept->was_moving = true;
}

// The person's character out of a vehicle that is about to be taken out of the game, stood beside its
// door; false when they are not in it. The game does not delete a vehicle with its driver in the seat:
// two banshees the person had driven stayed in the car park after reloads while the log said they were
// out (2026-12-15). Setting a ped's place takes it out of its seat at once.
constexpr float kPersonOver = 0.6f;   // the character's middle over a vehicle's origin, both on the same ground
void Beside(const float at[3], float heading, float width, float beside[3]) {
  const float side = std::max(width, 1.5f) * 0.5f + 1.0f;
  beside[0] = at[0] - std::cos(heading) * side;
  beside[1] = at[1] + kPersonOver;
  beside[2] = at[2] + std::sin(heading) * side;
}

// The height of the ground, or of the water over it, under a vehicle at `at`. False when nothing was found there.
bool GroundUnder(const natives::Entity& vehicle, const float at[3], float* floor) {
  constexpr float kDown = 2000.0f;    // metres
  constexpr float kDeepest = -30.0f;  // game::Water gives no surface that is far over the ground it is asked with
  const float under[3] = {at[0], at[1] - kDown, at[2]};
  float hit[3] = {}, water = 0;
  const bool ground = game::Probe(at, under, hit, vehicle, game::kProbeStanding);
  const bool wet = game::Water(at, ground ? std::max(hit[1], kDeepest) : kDeepest, &water);
  if (!ground && !wet) return false;
  *floor = !wet ? hit[1] : !ground ? water : std::max(hit[1], water);
  return true;
}

// Where somebody stands who is let out of a vehicle at `at`, wherever it is by now: on the ground or the water under it when
// that is far down. False when nothing was found there.
constexpr float kFarDown = 3.0f;   // metres
bool StandsUnder(const natives::Entity& vehicle, const float at[3], float stands[3]) {
  constexpr float kFeet = 0.02f;   // metres
  float floor = 0;
  if (!GroundUnder(vehicle, at, &floor)) return false;
  stands[0] = at[0];
  stands[1] = at[1] - floor > kFarDown ? floor + kFeet : at[1] + kPersonOver;
  stands[2] = at[2];
  return true;
}

bool StandThePersonBeside(const natives::Entity& vehicle, float width) {
  const natives::Entity player = game::Player();
  if (!player.valid() || !vehicle.valid() || !(game::VehicleOf(player) == vehicle)) return false;
  float at[3] = {}, turn[3] = {}, beside[3] = {};
  if (!game::Origin(vehicle, at)) return false;
  game::Turn(vehicle, turn);
  Beside(at, turn[2], width, beside);
  // Out of one that is in the air they would fall: on the ground under it.
  if (float under[3] = {}; StandsUnder(vehicle, at, under) && under[1] < at[1]) std::copy_n(under, 3, beside);
  game::LetGoFromSeat(player, false);
  game::Put(player, beside, turn[2]);
  games_cars::PutOut(vehicle);
  log::Line("vehicles: the person stands beside the vehicle");
  return true;
}

// How far under its place a vehicle is put on its way out of the game, and how many frames before it is
// deleted: one hidden and sunk in the tick it was deleted in stood where it was, in the picture (2026-12-16).
//
// A vehicle the person's character has sat in is the character's car to the game, which saves it and makes
// it again when it is gone: deleted, it was back at its place within four to nine seconds, with its
// colours and a new handle, three times in a row (2026-12-16; GET_PLAYERS_LAST_VEHICLE names it until the
// delete, RESET_PED_LAST_VEHICLE and SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER false change nothing, and the
// game went down in a hang two minutes after the third delete). So such a vehicle is never deleted: it
// is sunk and stays in the game, out of sight and held (see Kept::sat).
constexpr float kSunk = 80.0f;
constexpr int kSunkFrames = 45;
constexpr DWORD kSunkMs = 1500;

void TellRadio(const natives::Entity& vehicle, int tell) {
  if (tell >= 0) game::SetRadio(vehicle, tell != 0);
}
void TellHorn(const natives::Entity& vehicle, int tell) {
  if (!kHorns || tell < 0) return;
  if (tell) Call(kHoldVehicleHorn, Args().E(vehicle).I(HornTold::kHeldMs));
  else Call(kStopVehicleHorn, Args().E(vehicle));
}
void TellSiren(const natives::Entity& vehicle, const SirenTell& tell) {
  if (tell.muted >= 0) Call(kMuteVehicleSiren, Args().E(vehicle).B(tell.muted != 0));
  if (tell.siren >= 0) Call(kSetVehicleSiren, Args().E(vehicle).B(tell.siren != 0));
  if (tell.alone >= 0) Call(kSetSirenWithNoDriver, Args().E(vehicle).B(tell.alone != 0));
}

// Out of sight, and who sits in it not: the game hides them with it. The film's people leave their seats only after this, and would
// stay unseen in the vehicle made in its place.
void HideAlone(const natives::Entity& vehicle) {
  std::vector<natives::Entity> seen;
  const int places = std::clamp(game::PlacesOn(game::ModelOf(vehicle)), 2, 32);
  for (int seat = -1; seat < places - 1; ++seat) {
    const natives::Entity rider = game::InSeat(vehicle, seat);
    if (rider.valid() && game::Shown(rider)) seen.push_back(rider);
  }
  game::Show(vehicle, false);
  for (const natives::Entity& rider : seen) game::Show(rider, true);
}

// The first half of a vehicle of the fleet's going: out of sight, held far under its place.
void Sink(const natives::Entity& vehicle) {
  float at[3] = {};
  if (!game::Origin(vehicle, at)) return;
  HideAlone(vehicle);
  // One that stays in the game would be heard. It can be started again.
  Call(kSetVehicleBurnout, Args().E(vehicle).B(false));
  Call(kSetVehicleEngineOn, Args().E(vehicle).B(false).B(true).B(false));
  TellSiren(vehicle, {0, 0, 0});
  TellRadio(vehicle, 0);
  TellHorn(vehicle, 0);
  game::Freeze(vehicle, true);
  // Nothing can hit it either: one that stays in the game (Kept::sat) was brought back up to its drive's
  // place by the drive's own hold in the ticks before the plugin went, unseen and solid, and the next car
  // made there was thrown about by it whenever the camera was near (2026-12-16). A sunk vehicle is not
  // taken along any more (Step), and this is the second lock on that door.
  game::Collides(vehicle, false);
  at[1] -= kSunk;
  game::PutOrigin(vehicle, at, 0);
}

// Those that stay in the game sunk, once the fleet has forgotten them: one the character sat in, and one of the game's own
// that burnt out while the film has a whole one in its place. Each is the game's to give back: made whole again, or put
// somewhere else (at the character's death for instance), it is in sight and solid again (KeepSunk).
struct SunkCar {
  natives::Entity entity;
  uint64_t model = 0;
  float stood[3] = {}, heading = 0;   // before
  float sunk[3] = {};
  bool burnt = false;
};
std::vector<SunkCar> g_sunk;

void UpdateFleetFlagsLocked() {
  const bool fleet = !g_fleet.empty();
  g_has_fleet.store(fleet, std::memory_order_release);
  g_has_work.store(fleet || !g_asks.empty() || !g_sunk.empty(), std::memory_order_release);
  const bool wrecks = fleet && std::any_of(g_fleet.begin(), g_fleet.end(), [](const Kept& k) { return k.vehicle.wrecked; });
  g_has_wrecks.store(wrecks, std::memory_order_release);
}

void SinkForGood(const natives::Entity& entity, bool burnt) {
  SunkCar one;
  one.entity = entity;
  one.model = game::ModelOf(entity);
  one.burnt = burnt;
  game::Origin(entity, one.stood);
  float at[3];
  if (!game::Where(entity, at, &one.heading)) return;
  Sink(entity);
  if (game::Origin(entity, one.sunk)) g_sunk.push_back(one);
}
void RememberSunk(const natives::Entity& entity, const float stood[3], float heading) {
  SunkCar one;
  one.entity = entity;
  one.model = game::ModelOf(entity);
  one.heading = heading;
  std::copy_n(stood, 3, one.stood);
  if (game::Origin(entity, one.sunk)) g_sunk.push_back(one);
}
void ShowAgain(const natives::Entity& entity) {
  game::Collides(entity, true);
  game::Show(entity, true);
  game::Freeze(entity, false);
}
// `leaving`: the plugin goes, and nobody looks after them any more: the burnt ones lie where they burnt out.
void KeepSunk(bool leaving) {
  constexpr float kElsewhere = 5.0f;
  for (size_t i = 0; i < g_sunk.size();) {
    const SunkCar one = g_sunk[i];
    float at[3];
    const bool there = game::Exists(one.entity) && game::ModelOf(one.entity) == one.model && game::Origin(one.entity, at);
    const bool moved = there && std::hypot(at[0] - one.sunk[0], at[1] - one.sunk[1], at[2] - one.sunk[2]) > kElsewhere;
    const bool back = there && !moved && one.burnt && (leaving || !game::BurntOut(one.entity));
    if (there && !moved && !back) {
      ++i;
      continue;
    }
    if (back) {
      const float over[3] = {one.stood[0], one.stood[1] + (leaving ? 0.0f : 0.3f), one.stood[2]};
      game::PutOrigin(one.entity, over, one.heading);
    }
    if (there) {
      ShowAgain(one.entity);
      games_cars::Release(one.entity);
      log::Line("vehicles: a car that was sunk is in sight again: %s", moved ? "the game has put it somewhere else" : leaving ? "the Director goes" : "the game has made it whole");
    }
    g_sunk.erase(g_sunk.begin() + static_cast<ptrdiff_t>(i));
  }
}

std::atomic<int> hide_result{0};

// The game can replace a car after the player drives it. Never hide the
// replacement if it belongs to the new shot or somebody is sitting in it.
bool OutsideCar(const natives::Entity& car) {
  if (!car.valid() || !game::Exists(car) || !game::IsVehicle(car) || game::VehicleOf(game::Player()) == car) return false;
  for (const auto& kept : g_fleet) if (kept.vehicle.entity == car) return false;
  const int places = std::clamp(game::PlacesOn(game::ModelOf(car)), 2, 32);
  for (int seat = -1; seat < places - 1; ++seat)
    if (game::InSeat(car, seat).valid()) return false;
  return true;
}

natives::Entity ProbeCar(const float* from, const float* to) {
  uint64_t hit[2] = {};
  float at[3];
  if (!game::Probe(from, to, at, {}, game::kProbeStanding, hit)) return {};
  return {hit[0], hit[1]};
}

void RecoverCar(const Vehicle& old) {
  const auto* p = old.position;
  const float top[] = {p[0], p[1]+2.f, p[2]}, bottom[] = {p[0], p[1]-1.f, p[2]};
  const auto car = ProbeCar(top, bottom);
  float at[3];
  if (!OutsideCar(car) || game::ModelOf(car) != ModelKey(old.model) || !game::Origin(car, at) ||
      std::hypot(at[0]-p[0], at[2]-p[2]) > 1.5f || std::fabs(at[1]-p[1]) > 1.f) return;
  Sink(car);
  log::Line("vehicles: retired replacement for %s", old.model.c_str());
}

// Kerosene sandbox.cpp, core particle effects. Each handle belongs to this
// vehicle. Stop emission but let particles already in the world dissipate.
constexpr uint64_t kRemoveParticlesInRange = 0x359DC497784A6FA1ull;
void ReleaseSmoke(int& handle) {
  if (handle > 0) Call(0xF774ECC4DD68F0C5ull, Args().I(handle).B(false));
  handle = 0;
}
void StopSmoke(Kept& k, bool clear_cloud = false) {
  bool had = false;
  for (auto& handle : k.smoke) {
    if (handle > 0) had = true;
    ReleaseSmoke(handle);
  }
  for (auto& puff : k.trail) {
    if (puff.handle > 0) had = true;
    ReleaseSmoke(puff.handle);
  }
  if (clear_cloud && (had || k.last_slip > 0) && k.vehicle.there) {
    Call(kRemoveParticlesInRange, Args().V(game::ToGame(k.vehicle.position)).F(12.0f));
  }
  k.last_slip = 0;
  k.next_puff = -1;
  k.puff_index = 0;
  k.smoke_time = -1;
}

constexpr uint32_t kSmokeCore = 0xc27bfea1u;
constexpr uint64_t kSetPtfxLoopedEvolution = 0x4F05327FC98B0C76ull;  // (handle, nameHash, amount)

void ApplyBurnoutEvolutions(int handle, float amount) {
  if (handle <= 0) return;
  static const uint32_t kEvos[] = {
      Joaat("speed"), Joaat("slip"), Joaat("temp"), Joaat("temperature"),
      Joaat("burnout"), Joaat("friction"), Joaat("heat"), Joaat("intensity"),
      Joaat("skid"), Joaat("lod"), Joaat("wheel_speed"), Joaat("spin"),
  };
  for (uint32_t hash : kEvos) {
    Call(kSetPtfxLoopedEvolution, Args().I(handle).U(hash).F(amount));
  }
}

void EmitSmoke(int& handle, const natives::Vec3& at, float heading_deg, float scale, float evo = 1.0f) {
  const natives::Vec3 rot{0.0f, 0.0f, heading_deg};
  if (handle) {
    Call(0x36B017C42C5B56A0ull, Args().I(handle).V(at).V(rot));
    ApplyBurnoutEvolutions(handle, evo);
    return;
  }
  // GTA VI's own native tire burnout PTFX in core (zero embers, zero smoke grenades).
  static const uint32_t fx = Joaat("wheel_burnout_hard");
  Call(0x3DCB22ED5EF24F80ull, Args().U(kSmokeCore));
  handle = std::max(0, Call(0x98DF1D7AC33CD18Cull, Args().U(fx).V(at).V(rot).F(scale)
                            .I(0).I(0).I(0).I(0).I(0)).Int());
  if (handle > 0) ApplyBurnoutEvolutions(handle, evo);
}

void LightSmoke(int colour, natives::Vec3 pos, float strength) {
  if (!colour || strength <= 0) return;
  static constexpr int palette[][3] = {{0,0,0},{255,106,12},{25,80,255},{128,22,255},
                                      {22,255,78},{255,14,8},{255,26,130}};
  const auto& rgb = palette[std::clamp(colour, 0, 6)];
  pos.z += .46f;
  Call(0xF206D80B2D261FB3ull, Args().V(pos).I(rgb[0]).I(rgb[1]).I(rgb[2]).F(1.68f).F(strength * 96.f));
}

void TireSmoke(Kept& k) {
  const auto& g = k.going;
  const auto& car = k.vehicle;
  // At stock Performance settings, leave GTA VI's own native burnout tire smoke untouched;
  // only layer extra tire-contact smoke when boosted in the Performance tab.
  if (k.tune.smoke_boost <= CarTune::kStockSmoke || !k.driven || !k.has_going || !g.moving || g.afloat ||
      k.ghost || k.leave || k.sunk_at >= 0 || !car.there || car.wrecked || g.flies) {
    if (k.smoke_time >= 0) StopSmoke(k, true);
    return;
  }
  const double now = g.scene_seconds;
  if (now < k.smoke_time || now - k.smoke_time > .5 || k.smoke_setting != k.tune.smoke_boost) StopSmoke(k, true);
  k.smoke_setting = k.tune.smoke_boost;
  k.smoke_time = now;

  const float heading_deg = g.turn[2] * 57.2957795f;
  for (int i = 0; i < 8; ++i) {
    auto& puff = k.trail[i];
    if (!puff.handle) continue;
    const double age = now - puff.born;
    const float fade = k.tune.SmokeTail(age);
    if (fade <= 0) { ReleaseSmoke(puff.handle); continue; }
    EmitSmoke(puff.handle, puff.origin, heading_deg, 0, fade);
    LightSmoke(k.tune.smoke_light, puff.origin, .18f * puff.strength * fade);
  }

  const float lateral = std::fabs(g.velocity[0]*std::cos(g.turn[2]) - g.velocity[2]*std::sin(g.turn[2]));
  const float raw_slip = g.burnout ? 1.f : std::clamp((lateral - 2.f) / 4.f, 0.f, 1.f);
  if (raw_slip > 0.05f) fly::ReportBurnout(car.position, raw_slip);
  const float strength = k.tune.SmokeStrength(g.burnout, lateral, std::hypot(g.velocity[0], g.velocity[2]));
  if (strength <= 0 || Call(kIsEntityInWater, Args().E(car.entity)).Bool()) {
    k.last_slip = 0;
    for (auto& handle : k.smoke) ReleaseSmoke(handle);
    return;
  }
  if (!Call(0x6EC70A299A448D0Dull, Args().U(kSmokeCore)).Bool()) {
    Call(0x43F2B1700D4DCAC4ull, Args().U(kSmokeCore));
    return;
  }
  static const uint32_t bones[] = {Joaat("wheel_lr"), Joaat("wheel_rr")};
  const float boost = std::clamp((k.tune.smoke_boost - CarTune::kStockSmoke) / float(100 - CarTune::kStockSmoke), 0.f, 1.f);
  float ground_y = 0.0f;
  const bool has_ground = game::GroundSurface(car.position, &ground_y, nullptr, car.position[1] + 1.0f);
  for (int side = 0; side < 2; ++side) {
    const int bone = Call(0x3893EDB145357016ull, Args().E(car.entity).U(bones[side])).Int();
    natives::Vec3 pos{};
    if (bone > 0) pos = Call(0xCB97E35A7D305AF1ull, Args().E(car.entity).I(bone)).Vector();
    const auto centre = game::ToGame(car.position);
    const float dx = pos.x - centre.x, dy = pos.y - centre.y;
    if (bone <= 0 || !(dx * dx + dy * dy < 36.f && std::abs(pos.z - centre.z) < 2.f)) {
      for (int i = side; i < Kept::kSmokeLayers * 2; i += 2) ReleaseSmoke(k.smoke[i]);
      continue;
    }
    // Pin strictly to the tire-to-asphalt contact patch under each rear wheel (never floating on the fender).
    pos.z = has_ground ? (ground_y + 0.03f) : (pos.z - std::clamp(car.floor * .75f, .25f, .40f));
    k.last_patch[side] = pos;
    k.last_slip = strength;
    int& handle = k.smoke[side];
    EmitSmoke(handle, pos, heading_deg, 0.85f + 0.90f * boost, std::clamp(0.75f + 0.25f * boost, 0.5f, 1.0f));
    for (int layer = 1; layer < Kept::kSmokeLayers; ++layer) ReleaseSmoke(k.smoke[side + layer * 2]);
    LightSmoke(k.tune.smoke_light, pos, strength);
  }
}

// Kerosene drivetrain_tuning.h, build 1.0.2.1. Resolve each exhaust tip
// after body kit changes. Never flash at the vehicle origin.
bool Exhaust(const natives::Entity& car, const CarTune& tune) {
  constexpr uint32_t core = 0xc27bfea1u;
  if (!Call(0x6EC70A299A448D0Dull, Args().U(core)).Bool()) {
    Call(0x43F2B1700D4DCAC4ull, Args().U(core));
    return false;
  }
  constexpr uint32_t names[] = {0x80116e55,0xb5a13fd0,0xfee4d256,0x111776bb,0x63571b31,0x7594bfac,0xbf06529a,0xd0ccf627,
                                0x1a618947,0x9afe161a,0xd6838d20,0xe841b09c,0xb228c46b,0xc5ebebf1,0x1f8b1f36,0x31134246};
  const auto& rgb = kFlameColours[std::clamp(tune.colour, 0, kFlameColourCount - 1)];
  const auto fx = Joaat(tune.flames == 1 ? "veh_exhaust_quickshift" : "veh_exhaust_backfire");
  int seen[16] = {}, count = 0;
  for (auto name : names) {
    const int bone = Call(0x3893EDB145357016ull, Args().E(car).U(name)).Int();
    if (bone <= 0 || std::find(seen, seen+count, bone) != seen+count) continue;
    const auto tip = Call(0xCB97E35A7D305AF1ull, Args().E(car).I(bone));
    if (!tip.ok) continue;
    auto off = Call(0xD3651963B68394E5ull, Args().E(car).V(tip.Vector())).Vector();
    const float length = off.x*off.x + off.y*off.y + off.z*off.z;
    if (!(length > .01f && length < 400.f)) continue;
    seen[count++] = bone;
    off.y -= .08f;
    Call(0x3DCB22ED5EF24F80ull, Args().U(core));
    if (tune.colour) Call(0x9A885CA49F47A412ull, Args().F(rgb[0]).F(rgb[1]).F(rgb[2]));
    Call(0xECCBF9DEA3198DF7ull, Args().U(fx).E(car).V(off).V({}).F(tune.size*.01f).I(0).I(0).I(0).I(0).I(0));
  }
  return true;
}

void Performance(Kept& k, float seconds) {
  // Driven by the person, the game makes the part's flames itself.
  CarTune tune = k.has_going ? k.tune.WithFlamesOf(PartIn(k.want_look, kFlamesSlot)) : k.tune;
  if (k.want_switches.drift && tune.grip > 50) tune.grip = 50;
  const auto car = k.vehicle.entity;
  if (k.preview) k.preview = !Exhaust(car, tune);
  if (tune.grip == 100 && !tune.flames) return;
  const bool live = !k.has_going && k.sat && game::InSeat(car, -1) == game::Player();
  const bool playing = k.has_going && k.going.moving;
  if (!live && !playing) { k.last_sample = -1; k.last_flash = -10; return; }
  const float speed = live ? Call(kGetEntitySpeed, Args().E(car)).Float() :
                            std::hypot(k.going.velocity[0], k.going.velocity[2]);
  if (live && tune.grip != 100 && speed > 1 && Call(0xD69AB11FF2A2EE6Aull, Args().E(car)).Bool() &&
      Call(0xAE9F3C41A9C67419ull, Args().E(car)).Float() > .65f &&
      !Call(0x53BB98DC221A3EDAull, Args().E(car)).Bool()) {
    const float dv = tune.LoadImpulse(speed, seconds);
    Call(0xACCB24C8CE258313ull, Args().E(car).I(1).V({0,0,dv}).B(false).B(true).B(true).B(false));
  }
  if (!tune.flames) return;
  const double now = playing ? k.going.scene_seconds : GetTickCount64() * .001;
  const double dt = now - k.last_sample;
  if (dt < 0 || dt > .5) k.last_flash = -10;
  if (dt == 0) return;
  const bool slowing = speed > 3 && dt > 0 && dt < .5 && k.last_speed - speed > 1.2 * dt;
  const bool spinning = playing ? k.going.burnout : Call(0x03F9F3B7C0AFD657ull, Args().E(car)).Bool();
  if ((slowing || spinning) && now - k.last_flash >= tune.interval * .001 && Exhaust(car, tune)) {
    k.last_flash = now;
    const float pop_strength = std::clamp((tune.flames == 2 ? 1.0f : 0.65f) * (tune.size * 0.006f + 0.4f), 0.3f, 1.5f);
    if (playing) fly::PulseExhaust(k.vehicle.position, pop_strength);   // driven by the person, no film's camera sees it
  }
  k.last_sample = now;
  k.last_speed = speed;
}

std::vector<VehiclePart> Read(const natives::Entity& entity) {
  const std::vector<LookSlot>& slots = LookSlots();
  std::vector<uint32_t> answers(slots.size(), 0);
  for (size_t i = 0; i < slots.size(); ++i) {
    const natives::Result result = Call(kPartIn, Args().E(entity).U(slots[i].slot));
    if (result.ok) answers[i] = static_cast<uint32_t>(result.cells[0] & 0xFFFFFFFFu);
  }
  return gta6d::LookOf(answers);
}

// The layers that went on for good in this run of the game: a car given one of them later has it drawn at once.
std::vector<uint32_t> g_layers_in;   // under g_mutex
bool LayerIsIn(uint32_t layer) { return std::find(g_layers_in.begin(), g_layers_in.end(), layer) != g_layers_in.end(); }

uint32_t LayerOf(const std::vector<VehiclePart>& look) {
  for (const VehiclePart& part : look) {
    if (part.slot == kLayerSlot) return part.item;
  }
  return 0;
}

// The look's step for one vehicle that is there: its slots read when it is time, and what differs from the look
// asked for taken off and put on, to be read again a moment later.
void KeepLook(Kept* kept) {
  if (kept->layer_at >= 0 && g_frame >= kept->layer_at) {
    kept->layer_at = -1;
    if (const uint32_t layer = LayerOf(kept->want_look)) Call(kFitPart, Args().E(kept->vehicle.entity).U(layer).U(0));
  }
  const natives::Entity entity = kept->vehicle.entity;
  const uint64_t clock = GetTickCount64();
  if (kept->look_at < 0 && kept->want_look.empty() && clock >= kept->version_next && kept->version.MayComeYet(clock) && game::Exists(entity)) {
    // Nothing of its version came while it was waited for: the film keeps no look of it yet, and it is looked at now and then.
    kept->version_next = clock + VersionComesOn::kLateEvery;
    if (std::vector<uint32_t> on; game::ItemsOn(entity, &on) && kept->version.Late(on, clock)) kept->look_at = g_frame + VersionComesOn::kEvery;
  }
  if (kept->look_at < 0 || g_frame < kept->look_at) return;
  if (!game::Exists(entity)) return;   // gone since the last look at what is there: it has no look to keep
  if (kept->version.waits()) {
    std::vector<uint32_t> on;
    const bool said = game::ItemsOn(entity, &on);
    const size_t parts = on.size();
    if (kept->version.Waits(said ? &on : nullptr, clock)) {
      kept->look_at = g_frame + VersionComesOn::kEvery;
      return;
    }
    log::Line("vehicles: vehicle %llu %s after %llu ms, with %zu parts on it", static_cast<unsigned long long>(kept->vehicle.id),
              kept->version.came() ? "has its version" : "got nothing of its version", static_cast<unsigned long long>(kept->version.took()), parts);
  }
  constexpr uint32_t kPaintSlots[4] = {0x45080836u, 0xFDB508CBu, 0x96853611u, 0x5A3D8325u};
  const bool own_pick = kept->want_look.empty();
  const bool preset_paint_unlockable = kept->vehicle.preset != 0 && !ChangesPictures(kept->vehicle.preset);
  // The coat first, and by itself: it shows a moment after it went on, over whatever went on in between.
  const std::vector<VehiclePart>& asked = own_pick ? kept->paint : kept->want_look;
  if (const uint32_t coat = CoatOf(asked, kept->plain); coat && coat != kept->coat) {
    if (preset_paint_unlockable && !kept->paints_unlocked) {
      kept->paints_unlocked = true;
      const bool unlocked = mod_shop::UnlockSlots(entity, kPaintSlots, 4);
      log::Line("vehicles: vehicle %llu: %s preset paint slots before coat 0x%08X",
                static_cast<unsigned long long>(kept->vehicle.id), unlocked ? "unlocked" : "could not unlock", coat);
    }
    Call(kFitPart, Args().E(entity).U(coat).U(0));
    if (kept->plain && !PartIn(asked, kInteriorSlot)) Call(kFitPart, Args().E(entity).U(kPlainInterior).U(0));
    kept->coat = coat;
    kept->coat_read = false;
    kept->look_at = g_frame + kCoatFrames;
    return;
  }
  std::vector<VehiclePart> now = Read(entity);
  if (kept->coat && !kept->coat_read) {
    kept->coat_sets.clear();
    for (const VehiclePart& part : now) {
      if (SetByCoat(part.slot)) kept->coat_sets.push_back(part);
    }
    kept->coat_read = true;
  }
  if (own_pick && !kept->paint.empty() && !kept->painted) {
    // A layer of the game's pick is not drawn on the car it came with, only on one made for the film later: off.
    if (const uint32_t layer = LayerOf(now)) Call(kRemovePart, Args().E(entity).U(layer));
    for (const VehiclePart& part : kept->paint) {
      Call(kFitPart, Args().E(entity).U(part.item).U(0));
      if (!SlotReadsBack(part.slot)) kept->unsaid = WithPart(kept->unsaid, part.slot, part.item);
    }
    kept->painted = true;
    kept->look_at = g_frame + kLookCheckFrames;
    return;
  }
  // A slot that never reads back has what was last put there.
  for (const VehiclePart& part : kept->unsaid) now = WithPart(now, part.slot, part.item);
  if (const uint32_t own = PartIn(kept->want_look, kFactoryPaintSlot)) now = WithPart(now, kFactoryPaintSlot, own);
  if (own_pick && kept->painted) {
    kept->want_look = now;   // what it is asked for from here on, as the film keeps it
    log::Line("vehicles: vehicle %llu has a first paint", static_cast<unsigned long long>(kept->vehicle.id));
    kept->look = now;
    kept->look_known = true;
    kept->look_at = -1;
    return;
  }
  std::vector<PartChange> changes = own_pick ? std::vector<PartChange>{} : ChangesFor(kept->vehicle.preset, kept->version_adds ? WithEmergencyOf(kept->want_look, now) : kept->want_look, now);
  if (kept->coat) {
    // A paint the look says nothing of is the coat's. One that was chosen and is not any more only goes with a new coat.
    const auto coats = [&](const PartChange& one) { return one.fit == 0 && SetByCoat(one.slot); };
    const bool chosen = std::any_of(changes.begin(), changes.end(), [&](const PartChange& one) {
      return coats(one) && one.remove != PartIn(kept->coat_sets, one.slot);
    });
    if (chosen && kept->look_tries < kLookTries) {
      ++kept->look_tries;
      Call(kRemovePart, Args().E(entity).U(kept->coat));   // it goes on again on the next tick
      kept->coat = 0;
      kept->look_at = g_frame + 1;
      return;
    }
    changes.erase(std::remove_if(changes.begin(), changes.end(), coats), changes.end());
  }
  if (kept->paints_refused) changes.erase(std::remove_if(changes.begin(), changes.end(), PaintOnNone), changes.end());
  const bool wants_preset_paint =
      !own_pick && !kept->paints_refused && preset_paint_unlockable &&
      std::any_of(changes.begin(), changes.end(), [](const PartChange& one) {
        return PaintOnNone(one) || (one.fit != 0 && (SetByCoat(one.slot) || one.slot == kFactoryPaintSlot));
      });
  bool unlocked_this_tick = false;
  if (wants_preset_paint && !kept->paints_unlocked) {
    kept->paints_unlocked = true;
    unlocked_this_tick = mod_shop::UnlockSlots(entity, kPaintSlots, 4);
    log::Line("vehicles: vehicle %llu: %s preset paint slots",
              static_cast<unsigned long long>(kept->vehicle.id), unlocked_this_tick ? "unlocked" : "could not unlock");
    if (unlocked_this_tick && kept->look_tries >= kLookTries) kept->look_tries = kLookTries - 1;
  }
  if (!own_pick && !kept->paints_refused) {
    const uint32_t tried = kept->preset_coat_tried ? kept->coat : 0u;
    if (const uint32_t open_coat = CoatToOpenPaint(kept->vehicle.preset, ChangesPictures(kept->vehicle.preset),
                                                   kept->want_look, changes, tried)) {
      Call(kFitPart, Args().E(entity).U(open_coat).U(0));
      kept->coat = open_coat;
      kept->coat_read = false;
      kept->preset_coat_tried = true;
      kept->look_at = g_frame + kCoatFrames;
      log::Line("vehicles: vehicle %llu: fitting coat 0x%08X to open preset paint slots",
                static_cast<unsigned long long>(kept->vehicle.id), open_coat);
      return;
    }
  }
  if (changes.empty() || kept->look_tries >= kLookTries) {
    if (kept->vehicle.preset && std::any_of(changes.begin(), changes.end(), PaintOnNone) &&
        (ChangesPictures(kept->vehicle.preset) || kept->paints_unlocked)) {
      kept->paints_refused = true;
    }
    if (std::exchange(kept->look_again, false)) {
      // Said the first time.
    } else if (!changes.empty()) {
      log::Line("vehicles: vehicle %llu has %zu of its look's %zu parts otherwise after %d fittings",
                static_cast<unsigned long long>(kept->vehicle.id), changes.size(), kept->want_look.size(), kept->look_tries);
    } else if (kept->look_tries > 0) {
      log::Line("vehicles: vehicle %llu has its look (%zu parts, fitted %s)", static_cast<unsigned long long>(kept->vehicle.id),
                now.size(), kept->look_tries == 1 ? "at once" : "again");
    }
    kept->look = now;
    kept->look_known = true;
    kept->look_at = -1;
    return;
  }
  if (wants_preset_paint && !unlocked_this_tick) {
    mod_shop::UnlockSlots(entity, kPaintSlots, 4);
  }
  if (std::any_of(changes.begin(), changes.end(), [](const PartChange& one) { return one.slot == kLayerSlot && one.fit; })) {
    kept->layer_rounds = LayerIsIn(LayerOf(kept->want_look)) ? 0 : kLayerRounds;
    kept->layer_next = 0;
  }
  for (const PartChange& change : changes) {
    if (change.remove) Call(kRemovePart, Args().E(entity).U(change.remove));
    if (change.fit) Call(kFitPart, Args().E(entity).U(change.fit).U(0));
    if (!SlotReadsBack(change.slot)) kept->unsaid = WithPart(kept->unsaid, change.slot, change.fit);
  }
  ++kept->look_tries;
  kept->look_at = g_frame + kLookCheckFrames;
}

// What the vehicle has: its doors, a roof that comes down. Read once, the first tick it is there.
void ReadKit(Kept* kept) {
  if (kept->vehicle.kit_known) return;
  const natives::Entity entity = kept->vehicle.entity;
  const uint8_t doors = DoorsHad(entity);
  const natives::Result roof = Call(kIsVehicleAConvertible, Args().E(entity).B(false));
  kept->vehicle.doors_had = doors;
  kept->vehicle.convertible = roof.ok && (roof.cells[0] & 0xFF) != 0;
  kept->vehicle.kit_known = true;
}

// An open door swings shut when the vehicle moves or is put; the doors meant open are opened again this often.
constexpr int kDoorsAgainFrames = 45;

constexpr int kFilmFrames = 30;   // without a word from the film it is not the film that has them
bool FilmHasThem() { return g_frame - g_film_frame <= kFilmFrames; }

// The switches' step for one vehicle that is there: what differs from what the game was last told, told.
bool FoldingBusDoors(const std::string& model);
namespace exact_doors {
bool Ready();
bool Set(const natives::Entity& entity, int door, float ratio);
}  // namespace exact_doors

void KeepSwitches(Kept* kept) {
  ReadKit(kept);
  // A vehicle just made, or being given another look, has it fitted and read back first: its switches wait for it.
  if (!kept->look_known && kept->look_at >= 0) return;
  const natives::Entity entity = kept->vehicle.entity;
  const VehicleSwitches& wanted = kept->want_switches;
  // The person's while they drive it, in their own game or in a take.
  if (kept->lent || (kept->driven && !kept->has_going)) {
    TellSiren(entity, kept->siren.Person());
    kept->radio.Person();
    TellHorn(entity, kept->horn.Away());
  } else {
    const uint64_t turn = static_cast<uint64_t>(g_frame) + kept->vehicle.id;   // not all of them at one tick
    const bool asks = turn % SirenTold::kAskEvery == 0;
    const bool has = asks && game::SirenOn(entity);
    TellSiren(entity, kept->siren.Film(wanted.siren, !g_film_runs || !FilmHasThem(), asks ? &has : nullptr));
    const bool asks_radio = !kept->want_radio && turn % RadioTold::kAskEvery == 0;
    const bool plays = asks_radio && game::RadioOn(entity);
    TellRadio(entity, kept->radio.Film(kept->want_radio, asks_radio ? &plays : nullptr));
    const bool asks_horn = kept->horn.Asks();
    const bool sounds = asks_horn && game::HornOn(entity);
    TellHorn(entity, kept->horn.Film(kept->want_horn && g_film_runs && FilmHasThem(), asks_horn ? &sounds : nullptr));
  }
  if (kept->switches_at < 0 || g_frame < kept->switches_at) {
    // Doors held open: the game lets one that was opened swing on its hinge. Not on one the person drives in their own game.
    if (!kept->lent && kept->switches_told && wanted.doors_open && g_frame % kDoorsAgainFrames == 0) {
      const bool use_exact = !FoldingBusDoors(kept->vehicle.model) && exact_doors::Ready();
      for (int door = 0; door < kVehicleDoors; ++door) {
        if (!wanted.DoorOpen(door)) continue;
        if (!use_exact || !exact_doors::Set(entity, door, 1.0f)) {
          Call(kSetVehicleDoorOpen, Args().E(entity).I(door).B(false).B(true));
        }
      }
    }
    return;
  }
  const SwitchSteps steps = StepsTo(wanted, kept->switches_told ? &kept->told_switches : nullptr);
  if (steps.shut_all) {
    Call(kSetVehicleDoorsShut, Args().E(entity).B(true));
    for (DoorTold& told : kept->doors_told) told = DoorTold{};
    for (float& r : kept->doors_ratio) r = -1.0f;
  }
  for (int door = 0; door < kVehicleDoors; ++door) {
    if ((steps.open >> door) & 1u) Call(kSetVehicleDoorOpen, Args().E(entity).I(door).B(false).B(true));
  }
  if (steps.lights) {
    if (wanted.headlights == Headlights::Off) {
      Call(kSetVehicleFullbeam, Args().E(entity).B(false));
      Call(kSetVehicleLights, Args().E(entity).I(1));
    } else {
      Call(kSetVehicleLights, Args().E(entity).I(2));
      Call(kSetVehicleFullbeam, Args().E(entity).B(wanted.headlights == Headlights::FullBeam));
    }
  }
  if (steps.indicators) {
    const bool left = wanted.indicators == Indicators::Left || wanted.indicators == Indicators::Hazards;
    const bool right = wanted.indicators == Indicators::Right || wanted.indicators == Indicators::Hazards;
    Call(kSetVehicleIndicatorLights, Args().E(entity).I(1).B(left));
    Call(kSetVehicleIndicatorLights, Args().E(entity).I(0).B(right));
  }
  if (steps.cabin) Call(kSetVehicleInteriorLight, Args().E(entity).B(wanted.cabin_light));
  if (steps.roof && kept->vehicle.convertible) {
    Call(wanted.roof_down ? kLowerConvertibleRoof : kRaiseConvertibleRoof, Args().E(entity).B(steps.roof_at_once));
  }
  if (steps.searchlight) Call(kSetVehicleSearchlight, Args().E(entity).B(wanted.searchlight).B(true).B(wanted.searchlight));
  if (steps.drift) Call(kSetVehicleReduceGrip, Args().E(entity).B(wanted.drift).B(wanted.drift));
  if (steps.shut_all || steps.open || steps.roof) physics_rest::Put();
  if (!kept->switches_told || kept->told_switches != wanted) {
    log::Line("vehicles: vehicle %llu switched: doors open 0x%02x (it has 0x%02x), headlights %d, signals %d, cabin %d, siren %d, roof %s, searchlight %d, drift %d",
              static_cast<unsigned long long>(kept->vehicle.id), wanted.doors_open, kept->vehicle.doors_had,
              static_cast<int>(wanted.headlights), static_cast<int>(wanted.indicators), wanted.cabin_light ? 1 : 0,
              wanted.siren ? 1 : 0, !kept->vehicle.convertible ? "(none)" : wanted.roof_down ? "down" : "up",
              wanted.searchlight ? 1 : 0, wanted.drift ? 1 : 0);
  }
  kept->told_switches = wanted;
  kept->switches_told = true;
  kept->switches_at = -1;
}

// Folding bus doors glitch wide open when snapped with kSetVehicleDoorOpen(..., instantly=true);
// drive them through kSetVehicleDoorControl instead.
bool FoldingBusDoors(const std::string& model) {
  return model == "bus2" || model == "bus2_dmg" || model == "bus2_frag";
}

// Direct vehicle door-ratio setter for build 1.0.2.1: bypasses SET_VEHICLE_DOOR_CONTROL's 1-frame hinge reset
// and physics 50% snap by calling the same UnlatchOpen + SetDoorRatio + UnlatchFlag chain that
// SET_VEHICLE_DOOR_OPEN(..., instant=true) uses, with any continuous float ratio in [0, 1].
namespace exact_doors {
constexpr uint32_t kResolveEntityRva = 0x00D35050u;
constexpr uint32_t kGetDoorsRva = 0x04F1BF10u;
constexpr uint32_t kFindDoorRva = 0x0099B8C0u;
constexpr uint32_t kUnlatchOpenRva = 0x005D2E80u;
constexpr uint32_t kSetDoorRatioRva = 0x005D4210u;
constexpr uint32_t kUnlatchFlagRva = 0x005D2E60u;

constexpr uint8_t kResolveEntitySig[12] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x76, 0x22, 0x70, 0xFF, 0x48, 0x85};
constexpr uint8_t kGetDoorsSig[12] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00};
constexpr uint8_t kFindDoorSig[12] = {0x85, 0xC9, 0x7E, 0x16, 0x48, 0x89, 0xD0, 0x89, 0xC9, 0x44, 0x39, 0x40};
constexpr uint8_t kUnlatchOpenSig[12] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x48, 0x8B, 0x49, 0x08};
constexpr uint8_t kSetDoorRatioSig[12] = {0x56, 0x48, 0x83, 0xEC, 0x30, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20, 0xC7};
constexpr uint8_t kUnlatchFlagSig[12] = {0x8B, 0x41, 0x58, 0x0F, 0xBA, 0xE0, 0x11, 0x72, 0x08, 0x0D, 0x00, 0x00};

using ResolveEntityFn = uintptr_t(__fastcall*)(const void*);
using GetDoorsFn = uintptr_t(__fastcall*)(uint32_t);
using FindDoorFn = uintptr_t(__fastcall*)(int32_t, uintptr_t, int32_t);
using DoorVoidFn = void(__fastcall*)(uintptr_t);
using SetDoorRatioFn = void(__fastcall*)(uintptr_t, float);

std::atomic<int> g_state{0};   // 0 unchecked, 1 ready, -1 unavailable/faulted
uintptr_t g_base = 0;

bool Match(uintptr_t base, uint32_t rva, const uint8_t* sig, size_t n) {
  uint8_t probe[16] = {};
  return n <= sizeof(probe) && kinhook::memory::ReadSafe(base + rva, probe, n) && std::memcmp(probe, sig, n) == 0;
}

bool Ready() {
  const int st = g_state.load(std::memory_order_acquire);
  if (st != 0) return st > 0;
  const uintptr_t base = game_image::Get().base;
  if (base && Match(base, kResolveEntityRva, kResolveEntitySig, sizeof(kResolveEntitySig)) &&
      Match(base, kGetDoorsRva, kGetDoorsSig, sizeof(kGetDoorsSig)) &&
      Match(base, kFindDoorRva, kFindDoorSig, sizeof(kFindDoorSig)) &&
      Match(base, kUnlatchOpenRva, kUnlatchOpenSig, sizeof(kUnlatchOpenSig)) &&
      Match(base, kSetDoorRatioRva, kSetDoorRatioSig, sizeof(kSetDoorRatioSig)) &&
      Match(base, kUnlatchFlagRva, kUnlatchFlagSig, sizeof(kUnlatchFlagSig))) {
    g_base = base;
    g_state.store(1, std::memory_order_release);
    log::Line("vehicles: exact door ratios enabled");
    return true;
  }
  g_state.store(-1, std::memory_order_release);
  log::Line("vehicles: exact door ratios unavailable on this game build (using native fallback)");
  return false;
}

// 1 applied (or detached/blocked), 0 door not found, -1 faulted.
int SetGuarded(uintptr_t base, uint64_t a, uint64_t b, int door_index, float ratio) {
  alignas(16) uint64_t ref[2] = {a, b};
  __try {
    const uintptr_t veh = reinterpret_cast<ResolveEntityFn>(base + kResolveEntityRva)(ref);
    if (!veh) return 0;
    const uint8_t type = *reinterpret_cast<const uint8_t*>(veh + 0xFA);
    if (type > 0xE || !((0x707Fu >> type) & 1u)) return 0;
    const uint32_t ecs = *reinterpret_cast<const uint32_t*>(veh + 0x9C);
    if (!ecs) return 0;
    const uintptr_t doors = reinterpret_cast<GetDoorsFn>(base + kGetDoorsRva)(ecs);
    if (!doors) return 0;
    const int32_t count = *reinterpret_cast<const int32_t*>(doors + 0x24);
    const uintptr_t arr = *reinterpret_cast<const uintptr_t*>(doors + 0x30);
    if (count <= 0 || count > 32 || !arr) return 0;
    const uintptr_t door = reinterpret_cast<FindDoorFn>(base + kFindDoorRva)(count, arr, door_index);
    if (!door) return 0;
    const uintptr_t joint = *reinterpret_cast<const uintptr_t*>(door + 0x08);
    if (!joint) return 0;
    if ((*reinterpret_cast<const uint8_t*>(joint + 0x18) & 1u) != 0) return 1;      // broken/detached
    if ((*reinterpret_cast<const uint32_t*>(door + 0x58) & 0x40000u) != 0) return 1; // blocked
    reinterpret_cast<DoorVoidFn>(base + kUnlatchOpenRva)(door);
    reinterpret_cast<SetDoorRatioFn>(base + kSetDoorRatioRva)(door, ratio);
    if (*reinterpret_cast<const int32_t*>(door + 0x18) != 1) {
      reinterpret_cast<DoorVoidFn>(base + kUnlatchFlagRva)(door);
    }
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

bool Set(const natives::Entity& entity, int door, float ratio) {
  if (!Ready()) return false;
  const int r = SetGuarded(g_base, entity.a, entity.b, door, std::clamp(ratio, 0.0f, 1.0f));
  if (r < 0) {
    g_state.store(-1, std::memory_order_release);
    log::Line("vehicles: exact door ratio faulted: falling back to natives");
    return false;
  }
  return r > 0;
}
}  // namespace exact_doors

// The doors of a vehicle on its drive, as they were recorded. A door switched by hand is left as it was switched.
void KeepDoors(Kept* kept) {
  const bool plays = kept->driven && kept->has_going && kept->going.has_doors;
  const natives::Entity entity = kept->vehicle.entity;
  if (!plays) {
    if (!std::exchange(kept->doors_played, false)) return;
    for (int door = 0; door < kVehicleDoors; ++door) {
      DoorTold& told = kept->doors_told[door];
      // One the person drives has its doors as they are.
      if ((told.percent > 0 || kept->doors_ratio[door] > 0.005f) && !(kept->driven && !kept->has_going) &&
          !kept->told_switches.DoorOpen(door)) {
        Call(kSetVehicleDoorShut, Args().E(entity).I(door).B(true));
      }
      told = DoorTold{};
      kept->doors_ratio[door] = -1.0f;
    }
    return;
  }
  if (kept->ghost || !kept->vehicle.kit_known || (!kept->look_known && kept->look_at >= 0)) return;
  if (!std::exchange(kept->doors_played, true)) {
    log::Line("vehicles: vehicle %llu has its doors as they were recorded", static_cast<unsigned long long>(kept->vehicle.id));
  }
  const bool use_exact = !FoldingBusDoors(kept->vehicle.model) && exact_doors::Ready();
  for (int door = 0; door < kVehicleDoors; ++door) {
    DoorTold& told = kept->doors_told[door];
    if (!((kept->vehicle.doors_had >> door) & 1u)) continue;
    if (kept->want_switches.DoorOpen(door)) {
      told = DoorTold{};
      kept->doors_ratio[door] = -1.0f;
      continue;
    }
    if (use_exact) {
      const float ratio = kept->want_switches.DoorKeptShut(door) ? 0.0f : kept->going.door_ratios.open[static_cast<size_t>(door)];
      const float prev_ratio = kept->doors_ratio[door];
      if (ratio <= 0.005f) {
        if (prev_ratio < 0.0f || prev_ratio > 0.005f || told.percent != 0) {
          Call(kSetVehicleDoorShut, Args().E(entity).I(door).B(true));
          physics_rest::Put();
          told.percent = 0;
          told.still = kDoorLocksAfter;
          kept->doors_ratio[door] = 0.0f;
        } else {
          ++told.still;
          if (told.still % 10 == 0) {
            const natives::Result now = Call(kGetVehicleDoorOpen, Args().E(entity).I(door));
            if (now.ok && now.Float() > 0.01f) {
              Call(kSetVehicleDoorShut, Args().E(entity).I(door).B(true));
              physics_rest::Put();
            }
          }
        }
        continue;
      }
      if (exact_doors::Set(entity, door, ratio)) {
        const int pct = static_cast<int>(ratio * 100.0f + 0.5f);
        if (prev_ratio < 0.0f || std::fabs(ratio - prev_ratio) > 0.002f) {
          physics_rest::Put();
          told.still = 0;
        } else {
          ++told.still;
        }
        told.percent = pct;
        kept->doors_ratio[door] = ratio;
        if (!kept->doors_checked && pct > 0 && told.still == 60) {
          kept->doors_checked = true;
          const natives::Result now = Call(kGetVehicleDoorOpen, Args().E(entity).I(door));
          log::Line("vehicles: vehicle %llu, door %d: exact %.0f%% open, the game has it at %.0f%%",
                    static_cast<unsigned long long>(kept->vehicle.id), door, static_cast<double>(ratio) * 100.0,
                    now.ok ? static_cast<double>(now.Float()) * 100.0 : -1.0);
        }
        continue;
      }
    }
    const int wanted = kept->want_switches.DoorKeptShut(door) ? 0 : kept->going.doors.open[static_cast<size_t>(door)];
    const DoorOrder order = NextDoorOrder(wanted, kept->going.doors_move, &told);
    bool reassert_open = false;
    bool reassert_shut = false;
    bool reassert_control = false;
    if (wanted > 0 && order.now == DoorOrder::Now::Nothing && !order.go && told.still > 0) {
      // Only re-assert while paused/standing (every 10 ticks) or if a seated ped slammed an actively playing
      // open door completely shut (< 2%) after at least 1 s — never spam SET_VEHICLE_DOOR_CONTROL on an open door
      // during playback/export because each call resets the rendered door hinge for one frame.
      const bool check_now = !kept->going.doors_move ? (told.still % 10 == 0) : (told.still >= 60 && told.still % 60 == 0);
      if (check_now) {
        const natives::Result ratio = Call(kGetVehicleDoorOpen, Args().E(entity).I(door));
        if (ratio.ok) {
          const float pct = ratio.Float() * 100.0f;
          if (!kept->going.doors_move && std::fabs(pct - static_cast<float>(wanted)) > 15.0f) {
            reassert_open = wanted >= 90 && !FoldingBusDoors(kept->vehicle.model);
            reassert_control = true;
          } else if (kept->going.doors_move && wanted >= 20 && pct < 2.0f) {
            reassert_control = true;
          }
        }
      }
    } else if (wanted == 0 && order.now == DoorOrder::Now::Nothing && !order.go && told.still >= kDoorLocksAfter && told.still % 10 == 0) {
      // Ensure doors that should be shut stay completely latched flush (butterfly/scissor doors can stop
      // slightly cracked after SET_VEHICLE_DOOR_CONTROL(..., 0.0f)).
      const natives::Result ratio = Call(kGetVehicleDoorOpen, Args().E(entity).I(door));
      if (ratio.ok && ratio.Float() > 0.01f) reassert_shut = true;
    }
    if ((order.now == DoorOrder::Now::Open && !FoldingBusDoors(kept->vehicle.model)) || reassert_open) {
      Call(kSetVehicleDoorOpen, Args().E(entity).I(door).B(false).B(true));
    }
    if (order.now == DoorOrder::Now::Shut || reassert_shut) Call(kSetVehicleDoorShut, Args().E(entity).I(door).B(true));
    if (order.go || reassert_control) Call(kSetVehicleDoorControl, Args().E(entity).I(door).I(0).F(order.share));
    if (order.go || reassert_control || reassert_open || reassert_shut || order.now != DoorOrder::Now::Nothing) physics_rest::Put();
    // Once for each vehicle: where the game has a door a second after it was told to open it.
    if (!kept->doors_checked && wanted > 0 && told.still == 60) {
      kept->doors_checked = true;
      const natives::Result ratio = Call(kGetVehicleDoorOpen, Args().E(entity).I(door));
      log::Line("vehicles: vehicle %llu, door %d: told %d%% open, the game has it at %.0f%%", static_cast<unsigned long long>(kept->vehicle.id), door,
                wanted, ratio.ok ? static_cast<double>(ratio.Float()) * 100.0 : -1.0);
    }
  }
}

// The game does a repair in the frames after it was told, and what is told in between is undone by it: it is waited for
// this long at least, and while the vehicle is still damaged up to the most.
constexpr int kMendFrames = 8;
constexpr int kMendMostFrames = 90;
constexpr int kDamageLookFrames = 6;    // three natives a vehicle, this often
constexpr int kTyresUntended = 5;       // open to a burst so long without a tick of KeepTyres: shut by Step

// A vehicle for TyreKeeper. The shield is that of the director's own ones, which are invincible: whether a burst reaches
// one that is, is not known. A wreck has none.
struct TyresInGame {
  Kept* kept;
  const natives::Entity& entity = kept->vehicle.entity;

  void Shield(bool on) {
    if (!kept->adopted && !kept->vehicle.wrecked) Call(kSetEntityInvincible, Args().E(entity).B(on));
  }
  uint8_t Wheels() { return damage::TyresOn(entity); }
  bool CanBurst() { return damage::TyresCanBurst(entity); }
  void LetBurst(bool can) { damage::TyresCanBurst(entity, can); }
  void Open() {
    if (!g_film_runs && !kept->burst_looked) kept->burst_looked = damage::Look(entity, &kept->before_burst);
    Shield(false);
    damage::TyresCanBurst(entity, true);
  }
  void Shut() {
    damage::TyresCanBurst(entity, false);
    Shield(true);
  }
  bool Read(uint8_t on, const TyresBurst& had, TyresBurst* out) { return damage::ReadTyres(entity, on, had, out); }
  void Burst(int wheel, bool to_the_rim) { damage::BurstTyre(entity, wheel, to_the_rim); }
  // The game mends none on a vehicle that is invincible.
  void Mend(int wheel) {
    Shield(false);
    damage::MendTyre(entity, wheel);
    if (!kept->tyres.open()) Shield(true);
  }
};

// The tyres as they were before the film had them, and the shield back: a vehicle that goes back to the game or to the
// person, stays in the game, or that no film has any more.
void ReleaseTyres(Kept* kept) {
  TyresInGame car{kept};
  kept->tyres.Release(car);
  kept->burst_looked = false;
}

// One of the game's own goes back to it: as it was before the film had it, or where the person drove it since
// (plugin/games_cars.h), always visible and solid again, and let go.
void GiveBack(Kept* kept, bool leaving = false) {
  const natives::Entity& entity = kept->vehicle.entity;
  if (!games_cars::BringHome(entity, leaving)) ShowAgain(entity);
  if (kept->burnout) {
    Call(kSetVehicleBurnout, Args().E(entity).B(false));
    kept->burnout = false;
  }
  Call(kSetVehicleHandbrake, Args().E(entity).B(false));
  if (kept->switches_told) {
    if (kept->told_switches.indicators != Indicators::Off) {
      Call(kSetVehicleIndicatorLights, Args().E(entity).I(0).B(false));
      Call(kSetVehicleIndicatorLights, Args().E(entity).I(1).B(false));
    }
    if (kept->told_switches.searchlight) Call(kSetVehicleSearchlight, Args().E(entity).B(false).B(false).B(false));
    if (kept->told_switches.drift) Call(kSetVehicleReduceGrip, Args().E(entity).B(false).B(false));
  }
  TellSiren(entity, kept->siren.Away());
  TellRadio(entity, kept->radio.Away());
  TellHorn(entity, kept->horn.Away());
  ReleaseTyres(kept);
}

struct WindowsInGame {
  Kept* kept;
  const natives::Entity& entity = kept->vehicle.entity;
  void Shield(bool on) {
    if (!kept->adopted && !kept->vehicle.wrecked) Call(kSetEntityInvincible, Args().E(entity).B(on));
  }
  bool Up(int window) {
    uint16_t up = 0;
    return damage::WindowsUp(entity, static_cast<uint16_t>(1u << window), &up) && up != 0;
  }
  // SMASH_VEHICLE_WINDOW is ignored by GTA VI while the vehicle is invincible, which caused WindowKeeper to
  // fall back to REMOVE_VEHICLE_WINDOW (vanishing glass with no shatter shards/sound). Temporarily drop the
  // shield around Smash just like TyresInGame does for tyre bursts.
  void Smash(int window) {
    Shield(false);
    damage::SmashWindow(entity, window);
    if (!kept->tyres.open()) Shield(true);
  }
  void TakeOut(int window) { damage::TakeWindowOut(entity, window); }
};

// How damaged it is by what the film did: a window its recording has broken is not of that.
bool LookAtDamage(const Kept& kept, DamageLook* look) {
  if (!damage::Look(kept.vehicle.entity, look)) return false;
  look->glass = look->glass && !kept.windows.any();
  return true;
}

// The windows of one on a recorded drive: broken from the moment they were, and whole before it, for which it is made whole
// (KeepDamage). Seen to break only at that moment: where the film is put later, or begins, the glass is just not there.
void KeepWindows(Kept* kept, bool world_ran) {
  const Going& going = kept->going;
  if (!going.has_windows || kept->leave || !FilmHasThem() || g_frame < kept->tyres_from || kept->to_mend || kept->mend_at >= 0) return;
  if (going.condition != 0 && !kept->noted.Has(going.condition)) return;   // not before the damage of its recording is on it
  WindowsInGame car{kept};
  const WindowKeeper::Did did = kept->windows.Tick(going.windows, going.windows_now, world_ran, car);
  if (!did.any()) return;
  log::Line("vehicles: vehicle %llu at %.2f s: windows 0x%03x told to break (0x%03x of them just now), 0x%03x are broken, 0x%03x did not",
            static_cast<unsigned long long>(kept->vehicle.id), going.scene_seconds, did.told, did.told & going.windows_now, did.seen, did.gave_up);
}

// The tyres of one on a recorded drive: flat from the moment they were, by the game's own burst, and whole before it
// (TyreKeeper). Nothing else bursts one, the replayed shots neither, but for the few ticks a burst is waited for.
void KeepTyres(Kept* kept, bool world_ran) {
  const Going& going = kept->going;
  if (!going.has_tyres || kept->leave || !FilmHasThem() || g_frame < kept->tyres_from) return;
  if (going.condition != 0 && !kept->noted.Has(going.condition)) return;   // not before the damage of its recording is on it
  // After a repair not before it is over; while the film runs as soon as it may be, unless the damage of its recording,
  // perhaps with that tyre, is still to be put back on.
  if (kept->mend_at >= 0 && (!g_film_runs || going.condition != 0 || g_frame - kept->mend_at < kMendFrames)) return;
  TyresInGame car{kept};
  const bool plays = going.moving || going.shown;
  kept->tyres_at = g_frame;
  const TyreKeeper::Did did = kept->tyres.Tick(going.tyres, plays, world_ran, car);
  if (did == TyreKeeper::Did::Nothing) {
    if (!kept->tyres.open()) kept->burst_looked = false;
    return;
  }
  const TyresBurst& told = kept->tyres.told();
  log::Line("vehicles: vehicle %llu at %.2f s: tyres 0x%02x (0x%02x to the rim) %s, %s", static_cast<unsigned long long>(kept->vehicle.id),
            going.scene_seconds, told.flat, told.gone,
            did == TyreKeeper::Did::Told ? "told to burst" : did == TyreKeeper::Did::Seen ? "are flat" : "did not burst",
            plays ? "as it plays" : "where the film stands");
  if (did == TyreKeeper::Did::Told) return;
  DamageLook after;
  if (kept->burst_looked && !g_film_runs && damage::Look(kept->vehicle.entity, &after)) kept->damage.TyreBurst(kept->before_burst, after);
  kept->burst_looked = false;
}

// The damage of one that is there, each tick: taken off when the film is put back to before it came, its look, switches
// and tyres told again after it.
void KeepDamage(Kept* kept) {
  const Vehicle& vehicle = kept->vehicle;
  const natives::Entity entity = vehicle.entity;
  const bool drives = kept->driven && kept->has_going;
  const bool film = FilmHasThem();
  if (!film || !drives || !kept->going.has_tyres || kept->leave) ReleaseTyres(kept);
  // Only the film's, while the film has them: not one the person drives.
  if (vehicle.tag == 0 || !film || (kept->driven && !kept->has_going)) {
    kept->damage_left = kept->damage_left || kept->damage_watched;
    kept->damage_watched = false;
    kept->to_mend = kept->to_wash = false;
    kept->mend_at = -1;
    return;
  }
  if (!kept->look_known && kept->look_at >= 0) return;   // still fitted
  if (!kept->damage_watched && kept->damage_left) {
    DamageLook look;
    if (LookAtDamage(*kept, &look)) kept->damage.Back(look, drives && (kept->going.has_tyres || kept->going.condition != 0), kept->was_lent);
    kept->was_lent = false;
    kept->damage_watched = true;
    kept->damage_left = false;
  } else if (!kept->damage_watched) {
    kept->damage.Begin(kept->found || kept->was_lent);   // one dented before its first look is made whole too
    kept->was_lent = false;
    if (kept->found) kept->noted.Came();   // one of the recording's came with that damage
    else kept->noted.Off();
    kept->damage_watched = true;
    kept->damage_from = g_frame + kMendFrames;
  }
  TyresInGame car{kept};
  // The same vehicle in another film, or with its last take undone: the damage that one began with goes, and this one's is put on.
  const bool anothers = drives && kept->mend_at < 0 && kept->noted.AnotherIsOn(kept->going.condition);
  const bool glass = kept->mend_at < 0 && kept->windows.ToMend(drives && kept->going.has_windows ? kept->going.windows : uint16_t{0});
  kept->to_mend = kept->to_mend || anothers || glass;
  // A repair mends every tyre, and one to be flat from here on would be seen whole and burst again with its bang at the start
  // of each loop. So while the film runs such a vehicle keeps its damage, and is made whole once the film stands.
  if (kept->to_mend && g_film_runs && drives && kept->going.has_tyres && kept->tyres.AnyFlat(kept->going.tyres.flat)) {
    if (!kept->mend_put_off) {
      log::Line("vehicles: vehicle %llu has a flat tyre here: it is made whole once the film stands", static_cast<unsigned long long>(vehicle.id));
    }
    kept->mend_put_off = true;
  } else if (kept->to_mend) {
    if (kept->damage.came() >= 0) {
      log::Line("vehicles: vehicle %llu is made whole: its damage came at %.2f s", static_cast<unsigned long long>(vehicle.id), kept->damage.came());
    } else {
      log::Line("vehicles: vehicle %llu is made whole: %s", static_cast<unsigned long long>(vehicle.id),
                kept->mend_at >= 0 ? "the film went back under its repair"
                : anothers         ? "its damage is another recording's"
                : glass            ? "its windows broke later"
                                   : "it came damaged");
    }
    kept->to_mend = kept->to_wash = kept->mend_put_off = false;
    kept->tyres.Repaired(car);
    kept->windows.Mended();
    kept->burst_looked = false;
    kept->mend_at = g_frame;
    damage::Mend(entity);
    kept->damage.Told();
    return;
  } else {
    kept->mend_put_off = false;
  }
  if (kept->mend_at >= 0) {
    const int waited = g_frame - kept->mend_at;
    if (waited < kMendFrames) return;
    DamageLook look;
    const bool damaged = damage::Look(entity, &look) && Worse(look, {});
    if (damaged && waited < kMendMostFrames) return;
    if (damaged) {
      log::Line("vehicles: vehicle %llu is still damaged %d frames after its repair (%.2f, dents %.2f, glass %s)", static_cast<unsigned long long>(vehicle.id),
                waited, look.damage, look.dents, look.glass ? "broken" : "whole");
    }
    kept->mend_at = -1;
    kept->found = false;
    kept->noted.Off();
    kept->damage.Mended();
    kept->tyres.LookAgain(car);
    // A repair can undo what a version or the shop had fitted, and shuts the doors.
    if (!kept->want_look.empty()) {
      if (kept->vehicle.preset && !kept->plain && !kept->paints_refused) {
        kept->preset_coat_tried = false;
        kept->paints_unlocked = false;
      }
      kept->look_tries = 0;
      kept->look_at = g_frame;
    }
    kept->switches_told = false;
    kept->siren.Unknown();
    if (kept->want_switches != VehicleSwitches{}) kept->switches_at = g_frame;
    for (DoorTold& told : kept->doors_told) told = DoorTold{};
    for (float& r : kept->doors_ratio) r = -1.0f;
  }
  if (kept->to_wash) {
    kept->to_wash = false;
    damage::Wash(entity);
  }
  if (!kept->noted.on() && drives) {
    kept->noted.PutOn(kept->going.condition);   // also when the game has no note of it any more
    if (const int note = kept->going.condition) {
      kept->tyres.Repaired(car);   // its tyres may come with it
      const bool done = damage::Restore(entity, note);
      if (done) {
        kept->damage.Restored(kept->going.found);
        kept->damage_from = kept->tyres_from = g_frame + kMendFrames;
      }
      log::Line("vehicles: vehicle %llu was damaged when its recording began: %s", static_cast<unsigned long long>(vehicle.id),
                done ? "it is again" : "the game has no note of it any more, it is shown whole");
    }
  }
  // Not while a tyre told to burst is waited for: what that does to the vehicle is none of the film's damage (KeepTyres).
  DamageLook look;
  if (!kept->tyres.open() && g_frame >= kept->damage_from && (g_frame + static_cast<int>(vehicle.id)) % kDamageLookFrames == 0 && LookAtDamage(*kept, &look)) {
    kept->damage.Looked(look);
  }
}

// The person's to drive from now on. With g_mutex held.
void LetGo(Kept* kept) {
  kept->driven = true;
  kept->sat = true;  // let go for the person, who drives it
  kept->vehicle.engine = true;   // below
  kept->burnout = false;
  kept->has_going = false;
  kept->as_is = false;   // it will not be where it came to rest
  kept->stay_held = false;
  kept->vehicle.settled = true;   // nor is it let down on its mark any more: what waited for that would wait for good (KeepDrives)
  kept->drive = Driven{};
  kept->put_at = -1;
  kept->drop_at = -1;
  const natives::Entity entity = kept->vehicle.entity;
  const bool ghost = kept->ghost, shown = kept->vehicle.visible;
  kept->ghost = false;   // as it is from now on: whoever has it out of the scene says so again
  script_tick::Post([entity, ghost, shown] {
    if (ghost) {
      game::Collides(entity, true);   // let go without, it would fall through the ground with the person
      game::Show(entity, shown);
    }
    game::Freeze(entity, false);
    Call(kSetVehicleBurnout, Args().E(entity).B(false));
    Call(kSetVehicleHandbrake, Args().E(entity).B(false));
    // Its engine was put off for good when it was made (the last value keeps a driver from starting it).
    Call(kSetVehicleEngineOn, Args().E(entity).B(true).B(true).B(false));
    games_cars::LetGo(entity);
  });
}

// The one the person's character has the wheel of in their own game is lent to them (core/lent_car.h).
constexpr int kLendEvery = 6;   // frames
void Lend() {
  const natives::Entity player = game::Player();
  const natives::Entity in = player.valid() ? game::VehicleOf(player) : natives::Entity{};
  if (!in.valid()) return;
  for (Kept& kept : g_fleet) {
    if (!(kept.vehicle.entity == in)) continue;
    LentCar car;
    car.persons_game = g_persons_game;
    car.the_films = kept.vehicle.tag != 0 && kept.vehicle.there && kept.vehicle.visible && !kept.vehicle.wrecked && !kept.ghost && !kept.leave &&
                    kept.sunk_at < 0;
    car.at_its_wheel = game::InSeat(in, -1) == player;
    car.held = !kept.driven || kept.has_going;
    if (!LendIt(car)) return;
    const bool drives = kept.driven;
    float at[3] = {}, turn[3] = {};
    if (!game::Origin(in, at) || !game::Turn(in, turn)) return;
    if (drives) {
      // Its drive may have it in the air, over a jump or in flight, or where the ground is not loaded: it stays held there.
      float floor = 0;
      if (!GroundUnder(in, at, &floor) || at[1] - floor > kFarDown) return;
    }
    kept.stood = !drives && kept.vehicle.settled && kept.vehicle.landed;
    std::copy_n(at, 3, kept.stood_at);
    std::copy_n(turn, 3, kept.stood_turn);
    std::copy_n(kept.vehicle.mark, 3, kept.stood_mark);
    kept.stood_heading = kept.vehicle.heading;
    LetGo(&kept);
    if (drives) {
      script_tick::Post([in] {   // not on with the speed of its drive
        constexpr float kStands[3] = {};
        game::SetVelocity(in, kStands);
      });
    }
    kept.lent = true;
    kept.lent_drives = drives;
    log::Line("vehicles: vehicle %llu is the person's to drive until the editor opens", static_cast<unsigned long long>(kept.vehicle.id));
    return;
  }
}

// The vehicle the person's character is in, and the one it was in last: remembered, with the director's camera on or off,
// for whoever clears the street (SatIn).
constexpr int kNoteCarsEvery = 15;   // frames
void NoteTheCharactersCars() {
  for (const natives::Entity& car : {game::VehicleOf(game::Player()), game::LastVehicle()}) {
    float at[3] = {};
    if (!car.valid() || !game::Exists(car) || !game::Where(car, at, nullptr)) continue;
    g_sat_in.Note(car.a, car.b, game::ModelOf(car), at);
  }
}

// One of the fleet's own that leaves, before it can be deleted: who sits in it stands beside it, and it goes far under its place.
void GoDown(Kept* kept) {
  if (kept->adopted || kept->sunk_at >= 0) return;
  const natives::Entity entity = kept->vehicle.entity;
  if (game::Exists(entity)) ReleaseTyres(kept);
  if (StandThePersonBeside(entity, kept->vehicle.width)) kept->sat = true;
  if (game::Exists(entity)) Sink(entity);
  else if (kept->sat) RecoverCar(kept->vehicle);
  kept->sunk_at = g_frame;
}

void Step(float) {
  if (!g_has_work.load(std::memory_order_acquire) && g_can_set.load(std::memory_order_relaxed)) {
    static int idle_frame = 0;
    if (++idle_frame % kNoteCarsEvery != 0) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    ++g_frame;
    NoteTheCharactersCars();
    return;
  }
  const float seconds = static_cast<float>(game_clock::Frame().world);
  std::lock_guard<std::mutex> lock(g_mutex);
  ++g_frame;
  if (g_frame % kNoteCarsEvery == 0) NoteTheCharactersCars();
  if (g_frame % 30 == 0 && !g_sunk.empty() && !FilmHasThem()) KeepSunk(false);
  if (g_persons_game && !g_fleet.empty() && g_frame % kLendEvery == 0) Lend();

  // Poll all in-flight vehicle spawns first so finished vehicles enter the fleet immediately and
  // one slow/distant vehicle never stalls the rest of the queue.
  {
    const fly::State view = fly::Get();
    float focus[3] = {};
    const bool has_focus = view.flying ? (std::copy_n(view.position, 3, focus), true) : game::Where(game::Player(), focus, nullptr);
    const auto dist_sq = [&](const Ask& a) {
      if (!has_focus) return 0.0f;
      const float dx = a.mark[0] - focus[0], dy = a.mark[1] - focus[1], dz = a.mark[2] - focus[2];
      return dx * dx + dy * dy + dz * dz;
    };
    std::vector<const Ask*> in_flight;
    for (auto it = g_asks.begin(); it != g_asks.end();) {
      if (it->ticket == 0) {
        ++it;
        continue;
      }
      const spawn::Ticket ticket = spawn::Look(it->ticket, true);
      if (ticket.stage == spawn::Stage::kRunning) {
        in_flight.push_back(&*it);
        ++it;
        continue;
      }
      const Ask ask = *it;
      it = g_asks.erase(it);
      if (ticket.stage != spawn::Stage::kDone) {
        Done(true, ticket.stage == spawn::Stage::kNone ? "the ask was lost" : ticket.error, ask, ticket.late);
        continue;
      }
      const natives::Entity entity = ticket.entity;
      Call(kSetEntityAsMissionEntity, Args().E(entity).B(true).B(true));
      Call(kSetEntityInvincible, Args().E(entity).B(true));
      Call(kSetVehicleEngineOn, Args().E(entity).B(false).B(true).B(true));
      // A version is a preset, and a preset changes the kit, which only a new vehicle takes
      // (Kerosene's research/vehicles/NOTES.md): put on before anything else.
      Kept kept;
      if (ask.preset) {
        std::vector<uint32_t> had;
        const bool said = game::ItemsOn(entity, &had);
        Call(kApplyVehiclePresetByHash, Args().E(entity).U(ask.preset));
        kept.version.Begin(said ? &had : nullptr, GetTickCount64());
      }
      kept.vehicle.id = ++g_ids;
      kept.vehicle.tag = ask.tag;
      kept.vehicle.ask = ask.number;
      kept.vehicle.model = ask.model;
      kept.vehicle.preset = ask.preset;
      kept.vehicle.entity = entity;
      kept.vehicle.heading = ask.heading;
      for (int i = 0; i < 3; ++i) kept.vehicle.mark[i] = kept.vehicle.position[i] = ask.mark[i];
      kept.vehicle.there = true;
      kept.made_at = g_frame;
      // The look asked for is fitted a moment after it came (kLookFitAfterFrames), while it still fades in; the
      // game's own is read once its version is on.
      kept.want_look = ask.look;
      kept.paint = ask.paint;
      kept.plain = ask.plain;
      kept.look_at = g_frame + (ask.look.empty() && ask.paint.empty() ? kLookCheckFrames : kLookFitAfterFrames);
      float length = 0, width = 0, floor = 0;
      if (Dimensions(ModelKey(ask.model), &length, &width, &floor)) {
        kept.vehicle.length = length;
        kept.vehicle.width = width;
        if (floor > 0.05f && floor < 5.0f) kept.vehicle.floor = floor;
      }
      if (ask.ghost) {
        // Out of the scene: stood on its mark where it would rest, held, seen by nothing and hitting
        // nothing, so it needs no clear place (two passers-by recorded queued on one spot).
        kept.ghost = true;
        game::Freeze(entity, true);
        game::Collides(entity, false);
        game::Show(entity, false);
        Stand(&kept.vehicle, kept.vehicle.floor > 0 ? kept.vehicle.floor : kRestGuess);
        kept.vehicle.settled = true;
        kept.put_at = -1;
      } else {
        Drop(&kept);
      }
      g_fleet.push_back(kept);
      Done(false, "", ask);
      log::Line("vehicles: %s is vehicle %llu (made in %d frames; %.2f m long, %.2f m wide, its origin %.2f m over its floor)",
                ask.model.c_str(), static_cast<unsigned long long>(kept.vehicle.id), ticket.frames, kept.vehicle.length,
                kept.vehicle.width, kept.vehicle.floor);
    }
    // Load collision for the nearest in-flight vehicle so nearby cars finish streaming first.
    if (g_frame % 10 == 0 && !in_flight.empty()) {
      const Ask* nearest = *std::min_element(in_flight.begin(), in_flight.end(),
                                             [&](const Ask* a, const Ask* b) { return dist_sq(*a) < dist_sq(*b); });
      game::LoadCollisionAt(nearest->mark);
    }
    // Launch queued asks nearest to the camera first, up to kVehiclesAsked concurrently.
    const uint64_t now_ms = GetTickCount64();
    while (!spawn::Busy()) {
      struct Active { uint64_t given_at; };
      std::vector<Active> active;
      active.reserve(g_asks.size());
      size_t best_idx = g_asks.size();
      float best_d2 = 0.0f;
      for (size_t i = 0; i < g_asks.size(); ++i) {
        if (g_asks[i].ticket != 0) {
          active.push_back({g_asks[i].given_at});
        } else {
          const float d2 = dist_sq(g_asks[i]);
          if (best_idx == g_asks.size() || d2 < best_d2) {
            best_idx = i;
            best_d2 = d2;
          }
        }
      }
      if (best_idx == g_asks.size() || AsksFull(active, now_ms, kVehiclesAsked)) break;
      Ask& ask = g_asks[best_idx];
      // Made a little over its mark: one made in the ground is thrown out of it.
      const float place[3] = {ask.mark[0], ask.mark[1] + kDropFrom, ask.mark[2]};
      std::string error;
      const uint32_t ticket = spawn::AskVehicle(ModelKey(ask.model), game::ToGame(place), ask.heading, &error);
      if (!ticket) {
        const Ask refused = ask;
        g_asks.erase(g_asks.begin() + static_cast<ptrdiff_t>(best_idx));
        Done(true, error, refused);
        continue;
      }
      ask.ticket = ticket;
      ask.given_at = now_ms;
    }
  }

  for (size_t i = 0; i < g_fleet.size();) {
    Kept& kept = g_fleet[i];
    Vehicle& vehicle = kept.vehicle;
    if (kept.leave) StopSmoke(kept);
    if (kept.leave && (kept.adopted || g_frame - kept.made_at >= kMatureFrames)) {
      natives::Entity entity = vehicle.entity;
      // One of the game's own goes back to it as it is, but a burnt one: it would lie in the street beside the whole one the
      // film has in its place, and that one would drive into it.
      const bool burnt = kept.adopted && game::Exists(entity) && (vehicle.wrecked || game::BurntOut(entity));
      if (burnt) {
        ReleaseTyres(&kept);
        StandThePersonBeside(entity, vehicle.width);
        SinkForGood(entity, true);
      }
      GoDown(&kept);
      if (!kept.adopted && !kept.sat && g_frame - kept.sunk_at < kSunkFrames) {
        ++i;
        continue;
      }
      if (kept.adopted || kept.sat) {
        // The fleet forgets it here; what the game keeps, or makes again at its place, is still the character's.
        const uint64_t model = ModelKey(vehicle.model);
        g_sat_in.Note(entity.a, entity.b, model, vehicle.position);
        g_sat_in.Note(0, 0, model, vehicle.position);
      }
      if (burnt) {
        log::Line("vehicles: vehicle %llu, the game's own, is burnt out: it stays in the game, out of sight", static_cast<unsigned long long>(vehicle.id));
      } else if (kept.adopted) {
        // The game's own, perhaps with the person in it: only let go.
        if (game::Exists(entity)) GiveBack(&kept);
        log::Line("vehicles: vehicle %llu is the game's again", static_cast<unsigned long long>(vehicle.id));
      } else if (kept.sat) {
        if (game::Exists(entity)) RememberSunk(entity, vehicle.position, vehicle.heading);
        log::Line("vehicles: vehicle %llu stays in the game, out of sight: the game keeps a car its character sat in",
                  static_cast<unsigned long long>(vehicle.id));
      } else {
        if (game::Exists(entity)) game::DeleteVehicle(&entity);
        log::Line("vehicles: vehicle %llu is out of the game", static_cast<unsigned long long>(vehicle.id));
      }
      g_fleet.erase(g_fleet.begin() + static_cast<ptrdiff_t>(i));
      continue;
    }
    ++i;
    if (g_frame % 30 == 0) {
      vehicle.there = game::Exists(vehicle.entity);
      if (vehicle.there && !kept.sat && game::VehicleOf(game::Player()) == vehicle.entity) kept.sat = true;
    }
    if (!vehicle.there) { StopSmoke(kept); continue; }
    if (kept.tyres.open() && g_frame - kept.tyres_at > kTyresUntended) ReleaseTyres(&kept);
    const bool parked_frozen = !kept.driven && vehicle.settled && kept.put_at < 0 && kept.drop_at < 0 && !vehicle.wrecked && kept.sunk_at < 0;
    const bool drive_frozen = kept.driven && kept.has_going && !kept.going.moving && !kept.was_moving && (kept.as_is || kept.stay_held) && !vehicle.wrecked && kept.sunk_at < 0;
    const bool ghost_still = kept.ghost && (!kept.driven || (kept.has_going && !kept.going.moving && !kept.was_moving));
    if (!(parked_frozen || drive_frozen || ghost_still) || (static_cast<uint64_t>(g_frame) + vehicle.id) % 30 == 0) {
      float at[3];
      if (game::Where(vehicle.entity, at, nullptr)) {
        for (int k = 0; k < 3; ++k) vehicle.position[k] = at[k];
      }
    }
    const bool burnout = kept.driven && kept.has_going && kept.going.burnout && kept.going.moving &&
                         !vehicle.wrecked && kept.sunk_at < 0;
    if (burnout != kept.burnout) {
      const bool run = burnout || vehicle.engine;
      Call(kSetVehicleEngineOn, Args().E(vehicle.entity).B(run).B(true).B(!run && !kept.adopted));
      Call(kSetVehicleBurnout, Args().E(vehicle.entity).B(burnout));
      kept.burnout = burnout;
    }
    if (kept.sunk_at >= 0) continue;   // on its way out: where Sink put it
    if (vehicle.wrecked) {   // the game's physics have the wreck
      TellSiren(vehicle.entity, kept.siren.Away());
      TellRadio(vehicle.entity, kept.radio.Away());
      TellHorn(vehicle.entity, kept.horn.Away());
      continue;
    }
    KeepLook(&kept);
    KeepSwitches(&kept);
    KeepDamage(&kept);   // before the doors: a repair shuts them
    if (!kept.driven || !kept.has_going) KeepDoors(&kept);
    if (!kept.ghost && !kept.leave) Performance(kept, seconds);
    TireSmoke(kept);
    if (kept.driven) continue;   // on its drive: DriveStep, once the film has had its tick
    if (kept.drop_at >= 0 && g_frame >= kept.drop_at) Drop(&kept);
    if (kept.put_at >= 0) {
      kept.fall.Tick(game_clock::LastRan(), vehicle.position[1] - vehicle.mark[1]);
      const int waited = g_frame - kept.put_at;
      const int wait_limit = vehicle.floor > 0 ? kMostWaitWithFloor : kMostWait;
      const bool landed_still = waited >= kMinSettleFrames && kept.fall.fell() && kept.fall.Over();
      const bool done_waiting = waited >= kSettleFrames && (kept.fall.Over() || waited >= wait_limit);
      if (landed_still || done_waiting) Hold(&kept);
    }
  }
  g_making.waiting = g_asks.size();
  g_making.can = true;
  UpdateFleetFlagsLocked();
  g_can_set.store(true, std::memory_order_release);
}

// Once the film's tick has said where they go, so that a vehicle is told its speed from where the film has just come to. Told a
// tick later, a car was left some centimetres behind in each bend and thrown off by every slow frame. In a tick the film was
// left out of it runs by itself.
uint64_t g_drove_at = 0;   // under g_mutex

// Whether its drive has it slide sideways: its tyres are spun for it then. One that rears up faces another way than its
// heading says and slid by that alone, and the push spins the wheel it rides on.
bool Slides(const Going& g) {
  constexpr float kSlides = 2.0f;   // metres a second
  if (g.afloat || g.flies) return false;
  if (!g.whole) return std::fabs(g.velocity[0] * std::cos(g.turn[2]) - g.velocity[2] * std::sin(g.turn[2])) > kSlides;
  return std::fabs(g.turn[0]) < kRearedUp && std::fabs(SidewaysSpeed(g.velocity, g.turn)) > kSlides;
}

// A helicopter's rotors as its flight has them, its engine on, or off while they stand. It is said in the log as that begins
// and two seconds later.
void TurnRotors(Kept* kept) {
  const Vehicle& vehicle = kept->vehicle;
  if (kept->going.rotor < 0 || !vehicle.engine || kept->leave || kept->ghost) {
    kept->rotor_ticks = 0;
    // Stopped for its flight, and nothing is said of its rotors any more: on again, as the film has it.
    if (kept->rotors_stopped && vehicle.engine && !kept->leave && !kept->ghost) {
      Call(kSetVehicleEngineOn, Args().E(vehicle.entity).B(true).B(true).B(false));
      kept->rotors_stopped = false;
    }
    return;
  }
  constexpr int kEngineAgain = 60, kSaidAgain = 120;   // ticks
  rotors::State now;
  const bool read = rotors::Read(vehicle.entity, &now);
  const bool runs = kept->going.rotor > 0;
  const bool look = kept->rotor_ticks % kEngineAgain == 0 || runs == kept->rotors_stopped;
  if (read && look && runs && (!now.engine || now.held)) {
    // Started at once, or, where the game holds the rotors as they are, not at once: that alone lets go of them.
    Call(kSetVehicleEngineOn, Args().E(vehicle.entity).B(true).B(!now.held).B(false));
  } else if (read && look && !runs && now.engine) {
    // With its engine on they would idle.
    Call(kSetVehicleEngineOn, Args().E(vehicle.entity).B(false).B(true).B(true));
  }
  kept->rotors_stopped = !runs;
  if (read && (kept->rotor_ticks == 0 || kept->rotor_ticks == kSaidAgain)) {
    log::Line("rotors: vehicle %llu is to turn at %.2f; engine %s at %.2f, rotor at %.1f of %.1f%s, blades up %.3f of at most %.3f",
              static_cast<unsigned long long>(vehicle.id), kept->going.rotor, now.engine ? "on" : "off", now.speed, now.turning,
              now.full, now.held ? " (held)" : "", now.bent, now.bent_most);
  }
  if (kept->rotor_ticks <= kSaidAgain) ++kept->rotor_ticks;
  else kept->rotor_ticks = kSaidAgain + 1 + (kept->rotor_ticks - kSaidAgain) % kEngineAgain;
  rotors::Turn(vehicle.entity, kept->going.rotor);
}

bool MotionOf(const natives::Entity& entity, Motion* motion) {
  return game::Velocity(entity, motion->velocity) && game::Spin(entity, motion->spin);
}

// A wreck that was led is the game's: it goes on as its last row had it go, or lies as it lay. Nothing is read of how it moves
// now: that may be what a standing frame made of it.
void LetWreckFall(Kept* kept) {
  const natives::Entity entity = kept->vehicle.entity;
  Motion had;
  if (kept->wreck_held) {
    if (!kept->ghost) game::Freeze(entity, false);
    kept->wreck_held = false;
  } else {
    game::SetVelocity(entity, kept->going.velocity);
    game::SetSpin(entity, kept->going.turning);
    if (!MotionOf(entity, &had)) had = {};
  }
  kept->wreck.Begin(had);
  kept->going.wreck = kept->going.moving = kept->drive.moving = false;
}

// One tick of a wreck that goes as it was recorded (core/wreck_lead.h): it is put where its row has it in each frame of the game's,
// also in those between two of a video's pictures, with the row's speed, or held while that has none. So neither the game's
// physics nor KeepWreckMotion has it: what a standing frame did to it is gone with the next tick.
void TakeWreckAlong(Kept* kept, float passed) {
  const Going& going = kept->going;
  if (!kept->new_going) {
    // Told nothing any more (the camera was left, a recording began): it falls.
    kept->untold += passed;
    if (kept->untold > kDriveUntoldAtMost) LetWreckFall(kept);
    return;
  }
  kept->new_going = false;
  const natives::Entity entity = kept->vehicle.entity;
  float at[3] = {}, turn[3] = {}, lies[3] = {};
  const bool read = game::Origin(entity, at) && game::Turn(entity, turn);
  if (read) TurnBetween(turn, going.turn, lies);
  Driven& drive = kept->drive;
  drive.off = read ? std::hypot(at[0] - going.place[0], at[1] - going.place[1], at[2] - going.place[2]) : 0.0f;
  drive.moving = going.moving && going.rolling;
  if (drive.moving) drive.worst = std::max(drive.worst, drive.off);
  if (drive.moving == kept->wreck_held) {
    game::Freeze(entity, !drive.moving);
    kept->wreck_held = !drive.moving;
  } else if (!drive.moving && read && drive.off <= kDriveStands && std::hypot(lies[0], lies[1], lies[2]) <= kDriveStands) {
    return;   // it lies there
  }
  game::SetTurn(entity, going.turn);
  game::PutOrigin(entity, going.place, going.turn[2]);
  game::SetTurn(entity, going.turn);
  const float still[3] = {};
  game::SetVelocity(entity, drive.moving ? going.velocity : still);
  game::SetSpin(entity, drive.moving ? going.turning : still);
}

// (one, another, for this frame alone)
constexpr float kInOnePlace = 1.5f;   // metres between two origins
constexpr uint64_t kSetEntityNoCollisionEntity = 0x7DDC3C721FC840F9ull;

// Two vehicles of a scene may be in one place (stacked/swapped vehicles), or two recorded/staged
// vehicles may collide along their recorded takes (e.g. a bus ramming a SWAT truck): solid to each
// other, physics shoves them 15+ cm apart every tick while their drives pull them back, causing
// violent frame-to-frame jitter. Stacked staged vehicles are separated permanently; overlapping
// recorded vehicles are separated for this frame alone so collision returns once they part.
void KeepScenesVehiclesApart() {
  static std::vector<std::pair<natives::Entity, natives::Entity>> told;
  constexpr size_t kMostTold = 256;
  const auto active_recorded = [](const Kept& kept) {
    return kept.driven && kept.has_going && (kept.going.staged || kept.going.taken) &&
           kept.vehicle.there && !kept.vehicle.wrecked && !kept.leave && !kept.ghost;
  };
  for (size_t i = 0; i < g_fleet.size(); ++i) {
    if (!active_recorded(g_fleet[i])) continue;
    for (size_t j = i + 1; j < g_fleet.size(); ++j) {
      if (!active_recorded(g_fleet[j])) continue;
      const Vehicle &a = g_fleet[i].vehicle, &b = g_fleet[j].vehicle;
      const float* const at = g_fleet[i].going.place;
      const float* const other = g_fleet[j].going.place;
      const float dist = std::hypot(at[0] - other[0], at[1] - other[1], at[2] - other[2]);
      if (g_fleet[i].going.staged && g_fleet[j].going.staged && dist <= kInOnePlace) {
        const bool known = std::any_of(told.begin(), told.end(), [&](const auto& two) {
          return (two.first == a.entity && two.second == b.entity) || (two.first == b.entity && two.second == a.entity);
        });
        if (!known) {
          Call(kSetEntityNoCollisionEntity, Args().E(a.entity).E(b.entity).B(false));
          if (told.size() >= kMostTold) told.erase(told.begin());
          told.emplace_back(a.entity, b.entity);
          log::Line("vehicles: vehicles %llu (%s) and %llu (%s) are in one place in the scene: they do not touch each other",
                    static_cast<unsigned long long>(a.id), a.model.c_str(), static_cast<unsigned long long>(b.id), b.model.c_str());
        }
        continue;
      }
      const bool either_moving = g_fleet[i].going.moving || g_fleet[j].going.moving;
      const float la = a.length > 0.5f ? a.length : 5.0f, wa = a.width > 0.5f ? a.width : 2.2f;
      const float lb = b.length > 0.5f ? b.length : 5.0f, wb = b.width > 0.5f ? b.width : 2.2f;
      if (dist > 0.55f * (la + lb) + 1.5f || std::fabs(at[1] - other[1]) > 3.5f) continue;
      const float pad = either_moving ? 0.55f : 0.35f;
      const bool planned_hit = VehiclesOverlap(at, g_fleet[i].going.turn[2], VehicleSize{la, wa},
                                               other, g_fleet[j].going.turn[2], VehicleSize{lb, wb}, pad);
      const bool live_hit = !planned_hit &&
                            VehiclesOverlap(a.position, a.heading, VehicleSize{la, wa},
                                            b.position, b.heading, VehicleSize{lb, wb}, pad);
      if (planned_hit || live_hit) {
        Call(kSetEntityNoCollisionEntity, Args().E(a.entity).E(b.entity).B(true));
        Call(kSetEntityNoCollisionEntity, Args().E(b.entity).E(a.entity).B(true));
      }
    }
  }
}

void DriveOn(float) {
  if (!g_has_fleet.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_drove_at == game_clock::Ticks()) return;
  g_drove_at = game_clock::Ticks();
  const float passed = static_cast<float>(game_clock::Last().world);
  KeepScenesVehiclesApart();
  for (Kept& kept : g_fleet) {
    const Vehicle& vehicle = kept.vehicle;
    if (!kept.driven || !kept.has_going || !vehicle.there || kept.sunk_at >= 0) continue;
    if (vehicle.wrecked) {
      if (kept.going.wreck && !kept.leave) TakeWreckAlong(&kept, passed);
      continue;
    }
    TakeAlong(&kept, passed);
    KeepDoors(&kept);
    KeepTyres(&kept, WorldWentOn(game_clock::LastRan()));
    KeepWindows(&kept, WorldWentOn(game_clock::LastRan()));
    TurnRotors(&kept);
    if (kept.leave || kept.ghost) continue;
    const auto& g = kept.going;
    const bool active_wheels = g.moving && HasActiveWheelSpin(g.wheels);
    if (!g.afloat && !g.flies) {
      const float along = g.moving ? (-std::sin(g.turn[2]) * g.velocity[0] - std::cos(g.turn[2]) * g.velocity[2]) : 0.0f;
      if (active_wheels) {
        const double dt = (kept.wheel_time >= 0.0 && std::fabs(g.scene_seconds - kept.wheel_time) < 0.25)
                              ? (g.scene_seconds - kept.wheel_time)
                              : static_cast<double>(passed);
        for (int i = 0; i < kSampledWheels; ++i) kept.wheel_angles[i] -= g.wheels.omega[i] * static_cast<float>(dt);
        kept.wheel_time = g.scene_seconds;
        wheel_feed::Spin(vehicle.entity, g.travel, along, &g.wheels, kept.wheel_angles);
      } else {
        kept.slip.Step(kept.burnout && g.moving, kept.wheel_time >= 0.0 ? g.scene_seconds - kept.wheel_time : -1.0);
        kept.wheel_time = g.scene_seconds;
        wheel_feed::Spin(vehicle.entity, g.travel, along, nullptr, nullptr, &kept.slip);
      }
    }
    if (!g.moving) {
      kept.last_along_time = -1.0;
      continue;
    }
    if (active_wheels) wheel_feed::Play(vehicle.entity, g.wheels);
    if (kept.burnout) {
      steering::SpinTires(vehicle.entity, true);
    } else if (!g.afloat && !g.flies) {
      const float along = -std::sin(g.turn[2]) * g.velocity[0] - std::cos(g.turn[2]) * g.velocity[2];
      const double dt = (kept.last_along_time >= 0.0 && g.scene_seconds > kept.last_along_time &&
                         g.scene_seconds - kept.last_along_time < 0.25)
                            ? (g.scene_seconds - kept.last_along_time)
                            : 0.0;
      const float accel = dt > 1e-4 ? (along - kept.last_along) / static_cast<float>(dt) : 0.0f;
      kept.last_along = along;
      kept.last_along_time = g.scene_seconds;
      if (!active_wheels && Slides(g)) {
        steering::SpinTires(vehicle.entity, false);
      } else if (along > 0.8f && accel > -2.5f) {
        const float thr = std::clamp(0.30f + 0.025f * along + std::max(0.0f, accel) * 0.14f, 0.25f, 1.0f);
        steering::Pedals(vehicle.entity, thr, 0.0f);
      } else if (along > 1.0f && accel < -3.0f) {
        const float brk = std::clamp((-accel - 2.0f) * 0.15f, 0.2f, 1.0f);
        steering::Pedals(vehicle.entity, 0.0f, brk);
      }
    }
  }
}

// In each tick, whether the film has it or not: a wreck goes on from one step of the world to the next as if none of the
// frames between them had been (core/wreck_motion.h). One that is led or held is not the game's (TakeWreckAlong).
void KeepWreckMotion(float) {
  if (!g_has_wrecks.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  const WorldRan ran = game_clock::FrameRan();   // the last frame alone: how it moves now is that one's doing
  for (Kept& kept : g_fleet) {
    const natives::Entity& entity = kept.vehicle.entity;
    Motion now;
    if (!kept.vehicle.wrecked || !kept.vehicle.there || kept.leave || kept.sunk_at >= 0) continue;
    if (kept.wreck_held || (kept.has_going && kept.going.wreck) || !MotionOf(entity, &now)) continue;
    if (!kept.wreck.Tick(ran, now)) continue;
    if (!ran.rests) {
      game::SetVelocity(entity, kept.wreck.kept().velocity);
      game::SpinAsRead(entity, kept.wreck.kept().spin);
    }
    // Told at the first time and at each that is ten times as often.
    if (kept.wreck.put() < std::max(1, kept.wreck_said * 10)) continue;
    kept.wreck_said = kept.wreck.put();
    const float* const had = kept.wreck.before().velocity;
    log::Pass("vehicles: the wreck of vehicle %llu got up to %.1f m/s in %d frames of a standing world, and %s %.1f, %.1f, %.1f",
              static_cast<unsigned long long>(kept.vehicle.id), kept.wreck.worst(), kept.wreck.put(),
              ran.rests ? "is left so: before that it had" : "goes on with", had[0], had[1], had[2]);
  }
}

}  // namespace

void InitDrives() {
  script_tick::AddFrame(&DriveOn, "vehicles on their drives");
  script_tick::AddFrame(&KeepWreckMotion, "wrecks go on by the world's time");
}
void DriveOnNow() { DriveOn(0); }

void Init() {
  const std::string list = PackedList();
  g_kinds = ParseVehicleList(list);
  const std::vector<VehicleModelSize> sizes = ParseVehicleSizes(list);
  KnowVehicleSizes(sizes);
  log::Line("vehicles: %zu kinds listed, %zu models with their sizes", g_kinds.size(), sizes.size());
  script_tick::AddFrame(&Step, "vehicles");
}

const std::vector<VehicleKind>& Kinds() { return g_kinds; }

bool Make(const std::string& model, uint32_t preset, const float mark[3], float heading, uint64_t tag, std::string* error, bool ghost,
          const std::vector<VehiclePart>& look, uint64_t* asked, const std::vector<VehiclePart>& paint, bool plain) {
  if (model.empty()) {
    *error = "which model?";
    return false;
  }
  if (!script_tick::Get().hooked) {
    *error = "the director is not on the game's script thread";
    return false;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  Ask ask;
  ask.model = ModelToMake(model);
  ask.preset = preset;
  for (int i = 0; i < 3; ++i) ask.mark[i] = mark[i];
  ask.heading = heading;
  ask.tag = tag;
  ask.number = ++g_asked;
  ask.ghost = ghost;
  ask.look = look;
  if (look.empty()) ask.paint = paint;
  ask.plain = plain;
  g_asks.push_back(ask);
  if (asked) *asked = ask.number;
  g_making.waiting = g_asks.size();
  UpdateFleetFlagsLocked();
  return true;
}

Making State() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_making;
}

bool Falling() {
  if (!g_has_fleet.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.put_at >= 0 && kept.vehicle.there && !kept.vehicle.wrecked && !kept.driven && !kept.leave && kept.sunk_at < 0 &&
        !kept.fall.Over() && NearTheView(kept.vehicle)) return true;
  }
  return false;
}

void LetFall() {
  if (!g_has_fleet.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    const Vehicle& vehicle = kept.vehicle;
    if (!vehicle.hung || !vehicle.there || vehicle.wrecked || kept.driven || kept.ghost || kept.leave || kept.sunk_at >= 0 ||
        kept.drop_at >= 0 || kept.put_at >= 0 || kept.let_fall >= kLetFallTimes || !NearTheView(vehicle)) continue;
    ++kept.let_fall;
    kept.drops = 0;
    Drop(&kept);
  }
}

std::vector<Vehicle> List() {
  if (!g_has_fleet.load(std::memory_order_acquire)) return {};
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<Vehicle> out;
  for (const Kept& kept : g_fleet) {
    if (!kept.leave) out.push_back(kept.vehicle);
  }
  return out;
}

bool Find(uint64_t id, Vehicle* out) {
  if (!g_has_fleet.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.id == id && !kept.leave) {
      *out = kept.vehicle;
      return true;
    }
  }
  return false;
}

bool Owns(const natives::Entity& entity) {
  if (!g_has_fleet.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.entity.a == entity.a && kept.vehicle.entity.b == entity.b) return true;
  }
  return false;
}

bool OutOfSight(const natives::Entity& entity) {
  if (!g_has_work.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  return std::any_of(g_sunk.begin(), g_sunk.end(), [&](const SunkCar& one) { return one.entity == entity; }) ||
         std::any_of(g_fleet.begin(), g_fleet.end(), [&](const Kept& kept) {
           return kept.vehicle.entity == entity && (kept.leave || kept.sunk_at >= 0 || kept.vehicle.wrecked);
         });
}

bool SatIn(const natives::Entity& entity, uint64_t model, const float place[3]) {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_sat_in.Has(entity.a, entity.b, model, place);
}

// Where something of the game's may stand in it now; false for one that cannot be stood in.
bool FootingOf(const Kept& kept, FilmsFooting* out) {
  const Vehicle& vehicle = kept.vehicle;
  FilmsVehicleNow now;
  now.there = vehicle.there;
  now.out = kept.ghost || kept.leave || kept.sunk_at >= 0;
  now.stands = vehicle.settled || kept.put_at >= 0;
  now.driven = kept.driven;
  now.wrecked = vehicle.wrecked;
  now.told = kept.has_going && (!vehicle.wrecked || kept.going.wreck);
  if (!CanBeStoodIn(now)) return false;
  std::copy_n(kept.driven ? kept.going.place : vehicle.mark, 3, out->box.ground);
  out->box.heading = kept.driven ? kept.going.turn[2] : vehicle.heading;
  out->box.size = {vehicle.length, vehicle.width};
  if (kept.driven) {
    out->box.ground[1] -= vehicle.lift > 0 ? vehicle.lift : vehicle.floor > 0 ? vehicle.floor : kRestGuess;
    // One that stands on its nose covers less ground.
    out->box.size.length = std::max(vehicle.width, vehicle.length * std::fabs(std::cos(kept.going.turn[0])));
    out->off = std::hypot(kept.going.place[0] - vehicle.mark[0], kept.going.place[2] - vehicle.mark[2]);
  }
  return true;
}

uint64_t Meets(const natives::Entity& entity, const SolidBox& box, bool driven, bool* touches) {
  *touches = false;
  if (!g_has_fleet.load(std::memory_order_acquire)) return 0;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    const Vehicle& vehicle = kept.vehicle;
    FilmsFooting films;
    if (!FootingOf(kept, &films)) continue;
    const VehicleSize &mine = box.size, &its = films.box.size;
    const bool sized = mine.length > 0 && its.length > 0;
    const float reach = sized ? (mine.length + mine.width + its.length + its.width) / 2 + kTouchesWithin : kMeetsWithin;
    if (std::hypot(box.ground[0] - films.box.ground[0], box.ground[2] - films.box.ground[2]) > reach) continue;
    if (StandsInAFilms(box, films, driven)) return vehicle.id;
    // What one on its way, or stopped somewhere on it, has run into and only touches belongs to the film.
    if (driven || !vehicle.settled || vehicle.wrecked) continue;
    if (kept.driven && (kept.going.moving ||
                        std::hypot(kept.going.place[0] - vehicle.mark[0], kept.going.place[2] - vehicle.mark[2]) > kStillAtItsStart)) continue;
    *touches = Call(kIsEntityTouchingEntity, Args().E(vehicle.entity).E(entity)).Bool();
    // One that was pushed off its mark was in touch with what is there. On the same ground: not on the floor above in a car park.
    if (*touches || (kept.pushed_off && sized && std::fabs(box.ground[1] - vehicle.mark[1]) < kSameGround &&
                     VehiclesOverlap(vehicle.mark, vehicle.heading, {vehicle.length, vehicle.width}, box.ground, box.heading, mine, 0.0f))) {
      return vehicle.id;
    }
  }
  return 0;
}

void Footings(std::vector<FilmsFooting>* out) {
  if (!g_has_fleet.load(std::memory_order_acquire)) {
    out->clear();
    return;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  out->clear();
  for (const Kept& kept : g_fleet) {
    if (FilmsFooting films; FootingOf(kept, &films)) out->push_back(films);
  }
}

FilmsStay StayNow(const Kept& kept) {
  const Vehicle& vehicle = kept.vehicle;
  FilmsStay now;
  now.tag = vehicle.tag;
  std::copy_n(vehicle.mark, 3, now.mark);
  now.known = kept.has_going || (vehicle.settled && !kept.driven && !vehicle.wrecked);
  if (kept.has_going) now.drive = kept.going.track;
  return now;
}

FilmsStay StayOf(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.id == id) return StayNow(kept);
  }
  return {};
}

bool Keeps(const FilmsStay& was) {
  if (!g_has_work.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  return std::any_of(g_fleet.begin(), g_fleet.end(), [&](const Kept& kept) { return !kept.leave && IsTheSameStay(was, StayNow(kept)); }) ||
         std::any_of(g_asks.begin(), g_asks.end(), [&](const Ask& ask) {
           FilmsStay to_come;
           to_come.tag = ask.tag;
           std::copy_n(ask.mark, 3, to_come.mark);
           return IsTheSameStay(was, to_come);
         });
}

void LandAgain(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.driven) continue;
    const bool falls = !kept.vehicle.settled && kept.put_at >= 0;   // onto that: from the beginning
    if ((!falls && (!kept.vehicle.settled || kept.vehicle.landed)) || !kept.met.Once()) continue;
    if (falls) {
      Drop(&kept);
      continue;
    }
    kept.vehicle.hung = true;
    kept.pushed_off = false;
    kept.let_fall = 0;
  }
}

bool Move(uint64_t id, const float mark[3], float heading) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    for (int i = 0; i < 3; ++i) kept.vehicle.mark[i] = mark[i];
    kept.vehicle.heading = heading;
    kept.vehicle.settled = false;
    kept.driven = false;
    kept.lent = false;
    kept.has_going = false;
    kept.stay_held = false;
    kept.drive = Driven{};
    const uint64_t which = id;
    script_tick::Post([which] {
      std::lock_guard<std::mutex> inner(g_mutex);
      for (Kept& one : g_fleet) {
        if (one.vehicle.id == which && !one.leave && one.vehicle.there) Carry(&one);
      }
    });
    return true;
  }
  return false;
}

void SetSteering(float sign, bool follow, float gain) {
  g_steer_sign.store(std::isfinite(sign) ? sign : 0.0f, std::memory_order_relaxed);
  g_steer_follow.store(follow, std::memory_order_relaxed);
  g_steer_gain.store(std::isfinite(gain) ? gain : 1.0f, std::memory_order_relaxed);
}

float Steering() { return g_steer_sign.load(std::memory_order_relaxed); }

bool Go(uint64_t id, const Going& going) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    if (!kept.driven || !kept.has_going) {
      kept.drive = Driven{};
      kept.drive.on = true;
      kept.was_moving = false;
      kept.has_last = false;
      kept.stay_held = false;
      kept.put_so = 0;
      kept.put_at = -1;
      kept.drop_at = -1;
      // Driven vehicles are explicitly placed by their recorded drive pose: cancel any passive wheel-drop wait
      // immediately so Falling() and PlayWaitsForTheScene never stall waiting on a drop that Go() overrides.
      kept.vehicle.settled = true;
      kept.vehicle.hung = false;
    }
    kept.driven = true;
    kept.lent = false;
    kept.has_going = true;
    kept.new_going = true;
    kept.untold = 0;
    kept.going = going;
    return true;
  }
  return false;
}

bool Release(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    LetGo(&kept);
    kept.lent = false;
    return true;
  }
  return false;
}

void PersonPlays(bool plays) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_persons_game = plays;
}

// Held at a place, with this turn.
void HeldAt(Kept* kept, const float place[3], const float turn[3]) {
  const natives::Entity entity = kept->vehicle.entity;
  game::Freeze(entity, true);
  game::SetTurn(entity, turn);
  game::PutOrigin(entity, place, turn[2]);
  game::SetTurn(entity, turn);
  std::copy_n(place, 3, kept->vehicle.position);
  kept->stay_held = false;
  kept->put_at = kept->drop_at = -1;
  kept->vehicle.settled = true;
}

// Whoever else sits in a vehicle that goes back without the person, beside it where it is. Not the film's people.
void OthersOut(const natives::Entity& vehicle, const float at[3], float heading, float width, const natives::Entity& player,
               const std::vector<actors::Actor>& cast) {
  float stands[3] = {};
  const bool found = StandsUnder(vehicle, at, stands);
  const int places = std::clamp(game::PlacesOn(game::ModelOf(vehicle)), 2, 32);
  for (int seat = -1; seat < places - 1; ++seat) {
    const natives::Entity rider = game::InSeat(vehicle, seat);
    if (!rider.valid() || rider == player) continue;
    if (std::any_of(cast.begin(), cast.end(), [&](const actors::Actor& actor) { return actor.ped == rider; })) continue;
    float beside[3] = {};
    Beside(at, seat % 2 == 0 ? heading + 3.14159265f : heading, width, beside);   // on the seat's own side
    if (found) beside[1] = stands[1];
    game::LetGoFromSeat(rider, false);
    game::Put(rider, beside, heading);
  }
}

void TakeBack() {
  if (!g_has_fleet.load(std::memory_order_acquire)) return;
  const std::vector<actors::Actor> cast = actors::List();
  std::lock_guard<std::mutex> lock(g_mutex);
  if (std::none_of(g_fleet.begin(), g_fleet.end(), [](const Kept& kept) { return kept.lent; })) return;
  const natives::Entity player = game::Player();
  const natives::Entity in = player.valid() ? game::VehicleOf(player) : natives::Entity{};
  float person[3] = {}, faces = 0;
  bool on_foot = player.valid() && !in.valid() && game::Where(player, person, &faces);
  struct Back {
    float ground[3], heading, over;
    VehicleSize size;
  };
  std::vector<Back> backs;
  for (Kept& kept : g_fleet) {
    if (!kept.lent || kept.leave) continue;   // one that leaves has its driver put beside it (Step)
    kept.lent = false;
    kept.was_lent = true;
    Vehicle& vehicle = kept.vehicle;
    float at[3] = {}, turn[3] = {};
    if (!game::Exists(vehicle.entity) || !game::Origin(vehicle.entity, at)) continue;   // KeepVehicles makes another
    games_cars::TakenBack(vehicle.entity);
    if (game::BurntOut(vehicle.entity)) {   // ... also of one that burnt out: it is not made whole
      games_cars::Release(vehicle.entity);
      vehicle.wrecked = true;
      kept.adopted = false;   // sunk and gone, not given back to the street
      kept.leave = true;
      log::Line("vehicles: vehicle %llu burnt out while the person had it: another is made", static_cast<unsigned long long>(vehicle.id));
      continue;
    }
    game::Turn(vehicle.entity, turn);
    // Where the film has it: on its mark, or where its drive is at the playhead (KeepDrives' next Go has it there).
    Back back{};
    back.over = vehicle.lift > 0 ? vehicle.lift : vehicle.floor;
    for (int i = 0; i < 3; ++i) back.ground[i] = kept.lent_drives ? kept.going.place[i] : vehicle.mark[i];
    if (kept.lent_drives) back.ground[1] -= back.over;
    back.heading = kept.lent_drives ? kept.going.turn[2] : vehicle.heading;
    back.size = {vehicle.length, vehicle.width};
    backs.push_back(back);
    const bool in_it = in.valid() && in == vehicle.entity;
    float left[3] = {};
    const bool behind = in_it && WhereItsDriverGoes(at, back.ground) == DriverGoes::StaysBehind && StandsUnder(vehicle.entity, at, left);
    if (behind) game::LetGoFromSeat(player, false);
    constexpr float kStands[3] = {};
    game::SetVelocity(vehicle.entity, kStands);   // it may still be driven
    kept.driven = false;
    kept.has_going = false;
    kept.drive = Driven{};
    if (!in_it || behind) OthersOut(vehicle.entity, at, turn[2], vehicle.width, player, cast);
    // Where nothing of it changed it stands as it had come to rest, not let down once more: a take may begin at once.
    const bool as_it_stood = kept.stood && !kept.ghost && vehicle.heading == kept.stood_heading && std::equal(vehicle.mark, vehicle.mark + 3, kept.stood_mark);
    if (kept.lent_drives) {
      HeldAt(&kept, kept.going.place, kept.going.turn);
    } else if (as_it_stood) {
      HeldAt(&kept, kept.stood_at, kept.stood_turn);
    } else {
      Carry(&kept);
    }
    if (behind) {
      game::Put(player, left, turn[2]);
      games_cars::PutOut(vehicle.entity);
      std::copy_n(left, 3, person);
      faces = turn[2];
      on_foot = true;
    }
    if (kept.lent_drives) kept.driven = true;
    if (!kept.want_look.empty()) {   // it may have been to one of the game's shops
      if (kept.vehicle.preset && !kept.plain && !kept.paints_refused) {
        kept.preset_coat_tried = false;
        kept.paints_unlocked = false;
      }
      kept.look_tries = 0;
      kept.look_known = false;
      kept.look_at = g_frame;
    }
    // What the person switched on it, and an engine the game stopped as they got out: told again.
    kept.engine_known = false;
    kept.told_switches = SwitchedByHand(kept.want_switches, kept.switches_told ? &kept.told_switches : nullptr);
    kept.switches_told = true;
    kept.switches_at = g_frame;
    log::Line("vehicles: vehicle %llu is back where the film has it, %.0f m from where the person left it%s", static_cast<unsigned long long>(vehicle.id),
              std::hypot(at[0] - back.ground[0], at[2] - back.ground[2]), behind ? "; they stay there" : in_it ? ", with them in it" : "");
  }
  // Once all are back: nobody on foot is left inside one.
  for (const Back& back : backs) {
    if (!on_foot || !InItsPlace(person, back.ground, back.heading, back.size)) continue;
    const float origin[3] = {back.ground[0], back.ground[1] + back.over, back.ground[2]};
    float beside[3] = {};
    Beside(origin, back.heading, back.size.width, beside);
    game::Put(player, beside, faces);
    break;
  }
  UpdateFleetFlagsLocked();
}

bool Seat(uint64_t id, const natives::Entity& ped, int seat) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    const natives::Entity entity = kept.vehicle.entity;
    script_tick::Post([entity, ped, seat] { game::Seat(ped, entity, seat); });
    return true;
  }
  return false;
}

bool PersonOut(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id) continue;
    if (!StandThePersonBeside(kept.vehicle.entity, kept.vehicle.width)) return false;
    kept.sat = true;
    return true;
  }
  return false;
}

bool PersonOutEntity(const natives::Entity& entity) {
  if (!entity.valid()) return false;
  float length = 0, width = 2.2f, floor = 0;
  BoxOf(game::ModelOf(entity), &length, &width, &floor);
  return StandThePersonBeside(entity, width);
}

float DriveSpeed(uint64_t id) {
  if (!g_has_fleet.load(std::memory_order_acquire)) return 0.0f;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.id != id) continue;
    if (!kept.driven || !kept.going.moving) return 0.0f;
    constexpr float kRocks = 0.5f;   // up and down, as somebody gets in or it stands on its springs
    const float up = std::max(0.0f, std::fabs(kept.going.velocity[1]) - kRocks);
    return std::hypot(kept.going.velocity[0], up, kept.going.velocity[2]);
  }
  return 0.0f;
}

uint64_t Adopt(const natives::Entity& entity, const std::string& model, uint32_t preset, uint64_t tag, float lift, bool wrecked) {
  if (!entity.valid()) return 0;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.entity == entity && !kept.leave) {
      kept.vehicle.tag = tag;
      kept.vehicle.wrecked = kept.vehicle.wrecked || wrecked;
      kept.engine_known = false;   // the person drove it: the game may have stopped it since
      kept.found = true;           // the recording says how it began, not how it is now
      kept.damage_watched = kept.damage_left = kept.to_mend = kept.to_wash = false;
      kept.mend_at = -1;
      UpdateFleetFlagsLocked();
      return kept.vehicle.id;
    }
  }
  Kept kept;
  kept.vehicle.id = ++g_ids;
  kept.vehicle.tag = tag;
  kept.vehicle.model = model;
  kept.vehicle.preset = preset;
  kept.vehicle.entity = entity;
  kept.vehicle.lift = lift;
  kept.vehicle.settled = true;
  kept.vehicle.landed = true;
  kept.vehicle.engine = true;
  kept.engine_known = false;
  kept.vehicle.there = true;
  kept.vehicle.wrecked = wrecked;
  kept.made_at = g_frame;
  kept.driven = true;
  kept.adopted = true;
  kept.vehicle.of_the_game = true;
  kept.found = true;
  kept.siren.Unknown();
  kept.look_at = g_frame + 1;   // its look as the person drove it, read on the next tick
  g_fleet.push_back(kept);
  UpdateFleetFlagsLocked();
  games_cars::Taken(entity);
  const uint64_t id = kept.vehicle.id;
  const uint64_t key = ModelKey(model);
  script_tick::Post([entity, id, key] {
    // The game keeps it from now on, as it keeps one the director made.
    games_cars::Claim(entity);
    float length = 0, width = 0, floor = 0;
    const bool sized = Dimensions(key, &length, &width, &floor);
    float at[3] = {};
    float heading = 0;
    const bool placed = game::Where(entity, at, &heading);
    // A taxi of the street is the plain one in the film (RecordedVersion), but this one still has its changing pictures.
    const std::vector<VehiclePart> look = Read(entity);
    const uint32_t taxi = LivingTaxi(key, ReadVersion(entity, key, look), look);
    std::lock_guard<std::mutex> inner(g_mutex);
    for (Kept& one : g_fleet) {
      if (one.vehicle.id != id) continue;
      if (taxi != 0) one.vehicle.preset = taxi;
      if (sized) {
        one.vehicle.length = length;
        one.vehicle.width = width;
        if (floor > 0.05f && floor < 5.0f) one.vehicle.floor = floor;
      }
      if (placed) {
        for (int i = 0; i < 3; ++i) one.vehicle.position[i] = at[i];
        one.vehicle.mark[0] = at[0];
        one.vehicle.mark[1] = at[1] - one.vehicle.lift;
        one.vehicle.mark[2] = at[2];
        one.vehicle.heading = heading;
      }
    }
  });
  log::Line("vehicles: the %s the person drove is vehicle %llu", model.c_str(), static_cast<unsigned long long>(id));
  return id;
}

bool BoxOf(uint64_t model, float* length, float* width, float* floor) { return Dimensions(model, length, width, floor); }

float FloorOf(uint64_t model) {
  float length = 0, width = 0, floor = 0;
  return Dimensions(model, &length, &width, &floor) && floor > 0.05f && floor < 5.0f ? floor : 0.0f;
}

uint64_t IdOf(const natives::Entity& entity) {
  if (!g_has_fleet.load(std::memory_order_acquire)) return 0;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.entity == entity && !kept.leave) return kept.vehicle.id;
  }
  return 0;
}

int LogTheTrace() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!std::exchange(g_tracing, true)) log::Line("trace: the drives' ticks are kept from now on");
  int last = -10;
  for (const Traced& t : g_trace) {
    if (t.frame != last + 1) log::Line("trace: ----");
    last = t.frame;
    log::Line("trace: %d step %.4f what %d off %.3f along %.2f before %.2f after %.2f ahead %.3f aside %.3f up %.3f turned %.4f "
              "steer %.3f wheels %.3f leans %.4f vehicle %llu", t.frame, t.step, t.what, t.off, t.along, t.before, t.after, t.ahead, t.aside, t.up, t.turned,
              t.steer, t.wheels, t.leans, static_cast<unsigned long long>(t.vehicle));
  }
  const int count = static_cast<int>(g_trace.size());
  g_trace.clear();
  return count;
}

Driven DriveOf(uint64_t id) {
  if (!g_has_fleet.load(std::memory_order_acquire)) return Driven{};
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.id == id && !kept.leave) return kept.drive;
  }
  return Driven{};
}

bool SetVisible(uint64_t id, bool visible) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    if (kept.vehicle.visible != visible) {
      kept.vehicle.visible = visible;
      const natives::Entity entity = kept.vehicle.entity;
      const bool shown = visible && !kept.ghost;
      script_tick::Post([entity, shown] { game::Show(entity, shown); });
    }
    return true;
  }
  return false;
}

bool LookOf(uint64_t id, std::vector<VehiclePart>* look) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    if (!kept.look_known || kept.vehicle.wrecked) return false;
    *look = kept.look;
    return true;
  }
  return false;
}

VersionNow VersionOn(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const uint64_t now = GetTickCount64();
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.id == id && !kept.leave) return {!kept.version.waits() && kept.version.came(), kept.version.Whole(now), kept.version.MayComeYet(now)};
  }
  return {};
}

void ReadLookAgain(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave || !kept.look_known || kept.look_at >= 0) continue;
    kept.look_at = g_frame + VersionComesOn::kEvery;
    kept.look_again = true;
  }
}

bool SetLook(uint64_t id, const std::vector<VehiclePart>& look, bool version_adds) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    kept.version_adds = version_adds;
    if (kept.want_look == look) return true;
    kept.want_look = look;
    kept.paints_refused = false;
    kept.preset_coat_tried = false;
    kept.paints_unlocked = false;
    kept.look_tries = 0;
    kept.look_known = false;
    kept.look_at = g_frame;
    return true;
  }
  return false;
}

void FitLayersAgain() {
  if (!g_has_fleet.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  const ULONGLONG now = GetTickCount64();
  for (Kept& kept : g_fleet) {
    if (kept.layer_rounds <= 0 || now < kept.layer_next || kept.look_at >= 0 || !kept.vehicle.there || kept.leave || kept.vehicle.wrecked) continue;
    --kept.layer_rounds;
    const bool waited = kept.layer_next != 0;   // not one a video asked for at once: the layer's picture may still be on its way
    kept.layer_next = now + kLayerEveryMs;
    const uint32_t layer = LayerOf(kept.want_look);
    if (!layer) continue;
    if (waited && kept.layer_rounds == 0 && !LayerIsIn(layer)) g_layers_in.push_back(layer);
    Call(kRemovePart, Args().E(kept.vehicle.entity).U(layer));
    kept.layer_at = g_frame + kLookCheckFrames;
    log::Line("vehicles: vehicle %llu: its second livery layer goes on again", static_cast<unsigned long long>(kept.vehicle.id));
  }
}

void AskLayersAgain() {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (!LayerOf(kept.want_look) || StaysAsItCame(kept.vehicle.preset, kLayerSlot)) continue;
    kept.layer_rounds = std::max(kept.layer_rounds, 1);
    kept.layer_next = 0;
  }
}

bool LooksToCome() {
  if (!g_has_fleet.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  const ULONGLONG now = GetTickCount64();
  return std::any_of(g_fleet.begin(), g_fleet.end(), [&](const Kept& kept) {
    return kept.vehicle.there && !kept.leave && !kept.vehicle.wrecked && ((kept.layer_rounds > 0 && now >= kept.layer_next) || kept.layer_at >= 0 || kept.look_at >= 0);
  });
}

void GiveTyresBack(const natives::Entity& entity, bool tyres, bool shield) {
  if (tyres) damage::TyresCanBurst(entity, true);
  if (shield) Call(kSetEntityInvincible, Args().E(entity).B(true));
}

void SirenOff(const natives::Entity& entity) {
  TellSiren(entity, {0, 0, 0});
  TellRadio(entity, 0);
  TellHorn(entity, 0);
}

void FilmAt(double seconds, bool plays, bool runs) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_film_frame = g_frame;
  g_film_runs = runs;
  for (Kept& kept : g_fleet) {
    if (!kept.damage_watched || !kept.vehicle.there || kept.vehicle.wrecked || kept.leave || kept.sunk_at >= 0) continue;
    DamageLook look;
    if (kept.damage.LooksFirst(seconds) && g_frame >= kept.damage_from && LookAtDamage(kept, &look)) kept.damage.Looked(look);
    const DamageWatch::Do now = kept.damage.Tick(seconds, plays);
    kept.to_mend = now == DamageWatch::Do::Mend;
    kept.to_wash = kept.to_wash || now == DamageWatch::Do::Wash;
  }
}

bool MendsToCome() {
  if (!g_has_fleet.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  return std::any_of(g_fleet.begin(), g_fleet.end(), [](const Kept& kept) {
    if (!kept.vehicle.there || kept.leave || kept.vehicle.wrecked || kept.sunk_at >= 0) return false;
    const bool tyres = kept.driven && kept.has_going && kept.going.has_tyres && (kept.tyres.due() || g_frame < kept.tyres_from);
    const bool windows = kept.driven && kept.has_going && kept.going.has_windows && kept.windows.Due(kept.going.windows);
    return kept.to_mend || kept.mend_at >= 0 || ((tyres || windows) && FilmHasThem());
  });
}

bool SetSwitches(uint64_t id, const VehicleSwitches& switches) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    // A vehicle just made has the game's own: nothing to tell while nothing is asked.
    if (kept.switches_told ? kept.want_switches == switches && kept.told_switches == switches
                           : switches.Default() && kept.switches_at < 0) {
      kept.want_switches = switches;
      return true;
    }
    if (kept.want_switches != switches || kept.switches_at < 0) kept.switches_at = g_frame;
    kept.want_switches = switches;
    return true;
  }
  return false;
}

bool SwitchesOf(uint64_t id, VehicleSwitches* switches) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    if (!kept.switches_told) return false;
    *switches = kept.told_switches;
    return true;
  }
  return false;
}

std::vector<VehiclePart> ReadLook(const natives::Entity& vehicle) {
  return vehicle.valid() ? Read(vehicle) : std::vector<VehiclePart>{};
}

uint32_t ReadVersion(const natives::Entity& vehicle, uint64_t model, const std::vector<VehiclePart>& look) {
  static const std::vector<VehicleKind> versions = [] {   // a sixth of the list
    std::vector<VehicleKind> out;
    uint32_t preset = 0;
    for (const VehicleKind& kind : g_kinds) {
      if (CityVehicle(kind.path, nullptr, &preset) && preset != 0) out.push_back(kind);
    }
    return out;
  }();
  if (!HasVersions(versions, model)) return 0;
  const uint32_t kit = game::ModKitOf(vehicle);
  if (kit == 0) return 0;
  WornVersion worn;
  uint32_t kit_there = 0;
  if (!mod_shop::PresetOf(vehicle, &kit_there, &worn.preset) || kit_there != kit) worn.preset = 0;
  uint32_t version = VersionOf(versions, model, worn, look);
  if (version != 0) return version;
  // Each kit's once: the game makes an array for each answer. The script thread's only.
  static std::map<uint32_t, std::vector<uint32_t>> kits;
  auto asked = kits.find(kit);
  if (asked == kits.end()) {
    std::vector<uint32_t> presets;
    if (!game::PresetsOfKit(vehicle, &presets)) return 0;
    asked = kits.emplace(kit, std::move(presets)).first;
  }
  worn.of_kit = asked->second;
  version = VersionOf(versions, model, worn, look);
  static std::set<std::pair<uint32_t, uint32_t>> said;
  if (said.insert({kit, worn.preset}).second) {
    log::Line("vehicles: a vehicle of model 0x%llX with kit 0x%08X and preset 0x%08X, which the list has not, is taken for %s (0x%08X)",
              static_cast<unsigned long long>(model), kit, worn.preset, version ? "the version its kit has" : "the plain one", version);
  }
  return version;
}

uint8_t DoorsHad(const natives::Entity& vehicle) {
  uint8_t doors = 0;
  for (int door = 0; door < kVehicleDoors; ++door) {
    const natives::Result result = Call(kDoesVehicleHaveDoor, Args().E(vehicle).I(door));
    if (result.ok && (result.cells[0] & 0xFF) != 0) doors = static_cast<uint8_t>(doors | (1u << door));
  }
  return doors;
}

bool ReadDoors(const natives::Entity& vehicle, uint8_t had, DoorsOpen* doors) {
  DoorsOpen now;
  for (int door = 0; door < kVehicleDoors; ++door) {
    if (!((had >> door) & 1u)) continue;
    const natives::Result ratio = Call(kGetVehicleDoorOpen, Args().E(vehicle).I(door));
    if (!ratio.ok) return false;
    now.open[static_cast<size_t>(door)] = PercentOpen(ratio.Float());
  }
  *doors = now;
  return true;
}

bool Wreck(uint64_t id, bool seen) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    if (kept.vehicle.wrecked) return true;
    kept.vehicle.wrecked = true;
    kept.stay_held = false;
    UpdateFleetFlagsLocked();
    const natives::Entity entity = kept.vehicle.entity;
    Motion had;
    if (!script_tick::OnThread() || !MotionOf(entity, &had)) had = {};
    kept.wreck.Begin(had);
    kept.wreck_said = 0;
    kept.wreck_held = false;
    const auto explode = [entity, seen] {
      if (!game::Exists(entity)) return;
      // The director's vehicles are made invincible, which nothing blows up.
      Call(kSetEntityInvincible, Args().E(entity).B(false));
      game::Freeze(entity, false);
      Call(kExplodeVehicle, Args().E(entity).B(seen).B(!seen).E(natives::Entity{}));
    };
    script_tick::Post([id, entity, explode] {
      bool sat = false;
      {
        std::lock_guard<std::mutex> inner(g_mutex);
        for (Kept& one : g_fleet) {
          if (one.vehicle.id != id || !StandThePersonBeside(entity, one.vehicle.width)) continue;
          one.sat = sat = true;
        }
      }
      // The person's character was still in it, and died with it: it goes up a tick later, once the director has the
      // character hidden and safe like anywhere else (core/own_character.h).
      if (sat) script_tick::Post(explode);
      else explode();
    });
    log::Line("vehicles: vehicle %llu blows up%s", static_cast<unsigned long long>(id), seen ? "" : " (silently: the playhead was put past it)");
    return true;
  }
  return false;
}

void LetWreckGo(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id == id && !kept.leave && kept.vehicle.wrecked && kept.has_going && kept.going.wreck) LetWreckFall(&kept);
  }
}

void HoldWreck(uint64_t id, bool held) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    game::Collides(kept.vehicle.entity, !held && !kept.ghost);
    if (!held) {
      LetWreckFall(&kept);
      continue;
    }
    if (kept.vehicle.wrecked && kept.has_going && kept.going.wreck) TakeWreckAlong(&kept, 0);
    kept.vehicle.wrecked = true;
    kept.stay_held = false;
    kept.going.wreck = kept.going.moving = kept.drive.moving = false;
    kept.wreck_held = true;
    game::Freeze(kept.vehicle.entity, true);
    UpdateFleetFlagsLocked();
  }
}

bool WreckRests(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    Motion now = kept.wreck.kept();   // by the world's time; nobody follows one the world blew up
    return (kept.vehicle.wrecked || MotionOf(kept.vehicle.entity, &now)) && WreckLies(now);
  }
  return false;
}

LooksNow HowItLooks(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    const bool mended = kept.mend_at < 0 && !kept.to_mend;
    const bool layer = kept.layer_at < 0 && (kept.layer_rounds <= 0 || GetTickCount64() < kept.layer_next);
    return {kept.look_known, mended && (!kept.has_going || kept.going.condition == 0 || kept.noted.on()), layer};
  }
  return {};
}

bool SetGhost(uint64_t id, bool gone) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    if (kept.ghost != gone) {
      kept.ghost = gone;
      kept.stay_held = false;
      const natives::Entity entity = kept.vehicle.entity;
      const bool shown = kept.vehicle.visible && !gone;
      const bool wreck = kept.vehicle.wrecked && !kept.wreck_held;   // no drive holds it
      script_tick::Post([entity, gone, shown, wreck] {
        if (wreck) game::Freeze(entity, gone);
        game::Collides(entity, !gone);
        game::Show(entity, shown);
      });
    }
    return true;
  }
  return false;
}

bool Size(const std::string& model, float* length, float* width, float* floor, std::string* error) {
  bool known = false;
  const uint64_t key = ModelKey(model);
  if (!script_tick::Run([&] { known = Dimensions(key, length, width, floor); }, 2000, error)) return false;
  if (!known) *error = "the game has no box for this model";
  return known;
}

bool Failed(uint64_t ask, std::string* note, uint32_t* late) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto found = g_failures.find(ask);
  if (found == g_failures.end()) return false;
  if (note) *note = found->second.why;
  if (late) *late = found->second.late;
  g_failures.erase(found);
  return true;
}

void ForwardSpeed(const natives::Entity& entity, float speed) { Call(kSetVehicleForwardSpeed, Args().E(entity).F(speed).B(false)); }

float SpeedOf(const natives::Entity& entity) {
  const natives::Result speed = Call(kGetEntitySpeed, Args().E(entity));
  return speed.ok ? speed.Float() : -1.0f;
}

bool SetEngine(uint64_t id, bool on) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    if (kept.vehicle.engine != on || !kept.engine_known) {
      kept.vehicle.engine = on;
      kept.engine_known = true;
      const natives::Entity entity = kept.vehicle.entity;
      const bool keep_off = !on && !kept.adopted;   // only disable auto-start when turning the engine off
      script_tick::Post([entity, on, keep_off] { Call(kSetVehicleEngineOn, Args().E(entity).B(on).B(true).B(keep_off)); });
    }
    return true;
  }
  return false;
}

bool SetHorn(uint64_t id, bool on) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    kept.want_horn = kHorns && on;
    return true;
  }
  return false;
}

bool SetRadio(uint64_t id, bool on) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    kept.want_radio = on;
    return true;
  }
  return false;
}

void Tune(uint64_t id, CarTune tune, bool preview) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (auto& kept : g_fleet) if (kept.vehicle.id == id && !kept.leave) {
    kept.tune = tune;
    if (preview) kept.preview = true;
    return;
  }
}

bool RenderPose(uint64_t id, float origin[3], float turn[3], double coming) {
  if (!g_has_fleet.load(std::memory_order_acquire)) return false;
  natives::Entity entity;
  bool has_pose = false, moving = false;
  float vel[3] = {}, spin[3] = {};
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (const Kept& kept : g_fleet) {
      if (kept.vehicle.id != id || kept.leave || !kept.vehicle.there) continue;
      entity = kept.vehicle.entity;
      if (kept.has_render_pose) {
        has_pose = true;
        moving = kept.render_moving;
        std::copy_n(kept.render_origin, 3, origin);
        std::copy_n(kept.render_turn, 3, turn);
        std::copy_n(kept.render_vel, 3, vel);
        std::copy_n(kept.render_spin, 3, spin);
      }
      break;
    }
  }
  if (!entity.valid()) return false;
  if (!has_pose) return game::Origin(entity, origin) && game::Turn(entity, turn);
  if (moving) {
    const WorldRan ran = game_clock::LastRan();
    const float step = coming >= 0 ? static_cast<float>(std::min(coming, 0.1))
                                   : ran.rests ? 0.0f : std::clamp(static_cast<float>(ran.seconds), 0.0f, 0.05f);
    if (step > 0.0f) {
      for (int i = 0; i < 3; ++i) origin[i] += vel[i] * step;
      TurnOn(turn, spin, step);
    }
  }
  return true;
}

bool SyncState(uint64_t id, const VehicleSwitches& switches, CarTune tune, bool engine, bool radio, bool horn) {
  if (!g_has_fleet.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    // SetSwitches
    if (kept.switches_told ? kept.want_switches == switches && kept.told_switches == switches
                           : switches.Default() && kept.switches_at < 0) {
      kept.want_switches = switches;
    } else {
      if (kept.want_switches != switches || kept.switches_at < 0) kept.switches_at = g_frame;
      kept.want_switches = switches;
    }
    // Tune
    kept.tune = tune;
    // SetEngine
    if (kept.vehicle.engine != engine || !kept.engine_known) {
      kept.vehicle.engine = engine;
      kept.engine_known = true;
      const natives::Entity entity = kept.vehicle.entity;
      const bool keep_off = !engine && !kept.adopted;
      script_tick::Post([entity, engine, keep_off] { Call(kSetVehicleEngineOn, Args().E(entity).B(engine).B(true).B(keep_off)); });
    }
    // SetRadio & SetHorn
    kept.want_radio = radio;
    kept.want_horn = kHorns && horn;
    return true;
  }
  return false;
}

void HideAt(const float from[3], const float to[3]) {
  const auto start = game::ToGame(from), end = game::ToGame(to);
  script_tick::Post([start, end] {
    float a[3], b[3];
    game::FromGame(start, a);
    game::FromGame(end, b);
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto car = ProbeCar(a, b);
    if (!OutsideCar(car)) { hide_result = -1; return; }
    Sink(car);
    hide_result = 1;
  });
}

int HideResult() { return hide_result.exchange(0); }

bool Remove(uint64_t id, bool at_once) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Kept& kept : g_fleet) {
    if (kept.vehicle.id != id || kept.leave) continue;
    kept.leave = true;
    // What burns on it goes down with it. The game's own, and one too young, go down later (Step): until then they are not seen.
    if (at_once && !kept.adopted && g_frame - kept.made_at >= kMatureFrames) GoDown(&kept);
    else if (at_once && game::Exists(kept.vehicle.entity)) HideAlone(kept.vehicle.entity);
    return true;
  }
  return false;
}

bool Forget(uint64_t tag) {
  std::lock_guard<std::mutex> lock(g_mutex);
  // Leave in-flight tickets alone: once those finish they are removed by the caller.
  for (size_t i = 0; i < g_asks.size(); ++i) {
    if (g_asks[i].tag != tag || g_asks[i].ticket != 0) continue;
    g_asks.erase(g_asks.begin() + static_cast<ptrdiff_t>(i));
    UpdateFleetFlagsLocked();
    return true;
  }
  return false;
}

void RemoveAllNow(std::vector<LeftEntity>* left) {
  std::string error;
  // The person out of a seat and the vehicles sunk first, a while before they are deleted: see kSunkFrames.
  bool sunk = false;
  script_tick::Run(
      [&sunk] {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (Kept& kept : g_fleet) {
          StopSmoke(kept);
          if (kept.sunk_at < 0 && game::Exists(kept.vehicle.entity)) ReleaseTyres(&kept);
          if (kept.adopted || kept.sunk_at >= 0 || !game::Exists(kept.vehicle.entity)) continue;
          if (StandThePersonBeside(kept.vehicle.entity, kept.vehicle.width)) kept.sat = true;
          Sink(kept.vehicle.entity);
          kept.sunk_at = g_frame;
          sunk = true;
        }
      },
      script_tick::kLeavingWaitMs, &error);
  if (sunk) Sleep(kSunkMs);
  const bool ran = script_tick::Run(
      [] {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (Kept& kept : g_fleet) {
          natives::Entity entity = kept.vehicle.entity;
          if (!game::Exists(entity)) continue;
          if (kept.adopted) GiveBack(&kept, true);
          else if (!kept.sat) game::DeleteVehicle(&entity);  // one the character sat in stays, sunk: see Sink
        }
        KeepSunk(true);
        if (!g_fleet.empty()) log::Line("vehicles: %zu vehicles taken out of the game", g_fleet.size());
        g_fleet.clear();
        g_asks.erase(std::remove_if(g_asks.begin(), g_asks.end(), [](const Ask& a) { return a.ticket == 0; }), g_asks.end());
        UpdateFleetFlagsLocked();
      },
      script_tick::kLeavingWaitMs, &error);
  if (ran) return;
  // The job was given up: it never ran, and the fleet is as it was.
  std::lock_guard<std::mutex> lock(g_mutex);
  size_t count = 0;
  for (const Kept& kept : g_fleet) {
    if (!kept.vehicle.entity.valid()) continue;
    LeftEntity one;
    one.a = kept.vehicle.entity.a;
    one.b = kept.vehicle.entity.b;
    one.model = ModelKey(kept.vehicle.model);
    if (kept.adopted || kept.sat) {
      // It stays: the next plugin gives its tyres back, and one that was open to a burst its shield.
      one.tyres = kept.tyres.held() && kept.tyres.could();
      one.shield = kept.tyres.open() && !kept.adopted && !kept.vehicle.wrecked;
      if (one.tyres || one.shield) left->push_back(one);
      one.tyres = one.shield = false;
      one.siren = kept.siren.touched() || kept.radio.on() || kept.horn.on();
      if (one.siren) left->push_back(one);
      continue;
    }
    one.vehicle = true;
    left->push_back(one);
    ++count;
  }
  log::Line("vehicles: the vehicles stay in the game (%zu for the next plugin to take out): %s", count, error.c_str());
}

}  // namespace gta6d::vehicles
