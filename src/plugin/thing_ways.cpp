#include "plugin/thing_ways.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <kinhook/core/memory.hpp>

#include "core/world_things.h"
#include "plugin/body_capture.h"
#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/pools.h"
#include "plugin/props.h"
#include "plugin/scene_props.h"
#include "plugin/spawn.h"

namespace gta6d::thing_ways {
namespace {

// Recording limits and cadence.
constexpr double kScanEvery = 0.05;             // 20 Hz
constexpr float kMissionPropRadius = 65.0f;     // metres around player/camera
constexpr size_t kMaxWaysPerTake = 64;          // tracks kept per take
constexpr size_t kMaxRawKeysPerTrack = 12000;   // safety cap before ThinThingWay

// Playback spawn throttling (never hang exports on missing models).
constexpr size_t kMaxPendingAsks = 3;
constexpr int kMaxFailedPerModel = 3;

// Verified native hash on build 1.0.2.1: SET_ENTITY_AS_MISSION_ENTITY (entity, script_host, grab_from_other).
constexpr uint64_t kSetEntityAsMissionEntity = 0xF7D1A79123E63D77ull;

// Verified ElevatorManager globals and code signature on Xbox Series 1.0.2.1.
constexpr uint32_t kElevatorTickRva = 0x2C0F1C0u;
constexpr uint8_t kElevatorTickSig[16] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x48};
constexpr uint32_t kElevatorCapRva = 0x9EDDD18u;
constexpr uint32_t kElevatorTableRva = 0x9EDDD20u;
constexpr uint32_t kElevatorConfigOff = 0x40u;
constexpr uint32_t kElevatorCabHandleOff = 0x90u;
constexpr uint32_t kMaxElevatorCap = 4096u;
constexpr uint32_t kInvalidObjectIndex = 0x1FFFFu;

bool ElevatorCodeFits() {
  static const bool fits = [] {
    const uintptr_t base = game_image::Get().base;
    if (!base) return false;
    uint8_t bytes[sizeof kElevatorTickSig] = {};
    const bool same = kinhook::memory::ReadSafe(base + kElevatorTickRva, bytes, sizeof bytes) &&
                      std::memcmp(bytes, kElevatorTickSig, sizeof bytes) == 0;
    if (!same) log::Line("thing_ways: ElevatorManager signature mismatch; elevator cab recording disabled");
    return same;
  }();
  return fits;
}

struct ElevatorCabRef {
  uint32_t cab_handle = 0;
  uint32_t elev_id = 0;
};

struct ElevatorSlot {
  uint64_t key = 0;
  uintptr_t elev = 0;
};

// Reads active ElevatorManager cab Store-4 object handles using ReadSafe exclusively.
void ReadElevatorCabs(std::vector<ElevatorCabRef>* out) {
  out->clear();
  if (!ElevatorCodeFits()) return;
  const uintptr_t base = game_image::Get().base;
  if (!base) return;
  uint32_t cap = 0;
  uintptr_t table = 0;
  if (!kinhook::memory::ReadSafe(base + kElevatorCapRva, &cap, sizeof cap) ||
      !kinhook::memory::ReadSafe(base + kElevatorTableRva, &table, sizeof table)) {
    return;
  }
  if (cap == 0 || cap > kMaxElevatorCap || (cap & (cap - 1u)) != 0 || table < 0x10000u) return;

  // Bulk-read the entire slot table in one ReadSafe call instead of up to 4,096 per-slot syscalls @ 20 Hz.
  static std::vector<ElevatorSlot> slots;
  slots.resize(cap);
  if (!kinhook::memory::ReadSafe(table, slots.data(), static_cast<size_t>(cap) * sizeof(ElevatorSlot))) return;

  for (const ElevatorSlot& slot : slots) {
    if (slot.key == 0 || slot.elev < 0x10000u) continue;
    uint32_t cab_handle = 0;
    if (!kinhook::memory::ReadSafe(slot.elev + kElevatorCabHandleOff, &cab_handle, sizeof cab_handle)) continue;
    if (cab_handle == 0 || (cab_handle & kInvalidObjectIndex) == kInvalidObjectIndex) continue;
    if (((cab_handle >> 17) & 0x1Fu) != static_cast<uint32_t>(pools::Kind::Objects)) continue;
    uint32_t elev_id = 0;
    uintptr_t config = 0;
    if (kinhook::memory::ReadSafe(slot.elev + kElevatorConfigOff, &config, sizeof config) && config >= 0x10000u) {
      kinhook::memory::ReadSafe(config, &elev_id, sizeof elev_id);
    }
    if (elev_id == 0) elev_id = static_cast<uint32_t>(slot.key & 0xFFFFFFFFu);
    out->push_back({cab_handle, elev_id});
  }
}

// --- Recorder state ---

struct ActiveTrack {
  uint32_t number = 0;
  uint64_t model = 0;
  uint32_t kind = kThingWayMissionProp;
  uint32_t tag = 0;
  double first_seen = 0;
  double last_seen = 0;
  bool last_shown = false;
  bool ever_shown = false;
  bool moved = false;
  ThingPose first_pose;
  std::vector<ThingWayKey> keys;
};

std::mutex g_rec_mutex;
bool g_recording = false;
bool g_has_start = false;
double g_start_seconds = 0;
double g_last_scan = -1.0;
std::unordered_map<uint32_t, ActiveTrack> g_tracks;

bool PoseFinite(const ThingPose& pose) {
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(pose.at[i]) || std::fabs(pose.at[i]) >= 1e6f) return false;
  }
  double q2 = 0.0;
  for (int i = 0; i < 4; ++i) {
    if (!std::isfinite(pose.turn[i])) return false;
    q2 += static_cast<double>(pose.turn[i]) * static_cast<double>(pose.turn[i]);
  }
  return q2 > 0.5 && q2 < 1.5;
}

void RecordSampleLocked(const pools::ThingSample& sample, uint32_t kind, uint32_t tag, double seconds,
                        std::unordered_set<uint32_t>* seen_this_scan) {
  if (sample.model == 0) return;
  float dir_at[3] = {};
  game::FromGame(natives::Vec3{sample.at[0], sample.at[1], sample.at[2]}, dir_at);
  const ThingPose pose = PoseOfAxes(dir_at, sample.axes);
  if (!PoseFinite(pose)) return;

  seen_this_scan->insert(sample.number);
  auto [it, created] = g_tracks.try_emplace(sample.number, ActiveTrack{});
  ActiveTrack& track = it->second;
  if (created) {
    track.number = sample.number;
    track.model = sample.model;
    track.kind = kind;
    track.tag = tag;
    track.first_seen = seconds;
    track.first_pose = pose;
  } else if (kind == kThingWayElevatorCab) {
    // Always classify elevator cabs as ElevatorCab even if also spotted in ObjectsAround.
    track.kind = kThingWayElevatorCab;
    if (tag != 0) track.tag = tag;
  }

  track.last_seen = seconds;
  if (sample.shown) track.ever_shown = true;
  if (!track.moved && (ThingsApart(track.first_pose, pose) > 0.02f || ThingsTurned(track.first_pose, pose) > 2.0f)) {
    track.moved = true;
  }
  if (track.keys.size() >= kMaxRawKeysPerTrack) {
    track.last_shown = sample.shown;
    return;
  }
  const float t = static_cast<float>(std::max(0.0, seconds - g_start_seconds));
  if (!track.keys.empty() && t < track.keys.back().t) return;
  ThingWayKey key;
  key.t = t;
  std::memcpy(key.at, pose.at, sizeof key.at);
  std::memcpy(key.turn, pose.turn, sizeof key.turn);
  key.shown = sample.shown;
  if (!track.keys.empty() && t == track.keys.back().t) {
    track.keys.back() = key;
  } else {
    track.keys.push_back(key);
  }
  track.last_shown = sample.shown;
}

// --- Player state (script thread only) ---

struct WaySlotKey {
  int shot_id = 0;
  size_t index = 0;
  uint64_t model = 0;
  uint32_t kind = 0;
  uint32_t tag = 0;
  int frame = 0;

  bool operator==(const WaySlotKey& o) const {
    return shot_id == o.shot_id && index == o.index && model == o.model && kind == o.kind && tag == o.tag && frame == o.frame;
  }
};

struct ActiveProxy {
  WaySlotKey key;
  natives::Entity entity;
  uint32_t ticket = 0;
  bool shown = false;
  bool frozen = false;
  bool collides_off = false;
  bool has_pose = false;
  float last_at[3] = {};
  float last_turn[4] = {};
  bool touched_this_tick = false;
};

std::vector<ActiveProxy> g_proxies;
std::vector<uint32_t> g_orphan_tickets;
std::unordered_map<uint64_t, int> g_failed_models;

void DeleteProxy(ActiveProxy* proxy) {
  if (proxy->entity.valid()) {
    if (game::Exists(proxy->entity)) game::DeleteObject(&proxy->entity);
    proxy->entity = natives::Entity{};
  }
  if (proxy->ticket != 0) {
    const spawn::Ticket t = spawn::Look(proxy->ticket, false);
    if (t.stage == spawn::Stage::kDone) {
      spawn::Ticket taken = spawn::Look(proxy->ticket, true);
      if (taken.entity.valid() && game::Exists(taken.entity)) game::DeleteObject(&taken.entity);
    } else if (t.stage == spawn::Stage::kFailed || t.stage == spawn::Stage::kNone) {
      spawn::Look(proxy->ticket, true);
    } else {
      g_orphan_tickets.push_back(proxy->ticket);
    }
    proxy->ticket = 0;
  }
  proxy->shown = false;
  proxy->frozen = false;
  proxy->collides_off = false;
  proxy->has_pose = false;
}

void DrainOrphans() {
  for (size_t i = 0; i < g_orphan_tickets.size();) {
    const uint32_t ticket = g_orphan_tickets[i];
    const spawn::Ticket t = spawn::Look(ticket, false);
    if (t.stage == spawn::Stage::kRunning) {
      ++i;
      continue;
    }
    spawn::Ticket taken = spawn::Look(ticket, true);
    if (taken.stage == spawn::Stage::kDone && taken.entity.valid() && game::Exists(taken.entity)) {
      game::DeleteObject(&taken.entity);
    }
    g_orphan_tickets.erase(g_orphan_tickets.begin() + static_cast<std::ptrdiff_t>(i));
  }
}

bool FirstShownPose(const ThingWay& way, float out_at[3]) {
  for (const ThingWayKey& key : way.keys) {
    if (key.shown) {
      std::memcpy(out_at, key.at, sizeof(float) * 3);
      return true;
    }
  }
  if (!way.keys.empty()) {
    std::memcpy(out_at, way.keys.front().at, sizeof(float) * 3);
    return true;
  }
  return false;
}

}  // namespace

void BeginRecording() {
  std::lock_guard<std::mutex> lock(g_rec_mutex);
  g_tracks.clear();
  g_recording = true;
  g_has_start = false;
  g_start_seconds = 0.0;
  g_last_scan = -1.0;
}

void TickRecording(double seconds, const float at[3]) {
  {
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    if (!g_recording) return;
    if (!g_has_start) {
      g_start_seconds = seconds;
      g_has_start = true;
    }
    if (g_last_scan >= 0.0 && seconds - g_last_scan < kScanEvery) return;
    g_last_scan = seconds;
  }

  // 1. Scan nearby loose mission/script props.
  static std::vector<pools::ThingSample> nearby;
  nearby.clear();
  if (at) pools::ObjectsAround(at, kMissionPropRadius, &nearby, true);

  // 2. Read active ElevatorManager cabs and resolve their Store 4 objects.
  static std::vector<ElevatorCabRef> elev_refs;
  ReadElevatorCabs(&elev_refs);
  static std::vector<uint32_t> elev_handles;
  static std::vector<pools::ThingSample> elev_cabs;
  elev_handles.clear();
  elev_cabs.clear();
  std::unordered_map<uint32_t, uint32_t> elev_id_by_handle;
  if (!elev_refs.empty()) {
    elev_handles.reserve(elev_refs.size());
    for (const ElevatorCabRef& ref : elev_refs) {
      elev_handles.push_back(ref.cab_handle);
      elev_id_by_handle[ref.cab_handle] = ref.elev_id;
    }
    pools::ObjectsByNumber(elev_handles, &elev_cabs);
  }

  // Filter loose mission props on script thread (checks props::Owns / scene_props / thing_ways::Owns).
  std::vector<pools::ThingSample> mission_props;
  mission_props.reserve(nearby.size());
  for (const pools::ThingSample& o : nearby) {
    if (o.of_the_map || o.id != 0 || !o.mission || o.is_weapon || o.fastened || o.model == 0) continue;
    if (o.entity.valid() && (props::Owns(o.entity) || scene_props::ItemOf(o.entity) != 0 || Owns(o.entity))) continue;
    mission_props.push_back(o);
  }

  std::vector<std::pair<pools::ThingSample, uint32_t>> cabs_filtered;
  cabs_filtered.reserve(elev_cabs.size());
  for (const pools::ThingSample& c : elev_cabs) {
    if (c.model == 0) continue;
    if (c.entity.valid() && (props::Owns(c.entity) || scene_props::ItemOf(c.entity) != 0 || Owns(c.entity))) continue;
    const auto id_it = elev_id_by_handle.find(c.number);
    cabs_filtered.emplace_back(c, id_it != elev_id_by_handle.end() ? id_it->second : 0u);
  }

  std::lock_guard<std::mutex> lock(g_rec_mutex);
  if (!g_recording) return;
  std::unordered_set<uint32_t> seen_this_scan;
  for (const pools::ThingSample& o : mission_props) {
    RecordSampleLocked(o, kThingWayMissionProp, 0, seconds, &seen_this_scan);
    if (o.entity.valid() && o.model != 0) {
      float dir_at[3] = {};
      game::FromGame(natives::Vec3{o.at[0], o.at[1], o.at[2]}, dir_at);
      body_capture::FollowProp(o.entity, o.model, dir_at);
    }
  }
  for (const auto& [c, elev_id] : cabs_filtered) {
    RecordSampleLocked(c, kThingWayElevatorCab, elev_id, seconds, &seen_this_scan);
  }

  // Mark visibility gap for any tracked object that disappeared in this scan.
  const float t = static_cast<float>(std::max(0.0, seconds - g_start_seconds));
  for (auto& [number, track] : g_tracks) {
    if (seen_this_scan.count(number) != 0 || !track.last_shown || track.keys.empty()) continue;
    if (track.keys.size() < kMaxRawKeysPerTrack && t >= track.keys.back().t) {
      ThingWayKey hide = track.keys.back();
      hide.t = t;
      hide.shown = false;
      if (t == track.keys.back().t) track.keys.back().shown = false;
      else track.keys.push_back(hide);
    }
    track.last_shown = false;
  }
}

std::vector<ThingWay> EndRecording(double seconds, int fps) {
  (void)fps;
  std::unordered_map<uint32_t, ActiveTrack> tracks;
  {
    std::lock_guard<std::mutex> lock(g_rec_mutex);
    g_recording = false;
    g_has_start = false;
    g_last_scan = -1.0;
    tracks.swap(g_tracks);
  }

  struct Candidate {
    ThingWay way;
    bool moved = false;
    size_t raw_keys = 0;
  };
  std::vector<Candidate> candidates;
  candidates.reserve(tracks.size());
  for (const auto& [number, track] : tracks) {
    (void)number;
    if (!track.ever_shown || track.model == 0 || track.keys.empty()) continue;
    std::vector<ThingWayKey> thinned = ThinThingWay(track.keys);
    if (thinned.empty()) continue;
    ThingWay way;
    way.frame = 0;
    way.model = track.model;
    way.kind = track.kind;
    way.tag = track.tag;
    way.stays = track.last_shown && (seconds - track.last_seen <= 0.5);
    way.keys = std::move(thinned);
    candidates.push_back({std::move(way), track.moved, track.keys.size()});
  }

  // Prioritize elevator cabs, then moving props, then props with more samples; cap at 64 tracks per take.
  if (candidates.size() > kMaxWaysPerTake) {
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
      const bool a_cab = a.way.kind == kThingWayElevatorCab;
      const bool b_cab = b.way.kind == kThingWayElevatorCab;
      if (a_cab != b_cab) return a_cab;
      if (a.moved != b.moved) return a.moved;
      return a.raw_keys > b.raw_keys;
    });
    candidates.resize(kMaxWaysPerTake);
  }

  std::vector<ThingWay> out;
  out.reserve(candidates.size());
  size_t cabs = 0;
  for (Candidate& cand : candidates) {
    if (cand.way.kind == kThingWayElevatorCab) ++cabs;
    out.push_back(std::move(cand.way));
  }
  if (!out.empty()) {
    log::Line("thing_ways: recorded %zu loose props (%zu elevator cabs)", out.size(), cabs);
  }
  return out;
}

void Keep(const Shot& shot, double moment, int fps, const float camera[3]) {
  DrainOrphans();
  if (shot.thing_ways.empty()) {
    if (!g_proxies.empty()) Clear();
    return;
  }

  const float cam[3] = {camera ? camera[0] : 0.0f, camera ? camera[1] : 0.0f, camera ? camera[2] : 0.0f};
  const int safe_fps = std::max(1, fps);
  const std::vector<size_t> wanted = ThingWaysWanted(shot.thing_ways, safe_fps, moment, cam, kThingWaysMaxActive);

  for (ActiveProxy& proxy : g_proxies) proxy.touched_this_tick = false;

  // Match wanted ways to existing proxies or create slots.
  std::vector<size_t> proxy_of_wanted(wanted.size(), static_cast<size_t>(-1));
  for (size_t w = 0; w < wanted.size(); ++w) {
    const size_t idx = wanted[w];
    const ThingWay& way = shot.thing_ways[idx];
    const WaySlotKey key{shot.id, idx, way.model, way.kind, way.tag, way.frame};
    for (size_t p = 0; p < g_proxies.size(); ++p) {
      if (!g_proxies[p].touched_this_tick && g_proxies[p].key == key) {
        g_proxies[p].touched_this_tick = true;
        proxy_of_wanted[w] = p;
        break;
      }
    }
  }

  // Delete any proxy no longer in the wanted set.
  for (size_t p = 0; p < g_proxies.size();) {
    if (g_proxies[p].touched_this_tick) {
      ++p;
      continue;
    }
    DeleteProxy(&g_proxies[p]);
    g_proxies.erase(g_proxies.begin() + static_cast<std::ptrdiff_t>(p));
    for (size_t& mapped : proxy_of_wanted) {
      if (mapped != static_cast<size_t>(-1) && mapped > p) --mapped;
    }
  }

  // Add slots for newly wanted ways.
  for (size_t w = 0; w < wanted.size(); ++w) {
    if (proxy_of_wanted[w] != static_cast<size_t>(-1)) continue;
    const size_t idx = wanted[w];
    const ThingWay& way = shot.thing_ways[idx];
    ActiveProxy fresh;
    fresh.key = WaySlotKey{shot.id, idx, way.model, way.kind, way.tag, way.frame};
    fresh.touched_this_tick = true;
    proxy_of_wanted[w] = g_proxies.size();
    g_proxies.push_back(fresh);
  }

  // Poll in-flight spawn tickets first and count active pending asks.
  size_t pending_asks = 0;
  for (size_t w = 0; w < wanted.size(); ++w) {
    ActiveProxy& proxy = g_proxies[proxy_of_wanted[w]];
    if (proxy.ticket == 0) continue;
    const spawn::Ticket peek = spawn::Look(proxy.ticket, false);
    if (peek.stage == spawn::Stage::kRunning) {
      ++pending_asks;
      continue;
    }
    const spawn::Ticket done = spawn::Look(proxy.ticket, true);
    proxy.ticket = 0;
    if (done.stage == spawn::Stage::kDone && done.entity.valid() && game::Exists(done.entity)) {
      proxy.entity = done.entity;
      natives::Call(kSetEntityAsMissionEntity, natives::Args().E(proxy.entity).B(true).B(true));
      game::Freeze(proxy.entity, true);
      game::Collides(proxy.entity, false);
      game::Invincible(proxy.entity, true);
      game::Show(proxy.entity, false);
      proxy.shown = false;
      proxy.frozen = true;
      proxy.collides_off = true;
      proxy.has_pose = false;
    } else {
      const int fails = ++g_failed_models[proxy.key.model];
      if (fails == 1 || fails == kMaxFailedPerModel) {
        log::Line("thing_ways: spawn failed for model 0x%016llX (%d/%d): %s",
                  static_cast<unsigned long long>(proxy.key.model), fails, kMaxFailedPerModel,
                  done.error.empty() ? "unavailable" : done.error.c_str());
      }
    }
  }

  // Spawn missing proxies (throttled) and drive active proxies to their evaluated poses.
  for (size_t w = 0; w < wanted.size(); ++w) {
    const ThingWay& way = shot.thing_ways[wanted[w]];
    ActiveProxy& proxy = g_proxies[proxy_of_wanted[w]];

    if (proxy.entity.valid() && !game::Exists(proxy.entity)) {
      proxy.entity = natives::Entity{};
      proxy.shown = false;
      proxy.frozen = false;
      proxy.collides_off = false;
      proxy.has_pose = false;
    }

    float at[3] = {};
    float turn[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const bool shown = ThingWayAt(way, safe_fps, moment, at, turn);

    if (!proxy.entity.valid() && proxy.ticket == 0) {
      if (g_failed_models[way.model] < kMaxFailedPerModel && pending_asks < kMaxPendingAsks && !spawn::Busy()) {
        float spawn_at[3] = {};
        if (shown) {
          std::memcpy(spawn_at, at, sizeof spawn_at);
        } else if (!FirstShownPose(way, spawn_at)) {
          continue;
        }
        std::string err;
        const uint32_t ticket = spawn::AskObject(way.model, game::ToGame(spawn_at), &err);
        if (ticket != 0) {
          proxy.ticket = ticket;
          ++pending_asks;
        } else if (!spawn::Busy()) {
          const int fails = ++g_failed_models[way.model];
          if (fails == 1 || fails == kMaxFailedPerModel) {
            log::Line("thing_ways: could not ask model 0x%016llX (%d/%d): %s",
                      static_cast<unsigned long long>(way.model), fails, kMaxFailedPerModel,
                      err.empty() ? "refused" : err.c_str());
          }
        }
      }
      continue;
    }

    if (!proxy.entity.valid()) continue;

    if (shown) {
      const bool pose_changed = !proxy.has_pose ||
                                std::fabs(at[0] - proxy.last_at[0]) > 1e-4f ||
                                std::fabs(at[1] - proxy.last_at[1]) > 1e-4f ||
                                std::fabs(at[2] - proxy.last_at[2]) > 1e-4f ||
                                std::fabs(turn[0] - proxy.last_turn[0]) > 1e-4f ||
                                std::fabs(turn[1] - proxy.last_turn[1]) > 1e-4f ||
                                std::fabs(turn[2] - proxy.last_turn[2]) > 1e-4f ||
                                std::fabs(turn[3] - proxy.last_turn[3]) > 1e-4f;
      if (pose_changed || !proxy.shown) {
        float native_turn[3] = {};
        NativeTurnOf(turn, native_turn);
        game::PutOrigin(proxy.entity, at, native_turn[2]);
        game::SetTurn(proxy.entity, native_turn);
        std::memcpy(proxy.last_at, at, sizeof proxy.last_at);
        std::memcpy(proxy.last_turn, turn, sizeof proxy.last_turn);
        proxy.has_pose = true;
      }
      if (!proxy.frozen) {
        game::Freeze(proxy.entity, true);
        proxy.frozen = true;
      }
      if (!proxy.collides_off) {
        game::Collides(proxy.entity, false);
        proxy.collides_off = true;
      }
      if (!proxy.shown) {
        game::Show(proxy.entity, true);
        proxy.shown = true;
      }
    } else if (proxy.shown) {
      game::Show(proxy.entity, false);
      proxy.shown = false;
    }
  }
}

void ActiveProps(std::vector<ActiveProp>* out) {
  out->clear();
  for (const ActiveProxy& proxy : g_proxies) {
    if (!proxy.entity.valid() || !proxy.shown || proxy.key.model == 0) continue;
    ActiveProp one;
    one.entity = proxy.entity;
    one.model = proxy.key.model;
    std::memcpy(one.at, proxy.last_at, sizeof one.at);
    out->push_back(one);
  }
}

void Clear() {
  for (ActiveProxy& proxy : g_proxies) DeleteProxy(&proxy);
  g_proxies.clear();
  DrainOrphans();
  g_failed_models.clear();
}

bool Owns(const natives::Entity& entity) {
  if (!entity.valid()) return false;
  for (const ActiveProxy& proxy : g_proxies) {
    if (proxy.entity == entity) return true;
  }
  return false;
}

}  // namespace gta6d::thing_ways
