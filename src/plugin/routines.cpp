#include "plugin/routines.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <map>
#include <mutex>
#include <utility>

#include <kinhook/core/memory.hpp>
#include <kinhook/core/types.hpp>

#include "plugin/game_image.h"
#include "plugin/log.h"

namespace gta6d::routines {
namespace {

constexpr uint32_t kBuild = 1794606036u;   // Xbox Series 1.0.2.1
constexpr uint64_t kLookAgainMs = 1000;
constexpr double kQuietSeconds = 0.5;      // of the world's, without a call of a routine that is called in every frame
constexpr int kMostPuts = 4;               // against somebody who takes it out again and again

std::mutex g_mutex;
std::map<uint32_t, std::string> g_said;    // of each routine, what was last logged of it

// The file name of the module an address is in; empty for none.
std::string ModuleOf(uintptr_t address, uintptr_t* base) {
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(address), &module) || !module) {
    return {};
  }
  *base = reinterpret_cast<uintptr_t>(module);
  wchar_t path[1024] = {};
  const DWORD length = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
  if (length == 0 || length >= std::size(path)) return "a module";
  const std::wstring whole(path, length);
  const std::wstring name = whole.substr(whole.find_last_of(L"\\/") + 1);
  char out[MAX_PATH * 3] = {};
  WideCharToMultiByte(CP_UTF8, 0, name.c_str(), -1, out, sizeof(out) - 1, nullptr, nullptr);
  return out;
}

std::string PlaceOf(uintptr_t address) {
  uintptr_t base = game_image::Get().base;
  const std::string name = game_image::Contains(address) ? "game" : ModuleOf(address, &base);
  if (name.empty()) return "memory of no module";
  char text[32];
  std::snprintf(text, sizeof text, "+0x%llX", static_cast<unsigned long long>(address - base));
  return name + text;
}

StartLook Look(const Routine& routine) {
  return LookAtStart(game_image::Get().base + routine.rva, routine.starts,
                     [](uintptr_t at, void* out, size_t size) { return kinhook::memory::ReadSafe(at, out, size); },
                     [](uintptr_t at) { return kinhook::memory::IsExecutableAddress(at); });
}

std::string Quoted(const Routine& routine) { return std::string("the game's ") + routine.name + " routine"; }

double WorldNow(const Site& site) { return site.world ? site.world() : static_cast<double>(GetTickCount64()) / 1000.0; }

void NobodyOver(Site* site) {
  site->over.clear();
  site->passed_by = false;
}

// Somebody else's bytes, `look`, are over the plugin's hook: whether calls still come through them.
bool ComesThrough(Site* site, const StartLook& look) {
  const std::string name = Quoted(site->routine);
  const uint64_t calls = site->calls.load(std::memory_order_acquire);
  const double world = WorldNow(*site);
  if (site->over.empty() || site->over != look.now) {
    // First seen now: the calls until here came before it, or through it.
    site->over = look.now;
    site->over_calls = calls;
    site->over_world = world;
    // The very jump the plugin's went over leads past it: were it to lead into it, the two would call each other without end.
    const Hook& hook = *site->hook.load();
    const std::vector<uint8_t>& under = hook.inline_hook.Receipt().original_bytes;
    site->passed_by = under.size() <= look.now.size() && std::equal(under.begin(), under.end(), look.now.begin()) &&
                      (hook.goes_on == 0 || (!look.jumps.empty() && look.jumps.front().to == hook.goes_on));
    log::Line("routines: %s was changed after the plugin's hook went in%s: %s", name.c_str(),
              site->passed_by ? ", back to the jump that was there before it" : "", SayStart(look, PlaceOf).c_str());
    return !site->passed_by;
  }
  if (calls != site->over_calls) {
    site->over_calls = calls;
    site->over_world = world;
    if (std::exchange(site->passed_by, false)) log::Line("routines: calls of %s come to the plugin all the same", name.c_str());
    return true;
  }
  // None since the last look. In a paused game that says nothing: the world has to have moved.
  if (!site->passed_by && world - site->over_world >= kQuietSeconds) {
    site->passed_by = true;
    log::Line("routines: no call of %s has come to the plugin in %.1f s of the world", name.c_str(), world - site->over_world);
  }
  return !site->passed_by;
}

}  // namespace

bool There(const Routine& routine, std::string* why, StartLook* told) {
  const game_image::Image& image = game_image::Get();
  if (!image.base || image.timestamp != kBuild) {
    *why = "it needs game build 1.0.2.1";
    return false;
  }
  const StartLook look = Look(routine);
  if (told) *told = look;
  if (look.is == StartIs::Own) return true;
  const std::string seen = SayStart(look, PlaceOf);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (std::string& said = g_said[routine.rva]; said != seen) {
      said = seen;
      log::Line("routines: %s, game+0x%X, %s: %s", Quoted(routine).c_str(), routine.rva,
                look.is == StartIs::Hooked ? "is hooked by somebody else, and used as it is" : "is not as 1.0.2.1 has it", seen.c_str());
    }
  }
  if (look.is == StartIs::Hooked) return true;
  uintptr_t base = 0;
  const std::string who = look.jumps.empty() ? std::string() : ModuleOf(look.jumps.back().to, &base);
  *why = "something else has changed " + Quoted(routine) + (who.empty() ? "" : " (" + who + ")");
  return false;
}

std::string Say(const Routine& routine) {
  const game_image::Image& image = game_image::Get();
  if (!image.base || image.timestamp != kBuild) return "another build";
  return SayStart(Look(routine), PlaceOf);
}

void WaitForTheRoutine(const Site& site) {
  for (int i = 0; i < 2000 && !site.gone.load(std::memory_order_acquire); ++i) {
    Hook* hook = site.hook.load(std::memory_order_acquire);
    if (hook && hook->inline_hook.trampoline() != 0 && !hook->inline_hook.Rundown().IsRetiring()) return;
    Sleep(1);
  }
}

bool In(const Site& site) {
  const Hook* hook = site.hook.load(std::memory_order_acquire);
  return hook && hook->inline_hook.installed();
}

bool PutIn(Site* site, std::string* why) {
  const uint64_t now = GetTickCount64();
  const bool lately = site->looked != 0 && now - site->looked < kLookAgainMs;
  if (!site->why.empty() && (site->for_good || lately)) {
    *why = site->why;
    return false;
  }
  const bool in = In(*site);
  if (in && lately) return true;
  site->looked = now;
  const std::string name = Quoted(site->routine);
  const auto refuse = [&](std::string reason, bool for_good) {
    site->why = std::move(reason);
    site->for_good = for_good;
    *why = site->why;
    return false;
  };
  if (in) {
    if (site->hook.load()->inline_hook.VerifyIntegrity()) {
      NobodyOver(site);
      site->why.clear();
      return true;
    }
    if (const StartLook now_there = Look(site->routine); now_there.is != StartIs::Own) {
      if (!ComesThrough(site, now_there)) return refuse("another mod has taken the plugin's hook out of " + name, false);
      site->why.clear();
      return true;
    }
    NobodyOver(site);
    if (site->puts >= kMostPuts) {
      log::Line("routines: the plugin's hook on %s was taken out %d times: it stays out", name.c_str(), site->puts);
      return refuse("something else keeps taking the plugin's hook out of " + name, true);
    }
    log::Line("routines: the plugin's hook on %s was taken out by somebody else: it goes in again", name.c_str());
  }
  StartLook look;
  if (std::string reason; !There(site->routine, &reason, &look)) return refuse(std::move(reason), false);
  kinhook::hooks::InlineHookConfig config;
  config.name = name;
  config.target = game_image::Get().base + site->routine.rva;
  config.detour = reinterpret_cast<uintptr_t>(site->detour);
  auto* hook = new Hook;
  if (look.is == StartIs::Hooked) {
    config.foreign_policy = kinhook::ForeignHookPolicy::ChainOver;
    if (look.jumps.front().keeps_address) hook->goes_on = look.jumps.front().to;
  }
  hook->inline_hook.Rundown();   // made here, so that no thread of the game's is the first to ask for it
  site->target.store(config.target, std::memory_order_release);
  site->gone.store(false, std::memory_order_release);
  site->hook.store(hook, std::memory_order_release);
  if (const kinhook::Status status = hook->inline_hook.Install(config); !status) {
    site->gone.store(true, std::memory_order_release);
    log::Line("routines: %s could not be hooked: %s (%s)", name.c_str(), status.detail.c_str(), kinhook::StatusCodeName(status.code));
    return refuse(name + " could not be hooked", true);
  }
  ++site->puts;
  site->why.clear();
  NobodyOver(site);
  return true;
}

bool TakeOut(Site* site) {
  if (!In(*site)) return true;
  kinhook::hooks::InlineHook& hook = site->hook.load()->inline_hook;
  const std::string name = Quoted(site->routine);
  // Another mod that hooked it after us calls on into ours: taking it out would take theirs out with it.
  if (!hook.VerifyIntegrity()) {
    log::Line("routines: %s was changed again by somebody else: the plugin's hook is left in", name.c_str());
    return false;
  }
  if (const kinhook::Status status = hook.Remove(2000); !status) {
    if (hook.installed()) hook.Rundown().Reset();   // still in: calls go through it as before
    else site->gone.store(true, std::memory_order_release);
    log::Line("routines: %s could not be given back cleanly: %s", name.c_str(), kinhook::StatusCodeName(status.code));
    return false;
  }
  site->gone.store(true, std::memory_order_release);
  const uint64_t deadline = GetTickCount64() + 2000;
  while (site->inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
  const bool clean = site->inside.load(std::memory_order_acquire) == 0;
  if (clean) Sleep(50);
  return clean;
}

}  // namespace gta6d::routines
