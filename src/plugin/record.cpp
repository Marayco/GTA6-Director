#include "plugin/record.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <kinhook/core/memory.hpp>

#include "core/clothes_watch.h"
#include "core/feet_height.h"
#include "core/flying_things.h"
#include "core/followed_places.h"
#include "core/gun_place.h"
#include "core/gun_setups.h"
#include "core/gunplay.h"
#include "core/horn_told.h"
#include "core/leads.h"
#include "core/leaps.h"
#include "core/model_key.h"
#include "core/parked_before.h"
#include "core/picture_place.h"
#include "core/piece_shown.h"
#include "core/police_car.h"
#include "core/ran_into.h"
#include "core/recorded_sky.h"
#include "core/recorded_wind.h"
#include "core/recorded_scene.h"
#include "core/followed_gun.h"
#include "core/ride.h"
#include "core/seat_watch.h"
#include "core/slow_world.h"
#include "core/street_watch.h"
#include "core/throw_watch.h"
#include "core/vehicle_lift.h"
#include "core/view_cuts.h"
#include "core/weapon_moves.h"
#include "core/weapon_names.h"
#include "core/world_blasts.h"
#include "core/world_doors.h"
#include "core/worn_version.h"
#include "core/wreck_look.h"
#include "plugin/actors.h"
#include "plugin/keys.h"
#include "plugin/arms.h"
#include "plugin/blasts.h"
#include "plugin/bones.h"
#include "plugin/cast_list.h"
#include "plugin/damage.h"
#include "plugin/game_clock.h"
#include "plugin/game_image.h"
#include "plugin/game_lock.h"
#include "plugin/hunt.h"
#include "plugin/looks.h"
#include "plugin/wheel_feed.h"
#include "plugin/log.h"
#include "plugin/parachute.h"
#include "plugin/place_state.h"
#include "plugin/pools.h"
#include "plugin/population.h"
#include "plugin/props.h"
#include "plugin/rotors.h"
#include "plugin/scenery.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"
#include "plugin/story.h"
#include "plugin/thing_notes.h"
#include "plugin/thing_ways.h"
#include "plugin/throws.h"
#include "plugin/vehicles.h"
#include "plugin/vegetation.h"
#include "plugin/wheel_fx.h"
#include "plugin/wind.h"
#include "plugin/world_doors.h"
#include "plugin/world_things.h"

namespace gta6d::record {
namespace {

std::mutex g_mutex;
std::atomic<bool> g_on{false};   // read without the lock too: a tick reads the game only during a recording
Played g_played;
uint64_t g_ticks = 0;
double g_tick_before = -1;   // the moment of the recording's last tick; below 0 before its first
// The script thread's own: the car whose lift was last measured, and that lift (CarSample::lift).
natives::Entity g_lift_car;
uint64_t g_lift_model = 0;
float g_lift = 0;
float g_floor = 0;
int g_own_seat = -1;   // the character's in that car, at the last tick
natives::Entity g_left_car;   // the one the character was in last in this recording, and whether its engine ran
bool g_left_runs = true;
std::vector<natives::Entity> g_sat_in;   // the vehicles the person was in so far
std::vector<Played::HadVehicle> g_their_cars;   // Played::had
uint64_t g_wreck_looks = 0;
// The vehicles looked at for that.
std::map<std::pair<uint64_t, uint64_t>, WreckLook> g_wreck_seen;
// ... and how far everyone's middle is above their feet, for this recording.
FeetHeights g_feet(actors::kMiddleOverFeet);
FeetHeights g_animal_feet(kAnimalMiddleOverFeet);
std::atomic<bool> g_new{false};   // another recording has begun

// The script thread's own, for this recording: Played::fought, the vehicles the person aimed at, and who is down.
std::vector<natives::Entity> g_fought, g_aimed_cars;
struct Down {
  natives::Entity ped;
  float at[3] = {};   // where they were last limp
};
std::vector<Down> g_down;
natives::Entity g_met;   // what the aim was on in the last tick

bool Has(const std::vector<natives::Entity>& all, const natives::Entity& one) { return std::find(all.begin(), all.end(), one) != all.end(); }

// The person aims at it, or it fights the person.
void Fought(const natives::Entity& who) {
  if (!who.valid() || Has(g_fought, who) || Has(g_aimed_cars, who)) return;
  if (game_lock::IsPed(who)) g_fought.push_back(who);
  else if (game::IsVehicle(who)) g_aimed_cars.push_back(who);
}
void AimsAt(const natives::Entity& what) {
  if (!(what == g_met)) Fought(what);
  g_met = what;
}

// Whether somebody's eyes are over their hips. On the stairs the eyes of one who lies with their head up are some 35 cm over
// them, standing they are 65. Unknown: their skeleton is not there to be read.
constexpr float kEyesOverHips = 0.45f;
enum class Upright { No, Yes, Unknown };
Upright IsUpright(const natives::Entity& ped) {
  float eyes[3], hips[3];
  if (!bones::CameraPoint(ped, 1, eyes) || !bones::CameraPoint(ped, 5, hips)) return Upright::Unknown;
  return eyes[1] - hips[1] < kEyesOverHips ? Upright::No : Upright::Yes;
}

// Whether somebody is down: while they are limp, and after that until they are upright again. Who cannot be looked at is up
// once they are elsewhere.
constexpr float kWentAway = 2.0f;   // metres
bool IsDown(const natives::Entity& ped, const float at[3], bool limp) {
  auto was = std::find_if(g_down.begin(), g_down.end(), [&](const Down& one) { return one.ped == ped; });
  if (limp) {
    if (was == g_down.end()) was = g_down.insert(was, Down{ped, {}});
    std::memcpy(was->at, at, sizeof was->at);
    return true;
  }
  if (was == g_down.end()) return false;
  const Upright is = IsUpright(ped);
  if (is == Upright::No || (is == Upright::Unknown && std::hypot(at[0] - was->at[0], at[2] - was->at[2]) < kWentAway)) return true;
  g_down.erase(was);
  return false;
}

float FeetBelow(const game::Entity& ped, bool on_foot, bool played, bool animal = false) {
  if (animal) return g_animal_feet.Of(ped.a, ped.b, on_foot, false, [&] { return game::AnimalMiddleOverFeet(ped); });
  return g_feet.Of(ped.a, ped.b, on_foot, played, [&] { return game::MiddleOverFeet(ped); });
}

bool IsKnownAnimalModel(uint64_t model) {
  if (model == 0) return false;
  static std::vector<uint64_t> known;
  if (known.empty()) {
    for (const cast_list::Kind& kind : cast_list::All()) {
      if (kind.category.rfind("Animals", 0) == 0) known.push_back(ModelKey(kind.model));
    }
    std::sort(known.begin(), known.end());
  }
  return std::binary_search(known.begin(), known.end(), model);
}

// Everything of a recording is stamped with the seconds the game counted (plugin/game_clock.h), as the film it is put
// into goes by them. By the clock on the wall a hitch while recording was in the take as a car that all but stopped
// for as long, and a recording at an uneven frame rate went faster and slower where the person had not.
double Seconds() { return game_clock::FrameSeconds(); }

uint64_t g_looks = 0;   // ticks the others were followed in: the game's lists are read every fifth, at first with each
constexpr uint64_t kLookEvery = 5, kFirstLooks = 10;
// The game's lists have what is nearest to one ped, a dozen or two, parked cars among them: the person's says nothing of the
// far end of a street. So with each look some of those followed are asked for theirs too, one after the other.
constexpr size_t kHops = 4, kFirstHops = 12;
// A vehicle new to a recording is asked for its model, its driver, the ground under it, its seats and its doors: no more of
// them in one look. Their looks are read one a tick (ReadALook).
constexpr int kNewVehicles = 5, kNewVehiclesAtFirst = 10;
// The script thread's own, for this recording: whose list is next, until which look one that was not followed (nobody in it,
// too far off) is not asked again, and those there was no room for.
size_t g_hop = 0;
std::map<std::pair<uint64_t, uint64_t>, uint64_t> g_not_now;
constexpr uint64_t kNotNowTicks = 60;
// The same for those found around the picture: a cut may be to one who was too far off a moment ago.
std::map<std::pair<uint64_t, uint64_t>, uint64_t> g_not_from_picture;
struct NoRoom {
  bool vehicle = false;
  Waits waits;               // since when it has been where it was at the last look
  Played::Unfollowed near_by;   // a person's: as they were nearest
  bool Told() const { return !vehicle && (near_by.away < kToldWithin || near_by.story > kOfTheStreet); }
};
std::map<std::pair<uint64_t, uint64_t>, NoRoom> g_no_room;
std::set<std::pair<uint64_t, uint64_t>> g_too_full;        // those left out as the recording was full (kMostSamples)
double g_full_from = -1;                                   // since when it was
// The vehicles near that nobody was at the wheel of and that were not followed (Played::nobody_in).
struct NobodyIn {
  bool police = false;   // police stood by it
  bool runs = false;     // and its engine ran then
};
std::map<std::pair<uint64_t, uint64_t>, NobodyIn> g_nobody_in;
// Nearby empty parked cars watched for disturbance (shot, damaged, moved, or blown up): untouched ones stay out of the film.
struct ParkedBaseline {
  ParkedBefore before;   // what its recording begins with, should anything happen to it
  bool asked = false;    // for its siren and its doors (AskAParkedCar)
  ParkedLook look;
  float turn[3] = {};
  bool has_turn = false;
  float away = 0;        // metres, at the last look
  std::vector<VehiclePart> parts;   // Other::parts and Other::version (ReadALook); none: not read yet
  uint32_t version = 0;
};
std::map<std::pair<uint64_t, uint64_t>, ParkedBaseline> g_parked_seen;
ParkedTurn g_parked_turn;
BlastsBeside g_blasts_beside;
std::map<std::pair<uint64_t, uint64_t>, ParkedBefore> g_parked_was;   // of those that are followed since
std::vector<std::pair<uint64_t, uint64_t>> g_look_anew;               // whose look is not kept: read as if it never was (ReadALook)
int g_parked_notes = 0;
constexpr int kMostParkedNotes = 10;   // beside kMostDamageNotes: most of them never come into a film

// Its damage while nothing has happened to it. Of one that is whole nothing more is asked: nor has it a flat tyre.
void NoteAParkedCar(const natives::Entity& car, ParkedBaseline* base) {
  const DamageLook look = {base->look.damage, base->look.dents, base->look.glass};
  TyresBurst tyres;
  if (look.damage > 0 || look.dents > 0 || look.glass) {
    if (const uint8_t on = damage::TyresOn(car); on != 0) damage::ReadTyres(car, on, {}, &tyres);
  }
  const auto note = [&] {
    if (g_parked_notes >= kMostParkedNotes) return 0;
    ++g_parked_notes;
    return damage::Note(car);
  };
  NoteBefore(look, tyres, note, &base->before);
}

// ... and the rest, once: whoever left it may have left a door open. Some fifteen natives, and one a window.
void AskAParkedCar(const natives::Entity& car, ParkedBaseline* base) {
  base->asked = true;
  base->before.siren = game::SirenOn(car);
  base->before.radio = game::RadioOn(car);
  vehicles::ReadDoors(car, vehicles::DoorsHad(car), &base->before.doors);
  if (uint16_t up = 0; kBrokenWindows && damage::WindowsUp(car, kEveryWindow, &up)) base->before.windows = up;
}

// How fast it goes along the ground now, metres a second (a boat bobs where it lies); 0 when the game does not say.
float SpeedOf(const natives::Entity& vehicle) {
  float to[3] = {};
  return game::Velocity(vehicle, to) ? std::hypot(to[0], to[2]) : 0.0f;
}

// A parked car that was watched is followed from `now` on, `added` for the first time: its recording begins as it stood there since it
// was first seen, whole or not. What is read of it from now on is how it is now, `hit` or thrown into the air. One that is followed later,
// on its way from there: from when on it was not there any more.
void StoodUntilNow(const natives::Entity& car, double now, bool hit, Other* added) {
  const std::pair<uint64_t, uint64_t> key(car.a, car.b);
  const auto seen = g_parked_seen.find(key);
  if (seen == g_parked_seen.end()) return;
  ParkedBaseline& base = seen->second;
  for (const double seconds : StoodThere(&base.before, now, hit)) {
    OtherSample stood;
    stood.seconds = seconds;
    std::memcpy(stood.place, base.look.at, sizeof stood.place);
    if (base.has_turn) std::memcpy(stood.turn, base.turn, sizeof stood.turn);
    stood.engine = base.before.engine;
    stood.siren = base.before.siren;
    stood.radio = base.before.radio;
    added->samples.push_back(stood);
  }
  const float down[3] = {base.look.at[0], base.look.at[1] - 3.0f, base.look.at[2]};
  float ground[3] = {};
  if (game::Probe(base.look.at, down, ground, car, 1)) added->lift = LiftOf(base.look.at[1] - ground[1], vehicles::FloorOf(added->model));
  if (base.parts.empty()) g_look_anew.push_back(key);   // what it said nothing to while it was watched counts for nothing
  added->parts = std::move(base.parts);
  added->version = base.version;
  if (!base.look.wreck && g_wreck_seen.find(key) == g_wreck_seen.end()) g_wreck_seen[key].WholeAt(base.before.until);
  g_parked_was[key] = base.before;
  g_parked_seen.erase(seen);
}

// The vehicles within reach as the game's store has them, and the people where the character's list of them is full
// (core/street_watch.h). The script thread's own, for this recording.
StreetWatch g_street, g_crowd;
// Each of the game's lists of what is around a ped has room for so many.
constexpr size_t kNearbyMost = 32;
// So many are asked about in one look at most: of what drives, of what stands with somebody in it, and of a crowd.
constexpr size_t kNewDriving = 10, kNewOccupied = 4, kNewInACrowd = 6;
// Who sits in what stands, and who drives those far off, is looked for with every fourth look.
constexpr uint64_t kSeatLooks = 4;
constexpr size_t kRidersNear = 20;   // of kMostRiders
RecordingBudget g_budget;
size_t g_live_vehicles = kMostVehicles;
size_t g_live_people = kMostPeople;
size_t g_live_riders = kMostRiders;
struct StreetCost {
  uint64_t looks = 0, unread = 0;           // `unread`: the store gave nothing
  double all = 0, stores = 0, longest = 0;  // milliseconds: of all the looks, of that what the stores took, and the longest look
};
StreetCost g_street_looks;
double MillisecondsSince(std::chrono::steady_clock::time_point then) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - then).count();
}

// Those of one of the game's stores within `within` metres by `away`; false when it could not be read.
template <typename Away>
bool PlacedWithin(pools::Kind kind, float within, const Away& away, std::vector<Placed>* out, bool models = false) {
  std::vector<pools::Place> all;
  if (!pools::Places(kind, &all, models)) return false;
  for (const pools::Place& one : all) {
    const float off = away(one.at);
    const bool first = models && (hunt::IsPolice(one.model) || story::OfModel(one.model) > kOfTheStreet);
    if (off <= within) out->push_back({one.number, {one.at[0], one.at[1], one.at[2]}, off, false, first});
  }
  return true;
}

void SayWhatDrove() {
  const StreetCost& had = g_street_looks;
  if (had.looks == 0) return;
  if (had.unread == had.looks) {
    log::Line("record: the game's store of vehicles was not read: who is on its lists was followed");
    return;
  }
  const StreetWatch::Told told = g_street.told();
  const double looks = static_cast<double>(had.looks);
  log::Line("record: %zu vehicles drove within %.0f m, %zu of them were followed, from %.0f to %.0f m off on, %zu of these not from where "
            "they were first seen, and there was no room for %zu; %.0f looks at %.3f ms, %.3f of it for the game's stores, the longest "
            "%.3f ms",
            told.drove, kVehiclesWithin, told.followed, told.nearest, told.farthest, told.late, told.no_room, looks, had.all / looks,
            had.stores / looks, had.longest);
}

// The seat of `car` the ped is on (core/ride.h); -1 on none, as while it gets in. `had`: the one it was on before.
int SeatOf(const game::Entity& car, const game::Entity& ped, int had) {
  if (had >= 0 && game::InSeat(car, had - 1) == ped) return had;
  for (int seat = 0; seat < kMostSeats; ++seat) {
    if (seat != had && game::InSeat(car, seat - 1) == ped) return seat;
  }
  return -1;
}

// Whether the ped is off its seat in `car` (core/seat_watch.h), of the person's character and of those who go with them: `at`
// its middle, `car_at` and `car_turn` the vehicle's origin and turn in the same tick.
struct Sits {
  natives::Entity ped, car;
  SeatWatch watch;
};
std::vector<Sits> g_sits;   // the script thread's own, for this recording

// What each of those played had on them when they were first in this recording.
struct HadOnThem {
  natives::Entity ped;
  std::vector<uint32_t> weapons;
  std::vector<uint32_t> picked_up;   // and what was in their hand since that was not among it
};
std::vector<HadOnThem> g_had;   // the script thread's own
// Whether `weapon`, in the hand of `ped` now, was not on them then. Asked in every tick of theirs, from the first on.
bool PickedUp(const natives::Entity& ped, uint32_t weapon) {
  const auto among = [weapon](const std::vector<uint32_t>& all) { return std::find(all.begin(), all.end(), weapon) != all.end(); };
  const auto known = std::find_if(g_had.begin(), g_had.end(), [&](const HadOnThem& one) { return one.ped == ped; });
  if (known == g_had.end()) {
    g_had.push_back({ped, arms::CarriedBy(ped), {}});
    log::Line("record: %zu weapons on them, 0x%08X in the hand", g_had.back().weapons.size(), weapon);
    g_had.back().weapons.push_back(weapon);
    return false;
  }
  if (weapon == 0 || weapon == kUnarmedWeapon || !arms::KindOf(weapon) || among(known->weapons)) return false;
  if (!among(known->picked_up)) {
    known->picked_up.push_back(weapon);
    log::Line("record: weapon 0x%08X in the hand was not on them when the recording began", weapon);
  }
  return true;
}
bool OffTheSeat(const natives::Entity& ped, const natives::Entity& car, int seat, double now, const float at[3], float heading, const float car_at[3],
                const float car_turn[3]) {
  auto one = std::find_if(g_sits.begin(), g_sits.end(), [&](const Sits& sits) { return sits.ped == ped; });
  if (one == g_sits.end()) one = g_sits.insert(one, Sits{ped, car, {}});
  if (!(one->car == car)) *one = Sits{ped, car, {}};
  return one->watch.Off(now, seat, WithinVehicle(car_at, car_turn, at), heading - car_turn[2]);
}

// One of the others as the script thread goes through them in a tick, in the order of g_played.others.
struct Followed {
  natives::Entity entity;
  bool vehicle = false;
  uint64_t model = 0;
  bool with = false, walked = false;
  bool rider = false;    // a person first seen in a vehicle
  bool animal = false;   // a non-human animal ped
  bool seen = false;     // it has a tick already
  natives::Entity car;   // a person's, at the last tick
  int seat = -1;
  bool has_gun = false;  // a person's Other::gun has a tick: the last of them
  GunTick gun;
  OtherSample last{};    // the last of its samples; at 0 seconds when it has none
  bool taken = false;    // a vehicle the person was in, or somebody who goes with them or whom they fought is: followed as they are
  int missed = 0;        // Other::missed
  float away = 0;        // from the person's character, or from the picture while that is elsewhere
  bool pictured = false; // around the picture: their place goes to nobody who is not
  bool gave_way = false; // Other::gave_way
  uint32_t let_go = 0;   // what was in the hand last, at most kThrownWithin ago
  bool fought = false;   // one of Played::fought: takes no place, and gives none
  bool police = false, left = false, aimed = false;   // Other's
  bool came_near = false;      // Other::came_near
  bool hit = false;            // Other::hit
  bool wheel_known = false;    // who drives it is known, or that it stood there with nobody in it
  double since = 0;      // Other::since
  int story = kOfTheStreet;   // Other::whose
  size_t other_index = 0;     // index in g_played.others
  size_t found_index = ~static_cast<size_t>(0);   // index in `found` for entities added in this tick
  bool is_new() const { return found_index != ~static_cast<size_t>(0); }
  bool gone() const { return !with && (gave_way || missed >= kGoneAfter); }
  // Out of reach: it counts no more, and is looked at now and then, as it may come back.
  bool out() const {
    const float reach = vehicle || rider ? kVehiclesWithin : animal ? kAnimalsWithin : kPeopleWithin;
    return !with && !taken && !fought && away > reach + 100.0f;
  }
};

using EntityPair = std::pair<uint64_t, uint64_t>;
struct EntityPairHash {
  size_t operator()(const EntityPair& k) const noexcept {
    uint64_t h = k.first ^ (k.second * 0x9E3779B97F4A7C15ull);
    h ^= h >> 30;
    h *= 0xBF58476D1CE4E5B9ull;
    h ^= h >> 27;
    h *= 0x94D049BB133111EBull;
    return static_cast<size_t>(h ^ (h >> 31));
  }
};

// Active index list and O(1) lookup state for g_played.others, owned by the script thread.
constexpr size_t kNoSlot = ~static_cast<size_t>(0);
enum : uint8_t { kOtherActive = 0, kOtherGaveWay = 1, kOtherMissedGone = 2 };
std::unordered_map<EntityPair, size_t, EntityPairHash> g_index_of;
std::vector<size_t> g_active_others;
std::vector<size_t> g_active_slot;
std::vector<uint8_t> g_other_state;
std::vector<double> g_other_last_sec;
size_t g_total_other_samples = 0;

void RebuildOthersIndexLocked() {
  g_index_of.clear();
  g_active_others.clear();
  g_active_slot.assign(g_played.others.size(), kNoSlot);
  g_other_state.assign(g_played.others.size(), kOtherActive);
  g_other_last_sec.assign(g_played.others.size(), 0.0);
  g_total_other_samples = 0;
  for (size_t i = 0; i < g_played.others.size(); ++i) {
    const Other& other = g_played.others[i];
    g_index_of.try_emplace({other.entity.a, other.entity.b}, i);
    g_total_other_samples += other.samples.size();
    if (!other.samples.empty()) g_other_last_sec[i] = other.samples.back().seconds;
    if (!other.with && other.gave_way) {
      g_other_state[i] = kOtherGaveWay;
    } else if (!other.with && other.missed >= kGoneAfter) {
      g_other_state[i] = kOtherMissedGone;
    } else {
      g_other_state[i] = kOtherActive;
      g_active_others.push_back(i);
    }
  }
}

// Batched HornOn query for all followed vehicles in one tick under a single game_lock::Under.
constexpr uint32_t kVehicleOfRva = 0xD35050, kHornSoundsRva = 0xFE6E70;
constexpr uint8_t kVehicleOfStarts[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x76, 0x22, 0x70, 0xFF, 0x48, 0x85, 0xC0, 0x74, 0x1E, 0x48};
constexpr uint8_t kHornSoundsStarts[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x85, 0xC9, 0x74, 0x4E, 0x8B, 0x89, 0x9C, 0x00, 0x00, 0x00};

bool BatchHornsKnown() {
  if (game_image::Get().base == 0) return false;
  static const bool known = [] {
    const uintptr_t base = game_image::Get().base;
    uint8_t vehicle_of[sizeof kVehicleOfStarts] = {}, sounds[sizeof kHornSoundsStarts] = {};
    return game_lock::Known() &&
           kinhook::memory::ReadSafe(base + kVehicleOfRva, vehicle_of, sizeof vehicle_of) &&
           kinhook::memory::ReadSafe(base + kHornSoundsRva, sounds, sizeof sounds) &&
           std::memcmp(vehicle_of, kVehicleOfStarts, sizeof vehicle_of) == 0 &&
           std::memcmp(sounds, kHornSoundsStarts, sizeof sounds) == 0;
  }();
  return known;
}

struct HornBatchAsk {
  const natives::Entity* vehicles = nullptr;
  uint8_t* sounds = nullptr;
  size_t count = 0;
  uintptr_t base = 0;
};

void AskHornsBatch(void* with) {
  HornBatchAsk& ask = *static_cast<HornBatchAsk*>(with);
  const auto vehicle_of = reinterpret_cast<uintptr_t (*)(natives::Entity*)>(ask.base + kVehicleOfRva);
  const auto horn_sounds = reinterpret_cast<bool (*)(uintptr_t)>(ask.base + kHornSoundsRva);
  for (size_t i = 0; i < ask.count; ++i) {
    natives::Entity e = ask.vehicles[i];
    if (!e.valid()) continue;
    const uintptr_t vehicle = vehicle_of(&e);
    ask.sounds[i] = (vehicle && horn_sounds(vehicle)) ? 1u : 0u;
  }
}

bool HornsOnBatch(const natives::Entity* vehicles, uint8_t* sounds, size_t count) {
  if (!kHorns || count == 0 || !BatchHornsKnown()) return false;
  HornBatchAsk ask{vehicles, sounds, count, game_image::Get().base};
  return game_lock::Under(&AskHornsBatch, &ask);
}

// Filters the player's own gun ticks while preserving every weapon/place/seat/setup/tint/aim/shoot/reload/target
// edge, a sparse aiming heartbeat (well within kAimGap / kAimPieceAtLeast), and a sparse seated-armed heartbeat
// (well within kThrownWithin) so GunplayOf produces identical results without storing 60 identical idle ticks/s.
bool KeepOwnGunTick(const std::vector<GunTick>& had, const GunTick& gun, bool force, bool sits) {
  if (force || had.empty()) return true;
  const GunTick& prev = had.back();
  if (gun.shooting || prev.shooting) return true;
  if (gun.reloading != prev.reloading) return true;
  if (gun.aiming != prev.aiming) return true;
  if (gun.weapon != prev.weapon || gun.place != prev.place || gun.seat != prev.seat ||
      gun.picked_up != prev.picked_up || gun.setup != prev.setup || gun.tint != prev.tint ||
      gun.parts != prev.parts || gun.threw != 0) {
    return true;
  }
  if (gun.aiming) {
    if (!(gun.target == prev.target)) return true;
    return gun.seconds - prev.seconds >= 0.1;
  }
  if ((sits || gun.seat) && gun.weapon != 0 && gun.weapon != kUnarmedWeapon && gun.seconds - prev.seconds >= 0.25) return true;
  if (!TellsOfAGun(had, gun, false)) return false;
  return false;
}

// Before appending a seated shooting tick (`gun.seat == true`), ensure the gun log already has a preceding
// non-seated hold tick (`seat == false`) with the same weapon and place so GunplayOf (which filters `seat == true`
// samples out of `gun.held` and `gun.aims`) always records the in-vehicle held weapon even when shooting starts
// on the very first tick the weapon appears.
void EnsureSeatedHoldRecorded(std::vector<GunTick>* log, const GunTick& gun) {
  if (!gun.seat || !gun.shooting || !IsAWeapon(gun.weapon)) return;
  for (auto it = log->rbegin(); it != log->rend(); ++it) {
    if (it->seat) continue;
    if (it->weapon == gun.weapon && it->place == gun.place) return;
    break;
  }
  double hold_time = gun.seconds - 1e-4;
  if (!log->empty()) {
    const double prev = log->back().seconds;
    if (!(gun.seconds > prev + 2e-6)) return;
    hold_time = std::max(prev + 1e-6, hold_time);
    if (!(hold_time < gun.seconds)) return;
  }
  GunTick hold = gun;
  hold.seconds = hold_time;
  hold.seat = false;
  hold.shooting = false;
  hold.aiming = false;
  hold.reloading = false;
  hold.threw = 0;
  hold.has_at = false;
  hold.target = {};
  log->push_back(hold);
}

// Whom the person fights counts as this much nearer where the movement of only so many bodies is taken.
constexpr float kFoughtNearer = 0.25f;

// The vehicles whose damage is followed, on the script thread; each as g_played.damage has it at the same place.
struct DamageFollowed {
  natives::Entity car;
  uint8_t tyres_on = 0;
  TyresBurst tyres;
  bool read = false;   // they were read once
  uint64_t next = 0;   // the tick of its next look
  double here = 0;     // when it was followed last
  WindowLog windows;
  uint64_t all_windows = 0;   // the tick from which each of them is asked again, though none is broken
};
std::vector<DamageFollowed> g_damage;
uint64_t g_damage_ticks = 0;
int g_damage_notes = 0;
// The person's vehicle is looked at with each tick, those near every third, the rest every tenth. A look is a native a wheel.
constexpr float kTyresNear = 40.0f;   // metres
constexpr uint64_t kTyreLooks = 3, kTyreLooksFar = 10;
constexpr uint64_t kWindowLooks = 30;   // which windows are up: somebody may roll one down. A vehicle without any: ten times that
constexpr int kMostDamageNotes = 20;   // in one recording: the game keeps each until it ends
// One that was out of sight for longer may be in the film from when it came back on alone: it is noted how it is then, too. Longer than
// any followed goes unread (kOutEvery).
constexpr double kDamageUnseenFor = 1.5;   // seconds

void FollowDamage(const natives::Entity& own, const float place[3], double now) {
  std::vector<std::pair<natives::Entity, bool>> cars;   // each with whether it is near
  if (own.valid()) cars.emplace_back(own, true);
  double began = 0;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    began = g_played.began;
    for (const size_t idx : g_active_others) {
      if (idx >= g_played.others.size()) continue;
      const Other& other = g_played.others[idx];
      if (!other.vehicle || other.gave_way || other.missed > 0) continue;   // not read in this tick
      if (other.samples.empty() || other.samples.back().seconds != now || other.entity == own) continue;
      const float* at = other.samples.back().place;
      cars.emplace_back(other.entity, std::hypot(at[0] - place[0], at[1] - place[1], at[2] - place[2]) < kTyresNear);
    }
  }
  const uint64_t tick = g_damage_ticks++;
  struct Read {
    size_t index = 0;
    bool noted = false, changed = false;   // `note` is of this look; `tyres` are others than before
    bool broke = false;                    // ... and so are its windows
    DamageNote note;
    TyresBurst tyres;
  };
  std::vector<Read> read;
  for (const auto& [car, near_by] : cars) {
    auto at = std::find_if(g_damage.begin(), g_damage.end(), [&](const DamageFollowed& one) { return one.car == car; });
    const bool first = at == g_damage.end();
    if (first) {
      g_damage.push_back({car, damage::TyresOn(car), {}, false, 0, now, {}, 0});
      at = g_damage.end() - 1;
      if (const auto was = g_parked_was.find({car.a, car.b}); was != g_parked_was.end()) at->windows = WindowsBefore(was->second);
    }
    Read look;
    look.noted = first || now - at->here > kDamageUnseenFor;
    at->here = now;
    if (tick < at->next && !look.noted) continue;
    look.index = static_cast<size_t>(at - g_damage.begin());
    at->next = tick + (car == own ? 1 : near_by ? kTyreLooks : kTyreLooksFar);
    TyresBurst tyres;
    const bool known = at->tyres_on != 0 && damage::ReadTyres(car, at->tyres_on, at->tyres, &tyres);
    if (look.noted) {
      DamageLook found;
      if (!damage::Look(car, &found)) found = {};
      look.note = NoteOf(now, found, known ? tyres : TyresBurst{}, [&] {
        if (g_damage_notes >= (first ? kMostDamageNotes : kMostDamageNotes / 2)) return 0;
        ++g_damage_notes;
        return damage::Note(car);
      });
    }
    if (known) {
      if (tyres != at->tyres) {
        log::Line("record: the tyres of a vehicle %.2f s in: flat 0x%02x, on the rim 0x%02x", now - began, tyres.flat, tyres.gone);
      }
      look.changed = !at->read || tyres != at->tyres;
      look.tyres = at->tyres = tyres;
      at->read = true;
    }
    if (bool whole = true; kBrokenWindows && damage::WindowsWhole(car, &whole) && (!whole || tick >= at->all_windows)) {
      const uint16_t had = at->windows.broken();
      if (uint16_t up = 0; damage::WindowsUp(car, at->windows.ToAsk(whole), &up)) {
        at->windows.Add(now, whole, up);
        at->all_windows = tick + (whole && up == 0 ? 10 * kWindowLooks : kWindowLooks);
        look.broke = at->windows.broken() != had;
        if (look.broke) log::Line("record: the windows of a vehicle %.2f s in: broken 0x%03x, before 0x%03x", now - began, at->windows.broken(), had);
      }
    }
    if (look.noted || look.changed || look.broke) read.push_back(look);
  }
  if (read.empty()) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_on || g_new.load()) return;
  while (g_played.damage.size() < g_damage.size()) {
    VehicleDamage kept{g_damage[g_played.damage.size()].car, {}};
    const auto was = g_parked_was.find({kept.car.a, kept.car.b});
    if (was != g_parked_was.end()) kept.log.Stood(was->second.damage, was->second.unnoted);
    g_played.damage.push_back(std::move(kept));
  }
  for (const Read& look : read) {
    DamageLog& kept = g_played.damage[look.index].log;
    if (look.noted) kept.Noted(look.note);
    if (look.changed) kept.Tyres(now, look.tyres);
    if (look.broke) kept.Windows(g_damage[look.index].windows.samples());
  }
}

// What was in the hand last, of the ticks up to `now`, at most kThrownWithin before; 0 for nothing.
uint32_t LetGo(const std::vector<GunTick>& gun, double now) {
  for (auto it = gun.rbegin(); it != gun.rend() && now - it->seconds <= kThrownWithin; ++it) {
    if (IsAWeapon(it->weapon) && InAHand(it->place)) return it->weapon;
  }
  return 0;
}

// The weapon of the person's character as it was read last, on the script thread, and of which ped.
GunThere g_own_gun;
natives::Entity g_own_gun_of;

// What somebody threw in this recording and is not over yet, on the script thread (core/throw_watch.h).
struct Thrown {
  natives::Entity by;
  uint32_t weapon = 0;
  double at = 0;      // the tick of the throw
  bool own = false;   // the person's character threw it: the tick is in Played::gun
  ThrowWatch watch;
  natives::Entity it;
  uint32_t number = 0;   // its own among the game's objects, once an explosion is of it (plugin/pools.h)
  size_t saved_keys = 0;
};
std::vector<Thrown> g_thrown;
constexpr size_t kMostThrown = 12;   // each is a few natives a tick
// The explosions of this recording, each once. One farther than this from the person and the picture is not kept (metres).
BlastList g_blasts;
size_t g_blast_notes = 0;
bool g_blasts_full = false;
constexpr float kBlastsWithin = 1200.0f;
constexpr size_t kMostBlastNotes = 300;

// Somebody begins to shoot in this tick: what they threw is followed. `shot` has what is in the hand, or was thrown out of it;
// `let_go` was in it just before.
void WatchAThrow(const natives::Entity& by, const GunTick& shot, uint32_t let_go, double now, bool own) {
  const bool empty = !IsAWeapon(shot.weapon) || !InAHand(shot.place);
  const uint32_t weapon = shot.threw != 0 ? shot.threw : arms::Thrown(shot.weapon) || IsLauncher(shot.weapon) ? shot.weapon : empty ? let_go : 0;
  // A launcher's round is followed as well: it flies, bounces, and lies there for seconds before its smoke.
  if ((!arms::Thrown(weapon) && !IsLauncher(weapon)) || !throws::CanSee() || g_thrown.size() >= kMostThrown) return;
  g_thrown.push_back({by, weapon, now, own, ThrowWatch(now), {}, 0, 0});
}

// Keeps the flight keys seen so far on the throw's tick, even if the recording ends before it goes off.
void KeepFlight(const Thrown& one, const std::vector<FlightKey>& flight) {
  const auto keep = [&](std::vector<GunTick>* gun) {
    const auto tick = std::find_if(gun->rbegin(), gun->rend(), [&](const GunTick& had) { return had.seconds <= one.at; });
    if (tick != gun->rend() && tick->seconds == one.at) tick->landed.flight = flight;
  };
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_on || g_new.load()) return;
  if (one.own) {
    keep(&g_played.gun);
  } else if (const auto it = g_index_of.find({one.by.a, one.by.b}); it != g_index_of.end() && it->second < g_played.others.size()) {
    Other& other = g_played.others[it->second];
    if (other.entity == one.by) keep(&other.gun);
  }
}

// Keeps where it went off with the tick it was thrown in.
void KeepLanding(const Thrown& one, const Landed& landed) {
  const auto keep = [&](std::vector<GunTick>* gun) {
    const auto tick = std::find_if(gun->rbegin(), gun->rend(), [&](const GunTick& had) { return had.seconds <= one.at; });
    if (tick != gun->rend() && tick->seconds == one.at) tick->landed = landed;
  };
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_on || g_new.load()) return;
  if (one.own) {
    keep(&g_played.gun);
  } else if (const auto it = g_index_of.find({one.by.a, one.by.b}); it != g_index_of.end() && it->second < g_played.others.size()) {
    Other& other = g_played.others[it->second];
    if (other.entity == one.by) keep(&other.gun);
  }
}

// The explosions that are new in this tick; how many. `person`, `picture`: where they are, null for not known.
size_t LookForBlasts(double now, double began, const float* person, const float* picture) {
  std::vector<RunningBlast> running;
  if (!blasts::Running(blasts::Reader::Recorder, &running)) return 0;
  const auto is_near = [&](const RunningBlast& blast) {
    const auto near_to = [&](const float* place) {
      return place && std::hypot(place[0] - blast.at[0], place[1] - blast.at[1], place[2] - blast.at[2]) <= kBlastsWithin;
    };
    return near_to(person) || near_to(picture);
  };
  const size_t fresh = g_blasts.Look(running, now, [&](const RunningBlast& blast) { return KeptBlast(blast) && is_near(blast); });
  const std::vector<BlastList::One>& all = g_blasts.all();
  std::vector<RecordedBlast> kept;
  for (size_t i = all.size() - fresh; i < all.size(); ++i) {
    const RunningBlast& blast = all[i].blast;
    g_blasts_beside.Add(now, blast.at);
    const std::string why = !KeptBlast(blast) ? WhyNotKept(blast) : is_near(blast) ? "" : "too far off";
    if (why.empty()) {
      RecordedBlast& one = kept.emplace_back();
      one.seconds = all[i].since;
      one.kind = blast.kind;
      std::copy_n(blast.at, 3, one.at);
      one.size = blast.size;
      one.vehicle = blast.vehicle;
    }
    if (g_blast_notes++ < kMostBlastNotes) {
      log::Line("record: an explosion %.2f s in, %d, size %.2f, at (%.2f, %.2f, %.2f), of %s%s%s%s", all[i].since - began, blast.kind, blast.size, blast.at[0],
                blast.at[1], blast.at[2], blast.vehicle ? "a vehicle" : blast.object ? "an object" : "nothing known",
                all[i].again ? ", judged again" : "", why.empty() ? "" : ": not kept, ", why.c_str());
    }
  }
  bool full = false;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on || g_new.load()) return fresh;
    for (const RecordedBlast& one : kept) {
      full = g_played.blasts.size() >= kMostRecordedBlasts;
      if (!full) g_played.blasts.push_back(one);
    }
  }
  if (full && !std::exchange(g_blasts_full, true)) {
    log::Line("record: there were more than %zu explosions: the later ones are not in the film", kMostRecordedBlasts);
  }
  return fresh;
}

// A launcher's round is looked for no longer than this after the shot (seconds): the next one is loaded and fired soon.
constexpr double kRoundComesWithin = 0.25;

// Where the round of a launcher is; true while it is there. The first time it is found by the game's own store, and its number is known
// from then on: so is its explosion.
bool RoundIsAt(Thrown* one, double now, double began, float at[3]) {
  if (one->it.valid()) return game::Exists(one->it) && game::Origin(one->it, at);
  if (now - one->at > kRoundComesWithin) return false;
  std::vector<uint32_t> taken;
  for (const Thrown& other : g_thrown) {
    if (other.number != 0) taken.push_back(other.number);
  }
  throws::Round round;
  if (!throws::LookForRound(one->by, one->weapon, now - one->at, taken, &round)) return false;
  one->it = round.it;
  one->number = round.number;
  std::copy_n(round.at, 3, at);
  log::Line("record: the round of 0x%08X fired %.2f s in: ammunition 0x%08X, model 0x%016llX, object 0x%X", one->weapon, one->at - began, round.ammo,
            static_cast<unsigned long long>(round.model), round.number);
  return true;
}

void FollowThrown(double now, double began, size_t fresh) {
  std::vector<OpenThrow> open(g_thrown.size());
  for (size_t i = 0; i < g_thrown.size(); ++i) {
    Thrown& one = g_thrown[i];
    std::vector<natives::Entity> others;
    for (size_t k = 0; k < g_thrown.size(); ++k) {
      if (k != i && g_thrown[k].it.valid()) others.push_back(g_thrown[k].it);
    }
    const bool was_seen = one.watch.seen();
    float at[3] = {}, turn[3] = {};
    const bool round = IsLauncher(one.weapon);
    const bool there = round ? RoundIsAt(&one, now, began, at) : throws::Look(one.by, one.weapon, now - one.at, others, &one.it, at);
    const bool has_turn = there && one.it.valid() && game::Turn(one.it, turn);
    one.watch.Look(now, there ? at : nullptr, nullptr, has_turn ? turn : nullptr);
    if (one.watch.flight().size() != one.saved_keys) {
      one.saved_keys = one.watch.flight().size();
      KeepFlight(one, one.watch.flight());
    }
    if (!was_seen && one.watch.seen()) {
      log::Line("record: what was thrown %.2f s in (0x%08X) is in the air, seen %.2f s after", one.at - began, one.weapon, now - one.at);
    }
    if (one.watch.over()) continue;
    if (one.number == 0) one.number = blasts::NumberOf(one.it, g_blasts, fresh);
    open[i] = {one.watch.last(), one.number, one.watch.gone(), one.watch.lies()};
  }
  const std::vector<const BlastList::One*> theirs = g_blasts.OfThrows(open, now);
  for (size_t i = 0; i < theirs.size(); ++i) {
    if (!theirs[i]) continue;
    ThrowWatch::Blast blast;
    blast.seconds = theirs[i]->since;
    std::copy_n(theirs[i]->blast.at, 3, blast.at);
    blast.kind = theirs[i]->blast.kind;
    g_thrown[i].watch.Look(now, nullptr, &blast);
  }
  for (size_t i = 0; i < g_thrown.size();) {
    Thrown& one = g_thrown[i];
    if (!one.watch.over()) {
      ++i;
      continue;
    }
    const Landed landed = one.watch.landed();
    // Of a round nobody saw go off only the way is kept: an explosion beside it is in the film as nobody's.
    if (landed.known() && (landed.blast != kNoBlast || !IsLauncher(one.weapon))) {
      KeepLanding(one, landed);
      log::Line("record: what was thrown %.2f s in went off %.2f s after at (%.2f, %.2f, %.2f), explosion %d (%zu flight keys)", one.at - began, landed.after,
                landed.at[0], landed.at[1], landed.at[2], landed.blast, landed.flight.size());
    } else {
      if (!landed.flight.empty()) KeepFlight(one, landed.flight);
      log::Line("record: what was thrown %.2f s in (0x%08X) was %s (%zu flight keys)", one.at - began, one.weapon,
                one.watch.seen() ? "not seen to go off" : "never seen in the air", landed.flight.size());
    }
    g_thrown.erase(g_thrown.begin() + static_cast<std::ptrdiff_t>(i));
  }
}

// Whether the weapon is one that is fired or thrown out of a vehicle.
bool ShootsFromASeat(uint32_t weapon) {
  const WeaponGroup* kind = arms::KindOf(weapon);
  return kind && (Fires(*kind) || *kind == WeaponGroup::Thrown);
}

// Where the line from the camera behind somebody in a vehicle meets the world: past the vehicle, and past themselves on a
// motorcycle.
bool MetFromTheSeat(const float from[3], const float to[3], const natives::Entity& car, const natives::Entity& ped, float at[3], uint64_t struck[2]) {
  constexpr int kTries = 4;
  constexpr float kPast = 0.5f;   // metres
  const float far_off = std::hypot(to[0] - from[0], to[1] - from[1], to[2] - from[2]);
  float start[3] = {from[0], from[1], from[2]};
  for (int i = 0; i < kTries && far_off > 0; ++i) {
    struck[0] = struck[1] = 0;
    if (!game::Probe(start, to, at, car, game::kProbeAll, struck)) return false;
    const natives::Entity hit{struck[0], struck[1]};
    bool aboard = hit == ped;
    for (int seat = 0; hit.valid() && !aboard && seat < kMostSeats; ++seat) aboard = game::InSeat(car, seat - 1) == hit;
    if (!aboard) return true;
    for (int k = 0; k < 3; ++k) start[k] = at[k] + (to[k] - from[k]) / far_off * kPast;
  }
  struck[0] = struck[1] = 0;
  return false;
}

// Whether the hand with the weapon is up along the way the ped faces.
bool HandIsUp(const natives::Entity& ped, const float ahead[3]) {
  float face[3], chest[3], pelvis[3], hand[3];
  return bones::CameraPoint(ped, 4, hand) && bones::CameraPoint(ped, 5, pelvis) && bones::CameraPoint(ped, 2, chest) &&
         bones::CameraPoint(ped, 1, face) && AimReachOf(face, chest, pelvis, hand, ahead).up();
}

// Someone on foot with a parachute: how it is, and how the body rises and leans with it, which is 0 of all others.
ChuteState ReadChute(const natives::Entity& ped, float* pitch, float* roll) {
  const ChuteState now = parachute::Now(ped);
  float turn[3] = {};
  if (now != ChuteState::None && game::Turn(ped, turn)) {
    *pitch = turn[0];
    *roll = turn[1];
  }
  return now;
}

// How the ped of one who is limp, dead or down rises and leans: that is their body's (core/body_lean.h). Under a parachute it
// is the walk's own (core/chute.h).
void ReadLean(body_capture::Seen* seen, ChuteState chute) {
  if (seen->seated || chute != ChuteState::None || !(seen->limp || seen->dead || seen->down)) return;
  seen->leans = game::Turn(seen->ped, seen->turn);
}

// Which weapon somebody has, and where on them, after they had `out`'s. A few of the changes go to the log, with the place as the
// game answered it: one that hangs on the back and at the right hand is in that.
int g_place_notes = 0;
constexpr int kMostPlaceNotes = 120;
GunThere ThereOf(const GunTick& tick) { return {tick.weapon, tick.place, tick.seen_at, tick.had_at, tick.had}; }
void KeepThere(const GunThere& there, GunTick* tick) {
  tick->weapon = there.weapon;
  tick->place = there.place;
  tick->seen_at = there.seen_at;
  tick->had_at = there.had_at;
  tick->had = there.had;
}
// The parts of a gun are read when another is seen on them, and once in a while: a suppressor can be put on meanwhile.
struct PartsRead {
  uint32_t weapon = 0;
  double at = 0;
};
std::map<std::pair<uint64_t, uint64_t>, PartsRead> g_parts_read;   // the script thread's own, by whose it is
void ReadSetupAndTint(const natives::Entity& ped, const GunThere& has, bool lead, double now, uint32_t* setup, int* tint,
                      std::vector<uint32_t>* parts) {
  PartsRead& read = g_parts_read[{ped.a, ped.b}];
  if (read.weapon == has.weapon && now - read.at < (lead ? 1.0 : 3.0)) return;
  read = {has.weapon, now};
  *setup = game::SilencedSetup(ped, has.place, has.weapon);
  *tint = game::WeaponTint(ped, has.place);
  game::WeaponParts(ped, has.place, parts);
}
void ReadTheGun(const natives::Entity& ped, bool lead, double now, GunTick* out) {
  const GunThere had = ThereOf(*out);
  const GunAnswers answers = game::GunsOf(ped);
  const GunThere has = WhereTheGunIs(answers, had, now);
  const int answered = InTheRightHand(answers) != 0 && !IsAWeapon(answers.right) ? kOnTheBack : has.place;
  const bool told = (has.weapon == 0 || arms::KindOf(has.weapon)) && (lead || answered != kAtTheRightHand);
  if (told && (has.weapon != had.weapon || has.place != had.place) && g_place_notes++ < kMostPlaceNotes) {
    const FromTheHands off = has.weapon == 0 ? FromTheHands{} : game::HowItHangs(ped, answered);
    log::Line("record: %s has 0x%08X at place %d, %.2f m from the right hand and %.2f m from the left; it had 0x%08X at %d",
              lead ? "a lead" : "somebody", has.weapon, answered, off.right, off.left, had.weapon, had.place);
  }
  KeepThere(has, out);
  if (kSilencers && IsAWeapon(has.weapon) && arms::KindOf(has.weapon)) {
    ReadSetupAndTint(ped, has, lead, now, &out->setup, &out->tint, &out->parts);
  }
}

// What they had at the last of their ticks, which stays between two looks.
void GunFrom(const Followed& one, GunTick* out) {
  KeepThere(ThereOf(one.gun), out);
  out->line_at = one.gun.line_at;
}

// The gun of one of those followed, on foot at `feet`: a lead's with each tick, somebody else's when it is `looked` at,
// and in between the shots of those armed (`armed`: of which each tick is kept). Where an aim goes is looked for afterwards, along
// `line` (FollowTheAims). False when nothing was read.
bool GunOfOther(const Followed& one, const float feet[3], float heading, bool limp, bool looked, ArmedInATick* armed, GunTick* out,
                AimLine* line, bool* asks) {
  const bool lead = one.with && IsLeadModel(one.model);
  out->guessed = true;
  looked = looked || lead || !one.has_gun;
  GunFrom(one, out);
  if (looked) ReadTheGun(one.entity, lead, out->seconds, out);
  const WeaponGroup* kind = arms::KindOf(out->weapon);
  if (!kind && !lead) out->weapon = 0;   // a phone or a cup is no weapon
  const bool empty = out->weapon == 0 || out->weapon == kUnarmedWeapon;
  // The hand is empty when the game counts a throw: looked for shortly after it had something to throw.
  if (empty && !arms::Thrown(one.let_go)) return looked;
  out->shooting = game::Shooting(one.entity);
  out->reloading = !empty && kind && Fires(*kind) && game::Reloading(one.entity);
  // The tick after a shot is told of as well: the next one begins where the last has ended.
  const bool in_the_hand = !empty && InAHand(out->place);
  if (!armed->Reads(false, lead, looked, out->shooting, in_the_hand)) return one.has_gun && one.gun.shooting;
  *line = AimLineOf(feet, heading);
  out->aiming = out->shooting;
  if (!out->aiming && !limp && kind && MayAim(*kind, out->place)) out->aiming = looked ? HandIsUp(one.entity, line->to) : one.gun.aiming;
  if (!out->aiming) return true;
  // Whom it was on last, and where; else the way it goes.
  const bool goes_on = one.has_gun && one.gun.aiming && one.gun.has_at;
  *asks = looked || out->shooting || !goes_on;
  if (goes_on && (!*asks || one.gun.target.valid())) {
    out->target = one.gun.target;
    std::memcpy(out->at, one.gun.at, sizeof out->at);
  } else {
    std::memcpy(out->at, line->to, sizeof out->at);
  }
  out->has_at = true;
  return true;
}

// One of those who aim in this tick, by its place among the ticks read.
struct Aiming {
  size_t gun = 0;
  natives::Entity ped;
  AimLine line;
};
// Whom their aims are on and where those meet the world, of as many as a tick has rays for (core/followed_gun.h LinesToFollow).
void FollowTheAims(const std::vector<Aiming>& aiming, double now, std::vector<std::pair<size_t, GunTick>>* guns) {
  std::vector<AimLineAsked> asked;
  for (const Aiming& one : aiming) asked.push_back({(*guns)[one.gun].second.line_at, (*guns)[one.gun].second.shooting});
  for (const size_t i : LinesToFollow(asked, kMostAimLines)) {
    const AimLine& line = aiming[i].line;
    GunTick& gun = (*guns)[aiming[i].gun].second;
    gun.line_at = now;
    gun.target = natives::Entity{};
    // Where the line meets nothing it is the direction that counts.
    uint64_t struck[2] = {};
    if (!game::Probe(line.from, line.to, gun.at, aiming[i].ped, game::kProbeAll, struck)) std::memcpy(gun.at, line.to, sizeof gun.at);
    else if (struck[0] || struck[1]) gun.target = natives::Entity{struck[0], struck[1]};
  }
}

// Somebody who died: what is in the hand is read on for a moment, for a gun falls out of it then (core/gun_place.h LetsGoAt). What
// the game goes on wanting there is not in it. False when nothing is read any more.
std::map<std::pair<uint64_t, uint64_t>, double> g_dead_since;
bool GunOfTheDead(const Followed& one, bool sits, double now, GunTick* out) {
  if (!IsAWeapon(one.gun.weapon)) return false;
  const double since = g_dead_since.emplace(std::make_pair(one.entity.a, one.entity.b), now).first->second;
  if (now - since > kDeadHandSeconds) return false;
  out->guessed = true;
  out->seat = sits;
  const GunThere has = WhereTheGunIs(game::GunsOf(one.entity), GunThere{}, now);
  if (!arms::KindOf(has.weapon)) return true;
  KeepThere(has, out);
  return true;
}

// The same in a vehicle's seat: the shots, and held weapon state (without on-foot aims). Non-shooting ticks
// keep `seat = false` (and `aiming = false`) so GunplayOf captures in-vehicle `gun.held` accurately while
// shooting ticks keep `seat = true` so `shot.weapon` stays populated (for OutOfTheVehicle) without creating
// spurious on-foot `gun.aims`.
bool GunFromTheSeat(const Followed& one, const natives::Entity& car, const float at[3], float heading, bool looked, ArmedInATick* armed,
                    GunTick* out) {
  const bool lead = one.with && IsLeadModel(one.model);
  out->guessed = true;
  out->seat = false;
  looked = looked || lead || !one.has_gun;
  GunFrom(one, out);
  if (looked) ReadTheGun(one.entity, lead, out->seconds, out);
  if (!ShootsFromASeat(out->weapon)) out->weapon = 0;   // nor is the vehicle's own gun one of theirs
  if (out->weapon == 0 && !arms::Thrown(one.let_go)) return looked;
  out->shooting = game::Shooting(one.entity);
  out->seat = out->shooting;
  if (!armed->Reads(true, lead, looked, out->shooting)) return one.has_gun && one.gun.shooting;
  if (!out->shooting) return true;
  if (!IsAWeapon(out->weapon) && arms::Thrown(one.let_go)) out->threw = one.let_go;
  float chest[3], hand[3];
  if (!bones::CameraPoint(one.entity, 2, chest) || !bones::CameraPoint(one.entity, 4, hand)) {
    std::memcpy(chest, at, sizeof chest);
    std::memcpy(hand, at, sizeof hand);
  }
  const AimLine line = AimLineFromSeat(chest, hand, heading);
  uint64_t struck[2] = {};
  if (!MetFromTheSeat(line.from, line.to, car, one.entity, out->at, struck)) std::memcpy(out->at, line.to, sizeof out->at);
  else if (struck[0] || struck[1]) out->target = natives::Entity{struck[0], struck[1]};
  out->has_at = true;
  return true;
}

// The vehicles whose doors are read, on the script thread; each as g_played.doors has it at the same place.
struct DoorWatch {
  natives::Entity car;
  uint8_t had = 0;     // the doors it has
  bool open = false;   // one was open at the last look
};
std::vector<DoorWatch> g_doors;
struct DoorLook {
  natives::Entity car;
  float away = 0;    // metres (Followed::away)
  bool own = false;  // the person is in it
  float place[3] = {};
  bool has_place = false;
};
// The person's vehicle is read with each tick, those near every sixth, those farther off every tenth they are followed in, and every one
// with a door open with each. A read is a native a door.
constexpr float kDoorsNear = 40.0f;   // metres
constexpr uint64_t kDoorLooks = 6, kDoorLooksFar = 10;

void FollowDoors(const std::vector<DoorLook>& looks, uint64_t tick, double now) {
  std::vector<std::pair<size_t, DoorsOpen>> read;
  for (const DoorLook& look : looks) {
    auto at = std::find_if(g_doors.begin(), g_doors.end(), [&](const DoorWatch& watch) { return watch.car == look.car; });
    if (at == g_doors.end()) {
      g_doors.push_back({look.car, vehicles::DoorsHad(look.car), true});
      at = g_doors.end() - 1;
    }
    const size_t index = static_cast<size_t>(at - g_doors.begin());
    const uint64_t every = at->open || look.own ? 1 : look.away < kDoorsNear ? kDoorLooks : kDoorLooksFar;
    DoorsOpen doors;
    if (at->had == 0 || (tick + index) % every != 0 || !vehicles::ReadDoors(look.car, at->had, &doors)) continue;
    at->open = !doors.AllShut();
    read.emplace_back(index, doors);
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_on || g_new.load()) return;
  while (g_played.doors.size() < g_doors.size()) {
    const natives::Entity& car = g_doors[g_played.doors.size()].car;
    const auto was = g_parked_was.find({car.a, car.b});
    g_played.doors.push_back({car, was != g_parked_was.end() ? DoorsBefore(was->second) : DoorLog{}});
  }
  for (const auto& [index, doors] : read) {
    DoorLog& log = g_played.doors[index].log;
    if (log.samples().empty() && now > 0.5 && !doors.AllShut()) {
      // Newly watched car mid-recording whose door is already partially open (e.g. player grabbing the handle):
      // seed a shut sample just before so playback does not hold the door open from frame 0.
      DoorsOpen before = doors;
      bool seeded = false;
      for (size_t d = 0; d < kVehicleDoors; ++d) {
        if (before.open[d] > 0 && before.open[d] < 95) {
          before.open[d] = 0;
          seeded = true;
        }
      }
      if (seeded) log.Add(std::max(0.0, now - kDoorSwings), before);
    }
    log.Add(now, doors);
  }
}

// The world's doors around the person and the picture (core/world_doors.h). Under g_mutex.
WorldDoorLog g_world_doors;

void FollowWorldDoors(double now, const float* person, const float* picture, const std::vector<body_capture::Seen>& people) {
  const std::vector<world_doors::Door>* const all = world_doors::All();
  if (!all) return;
  static std::vector<WorldDoorLook> there;   // kept for its room: there are over a thousand in every tick
  there.clear();
  for (const world_doors::Door& door : *all) {
    if (door.now.there) there.push_back(door.look);
  }
  std::vector<DoorPasser> passers;
  for (const body_capture::Seen& one : people) passers.push_back({{one.place[0], one.place[1], one.place[2]}, one.own || one.close});
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_on && !g_new.load()) g_world_doors.Look(now, g_world_doors.ToLookAt(there, person, picture), passers);
}

// The hour and the weather the game has (core/recorded_sky.h). Under g_mutex.
SkyLog g_sky;
WindLog g_wind;
SlowWorld g_slow_world;   // under g_mutex

void FollowSky(double now) {
  const SkyNow sky = game::Sky();
  bool first = false;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on || g_new.load()) return;
    first = !g_sky.seen();
    g_sky.Look(now, sky);
    first = first && g_sky.seen();
  }
  if (first) log::Line("record: it begins at %s; a minute of the game's day is %d ms by its own number", SkyText(sky).c_str(), game::GameMinuteMs());
}

void FollowWind(double now) {
  WindNow w;
  if (!wind::ReadNow(&w)) return;
  bool first = false;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on || g_new.load()) return;
    first = !g_wind.seen();
    g_wind.Look(now, w);
    first = first && g_wind.seen();
  }
  if (first) log::Line("record: wind began at %s", WindText(w).c_str());
}

// What the game shows and who it has there, for the log: a scene of its own can be far from the person's character, or have
// it wait unseen beside the one who plays it. The film's own actors are in none of the counts.
struct PictureLooks {
  bool elsewhere = false;
  double from = 0;       // on the recorder's clock
  size_t most = 0;       // people near the picture in one look,
  size_t unlisted = 0;   // of those not on the lists of the person's character,
  size_t hidden = 0;     // and those that something hides
  size_t taken = 0, taken_cars = 0;
  uint32_t populations = 0;   // a bit for each game::PopulationOf of theirs
  size_t looks = 0, unseen = 0;   // looks at which the person's character was near the picture, and hidden
};
PictureLooks g_picture;

void SayWhoThePictureHad(double now) {
  const PictureLooks& had = g_picture;
  if (had.looks + had.most == 0 && !had.elsewhere) return;
  log::Line("record: the picture was %s the character for %.1f s: up to %zu people near it at once, %zu of them not on the character's lists, "
            "%zu hidden, populations 0x%X; %zu people and %zu vehicles are followed from there; the character was hidden at %zu of %zu looks",
            had.elsewhere ? "away from" : "with", now - had.from, had.most, had.unlisted, had.hidden, had.populations, had.taken, had.taken_cars, had.unseen, had.looks);
}

// Who is followed from around the picture: nearer when the character is there too, whose own lists have the rest.
constexpr float kSceneWithin = 60.0f, kBesideWithin = 25.0f;   // metres from the camera

// On the script thread: the people and the vehicles the game has around the picture (pools::Around), the nearest first and
// without those something hides and the film's own actors, who are hidden out of their takes; `listed` are those of the
// character's lists. None where its stores cannot be read.
std::vector<std::pair<natives::Entity, bool>> InThePicture(const game::Entity& player, const float picture[3], bool elsewhere,
                                                           const std::vector<game::Entity>& listed) {
  std::vector<std::pair<natives::Entity, bool>> out;   // the second: a vehicle
  if (!pools::Known(player)) return out;
  std::vector<natives::Entity> own = props::StandIns();
  for (const natives::Entity& made : spawn::Unclaimed()) own.push_back(made);   // hidden until who asked takes them
  for (const actors::Actor& actor : actors::List()) own.push_back(actor.ped);
  std::vector<pools::Near> there;
  for (const pools::Kind kind : {pools::Kind::Vehicles, pools::Kind::People}) {
    if (!pools::Around(kind, picture, elsewhere ? kSceneWithin : kBesideWithin, &there)) continue;
    // Were everybody hidden it would not say what it is taken to say.
    const bool some_shown = std::any_of(there.begin(), there.end(), [](const pools::Near& one) { return one.shown; });
    size_t people = 0, unlisted = 0, hidden = 0;
    for (const pools::Near& one : there) {
      const bool person = kind == pools::Kind::People;
      if (one.entity == player) {
        ++g_picture.looks;
        g_picture.unseen += one.shown ? 0 : 1;
        continue;
      }
      if (person) {
        if (std::find(own.begin(), own.end(), one.entity) != own.end()) continue;
        ++people;
        hidden += one.shown ? 0 : 1;
        unlisted += std::find(listed.begin(), listed.end(), one.entity) == listed.end() ? 1 : 0;
        g_picture.populations |= 1u << (one.population & 31);
      }
      if (one.shown || !some_shown) out.emplace_back(one.entity, !person);
    }
    g_picture.most = std::max(g_picture.most, people);
    g_picture.unlisted = std::max(g_picture.unlisted, unlisted);
    g_picture.hidden = std::max(g_picture.hidden, hidden);
  }
  return out;
}

// On the script thread: how the vehicle the person is in goes, and which that is.
KnockWatch g_knocks;
natives::Entity g_knocks_of;

// On the script thread: the others around the person (Other). Every fifth tick the game's stores of who is around the character and
// the picture, and its lists of what is around the character and some of those followed, are read for new ones: a vehicle that drives
// or with someone at its wheel or that the police left (core/police_car.h; a parked one stays as the world has it),
// a person on foot; and the seats of
// the vehicles followed and of the person's own for who is in them. The game's other lead, and who was played before, are
// followed wherever they are, and so is a vehicle one of those followed gets into, and one the person got out of, which may
// be rolling yet. Never the person's own character or vehicle, nor one of the director's. Then each one followed that the
// game still has is read.
// `people`: they are added to it, as the movement's capture wants them. `doors`: the vehicles, for their doors.
// `picture`: where the game's camera is; null when it was not read.
void FollowOthers(const game::Entity& player, const game::Entity& own_car, const float* picture, double now, std::vector<body_capture::Seen>* people,
                  std::vector<DoorLook>* doors) {
  std::vector<Followed> followed;
  struct SlotResetGuard {
    const std::vector<Followed>& list;
    ~SlotResetGuard() {
      for (const Followed& f : list) {
        if (f.other_index < g_active_slot.size()) g_active_slot[f.other_index] = kNoSlot;
      }
    }
  } slot_guard{followed};
  std::vector<natives::Entity> character_peds;
  std::vector<uint64_t> freed;
  bool look = false;
  uint64_t tick = 0;
  size_t samples = 0;
  size_t known_others = 0;
  const auto make_followed = [&](size_t idx, const Other& other) {
    Followed one{other.entity, other.vehicle, other.model, other.with, other.walked, false, other.animal, false, {}, -1, false, {}, {}, false, other.missed, 0};
    one.gave_way = other.gave_way;
    one.since = other.since;
    one.fought = !other.vehicle && Has(g_fought, other.entity);
    one.story = other.whose.level;
    one.police = other.police;
    one.left = other.left;
    one.aimed = other.aimed;
    one.came_near = other.came_near;
    one.hit = other.hit;
    one.wheel_known = other.driver != 0 || other.stood || other.left || other.aimed;
    one.other_index = idx;
    one.found_index = kNoSlot;
    if (one.vehicle && one.gone()) return one;
    if (!other.samples.empty()) {
      one.seen = true;
      one.rider = !other.vehicle && other.samples.front().seated;
      one.car = other.samples.back().car;
      one.seat = other.samples.back().seat;
      one.last = other.samples.back();
    }
    if (!other.gun.empty()) {
      one.has_gun = true;
      one.gun = other.gun.back();
      one.let_go = LetGo(other.gun, now);
    }
    return one;
  };
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    tick = g_looks++;
    look = tick < kFirstLooks || tick % kLookEvery == 0;
    known_others = g_played.others.size();
    if (g_other_state.size() != known_others) RebuildOthersIndexLocked();
    samples = g_total_other_samples;
    followed.reserve(g_active_others.size() + 16);
    for (const size_t idx : g_active_others) {
      g_active_slot[idx] = followed.size();
      followed.push_back(make_followed(idx, g_played.others[idx]));
    }
    character_peds.reserve(g_played.characters.size());
    for (const Character& one : g_played.characters) character_peds.push_back(one.ped);
    freed = g_played.freed;
  }
  // What an explosion did to a parked car beside it is looked for at once.
  const bool in_turn = look;
  std::vector<natives::Entity> beside_a_blast;
  if (g_blasts_beside.Fresh(now)) {
    for (const auto& [car, base] : g_parked_seen) {
      if (!g_blasts_beside.Beside(base.look.at, now)) continue;
      beside_a_blast.push_back({car.first, car.second});
      g_not_now.erase(car);
    }
  }
  look = look || !beside_a_blast.empty();
  float own_at[3] = {};
  const float* own_place = game::Where(player, own_at, nullptr) ? own_at : nullptr;
  const auto from_to = [](const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); };
  const bool elsewhere = picture && (!own_place || from_to(own_place, picture) > (g_picture.elsewhere ? 0.7f : 1.0f) * kPictureElsewhere);
  // How far off somebody is: from the character, or from the picture while that is elsewhere.
  const auto away = [&](const float at[3]) {
    if (!own_place) return picture ? from_to(at, picture) : 0.0f;
    const float mine = from_to(at, own_place);
    return elsewhere ? std::min(mine, from_to(at, picture)) : mine;
  };
  const auto around_picture = [&](const float at[3]) { return picture && from_to(at, picture) <= (elsewhere ? kSceneWithin : kBesideWithin); };
  if (own_place && picture && (elsewhere != g_picture.elsewhere || tick == 0)) {
    if (tick > 0) SayWhoThePictureHad(now);
    g_picture = PictureLooks{};
    g_picture.elsewhere = elsewhere;
    g_picture.from = now;
    if (elsewhere) log::Line("record: the picture is %.0f m from the character", from_to(own_place, picture));
  }
  if (!(own_car == g_knocks_of)) g_knocks.Clear();
  g_knocks_of = own_car;
  if (float at[3]; own_car.valid() && game::Where(own_car, at, nullptr)) g_knocks.Add(now, at);
  const auto was_hit = [&](float off) { return g_knocks.Lately(now) && off <= KnockWatch::kWithin; };
  size_t cars = 0, people_on_foot = 0, riders = 0, animals = 0;
  // The vehicles of those who go with the person, fight them or are of the story, and of the police.
  std::vector<natives::Entity> theirs, of_police;
  for (const Followed& by : followed) {
    if (!by.car.valid()) continue;
    if (by.with || by.fought || by.story >= kOfTheStory) theirs.push_back(by.car);
    if (by.police) of_police.push_back(by.car);
  }
  for (Followed& one : followed) {
    one.taken = one.vehicle && (Has(g_sat_in, one.entity) || Has(theirs, one.entity));
    one.police = one.police || (one.vehicle && Has(of_police, one.entity));
    if (one.last.seconds > 0) {
      one.away = away(one.last.place);
      one.pictured = around_picture(one.last.place);
      one.came_near = one.came_near || (one.vehicle && one.away <= kCameNear);
      one.hit = one.hit || (one.vehicle && was_hit(one.away));
    }
  }
  const auto count_of = [&](const Followed& one) -> size_t& { return one.vehicle ? cars : one.animal ? animals : one.rider ? riders : people_on_foot; };
  for (const Followed& one : followed) {
    if (!one.gone() && !one.out() && !one.fought) ++count_of(one);
  }
  std::vector<Other> found;
  std::vector<size_t> fresh_slots;
  bool told_anew = false;   // Played::unfollowed is another
  std::vector<actors::Actor> cast;
  std::vector<game::Entity> helpers;
  bool cast_read = false;
  const auto in_the_cast = [&](const game::Entity& ped) {
    if (!std::exchange(cast_read, true)) {
      cast = actors::List();
      helpers = props::StandIns();   // what floor cash is fastened to, and who was made and not yet taken: nobody of a scene
      const auto unclaimed = spawn::Unclaimed();
      helpers.insert(helpers.end(), unclaimed.begin(), unclaimed.end());
    }
    if (std::find(helpers.begin(), helpers.end(), ped) != helpers.end()) return true;
    return std::any_of(cast.begin(), cast.end(), [&](const actors::Actor& actor) { return actor.ped == ped; });
  };
  const auto known_other_of = [&](const game::Entity& entity) -> size_t {
    const auto had = g_index_of.find({entity.a, entity.b});
    return had != g_index_of.end() ? had->second : kNoSlot;
  };
  const auto place_of = [&](const game::Entity& entity) -> Followed* {
    if (const size_t oi = known_other_of(entity); oi != kNoSlot) {
      if (oi < g_active_slot.size() && g_active_slot[oi] != kNoSlot) return &followed[g_active_slot[oi]];
      return nullptr;
    }
    for (const size_t slot : fresh_slots) {
      if (followed[slot].entity == entity) return &followed[slot];
    }
    return nullptr;
  };
  const auto is_known_any = [&](const game::Entity& entity) -> bool {
    return known_other_of(entity) != kNoSlot || place_of(entity) != nullptr;
  };
  const auto load_existing = [&](size_t oi) -> Followed* {
    if (oi >= known_others) return nullptr;
    if (g_active_slot[oi] != kNoSlot) return &followed[g_active_slot[oi]];
    Followed loaded;
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      if (!g_on || oi >= g_played.others.size()) return nullptr;
      loaded = make_followed(oi, g_played.others[oi]);
    }
    loaded.taken = loaded.vehicle && (Has(g_sat_in, loaded.entity) || Has(theirs, loaded.entity));
    loaded.police = loaded.police || (loaded.vehicle && Has(of_police, loaded.entity));
    if (loaded.last.seconds > 0) {
      loaded.away = away(loaded.last.place);
      loaded.pictured = around_picture(loaded.last.place);
      loaded.came_near = loaded.came_near || (loaded.vehicle && loaded.away <= kCameNear);
      loaded.hit = loaded.hit || (loaded.vehicle && was_hit(loaded.away));
    }
    g_active_slot[oi] = followed.size();
    followed.push_back(std::move(loaded));
    return &followed.back();
  };
  // One of the director's vehicles is held where the film has it, but for one the person was let drive: that may go on
  // with somebody else at its wheel.
  const auto held = [&](const game::Entity& vehicle) {
    return vehicles::Owns(vehicle) && std::find(freed.begin(), freed.end(), vehicles::IdOf(vehicle)) == freed.end();
  };
  // Follows someone or something from now on, however many there are; not what is the director's, or nothing of a scene.
  const auto follow = [&](const game::Entity& entity, bool vehicle, bool with, bool stood) {
    if (!entity.valid() || entity == player || !game::Exists(entity)) return;
    Followed* had = place_of(entity);
    if (!had) {
      if (const size_t oi = known_other_of(entity); oi != kNoSlot) {
        const uint8_t st = g_other_state[oi];
        if (st == kOtherMissedGone && !(with && !vehicle)) return;
        if (st == kOtherGaveWay && !(with && !vehicle) && population::HiddenNow(entity)) return;
        had = load_existing(oi);
        if (!had) return;
      }
    }
    if (had) {
      had->with = had->with || (with && !vehicle);
      if (had->gave_way && !population::HiddenNow(entity)) {   // near again: counted by where it is now
        had->gave_way = false;
        had->since = now;
        float at[3] = {};
        if (game::Where(entity, at, nullptr)) {
          had->away = away(at);
          had->pictured = around_picture(at);
        }
        had->missed = 0;
        if (!had->out() && !had->fought) ++count_of(*had);
      }
      return;
    }
    if (population::HiddenNow(entity)) return;
    bool is_animal = false;
    if (vehicle) {
      if (held(entity) || in_the_cast(entity)) return;   // nor one the game made too late (spawn::Unclaimed)
    } else {
      if (in_the_cast(entity)) return;
      if (!game::Human(entity)) {
        if (!game::IsAnimal(entity)) return;
        is_animal = true;
      }
    }
    Other other;
    other.entity = entity;
    other.vehicle = vehicle;
    other.animal = is_animal;
    other.stood = stood;
    other.model = game::ModelOf(entity);
    if (other.model == 0) return;
    if (is_animal && !IsKnownAnimalModel(other.model)) return;
    other.with = !vehicle && !is_animal && (with || IsLeadModel(other.model));
    if (vehicle) {
      if (const game::Entity driver = game::InSeat(entity, -1); driver.valid() && driver != player) {
        other.driver_entity = driver;
        other.driver = game::ModelOf(driver);
        other.police = hunt::IsPolice(other.driver);
        other.whose.level = story::OfModel(other.driver);
      }
      // How far its origin is over the ground: its samples are its origin, the film's drive the ground.
      float origin[3] = {};
      float hit[3] = {};
      if (game::Origin(entity, origin)) {
        const float down[3] = {origin[0], origin[1] - 3.0f, origin[2]};
        if (game::Probe(origin, down, hit, entity, 1)) other.lift = origin[1] - hit[1];
      }
      other.lift = LiftOf(other.lift, vehicles::FloorOf(other.model));
    } else if (!is_animal) {
      other.police = hunt::IsPolice(other.model);
      other.whose = story::Of(entity, other.model);
    }
    const bool rider = !vehicle && !is_animal && game::VehicleOf(entity).valid();
    const bool fought = !vehicle && !is_animal && Has(g_fought, entity);
    if (!fought) ++(vehicle ? cars : is_animal ? animals : rider ? riders : people_on_foot);
    other.since = now;
    if (const auto waited = g_no_room.find({entity.a, entity.b}); waited != g_no_room.end()) {
      if (float at[3]; game::Where(entity, at, nullptr)) {
        waited->second.waits.Seen(at, now);
        other.known = waited->second.waits.since;
      }
      told_anew = told_anew || waited->second.Told();
      g_no_room.erase(waited);
    }
    g_too_full.erase({entity.a, entity.b});
    g_nobody_in.erase({entity.a, entity.b});
    const size_t fi = found.size();
    const size_t slot = followed.size();
    followed.push_back({entity, vehicle, other.model, other.with, false, rider, is_animal, false, {}, -1, false, {}, {}, false, 0, 0});
    followed.back().fought = fought;
    followed.back().story = other.whose.level;
    followed.back().police = other.police;
    followed.back().wheel_known = other.driver != 0 || stood;
    followed.back().since = now;
    followed.back().other_index = known_others + fi;
    followed.back().found_index = fi;
    fresh_slots.push_back(slot);
    found.push_back(std::move(other));
  };
  // The one of `followed` whose place a vehicle, or somebody on foot, `off` metres off may have; -1: none. The dead stay, and
  // so do the cars of the police; who is in a vehicle goes with that. Those around the picture (`pictured`) give theirs only to others there, and while it
  // is elsewhere the rest are for them as far off as they are from it. `police`: a vehicle one of them drives. `gave`: how long ago
  // the new one gave its own place. `level`: core/story.h; the characters of the story give theirs to nobody.
  const auto gives_way = [&](bool vehicle, bool animal, float off, bool pictured, bool police, double gave, int level = kOfTheStreet) {
    std::vector<HeldPlace> held;
    std::vector<int> which;
    for (size_t i = 0; i < followed.size(); ++i) {
      const Followed& one = followed[i];
      if (one.vehicle != vehicle || one.animal != animal || one.rider || one.gone() || one.out()) continue;
      const bool from_there = elsewhere && pictured && !one.pictured && one.last.seconds > 0;
      held.push_back({from_there ? from_to(one.last.place, picture) : one.away,
                      one.with || one.taken || one.hit || one.fought || (one.vehicle && one.police) || one.last.dead || one.last.down ||
                          one.car.valid() || (one.pictured && !pictured) || one.story >= kOfTheStory,
                      one.came_near, now - one.since, one.story});
      which.push_back(static_cast<int>(i));
    }
    const int given = vehicle ? VehiclePlaceGiven(held, off, police) : FootPlaceGiven(held, off, gave, level);
    return given < 0 ? -1 : which[static_cast<size_t>(given)];
  };
  size_t gave_way = 0, gave_way_vehicles = 0;
  // It is followed no more, and nor are those in it, until it is near again itself.
  const auto let_go = [&](size_t index) {
    const natives::Entity entity = followed[index].entity;
    const bool vehicle = followed[index].vehicle;
    for (Followed& one : followed) {
      if (one.with || one.fought || one.gone() || !(one.entity == entity || (vehicle && !one.vehicle && one.car == entity))) continue;
      if (!one.out()) --count_of(one);
      one.gave_way = true;
    }
    ++gave_way;
    gave_way_vehicles += vehicle ? 1 : 0;
  };
  // Who was played until now goes on by themselves.
  for (const natives::Entity& ped : character_peds) {
    if (!(ped == player)) follow(ped, false, true, false);
  }
  // And so does a vehicle the person is out of: they may have jumped out of it, or been thrown off.
  for (const natives::Entity& one : g_sat_in) {
    if (!(one == own_car)) follow(one, true, false, false);
  }
  EmptyCars empty_cars;
  for (const Followed& one : followed) {
    if (one.gone() || one.out()) continue;
    empty_cars.left += one.left ? 1 : 0;
    empty_cars.aimed += one.aimed && !one.left ? 1 : 0;
  }
  if (RoomInTheRecording(samples, kMostSamples, true)) {   // however many others there are
    for (const natives::Entity& one : g_fought) follow(one, false, false, false);
    for (const natives::Entity& one : g_aimed_cars) {
      if (one == own_car || is_known_any(one) || !game::Exists(one)) continue;
      const game::Entity driver = game::InSeat(one, -1);
      if (driver == player) continue;
      if (driver.valid()) {
        follow(one, true, false, false);
      } else if (float at[3]; game::Where(one, at, nullptr) && FollowsAimedCar(away(at), empty_cars, 0, g_live_vehicles)) {
        // Where all places are taken it has that of one far off that never was near, and no other.
        const int gives = cars < g_live_vehicles ? -1 : gives_way(true, false, away(at), around_picture(at), false, 1e9);
        const Followed* goes = gives < 0 ? nullptr : &followed[static_cast<size_t>(gives)];
        if (cars >= g_live_vehicles && (!goes || goes->came_near || goes->away <= kCameNear)) continue;
        const bool watched = g_parked_seen.count({one.a, one.b}) != 0;
        const float speed = watched ? 0.0f : SpeedOf(one);
        const size_t before_found = found.size();
        follow(one, true, false, StoodAllAlong(watched, speed, population::TrainOrTrailer(game::ModelOf(one))));
        if (gives >= 0 && found.size() > before_found) let_go(static_cast<size_t>(gives));
        if (Followed* has = place_of(one); has && !Moves(speed)) {   // else it is traffic
          has->aimed = true;
          ++empty_cars.aimed;
          if (found.size() > before_found) StoodUntilNow(one, now, false, &found.back());
        }
      }
    }
  }
  struct AtTheWheel {
    size_t index = 0;   // of `followed`
    natives::Entity who;
    uint64_t model = 0;
  };
  std::vector<AtTheWheel> drivers;   // who was first seen at a wheel nobody was at before
  std::vector<size_t> went_off;      // of `found`: parked cars that were watched, and are followed on their way from there
  if (look && (own_place || picture)) {
    const auto look_began = std::chrono::steady_clock::now();
    if (own_car.valid()) {
      for (int seat = 0; seat < kMostSeats; ++seat) follow(game::InSeat(own_car, seat - 1), false, true, false);
    }
    // Whose lists are read: the person's, then those of the next of the people followed.
    std::vector<natives::Entity> from;
    if (player.valid()) from.push_back(player);
    const size_t hops = tick < kFirstLooks ? kFirstHops : kHops;
    for (size_t step = 0; step < followed.size() && from.size() <= hops; ++step) {
      const Followed& one = followed[(g_hop + step) % followed.size()];
      if (!one.vehicle && !one.gone() && !one.out() && game::Exists(one.entity)) from.push_back(one.entity);
      if (from.size() > hops || step + 1 == followed.size()) {
        g_hop = (g_hop + step + 1) % followed.size();
        break;
      }
    }
    struct New {
      natives::Entity entity;
      bool vehicle = false, lead = false, animal = false;
      float away = 0;
      bool pictured = false;       // Followed::pictured
      bool from_picture = false;   // found by the picture, not by a list
      float at[3] = {};
      uint32_t number = 0;         // in g_street or g_crowd, of one found there
      bool police = false;         // one of them, or one of them drives it
      bool armed = false;          // of a crowd: a weapon in the hand
      int story = kOfTheStreet;    // theirs, or that of who drives it
      bool first() const { return police || armed || story > kOfTheStreet; }
      uint64_t model = 0;          // a person's
    };
    std::vector<New> around, nobody_in;   // the second: vehicles near with nobody at the wheel
    // `due`: what the stores say of it, of one found there.
    const auto consider = [&](const game::Entity& entity, bool vehicle, bool from_picture, const StreetWatch::Due* due = nullptr) {
      if (entity == player || entity == own_car) return;
      if (const Followed* had = place_of(entity)) {
        if (!had->gave_way) return;
      } else if (const size_t oi = known_other_of(entity); oi != kNoSlot && g_other_state[oi] != kOtherGaveWay) {
        return;
      }
      const auto it_is = [&](const New& one) { return one.entity == entity; };
      if (std::any_of(around.begin(), around.end(), it_is) || (vehicle && std::any_of(nobody_in.begin(), nobody_in.end(), it_is))) return;
      if (population::HiddenNow(entity)) return;   // of the city, still waiting for its place: looked at once it is back
      uint64_t in_turn = 0;   // StreetWatch::Whom has each in its turn
      uint64_t& not_before = due ? in_turn : (from_picture ? g_not_from_picture : g_not_now)[{entity.a, entity.b}];
      if (tick < not_before) return;
      not_before = tick + kNotNowTicks;
      if (!game::Exists(entity)) return;
      const uint64_t model = !vehicle ? game::ModelOf(entity) : 0;
      const bool lead = !vehicle && IsLeadModel(model);
      const bool is_animal = !vehicle && !lead && !game::Human(entity);
      if (is_animal && (!game::IsAnimal(entity) || !IsKnownAnimalModel(model))) return;
      New one{entity, vehicle, lead, is_animal, 0, false, from_picture, {}};
      one.model = model;
      bool empty = false;
      if (vehicle) {
        const game::Entity driver = game::InSeat(entity, -1);
        if (driver == player) return;
        empty = !driver.valid();
        const uint64_t drives = empty ? 0 : game::ModelOf(driver);
        one.police = !empty && hunt::IsPolice(drives);
        one.story = story::OfModel(drives);
      } else {
        one.story = one.animal ? kOfTheStreet : story::LevelOf(entity, model);
        // A rider comes with its vehicle.
        if (!one.lead && !one.animal && one.story < kOfTheStory && game::VehicleOf(entity).valid()) return;
      }
      if (due) {
        one.number = due->number;
        std::memcpy(one.at, due->at, sizeof one.at);
      } else if (!game::Where(entity, one.at, nullptr)) {
        return;
      }
      one.away = away(one.at);
      if (empty && due) {
        // The game takes the people out of the traffic nobody looks at and drives it on: that is no parked one. One that was hit where it
        // stood is handed to what is done for the parked ones below, as it may be on no list, with each look until they have it. Not one
        // whose engine ran as it stood: that may have waited at a light.
        if (!due->drives) return;
        const auto parked = g_parked_seen.find({entity.a, entity.b});
        if (LeftToTheParked(due->hit, parked != g_parked_seen.end(), one.away, empty_cars)) {
          g_street.Soon(due->number);
          if (parked->second.before.engine) return;
        } else {
          empty = false;
        }
      } else if (empty && g_street.DrivesAt(one.at)) {
        return;
      }
      if (!vehicle && !one.animal) {
        one.police = hunt::IsPolice(model);
        const uint32_t held_now = due ? InTheHands(game::HandsOf(entity)) : 0;
        one.armed = held_now != 0 && held_now != kUnarmedWeapon && arms::KindOf(held_now) != nullptr;
      }
      one.pictured = around_picture(one.at);
      const float max_away = empty ? kLeftCarWithin : vehicle ? kVehiclesWithin : one.animal ? kAnimalsWithin : kPeopleWithin;
      if (one.away > max_away) return;
      // Keep watching nearby parked cars on the next look tick so an explosion or ram is caught promptly.
      if (empty) not_before = (tick / kLookEvery + 1) * kLookEvery;
      (empty ? nobody_in : around).push_back(one);
    };
    // One of a store: its reference, which is made where there is none yet, and it is considered as one of a list.
    const auto ask_about = [&](StreetWatch* watch, pools::Kind kind, const StreetWatch::Due& due) {
      const bool vehicle = kind == pools::Kind::Vehicles;
      natives::Entity entity{due.name.first, due.name.second};
      if (!entity.valid()) {
        entity = pools::ReferenceTo(due.number, kind);
        if (!entity.valid()) return;
        watch->Named(due.number, {entity.a, entity.b});
        const bool own = entity == player || entity == own_car;
        // Do not exclude moving trains or towed trailers from the 250 m street pool: parked trailers are already
        // skipped by `!due->drives`, while moving train consists and towed trailers must be tracked from 250 m out
        // instead of popping into existence only once they reach game::Nearby (~20-45 m).
        if (own) {
          watch->Never(due.number);
          return;
        }
      }
      if (const Followed* had = place_of(entity); had && !had->gave_way) watch->Follows(due.number, had->away);
      else if (const size_t oi = !had ? known_other_of(entity) : kNoSlot; oi != kNoSlot && g_other_state[oi] != kOtherGaveWay) watch->Follows(due.number, away(due.at));
      else consider(entity, vehicle, false, &due);
    };
    const auto names_of = [&](bool vehicles) {
      std::vector<StreetWatch::Name> names;
      for (const Followed& one : followed) {
        if (one.vehicle == vehicles && !one.gone()) names.emplace_back(one.entity.a, one.entity.b);
      }
      std::sort(names.begin(), names.end());
      return names;
    };
    const bool stores = pools::Known(player);
    const uint64_t street_look = g_street_looks.looks++;
    double stores_took = 0;
    bool only_lists = true;   // the store of vehicles gave nothing
    {
      const auto began = std::chrono::steady_clock::now();
      std::vector<Placed> placed;
      if (stores && PlacedWithin(pools::Kind::Vehicles, kVehiclesWithin, away, &placed)) {
        only_lists = false;
        const bool seats = street_look % kSeatLooks == 0;
        if (std::vector<Placed> who; seats && PlacedWithin(pools::Kind::People, kFarOff, away, &who)) SomebodyIn(&placed, who, kFarOff);
        std::vector<std::array<float, 3>> here;   // as `away` has it
        if (own_place) here.push_back({own_place[0], own_place[1], own_place[2]});
        if (picture && (elsewhere || !own_place)) here.push_back({picture[0], picture[1], picture[2]});
        g_street.Look(now, placed, here);
        // Of the city, and not back yet: where it waits something else stands (core/city_back.h).
        for (const LeftHidden& one : population::StillHidden()) {
          float at[3] = {};
          if ((one.how & LeftHidden::kVehicle) && game::Where({one.a, one.b}, at, nullptr)) g_street.OutOfSight(at);
        }
        const std::vector<StreetWatch::Name> names = names_of(true);
        for (const auto& one : g_street.Whom(StreetWatch::Which::Driving, tick, kNotNowTicks, names, kVehiclesWithin, kNewDriving)) {
          ask_about(&g_street, pools::Kind::Vehicles, one);
        }
        if (seats) {
          for (const auto& one : g_street.Whom(StreetWatch::Which::Occupied, tick, kNotNowTicks, names, kFarOff, kNewOccupied)) {
            ask_about(&g_street, pools::Kind::Vehicles, one);
          }
        }
      } else {
        ++g_street_looks.unread;
        g_street.Look(now, {});   // what it had is no more to be told from what stands
      }
      stores_took += MillisecondsSince(began);
    }
    std::vector<game::Entity> list, listed;   // the second: the person's own
    bool crowded = false;                     // who is around them is more than their list has
    for (const natives::Entity& ped : from) {
      for (const bool vehicles : {true, false}) {
        if (!game::Nearby(ped, vehicles, &list)) continue;
        crowded = crowded || (ped == player && !vehicles && list.size() >= kNearbyMost);
        for (const game::Entity& entity : list) consider(entity, vehicles, false);
        if (ped == player) listed.insert(listed.end(), list.begin(), list.end());
      }
    }
    for (const natives::Entity& car : beside_a_blast) consider(car, true, false);   // though it is on none of these lists
    if (picture) {
      for (const auto& [entity, vehicle] : InThePicture(player, picture, elsewhere, listed)) consider(entity, vehicle, true);
    }
    if (crowded && stores) {
      const auto began = std::chrono::steady_clock::now();
      if (std::vector<Placed> crowd; PlacedWithin(pools::Kind::People, kPeopleWithin, away, &crowd, true)) {
        g_crowd.Look(now, crowd);
        for (const auto& one : g_crowd.Whom(StreetWatch::Which::All, tick, kNotNowTicks, names_of(false), kPeopleWithin, kNewInACrowd)) {
          ask_about(&g_crowd, pools::Kind::People, one);
        }
      }
      stores_took += MillisecondsSince(began);
    }
    // The police first, then the nearest, while there is room or one much farther off has a place.
    std::sort(around.begin(), around.end(), [](const New& a, const New& b) { return a.first() != b.first() ? a.first() : a.away < b.away; });
    int fresh = tick < kFirstLooks ? kNewVehiclesAtFirst : kNewVehicles;
    const auto take_in = [&](const New& one) {
      const bool memory = one.lead || RoomForSomebody(samples, kMostSamples, one.police, one.story);
      const bool too_far = one.vehicle && !one.first() && one.away > kCameNear && !RoomForAFarOne(samples, kMostSamples);
      const bool full = !one.lead && one.story < kOfTheStory &&
                        (one.vehicle ? cars >= g_live_vehicles : one.animal ? animals >= kMostAnimals : people_on_foot >= g_live_people);
      double gave = 1e9;
      if (full) {
        if (const Followed* had_it = place_of(one.entity)) {
          if (had_it->last.seconds > 0) gave = now - had_it->last.seconds;
        } else if (const size_t oi = known_other_of(one.entity); oi != kNoSlot && !one.vehicle && g_other_last_sec[oi] > 0) {
          gave = now - g_other_last_sec[oi];
        }
      }
      const int gives = memory && full && !too_far ? gives_way(one.vehicle, one.animal, one.away, one.pictured, one.first(), gave, one.story) : -1;
      if (!memory || too_far || (full && gives < 0)) {
        if (one.vehicle && one.number != 0) g_street.NoRoom(one.number);
        if (is_known_any(one.entity)) return;
        // Of what drives by far off only the number is kept (SayWhatDrove): in an hour that is thousands.
        const bool told = !one.vehicle || one.number == 0 || one.away <= kCameNear;
        if (memory) {
          if (told) {
            const auto [waits, first_time] = g_no_room.try_emplace({one.entity.a, one.entity.b});
            NoRoom& no_room = waits->second;
            if (first_time) no_room.vehicle = one.vehicle;
            no_room.waits.Seen(one.at, now);
            if (!one.vehicle && (first_time || one.away < no_room.near_by.away)) {
              no_room.near_by = {one.model, one.away, {one.at[0], one.at[1], one.at[2]}, now, one.story};
              told_anew = told_anew || no_room.Told();
            }
          }
        } else {
          if (told && g_too_full.insert({one.entity.a, one.entity.b}).second && !one.vehicle && one.story > kOfTheStreet) {
            log::Line("record: 0x%016llX of a mission was not followed, %.1f m off: the recording was full",
                      static_cast<unsigned long long>(one.model), one.away);
          }
          if (g_full_from < 0) g_full_from = now;
        }
        return;
      }
      if (one.vehicle && fresh-- <= 0) {
        if (one.number != 0) g_street.Soon(one.number);
        else (one.from_picture ? g_not_from_picture : g_not_now)[{one.entity.a, one.entity.b}] = tick + 1;
        return;
      }
      const size_t before = one.vehicle ? cars : one.animal ? animals : people_on_foot;
      const size_t had = followed.size();
      follow(one.entity, one.vehicle, one.lead, false);
      if (followed.size() > had) followed.back().away = one.away;
      if (one.from_picture) (one.vehicle ? g_picture.taken_cars : g_picture.taken) += followed.size() - had;
      if (gives >= 0 && (one.vehicle ? cars : one.animal ? animals : people_on_foot) > before) let_go(static_cast<size_t>(gives));
    };
    for (const New& one : around) {
      const size_t before_found = found.size();
      take_in(one);
      if (!one.vehicle || found.size() == before_found || found.back().driver != 0) continue;
      // A parked car the rule for those had no room for, or that is farther off by now: what was known of it while it stood counts as well.
      const auto parked = g_parked_seen.find({one.entity.a, one.entity.b});
      const StreetWatch::Off off = g_street.WentOff(one.number);
      if (parked == g_parked_seen.end() || !WasPushedOff(parked->second.before, off.gone)) continue;
      log::Line("record: a parked vehicle went off %.2f s ago, %.0f m from here: following it with the traffic, %s until then", now - off.gone,
                one.away, parked->second.before.damaged() ? "damaged" : "whole");
      parked->second.before.seen = off.stood;
      found.back().stood = StoodAllAlong(true, 0, population::TrainOrTrailer(found.back().model));
      StoodUntilNow(one.entity, off.gone, true, &found.back());
      went_off.push_back(found.size() - 1);
    }
    // A car the police left with its engine running, once those who stand by it are followed. Of the others nothing is asked but
    // who is at the wheel and where they are.
    if (!nobody_in.empty()) {
      std::vector<std::array<float, 3>> officers;
      for (const Followed& one : followed) {
        const float* at = one.last.place;
        if (one.police && !one.vehicle && !one.gone() && one.last.seconds > 0 && !one.last.seated) officers.push_back({at[0], at[1], at[2]});
      }
      for (const New& one : around) {   // those of this look have no sample yet
        const Followed* has = one.vehicle ? nullptr : place_of(one.entity);
        if (has && has->police && has->last.seconds <= 0) officers.push_back({one.at[0], one.at[1], one.at[2]});
      }
      std::sort(nobody_in.begin(), nobody_in.end(), [](const New& a, const New& b) { return a.away < b.away; });
      // Of a car: its damage as the game says it now.
      const auto look_at_damage = [](const natives::Entity& car, ParkedLook* look) {
        DamageLook damage;
        look->damage_known = damage::Look(car, &damage);
        if (!look->damage_known) return;
        look->damage = damage.damage;
        look->dents = damage.dents;
        look->glass = damage.glass;
      };
      // Room to watch one more, `off` metres off. Whether one is still there is asked once a look.
      bool asked = false, has_room = true;
      const auto room_for = [&](float off) {
        if (g_parked_seen.size() < kMostParkedWatched || !has_room) return has_room;
        std::vector<WatchedParked> watched;
        std::vector<std::pair<uint64_t, uint64_t>> which;
        for (const auto& [car, base] : g_parked_seen) {
          const natives::Entity entity{car.first, car.second};
          bool is_followed = false;
          if (!asked) {
            if (const Followed* had = place_of(entity)) is_followed = !had->gave_way;
            else if (const size_t oi = known_other_of(entity); oi != kNoSlot) is_followed = g_other_state[oi] != kOtherGaveWay;
          }
          watched.push_back({asked || game::Exists(entity), is_followed, away(base.look.at)});
          which.push_back(car);
        }
        asked = true;
        const std::vector<size_t> go = ParkedGivesWay(watched, off);
        for (const size_t i : go) g_parked_seen.erase(which[i]);
        return has_room = !go.empty();   // the next is farther off
      };
      for (size_t idx = 0; idx < nobody_in.size(); ++idx) {
        const New& one = nobody_in[idx];
        const auto key = std::make_pair(one.entity.a, one.entity.b);
        auto base_it = g_parked_seen.find(key);
        if (base_it == g_parked_seen.end() && Moves(SpeedOf(one.entity))) {   // traffic: nobody parked it there
          take_in(one);
          continue;
        }
        if (base_it == g_parked_seen.end() && room_for(one.away)) {
          ParkedBaseline base;
          base.before.first_seen = base.before.seen = now;
          base.before.engine = game::SurelyRuns(one.entity);   // one that waits at a light has it on
          if (!game::Origin(one.entity, base.look.at)) std::memcpy(base.look.at, one.at, sizeof base.look.at);
          base.has_turn = game::Turn(one.entity, base.turn);
          look_at_damage(one.entity, &base.look);
          base.look.wreck = game::BurntOut(one.entity);
          if (base.look.damage_known && !is_known_any(one.entity)) NoteAParkedCar(one.entity, &base);
          if (!is_known_any(one.entity)) g_look_anew.push_back(key);
          base_it = g_parked_seen.emplace(key, base).first;
        }
        LeftCar car;
        car.away = one.away;
        car.officer = std::any_of(officers.begin(), officers.end(), [&](const std::array<float, 3>& officer) { return StandsBy(one.at, officer.data()); });
        car.runs = car.officer && game::SurelyRuns(one.entity);
        bool disturbed_by_watch = false;
        if (base_it != g_parked_seen.end()) {
          ParkedBaseline& base = base_it->second;
          base.away = one.away;
          ParkedLook is;
          if (!game::Origin(one.entity, is.at)) std::memcpy(is.at, one.at, sizeof is.at);
          is.wreck = game::BurntOut(one.entity);
          const bool its_turn = g_parked_turn.Has(idx, nobody_in.size()) || (kBrokenWindows && one.away <= kParkedAtHand) ||
                                g_blasts_beside.Beside(base.look.at, now);
          if (!is.wreck && its_turn) look_at_damage(one.entity, &is);
          const bool was_said = base.look.damage_known;
          car.disturbed = disturbed_by_watch = ParkedDisturbed(&base.look, is);
          if (!disturbed_by_watch) base.before.seen = now;
          if (!disturbed_by_watch && is.damage_known && !(was_said && base.asked) && !is_known_any(one.entity)) {
            if (!was_said) NoteAParkedCar(one.entity, &base);
            if (!base.asked) AskAParkedCar(one.entity, &base);
          }
        }
        if (!is_known_any(one.entity)) {
          NobodyIn& had = g_nobody_in[key];
          had.police = had.police || car.officer;
          had.runs = had.runs || car.runs;
        }
        car.hit = was_hit(one.away);
        if (!FollowsLeftCar(car, empty_cars)) continue;
        const size_t before_found = found.size();
        take_in(one);
        Followed* has = place_of(one.entity);
        if (!has || has->gave_way) continue;
        has->police = car.officer;
        has->left = true;
        // Playback starts with it as it was when it was first seen, and it blows up or is damaged on cue.
        if (disturbed_by_watch && found.size() > before_found) {
          const ParkedLook& was = base_it->second.look;
          const ParkedBefore& before = base_it->second.before;
          log::Line("record: a parked vehicle was disturbed (%.2f s in): following it, %s until then (damage %.2f, dents %.2f%s)%s",
                    now - before.first_seen, before.damaged() ? "damaged" : "whole", was.damage, was.dents,
                    was.glass ? ", a window broken" : "", before.unnoted ? ", with no room for a note of it" : "");
          found.back().stood = StoodAllAlong(true, 0, population::TrainOrTrailer(found.back().model));
          StoodUntilNow(one.entity, now, true, &found.back());
        }
        ++empty_cars.left;
      }
      if (in_turn) g_parked_turn.Next(nobody_in.size());
    }
    // Everybody in the vehicles followed. Of those far off it is looked now and then who drives them (core/police_car.h FollowsWhoIsIn),
    // and those who are followed leave the last kRidersNear places to who sits in near ones. With nothing but the game's lists they all
    // are: who is around them is found by theirs.
    for (size_t i = 0; i < followed.size(); ++i) {
      if (!RoomInTheRecording(samples, kMostSamples, followed[i].police || followed[i].taken)) continue;
      const bool wheel = !followed[i].wheel_known && !followed[i].taken;   // who is at it is to be found
      const bool far_off = followed[i].away > kFarOff && !followed[i].taken;
      const size_t most = far_off && g_live_riders > kRidersNear ? g_live_riders - kRidersNear : g_live_riders;
      if (!followed[i].vehicle || followed[i].gone() || followed[i].out() || (riders >= most && !wheel)) continue;
      if (far_off && (!(wheel || followed[i].police || only_lists) || (street_look + i) % kSeatLooks != 0)) continue;
      if (!game::Exists(followed[i].entity)) continue;
      const natives::Entity car = followed[i].entity;
      for (int seat = 0; seat < (far_off ? 1 : kMostSeats) && (riders < most || (wheel && seat == 0)); ++seat) {
        const game::Entity who = game::InSeat(car, seat - 1);
        if (wheel && seat == 0 && who.valid() && !(who == player)) {
          drivers.push_back({i, who, game::ModelOf(who)});
          followed[i].police = followed[i].police || hunt::IsPolice(drivers.back().model);
          followed[i].story = std::max(followed[i].story, story::OfModel(drivers.back().model));
        }
        if (riders < most && FollowsWhoIsIn(far_off, followed[i].police || only_lists, seat)) follow(who, false, false, false);
      }
    }
    const double look_took = MillisecondsSince(look_began);
    g_street_looks.all += look_took;
    g_street_looks.stores += stores_took;
    g_street_looks.longest = std::max(g_street_looks.longest, look_took);
  }
  std::vector<std::pair<size_t, OtherSample>> read;
  std::vector<std::pair<size_t, int>> missed;
  read.reserve(followed.size());
  std::vector<size_t> horn_read_slots;
  std::vector<natives::Entity> horn_vehicles;
  std::vector<std::pair<size_t, GunTick>> guns;
  std::vector<Aiming> aiming;
  std::vector<size_t> lying;   // of those first seen now
  ArmedInATick armed(kMostArmed);
  for (size_t i = 0; i < followed.size(); ++i) {   // a vehicle somebody got into comes after them all
    const natives::Entity entity = followed[i].entity;
    if (entity == player || followed[i].gone()) continue;   // who is played now is no other
    uint64_t every = 1;   // it is read in each so many ticks
    if (!followed[i].is_new() && !followed[i].with && !followed[i].taken && followed[i].last.seconds > 0) {   // one that is back is read at once
      // Somebody in a vehicle is read in the tick their vehicle is, somebody on foot in each: a pose of their body belongs to
      // the tick before the one it is seen in (plugin/body_capture.h).
      const natives::Entity& whose = followed[i].car.valid() ? followed[i].car : entity;
      const bool far_off = followed[i].vehicle ? followed[i].away > kFarOff : followed[i].car.valid() && followed[i].away > kFarRider;
      every = followed[i].out() ? kOutEvery : far_off ? kFarEvery : 1;
      if (every > 1 && (tick + (whose.a ^ whose.b) % every) % every != 0) continue;
    }
    if (!game::Exists(entity)) {
      missed.emplace_back(i, followed[i].missed + 1);
      continue;
    }
    if (followed[i].missed > 0) missed.emplace_back(i, 0);
    OtherSample sample;
    sample.seconds = now;
    if (followed[i].vehicle) {
      if (!game::Origin(entity, sample.place) || !game::Turn(entity, sample.turn)) continue;
      doors->push_back({entity, away(sample.place), false, {sample.place[0], sample.place[1], sample.place[2]}, true});
      sample.engine = game::EngineRuns(entity);
      sample.siren = game::SirenOn(entity);
      sample.radio = game::RadioOn(entity);
      horn_read_slots.push_back(read.size());
      horn_vehicles.push_back(entity);
    } else if (followed[i].animal) {
      float at[3] = {};
      float heading = 0;
      if (!game::Where(entity, at, &heading)) continue;
      const float feet_below = FeetBelow(entity, true, false, true);
      sample.place[0] = at[0];
      sample.place[1] = at[1] - feet_below;
      sample.place[2] = at[2];
      sample.turn[2] = heading;
      sample.dead = game::Down(entity);
      body_capture::Seen seen;
      seen.ped = entity;
      std::memcpy(seen.place, at, sizeof seen.place);
      seen.heading = heading;
      seen.limp = game::Limp(entity);
      sample.down = seen.limp;
      seen.distance = away(at);
      seen.feet_below = feet_below;
      seen.model = followed[i].model;
      seen.dead = sample.dead;
      seen.down = sample.down;
      seen.animal = true;
      ReadLean(&seen, ChuteState::None);
      seen.matters = sample.dead || (elsewhere && around_picture(at));
      if (!followed[i].out()) people->push_back(seen);
      followed[i].walked = true;
    } else {
      float at[3] = {};
      float heading = 0;
      if (!game::Where(entity, at, &heading)) continue;
      sample.car = game::VehicleOf(entity);
      sample.seated = sample.car.valid();
      const OtherSample& last = followed[i].last;
      const bool lead = IsLeadModel(followed[i].model);
      if (lead && !sample.seated) {
        const float moved = last.seconds > 0 ? std::hypot(at[0] - last.place[0], at[1] - last.place[1], at[2] - last.place[2]) : 0.0f;
        if (LeadIsPutAway(lead, game::Shown(entity), game::IsFrozen(entity), sample.seated, moved)) {
          if (last.seconds <= 0) continue;
          sample = last;
          sample.seconds = now;
          sample.jumping = sample.climbing = false;
          sample.put_away = true;
          read.emplace_back(i, sample);
          if (followed[i].has_gun && (followed[i].gun.aiming || followed[i].gun.shooting)) {   // and aim at nothing there
            GunTick lowered;
            lowered.seconds = now;
            GunFrom(followed[i], &lowered);
            lowered.guessed = followed[i].gun.guessed;
            guns.emplace_back(i, lowered);
          }
          continue;
        }
      }
      const float feet_below = FeetBelow(entity, !sample.seated, false);
      sample.place[0] = at[0];
      sample.place[1] = at[1] - feet_below;
      sample.place[2] = at[2];
      sample.turn[2] = heading;
      if (sample.seated) sample.seat = SeatOf(sample.car, entity, sample.car == followed[i].car ? followed[i].seat : -1);
      if (float car_at[3], car_turn[3]; sample.seated && followed[i].with && !game::Down(entity) && game::Origin(sample.car, car_at) && game::Turn(sample.car, car_turn)) {
        // Stay off the seat while GTA VI is still running the enter/climb-in animation (GET_VEHICLE_PED_IS_USING
        // already returns the vehicle when the door opens, ~1.5-2 s before the ped actually sits down).
        sample.off = game::GettingIntoVehicle(entity) || !game::SittingIn(entity, sample.car) ||
                     OffTheSeat(entity, sample.car, sample.seat, now, at, heading, car_at, car_turn);
      }
      const bool sits = sample.seated && !sample.off;
      sample.jumping = !sample.seated && game::Jumping(entity);
      sample.climbing = followed[i].with && !sample.seated && game::Climbing(entity);
      if (!sample.seated && (followed[i].with || game::InAir(entity))) sample.chute = ReadChute(entity, &sample.turn[0], &sample.turn[1]);
      sample.dead = game::Down(entity);
      body_capture::Seen seen;
      seen.ped = entity;
      seen.with = followed[i].with;
      seen.close = followed[i].with && IsLeadModel(followed[i].model);
      seen.rides = sample.seated || followed[i].rider || followed[i].car.valid();
      std::memcpy(seen.place, at, sizeof seen.place);
      seen.heading = heading;
      seen.seated = sits;
      seen.limp = !sits && game::Limp(entity);
      sample.down = !sits && IsDown(entity, at, seen.limp);
      if (!followed[i].seen && !sample.seated && (sample.dead || seen.limp) && IsUpright(entity) != Upright::Yes) lying.push_back(i);
      seen.distance = away(at);
      if (followed[i].fought) seen.distance *= kFoughtNearer;
      seen.feet_below = feet_below;
      seen.model = followed[i].model;
      seen.dead = sample.dead;
      seen.down = sample.down;
      ReadLean(&seen, sample.chute);
      // One who aims or shoots at anybody is of the scene as well: without a movement the gun would hang at their side.
      const bool armed_now = followed[i].has_gun && (followed[i].gun.aiming || followed[i].gun.shooting);
      seen.matters = followed[i].fought || sample.dead || sample.down || armed_now || (elsewhere && around_picture(at));
      if (!followed[i].out()) people->push_back(seen);
      GunTick gun;
      gun.seconds = now;
      if (!sample.dead) {
        const bool looked = LooksAtTheHand(tick, followed[i].other_index, every);
        bool asks = false;
        AimLine line;
        const bool read_it = sits ? GunFromTheSeat(followed[i], sample.car, at, heading, looked, &armed, &gun)
                                  : GunOfOther(followed[i], sample.place, heading, seen.limp, looked, &armed, &gun, &line, &asks);
        const bool begins = gun.shooting && !(followed[i].has_gun && followed[i].gun.shooting);
        // A lead is read in every tick: what was in the hand in the one before is known.
        const bool known_before = followed[i].has_gun && followed[i].with && lead;
        if (begins && known_before) gun.threw = ThrewTheLast(ThereOf(followed[i].gun), ThereOf(gun), now, arms::Thrown(followed[i].gun.had));
        if (read_it && asks) aiming.push_back({guns.size(), entity, line});
        if (read_it) guns.emplace_back(i, gun);
        if (read_it && begins) WatchAThrow(entity, gun, followed[i].let_go, now, false);
      } else if (GunOfTheDead(followed[i], sits, now, &gun)) {
        guns.emplace_back(i, gun);
      }
      if (sample.seated && !(sample.car == own_car)) follow(sample.car, true, false, followed[i].walked);
      if (!sample.seated) followed[i].walked = true;
    }
    read.emplace_back(i, sample);
  }
  if (!horn_vehicles.empty()) {
    static std::vector<uint8_t> horn_results;
    horn_results.assign(horn_vehicles.size(), 0u);
    if (HornsOnBatch(horn_vehicles.data(), horn_results.data(), horn_vehicles.size())) {
      for (size_t k = 0; k < horn_read_slots.size(); ++k) {
        read[horn_read_slots[k]].second.horn = horn_results[k] != 0u;
      }
    }
  }
  // A vehicle that is followed from now on, or again after it had given its place away, begins where the looks before had it
  // (core/street_watch.h), not in the middle of the road.
  std::vector<std::pair<size_t, OtherSample>> earlier;
  const auto as_read = [](const OtherSample& one) {
    return WasRead{one.seconds, {one.place[0], one.place[1], one.place[2]}, {one.turn[0], one.turn[1], one.turn[2]}};
  };
  for (const auto& [index, sample] : read) {
    if (!followed[index].vehicle || followed[index].last.seconds > 0) continue;
    const uint32_t number = g_street.At(sample.place);
    if (number == 0) continue;
    const bool is_new = followed[index].is_new();
    const size_t fi = followed[index].found_index;
    if (is_new && g_street.SinceWhen(number).came) {
      found[fi].came = true;
      found[fi].stood = false;
    }
    if (Has(g_sat_in, followed[index].entity)) g_street.Never(number);   // of that time there are the person's own ticks
    std::vector<WasThere> places;
    const bool on_its_way = is_new && std::find(went_off.begin(), went_off.end(), fi) != went_off.end();
    const bool known_otherwise = is_new && !on_its_way && (found[fi].stood || !found[fi].samples.empty());
    const bool nobody = is_new && found[fi].driver == 0;
    if (!known_otherwise) places = g_street.Before(number, now, sample.turn[2], nobody);
    g_street.Follows(number, places.empty() ? away(sample.place) : places.front().away);
    const bool on_wheels = !population::BoatOrAircraftModel(followed[index].model);   // the others are tilted there as they are now
    if (!places.empty()) {
      WasRead left;
      if (!is_new) {   // it had given its place away
        std::lock_guard<std::mutex> lock(g_mutex);
        const size_t oi = followed[index].other_index;
        if (oi < g_played.others.size() && !g_played.others[oi].samples.empty()) left = as_read(g_played.others[oi].samples.back());
      } else if (on_its_way && !found[fi].samples.empty()) {   // how it stood
        left = as_read(found[fi].samples.back());
        TurnOnTheWay(&places, left, as_read(sample));
      }
      if (on_wheels) TiltOnTheWay(&places, as_read(sample), left.seconds > 0 ? &left : nullptr);
    }
    for (const WasThere& was : places) {
      OtherSample& before = earlier.emplace_back(index, sample).second;
      before.seconds = was.seconds;
      std::memcpy(before.place, was.at, sizeof before.place);
      if (on_wheels) {
        before.turn[0] = was.pitch;
        before.turn[1] = was.lean;
      }
      before.turn[2] = was.heading;
      before.siren = sample.siren && !was.stands;
      before.horn = false;   // nobody knows since when
      before.radio = sample.radio && !was.stands;
    }
  }
  FollowTheAims(aiming, now, &guns);
  for (const auto& [index, gun] : guns) {
    if (gun.target == player && gun.shooting) Fought(followed[index].entity);
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_on || g_played.others.size() != known_others) return;
  for (Other& other : found) {
    const size_t oi = g_played.others.size();
    g_total_other_samples += other.samples.size();
    const double last_s = other.samples.empty() ? 0.0 : other.samples.back().seconds;
    g_index_of.try_emplace({other.entity.a, other.entity.b}, oi);
    g_active_slot.push_back(kNoSlot);
    g_other_state.push_back(kOtherActive);
    g_other_last_sec.push_back(last_s);
    g_played.others.push_back(std::move(other));
  }
  for (const auto& [index, sample] : earlier) {
    const size_t oi = followed[index].other_index;
    std::vector<OtherSample>& had = g_played.others[oi].samples;
    if (had.empty() || sample.seconds > had.back().seconds) {
      had.push_back(sample);
      ++g_total_other_samples;
      g_other_last_sec[oi] = sample.seconds;
    }
  }
  g_played.fought = g_fought;
  for (const auto& [index, sample] : read) {
    const size_t oi = followed[index].other_index;
    Other& other = g_played.others[oi];
    other.with = other.with || followed[index].with;
    other.walked = other.walked || followed[index].walked;
    other.samples.push_back(sample);
    ++g_total_other_samples;
    g_other_last_sec[oi] = sample.seconds;
  }
  for (const Followed& one : followed) {
    Other& other = g_played.others[one.other_index];
    if (!one.is_new()) {
      other.with = other.with || one.with;
      if (other.gave_way && !one.gave_way) other.missed = 0;
      other.gave_way = one.gave_way;
      other.since = one.since;
    } else {
      other.gave_way = one.gave_way;
    }
    other.police = one.police;
    other.left = one.left;
    other.aimed = one.aimed;
    other.came_near = one.came_near;
    other.hit = one.hit;
  }
  for (const AtTheWheel& wheel : drivers) {
    Other& other = g_played.others[followed[wheel.index].other_index];
    other.driver = wheel.model;
    other.driver_entity = wheel.who;
    other.whose.level = followed[wheel.index].story;
  }
  g_played.gave_way += gave_way;
  g_played.gave_way_vehicles += gave_way_vehicles;
  if (look) {
    g_played.nobody_in = g_nobody_in.size();
    g_played.police_by = g_played.police_by_off = 0;
    for (const auto& [entity, had] : g_nobody_in) {
      if (!had.police) continue;
      ++g_played.police_by;
      g_played.police_by_off += had.runs ? 0 : 1;
    }
  }
  for (const auto& [index, count] : missed) g_played.others[followed[index].other_index].missed = count;
  const auto is_a_vehicle = [](const auto& one) { return one.second.vehicle; };
  g_played.missed_vehicles = static_cast<size_t>(std::count_if(g_no_room.begin(), g_no_room.end(), is_a_vehicle));
  g_played.missed_people = g_no_room.size() - g_played.missed_vehicles;
  if (told_anew) {
    g_played.unfollowed.clear();
    for (const auto& [entity, one] : g_no_room) {
      if (one.Told()) g_played.unfollowed.push_back(one.near_by);
    }
    std::sort(g_played.unfollowed.begin(), g_played.unfollowed.end(), [](const auto& a, const auto& b) {
      return a.story != b.story ? a.story > b.story : a.away < b.away;
    });
  }
  g_played.full_from = g_full_from;
  g_played.full_missed = g_too_full.size();
  for (const size_t index : lying) g_played.others[followed[index].other_index].lay = true;
  for (const auto& [index, gun] : guns) {
    Other& other = g_played.others[followed[index].other_index];
    if (TellsOfAGun(other.gun, gun, other.with && IsLeadModel(other.model))) {
      EnsureSeatedHoldRecorded(&other.gun, gun);
      other.gun.push_back(gun);
    }
  }
  g_active_others.clear();
  for (const Followed& one : followed) {
    const size_t oi = one.other_index;
    const Other& other = g_played.others[oi];
    if (!other.with && other.gave_way) {
      g_other_state[oi] = kOtherGaveWay;
    } else if (!other.with && other.missed >= kGoneAfter) {
      g_other_state[oi] = kOtherMissedGone;
    } else {
      g_other_state[oi] = kOtherActive;
      g_active_others.push_back(oi);
    }
  }
}

// Which of Played::characters the ped is, from this tick on; a new one for one not played before. The game makes a lead
// anew after a death, and it is the same one. With g_mutex held.
int WhoIs(const natives::Entity& ped, uint64_t model) {
  std::vector<Character>& characters = g_played.characters;
  size_t who = 0;
  while (who < characters.size() && !(characters[who].ped == ped) && !(characters[who].model == model && IsLeadModel(model))) ++who;
  if (who == characters.size()) characters.push_back({ped, model});
  characters[who].ped = ped;
  return static_cast<int>(who);
}

// The look of a vehicle is read as it is first noticed and again half a second later, the fuller of the two kept: a part
// shows in its slot a moment after it was fitted. One that still says nothing is asked a few times more.
constexpr double kLookAgain = 0.5;   // seconds
constexpr int kLookReads = 2, kMostLookReads = 6;
struct LookReads {
  int reads = 0;
  double next = 0;
  size_t parts = 0;
  bool Due(double now) const { return now >= next && reads < (parts == 0 ? kMostLookReads : kLookReads); }
  void Had(double now, size_t found) {
    ++reads;
    next = now + kLookAgain;
    parts = std::max(parts, found);
  }
};
using AllReads = std::map<std::pair<uint64_t, uint64_t>, LookReads>;
AllReads g_look_reads;    // the vehicles', on the script thread
LookReads& ReadsOf(AllReads* all, const natives::Entity& of) { return (*all)[{of.a, of.b}]; }
constexpr int kMostAsked = 4;   // in one tick, whether they are there to be read
constexpr uint64_t kParkedLooks = 4;   // ticks from one parked car's to the next

// On the script thread, each tick, one at the most: a vehicle's 163 slots are asked for one by one. The one the person is in
// first, then those followed that were not read yet, so that each has a look before it is gone.
void ReadALook(double now, const natives::Entity& own_car) {
  for (const auto& car : g_look_anew) g_look_reads.erase(car);
  g_look_anew.clear();
  std::vector<natives::Entity> cars, again;
  if (own_car.valid() && ReadsOf(&g_look_reads, own_car).Due(now)) cars.push_back(own_car);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (const size_t idx : g_active_others) {
      if (idx >= g_played.others.size()) continue;
      const Other& other = g_played.others[idx];
      if (!other.vehicle || other.entity == own_car || other.gave_way || other.missed >= kGoneAfter) continue;
      const LookReads& reads = ReadsOf(&g_look_reads, other.entity);
      if (!reads.Due(now)) continue;
      // Of a parked one that was hit what was read before that is its look: a part may be off since.
      if (!other.parts.empty() && g_parked_was.count({other.entity.a, other.entity.b}) != 0) continue;
      (reads.reads == 0 ? cars : again).push_back(other.entity);
    }
  }
  cars.insert(cars.end(), again.begin(), again.end());
  // While there is none of those, now and then a parked one that is watched, the nearest first and each once: one that burns out where it
  // stands has no look any more, and came into the film in any colour.
  if (cars.empty() && g_wreck_looks % kParkedLooks == 0) {
    const ParkedBaseline* nearest = nullptr;
    natives::Entity it;
    for (const auto& [key, base] : g_parked_seen) {
      const LookReads& reads = g_look_reads[key];
      if (reads.parts > 0 || !reads.Due(now) || (nearest && nearest->away <= base.away)) continue;
      nearest = &base;
      it = {key.first, key.second};
    }
    if (nearest) cars.push_back(it);
  }
  int asked = 0;
  for (const natives::Entity& car : cars) {
    if (++asked > kMostAsked) return;
    LookReads& reads = ReadsOf(&g_look_reads, car);
    if (!game::Exists(car) || game::Wreck(car)) {
      reads.next = now + kLookAgain;
      continue;
    }
    std::vector<VehiclePart> parts = vehicles::ReadLook(car);
    const uint32_t version = RecordedVersion(vehicles::ReadVersion(car, game::ModelOf(car), parts));
    reads.Had(now, parts.size());
    if (const auto parked = g_parked_seen.find({car.a, car.b}); parked != g_parked_seen.end()) {
      parked->second.parts = parts;
      parked->second.version = version;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    if (const auto it = g_index_of.find({car.a, car.b}); it != g_index_of.end() && it->second < g_played.others.size()) {
      Other& other = g_played.others[it->second];
      if (other.vehicle && other.entity == car) {
        if (parts.size() > other.parts.size()) other.parts = parts;
        if (other.version == 0) other.version = version;
      }
    }
    if (!(car == own_car)) return;
    const auto had = std::find_if(g_played.looks.begin(), g_played.looks.end(), [&](const CarLook& look) { return look.car == car; });
    if (had == g_played.looks.end()) {
      g_played.looks.push_back({car, std::move(parts), version});
      return;
    }
    if (parts.size() > had->parts.size()) had->parts = std::move(parts);
    if (had->version == 0) had->version = version;
    return;
  }
}

// What the reads of the people's clothes and looks cost, for the line at the end of a recording.
struct ReadCost {
  int reads = 0;
  double longest = 0;   // milliseconds
  template <typename Call>
  auto Of(Call&& call) {
    const auto began = std::chrono::steady_clock::now();
    auto out = call();
    longest = std::max(longest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
    ++reads;
    return out;
  }
};
ReadCost g_dress_cost, g_worn_look_cost;                              // on the script thread, as the reads are
std::map<std::pair<uint64_t, uint64_t>, ClothesReads> g_dress_reads;   // of the people's clothes

std::vector<SeenPiece> PiecesSeen(const std::vector<wardrobe::Worn>& worn) {
  std::vector<SeenPiece> pieces;
  for (const wardrobe::Worn& on : worn) pieces.push_back({on.item, on.keyed ? static_cast<uint32_t>(on.key_lo >> 32) : 0u});
  return pieces;
}

// Somebody was read in `worn`, over `look` of their model's (looks::Shown). With g_mutex held; a change is said once for each
// person (`say`).
void SeenIn(const std::vector<wardrobe::Worn>& worn, int look, double now, uint64_t model, bool say, Clothes* clothes) {
  const bool first = clothes->seen.times.empty();
  const ClothesChange change = clothes->seen.Read(now, PiecesSeen(worn), look);
  if (clothes->seen.sets.size() > clothes->worn.size()) clothes->worn.push_back(worn);
  if (!say || (!first && !change.any())) return;
  const std::string name = LeadName(model).empty() ? "somebody with the person" : LeadName(model);
  const double at = now - g_played.began;
  // A film has a piece as it is put on; the game may have it in another state on them, or not draw it (core/piece_shown.h).
  for (const std::string& states : InLines(OtherStates(worn, kDefaultPack))) {
    log::Line("record: %s has pieces on %.2f s in that are not in the base state (put on in > now): %s", name.c_str(), at, states.c_str());
  }
  if (first) {
    log::Line("record: %s has %zu pieces on, read %.2f s in, over look %d", name.c_str(), worn.size(), at, look);
    return;
  }
  const auto items = [](const std::vector<SeenPiece>& pieces) {
    std::string text;
    for (const SeenPiece& piece : pieces) {
      char one[32];
      std::snprintf(one, sizeof(one), "%s%08X:%08X", text.empty() ? "" : " ", piece.item, piece.pack);
      text += one;
    }
    return text;
  };
  log::Line("record: %s has other clothes on %.2f s in, over look %d: on [%s], off [%s]%s", name.c_str(), at, look, items(change.on).c_str(),
            items(change.off).c_str(), clothes->seen.times.back().set >= 0 ? "" : "; no more sets of them are kept");
}

// Whether somebody is one of the story who is read piece by piece where their look says nothing (core/look_worn.h).
bool StoryByPieces(uint64_t model) {
  static const std::vector<uint64_t> story = [] {
    std::vector<uint64_t> models;
    if constexpr (kStoryPeopleByPieces) {
      for (const cast_list::Kind& kind : cast_list::All()) {
        if (kind.model.rfind("cs_", 0) == 0) models.push_back(ModelKey(kind.model));
      }
      std::sort(models.begin(), models.end());
    }
    return models;
  }();
  return std::binary_search(story.begin(), story.end(), model);
}

// Whether the view cut to where the recording's last moment has it, by the two before that; asked with each tick, and told once.
// With g_mutex held.
bool LastViewCuts() {   // the same, asked as often as one likes
  if (g_played.views.empty()) return false;
  std::vector<PlayedView> last;
  for (size_t i = g_played.views.size() - std::min<size_t>(3, g_played.views.size()); i < g_played.views.size(); ++i) {
    PlayedView& at = last.emplace_back();
    at.frame = g_played.views[i].seconds;
    std::memcpy(at.position, g_played.views[i].view.position, sizeof(at.position));
    at.yaw = g_played.views[i].view.yaw;   // a cut may only turn or zoom (core/view_cuts.h)
    at.pitch = g_played.views[i].view.pitch;
    at.fov = g_played.views[i].view.fov;
  }
  return CutsInto(last, 1.0).back();
}
bool ViewCut() {
  static double told = -1;
  if (g_played.views.empty() || g_played.views.back().seconds == told) return false;
  told = g_played.views.back().seconds;
  return LastViewCuts();
}

// On the script thread, each tick, one person at the most: what those the person plays, and those who go with them, have on.
// The leads' over and over, about once a second, as they change in the middle of a recording (core/clothes_watch.h), and more
// often after the view cut or the game put them elsewhere.
void ReadClothes(double now) {
  struct Dressed {
    natives::Entity ped;
    bool watch = false;
  };
  std::vector<Dressed> people;
  const auto add = [&](const natives::Entity& ped, uint64_t model) {
    if (std::any_of(people.begin(), people.end(), [&](const Dressed& one) { return one.ped == ped; })) return;
    if (g_dress_reads[{ped.a, ped.b}].Due(now)) people.push_back({ped, IsLeadModel(model) || StoryByPieces(model)});
  };
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const bool cut = ViewCut(), leapt = LeaptNow(g_played.body, now, kOtherMostGap);
    for (const Character& one : g_played.characters) {
      if (cut || leapt) g_dress_reads[{one.ped.a, one.ped.b}].Soon(now);
      add(one.ped, one.model);
    }
    for (const size_t idx : g_active_others) {
      if (idx >= g_played.others.size()) continue;
      const Other& other = g_played.others[idx];
      if (other.vehicle || other.missed >= kGoneAfter) continue;
      const bool story = StoryByPieces(other.model);
      if ((IsLeadModel(other.model) || story) && (cut || LeaptNow(other.samples, now, kOtherMostGap))) g_dress_reads[{other.entity.a, other.entity.b}].Soon(now);
      if (other.with || story || PiecesReadToo(other.look.seen, story)) add(other.entity, other.model);
    }
  }
  // Those who were not read yet come before those who are looked at again.
  std::stable_sort(people.begin(), people.end(), [](const Dressed& a, const Dressed& b) {
    return g_dress_reads[{a.ped.a, a.ped.b}].next < g_dress_reads[{b.ped.a, b.ped.b}].next;
  });
  int asked = 0;
  for (const Dressed& one : people) {
    const natives::Entity& ped = one.ped;
    ClothesReads& reads = g_dress_reads[{ped.a, ped.b}];
    if (++asked > kMostAsked) return;
    if (!game::Exists(ped)) {
      reads.NotThere(now);
      continue;
    }
    std::vector<wardrobe::Worn> worn;
    std::string why;
    const bool read = g_dress_cost.Of([&] { return wardrobe::Read(ped, &worn, &why); });
    if (!read || worn.empty()) {
      if (reads.Failed(now)) log::Line("record: what somebody has on could not be read yet: %s; it is tried on", why.c_str());
      return;
    }
    reads.Read(now, one.watch);
    LookSeen seen = LookSeen::Unread;
    const int look = g_worn_look_cost.Of([&] { return looks::Shown(ped, &seen); });   // of these very clothes: it goes with them
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    bool said = false;
    for (Character& played : g_played.characters) {
      if (!(played.ped == ped)) continue;
      SeenIn(worn, look, now, played.model, !std::exchange(said, true), &played.clothes);
    }
    if (const auto it = g_index_of.find({ped.a, ped.b}); it != g_index_of.end() && it->second < g_played.others.size()) {
      Other& other = g_played.others[it->second];
      if (!other.vehicle && other.entity == ped) SeenIn(worn, look, now, other.model, !std::exchange(said, true), &other.clothes);
    }
    return;
  }
}

// When the look somebody is in is read (looks::Shown): once, and again while the game says nothing or nothing that is a look
// of theirs, as it may be putting them together yet (core/look_worn.h LookReadAgain).
struct WornLookReads {
  int reads = 0;
  double next = 0;
};
std::map<std::pair<uint64_t, uint64_t>, WornLookReads> g_worn_look_reads;   // on the script thread

// On the script thread, each tick, one at the most: which of their model's looks everybody is in who is followed, those
// played, and whoever was at the wheel of a vehicle as it came.
void ReadWornLooks(double now) {
  struct Asked {
    natives::Entity ped;
    bool by_pieces = false;
  };
  std::vector<Asked> people;
  const auto due = [&](const natives::Entity& ped, const LookRead& look, uint64_t model) {
    if (!ped.valid() || look.look >= 0) return;
    const WornLookReads& reads = g_worn_look_reads[{ped.a, ped.b}];
    const bool by_pieces = StoryByPieces(model);
    if (LookReadAgain(reads.reads, by_pieces) && now >= reads.next) people.push_back({ped, by_pieces});
  };
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (const Character& one : g_played.characters) due(one.ped, one.look, one.model);
    for (const size_t idx : g_active_others) {
      if (idx >= g_played.others.size()) continue;
      const Other& other = g_played.others[idx];
      if (other.missed >= kGoneAfter) continue;
      if (other.vehicle) due(other.driver_entity, other.driver_look, other.driver);
      else due(other.entity, other.look, other.model);
    }
  }
  int asked = 0;
  for (const auto& [ped, by_pieces] : people) {
    if (++asked > kMostAsked) return;
    WornLookReads& reads = g_worn_look_reads[{ped.a, ped.b}];
    reads.next = now + LookReadAgainIn(reads.reads, by_pieces);
    if (!game::Exists(ped)) {
      ++reads.reads;
      continue;
    }
    LookRead read;
    read.look = g_worn_look_cost.Of([&, who = ped] { return looks::Shown(who, &read.seen); });
    ++reads.reads;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    for (Character& one : g_played.characters) {
      if (one.ped == ped) one.look = read;
    }
    if (const auto it = g_index_of.find({ped.a, ped.b}); it != g_index_of.end() && it->second < g_played.others.size()) {
      Other& other = g_played.others[it->second];
      if (!other.vehicle && other.entity == ped) other.look = read;
    }
    for (const size_t idx : g_active_others) {
      if (idx >= g_played.others.size()) continue;
      Other& other = g_played.others[idx];
      if (other.vehicle && other.driver_entity == ped) other.driver_look = read;
    }
    return;
  }
}

// As a recording ends: how many of the people's looks were read, and what all of it cost.
void SayWhatWasWorn() {
  size_t people = 0, read = 0, unlisted = 0, built = 0;
  const auto count = [&](const LookRead& look) {
    ++people;
    read += look.seen == LookSeen::Listed ? 1 : 0;
    unlisted += look.seen == LookSeen::NotListed ? 1 : 0;
    built += look.seen == LookSeen::Built ? 1 : 0;
  };
  for (const Character& one : g_played.characters) count(one.look);
  for (const Other& other : g_played.others) {
    if (!other.vehicle) count(other.look);
    else if (other.driver_entity.valid()) count(other.driver_look);
  }
  log::Line("record: the look of %zu of %zu people was read, %zu wore one that is no look of their model, %zu one built again as a whole",
            read, people, unlisted, built);
}

// On the script thread: which of the vehicles has burnt out, and when. Those the person was in are looked at with each tick, those
// followed with every third.
constexpr uint64_t kWreckLooks = 3;
void LookForWrecks(const natives::Entity& in, double now) {
  if (in.valid() && std::find(g_sat_in.begin(), g_sat_in.end(), in) == g_sat_in.end()) g_sat_in.push_back(in);
  const uint64_t tick = g_wreck_looks++;
  std::vector<natives::Entity> cars = g_sat_in;
  double began = 0;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    began = g_played.began;
    for (const size_t idx : g_active_others) {
      if (idx >= g_played.others.size()) continue;
      const Other& other = g_played.others[idx];
      if (other.vehicle && !other.gave_way && other.missed < kGoneAfter && (tick + idx) % kWreckLooks == 0) cars.push_back(other.entity);
    }
  }
  for (const natives::Entity& car : cars) {
    WreckLook& look = g_wreck_seen[{car.a, car.b}];
    if (look.burnt() || !game::Exists(car)) continue;
    const WreckLook::Found found = look.Look(now, game::Wreck(car), game::BurntOut(car));
    if (found == WreckLook::Found::Nothing) continue;
    // Of a drowned one that is blown up later the film has the blast: the last of the two counts (Played::wrecked).
    const bool blew_up = found == WreckLook::Found::BlewUp;
    log::Line("record: a vehicle is a wreck %.2f s in%s", now - began,
              blew_up ? "" : found == WreckLook::Found::Drowned ? ": its engine has drowned" : " and was when it came");
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    g_played.wrecked.push_back({car, blew_up ? now : -1.0});
  }
}

// When the game had the vehicles that the person, or somebody who goes with them, was in (Played::had). On the script thread, after
// FollowOthers: in a tick in which that read the store of vehicles, the store has each where the game says it is.
void FollowTheirVehicles(double now) {
  std::vector<natives::Entity> cars = g_sat_in;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    for (const size_t idx : g_active_others) {
      if (idx >= g_played.others.size()) continue;
      const Other& other = g_played.others[idx];
      if (!other.vehicle && other.with && !other.samples.empty() && other.samples.back().car.valid()) cars.push_back(other.samples.back().car);
    }
  }
  for (const natives::Entity& car : cars) {
    if (std::none_of(g_their_cars.begin(), g_their_cars.end(), [&](const Played::HadVehicle& one) { return one.car == car; })) g_their_cars.push_back({car, {}});
  }
  bool changed = false;
  for (Played::HadVehicle& one : g_their_cars) {
    const bool there = game::Exists(one.car);
    if (there != (one.there.gone < 0)) {
      one.there.gone = there ? -1 : now;
      changed = true;
    }
    float at[3] = {};
    if (!there || one.there.seen >= 0 || !game::Where(one.car, at, nullptr)) continue;
    const StreetWatch::Since since = g_street.SinceWhen(g_street.At(at));
    if (since.seconds < 0) continue;
    one.there.seen = since.seconds;
    one.there.came = since.came;
    changed = true;
  }
  if (!changed) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_on && !g_new.load()) g_played.had = g_their_cars;
}

void Step(float) {
  if (!g_on.load(std::memory_order_acquire)) return;
  const double now = Seconds();
  if (g_new.exchange(false)) {
    g_feet.Clear();
    if (thing_notes::Enabled()) thing_notes::Reset();
    g_animal_feet.Clear();
    g_sat_in.clear();
    g_their_cars.clear();
    g_sits.clear();
    g_had.clear();
    g_look_reads.clear();
    g_dress_reads.clear();
    g_worn_look_reads.clear();
    g_dress_cost = g_worn_look_cost = ReadCost{};
    g_left_car = {};
    g_damage.clear();
    g_damage_ticks = 0;
    g_damage_notes = 0;
    g_wreck_looks = 0;
    g_wreck_seen.clear();
    g_doors.clear();
    g_hop = 0;
    g_not_now.clear();
    g_not_from_picture.clear();
    g_no_room.clear();
    g_too_full.clear();
    g_full_from = -1;
    g_nobody_in.clear();
    g_parked_was.clear();
    g_parked_notes = 0;
    g_blasts_beside = {};
    g_look_anew.clear();
    g_parked_seen.clear();
    g_parked_turn = {};
    g_street.Clear();
    g_crowd.Clear();
    g_street_looks = {};
    g_index_of.clear();
    g_active_others.clear();
    g_active_slot.clear();
    g_other_state.clear();
    g_other_last_sec.clear();
    g_total_other_samples = 0;
    g_knocks.Clear();
    g_knocks_of = {};
    g_fought.clear();
    g_aimed_cars.clear();
    g_down.clear();
    g_dead_since.clear();
    g_place_notes = 0;
    g_parts_read.clear();
    g_own_gun = {};
    g_own_gun_of = {};
    g_met = {};
    g_thrown.clear();
    g_blasts.Anew();
    g_blast_notes = 0;
    g_blasts_full = false;
  }
  {
    const TickSeconds went = game_clock::Last();
    std::lock_guard<std::mutex> lock(g_mutex);
    g_slow_world.Tick(now - g_played.began, went.frame, went.world, game::TimeScaleTold());
  }
  BodySample body;
  body.seconds = now;
  float place[3] = {};
  const game::Entity player = game::Player();
  for (const game::Entity& ped : hunt::Fighters(player)) Fought(ped);   // before the recording has them leave the person alone
  hunt::WhileRecording(player);
  const bool body_read = player.valid() && game::Where(player, place, &body.heading);
  float feet_below = actors::kMiddleOverFeet;
  if (body_read) {
    // A ped is read by its middle; a recording is of its feet, as a walk's points are.
    feet_below = FeetBelow(player, !game::VehicleOf(player).valid(), true);
    body.place = {place[0], place[1] - feet_below, place[2]};
    body.jumping = game::Jumping(player);
    body.climbing = game::Climbing(player);   // a climb or a vault (core/climbs.h)
    if (!game::VehicleOf(player).valid()) body.chute = ReadChute(player, &body.pitch, &body.roll);
  }
  CarSample car;
  car.seconds = now;
  car.car = game::VehicleOf(player);
  const bool car_read = car.car.valid() && game::Origin(car.car, car.place) && game::Turn(car.car, car.turn);
  if (car_read) {
    car.model = game::ModelOf(car.car);
    car.wheels = wheel_feed::Read(car.car);
    rotors::State turns;
    if (rotors::Read(car.car, &turns)) car.rotor = !turns.engine ? 0.0f : std::clamp(turns.speed, 0.0f, 1.0f);
    // IS_VEHICLE_IN_BURNOUT reports the vehicle's state regardless of input device.
    const auto spin = natives::Call(0x03F9F3B7C0AFD657ull, natives::Args().E(car.car));
    car.burnout = spin.ok && spin.Bool();
    car.engine = game::EngineRuns(car.car);
    car.siren = game::SirenOn(car.car);
    car.horn = game::HornOn(car.car);
    car.radio = game::RadioOn(car.car);
    // How far its origin rests over the ground, measured here on the script thread: asked of a tick after the
    // recording, with the film's lock held, the tick waited on that lock and the ask always ran out (1.5 s a car).
    if (!(car.car == g_lift_car) || car.model != g_lift_model) {
      g_lift_car = car.car;
      g_lift_model = car.model;
      g_lift = 0;
      g_floor = vehicles::FloorOf(car.model);
      g_own_seat = -1;
    }
    car.seat = g_own_seat = SeatOf(car.car, player, g_own_seat);
    // Stay off the seat while breaking in / opening the door / climbing into the cab so the walk + recorded
    // body animation continues seamlessly until the character actually lands in the seat.
    car.off = body_read && (game::GettingIntoVehicle(player) || !game::SittingIn(player, car.car) ||
                            OffTheSeat(player, car.car, car.seat, now, place, body.heading, car.place, car.turn));
    if (g_lift <= 0) {
      const float down[3] = {car.place[0], car.place[1] - 3.0f, car.place[2]};
      float hit[3] = {};
      if (game::Probe(car.place, down, hit, car.car, 1)) {
        const float found = car.place[1] - hit[1];
        if (LiftFits(found, g_floor)) g_lift = found;   // a car in the air or on a ramp tries again next tick
      }
    }
    car.lift = g_lift;
    car.floor = g_floor;
    g_left_car = car.car;
    g_left_runs = car.engine;
  }
  bool engine_changed = false;   // of the vehicle the character got out of
  if (!car.car.valid() && g_left_car.valid() && game::Exists(g_left_car)) {
    const bool runs = game::EngineRuns(g_left_car);
    engine_changed = runs != g_left_runs;
    g_left_runs = runs;
  }
  const uint64_t person_model = body_read ? game::ModelOf(player) : 0;
  // What the game shows, each tick: the first is where the director's camera comes back to, and all of them
  // are the player view.
  game::View view;
  const bool view_read = game::RenderedView(&view);
  // The gun: what is in the hand, the aim and the shots; while aiming or shooting, whom at and where
  // the line from the camera met the world. One that met nothing, at the sky or far away, went to its end. In a vehicle's seat
  // only the shots, with what is fired or thrown out of one.
  GunTick gun;
  bool met = false;
  const bool sits = car.car.valid() && !car.off;   // not on the way in or out, nor at a vehicle's boot
  GunThere had_before;   // the weapon in the tick before
  if (body_read) {
    if (!(g_own_gun_of == player)) g_own_gun = {};
    g_own_gun_of = player;
    had_before = g_own_gun;
    KeepThere(g_own_gun, &gun);
    ReadTheGun(player, true, now, &gun);
    g_own_gun = ThereOf(gun);
    gun.picked_up = PickedUp(player, gun.weapon);
  }
  if (body_read) {
    gun.seconds = now;
    if (sits && !ShootsFromASeat(gun.weapon)) gun.weapon = 0;
    gun.aiming = !sits && game::FreeAiming();
    gun.shooting = game::Shooting(player);
    gun.reloading = !sits && game::Reloading(player);
    // Keep `seat = false` on non-shooting seated ticks (with `aiming = false`) so GunplayOf preserves
    // in-vehicle held weapons in `gun.held`, and set `seat = true` on seated shooting ticks so `shot.weapon`
    // stays populated for OutOfTheVehicle without generating spurious on-foot aims.
    gun.seat = sits && gun.shooting;
    if (gun.aiming || gun.shooting) {
      gun.target = game::AimedAt();
      if (view_read) {
        float far_end[3];
        AimLineEnd(view.position, view.yaw, view.pitch, far_end);
        uint64_t struck[2] = {};
        met = sits ? MetFromTheSeat(view.position, far_end, car.car, player, gun.at, struck)
                   : game::Probe(view.position, far_end, gun.at, player, game::kProbeAll, struck);
        if (!met) std::memcpy(gun.at, far_end, sizeof(gun.at));
        gun.has_at = true;
        if (!gun.target.valid() && met && (struck[0] || struck[1])) gun.target = natives::Entity{struck[0], struck[1]};
      }
      AimsAt(gun.target);
    }
  }
  // One of the director's own vehicles is held where the film has it, frozen, its engine off for good: the
  // person in its seat could not drive it. The film's keeper does not run while a recording does (it is the
  // flight's), so it is let go here, once (2026-12-16: a second recording with the same car went 0.0 m).
  const uint64_t fleet = car.car.valid() ? vehicles::IdOf(car.car) : 0;
  bool let_go = false;
  double began = now;
  double jumped_at = -1;   // seconds into the recording a jump began in this tick
  double shot_at = -1;     // and a shot
  uint32_t let_go_of = 0;  // what was in the hand shortly before it
  double became_at = -1;   // the person went on as another character
  double set_down_after = -1;   // and was set down where the game has them, seconds after that
  double chute_at = -1;    // it is otherwise with their parachute
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    // It begins where its first tick has everyone: asked for from another thread, the frame's step may be counted already.
    if (g_ticks++ == 0) g_played.began = now;
    if (person_model != 0 && g_played.person_model == 0) g_played.person_model = person_model;
    if (person_model != 0) {
      const int who = WhoIs(player, person_model);
      if (g_played.spells.empty() || g_played.spells.back().who != who) {
        if (!g_played.spells.empty()) became_at = now - g_played.began;
        g_played.spells.push_back({now, who});
      }
    }
    if (body_read && g_played.spells.size() > 1 && !g_played.body.empty() && IsLeadModel(person_model) &&
        SetDownAnew(g_played.spells.back(), g_played.body.back(), body)) {
      PlayedSpell& spell = g_played.spells.back();
      ForgetFrom(&g_played.body, spell.from);
      ForgetFrom(&g_played.car, spell.from);
      ForgetFrom(&g_played.gun, spell.from);
      ForgetFrom(&g_played.views, spell.from);
      set_down_after = now - spell.from;
      spell.from = now;
    }
    if (body_read) {
      if (body.jumping && (g_played.body.empty() || !g_played.body.back().jumping)) {
        jumped_at = g_played.body.empty() ? 0.0 : now - g_played.body.front().seconds;
      }
      if (body.chute != (g_played.body.empty() ? ChuteState::None : g_played.body.back().chute)) chute_at = now - g_played.began;
      g_played.body.push_back(body);
    }
    if (car_read) g_played.car.push_back(car);
    if (engine_changed) g_played.engines.push_back({now, g_left_car, g_left_runs});
    if (fleet && std::find(g_played.freed.begin(), g_played.freed.end(), fleet) == g_played.freed.end()) {
      g_played.freed.push_back(fleet);
      let_go = true;
    }
    if (view_read && !g_played.has_view) {
      g_played.view = view;
      g_played.has_view = true;
    }
    // It is the view of the picture before this tick: noted with this one's moment, the camera trailed a car by a frame, 40 cm
    // at 40 km/h, and trembled against it by as much as the frames were uneven.
    if (view_read && g_tick_before >= 0 && (g_played.views.empty() || g_tick_before > g_played.views.back().seconds)) {
      g_played.views.push_back({g_tick_before, view});
    }
    g_tick_before = now;
    if (body_read) {
      if (gun.shooting && (g_played.gun.empty() || !g_played.gun.back().shooting)) {
        shot_at = now - g_played.began;
        let_go_of = LetGo(g_played.gun, now);
        if (let_go_of == 0) {
          if (IsAWeapon(had_before.weapon) && InAHand(had_before.place)) {
            let_go_of = had_before.weapon;
          } else if (IsAWeapon(had_before.had) && now - had_before.had_at <= kThrownWithin) {
            let_go_of = had_before.had;
          }
        }
        gun.threw = ThrewTheLast(had_before, ThereOf(gun), now, arms::Thrown(had_before.had));
        if (sits && !IsAWeapon(gun.weapon) && gun.threw == 0 && arms::Thrown(let_go_of)) gun.threw = let_go_of;
      }
      if (KeepOwnGunTick(g_played.gun, gun, became_at >= 0 || set_down_after >= 0, sits)) {
        EnsureSeatedHoldRecorded(&g_played.gun, gun);
        g_played.gun.push_back(gun);
      }
    }
    began = g_played.began;
  }
  if (let_go) vehicles::Release(fleet);
  LookForWrecks(car_read ? car.car : natives::Entity{}, now);
  if (became_at >= 0) {
    const std::string name = LeadName(person_model);
    log::Line("record: the person went on as %s %.2f s in", name.empty() ? "another character" : name.c_str(), became_at);
  }
  if (set_down_after >= 0) log::Line("record: the game set them down %.2f s later", set_down_after);
  if (jumped_at >= 0) log::Line("record: a jump %.2f s in", jumped_at);
  if (chute_at >= 0) {
    log::Line("record: parachute %s %.2f s in, the body turned (%.3f, %.3f) at %.3f%s", ChuteName(body.chute), chute_at, body.pitch, body.roll,
              body.heading, game::Limp(player) ? ", limp" : "");
  }
  if (shot_at >= 0) {
    log::Line("record: a shot %.2f s in, weapon 0x%08X, aimed at %s, the line met %s%s%s", shot_at, gun.threw != 0 ? gun.threw : gun.weapon,
              gun.target.valid() ? "someone" : "nobody", met ? "the world" : "nothing", sits ? ", from a vehicle" : "",
              gun.threw != 0 ? ", the last of them thrown" : "");
    WatchAThrow(player, gun, let_go_of, now, true);
  }
  std::vector<body_capture::Seen> people;
  if (body_read) {
    body_capture::Seen own;
    own.ped = player;
    own.own = own.with = true;
    std::memcpy(own.place, place, sizeof own.place);
    own.heading = body.heading;
    own.seated = sits;
    own.limp = !own.seated && game::Limp(player);
    own.down = !own.seated && game::Down(player);
    ReadLean(&own, body.chute);
    own.feet_below = feet_below;
    own.model = person_model;
    people.push_back(own);
  }
  std::vector<DoorLook> doors;
  if (player.valid() || view_read) FollowOthers(player, car.car, view_read ? view.position : nullptr, now, &people, &doors);
  FollowTheirVehicles(now);
  if (player.valid()) FollowDamage(car.car, place, now);
  FollowThrown(now, began, LookForBlasts(now, began, body_read ? place : nullptr, view_read ? view.position : nullptr));
  // The vehicles the person was in, also once they are out of them: a door is shut behind them, and a boot opened.
  for (const natives::Entity& own : g_sat_in) {
    auto had = std::find_if(doors.begin(), doors.end(), [&](const DoorLook& look) { return look.car == own; });
    if (had == doors.end()) {
      if (own == car.car && car_read) {
        doors.push_back({own, 0, true, {car.place[0], car.place[1], car.place[2]}, true});
        continue;
      }
      if (!game::Exists(own)) continue;
      float at[3] = {};
      const bool has_at = game::Origin(own, at);
      doors.push_back({own, 0, false, {at[0], at[1], at[2]}, has_at});
      had = doors.end() - 1;
    }
    had->own = own == car.car;
  }
  FollowDoors(doors, g_wreck_looks, now);
  FollowWorldDoors(now, body_read ? place : nullptr, view_read ? view.position : nullptr, people);
  {
    std::vector<ThingPasser> thing_passers;
    thing_passers.reserve(people.size() + doors.size());
    for (const body_capture::Seen& one : people) {
      thing_passers.push_back({{one.place[0], one.place[1], one.place[2]}, false, 0.0f, one.own || (one.with && IsLeadModel(one.model))});
    }
    for (const DoorLook& look : doors) {
      if (!look.car.valid()) continue;
      float at[3] = {}, vel[3] = {};
      if (look.has_place) {
        std::memcpy(at, look.place, sizeof at);
      } else {
        if (!game::Exists(look.car) || !game::Origin(look.car, at)) continue;
      }
      const float speed = game::Velocity(look.car, vel) ? std::hypot(vel[0], vel[1], vel[2]) : 0.0f;
      thing_passers.push_back({{at[0], at[1], at[2]}, true, speed, false});
    }
    // What an explosion of the last seconds did, a chandelier that came down, counts though nobody is there.
    constexpr size_t kMostBeside = 16;   // the last ones
    size_t beside = 0;
    for (auto one = g_blasts.all().rbegin(); one != g_blasts.all().rend() && beside < kMostBeside; ++one) {
      if (now - one->since > kBlastIsNearFor || !KeptBlast(one->blast)) continue;
      thing_passers.push_back({{one->blast.at[0], one->blast.at[1], one->blast.at[2]}, false, 0.0f, false, true});
      ++beside;
    }
    world_things::TickRecording(now, thing_passers);
    if (!thing_passers.empty()) {
      static std::vector<float> veg_passers;
      veg_passers.clear();
      veg_passers.reserve(thing_passers.size() * 3);
      for (const ThingPasser& tp : thing_passers) {
        veg_passers.push_back(tp.at[0]);
        veg_passers.push_back(tp.at[1]);
        veg_passers.push_back(tp.at[2]);
      }
      vegetation::TickRecording(now, veg_passers.data(), thing_passers.size());
    }
    // The things of a scene stand elsewhere from the very tick on in which it cuts, and are looked at only now and then.
    bool cut = false;
    if (view_read) {
      std::lock_guard<std::mutex> lock(g_mutex);
      cut = !g_played.views.empty() && g_played.views.back().seconds >= now - 1e-6 && LastViewCuts();
    }
    thing_ways::TickRecording(now, body_read ? place : (view_read ? view.position : nullptr), thing_passers, cut);
  }
  FollowSky(now);
  FollowWind(now);
  if (car_read && car.car.valid()) {
    wheel_fx::TickVehicleRecording(now, 0, car.car, car.place, car.turn[2], car.wheels, car.burnout, 0.0f);
  }
  if (player.valid()) wheel_fx::TickPedRecording(now, 0, player);
  place_state::WhileRecording(now, view_read ? view.position : nullptr, people);
  ReadALook(now, car_read ? car.car : natives::Entity{});
  ReadClothes(now);
  ReadWornLooks(now);
  body_capture::Tick(now, people);
  scenery::WhileRecording(now);
  if (thing_notes::Enabled()) thing_notes::Tick(now, now - began, people);
}

}  // namespace

void Init() { script_tick::AddFrame(&Step, "record"); }

void Begin() {
  const RecordingBudget budget = ClampBudget(keys::Get().recording_budget);
  body_capture::Begin(budget.bodies);
  place_state::Begin();
  world_things::BeginRecording();
  thing_ways::BeginRecording();
  vegetation::BeginRecording();
  wheel_fx::BeginRecording();
  std::lock_guard<std::mutex> lock(g_mutex);
  g_budget = budget;
  g_live_vehicles = static_cast<size_t>(std::clamp(budget.vehicles * 2 / 3, 20, 100));
  g_live_people = static_cast<size_t>(std::clamp(budget.people, 10, 120));
  g_live_riders = static_cast<size_t>(std::clamp(budget.vehicles, 20, 150));
  g_played = Played{};
  g_played.budget = budget;
  log::Line("record: scene size budget: %d vehicles (%zu live), %d people (%zu live), %d animated bodies, %d film max",
            budget.vehicles, g_live_vehicles, budget.people, g_live_people, budget.bodies, budget.most);
  g_world_doors.Clear();
  g_sky.Clear();
  g_wind.Clear();
  g_slow_world = SlowWorld();
  g_played.began = Seconds();
  g_ticks = 0;
  g_tick_before = -1;
  g_looks = 0;
  g_new = true;
  g_on = true;
}

namespace {

template <typename Vec>
void DropOlderSamples(Vec* vec, double cutoff_s) {
  auto it = std::find_if(vec->begin(), vec->end(), [cutoff_s](const auto& s) { return s.seconds >= cutoff_s; });
  if (it != vec->begin()) vec->erase(vec->begin(), it);
}

size_t EstimatePlayedBytes(const Played& p) {
  size_t bytes = sizeof(Played);
  bytes += p.body.capacity() * sizeof(BodySample);
  bytes += p.car.capacity() * sizeof(CarSample);
  bytes += p.views.capacity() * sizeof(Played::Seen);
  bytes += p.gun.capacity() * sizeof(GunTick);
  bytes += p.blasts.capacity() * sizeof(RecordedBlast);
  bytes += p.engines.capacity() * sizeof(Played::EngineTick);
  bytes += p.doors.size() * 256;
  bytes += p.damage.size() * 256;
  for (const Other& o : p.others) {
    bytes += sizeof(Other) + o.samples.capacity() * sizeof(OtherSample) + o.gun.capacity() * sizeof(GunTick);
  }
  return bytes;
}

void TrimPlayedToCutoff(Played* p, double cutoff_s, bool keep_inactive_others) {
  if (!p) return;
  DropOlderSamples(&p->body, cutoff_s);
  DropOlderSamples(&p->car, cutoff_s);
  DropOlderSamples(&p->views, cutoff_s);
  DropOlderSamples(&p->engines, cutoff_s);
  DropOlderSamples(&p->gun, cutoff_s);
  DropOlderSamples(&p->blasts, cutoff_s);
  // Keep the latest spell active at cutoff_s so PlayedBy knows which character was active at window start.
  if (p->spells.size() > 1) {
    size_t last_le = 0;
    for (size_t i = 0; i < p->spells.size(); ++i) {
      if (p->spells[i].from <= cutoff_s) last_le = i;
    }
    if (last_le > 0) p->spells.erase(p->spells.begin(), p->spells.begin() + static_cast<std::ptrdiff_t>(last_le));
  }
  if (!p->spells.empty() && p->spells.front().from < cutoff_s) p->spells.front().from = cutoff_s;
  for (Other& o : p->others) {
    DropOlderSamples(&o.samples, cutoff_s);
    DropOlderSamples(&o.gun, cutoff_s);
  }
  if (!keep_inactive_others) {
    p->others.erase(std::remove_if(p->others.begin(), p->others.end(),
                                   [](const Other& o) { return o.samples.empty() && o.missed >= kGoneAfter; }),
                    p->others.end());
  } else {
    p->others.erase(std::remove_if(p->others.begin(), p->others.end(), [](const Other& o) { return o.samples.empty(); }),
                    p->others.end());
  }
  if (!p->views.empty()) {
    p->has_view = true;
    p->view = p->views.front().view;
  }
  if (p->began < cutoff_s) p->began = cutoff_s;
}

}  // namespace

size_t PruneBefore(double cutoff_s) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_on) return 0;
  TrimPlayedToCutoff(&g_played, cutoff_s, false);
  g_wind.PruneBefore(cutoff_s);
  vegetation::PruneBefore(cutoff_s);
  wheel_fx::PruneBefore(cutoff_s);
  g_played.full_from = -1;
  g_played.full_missed = 0;
  return EstimatePlayedBytes(g_played);
}

Played Snapshot(double from_s) {
  Played snap;
  double now = Seconds();
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return snap;
    snap = g_played;
    snap.world_doors = g_world_doors.Kept();
    snap.sky = g_sky.Kept();
    snap.wind = g_wind.Kept();
  }
  const double effective_from = std::max(snap.began, from_s);
  TrimPlayedToCutoff(&snap, effective_from, true);
  snap.began = effective_from;
  snap.seconds = std::max(0.0, now - effective_from);
  snap.movement = body_capture::Snapshot(effective_from);
  snap.world_things = world_things::SnapshotRecording();
  snap.thing_ways = thing_ways::SnapshotRecording(now, 60);
  snap.vegetation = vegetation::SnapshotRecording(effective_from);
  wheel_fx::SnapshotRecording(effective_from, &snap.wheel_fx, &snap.ped_stains, &snap.vehicle_dirt);
  snap.place = place_state::Snapshot(now);
  return snap;
}

Played End() {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_on) g_played.seconds = Seconds() - g_played.began;
    g_on = false;
  }
  body_capture::Captured movement = body_capture::End();
  const double ended = Seconds();
  std::vector<RecordedThing> world_things_kept = world_things::EndRecording(ended);
  std::vector<ThingWay> thing_ways_kept = thing_ways::EndRecording(ended, 60);
  std::vector<RecordedVegetation> veg_kept = vegetation::EndRecording();
  std::vector<RecordedWheelFx> wfx_kept;
  std::vector<RecordedPedStains> pstains_kept;
  std::vector<RecordedVehicleDirt> vdirt_kept;
  wheel_fx::EndRecording(&wfx_kept, &pstains_kept, &vdirt_kept);
  std::lock_guard<std::mutex> lock(g_mutex);
  g_played.movement = std::move(movement);
  g_played.world_things = std::move(world_things_kept);
  g_played.thing_ways = std::move(thing_ways_kept);
  g_played.vegetation = std::move(veg_kept);
  g_played.wheel_fx = std::move(wfx_kept);
  g_played.ped_stains = std::move(pstains_kept);
  g_played.vehicle_dirt = std::move(vdirt_kept);
  g_played.world_doors = g_world_doors.Kept();
  if (const std::string slow = g_slow_world.End(); !slow.empty()) log::Line("%s", slow.c_str());
  if (g_world_doors.seen() > 0) {
    const size_t moved = static_cast<size_t>(std::count_if(g_played.world_doors.begin(), g_played.world_doors.end(), [](const RecordedDoor& door) { return !door.stood; }));
    log::Line("record: %zu of the world's doors were near: %zu moved, %zu more were passed", g_world_doors.seen(), moved, g_played.world_doors.size() - moved);
    const WorldDoorLog::LeftOut out = g_world_doors.left_out();
    if (out.came) log::Line("record: there were more than %zu of them: some that came later are not in the recording", WorldDoorLog::kMostSeen);
    if (out.kept > 0) {
      log::Line("record: %zu of those that moved or were passed are not in it: it has room for %zu", out.kept, WorldDoorLog::kMostKept);
    }
    if (out.moves > 0) {
      log::Line("record: %zu of them moved so often that they stand still from some moment on: there is room for %zu moves of each", out.moves,
                WorldDoorLog::kMostSamples);
    }
  }
  g_world_doors.Clear();
  g_played.sky = g_sky.Kept();
  if (g_sky.seen()) {
    log::Line("record: it ended at %s; a minute of the game's day took %.0f ms, the clock jumped %d times", SkyText(g_sky.last()).c_str(), g_sky.MinuteMs(),
              g_sky.jumps());
  } else {
    log::Line("record: the game said nothing of its hour and its weather");
  }
  g_sky.Clear();
  g_played.wind = g_wind.Kept();
  if (g_wind.seen()) {
    log::Line("record: wind captured %zu samples, ended at %s", g_played.wind.samples.size(), WindText(g_wind.last()).c_str());
  }
  g_wind.Clear();
  g_played.place = place_state::End(Seconds());
  SayWhatWasWorn();
  script_tick::Post([] {
    log::Line("record: clothes were read %d times, %.2f ms at the longest, looks %d times, %.2f ms", g_dress_cost.reads,
              g_dress_cost.longest, g_worn_look_cost.reads, g_worn_look_cost.longest);
  });
  script_tick::Post([] { if (!g_on.load()) hunt::RecordingEnded(); });
  script_tick::Post([] { if (!g_on.load()) SayWhoThePictureHad(Seconds()); });
  script_tick::Post([] { if (!g_on.load()) SayWhatDrove(); });
  script_tick::Post([] { if (!g_on.load() && thing_notes::Enabled()) thing_notes::Ended(); });
  return std::exchange(g_played, Played{});
}

State Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  State state;
  state.on = g_on;
  state.elapsed = g_on ? Seconds() - g_played.began : 0;
  state.ticks = g_ticks;
  state.body = g_played.body.size();
  state.car = g_played.car.size();
  state.others = g_played.others.size();
  return state;
}

}  // namespace gta6d::record
