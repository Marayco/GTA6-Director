#include "plugin/world_things.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/physics_rest.h"
#include "plugin/pools.h"
#include "plugin/props.h"
#include "plugin/scene_props.h"
#include "plugin/scenery.h"
#include "plugin/script_gate.h"
#include "plugin/thing_ways.h"
#include "plugin/world_doors.h"

namespace gta6d::world_things {
namespace {

constexpr double kLookAllEvery = 0.25;   // 4 Hz full-pool refresh

double SteadySeconds() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Script-thread playback & table state.
ThingTable g_table;
FilmThings g_film;
HeldWorldThings g_held;
std::unordered_map<uint32_t, natives::Entity> g_refs;
std::unordered_map<uint32_t, uint64_t> g_id_by_number;
struct JointCache {
  uint32_t made = 0;
  bool jointed = false;
};
std::unordered_map<uint32_t, JointCache> g_joint_cache;
std::atomic<bool> g_back_step_on{false};
std::atomic<bool> g_hides_gone{true};   // not seen in the running game yet
int g_hide_notes = 0;
constexpr int kMostHideNotes = 60;

void SayHidden(uint32_t number, bool hides) {
  if (g_hide_notes++ >= kMostHideNotes) return;
  const auto id = g_id_by_number.find(number);
  log::Line("world_things: the film %s 0x%016llX of the map", hides ? "hides" : "shows again",
            static_cast<unsigned long long>(id == g_id_by_number.end() ? 0 : id->second));
}

// Cross-thread snapshot of held persistent map ids and LeftThing records.
std::mutex g_state_mutex;
std::unordered_set<uint64_t> g_held_ids;
std::vector<LeftThing> g_left_cache;

// Recording state (shared between BeginRecording/EndRecording on UI/cmd thread and TickRecording on script thread).
std::mutex g_rec_mutex;
WorldThingLog g_log;
bool g_recording = false;
bool g_rec_needs_flush = false;
double g_last_rec_all = -1.0;

std::vector<uint32_t> DoorPlacesNow() {
  std::vector<uint32_t> places;
  const std::vector<world_doors::Door>* const doors = world_doors::All();
  if (!doors) return places;
  places.reserve(doors->size());
  for (const world_doors::Door& door : *doors) {
    if (door.now.there) places.push_back(door.object);
  }
  std::sort(places.begin(), places.end());
  return places;
}

void FillLooks(const std::vector<pools::ThingSample>& samples, bool detail, std::vector<WorldThingLook>* out) {
  out->clear();
  out->reserve(samples.size());
  static std::vector<uint32_t> door_places;
  static std::vector<SceneryJoints> joints;
  static std::vector<size_t> joint_idx;
  static std::vector<pools::Jointed> query;
  door_places.clear();
  joints.clear();
  joint_idx.clear();
  query.clear();
  if (detail) {
    door_places = DoorPlacesNow();
    for (size_t i = 0; i < samples.size(); ++i) {
      const pools::ThingSample& s = samples[i];
      if (!s.of_the_map || !s.body || !(s.state & pools::kRests)) continue;
      const auto cached = g_joint_cache.find(s.number);
      const uint32_t known = cached != g_joint_cache.end() ? cached->second.made : 0u;
      query.push_back({s.number, known});
      joint_idx.push_back(i);
    }
    if (!query.empty() && !pools::Joints(query, &joints)) joints.clear();
  }

  size_t next_joint = 0;
  for (size_t i = 0; i < samples.size(); ++i) {
    const pools::ThingSample& s = samples[i];
    WorldThingLook look;
    look.number = s.number;
    look.id = s.id;
    look.model = s.model;
    float dir_at[3] = {};
    game::FromGame(natives::Vec3{s.at[0], s.at[1], s.at[2]}, dir_at);
    look.pose = PoseOfAxes(dir_at, s.axes);
    look.of_the_map = s.of_the_map;
    look.broken = s.broken;
    look.shown = s.shown;
    look.body = s.body;
    look.fixed = s.fixed;
    look.solid = s.solid;
    if (detail) {
      look.part = s.part || s.part_of != 0;
      look.fastened = s.fastened;
      const uint32_t place = s.number & pools::kPlaceBits;
      bool is_jointed = std::binary_search(door_places.begin(), door_places.end(), place);
      if (next_joint < joint_idx.size() && joint_idx[next_joint] == i) {
        if (next_joint < joints.size()) {
          const SceneryJoints& j = joints[next_joint];
          const uint32_t asked_known = query[next_joint].known;
          if (j.read) {
            const bool has_joints = j.parts > 0;
            if (has_joints) is_jointed = true;
            if (g_joint_cache.size() >= 4096) g_joint_cache.clear();
            g_joint_cache[s.number] = {j.made, has_joints};
          } else if (asked_known != 0 && j.made == asked_known && j.parts > 0) {
            const auto cached = g_joint_cache.find(s.number);
            if (cached != g_joint_cache.end() && cached->second.jointed) is_jointed = true;
          } else if (j.made != 0) {
            if (g_joint_cache.size() >= 4096) g_joint_cache.clear();
            g_joint_cache[s.number] = {j.made, false};
          }
        }
        ++next_joint;
      }
      look.jointed = is_jointed;
      const bool has_ref = s.entity.valid();
      look.ours = has_ref && (props::Owns(s.entity) || scene_props::ItemOf(s.entity) != 0 || thing_ways::Owns(s.entity));
      look.somebodys = s.mission;
      if (!look.ours && !look.somebodys && has_ref && g_refs.count(s.number) == 0 && game::Exists(s.entity)) {
        look.somebodys = !script_gate::Nobodys(s.entity);
      }
    }
    out->push_back(look);
  }
}

void SyncStateSnapshot() {
  for (auto it = g_refs.begin(); it != g_refs.end();) {
    if (!g_held.Holds(it->first)) it = g_refs.erase(it);
    else ++it;
  }
  for (auto it = g_id_by_number.begin(); it != g_id_by_number.end();) {
    if (!g_held.Holds(it->first)) it = g_id_by_number.erase(it);
    else ++it;
  }
  std::vector<LeftThing> left = g_held.Leave();
  std::unordered_set<uint64_t> ids;
  ids.reserve(g_id_by_number.size() + left.size());
  for (const auto& [num, id] : g_id_by_number) {
    if (id != 0) ids.insert(id);
  }
  for (const LeftThing& one : left) {
    if (one.id != 0) ids.insert(one.id);
  }
  std::lock_guard<std::mutex> lock(g_state_mutex);
  g_held_ids = std::move(ids);
  g_left_cache = std::move(left);
}

natives::Entity RefForStep(uint32_t number) {
  const auto it = g_refs.find(number);
  if (it != g_refs.end() && it->second.valid() && game::Exists(it->second)) return it->second;
  natives::Entity ent;
  if (!pools::ReferenceOfNumber(number, true, &ent) || !ent.valid() || !game::Exists(ent)) return {};
  g_refs[number] = ent;
  return ent;
}

void ApplySteps(const std::vector<ThingStep>& steps) {
  for (const ThingStep& step : steps) {
    const natives::Entity ent = RefForStep(step.number);
    if (!ent.valid()) continue;
    switch (step.what) {
      case ThingStep::What::NotSolid:
        game::Collides(ent, false);
        break;
      case ThingStep::What::Freeze:
        game::Freeze(ent, true);
        break;
      case ThingStep::What::Put: {
        float turn[3] = {};
        NativeTurnOf(step.pose.turn, turn);
        game::PutOrigin(ent, step.pose.at, turn[2]);
        game::SetTurn(ent, turn);
        physics_rest::Put();
        break;
      }
      case ThingStep::What::Solid:
        game::Collides(ent, true);
        break;
      case ThingStep::What::Unfreeze:
        game::Freeze(ent, false);
        break;
      case ThingStep::What::Stop: {
        constexpr float zero[3] = {};
        game::SetVelocity(ent, zero);
        game::SetSpin(ent, zero);
        break;
      }
      case ThingStep::What::Hide:
        game::Show(ent, false);
        SayHidden(step.number, true);
        break;
      case ThingStep::What::Show:
        game::Show(ent, true);
        SayHidden(step.number, false);
        break;
    }
  }
}

ThingsTick MakeTick(double seconds, double moment, const float camera[3], bool runs, bool world_runs, bool at_once) {
  ThingsTick tick;
  tick.seconds = seconds;
  tick.frame = moment;
  tick.runs = runs;
  tick.world_runs = world_runs;
  tick.at_once = at_once;
  if (camera) std::memcpy(tick.camera, camera, sizeof tick.camera);
  const pools::References refs = pools::Count();
  tick.references = refs.room > refs.used ? static_cast<int>(refs.room - refs.used) : 0;

  // Player character (or vehicle they occupy) so GiveBack does not drop an object onto them.
  const natives::Entity player = game::Player();
  if (player.valid() && game::Exists(player)) {
    const natives::Entity car = game::VehicleOf(player);
    float at[3] = {};
    if (car.valid() && game::Exists(car) && game::Origin(car, at)) {
      tick.people.push_back({{at[0], at[1], at[2]}, 3.0f});
    } else if (game::Where(player, at, nullptr)) {
      tick.people.push_back({{at[0], at[1], at[2]}, 1.0f});
    }
  }

  tick.may = [](uint32_t number) -> bool {
    natives::Entity ent;
    if (!pools::ReferenceOfNumber(number, true, &ent) || !ent.valid() || !game::Exists(ent)) return false;
    if (props::Owns(ent) || scene_props::ItemOf(ent) != 0 || thing_ways::Owns(ent)) return false;
    if (!script_gate::Nobodys(ent)) return false;
    g_refs[number] = ent;
    return true;
  };
  tick.home = [](uint32_t number, ThingPose* home, bool* due) -> bool {
    SceneryThing was;
    if (!scenery::FilmTakes(number, &was, due)) return false;
    float dir_at[3] = {};
    game::FromGame(natives::Vec3{was.at[0], was.at[1], was.at[2]}, dir_at);
    *home = PoseOfAxes(dir_at, was.axes);
    return true;
  };
  tick.had = [](uint32_t number, const ThingPose& home) {
    SceneryThing back;
    back.number = number;
    const natives::Vec3 game_at = game::ToGame(home.at);
    back.at[0] = game_at.x;
    back.at[1] = game_at.y;
    back.at[2] = game_at.z;
    AxesOfTurn(home.turn, back.axes);
    scenery::FilmHad(back);
  };
  return tick;
}

void FlushHeldAtOnce(double seconds) {
  const std::vector<ThingWanted> none;
  constexpr float origin[3] = {};
  for (int pass = 0; pass < HeldWorldThings::kUnfrozenLast + 2 && !g_held.idle(); ++pass) {
    const std::vector<uint32_t> numbers = g_held.ToRead(none, g_table, origin);
    std::vector<pools::ThingSample> samples;
    std::vector<WorldThingLook> looks;
    const bool read_ok = numbers.empty() || pools::ObjectsByNumber(numbers, &samples);
    ThingsTick tick = MakeTick(seconds, 0.0, origin, false, true, true);
    if (!read_ok) {
      ApplySteps(g_held.GiveBackUnseen(tick));
      SyncStateSnapshot();
      continue;
    }
    FillLooks(samples, true, &looks);
    for (const WorldThingLook& look : looks) {
      if (look.id != 0) g_id_by_number[look.number] = look.id;
    }
    ApplySteps(g_held.Step(none, looks, tick));
    SyncStateSnapshot();
  }
}

}  // namespace

void LookAll(double seconds, const float at[3]) {
  (void)at;
  if (!pools::MapIds()) return;
  static std::vector<pools::ThingSample> samples;
  static std::vector<WorldThingLook> looks;
  if (!pools::ObjectsAround(nullptr, 0.0f, &samples, false)) return;
  FillLooks(samples, false, &looks);
  g_table.Look(seconds, looks);
}

void BeginRecording() {
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  g_log.Clear();
  g_recording = true;
  g_rec_needs_flush = true;
  g_last_rec_all = -1.0;
}

void TickRecording(double seconds, const std::vector<ThingPasser>& passers) {
  bool active = false;
  bool needs_flush = false;
  bool do_all = false;
  {
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    active = g_recording;
    needs_flush = g_rec_needs_flush;
    if (active && (g_last_rec_all < 0.0 || seconds - g_last_rec_all >= kLookAllEvery)) {
      do_all = true;
      g_last_rec_all = seconds;
    }
    g_rec_needs_flush = false;
  }
  if (!active || !pools::MapIds()) return;

  if (needs_flush) {
    g_joint_cache.clear();
    if (!g_held.idle()) {
      FlushHeldAtOnce(SteadySeconds());
      g_back_step_on.store(false, std::memory_order_release);
    }
  }

  if (do_all) {
    static std::vector<pools::ThingSample> all_samples;
    static std::vector<WorldThingLook> all_looks;
    if (pools::ObjectsAround(nullptr, 0.0f, &all_samples, false)) {
      FillLooks(all_samples, false, &all_looks);
      g_table.Look(SteadySeconds(), all_looks);
      std::lock_guard<std::mutex> lock(g_rec_mutex);
      if (g_recording) g_log.LookOver(seconds, all_looks, passers);
    }
  }

  std::vector<uint32_t> numbers;
  {
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    if (!g_recording) return;
    numbers = g_log.ToRead();
  }
  if (numbers.empty()) return;

  static std::vector<pools::ThingSample> detail_samples;
  static std::vector<WorldThingLook> detail_looks;
  if (!pools::ObjectsByNumber(numbers, &detail_samples)) return;
  FillLooks(detail_samples, true, &detail_looks);

  std::lock_guard<std::mutex> lock(g_rec_mutex);
  if (g_recording) g_log.Look(seconds, detail_looks, passers);
}

std::vector<RecordedThing> SnapshotRecording() {
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  if (!g_recording) return {};
  return g_log.Kept(&g_table);
}

std::vector<RecordedThing> EndRecording(double seconds) {
  std::vector<RecordedThing> kept;
  WorldThingLog::LeftOut left_out;
  {
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    g_recording = false;
    g_rec_needs_flush = false;
    kept = g_log.Kept(&g_table);
    left_out = g_log.left_out();
    g_log.Clear();
  }
  if (const std::string note = LeftOutText(left_out); !note.empty()) {
    log::Line("world_things: %s", note.c_str());
  }
  if (!kept.empty()) {
    size_t moved = 0, gone = 0;
    for (const RecordedThing& one : kept) {
      moved += one.stood ? 0 : 1;
      const auto at = std::find_if(one.samples.begin(), one.samples.end(), [](const RecordedThing::Sample& sample) { return sample.gone; });
      if (at == one.samples.end()) continue;
      constexpr size_t kMostGoneNotes = 40;
      if (gone++ < kMostGoneNotes) {
        log::Line("world_things: 0x%016llX, model 0x%016llX, at (%.2f, %.2f, %.2f) was hidden or taken away%s%s", static_cast<unsigned long long>(one.id),
                  static_cast<unsigned long long>(one.model), at->pose.at[0], at->pose.at[1], at->pose.at[2],
                  one.stood ? " all along" : (" " + std::to_string(static_cast<int>(seconds - at->seconds)) + " s before the end").c_str(),
                  !one.stood && !one.samples.back().gone ? ", and was there again" : "");
      }
    }
    log::Line("world_things: recorded %zu map objects (%zu moved or went, %zu stood near a lead, %zu of all were hidden or taken away)", kept.size(), moved,
              kept.size() - moved, gone);
  }
  return kept;
}

void Keep(const Shot& shot, const FilmThings::State& state, double moment, int fps, const float camera[3],
          bool runs, bool world_runs) {
  g_back_step_on.store(false, std::memory_order_release);
  if (shot.things.empty() && g_held.idle() && g_left_cache.empty()) return;
  const double seconds = SteadySeconds();
  std::vector<ThingWanted> wanted;
  if (!shot.things.empty()) wanted = g_film.At(shot, state, moment, std::max(1, fps));
  if (!HidesGone()) {
    for (ThingWanted& one : wanted) one.led = one.led && !std::exchange(one.gone, false);
  }

  if (wanted.empty() && g_held.idle()) {
    if (g_held.WantsLook(g_table, seconds)) LookAll(seconds, camera);
    return;
  }

  if (g_table.looked() < 0.0 || g_held.WantsLook(g_table, seconds) || seconds - g_table.looked() >= kLookAllEvery) {
    LookAll(seconds, camera);
  }

  const float cam[3] = {camera ? camera[0] : 0.0f, camera ? camera[1] : 0.0f, camera ? camera[2] : 0.0f};
  const std::vector<uint32_t> numbers = g_held.ToRead(wanted, g_table, cam);
  static std::vector<pools::ThingSample> samples;
  static std::vector<WorldThingLook> looks;
  const bool read_ok = numbers.empty() || pools::ObjectsByNumber(numbers, &samples);
  ThingsTick tick = MakeTick(seconds, moment, cam, runs, world_runs, false);
  if (!read_ok) {
    tick.unread = true;
    if (!pools::MapIds()) {
      ApplySteps(g_held.GiveBackUnseen(tick));
      SyncStateSnapshot();
    }
    return;
  }
  FillLooks(samples, true, &looks);
  for (const WorldThingLook& look : looks) {
    if (look.id != 0) g_id_by_number[look.number] = look.id;
  }
  ApplySteps(g_held.Step(wanted, looks, tick));
  SyncStateSnapshot();
}

void Keep(const Shot& shot, double moment, int fps, const float camera[3]) {
  static uint64_t revision = 0;
  FilmThings::State state;
  state.serial = 1;
  state.revision = ++revision;
  state.shot = shot.id;
  Keep(shot, state, moment, fps, camera, true, true);
}

void GiveBack() {
  if (g_held.idle()) {
    g_back_step_on.store(!g_left_cache.empty(), std::memory_order_release);
    SyncStateSnapshot();
    return;
  }
  const double seconds = SteadySeconds();
  const std::vector<ThingWanted> none;
  constexpr float origin[3] = {};
  const std::vector<uint32_t> numbers = g_held.ToRead(none, g_table, origin);
  static std::vector<pools::ThingSample> samples;
  static std::vector<WorldThingLook> looks;
  const bool read_ok = numbers.empty() || pools::ObjectsByNumber(numbers, &samples);
  ThingsTick tick = MakeTick(seconds, 0.0, origin, false, true, true);
  if (!read_ok) {
    ApplySteps(g_held.GiveBackUnseen(tick));
  } else {
    FillLooks(samples, true, &looks);
    ApplySteps(g_held.Step(none, looks, tick));
  }
  SyncStateSnapshot();
  g_back_step_on.store(!g_held.idle() || !g_left_cache.empty(), std::memory_order_release);
}

void StepBack(float) {
  if (!g_back_step_on.load(std::memory_order_acquire)) return;
  {
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    if (g_recording) {
      g_back_step_on.store(false, std::memory_order_release);
      return;
    }
  }
  const double seconds = SteadySeconds();
  if (g_held.WantsLook(g_table, seconds)) LookAll(seconds, nullptr);
  if (g_held.idle()) {
    if (g_left_cache.empty()) g_back_step_on.store(false, std::memory_order_release);
    return;
  }
  const std::vector<ThingWanted> none;
  constexpr float origin[3] = {};
  const std::vector<uint32_t> numbers = g_held.ToRead(none, g_table, origin);
  static std::vector<pools::ThingSample> samples;
  static std::vector<WorldThingLook> looks;
  const bool read_ok = numbers.empty() || pools::ObjectsByNumber(numbers, &samples);
  ThingsTick tick = MakeTick(seconds, 0.0, origin, false, true, true);
  if (!read_ok) {
    ApplySteps(g_held.GiveBackUnseen(tick));
  } else {
    FillLooks(samples, true, &looks);
    for (const WorldThingLook& look : looks) {
      if (look.id != 0) g_id_by_number[look.number] = look.id;
    }
    ApplySteps(g_held.Step(none, looks, tick));
  }
  SyncStateSnapshot();
  if (g_held.idle() && g_left_cache.empty()) g_back_step_on.store(false, std::memory_order_release);
}

void HideGone(bool on) { g_hides_gone.store(on, std::memory_order_relaxed); }

bool HidesGone() { return g_hides_gone.load(std::memory_order_relaxed); }

bool Holds(uint64_t id) {
  if (id == 0) return false;
  std::lock_guard<std::mutex> lock(g_state_mutex);
  return g_held_ids.count(id) != 0;
}

bool HoldsNumber(uint32_t number) { return g_held.Holds(number); }

bool HasNumber(uint32_t number) { return g_held.Has(number); }

void ShowAsBefore(std::vector<SceneryThing>* things) {
  if (!things || g_held.idle()) return;
  g_held.ShowAsBefore(things, [](const float at[3], float game_at[3]) {
    const natives::Vec3 v = game::ToGame(at);
    game_at[0] = v.x;
    game_at[1] = v.y;
    game_at[2] = v.z;
  });
}

std::vector<LeftThing> Leave() {
  std::lock_guard<std::mutex> lock(g_state_mutex);
  return g_left_cache;
}

void TakeOver(const std::vector<LeftThing>& left) {
  if (left.empty()) return;
  g_held.TakeOver(left);
  SyncStateSnapshot();
  GiveBack();
}

}  // namespace gta6d::world_things
