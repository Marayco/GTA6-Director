// GTA6 Director plugin entry point.
//
// DllMain only starts a worker thread. The worker looks for the game's image in the process it
// was loaded into (a compatibility layer that maps the Xbox Series executable), refuses anything
// that is not the supported build, and then serves the command pipe until it is told to unload.
// Unloading always happens from the worker with FreeLibraryAndExitThread, never from DllMain and
// never from another process calling FreeLibrary, so no plugin thread is ever left running in
// freed code.
//
// The same file named gta6director.asi is a plugin of a mod loader (VISE and others load every .asi in
// their plugins folder, some every .dll too). It is in the process before the game is, so it waits for the game first,
// and it leaves the reference the loader holds alone.

#include <windows.h>

#include <atomic>
#include <string>
#include <vector>

#include "core/film_io.h"
#include "core/game_build.h"
#include "core/over_rows.h"
#include "core/plugin_file.h"
#include "core/protocol.h"
#include "plugin/actors.h"
#include "plugin/arms.h"
#include "plugin/blasts.h"
#include "plugin/vehicles.h"
#include "plugin/wheel_feed.h"
#include "plugin/lights.h"
#include "plugin/walker.h"
#include "plugin/cast_list.h"
#include "plugin/commands.h"
#include "plugin/diagnostic.h"
#include "plugin/director.h"
#include "plugin/body_capture.h"
#include "plugin/body_cloth.h"
#include "plugin/face_sync.h"
#include "plugin/faces.h"
#include "plugin/falls.h"
#include "plugin/film_movement.h"
#include "plugin/fly.h"
#include "plugin/frame_order.h"
#include "plugin/free_camera.h"
#include "plugin/game.h"
#include "plugin/game_window.h"
#include "plugin/health.h"
#include "plugin/heat.h"
#include "plugin/hunt.h"
#include "plugin/hang_watch.h"
#include "plugin/game_image.h"
#include "plugin/game_input.h"
#include "plugin/gamepad.h"
#include "plugin/gunshot_audio.h"
#include "plugin/upscale_tap.h"
#include "plugin/interface_draw.h"
#include "plugin/keys.h"
#include "plugin/last_words.h"
#include "plugin/log.h"
#include "plugin/looks.h"
#include "plugin/memory_watch.h"
#include "plugin/wardrobe.h"
#include "plugin/scene_props.h"
#include "plugin/scenery.h"
#include "plugin/scenes.h"
#include "plugin/mission.h"
#include "plugin/mission_launcher.h"
#include "plugin/cinematic_trigger.h"
#include "plugin/natives.h"
#include "plugin/performances.h"
#include "plugin/physics_rest.h"
#include "plugin/place_state.h"
#include "plugin/population.h"
#include "plugin/poser.h"
#include "plugin/props.h"
#include "plugin/notices.h"
#include "plugin/overlay.h"
#include "plugin/parity.h"
#include "plugin/pipe_server.h"
#include "plugin/record.h"
#include "plugin/retro_record.h"
#include "plugin/script_gate.h"
#include "plugin/script_tick.h"
#include "ui/files.h"
#include "plugin/spawn.h"
#include "plugin/studio_lights.h"
#include "plugin/switched_off.h"
#include "plugin/timed_attrs.h"
#include "plugin/update_check.h"
#include "plugin/vise_entry.h"
#include "plugin/weapon_things.h"
#include "plugin/wind.h"
#include "plugin/world_things.h"

namespace {

HMODULE g_self = nullptr;

std::wstring ModuleDirectory(HMODULE module) {
  wchar_t path[MAX_PATH * 2]{};
  const DWORD n = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
  std::wstring full(path, n < std::size(path) ? n : 0);
  const size_t slash = full.find_last_of(L"\\/");
  return slash == std::wstring::npos ? std::wstring(L".") : full.substr(0, slash);
}

// A process that holds no supported game is only entered when it asks for it itself, through its
// own environment. The offline loop test uses this with a stand-in process.
bool ForeignHostAllowed() {
  wchar_t value[8]{};
  const DWORD n = GetEnvironmentVariableW(L"GTA6D_ALLOW_FOREIGN", value, 8);
  return n == 1 && value[0] == L'1';
}

// An unload that does not finish says where it stands. Each step of the way out names itself
// first; a watcher of its own says, every five seconds the unload is still going, which step
// that is.
std::atomic<const char*> g_leaving{"nothing yet"};
HANDLE g_left = nullptr;
HANDLE g_leaving_watch = nullptr;

DWORD WINAPI WatchLeaving(LPVOID) {
  for (unsigned waited = 5; WaitForSingleObject(g_left, 5000) == WAIT_TIMEOUT; waited += 5) {
    gta6d::log::Line("unload: after %u s still at: %s", waited, g_leaving.load(std::memory_order_acquire));
  }
  return 0;
}

void Leaving(const char* step) { g_leaving.store(step, std::memory_order_release); }

// This copy stays for the rest of the game, without a pipe: what it could not take out, beside its own file, for gta6d.
void SayItStays(const std::string& what) {
  wchar_t path[MAX_PATH * 2]{};
  const DWORD n = GetModuleFileNameW(g_self, path, static_cast<DWORD>(std::size(path)));
  if (n == 0 || n >= std::size(path)) return;
  const HANDLE file = CreateFileW((std::wstring(path, n) + gta6d::protocol::kStaysSuffix).c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                                  nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return;
  DWORD written = 0;
  WriteFile(file, what.data(), static_cast<DWORD>(what.size()), &written, nullptr);
  CloseHandle(file);
}

void ForgetItStayed() {
  wchar_t path[MAX_PATH * 2]{};
  const DWORD n = GetModuleFileNameW(g_self, path, static_cast<DWORD>(std::size(path)));
  if (n > 0 && n < std::size(path)) DeleteFileW((std::wstring(path, n) + gta6d::protocol::kStaysSuffix).c_str());
}

// The offline loop test makes a start as slow as one with little memory free (up to 22 s, seen), in its stand-in only.
DWORD ForeignStartDelay() {
  wchar_t value[8]{};
  const DWORD n = GetEnvironmentVariableW(L"GTA6D_START_DELAY_MS", value, 8);
  const unsigned long ms = n > 0 && n < 8 ? wcstoul(value, nullptr, 10) : 0;
  return ms < 30000 ? ms : 30000;
}

void StartWatchingTheWayOut() {
  g_left = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (g_left) g_leaving_watch = CreateThread(nullptr, 0, &WatchLeaving, nullptr, 0, nullptr);
}

void StopWatchingTheWayOut() {
  if (g_left) SetEvent(g_left);
  if (g_leaving_watch) {
    WaitForSingleObject(g_leaving_watch, INFINITE);
    CloseHandle(g_leaving_watch);
    g_leaving_watch = nullptr;
  }
  if (g_left) {
    CloseHandle(g_left);
    g_left = nullptr;
  }
}

// Loaded by a mod loader: any file but a copy the launcher's tool made (core/plugin_file.h).
bool LoadedAsMod() {
  wchar_t path[MAX_PATH * 2]{};
  const DWORD n = GetModuleFileNameW(g_self, path, static_cast<DWORD>(std::size(path)));
  return n > 0 && n < std::size(path) && gta6d::IsLoadedAsMod({path, n});
}

// A mod loader starts its plugins with the program that runs the game: the game's image is mapped later, and its window
// comes after that. A process that never gets a game (a launcher of the same name) is left waiting, at no cost.
constexpr DWORD kGameLookMs = 500;
constexpr DWORD kGameSettleMs = 3000;   // from the window to the first hook

void WaitForTheGame() {
  gta6d::game_image::Image image;
  if (gta6d::game_image::Find(&image) && gta6d::game_window::Found()) return;
  gta6d::log::Line("loaded by a mod loader: waiting for the game");
  while (!gta6d::game_image::Find(&image)) Sleep(kGameLookMs);
  while (!gta6d::game_window::Found()) Sleep(kGameLookMs);
  Sleep(kGameSettleMs);
}

// As a mod loader's plugin this is in the game from its start. A Direct3D 12 device made while the game still builds its
// shaders can stop it for good, so nothing that draws comes in before the game's scripts run (VISE waits for the same).
constexpr DWORD kDrawSettleMs = 2000;
constexpr uint64_t kNoScriptsMs = 300000;   // another mod keeps the script function, as the log says

void WaitForItsScripts() {
  using namespace gta6d;
  const uint64_t began = GetTickCount64();
  while (script_tick::Get().ticks == 0) {
    std::string error;
    if (!script_tick::Get().hooked && !script_tick::Install(&error) && GetTickCount64() - began > kNoScriptsMs) break;
    Sleep(kGameLookMs);
  }
  Sleep(kDrawSettleMs);
}

// Where the logs go: beside the plugin. As a mod loader's plugin, into the folder of that name in the loader's, where the
// rest of Director is; VISE may load a copy out of a folder of its own.
std::wstring LogFolder(bool as_mod) {
  std::wstring folder = ModuleDirectory(g_self);
  if (!as_mod) return folder;
  const std::wstring copies = L"\\.vise-hot";
  if (folder.size() > copies.size() && _wcsicmp(folder.c_str() + folder.size() - copies.size(), copies.c_str()) == 0) {
    folder.resize(folder.size() - copies.size());
  }
  const std::wstring own = folder + L"\\gta6director";
  const DWORD there = GetFileAttributesW(own.c_str());
  return there != INVALID_FILE_ATTRIBUTES && (there & FILE_ATTRIBUTE_DIRECTORY) ? own : folder;
}

// How long the way out waits, at most, for the people and vehicles the game is still making (spawn::LeaveNow).
constexpr uint32_t kLastOnesWaitMs = 4000;

// The game's own camera, every frame: its unit of rotation is learned from it.
void LearnStep(float) { gta6d::game::LearnCameraUnits(); }

DWORD WINAPI Worker(LPVOID) {
  using namespace gta6d;
  const bool as_mod = LoadedAsMod();
  if (as_mod) {
    // A reference of this thread's own, which it gives back at its end: the loader's stays the loader's.
    HMODULE own = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&Worker), &own);
    ForgetItStayed();   // the file's name is the same in every game, unlike that of a copy gta6d loads
  }
  log::Open(LogFolder(as_mod) + L"\\gta6director.log");
  if (as_mod) {
    if (!ForeignHostAllowed()) WaitForTheGame();
    if (PipeServed(GetCurrentProcessId())) {
      log::Line("another copy of Director is in this game already: this one stays idle");
      vise_entry::TakeRowOut();
      log::Close();
      SayItStays("another copy was loaded first");
      FreeLibraryAndExitThread(g_self, 0);
    }
  }
  // From here an abort in the plugin's code leaves its stack in the log.
  last_words::Install();

  Context context;
  context.self = g_self;
  context.pid = GetCurrentProcessId();
  kinhook::target::QueryMainModule(&context.exe);
  if (game_image::Find(&context.game)) {
    context.build = MatchBuild({context.game.timestamp, context.game.build_size});
  }

  if (!context.build) {
    if (!ForeignHostAllowed()) {
      if (context.game.base) {
        log::Line("refusing: unsupported game build in %s (%s, timestamp %u, image size 0x%X)", context.exe.name.c_str(),
                  context.game.name.c_str(), context.game.timestamp, context.game.size);
      } else {
        log::Line("refusing: no game image in %s", context.exe.name.c_str());
      }
      last_words::Uninstall();
      log::Close();
      vise_entry::TakeRowOut();
      if (as_mod) SayItStays("this game build is not supported");
      FreeLibraryAndExitThread(g_self, 0);
    }
    log::Line("loaded %s in foreign host %s: probe commands only", kPluginVersion, context.exe.name.c_str());
    Sleep(ForeignStartDelay());
  } else {
    log::Line("loaded %s in %s: game %s, build %s, base 0x%llX", kPluginVersion, context.exe.name.c_str(),
              context.game.name.c_str(), context.build->version, static_cast<unsigned long long>(context.game.base));
    if (game_image::Layout() != HostLayout::Default)
      log::Line("Tequila %s, game image from %s", game_image::Layout() == HostLayout::TequilaNative ? "Native" : "Classic",
                vise_entry::TargetImage().base == context.game.base ? "VISE" : "module discovery");
    health::SayModules();
  }

  const bool game = context.build != nullptr;
  if (game) {
    switched_off::Load();
    FILETIME made{}, left{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &made, &left, &kernel, &user)) {
      NameTheRun(((static_cast<uint64_t>(made.dwHighDateTime) << 32) | made.dwLowDateTime) / 10000);
    }
    const size_t bound = natives::Scan();
    log::Line("natives: %zu bound", bound);
    if (!bound) log::Off(health::part::kNatives, "none of the game's natives was found");
    keys::Load();
    frame_order::Init();   // the first: what it reads is what the game's frame left
    script_tick::AddFrame(&LearnStep, "learning");
    cast_list::Init();
    actors::Init();
    wheel_feed::Init();
    vehicles::Init();
    arms::Init();
    walker::Init();
    record::Init();
    place_state::Init();
    looks::Init();
    wardrobe::Init();
    scenes::Init();
    performances::Init();
    faces::Init();
    fly::Init();
    vehicles::InitDrives();   // after the flight's step, in which the film moves on
    population::Init();
    director::Init();
    script_tick::AddFrame(&world_things::StepBack, "world things");
    falls::Init();
    lights::Init();   // after the director, which says in its tick which lights the film has on
    studio_lights::InitStep();
    mission::Init();
    mission_launcher::Init();
    cinematic_trigger::Init();
    retro_record::Init();
    parity::Init();
    hunt::Init();     // after the recorder and the director
    // Before the first tick, and before that is waited for: lights the plugin before this one asked for may come on meanwhile
    // and pause the game, and then no tick comes.
    studio_lights::Init(game);
    blasts::Install();
    gunshot_audio::Install();
    timed_attrs::Install();
    wind::Install();
    std::string error;
    script_tick::Install(&error);
    if (as_mod) WaitForItsScripts();
  }
  game_input::Init(game);
  gamepad::Init(game);
  free_camera::Init(game);
  notices::Init(game);
  hang_watch::Init(game);
  memory_watch::Init();
  update_check::Init();

  const bool served = RunPipeServer(context.pid, [&context](const std::string& line, bool* stop) {
    return Execute(context, line, stop);
  });

  // Everything comes out before the code it calls into is unmapped. If something will not come out
  // cleanly, this copy stays mapped (and idle) for the rest of the process's life.
  StartWatchingTheWayOut();
  vise_entry::TakeRowOut();
  script_tick::BeginLeaving();
  std::string stays;   // what would not come out
  const auto out = [&stays](bool clean, const char* what) {
    if (!clean) stays += (stays.empty() ? "" : ", ") + std::string(what);
  };
  Leaving("the watch for a game that stands still");
  out(hang_watch::Shutdown(), "the watch for a game that stands still");
  Leaving("the watch of the memory");
  out(memory_watch::Shutdown(), "the watch of the memory");
  Leaving("the update check");
  out(update_check::Shutdown(), "the update check");
  // The folder picker before all that is on the screen: its thread runs in this code, and unmapped from under it, or
  // waited for by the editor's own end while Windows unmaps this, it stopped the game for good. Closed while the flight is
  // still on, which it gives the keys and the mouse back to.
  Leaving("the folder picker");
  out(ui::CloseFolderPicker(5000), "the folder window");
  Leaving("the cinematic trigger");
  out(cinematic_trigger::Shutdown(), "the cinematic trigger");
  Leaving("the retroactive replay buffer");
  out(retro_record::Shutdown(), "the retroactive replay buffer");
  // The free camera first: the flight ends, the game has its camera, its input and its cursor back,
  // and the editor is down.
  Leaving("the free camera");
  free_camera::Shutdown();
  Leaving("the police heat watch");
  heat::Shutdown();
  Leaving("the diagnostic");
  diagnostic::Shutdown();
  Leaving("the film");
  director::Shutdown();
  Leaving("the recorded movement");
  body_capture::Shutdown();
  film_movement::Shutdown();
  // The film's people and vehicles out while the notices' watch still answers the game (it reads the
  // picture through the editor's drawing and presses its keys through the game's input): a notice that came
  // up as the camera went back stood the scripts, and the cast stayed in the game (2026-12-16). What still
  // stays is written down for the next plugin to take out.
  if (game) {
    // The wardrobe's jobs and kit pins stop before the people they dress go.
    Leaving("the wardrobe");
    wardrobe::Shutdown();
    Leaving("the cast");
    std::vector<LeftEntity> left;
    // What the game is still making has nobody to go to from here on: it came after the cast had gone, and stood there.
    spawn::TakeNoMore();
    actors::RemoveAllNow(&left);
    vehicles::RemoveAllNow(&left);
    props::RemoveAllNow(&left);
    weapon_things::RemoveAllNow(&left);
    scene_props::RemoveAllNow(&left);
    spawn::LeaveNow(&left, kLastOnesWaitMs);
    scenery::LeaveNow();
    population::LeaveNow();
    director::LeaveBehind(left);
  }
  Leaving("the notices' watch");
  notices::Shutdown();
  Leaving("the studio lights");
  out(studio_lights::Shutdown(), "the thread for the game's studio lights");
  Leaving("the window's thread");
  out(game_window::Shutdown(), "the game's window");
  Leaving("the editor's drawing");
  out(overlay::Shutdown(), "the editor's drawing");
  Leaving("the image row pool");
  ShutdownRowPool();
  Leaving("the game's input");
  out(game_input::Shutdown(), "the game's input");
  out(gamepad::Shutdown(), "the controller");
  // After the editor's drawing, which says in every frame whether the interface is hidden.
  Leaving("the game's interface");
  out(interface_draw::Leave(), "the game's interface routine");
  Leaving("the skeletons");
  out(face_sync::Remove(), "the game's face sync");
  out(body_cloth::Remove(), "the game's cloth job");
  out(physics_rest::Remove(), "the game's physics switch");
  out(timed_attrs::Remove(), "the game's timed attributes");
  out(gunshot_audio::Remove(), "the game's gunshot audio hook");
  out(wind::Remove(), "the game's wind hook");
  out(poser::Remove(), "the game's skeleton routine");
  out(scene_props::RemoveHooks(), "the game's custom Bink hooks");
  Leaving("the upscaler's call");
  out(upscale_tap::Remove(), "the upscaler's call");
  if (game) {
    Leaving("the script camera");
    std::string error;
    script_tick::Run(
        [] {
          if (game::camera::IsOn()) {
            game::camera::Off();
            game::ClearFocus();
          }
        },
        3000, &error);
    parity::Stop();
    Leaving("the mission launcher");
    out(mission_launcher::Shutdown(), "the mission launcher");
    Leaving("the script gate");
    out(script_gate::Leave(), "the script gate");
    Leaving("the explosion watch");
    blasts::Shutdown();
    Leaving("the script tick");
    out(wheel_feed::Stop(), "the wheels' feed");
    out(script_tick::Remove(), "the game's script function");
    // What had to wait for the scripts to run again has run by now, or never will.
    director::LeaveBehind({}, director::StillHeld());
  }
  StopWatchingTheWayOut();
  if (!stays.empty()) {
    log::Line("not taken out cleanly: %s: staying mapped, no longer serving", stays.c_str());
    log::Close();
    SayItStays(stays);
    ExitThread(0);
  }
  log::Line(served ? "unloading on request" : "unloading: command pipe unavailable");
  last_words::Uninstall();
  log::Close();
  if (as_mod) SayItStays("a mod loader holds it");
  FreeLibraryAndExitThread(g_self, 0);
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    g_self = module;
    DisableThreadLibraryCalls(module);
    const HANDLE thread = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    if (!thread) return FALSE;
    CloseHandle(thread);
  }
  return TRUE;
}
