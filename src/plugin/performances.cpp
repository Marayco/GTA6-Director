#include "plugin/performances.h"

#include <windows.h>

#include <map>
#include <string_view>
#include <unordered_map>

#include "plugin/actors.h"
#include "plugin/clip_player.h"
#include "plugin/game.h"
#include "plugin/log.h"

namespace gta6d::performances {
namespace {

// As plugin/scenes.cpp clears a scene: whatever the ped plays ends at once, and what a clip put in its hands goes.
constexpr uint64_t kClearPedTasksImmediately = 0x834CDF67555CB075ull;   // (ped, false, false)
// CLEAR_PED_SECONDARY_TASK (build 1.0.2.1 0x44F75D0): clears secondary task tree only, leaving walks and seats intact.
constexpr uint64_t kClearPedSecondaryTask = 0x06DF28F8E8931309ull;      // (ped)

// A dictionary not asked for in this long is let go (REMOVE_ANIM_DICT): the film's are asked for every tick.
constexpr ULONGLONG kKeepFor = 20000;
// A dictionary asked for and not in memory is asked again after this long.
constexpr ULONGLONG kAskAgain = 1000;

std::vector<GamePerformance> g_list;
std::unordered_map<std::string, size_t> g_by_path;

struct Turns {
  const GamePerformance* front = nullptr;
  const GamePerformance* back = nullptr;
};
std::unordered_map<std::string, Turns> g_turns;

struct Held {
  ULONGLONG wanted = 0;    // when something last asked for it
  ULONGLONG asked = 0;     // when the game was last asked to load it
  bool loaded = false;
};
std::map<uint32_t, Held> g_dicts;

std::string_view PackedList() {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&g_list), &own)) {
    return {};
  }
  const HRSRC found = FindResourceW(own, L"PERFORMANCES", MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return {};
  return std::string_view(static_cast<const char*>(bytes), SizeofResource(own, found));
}

}  // namespace

void Init() {
  g_list = ParsePerformances(PackedList());
  g_by_path.clear();
  g_turns.clear();
  for (size_t i = 0; i < g_list.size(); ++i) {
    const auto& one = g_list[i];
    g_by_path.emplace(one.path, i);
    if (one.clip == "flip_to_front") g_turns[one.dict].front = &one;
    if (one.clip == "flip_to_back") g_turns[one.dict].back = &one;
  }
  log::Line("performances: %zu listed", g_list.size());
}

const std::vector<GamePerformance>& All() { return g_list; }

const GamePerformance* Find(const std::string& path) {
  const auto found = g_by_path.find(path);
  return found == g_by_path.end() ? nullptr : &g_list[found->second];
}

const GamePerformance* OtherTurn(const GamePerformance& performance) {
  const auto found = g_turns.find(performance.dict);
  if (found == g_turns.end()) return nullptr;
  return performance.clip == "flip_to_front" ? found->second.back : found->second.front;
}

bool Ready(const GamePerformance& performance) {
  const uint32_t dict = clip_player::Joaat(performance.dict);
  const ULONGLONG now = GetTickCount64();
  Held& held = g_dicts[dict];
  held.wanted = now;
  if (held.loaded) return true;
  // Asked for once even when the game has it in memory already: Tidy lets it go again (REMOVE_ANIM_DICT), and a
  // let-go never asked for would take away the game's own hold on it.
  if (held.asked == 0) {
    clip_player::RequestDict(dict);
    log::Line("performances: \"%s\" asked for", performance.dict.c_str());
    held.asked = now;
  }
  held.loaded = clip_player::DictLoaded(dict);
  if (held.loaded) {
    log::Line("performances: \"%s\" is in memory after %llu ms", performance.dict.c_str(), now - held.asked);
    return true;
  }
  if (now - held.asked >= kAskAgain) {
    clip_player::RequestDict(dict);
    held.asked = now;
  }
  return false;
}

void Tidy() {
  const ULONGLONG now = GetTickCount64();
  for (auto it = g_dicts.begin(); it != g_dicts.end();) {
    if (now - it->second.wanted < kKeepFor) {
      ++it;
      continue;
    }
    clip_player::RemoveDict(it->first);
    it = g_dicts.erase(it);
  }
}

bool Start(const natives::Entity& ped, const GamePerformance& performance, const Play& play, std::string* why) {
  clip_player::ClipAsk ask;
  ask.dict = clip_player::Joaat(performance.dict);
  ask.clip = clip_player::Joaat(performance.clip);
  ask.phase = static_cast<float>(play.phase);
  ask.rate = play.rate;
  ask.blend_in = play.blend_in;
  // Its start at the mark: the body's origin is the feet's height and the ped's middle over it (actors::FeetBelow),
  // turned to the mark's heading (the game's heading in degrees is the director's in radians, the same way round).
  const float origin[3] = {play.feet[0], play.feet[1] + actors::FeetBelow(), play.feet[2]};
  const natives::Vec3 at = game::ToGame(origin);
  ask.anchored = !play.where_it_is && !play.upper_body;
  if (ask.anchored) {
    ask.place[0] = at.x;
    ask.place[1] = at.y;
    ask.place[2] = at.z;
    ask.rotation[2] = play.heading * 57.2957795f;
  }
  // Looped, or held on its last moment: told with neither, the game ends the clip at once (plugin/clip_player.h).
  ask.flags |= ClipFlagsFor(play.loops);
  if (play.upper_body) {
    ask.flags2 |= clip_player::kSecondaryUpperFlags2;
    ask.filter = clip_player::kUpperBodyFilter;
    ask.blend_out = clip_player::kUpperBodyBlendOut;
  } else {
    game::Freeze(ped, false);   // frozen, it plays nothing
  }
  return clip_player::Play(ped, ask, why);
}

void Stop(const natives::Entity& ped) { natives::Call(kClearPedTasksImmediately, natives::Args().E(ped).B(false).B(false)); }

void StopUpperBody(const natives::Entity& ped) { natives::Call(kClearPedSecondaryTask, natives::Args().E(ped)); }

}  // namespace gta6d::performances
