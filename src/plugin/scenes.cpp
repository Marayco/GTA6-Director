#include "plugin/scenes.h"

#include <windows.h>

#include <string_view>
#include <unordered_map>

#include "plugin/log.h"

namespace gta6d::scenes {
namespace {

using natives::Args;
using natives::Call;

constexpr uint64_t kClearPedTasks = 0xE9500D321E10C3EDull;                // (ped, bool, bool)
constexpr uint64_t kTaskStartScenarioInPlaceHash = 0xEDD6EAB0ADB4ABC9ull;  // (ped, hash, int, bool enter, uint, float, bool)
constexpr uint64_t kIsPedActiveInScenario = 0x7D37D33C55ECA06Bull;         // (ped, bool)
constexpr uint64_t kTaskStandStill = 0x126CE6A66E641EC1ull;                // (ped, int ms; -1 for good)

std::vector<Scene> g_scenes;
std::unordered_map<std::string, uint32_t> g_by_path;

// The list as it came inside the plugin's file (src/ui/assets.rc).
std::string_view PackedList() {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&PackedList), &own)) {
    return {};
  }
  const HRSRC found = FindResourceW(own, L"SCENES", MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return {};
  return std::string_view(static_cast<const char*>(bytes), SizeofResource(own, found));
}

}  // namespace

void Init() {
  g_scenes = ParseScenes(PackedList());
  g_by_path.clear();
  for (const Scene& scene : g_scenes) g_by_path.emplace(scene.path, scene.hash);
  log::Line("scenes: %zu listed", g_scenes.size());
}

const std::vector<Scene>& All() { return g_scenes; }

uint32_t HashOf(const std::string& path) {
  const auto found = g_by_path.find(path);
  return found == g_by_path.end() ? 0 : found->second;
}

void Play(const natives::Entity& ped, uint32_t scenario) {
  if (!ped.valid() || !scenario) return;
  Call(kClearPedTasks, Args().E(ped).B(true).B(false));
  // For as long as it is not stopped (-1), with the scenario's way in played first.
  Call(kTaskStartScenarioInPlaceHash, Args().E(ped).U(scenario).I(-1).B(true).U(0).F(-1.0f).B(false));
}

void Stop(const natives::Entity& ped) {
  if (!ped.valid()) return;
  Call(kClearPedTasks, Args().E(ped).B(true).B(false));
  Call(kTaskStandStill, Args().E(ped).I(-1));
}

bool Active(const natives::Entity& ped) {
  return ped.valid() && Call(kIsPedActiveInScenario, Args().E(ped).B(false)).cells[0] != 0;
}

}  // namespace gta6d::scenes
