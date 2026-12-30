#include "plugin/film_rooms.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <utility>

#include <kinhook/core/memory.hpp>

#include "core/film_rooms.h"
#include "core/lamp_state.h"
#include "core/world_doors.h"
#include "plugin/game_image.h"
#include "plugin/insides.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/place_state.h"

namespace gta6d::film_rooms {
namespace {

using kinhook::memory::ReadSafe;

constexpr uint64_t kLampsOfAKind = 0xB8D9D4CC1D4995AA, kFurnitureOn = 0xEE3128C6E8B2F554, kFurnitureOff = 0xF85AE000CC47E5D3;
constexpr uint64_t kMapGroupOn = 0x85651925A68983A5ull, kMapGroupOff = 0x4BFEB469A5C1A308ull;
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
void Tell(const std::vector<MapGroupTold>& calls) {
  for (const MapGroupTold& one : calls) {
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
void Tell(const std::vector<LampPresetTold>& calls) {
  for (const LampPresetTold& one : calls) {
    if (one.clear) {
      natives::Call(kClearLampPreset, natives::Args().U(one.target));
      if (g_notes++ < kMostNotes) log::Line("rooms: lamp preset of 0x%08x cleared", one.target);
    } else {
      natives::Call(kSetLampPreset, natives::Args().U(one.target).U(one.preset));
      if (g_notes++ < kMostNotes) log::Line("rooms: lamp preset of 0x%08x set to 0x%08x", one.target, one.preset);
    }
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

// Switching IPL map groups via kMapGroupOn/kMapGroupOff triggers a 60-130 s synchronous streaming barrier in GTA VI
// that freezes the script thread ("Game loading/paused"). Keep interior lamps, furniture/entity sets, timecycles,
// and bank red-alarm lamp presets active, while disabling live IPL map-group toggles.
constexpr bool kSwitchMapGroupsLive = false;

void DrainMapGroups() {
  if constexpr (!kSwitchMapGroupsLive) {
    g_group_queue.clear();
    return;
  }
  constexpr size_t kMaxPerBatch = 2;
  if (g_group_queue.empty()) return;
  const size_t n = std::min(kMaxPerBatch, g_group_queue.size());
  std::vector<MapGroupTold> batch(g_group_queue.begin(), g_group_queue.begin() + static_cast<ptrdiff_t>(n));
  g_group_queue.erase(g_group_queue.begin(), g_group_queue.begin() + static_cast<ptrdiff_t>(n));
  Tell(batch);
}

void KeepMapGroups() {
  if constexpr (!kMapGroupsAsRecorded || !kSwitchMapGroupsLive) return;
  if (!g_wanted.has_map_groups && g_groups.held().empty()) return;
  std::vector<MapGroup> now;
  if (!place_state::ReadGroupsNow(&now)) return;
  const std::vector<MapGroupTold> calls = g_groups.Film(g_wanted.has_map_groups, g_wanted.map_groups_on, now);
  for (const MapGroupTold& one : calls) {
    auto it = std::find_if(g_group_queue.begin(), g_group_queue.end(), [&](const MapGroupTold& q) { return q.key == one.key; });
    if (it != g_group_queue.end()) it->on = one.on;
    else g_group_queue.push_back(one);
  }
  DrainMapGroups();
}

size_t GiveMapGroupsBack() {
  g_group_queue.clear();
  if constexpr (!kSwitchMapGroupsLive) {
    g_groups.Forget();
    return 0;
  }
  if (g_groups.held().empty()) return 0;
  std::vector<MapGroup> now;
  if (!place_state::ReadGroupsNow(&now)) return 0;
  const size_t before = g_groups.held().size();
  Tell(g_groups.Back(now));
  if (place_state::ReadGroupsNow(&now)) g_groups.Back(now);
  return before - g_groups.held().size();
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

void KeepLampPresets() {
  if (g_wanted.lamp_presets.empty() && g_lamp_presets.held().empty()) return;
  std::map<uint32_t, uint32_t> now;
  if (!place_state::ReadLampPresetsNow(&now)) return;
  Tell(g_lamp_presets.Film(g_wanted.lamp_presets, now));
}

size_t GiveLampPresetsBack() {
  if (g_lamp_presets.held().empty()) return 0;
  std::map<uint32_t, uint32_t> now;
  if (!place_state::ReadLampPresetsNow(&now)) return 0;
  const size_t before = g_lamp_presets.held().size();
  Tell(g_lamp_presets.Back(now));
  if (place_state::ReadLampPresetsNow(&now)) g_lamp_presets.Back(now);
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
  if (another || (g_ticks % kGroupsEvery == 0 && (g_wanted.has_map_groups || !g_groups.held().empty()))) {
    KeepMapGroups();
  } else if (!g_group_queue.empty() && g_ticks % 4 == 0) {
    DrainMapGroups();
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
