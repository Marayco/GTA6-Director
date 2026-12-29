#include "plugin/health.h"

#include <windows.h>
#include <psapi.h>

#include <cwctype>

#include <kinhook/core/memory.hpp>

#include "core/health.h"
#include "core/protocol.h"
#include "core/switched_off.h"
#include "core/text_file.h"
#include "plugin/body_capture.h"
#include "plugin/body_cloth.h"
#include "plugin/bones.h"
#include "plugin/director.h"
#include "plugin/faces.h"
#include "plugin/free_camera.h"
#include "plugin/game_audio.h"
#include "plugin/game_image.h"
#include "plugin/game_input.h"
#include "plugin/gamepad.h"
#include "plugin/interface_layer.h"
#include "plugin/log.h"
#include "plugin/looks.h"
#include "plugin/memory_watch.h"
#include "plugin/mission.h"
#include "plugin/mod_shop.h"
#include "plugin/native_cursor.h"
#include "plugin/natives.h"
#include "plugin/notices.h"
#include "plugin/overlay.h"
#include "plugin/physics_rest.h"
#include "plugin/population.h"
#include "plugin/poser.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"
#include "plugin/steering.h"
#include "plugin/studio_lights.h"
#include "plugin/switched_off.h"
#include "plugin/wardrobe.h"

namespace gta6d::health {
namespace {

using protocol::Reply;

constexpr uint32_t kFilmWaitMs = 1500;   // for the film's lock: an editor that stands has it for good
constexpr size_t kLogLine = 900;         // characters of module names in a line of the log

std::wstring PathOf(HMODULE module) {
  wchar_t path[MAX_PATH * 4] = {};
  GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
  return path;
}

std::string NameOf(const std::wstring& path) {
  const size_t slash = path.find_last_of(L'\\');
  return NarrowText(slash == std::wstring::npos ? path : path.substr(slash + 1));
}

HMODULE ModuleAt(uintptr_t address) {
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(address), &module)) {
    return nullptr;
  }
  return module;
}

std::string ModuleNameAt(uintptr_t address) {
  const HMODULE module = ModuleAt(address);
  return module ? NameOf(PathOf(module)) : std::string();
}

Part Natives() {
  Part part{part::kNatives, natives::Count() ? Is::Works : Is::Off};
  if (!natives::Count()) {
    part.why = "none of the game's natives was found";
    return part;
  }
  part.why = std::to_string(natives::Count()) + " bound";
  if (const uint32_t faults = natives::Faults()) {
    char last[32];
    std::snprintf(last, sizeof last, "%016llX", static_cast<unsigned long long>(natives::LastFaulted()));
    part.why += ", " + std::to_string(faults) + " calls faulted, the last " + last;
  }
  return part;
}

Part Simple(const char* name, bool works, const std::string& problem) {
  return {name, !problem.empty() ? Is::Off : works ? Is::Works : Is::NotTried, problem, {}};
}

Part Movement() {
  const body_capture::State now = body_capture::Get();
  Part part = Simple(part::kMovement, now.on || now.tracks > 0, now.why);
  if (!now.allowed && part.is != Is::Off) {
    part.is = Is::Off;
    part.why = "it is switched off";
  }
  return part;
}

Part StudioLights() {
  const studio_lights::State now = studio_lights::Get();
  Part part{part::kLights, now.offered ? Is::Works : Is::Off, now.why};
  if (!now.offered && now.why.empty()) part.why = switched_off::Is(SwitchedPart::StudioLights) ? "they are switched off" : "the game does not offer what they need";
  if (!now.missing.empty()) part.why += (part.why.empty() ? "" : "; ") + ("the game has no preset " + now.missing);
  return part;
}

std::vector<Part> Parts(bool film_free) {
  std::vector<Part> parts;
  parts.push_back(Natives());
  parts.push_back(script_tick::Health());
  if (film_free) {
    const overlay::State now = overlay::Get();
    Part part = Simple(part::kPicture, now.hooked && now.bound, now.problem);
    if (part.is != Is::Off && !now.hooked) {
      part.is = Is::Off;
      part.why = "the host's pictures do not go through the plugin";
    } else if (part.is == Is::NotTried) {
      part.why = "no picture was shown yet";
    }
    if (now.editor_faults) part.why += (part.why.empty() ? "" : "; ") + ("the editor was made again " + std::to_string(now.editor_faults) + " times after a fault");
    parts.push_back(part);
  } else {
    parts.push_back({part::kPicture, Is::Off, "the editor stands: its film has been in use for over a second", {}});
  }
  const overlay::GradeNow grade = overlay::GetGrade();
  parts.push_back(Simple(part::kLook, grade.frames > 0, grade.problem));
  {
    Part part = Simple(part::kOverlays, false, overlay::OverlaysProblem());
    if (part.is == Is::NotTried) part.why = "or tried without a problem";
    parts.push_back(part);
  }
  {
    Part part = Simple(part::kDepth, overlay::DepthLensReady(), log::WhyOff(part::kDepth));
    if (part.is == Is::NotTried) part.why = overlay::WhyNoDepth();
    parts.push_back(part);
  }
  parts.push_back(Simple(part::kInterface, interface_layer::Works(),
                         switched_off::Is(SwitchedPart::Hud) ? "it is switched off" : log::WhyOff(part::kInterface)));
  const game_input::State input = game_input::Get();
  parts.push_back(Simple(part::kInput, input.installed, input.supported ? input.problem : "it needs the game's build 1.0.2.1"));
  const native_cursor::State cursor = native_cursor::Get();
  parts.push_back(Simple(part::kPointer, cursor.hooks, cursor.problem));
  const gamepad::State pad = gamepad::Get();
  {
    Part part = Simple(part::kController, pad.can && pad.connected, pad.problem);
    if (part.is != Is::Off) {
      if (!pad.can) part = {part.name, Is::Off, "the game's own controls cannot be held", {}};
      else if (!pad.connected) part.why = pad.other ? "one is connected that Windows does not offer as an Xbox controller" : "none is connected";
    }
    parts.push_back(part);
  }
  parts.push_back(poser::Health());
  parts.push_back(Movement());
  parts.push_back(bones::Health());
  parts.push_back(body_cloth::Health());
  parts.push_back(faces::Health());
  parts.push_back(looks::Health());
  parts.push_back(wardrobe::Health());
  parts.push_back(mod_shop::Health());
  parts.push_back(steering::Health());
  parts.push_back(StudioLights());
  parts.push_back(spawn::Health());
  parts.push_back(physics_rest::Health());
  const mission::State mission = mission::Get();
  parts.push_back(Simple(part::kMissions, mission.can, mission.problem));
  const notices::State notices = notices::Get();
  parts.push_back({part::kNotices, notices.watching ? Is::Works : Is::NotTried, {}, {}});
  parts.push_back({part::kSound, GameAudioToolThere() ? Is::NotTried : Is::Off,
                   GameAudioToolThere() ? "" : "gta6d.exe is not where the plugin looks for it", {}});
  return parts;
}

std::string World(const director::WorldNow& film, bool film_free) {
  const population::State city = population::Get();
  Reply world;
  world.Str("people_and_traffic", HeldSaid(city.how));
  if (!city.by.empty()) world.Str("by", city.by);
  world.Str("parked_cars", city.parked_cleared ? "cleared away" : "left there");
  if (film_free) {
    char number[16];
    std::snprintf(number, sizeof number, "%.2f", film.hour);
    world.Raw("hour", number);
    world.Bool("clock_runs", film.clock_runs);
    world.Str("weather", film.weather);
    std::snprintf(number, sizeof number, "%.2f", film.wetness);
    world.Raw("wetness", number);
  }
  return world.Done();
}

}  // namespace

std::string Report() {
  const game_image::Image& image = game_image::Get();
  Memory memory;
  memory.read = [](uintptr_t at, void* out, size_t size) { return static_cast<bool>(kinhook::memory::ReadSafe(at, out, size)); };
  memory.module = &ModuleNameAt;
  memory.own = ModuleNameAt(reinterpret_cast<uintptr_t>(&ModuleNameAt));
  memory.game = image.name;

  director::WorldNow film;
  const bool film_free = director::World(&film, kFilmWaitMs);
  std::string parts;
  for (const Part& part : Parts(film_free)) parts += (parts.empty() ? "[" : ",") + PartJson(part, image.base, memory);
  std::string off;
  for (size_t i = 0; i < kSwitchedParts; ++i) {
    const SwitchedPart part = static_cast<SwitchedPart>(i);
    if (switched_off::Is(part)) off += std::string(off.empty() ? "" : ", ") + SwitchedPartName(part);
  }
  const free_camera::State camera = free_camera::Get();
  const script_tick::State tick = script_tick::Get();
  char rate[32];
  std::snprintf(rate, sizeof rate, "%.1f", tick.rate);
  const MemoryNow held = memory_watch::Last();
  return Reply()
      .Bool("ok", true)
      .Raw("parts", parts + "]")
      .Str("switched_off", off)
      .Raw("world", World(film, film_free))
      .Raw("camera", Reply().Bool("on", camera.on).Bool("recording", camera.recording).Done())
      .Bool("scripts_run", tick.hooked && tick.age_ms >= 0 && tick.age_ms < 2000)
      .Raw("ticks_per_second", rate)
      .Str("memory", held.private_bytes ? MemorySaid(held) : "")
      .Done();
}

void SayModules() {
  const std::wstring host = PathOf(nullptr);
  log::Line("host: %s", NarrowText(host).c_str());
  wchar_t windows[MAX_PATH] = {};
  const UINT length = GetWindowsDirectoryW(windows, MAX_PATH);
  HMODULE modules[2048];
  DWORD bytes = 0;
  if (!EnumProcessModules(GetCurrentProcess(), modules, sizeof modules, &bytes)) return;
  std::string line;
  const auto say = [&] {
    if (!line.empty()) log::Line("in the game: %s", line.c_str());
    line.clear();
  };
  const size_t count = bytes / sizeof(HMODULE) < std::size(modules) ? bytes / sizeof(HMODULE) : std::size(modules);
  for (size_t i = 0; i < count; ++i) {
    const std::wstring path = PathOf(modules[i]);
    if (path.empty() || path == host) continue;
    if (length && _wcsnicmp(path.c_str(), windows, length) == 0 && path[length] == L'\\') continue;
    const std::string name = NameOf(path);
    if (line.size() + name.size() > kLogLine) say();
    line += (line.empty() ? "" : ", ") + name;
  }
  say();
}

}  // namespace gta6d::health
