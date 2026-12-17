#include "plugin/scenes.h"

#include <windows.h>

#include <string_view>
#include <unordered_map>

#include "plugin/game.h"
#include "plugin/log.h"

namespace gta6d::scenes {
namespace {

using natives::Args;
using natives::Call;

constexpr uint64_t kClearPedTasks = 0xE9500D321E10C3EDull;                // (ped, bool, bool)
constexpr uint64_t kTaskStartScenarioInPlaceHash = 0xEDD6EAB0ADB4ABC9ull;  // (ped, hash, int, bool enter, uint, float, bool)
// (ped, hash, place, heading, int, bool, bool warp, uint, float, bool)
constexpr uint64_t kTaskStartScenarioAtPosition = 0xCB50C32EB2E09E03ull;
constexpr uint64_t kIsPedActiveInScenario = 0x7D37D33C55ECA06Bull;         // (ped, bool)
// Whether a ped has a scenario's task, on its way in or in it: as Kerosene's lab reads them (src/lab.cpp).
constexpr uint64_t kIsPedUsingAnyScenario = 0x7F07AEBCA854B5CFull;         // (ped, bool)
constexpr uint64_t kPedHasUseScenarioTask = 0x37863328D6A1C331ull;         // (ped)
constexpr uint64_t kTaskStandStill = 0x126CE6A66E641EC1ull;                // (ped, int ms; -1 for good)

std::vector<Scene> g_scenes;
std::unordered_map<std::string, uint32_t> g_by_path;
std::unordered_map<uint32_t, std::string> g_names;
std::vector<Duo> g_duos;

// The list as it came inside the plugin's file (src/ui/assets.rc).
std::string_view PackedList(const wchar_t* name = L"SCENES") {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&g_scenes), &own)) {
    return {};
  }
  const HRSRC found = FindResourceW(own, name, MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return {};
  return std::string_view(static_cast<const char*>(bytes), SizeofResource(own, found));
}

}  // namespace

void Init() {
  g_scenes = ParseScenes(PackedList());
  g_by_path.clear();
  g_names.clear();
  for (const Scene& scene : g_scenes) {
    g_by_path.emplace(scene.path, scene.hash);
    g_names.emplace(scene.hash, scene.name);
  }
  g_duos = ResolveDuos(ParseDuos(PackedList(L"DUOS")), g_scenes);
  log::Line("scenes: %zu listed, %zu pairs for two", g_scenes.size(), g_duos.size());
}

const std::vector<Scene>& All() { return g_scenes; }
const std::vector<Duo>& Duos() { return g_duos; }

uint32_t HashOf(const std::string& path) {
  const auto found = g_by_path.find(path);
  return found == g_by_path.end() ? 0 : found->second;
}

const std::string& NameOf(uint32_t scenario) {
  static const std::string kNone;
  const auto found = g_names.find(scenario);
  return found == g_names.end() ? kNone : found->second;
}

void PlayAt(const natives::Entity& ped, uint32_t scenario, const float place[3], float heading) {
  if (!ped.valid() || !scenario) return;
  Call(kClearPedTasks, Args().E(ped).B(true).B(false));
  // Put there at once (the seventh), for as long as it is not stopped.
  Call(kTaskStartScenarioAtPosition,
       Args().E(ped).U(scenario).V(game::ToGame(place)).F(heading).I(-1).B(false).B(true).U(0).F(-1.0f).B(false));
}

void Play(const natives::Entity& ped, uint32_t scenario, bool enter) {
  if (!ped.valid() || !scenario) return;
  Call(kClearPedTasks, Args().E(ped).B(true).B(false));
  // For as long as it is not stopped (-1), with the scenario's way in played first or not.
  Call(kTaskStartScenarioInPlaceHash, Args().E(ped).U(scenario).I(-1).B(enter).U(0).F(-1.0f).B(false));
}

void Stop(const natives::Entity& ped) {
  if (!ped.valid()) return;
  Call(kClearPedTasks, Args().E(ped).B(true).B(false));
  Call(kTaskStandStill, Args().E(ped).I(-1));
}

bool Active(const natives::Entity& ped) {
  return ped.valid() && Call(kIsPedActiveInScenario, Args().E(ped).B(false)).cells[0] != 0;
}

bool HasTask(const natives::Entity& ped) {
  if (!ped.valid()) return false;
  return Call(kPedHasUseScenarioTask, Args().E(ped)).cells[0] != 0 || Call(kIsPedUsingAnyScenario, Args().E(ped).B(false)).cells[0] != 0;
}

}  // namespace gta6d::scenes
