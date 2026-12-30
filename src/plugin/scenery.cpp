#include "plugin/scenery.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>

#include "plugin/fly.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/physics_rest.h"
#include "plugin/pools.h"
#include "plugin/props.h"
#include "plugin/scene_props.h"
#include "plugin/script_gate.h"
#include "plugin/script_tick.h"
#include "plugin/thing_ways.h"
#include "plugin/throws.h"
#include "plugin/world_doors.h"
#include "plugin/world_things.h"

namespace gta6d::scenery {
namespace {

using natives::Args;
using natives::Call;

// Verified on build 1.0.2.1.
constexpr uint64_t kFixObjectFragment = 0xB83742EA063E97ECull;              // (object)
constexpr uint64_t kRemoveDecalsFromObject = 0x1FFECEBF04768D45ull;         // (object)
constexpr uint64_t kRemoveDecalsInRange = 0xFD6FD4BF7921A605ull;            // (place, radius)
constexpr uint64_t kStopFireInRange = 0x42BDE8F724C70DB8ull;                // (place, radius)
constexpr uint64_t kSetObjectBurnLevel = 0x2324453AD86839CCull;             // (object, level, bool)

constexpr ULONGLONG kLookEveryMs = 250;       // while the film goes on
constexpr ULONGLONG kLookAtRestMs = 1000;     // ... and while it stands
constexpr size_t kMostAtATick = 48;           // of things put right
constexpr float kFilmsReach = 150.0f;         // metres from the film's own: what was broken there before anybody looked is put right
constexpr float kAskedReach = 60.0f;          // metres of fires and marks around a place, by the command

SceneryKeeper g_keeper;
SceneryRewind g_rewind;
SceneryClearing g_clearing;
SceneryWaits g_waits;
std::vector<pools::Kept> g_kept;       // kept between the looks for their room
std::vector<SceneryThing> g_things;
State g_state;
PlaceBodies g_bodies;
std::atomic<bool> g_solid{true};
std::atomic<int> g_solid_percent{100};
std::atomic<uint64_t> g_solid_looked{0};   // GetTickCount64
ULONGLONG g_looked = 0;
bool g_look_failed = false;
uint64_t g_film = 0, g_serial = 0;
double g_frame = 0;                    // the film's, at the last tick
std::vector<SceneryMark> g_marks;      // ... and what it does, by the game's axes
bool g_new_flight = true;              // nobody has looked since the director's camera came on
SceneryPace g_pace;                    // whether the film went on since the last look
bool g_take = false;                   // a recording is looked at
double g_take_seconds = 0;

std::vector<SceneryMark> ByTheGame(const std::vector<SceneryMark>* marks) {
  std::vector<SceneryMark> out;
  if (!marks) return out;
  out.reserve(marks->size());
  for (const SceneryMark& mark : *marks) {
    const natives::Vec3 at = game::ToGame(mark.at);
    out.push_back({mark.frame, {at.x, at.y, at.z}, mark.burns});
  }
  return out;
}

std::vector<SceneryWreck> ByTheGame(const std::vector<SceneryWreck>* wrecks) {
  std::vector<SceneryWreck> out;
  if (wrecks) out = *wrecks;
  for (SceneryWreck& wreck : out) {
    for (float* place : {wreck.at, wreck.mark}) {
      const natives::Vec3 at = game::ToGame(place);
      place[0] = at.x;
      place[1] = at.y;
      place[2] = at.z;
    }
  }
  return out;
}

// Whether the things around the camera have their bodies.
void LookAtBodies(uint64_t looked) {
  const natives::Vec3 eye = game::ToGame(fly::Get().position);
  static natives::Vec3 was = eye;
  const bool jumped = std::hypot(eye.x - was.x, eye.y - was.y, eye.z - was.z) > PlaceBodies::kJump;
  was = eye;
  size_t things = 0, solid = 0;
  for (const pools::Kept& one : g_kept) {
    if (!(one.state & pools::kOfTheMap) || std::hypot(one.at[0] - eye.x, one.at[1] - eye.y, one.at[2] - eye.z) > PlaceBodies::kReach) continue;
    ++things;
    solid += one.body ? 1 : 0;
  }
  const bool were = g_bodies.here();
  g_bodies.Look(static_cast<double>(looked) / 1000.0, static_cast<int>(things), static_cast<int>(solid), jumped);
  static uint64_t since = 0;
  if (were && !g_bodies.here()) since = looked;
  if (!were && g_bodies.here()) {
    log::Line("scenery: the things around the camera %s after %.1f s: %zu of %zu", solid * 2 >= things ? "have their bodies" : "are waited for no longer",
              static_cast<double>(looked - since) / 1000.0, solid, things);
  }
  g_state.near_it = things;
  g_state.solid = solid;
  g_solid.store(g_bodies.here());
  const int pct = g_bodies.here() || things == 0
                      ? 100
                      : std::clamp(static_cast<int>(std::lround(100.0 * static_cast<double>(solid) / static_cast<double>(things))), 0, 99);
  g_solid_percent.store(pct);
  g_solid_looked.store(looked);
}

// The joints of the map's things, of all or of those whose turn it is. The world's doors have joints too, and how they stand is said
// by who opens and shuts them (plugin/world_doors.h): where nobody can tell which those are, none is looked at.
void ReadJoints(bool all) {
  static std::vector<pools::Jointed> jointed;
  static std::vector<size_t> whose;
  static std::vector<SceneryJoints> joints;
  jointed.clear();
  whose.clear();
  for (size_t i = 0; i < g_things.size(); ++i) {
    const SceneryThing& thing = g_things[i];
    if (!thing.of_the_map || !thing.rests || !thing.body || !g_keeper.WantsJoints(thing.number, all)) continue;
    jointed.push_back({thing.number, g_keeper.JointsMade(thing.number)});
    whose.push_back(i);
  }
  g_state.joints = g_state.joints_old = g_state.joints_known = 0;
  if (jointed.empty()) return;
  const std::vector<world_doors::Door>* const doors = world_doors::All();
  if (!doors || !pools::Joints(jointed, &joints)) return;
  std::vector<uint32_t> places;
  for (const world_doors::Door& door : *doors) {
    if (door.now.there) places.push_back(door.object);
  }
  std::sort(places.begin(), places.end());
  uint32_t newest = 0;
  for (const SceneryJoints& one : joints) newest = one.parts > 0 ? std::max(newest, one.made) : newest;
  for (size_t i = 0; i < whose.size(); ++i) {
    SceneryThing& thing = g_things[whose[i]];
    thing.joints = joints[i];
    thing.door = std::binary_search(places.begin(), places.end(), thing.number & pools::kPlaceBits);
    if (joints[i].parts == 0) continue;
    ++g_state.joints;
    g_state.joints_old += newest - joints[i].made > 1 ? 1 : 0;
    g_state.joints_known += joints[i].read ? 0 : 1;
  }
}

double SteadySeconds() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Reads Store 4 and populates g_things + joints. Returns false on store read failure.
bool ReadThingsSnapshot(bool all_joints, size_t* broken_out) {
  g_looked = GetTickCount64();
  g_look_failed = !pools::Objects(&g_kept);
  if (g_look_failed) return false;
  g_things.clear();
  g_things.reserve(g_kept.size());
  size_t broken = 0;
  for (const pools::Kept& one : g_kept) {
    SceneryThing& thing = g_things.emplace_back();
    thing.number = one.number;
    thing.broken = (one.state & pools::kBroken) != 0;
    thing.of_the_map = (one.state & pools::kOfTheMap) != 0;
    std::memcpy(thing.at, one.at, sizeof thing.at);
    std::memcpy(thing.axes, one.axes, sizeof thing.axes);
    thing.body = one.body;
    thing.rests = (one.state & pools::kRests) != 0;
    broken += thing.broken ? 1 : 0;
  }
  ReadJoints(all_joints);
  *broken_out = broken;
  return true;
}

void FinishLookStats(std::chrono::steady_clock::time_point began, size_t broken) {
  LookAtBodies(g_looked);
  ++g_state.looks;
  g_state.things = g_things.size();
  g_state.broken = broken;
  g_state.look_ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count();
  g_state.most_look_ms = std::max(g_state.most_look_ms, g_state.look_ms);
}

// `in_turns`: the film or the recording merely goes on since the last look, and the joints of half of the things will do.
bool LookAtAll(double now, bool take, bool follows, const std::vector<SceneryMark>& marks = {}, bool ran = true, bool persons = false,
               bool in_turns = false) {
  const auto began = std::chrono::steady_clock::now();
  size_t broken = 0;
  if (!ReadThingsSnapshot(!in_turns, &broken)) return false;
  if (!take) {
    const fly::State flight = fly::Get();
    world_things::LookAll(SteadySeconds(), flight.position);
  }
  world_things::ShowAsBefore(&g_things);
  g_keeper.Look(g_things, now, take, follows, marks, ran, persons);
  FinishLookStats(began, broken);
  return true;
}

// First tick of a recording: one Store-4 snapshot feeds both the pre-take baseline and take frame 0 without scanning twice.
bool LookAtAllBeginTake(double seconds) {
  const auto began = std::chrono::steady_clock::now();
  size_t broken = 0;
  if (!ReadThingsSnapshot(true, &broken)) return false;
  world_things::ShowAsBefore(&g_things);
  g_keeper.Look(g_things, 0, false, false);
  g_keeper.TakeBegins(g_serial);
  g_keeper.Look(g_things, seconds, true, false);
  FinishLookStats(began, broken);
  return true;
}

enum class Done { kRight, kRemoved, kMoved, kLeft, kGone, kLater };

Done Left(const pools::More& more, const char* why) {
  static int said = 0;
  if (said < 24) {
    ++said;
    log::Line("scenery: a thing of the model 0x%016llX is left as it is: %s", static_cast<unsigned long long>(more.model), why);
  }
  return Done::kLeft;
}

// One thing as it was: the part of another is taken away, one of the film's own props is made anew by who keeps them, and what is
// left is repaired and stood where it was.
Done PutRight(uint32_t number, const SceneryThing* was) {
  pools::More more;
  if (!pools::Ask(number, &more)) return Done::kGone;
  if (world_things::HasNumber(number)) return Left(more, "the film moves it");
  if (more.fastened) return Left(more, "it hangs on something");
  natives::Entity object = pools::ReferenceTo(number);
  if (!object.valid()) return Done::kLater;
  if (!game::Exists(object)) return Done::kGone;
  if (props::Owns(object)) return Left(more, "it is the Director's own");
  if (thing_ways::Owns(object)) return Left(more, "a recorded prop of the film");
  if (scene_props::MakeAnew(object)) return Done::kRemoved;
  if (more.part_of != 0) {
    game::DeleteObject(&object);
    return Done::kRemoved;
  }
  if (!script_gate::Nobodys(object)) return Left(more, "it belongs to one of the game's scripts");
  Call(kFixObjectFragment, Args().E(object));
  Call(kSetObjectBurnLevel, Args().E(object).F(0.0f).B(false));
  Call(kRemoveDecalsFromObject, Args().E(object));
  physics_rest::Mended();
  if (!was) return Done::kRight;
  const float zero[3] = {};
  float at[3], turn[3];
  game::FromGame({was->at[0], was->at[1], was->at[2]}, at);
  TurnOfAxes(was->axes, turn);
  game::SetVelocity(object, zero);
  game::SetSpin(object, zero);
  game::PutOrigin(object, at, turn[2]);
  game::SetTurn(object, turn);
  return Done::kMoved;
}

Done PutRight(const SceneryKeeper::Change& change) {
  // What only fell in its joints never left its place.
  const bool went = change.was_seen && change.of_the_map && (change.broken || change.moved);
  return PutRight(change.number, went ? &change.was : nullptr);
}

void Tell(Done done, bool broken, RestoreStats* stats) {
  if (done == Done::kRemoved) ++stats->parts_removed;
  if ((done == Done::kRight || done == Done::kMoved) && broken) ++stats->broken_fixed;
  if (done == Done::kMoved) ++stats->moved_reset;
  if (done == Done::kLeft || done == Done::kLater) ++stats->left;
}

// Fires out and marks off the ground so far around the places, by the game's axes. The game asks nobody whose fire it is: never
// where the film burnt nothing, or the flames somebody lit for it go with them.
void ClearAround(const std::vector<SceneryMark>& places, float reach) {
  for (const SceneryMark& place : places) {
    const natives::Vec3 at{place.at[0], place.at[1], place.at[2]};
    Call(kStopFireInRange, Args().V(at).F(reach));
    Call(kRemoveDecalsInRange, Args().V(at).F(reach));
  }
}

// Once more where the film went back over a blast, for as long as something of it burns there.
void ClearAgain(const Film& film) {
  if (g_clearing.size() == 0) return;
  std::vector<SceneryMark> there = g_marks;
  for (const SceneryKeeper::Change& change : g_keeper.All()) {
    if (change.broken && change.by_film) there.push_back({change.at, {change.is.at[0], change.is.at[1], change.is.at[2]}, true});
  }
  ClearAround(g_clearing.Again(static_cast<double>(g_looked) / 1000.0, film.frame, there,
                               [&](const SceneryMark& place) {
                                 float at[3];
                                 game::FromGame({place.at[0], place.at[1], place.at[2]}, at);
                                 return film.wreck_goes || throws::AnyBlastAt(at, SceneryClearing::kReach);
                               }),
              SceneryClearing::kReach);
  if (g_clearing.size() == 0) log::Line("scenery: nothing burns any more where the film went back over a blast");
}

SceneryMark CameraPlace() {
  const natives::Vec3 at = game::ToGame(fly::Get().position);
  return {0, {at.x, at.y, at.z}};
}

void AddUp(const RestoreStats& stats) {
  g_state.done.broken_fixed += stats.broken_fixed;
  g_state.done.moved_reset += stats.moved_reset;
  g_state.done.parts_removed += stats.parts_removed;
  g_state.done.left += stats.left;
}

}  // namespace

void Keep(const Film& film) {
  const ULONGLONG now = GetTickCount64();
  if (g_look_failed && now - g_looked < kLookEveryMs) return;
  // Not by the time that passed: with the camera on the film goes on no more than its ticks do, however long the game stands.
  const bool followed = !g_new_flight && !g_take && g_film == film.id;
  if (g_film != film.id) {
    if (g_film != 0) g_keeper.AnotherFilm();
    g_film = film.id;
  }
  g_serial = film.serial;
  g_frame = film.frame;
  g_marks = ByTheGame(film.marks);
  const bool turns = g_pace.Turns(film.goes_on, film.frame);
  // At rest, and while a video waits for its first picture, at the slow pace: some things take seconds until they stay put.
  const bool looks = !followed || turns || now - g_looked >= (film.runs && film.goes_on ? kLookEveryMs : kLookAtRestMs);
  if (looks) {
    const bool persons = g_new_flight && !g_take;
    if (!LookAtAll(film.frame, false, followed, g_marks, g_pace.ran(), persons, followed && !turns && film.runs && film.goes_on)) return;
    if (persons) g_rewind.Persons();
    g_new_flight = g_take = false;
    g_pace.Looked();
  }
  std::vector<SceneryMark> clear = g_rewind.Step(film.id, film.frame, film.runs || film.settled, g_marks, film.goes_on);
  if (!film.runs && !film.settled) return;
  if (looks) ClearAgain(film);
  std::vector<SceneryKeeper::Change> due = g_keeper.Due(film.frame, film.serial, film.id);
  g_waits.Wrecks(ByTheGame(film.wrecks));
  g_waits.Things(&due);
  RestoreStats stats;
  if (!due.empty()) {
    const std::vector<SceneryMark> places = ByTheGame(film.places);
    size_t told = 0;
    for (const SceneryKeeper::Change& change : due) {
      if (told >= kMostAtATick) break;   // the rest in the next tick
      if (change.at == SceneryKeeper::kUnknown &&
          std::none_of(places.begin(), places.end(), [&](const SceneryMark& place) { return SceneryAway(place.at, change.is.at) < kFilmsReach; })) {
        g_keeper.NotOf(change.number, film.id, film.persons ? film.serial : 0);
        continue;
      }
      ++told;
      const Done done = PutRight(change);
      Tell(done, change.broken || change.bent, &stats);
      if (done == Done::kLater) break;   // the game has too few references left: tried again when it has more
      if (done == Done::kLeft) {
        g_keeper.Leave(change.number);
        continue;
      }
      g_keeper.PutRight(change.number);
      // What the film broke may burn, and break it again. Not of what was knocked over, nor of what others broke.
      if (change.broken && change.by_film) clear.push_back({0, {change.is.at[0], change.is.at[1], change.is.at[2]}, true});
    }
  }
  clear = g_waits.Fires(std::move(clear), film.frame, g_marks);
  if (!clear.empty()) {
    clear = SceneryClearing::Apart(clear, SceneryClearing::kApart);
    ClearAround(clear, SceneryClearing::kReach);
    g_clearing.Cleared(clear, static_cast<double>(now) / 1000.0);
    log::Line("scenery: at frame %.0f fires and marks are cleared at %zu places", film.frame, clear.size());
  }
  AddUp(stats);
  if (stats.broken_fixed || stats.moved_reset || stats.parts_removed) {
    log::Line("scenery: at frame %.0f %d broken or fallen things are whole again, %d are back where they were, %d parts are gone%s",
              film.frame, stats.broken_fixed, stats.moved_reset, stats.parts_removed, stats.left ? ", and some are left as they are" : "");
  }
}

void FlightEnded() {
  // What the film did since the last look is its own doing yet; from here on the game is the person's, and so is what burns.
  if (!g_new_flight && !g_take) LookAtAll(g_frame, false, true, g_marks, g_pace.ran());
  g_new_flight = true;
  g_pace = {};
  g_clearing = {};
  g_waits = {};
}

uint64_t PlaceLookedAt() { return g_solid_looked.load(); }
bool PlaceSeenSolid() { return g_solid.load(); }
int PlaceSolidPercent() { return PlaceIsSolid() ? 100 : g_solid_percent.load(); }

bool PlaceIsSolid(uint64_t since) {
  constexpr uint64_t kNobodyLooks = 3000;   // ms
  const uint64_t looked = g_solid_looked.load(), now = GetTickCount64();
  if (now - std::max(looked, since) > kNobodyLooks) return true;
  return looked >= since && g_solid.load();
}

void WhileRecording(double seconds) {
  const ULONGLONG now = GetTickCount64();
  const bool begins = !g_take || seconds < g_take_seconds;
  if (!begins && now - g_looked < kLookEveryMs) return;
  if (begins) {
    // Its first look belongs to nobody: what is broken by now is part of the place.
    if (!LookAtAllBeginTake(seconds)) return;
  } else if (!LookAtAll(seconds, true, true, {}, true, false, true)) {
    return;
  }
  g_take = true;
  g_take_seconds = seconds;
}

const std::vector<pools::Kept>& LastLook() { return g_kept; }
uint64_t LookedAt() { return g_look_failed ? 0 : g_looked; }

void TakeAdded(double start, double frames_a_second) {
  if (g_take) LookAtAll(g_take_seconds + 0.001 * static_cast<double>(GetTickCount64() - g_looked), true, true);
  g_keeper.TakeAdded(start, frames_a_second);
  g_rewind.TakeAdded();
}

void TakeLost() {
  if (g_take) LookAtAll(g_take_seconds + 0.001 * static_cast<double>(GetTickCount64() - g_looked), true, true);
  g_keeper.TakeLost();
}

void TakeTakenBack() { g_keeper.TakeTakenBack(); }

double NextThatWaits(int item) { return g_waits.Next(item); }

void FiresOut(const float at[3], float reach) { Call(kStopFireInRange, Args().V(game::ToGame(at)).F(reach)); }

RestoreStats RestoreAll() {
  RestoreStats stats;
  if (!LookAtAll(0, false, false)) return stats;
  std::vector<SceneryMark> clear{CameraPlace()};
  for (const SceneryKeeper::Change& change : g_keeper.All()) {
    if (change.broken) continue;   // below
    const Done done = PutRight(change);
    Tell(done, change.bent, &stats);
    g_keeper.PutRight(change.number);
  }
  const std::vector<SceneryKeeper::Change> changes = g_keeper.All();
  for (const SceneryThing& thing : g_things) {
    if (!thing.broken) continue;
    const auto change = std::find_if(changes.begin(), changes.end(), [&](const SceneryKeeper::Change& c) { return c.number == thing.number; });
    const bool stood = change != changes.end() && change->was_seen && change->of_the_map;
    const Done done = PutRight(thing.number, stood ? &change->was : nullptr);
    Tell(done, true, &stats);
    if (done == Done::kLater) break;
    if (done == Done::kLeft) continue;
    g_keeper.PutRight(thing.number);
    clear.push_back({0, {thing.at[0], thing.at[1], thing.at[2]}});
  }
  ClearAround(SceneryClearing::Apart(clear, kAskedReach / 2), kAskedReach);
  AddUp(stats);
  log::Line("scenery: asked for: %d broken things are whole again, %d are back where they were, %d parts are gone, %d are left", stats.broken_fixed,
            stats.moved_reset, stats.parts_removed, stats.left);
  return stats;
}

void LeaveNow() {
  const auto all = [] {
    RestoreStats stats;
    for (const SceneryKeeper::Change& change : g_keeper.LeftFallen()) {
      const Done done = PutRight(change);
      Tell(done, true, &stats);
      if (done == Done::kLater) break;   // the game has too few references left, and the plugin has no later
      g_keeper.PutRight(change.number);
    }
    AddUp(stats);
    if (stats.broken_fixed || stats.left) {
      log::Line("scenery: %d things the film had knocked over stand again before the plugin goes%s", stats.broken_fixed,
                stats.left ? ", and some are left as they lie" : "");
    }
  };
  std::string ignored;
  if (!script_tick::Run(all, script_tick::kLeavingWaitMs, &ignored)) script_tick::Post(all);
}

std::vector<Seen> Look(const float center[3], float radius, size_t* all) {
  std::vector<Seen> out;
  if (!pools::Objects(&g_kept)) return out;
  if (all) *all = g_kept.size();
  for (const pools::Kept& one : g_kept) {
    Seen seen;
    game::FromGame({one.at[0], one.at[1], one.at[2]}, seen.at);
    seen.away = SceneryAway(seen.at, center);
    if (!(seen.away <= radius)) continue;
    TurnOfAxes(one.axes, seen.turn);
    seen.number = one.number;
    seen.state = one.state;
    seen.shown = (one.flags & 1u) != 0;
    seen.broken = (one.state & pools::kBroken) != 0;
    seen.of_the_map = (one.state & pools::kOfTheMap) != 0;
    out.push_back(seen);
  }
  std::sort(out.begin(), out.end(), [](const Seen& a, const Seen& b) { return a.away < b.away; });
  for (Seen& seen : out) {
    pools::More more;
    if (!pools::Ask(seen.number, &more)) continue;
    seen.model = more.model;
    seen.part_of = more.part_of;
    seen.fastened = more.fastened;
  }
  return out;
}

State Get() {
  State state = g_state;
  state.changes = g_keeper.All();
  return state;
}

bool FilmTakes(uint32_t number, SceneryThing* was, bool* due) { return g_keeper.FilmTakes(number, was, due); }
void FilmHad(const SceneryThing& home) { g_keeper.FilmHad(home); }

}  // namespace gta6d::scenery
