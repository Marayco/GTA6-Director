#include "plugin/film_rooms.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <kinhook/core/memory.hpp>

#include "core/film_rooms.h"
#include "core/lamp_state.h"
#include "core/world_doors.h"
#include "plugin/body_rig.h"
#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/insides.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/place_state.h"
#include "plugin/pools.h"
#include "plugin/poser.h"

namespace gta6d::film_rooms {
namespace {

using kinhook::memory::ReadSafe;

constexpr uint64_t kLampsOfAKind = 0xB8D9D4CC1D4995AA, kFurnitureOn = 0xEE3128C6E8B2F554, kFurnitureOff = 0xF85AE000CC47E5D3;
constexpr uint64_t kMapGroupOn = 0x85651925A68983A5ull, kMapGroupOff = 0x4BFEB469A5C1A308ull, kMapGroupPreload = 0x7B6347106A32EFADull;
constexpr uint64_t kAddExplosion = 0x6256DACF8290A709ull;
constexpr uint64_t kSetTimecycleModifier = 0xDF6B189FEBC2F881ull, kSetTimecycleStrength = 0x3AB3C0C80248B363ull,
                   kClearTimecycleModifier = 0x29CB6E04F1C0B50Dull;
constexpr uint64_t kSetLampPreset = 0xD8D86CF6ABAE9BD1ull, kClearLampPreset = 0xC46319F18F5AA1F3ull;
constexpr uint32_t kPlaces = 0x752898C, kPlacesAt = 0x7528990, kKinds = 0x752899C, kKindsAt = 0x75289A0, kLamps = 0x75289AC, kLampsAt = 0x75289B0;
constexpr size_t kSlice = 0xF000;   // as plugin/place_state.cpp
constexpr int kLooks = 5;           // at the tables for one film, should they change meanwhile
constexpr int kMostSwitchedAgain = 50, kMostNotes = 200;
constexpr int kInsideEvery = 6, kGroupsEvery = 30, kTimecycleEvery = 15, kLampPresetsEvery = 30;     // ticks

// Where the native goes: the kind by its name's hash, mov eax, [kKinds]; mov r9, [kKindsAt]; 0x20 each; the places in the place; and each lamp
// of that kind, and r10b, 0xFE; or r10b, bl. A place that is in none: mov dword ptr [r12], -1. How bright: mov rdx, [kLampsAt]; bit 0.
struct Code {
  uint32_t rva;
  uint8_t is[12];
};
constexpr Code kCode[] = {{0x21BE678, {0x8B, 0x05, 0x1E, 0xA3, 0x36, 0x05, 0x48, 0x85, 0xC0, 0x74, 0x3F, 0x4C}},
                          {0x21BE683, {0x4C, 0x8B, 0x0D, 0x16, 0xA3, 0x36, 0x05, 0x31, 0xF6, 0x49, 0x83, 0xC1}},
                          {0x21BE690, {0x41, 0x39, 0x11, 0x74, 0x0E, 0x48, 0xFF, 0xC6, 0x49, 0x83, 0xC1, 0x20}},
                          {0x21BE716, {0xE8, 0xB5, 0xFF, 0xFF, 0xFF, 0x49, 0x83, 0xC4, 0x04, 0x4D, 0x39, 0xE6}},
                          {0x21BE750, {0x45, 0x8A, 0x51, 0x14, 0x41, 0x80, 0xE2, 0xFE, 0x41, 0x08, 0xDA, 0x45}},
                          {0x0F02075, {0x41, 0xC7, 0x04, 0x24, 0xFF, 0xFF, 0xFF, 0xFF, 0x48, 0x39, 0xDE, 0x0F}},
                          {0x004BD6D, {0x39, 0x0D, 0x39, 0xCC, 0x4D, 0x07, 0x76, 0x5A, 0x48, 0x8B, 0x15, 0x34}}};
bool Known() {
  static const bool known = [] {
    bool same = true;
    for (const Code& one : kCode) {
      uint8_t is[sizeof one.is] = {};
      same = same && ReadSafe(game_image::Get().base + one.rva, is, sizeof is) && std::memcmp(is, one.is, sizeof is) == 0;
    }
    if (!same) log::Line("rooms: the game's lamps are not where they are known to be: the film switches none");
    return same;
  }();
  return known;
}

struct Tables {
  uint32_t places = 0, kinds = 0, lamps = 0;
  uintptr_t places_at = 0, kinds_at = 0, lamps_at = 0;
  bool operator==(const Tables& o) const {
    return places == o.places && kinds == o.kinds && lamps == o.lamps && places_at == o.places_at && kinds_at == o.kinds_at && lamps_at == o.lamps_at;
  }
};
bool ReadTables(Tables* out) {
  const uintptr_t base = game_image::Get().base;
  const auto read = [&](uint32_t from, auto* to) { return ReadSafe(base + from, to, sizeof *to); };
  return Known() && read(kPlaces, &out->places) && read(kPlacesAt, &out->places_at) && read(kKinds, &out->kinds) && read(kKindsAt, &out->kinds_at) &&
         read(kLamps, &out->lamps) && read(kLampsAt, &out->lamps_at) && out->places_at && out->kinds_at && out->lamps_at &&
         CanBeLamps(out->places, out->lamps) && out->kinds != 0 && out->kinds <= kMostLampKinds;
}

// The lamps that have to do with some, a part of the tables in each tick.
struct TreeLook {
  enum class Is { Goes, Done, Another, Wrong };
  std::vector<uint64_t> keys;
  Tables tables;
  LampTree tree;
  int part = 0;   // 0 the places, 1 the kinds, 2 the lamps
  size_t at = 0;

  Is Step() {
    static uint8_t slice[kSlice];
    Tables now;
    if (!ReadTables(&now)) return Is::Wrong;
    if (part == 0 && at == 0) tables = now;
    if (!(now == tables)) return Is::Another;
    const size_t size = part == 0 ? kLampPlaceBytes : part == 1 ? kLampKindBytes : kLampBytes;
    const size_t all = part == 0 ? tables.places : part == 1 ? tables.kinds : tables.lamps;
    const uintptr_t from = part == 0 ? tables.places_at : part == 1 ? tables.kinds_at : tables.lamps_at;
    const size_t count = std::min(kSlice / size, all - at);
    if (!ReadSafe(from + at * size, slice, count * size)) return Is::Wrong;
    if (!(part == 0 ? tree.Places(slice, count) : part == 1 ? tree.Kinds(slice, count) : tree.Lamps(slice, count))) return Is::Wrong;
    at += count;
    if (at < all) return Is::Goes;
    at = 0;
    if (part++ == 1) tree.Want(keys);
    return part == 3 ? Is::Done : Is::Goes;
  }
};

std::atomic<bool> g_allowed{kRoomsAsRecorded};

// The script thread's.
Shown g_shown;
std::vector<WorldPlace> g_places;
std::vector<uint64_t> g_keys;            // the film's lamps, and those that are held
RoomsWanted g_wanted;
std::optional<TreeLook> g_look;          // under way
std::optional<TreeLook> g_found;         // what the last one found
int g_looks = 0;
bool g_no_lamps = false;                 // they could not be read
FilmLamps g_lamps;
FilmFurniture g_furniture;
FilmMapGroups g_groups;
std::vector<MapGroupTold> g_group_queue;   // paced IPL toggles so scrubbing never blasts 16 REQUEST_IPLs in one tick
std::unordered_set<uint64_t> g_preloaded;  // map groups preloaded hidden (state=2) ahead of transitions, restored OFF on exit
std::vector<DestructionSwap> g_destructions;
struct DestructionRuntime {
  bool has_box = false;
  PieceBox box;
  uint32_t fired_stages = 0;               // bit 0: base blast, bit 1: upper secondary blast
  std::unordered_map<uint32_t, std::shared_ptr<body_rig::Rig>> rigs;   // CObject pool number -> cached fracture Rig
  std::unordered_set<uint32_t> non_fracture;
};
std::unordered_map<uint64_t, DestructionRuntime> g_destruction_rt;
FilmTimecycle g_timecycle;
FilmLampPresets g_lamp_presets;
bool g_lamps_left = false;               // some of the lamps are still to be given back, of the plugin before or of a film that is gone
DoorsAskedAgain g_furniture_again;       // ... and of the furniture: the game may keep a set it is told to take out
bool g_said = false;                     // what the film would switch
int g_switched_again = 0, g_notes = 0;
size_t g_turn = 0;
int g_ticks = 0;

double Seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::optional<uint8_t> MarksIn(const Tables& tables, uint32_t lamp) {
  uint8_t marks = 0;
  if (!ReadSafe(tables.lamps_at + lamp * kLampBytes + 0x14, &marks, sizeof marks)) return std::nullopt;
  return marks;
}
std::optional<uint8_t> MarksOf(uint32_t lamp) { return g_found ? MarksIn(g_found->tables, lamp) : std::nullopt; }

// Whether the lamps that were found are still the game's. It makes its tables anew as it loads its lamps again, and then all are on.
bool StillThere() {
  Tables now;
  if (!g_found) return false;
  if (ReadTables(&now) && now == g_found->tables) return true;
  if (!g_lamps.held().empty()) log::Line("rooms: the game has made its lamps anew: %zu kinds the film had switched are as it brings them", g_lamps.held().size());
  g_lamps.Forget();
  g_found.reset();
  return false;
}

void Tell(const std::vector<LampsTold>& calls) {
  for (const LampsTold& one : calls) {
    natives::Call(kLampsOfAKind, natives::Args().U(one.place).U(one.kind).B(one.on));
    if (g_notes++ < kMostNotes) log::Line("rooms: the lamps of kind 0x%08x in 0x%08x are switched %s", one.kind, one.place, one.on ? "on" : "off");
  }
}
void Tell(const std::vector<FurnitureTold>& calls, bool again = false) {
  for (const FurnitureTold& one : calls) {
    if (one.on) natives::Call(kFurnitureOn, natives::Args().I(one.inside).U(one.set).U(one.how).B(true));
    else natives::Call(kFurnitureOff, natives::Args().I(one.inside).U(one.set).B(true));
    if (!again && g_notes++ < kMostNotes) log::Line("rooms: the furniture 0x%08x of the inside %d is %s", one.set, one.inside, one.on ? "put in" : "taken out");
  }
}
std::atomic<uint64_t> g_groups_shown{0};
void Tell(const std::vector<MapGroupTold>& calls) {
  for (const MapGroupTold& one : calls) {
    if (one.on) g_groups_shown.fetch_add(1, std::memory_order_relaxed);
    natives::Call(one.on ? kMapGroupOn : kMapGroupOff, natives::Args().U(one.key));
    if (g_notes++ < kMostNotes) log::Line("rooms: map group 0x%016llx switched %s", static_cast<unsigned long long>(one.key), one.on ? "on" : "off");
  }
}
void Tell(const TimecycleTold& cmd) {
  if (cmd.action == TimecycleTold::Action::Set) {
    natives::Call(kSetTimecycleModifier, natives::Args().U(cmd.hash));
    natives::Call(kSetTimecycleStrength, natives::Args().F(cmd.strength));
    if (g_notes++ < kMostNotes) log::Line("rooms: timecycle modifier 0x%08x set (strength %.3f)", cmd.hash, cmd.strength);
  } else if (cmd.action == TimecycleTold::Action::Clear) {
    natives::Call(kClearTimecycleModifier);
    if (g_notes++ < kMostNotes) log::Line("rooms: timecycle modifier cleared");
  }
}

void Look(std::vector<uint64_t> keys) {
  for (const auto& [key, held] : g_lamps.held()) keys.push_back(key);
  std::sort(keys.begin(), keys.end());
  keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
  // Of lamps some of which were on and some off all may be alike by now.
  if (keys == g_keys && (g_look || (g_found && !g_found->tree.some_on_some_off()))) return;
  g_keys = std::move(keys);
  g_look.reset();
  g_looks = 0;
  if (!g_keys.empty()) g_look.emplace().keys = g_keys;
}
// A part of the look. True when it found them in this tick.
bool Looked() {
  if (!g_look || g_no_lamps) return false;
  const TreeLook::Is is = g_look->Step();
  if (is == TreeLook::Is::Goes) return false;
  if (is == TreeLook::Is::Done) {
    if (g_looks + 1 < kLooks && g_look->tree.SwitchedMeanwhile([](uint32_t lamp) { return MarksIn(g_look->tables, lamp); })) {
      ++g_looks;
      g_look.emplace().keys = g_keys;
      return false;
    }
    if (g_found && !(g_found->tables == g_look->tables)) StillThere();
    g_found = std::move(g_look);
    g_look.reset();
    return true;
  }
  g_look.reset();
  if (is == TreeLook::Is::Wrong || ++g_looks >= kLooks) {
    g_no_lamps = true;
    log::Line("rooms: the game's lamps cannot be read: the film switches none");
    return false;
  }
  g_look.emplace().keys = g_keys;
  return false;
}

// What the film has switched of it, or only what it does not want any more. What the game keeps all the same stays held.
void AskForFurniture(bool all, bool again) {
  std::vector<FurnitureOn> now;
  for (const int inside : g_furniture.insides(!all)) {
    if (insides::Look(inside).number == 0) g_furniture.Gone(inside);   // with what was told of it
    if (!insides::FurnitureOf(inside, &now)) continue;
    Tell(g_furniture.Back(inside, now), again);
    if (insides::FurnitureOf(inside, &now)) g_furniture.Back(inside, now);   // what went
  }
}
void GiveFurnitureBack() {
  AskForFurniture(true, false);
  if (!g_furniture.held().empty()) g_furniture_again.Begin(Seconds());
}
// How many are as they were. Those of which some are on and some off by now stay held.
size_t GiveLampsBack() {
  const size_t held = g_lamps.held().size();
  if (held == 0 || !StillThere()) return 0;
  g_found->tree.See(MarksOf);
  Tell(g_lamps.Back(&g_found->tree));
  return held - g_lamps.held().size();
}

// One of the film's insides, where the game has it now.
void KeepFurniture(const InsideSeen& recorded) {
  InsideSeen there;
  std::vector<FurnitureOn> now;
  bool built = false;
  const int number = insides::At(recorded.asked_at).number;
  if (number == 0 || !insides::See(number, &there) || !SameInside(there, recorded) || !insides::FurnitureOf(number, &now, &built)) return;
  Tell(g_furniture.Film(number, built, now, recorded.sets));
}

// The map's groups as the recording had them: a bank before, in and after its robbery are three sets of them, and played back later
// the film stood in the last one, with the front of the bank shut up. In the logs of 0.3.0-beta2, which switched them, some ninety times up to 19 of them
// in one tick, the next line came 0.05 to 0.6 s later: the script thread did not stand. Two at a time all the same, what is to go first.
// `insides groups off` leaves the map as it is, to compare.
std::atomic<bool> g_switch_groups{true};
// Only those that come this near to where the picture is taken from (or tall skyline landmarks like cell towers/bridges
// further out), and those the recording itself saw switched: a save from another part of the story has a hundred others,
// all over the state, and each of them is a street to load.
constexpr float kGroupsWithin = 250.0f;      // metres for standard street/building map groups
constexpr float kTallGroupsHalfZ = 8.0f;     // vertical half-extent (16 m+ tall) for skyline landmarks
constexpr float kTallGroupsWithin = 1200.0f; // metres for tall skyline landmarks
constexpr float kPairedGroupRadius = 35.0f;  // metres: co-located rubble/intact companion of a matched skyline landmark

// The groups the film wants on, those that are not of this scene as the game has them.
std::vector<uint64_t> GroupsOfTheScene(const std::vector<MapGroup>& now) {
  game::View view;
  if (!game::RenderedView(&view)) return OfTheScene(g_wanted.map_groups_on, now, [](uint64_t key) { return g_groups.held().count(key) != 0; });
  const natives::Vec3 lens = game::ToGame(view.position);
  const float place[3] = {lens.x, lens.y, lens.z};
  std::vector<uint64_t> others;
  OfTheScene(g_wanted.map_groups_on, now, [&](uint64_t key) { others.push_back(key); return true; });
  const auto* boxes = place_state::BoxesOf(others);
  // First collect centers of any tall skyline landmarks matched beyond kGroupsWithin so their co-located
  // low-profile rubble counterparts (e.g. collapsed tower rubble directly beneath an intact tower) are paired.
  std::vector<std::array<float, 2>> skyline_anchors;
  if (boxes) {
    for (const uint64_t key : others) {
      const auto its = boxes->find(key);
      if (its == boxes->end()) continue;
      for (const PieceBox& b : its->second) {
        if (b.half[2] >= kTallGroupsHalfZ &&
            std::hypot(b.middle[0] - place[0], b.middle[1] - place[1]) <= kTallGroupsWithin) {
          skyline_anchors.push_back({b.middle[0], b.middle[1]});
        }
      }
    }
  }
  const auto near_skyline_anchor = [&](const std::vector<PieceBox>& group_boxes) {
    if (skyline_anchors.empty()) return false;
    for (const PieceBox& b : group_boxes) {
      for (const auto& a : skyline_anchors) {
        if (std::hypot(b.middle[0] - a[0], b.middle[1] - a[1]) <= kPairedGroupRadius) return true;
      }
    }
    return false;
  };
  static size_t said = ~size_t{0};
  size_t near = 0;
  std::vector<uint64_t> wanted = OfTheScene(g_wanted.map_groups_on, now, [&](uint64_t key) {
    if (g_groups.held().count(key)) return true;
    const bool changed = std::binary_search(g_wanted.map_groups_changed.begin(), g_wanted.map_groups_changed.end(), key);
    const auto its = boxes ? boxes->find(key) : decltype(boxes->find(key)){};
    const bool is = changed || (boxes && its != boxes->end() &&
                                (AnyWithinHorizon(its->second, place, kGroupsWithin, kTallGroupsHalfZ, kTallGroupsWithin) ||
                                 near_skyline_anchor(its->second)));
    near += is ? 1 : 0;
    return is;
  });
  if (near != 0 && near != said) {
    log::Line("rooms: %zu of the map's groups are not as recorded, %zu more of them are the scene's (within %.0f m / %.0f m skyline, or switched in the recording)%s",
              others.size(), near, kGroupsWithin, kTallGroupsWithin, boxes ? "" : "; where they stand is not known");
  }
  said = near;
  return wanted;
}

void DrainMapGroups(bool flush_changed = false) {
  constexpr size_t kMaxPerBatch = 2;
  if (g_group_queue.empty()) return;
  std::vector<MapGroupTold> batch;
  if (flush_changed && !g_wanted.map_groups_changed.empty()) {
    // Flush all recording-switched (mission) map groups atomically in one tick (OFFs before ONs via TellFirst)
    // so multi-group destruction swaps never smear across 12 ticks.
    std::vector<MapGroupTold> rest;
    for (const MapGroupTold& one : g_group_queue) {
      if (std::binary_search(g_wanted.map_groups_changed.begin(), g_wanted.map_groups_changed.end(), one.key)) {
        batch.push_back(one);
      } else {
        rest.push_back(one);
      }
    }
    g_group_queue = std::move(rest);
  }
  if (batch.empty()) {
    const size_t n = std::min(kMaxPerBatch, g_group_queue.size());
    batch.assign(g_group_queue.begin(), g_group_queue.begin() + static_cast<ptrdiff_t>(n));
    g_group_queue.erase(g_group_queue.begin(), g_group_queue.begin() + static_cast<ptrdiff_t>(n));
  }
  for (const MapGroupTold& one : batch) g_preloaded.erase(one.key);
  Tell(batch);
}

void PreloadMapGroups(const std::vector<MapGroup>& now) {
  if (g_wanted.map_groups_preload.empty()) return;
  constexpr size_t kMaxPreloadPerTick = 3;
  size_t issued = 0;
  for (const uint64_t key : g_wanted.map_groups_preload) {
    if (issued >= kMaxPreloadPerTick) break;
    if (key == 0 || g_preloaded.count(key) != 0) continue;
    if (std::binary_search(g_wanted.map_groups_on.begin(), g_wanted.map_groups_on.end(), key)) continue;
    const auto it = std::find_if(now.begin(), now.end(), [&](const MapGroup& g) { return g.key == key; });
    if (it != now.end() && it->on()) continue;   // already shown or already preloaded hidden (state=2)
    natives::Call(kMapGroupPreload, natives::Args().U(key));
    g_preloaded.insert(key);
    ++issued;
    if (g_notes++ < kMostNotes) log::Line("rooms: map group 0x%016llx preloaded hidden", static_cast<unsigned long long>(key));
  }
}

size_t GiveMapGroupsBack() {
  g_group_queue.clear();
  std::vector<MapGroup> now;
  const bool have_now = place_state::ReadGroupsNow(&now);
  if (!g_preloaded.empty()) {
    for (const uint64_t key : g_preloaded) {
      if (g_groups.held().count(key) != 0) continue;
      const auto it = have_now ? std::find_if(now.begin(), now.end(), [&](const MapGroup& g) { return g.key == key; }) : now.end();
      if (!have_now || (it != now.end() && it->state == kGroupHidden)) {
        natives::Call(kMapGroupOff, natives::Args().U(key));
      }
    }
    g_preloaded.clear();
  }
  if (g_groups.held().empty() || !have_now) return 0;
  const size_t before = g_groups.held().size();
  Tell(g_groups.Back(now));
  if (place_state::ReadGroupsNow(&now)) g_groups.Back(now);
  return before - g_groups.held().size();
}

void KeepMapGroups(bool flush_changed = false) {
  if constexpr (!kMapGroupsAsRecorded) return;
  if (!g_switch_groups.load()) {
    if (const size_t back = GiveMapGroupsBack()) log::Line("rooms: %zu map groups are as they were before the film: they may not be switched", back);
    return;
  }
  if (!g_wanted.has_map_groups && g_groups.held().empty()) return;
  std::vector<MapGroup> now;
  if (!place_state::ReadGroupsNow(&now)) return;
  const std::vector<MapGroupTold> calls =
      g_groups.Film(g_wanted.has_map_groups, g_wanted.has_map_groups ? GroupsOfTheScene(now) : g_wanted.map_groups_on, now);
  // One that waits and is as it is to be by now, the film having gone elsewhere, is not told any more: it would be taken for the game's own.
  std::vector<MapGroupTold> waits;
  for (const MapGroupTold& one : g_group_queue) {
    const auto held = g_groups.held().find(one.key);
    if (held != g_groups.held().end()) waits.push_back({one.key, held->second.told});
  }
  g_group_queue = std::move(waits);
  for (const MapGroupTold& one : calls) {
    auto it = std::find_if(g_group_queue.begin(), g_group_queue.end(), [&](const MapGroupTold& q) { return q.key == one.key; });
    if (it != g_group_queue.end()) it->on = one.on;
    else g_group_queue.push_back(one);
  }
  TellFirst(&g_group_queue, g_wanted.map_groups_changed);
  DrainMapGroups(flush_changed);
  PreloadMapGroups(now);
}

void KeepTimecycle() {
  if (!g_wanted.has_timecycle && !g_timecycle.held()) return;
  uint32_t now_hash = 0;
  float now_strength = 1.0f;
  if (!place_state::ReadTimecycleNow(&now_hash, &now_strength)) return;
  Tell(g_timecycle.Film(g_wanted.has_timecycle, g_wanted.timecycle_hash, g_wanted.timecycle_strength, now_hash, now_strength));
}

bool GiveTimecycleBack() {
  if (!g_timecycle.held()) return false;
  uint32_t now_hash = 0;
  float now_strength = 1.0f;
  if (!place_state::ReadTimecycleNow(&now_hash, &now_strength)) return false;
  Tell(g_timecycle.Back(now_hash, now_strength));
  if (place_state::ReadTimecycleNow(&now_hash, &now_strength)) g_timecycle.Back(now_hash, now_strength);
  return !g_timecycle.held();
}

template <typename T>
T At(const uint8_t* from) {
  T value;
  std::memcpy(&value, from, sizeof value);
  return value;
}

// Targeted lamp-preset reader: caches the matched lamp indices and bulk-read subkind preset hash tables
// for the active wanted ∪ held target hashes, turning the 2 Hz 2.82 MB full-table scan into 1–4 tiny span reads.
struct CachedPresetSubkind {
  uint32_t hash = 0;
  std::vector<uint32_t> arr16_hashes;
  std::vector<uint32_t> arr32_hashes;
};
struct MatchedPresetLamp {
  uint32_t lamp_index = 0;
  uint32_t target_hash = 0;
  uint32_t subkind_slot = 0;
};
struct PresetLampCache {
  Tables tables;
  std::vector<uint32_t> targets;
  std::vector<CachedPresetSubkind> subkinds;
  std::vector<MatchedPresetLamp> matched;
  std::unordered_map<uint32_t, uint32_t> subkind_to_kind;
  bool valid = false;
};
PresetLampCache g_preset_cache;

void Tell(const std::vector<LampPresetTold>& calls) {
  if (calls.empty()) return;
  // Subkind hashes inside multi-subkind lighting kinds (e.g. bank emergency/alarm lights KIND 0x77b29251,
  // 12 subkinds) often fail kSetLampPreset per-subkind (Path 2) while succeeding on try #1 via the parent
  // kind hash (Path 3 in sub_1423d3240). Collapse any batch of >=2 subkinds sharing a parent kind and target
  // preset/clear into a single parent-kind native call.
  struct KindBatchKey {
    uint32_t kind = 0;
    uint32_t preset = 0;
    bool clear = false;
    bool operator==(const KindBatchKey& o) const { return kind == o.kind && preset == o.preset && clear == o.clear; }
  };
  struct KindBatchHash {
    size_t operator()(const KindBatchKey& k) const {
      return (static_cast<size_t>(k.kind) * 2654435761u) ^ static_cast<size_t>(k.preset) ^ (k.clear ? 1u : 0u);
    }
  };
  std::unordered_map<KindBatchKey, int, KindBatchHash> kind_counts;
  // Also count how many distinct desired states (clear, preset) exist across g_wanted for each parent kind;
  // only collapse a kind's subkinds into one parent-kind native call when every wanted subkind of that kind
  // agrees on the same preset/clear (e.g. bank emergency lights KIND 0x77b29251). Mixed-preset kinds like
  // 0x3d98ccde keep per-subkind calls so they never overwrite each other.
  std::unordered_map<uint32_t, std::unordered_set<uint64_t>> kind_wanted_states;
  if (g_preset_cache.valid && !g_preset_cache.subkind_to_kind.empty()) {
    for (const auto& [target, preset] : g_wanted.lamp_presets) {
      const auto it = g_preset_cache.subkind_to_kind.find(target);
      if (it != g_preset_cache.subkind_to_kind.end() && it->second != 0) {
        kind_wanted_states[it->second].insert((static_cast<uint64_t>(preset) << 1) | (preset == 0 ? 1ull : 0ull));
      }
    }
    for (const LampPresetTold& one : calls) {
      const auto it = g_preset_cache.subkind_to_kind.find(one.target);
      if (it != g_preset_cache.subkind_to_kind.end() && it->second != 0) {
        const uint32_t pk = it->second;
        kind_wanted_states[pk].insert((static_cast<uint64_t>(one.clear ? 0u : one.preset) << 1) | (one.clear ? 1ull : 0ull));
        ++kind_counts[{pk, one.clear ? 0u : one.preset, one.clear}];
      }
    }
  }
  std::unordered_set<KindBatchKey, KindBatchHash> emitted_kinds;
  for (const LampPresetTold& one : calls) {
    uint32_t parent_kind = 0;
    if (g_preset_cache.valid) {
      const auto it = g_preset_cache.subkind_to_kind.find(one.target);
      if (it != g_preset_cache.subkind_to_kind.end()) parent_kind = it->second;
    }
    const KindBatchKey key{parent_kind, one.clear ? 0u : one.preset, one.clear};
    const bool uniform_kind = parent_kind != 0 && kind_wanted_states[parent_kind].size() == 1;
    if (uniform_kind && kind_counts[key] >= 2) {
      if (!emitted_kinds.insert(key).second) continue;
      if (one.clear) {
        natives::Call(kClearLampPreset, natives::Args().U(parent_kind));
        if (g_notes++ < kMostNotes) {
          log::Line("rooms: lamp preset of kind 0x%08x (%d subkinds) cleared", parent_kind, kind_counts[key]);
        }
      } else {
        natives::Call(kSetLampPreset, natives::Args().U(parent_kind).U(one.preset));
        if (g_notes++ < kMostNotes) {
          log::Line("rooms: lamp preset of kind 0x%08x (%d subkinds) set to 0x%08x", parent_kind, kind_counts[key], one.preset);
        }
      }
      continue;
    }
    if (one.clear) {
      natives::Call(kClearLampPreset, natives::Args().U(one.target));
      if (g_notes++ < kMostNotes) log::Line("rooms: lamp preset of 0x%08x cleared", one.target);
    } else {
      natives::Call(kSetLampPreset, natives::Args().U(one.target).U(one.preset));
      if (g_notes++ < kMostNotes) log::Line("rooms: lamp preset of 0x%08x set to 0x%08x", one.target, one.preset);
    }
  }
}

bool ReadLampPresetsForTargets(const std::map<uint32_t, uint32_t>& wanted,
                               const std::map<uint32_t, FilmLampPresets::Held>& held,
                               std::map<uint32_t, uint32_t>* out) {
  out->clear();
  static std::vector<uint32_t> targets;
  targets.clear();
  for (const auto& kv : wanted) {
    if (kv.first != 0) targets.push_back(kv.first);
  }
  for (const auto& kv : held) {
    if (kv.first != 0) targets.push_back(kv.first);
  }
  if (targets.empty()) return true;
  std::sort(targets.begin(), targets.end());
  targets.erase(std::unique(targets.begin(), targets.end()), targets.end());

  Tables now;
  if (!ReadTables(&now)) return place_state::ReadLampPresetsNow(out);

  static uint8_t slice[kSlice];
  static std::vector<uint8_t> arr_scratch;

  if (!g_preset_cache.valid || !(g_preset_cache.tables == now) || g_preset_cache.targets != targets) {
    std::vector<uintptr_t> kind_subkinds(now.kinds, 0);
    std::vector<uint32_t> kind_hashes(now.kinds, 0);
    constexpr size_t kKindsPerSlice = kSlice / kLampKindBytes;
    for (size_t k = 0; k < now.kinds; k += kKindsPerSlice) {
      const size_t n = std::min<size_t>(kKindsPerSlice, now.kinds - k);
      if (!ReadSafe(now.kinds_at + k * kLampKindBytes, slice, n * kLampKindBytes)) return false;
      for (size_t i = 0; i < n; ++i) {
        kind_subkinds[k + i] = At<uintptr_t>(slice + i * kLampKindBytes + 0x08);
        kind_hashes[k + i] = At<uint32_t>(slice + i * kLampKindBytes + 0x10);
      }
    }

    std::unordered_map<uint64_t, int32_t> sub_slot_of;
    std::unordered_map<uint32_t, uint32_t> built_subkind_to_kind;
    std::vector<CachedPresetSubkind> built_subkinds;
    std::vector<MatchedPresetLamp> built_matched;

    constexpr size_t kLampsPerSlice = kSlice / kLampBytes;
    for (size_t at = 1; at < now.lamps; at += kLampsPerSlice) {
      const size_t n = std::min<size_t>(kLampsPerSlice, now.lamps - at);
      if (!ReadSafe(now.lamps_at + at * kLampBytes, slice, n * kLampBytes)) return false;
      for (size_t i = 0; i < n; ++i) {
        const uint8_t* raw = slice + i * kLampBytes;
        const uint32_t kind = At<uint32_t>(raw + 0x00);
        const uint32_t subkind = At<uint32_t>(raw + 0x04);
        if (kind >= now.kinds || subkind >= kMostLampSubkinds) continue;
        const uintptr_t subkinds_ptr = kind_subkinds[kind];
        if (subkinds_ptr < 0x10000) continue;

        const uint64_t sub_key = (static_cast<uint64_t>(kind) << 32) | static_cast<uint64_t>(subkind);
        auto it = sub_slot_of.find(sub_key);
        int32_t slot = -1;
        if (it == sub_slot_of.end()) {
          uint8_t sub_raw[kLampSubkindBytes] = {};
          const uintptr_t sub_addr = subkinds_ptr + (static_cast<uintptr_t>(subkind) << 6);
          LampSubkindInfo parsed;
          if (ReadSafe(sub_addr, sub_raw, sizeof sub_raw) && ReadLampSubkind(sub_raw, &parsed) &&
              parsed.hash != 0 && std::binary_search(targets.begin(), targets.end(), parsed.hash)) {
            CachedPresetSubkind cached;
            cached.hash = parsed.hash;
            if (parsed.arr16_at >= 0x10000 && parsed.arr16_count > 0 && parsed.arr16_count <= kMostLampPresets) {
              const size_t bytes = static_cast<size_t>(parsed.arr16_count) * kLampArr16Bytes;
              arr_scratch.resize(bytes);
              if (ReadSafe(static_cast<uintptr_t>(parsed.arr16_at), arr_scratch.data(), bytes)) {
                cached.arr16_hashes.resize(parsed.arr16_count);
                for (uint32_t j = 0; j < parsed.arr16_count; ++j) {
                  cached.arr16_hashes[j] = At<uint32_t>(arr_scratch.data() + static_cast<size_t>(j) * kLampArr16Bytes);
                }
              }
            }
            if (parsed.arr32_at >= 0x10000 && parsed.arr32_count > 0 && parsed.arr32_count <= kMostLampPresets) {
              const size_t bytes = static_cast<size_t>(parsed.arr32_count) * kLampArr32Bytes;
              arr_scratch.resize(bytes);
              if (ReadSafe(static_cast<uintptr_t>(parsed.arr32_at), arr_scratch.data(), bytes)) {
                cached.arr32_hashes.resize(parsed.arr32_count);
                for (uint32_t j = 0; j < parsed.arr32_count; ++j) {
                  cached.arr32_hashes[j] = At<uint32_t>(arr_scratch.data() + static_cast<size_t>(j) * kLampArr32Bytes);
                }
              }
            }
            slot = static_cast<int32_t>(built_subkinds.size());
            if (kind_hashes[kind] != 0) built_subkind_to_kind[parsed.hash] = kind_hashes[kind];
            built_subkinds.push_back(std::move(cached));
          }
          sub_slot_of.emplace(sub_key, slot);
        } else {
          slot = it->second;
        }
        if (slot >= 0) {
          built_matched.push_back({static_cast<uint32_t>(at + i), built_subkinds[static_cast<size_t>(slot)].hash,
                                   static_cast<uint32_t>(slot)});
        }
      }
    }

    Tables verify;
    if (!ReadTables(&verify) || !(verify == now)) return false;
    g_preset_cache.tables = now;
    g_preset_cache.targets = targets;
    g_preset_cache.subkinds = std::move(built_subkinds);
    g_preset_cache.matched = std::move(built_matched);
    g_preset_cache.subkind_to_kind = std::move(built_subkind_to_kind);
    g_preset_cache.valid = true;
  }

  static std::unordered_set<uint32_t> named_targets;
  named_targets.clear();
  const auto& matched = g_preset_cache.matched;
  const size_t kMaxSpanLamps = kSlice / kLampBytes;
  for (size_t i = 0; i < matched.size();) {
    const uint32_t first = matched[i].lamp_index;
    size_t end = i + 1;
    while (end < matched.size() && static_cast<size_t>(matched[end].lamp_index - first) < kMaxSpanLamps) ++end;
    const size_t span_count = static_cast<size_t>(matched[end - 1].lamp_index - first) + 1;
    if (!ReadSafe(now.lamps_at + static_cast<uintptr_t>(first) * kLampBytes, slice, span_count * kLampBytes)) {
      g_preset_cache.valid = false;
      out->clear();
      return false;
    }
    for (size_t j = i; j < end; ++j) {
      const MatchedPresetLamp& m = matched[j];
      const uint8_t* raw = slice + static_cast<size_t>(m.lamp_index - first) * kLampBytes;
      const uint8_t mode = static_cast<uint8_t>(raw[0x14] & kLampFlagPresetMask);
      if (mode != kLampFlagArr16Preset && mode != kLampFlagArr32Preset) continue;
      const uint32_t preset_idx = At<uint32_t>(raw + 0x0C);
      const CachedPresetSubkind& sub = g_preset_cache.subkinds[m.subkind_slot];
      uint32_t preset_hash = 0;
      if (mode == kLampFlagArr16Preset) {
        if (preset_idx < sub.arr16_hashes.size()) preset_hash = sub.arr16_hashes[preset_idx];
      } else {
        if (preset_idx < sub.arr32_hashes.size()) preset_hash = sub.arr32_hashes[preset_idx];
      }
      if (preset_hash == 0) continue;
      if (mode == kLampFlagArr16Preset) {
        (*out)[m.target_hash] = preset_hash;
        named_targets.insert(m.target_hash);
      } else if (named_targets.count(m.target_hash) == 0) {
        out->emplace(m.target_hash, preset_hash);
      }
    }
    i = end;
  }

  Tables verify;
  if (!ReadTables(&verify) || !(verify == now)) {
    g_preset_cache.valid = false;
    out->clear();
    return false;
  }
  return true;
}

void KeepLampPresets() {
  if (g_wanted.lamp_presets.empty() && g_lamp_presets.held().empty()) return;
  std::map<uint32_t, uint32_t> now;
  if (!ReadLampPresetsForTargets(g_wanted.lamp_presets, g_lamp_presets.held(), &now)) return;
  Tell(g_lamp_presets.Film(g_wanted.lamp_presets, now));
}

size_t GiveLampPresetsBack() {
  if (g_lamp_presets.held().empty()) return 0;
  static const std::map<uint32_t, uint32_t> kEmpty;
  std::map<uint32_t, uint32_t> now;
  if (!ReadLampPresetsForTargets(kEmpty, g_lamp_presets.held(), &now)) return 0;
  const size_t before = g_lamp_presets.held().size();
  Tell(g_lamp_presets.Back(now));
  if (ReadLampPresetsForTargets(kEmpty, g_lamp_presets.held(), &now)) g_lamp_presets.Back(now);
  return before - g_lamp_presets.held().size();
}

void SayWhatWouldBe() {
  FilmLamps would = g_lamps;
  LampTree tree = g_found->tree;
  const std::vector<LampsTold> calls = would.Film(g_wanted.lamps, &tree);
  std::string which;
  for (size_t i = 0; i < calls.size() && i < 20; ++i) {
    char one[48];
    std::snprintf(one, sizeof one, "%s0x%08x of 0x%08x %s", i == 0 ? ": " : ", ", calls[i].kind, calls[i].place, calls[i].on ? "on" : "off");
    which += one;
  }
  log::Line("rooms: of %zu kinds of lamps in this film's recordings %zu stand otherwise now, and none is switched%s", g_wanted.lamps.size(), calls.size(), which.c_str());
}

}  // namespace

void AllowGroups(bool on) { g_switch_groups.store(on); }
bool GroupsAllowed() { return g_switch_groups.load(); }
uint64_t GroupsShown() { return g_groups_shown.load(std::memory_order_relaxed); }
void Allow(bool on) { g_allowed.store(on); }
bool Allowed() { return g_allowed.load(); }

void Keep(const Shown& shown, const std::function<std::vector<WorldPlace>()>& recorded) {
  static bool allowed = false;
  const bool may = g_allowed.load();
  bool another = std::exchange(allowed, may) != may;
  if (another && !may) {
    GiveFurnitureBack();
    GiveLampsBack();
    GiveMapGroupsBack();
    GiveTimecycleBack();
    GiveLampPresetsBack();
  }
  if (!(shown == g_shown) || g_places.empty()) {
    if (shown.film != g_shown.film) g_said = false, g_switched_again = g_notes = 0;
    std::vector<WorldPlace> places = shown == g_shown ? std::vector<WorldPlace>() : recorded();
    const auto same = [](const WorldPlace& a, const WorldPlace& b) { return a.kept == b.kept && a.from == b.from; };
    if (shown.fps != g_shown.fps || !std::equal(places.begin(), places.end(), g_places.begin(), g_places.end(), same)) {
      GiveFurnitureBack();   // what this film still wants of it is put in anew
      g_places = std::move(places);
      g_wanted = {};
      g_destructions = DestructionSwapsIn(g_places, shown.fps);
      g_destruction_rt.clear();
      Look(LampsIn(g_places));
    }
    g_shown = shown;
  }
  if (g_places.empty() && g_lamps.held().empty() && g_groups.held().empty() &&
      !g_timecycle.held() && g_lamp_presets.held().empty()) return;
  if (!g_wanted.Holds(shown.frame)) {
    g_wanted = RoomsAt(g_places, shown.frame, shown.fps);
    another = true;
  }
  const bool found = Looked();
  if (!may) {
    if (found) GiveLampsBack();   // those of the plugin before, should there be some
    // Each time the film is opened: its lamps may have been switched since, with nothing to look for anew.
    if (g_said || g_look || g_no_lamps || !g_found || g_wanted.lamps.empty()) return;
    if (!StillThere()) {
      g_keys.clear();
      return Look(LampsIn(g_places));
    }
    g_said = true;
    g_found->tree.See(MarksOf);
    SayWhatWouldBe();
    return;
  }
  ++g_ticks;
  if (!g_wanted.insides.empty()) {
    if (another) {
      for (const InsideSeen& one : g_wanted.insides) KeepFurniture(one);
    } else if (g_ticks % kInsideEvery == 0) {
      KeepFurniture(g_wanted.insides[g_turn++ % g_wanted.insides.size()]);
    }
  }
  if (another || (g_group_queue.empty() && g_ticks % kGroupsEvery == 0 && (g_wanted.has_map_groups || !g_groups.held().empty()))) {
    KeepMapGroups(another);
  } else if (!g_group_queue.empty() && g_ticks % 4 == 0) {
    DrainMapGroups(false);
  }
  if (another || (g_ticks % kTimecycleEvery == 0 && (g_wanted.has_timecycle || g_timecycle.held()))) {
    KeepTimecycle();
  }
  if (another || (g_ticks % kLampPresetsEvery == 0 && (!g_wanted.lamp_presets.empty() || !g_lamp_presets.held().empty()))) {
    KeepLampPresets();
  }
  // Nothing is switched while they are gone through: those behind would be on, and those before off.
  if (!g_found || g_look) return;
  if (!StillThere()) {
    g_keys.clear();
    return Look(LampsIn(g_places));
  }
  const bool switched = g_switched_again < kMostSwitchedAgain && g_found->tree.SeeNext(MarksOf);
  if (switched && ++g_switched_again == kMostSwitchedAgain) log::Line("rooms: the game switches the film's lamps again and again: they are left to it");
  if (!another && !found && !switched) return;
  g_found->tree.See(MarksOf);
  Tell(g_lamps.Film(g_wanted.lamps, &g_found->tree));
}

void StepDestructions(double frame, int fps, bool runs, const std::vector<WorldBlast>& recorded_blasts, std::vector<Puff>* puffs) {
  if (!g_allowed.load() || !g_switch_groups.load() || g_destructions.empty()) return;
  const int safe_fps = std::max(1, fps);
  constexpr double kSmokeLingerSec = 20.0;
  constexpr int kDestructionPuffBase = 2000000;

  // Resolve world bounding boxes for all destruction groups once via place_state::BoxesOf.
  std::vector<uint64_t> need_boxes;
  for (const DestructionSwap& sw : g_destructions) {
    if (!g_destruction_rt[sw.group].has_box) need_boxes.push_back(sw.group);
  }
  if (!need_boxes.empty()) {
    if (const auto* boxes = place_state::BoxesOf(need_boxes)) {
      for (const uint64_t key : need_boxes) {
        const auto it = boxes->find(key);
        if (it == boxes->end() || it->second.empty()) continue;
        // Merge boxes of the group into one enclosing PieceBox.
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
        for (const PieceBox& b : it->second) {
          for (int c = 0; c < 3; ++c) {
            lo[c] = std::min(lo[c], b.middle[c] - b.half[c]);
            hi[c] = std::max(hi[c], b.middle[c] + b.half[c]);
          }
        }
        PieceBox merged;
        for (int c = 0; c < 3; ++c) {
          merged.middle[c] = 0.5f * (lo[c] + hi[c]);
          merged.half[c] = 0.5f * (hi[c] - lo[c]);
        }
        g_destruction_rt[key].box = merged;
        g_destruction_rt[key].has_box = true;
      }
    }
  }

  for (size_t idx = 0; idx < g_destructions.size(); ++idx) {
    const DestructionSwap& sw = g_destructions[idx];
    DestructionRuntime& rt = g_destruction_rt[sw.group];
    if (!rt.has_box) continue;

    // Reset fired stages and cached rigs on rewind before start_frame.
    if (frame < static_cast<double>(sw.start_frame)) {
      rt.fired_stages = 0;
      rt.rigs.clear();
      rt.non_fracture.clear();
      continue;
    }

    const double span = std::max(1.0, static_cast<double>(sw.end_frame - sw.start_frame));
    const double u = (frame - static_cast<double>(sw.start_frame)) / span;
    const double since_start = (frame - static_cast<double>(sw.start_frame)) / safe_fps;
    const double since_end = (frame - static_cast<double>(sw.end_frame)) / safe_fps;

    const float base_z = rt.box.middle[2] - rt.box.half[2];
    const float height = std::max(4.0f, rt.box.half[2] * 2.0f);
    const natives::Vec3 game_base{rt.box.middle[0], rt.box.middle[1], base_z + 1.5f};
    float dir_base[3] = {};
    game::FromGame(game_base, dir_base);

    // 1. Rising dark explosion smoke column during collapse and lingering over rubble skyline.
    if (puffs && since_start >= 0.10 && since_end <= kSmokeLingerSec) {
      Puff smoke;
      smoke.key = kDestructionPuffBase + static_cast<int>(idx) * 4;
      smoke.kind = PuffKind::FireSmokePlume;
      std::copy_n(dir_base, 3, smoke.at);
      smoke.scale = since_end <= 0.0 ? 3.2f : 2.3f;
      puffs->push_back(smoke);
      if (u >= 0.18 && u <= 1.05) {
        Puff upper = smoke;
        upper.key = kDestructionPuffBase + static_cast<int>(idx) * 4 + 1;
        upper.at[1] = dir_base[1] + height * 0.35f;
        upper.scale = 2.6f;
        puffs->push_back(upper);
      }
    }

    // 2. Fireball bursts (silent so recorded mission audio stays exact) when playing forward without recorded blasts.
    if (runs && u >= 0.0 && u <= 1.05) {
      const bool has_recorded_blast = std::any_of(recorded_blasts.begin(), recorded_blasts.end(), [&](const WorldBlast& b) {
        const double dt = std::fabs(b.frame - static_cast<double>(sw.start_frame)) / safe_fps;
        if (dt > 2.5) return false;
        const float d = std::hypot(b.at[0] - dir_base[0], b.at[1] - dir_base[1], b.at[2] - dir_base[2]);
        return d < 35.0f;
      });
      if (!has_recorded_blast) {
        using natives::Args;
        if ((rt.fired_stages & 1u) == 0u) {
          rt.fired_stages |= 1u;
          // Primary base fireball (kind 7 = large fiery building blast with sparks and dark smoke).
          natives::Call(kAddExplosion, Args().V(game_base).I(7).F(2.5f).B(false).B(false).F(0.0f));
        }
        if (u >= 0.20 && (rt.fired_stages & 2u) == 0u) {
          rt.fired_stages |= 2u;
          // Secondary upper mast detonation + lingering base fireball.
          const natives::Vec3 game_upper{rt.box.middle[0], rt.box.middle[1], base_z + height * 0.62f};
          natives::Call(kAddExplosion, Args().V(game_upper).I(4).F(1.7f).B(false).B(false).F(0.0f));
          natives::Call(kAddExplosion, Args().V(natives::Vec3{rt.box.middle[0], rt.box.middle[1], base_z + 3.5f}).I(7).F(1.8f).B(false).B(false).F(0.0f));
        }
      }
    }

    // 3. Deterministic, scrub-safe fracture skeleton collapse on the destruction group's rigged CObjects.
    if (frame <= static_cast<double>(sw.end_frame)) {
      std::vector<pools::Near> nearby;
      if (pools::Around(pools::Kind::Objects, dir_base, 10.0f, &nearby, nullptr, 64)) {
        static std::vector<BodyBone> pose;
        for (const pools::Near& one : nearby) {
          if (one.number == 0 || rt.non_fracture.count(one.number) != 0) continue;
          auto rig_it = rt.rigs.find(one.number);
          std::shared_ptr<body_rig::Rig> rig;
          if (rig_it != rt.rigs.end() && rig_it->second && body_rig::Still(*rig_it->second)) {
            rig = rig_it->second;
          } else {
            natives::Entity ent = one.entity;
            if (!ent.valid() && !pools::ReferenceOfNumber(one.number, true, &ent)) continue;
            auto fresh = std::make_shared<body_rig::Rig>();
            std::string why;
            if (!body_rig::ReadObject(ent, fresh.get(), &why)) continue;   // skeleton may still be streaming in; retry next tick
            if (fresh->bones() < 10) {
              rt.non_fracture.insert(one.number);
              continue;
            }
            rt.rigs[one.number] = fresh;
            rig = std::move(fresh);
          }
          if (!rig || !rig->skeleton || rig->bones() < 10) continue;
          CollapseFracturePose(rig->rest.data(), rig->parents.data(), rig->bones(), static_cast<float>(u),
                               sw.group ^ (one.model * 0x9E3779B97F4A7C15ull), height, &pose);
          poser::WriteSkeletonPose(rig->skeleton, pose.data(), rig->rest.data(), pose.size());
        }
      }
    } else if (!rt.rigs.empty()) {
      rt.rigs.clear();
      rt.non_fracture.clear();
    }
  }
}

void GiveBack(const char* why) {
  const size_t held = g_furniture.held().size();
  GiveFurnitureBack();
  const size_t lamps = GiveLampsBack(), lamps_left = g_lamps.held().size(), left = g_furniture.held().size();
  const size_t groups = GiveMapGroupsBack(), groups_left = g_groups.held().size();
  const size_t tc_back = GiveTimecycleBack() ? 1 : 0, tc_left = g_timecycle.held() ? 1 : 0;
  const size_t presets = GiveLampPresetsBack(), presets_left = g_lamp_presets.held().size();
  if (lamps + (held - left) + groups + tc_back + presets > 0) {
    log::Line("rooms: %zu kinds of lamps, %zu sets of furniture, %zu map groups, %zu timecycle and %zu lamp presets are as they were before the film: %s",
              lamps, held - left, groups, tc_back, presets, why);
  }
  if (lamps_left + left + groups_left + tc_left + presets_left > 0) {
    log::Line("rooms: %zu kinds of lamps, %zu sets of furniture, %zu map groups, %zu timecycle and %zu lamp presets are not yet as they were before the film, and are asked for again: %s",
              lamps_left, left, groups_left, tc_left, presets_left, why);
  }
  g_lamps_left = lamps_left > 0;
  g_shown = {};
  g_places.clear();
  g_wanted = {};
  g_destructions.clear();
  g_destruction_rt.clear();
  if (g_look) g_keys.clear();   // what was found before is not of these
  g_look.reset();
}

void Left(LeftGame* left) {
  for (const auto& [key, held] : g_lamps.held()) {
    left->lamps.push_back({static_cast<uint32_t>(key >> 32), static_cast<uint32_t>(key), held.was, held.told});
  }
  for (const auto& [which, held] : g_furniture.held()) left->furniture.push_back({which.first, which.second, held.was, held.how});
  for (const auto& [key, held] : g_groups.held()) left->map_groups.push_back({key, held.was, held.told});
}

void GiveBackLeft(const LeftGame& left) {
  for (const LeftFurniture& one : left.furniture) g_furniture.Left(one.inside, one.set, one.was, one.how);
  GiveFurnitureBack();
  for (const LeftMapGroup& one : left.map_groups) g_groups.Left(one.key, one.was, one.told);
  GiveMapGroupsBack();
  for (const LeftLamps& one : left.lamps) g_lamps.Left(LampKey(one.place, one.kind), {one.was, one.told});
  g_lamps_left = !left.lamps.empty();
  if (g_lamps_left) Look({});
}

static void AskForFurnitureAgain() {
  const bool all = g_places.empty();   // else a film has the rest
  if (!g_furniture_again.Due(Seconds())) return;
  const size_t held = g_furniture.held().size();
  if (!g_furniture.insides(!all).empty()) AskForFurniture(all, true);
  if (g_furniture.held().size() < held) log::Line("rooms: %zu more sets of furniture are as they were before the film", held - g_furniture.held().size());
  if (g_furniture.insides(!all).empty()) return g_furniture_again.Stop();
  if (!g_furniture_again.on()) log::Line("rooms: the game keeps furniture as the film had it in %zu insides: the next film or plugin gives it back", g_furniture.insides(!all).size());
}

void Step(float) {
  if (g_places.empty() && !g_furniture_again.on() && g_groups.held().empty() &&
      !g_timecycle.held() && g_lamp_presets.held().empty() && g_lamps.held().empty() && !g_lamps_left) {
    return;
  }
  AskForFurnitureAgain();
  if (g_places.empty() && !g_groups.held().empty()) {
    static int group_ticks = 0;
    if (++group_ticks % 15 == 0) {
      const size_t back = GiveMapGroupsBack();
      if (back > 0) log::Line("rooms: %zu more map groups are as they were before the film", back);
    }
  }
  if (g_places.empty() && g_timecycle.held()) {
    static int tc_ticks = 0;
    if (++tc_ticks % 15 == 0) {
      if (GiveTimecycleBack()) log::Line("rooms: timecycle modifier is as it was before the film");
    }
  }
  if (g_places.empty() && !g_lamp_presets.held().empty()) {
    static int preset_ticks = 0;
    if (++preset_ticks % 30 == 0) {
      const size_t back = GiveLampPresetsBack();
      if (back > 0) log::Line("rooms: %zu more lamp presets are as they were before the film", back);
    }
  }
  if (g_lamps.held().empty()) g_lamps_left = false;
  if (!g_lamps_left || !g_places.empty()) return;   // with a film open Keep does it
  if (!g_no_lamps) Look({});   // the film that was open for a moment took the look along, or they are to be looked at once more
  Looked();
  if (g_look && !g_no_lamps) return;
  g_lamps_left = false;
  if (GiveLampsBack() > 0) log::Line("rooms: the lamps that were still switched are as they were");
  if (!g_lamps.held().empty()) log::Line("rooms: %zu kinds of lamps stay as they are: some of them are on and some off, or they cannot be read", g_lamps.held().size());
}

}  // namespace gta6d::film_rooms
