#include "plugin/routines.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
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
constexpr size_t kTrampolineBytes = 4096;  // KinHook keeps a hook's copy of the routine and its relay in a page of their own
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

std::string HexOf(const std::vector<uint8_t>& bytes) {
  std::string out;
  char text[4];
  for (const uint8_t byte : bytes) {
    std::snprintf(text, sizeof text, "%02X ", byte);
    out += text;
  }
  return out;
}

double WorldNow(const Site& site) { return site.world ? site.world() : static_cast<double>(GetTickCount64()) / 1000.0; }

// Waits for the calls that came to the detour, and for one that is only about to leave it.
bool NobodyInside(const Site& site) {
  const uint64_t deadline = GetTickCount64() + 2000;
  while (site.inside.load(std::memory_order_acquire) != 0) {
    if (GetTickCount64() >= deadline) return false;
    Sleep(5);
  }
  Sleep(50);
  return site.inside.load(std::memory_order_acquire) == 0;
}

void NobodyOver(Site* site) {
  site->over.clear();
  site->passed_by = false;
}

// Whether everything is as `look` had it, with the plugin's hook over it now.
bool StillFits(const StartLook& look, const kinhook::hooks::HookReceipt& receipt) {
  const size_t size = receipt.original_bytes.size();
  uint8_t now[kStartBytes] = {};
  if (size > look.now.size() || !std::equal(receipt.original_bytes.begin(), receipt.original_bytes.end(), look.now.begin()) ||
      !kinhook::memory::ReadSafe(receipt.target, now, sizeof now) || !std::equal(now + size, now + sizeof now, look.now.begin() + static_cast<std::ptrdiff_t>(size))) {
    return false;
  }
  const auto read = [](uintptr_t at, void* out, size_t bytes) { return kinhook::memory::ReadSafe(at, out, bytes); };
  for (size_t i = 0; i < look.jumps.size(); ++i) {
    const uintptr_t to = look.jumps[i].to;
    if (!kinhook::memory::IsExecutableAddress(to)) return false;
    uint8_t next[16] = {};
    StartJump jump;
    if (i + 1 < look.jumps.size() && (!read(to, next, sizeof next) || !JumpAt(to, next, sizeof next, read, &jump) || jump.to != look.jumps[i + 1].to)) return false;
  }
  return true;
}

// Takes out a hook no call went through yet. The one it went over is gone when the routine's own bytes come right after the
// plugin's: then they are put back at the start too, for the bytes that were there lead to nothing.
bool Withdraw(Hook* hook, const Routine& routine) {
  const kinhook::hooks::HookReceipt& receipt = hook->inline_hook.Receipt();
  const uintptr_t at = receipt.target;
  const size_t size = receipt.patched_bytes.size();
  uint8_t now[kStartBytes] = {};
  const bool over_a_jump = std::memcmp(receipt.original_bytes.data(), routine.starts, size) != 0;
  if (over_a_jump && (at & 63) <= 64 - sizeof(LONG64) && kinhook::memory::ReadSafe(at, now, sizeof now) &&
      std::equal(receipt.patched_bytes.begin(), receipt.patched_bytes.end(), now) && std::memcmp(now + size, routine.starts + size, sizeof now - size) == 0) {
    DWORD before = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(at), sizeof now, PAGE_EXECUTE_READWRITE, &before)) return false;
    // Nothing runs behind the plugin's jump, so that goes first; then the jump itself, in one write.
    if (size > sizeof(LONG64)) std::memcpy(reinterpret_cast<void*>(at + sizeof(LONG64)), routine.starts + sizeof(LONG64), size - sizeof(LONG64));
    LONG64 jump = 0, own = 0;
    std::memcpy(&jump, now, sizeof jump);
    std::memcpy(&own, routine.starts, sizeof own);
    const bool put = InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(at), own, jump) == jump;
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), sizeof now);
    VirtualProtect(reinterpret_cast<void*>(at), sizeof now, before, &before);
    if (put) hook->dropped.store(true, std::memory_order_release);
    return put;
  }
  return hook->inline_hook.Remove(2000).ok() || !hook->inline_hook.installed();
}

// Somebody else's bytes, `look`, are over the plugin's hook: whether calls still come through them.
bool ComesThrough(Site* site, const StartLook& look) {
  const std::string name = Quoted(site->routine);
  const uint64_t calls = site->calls.load(std::memory_order_acquire);
  const double world = WorldNow(*site);
  site->was_over = true;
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

bool Keep(health::Verdict* found, const char* part, bool works, const std::string& why) {
  if (works && found->is() == health::Is::Works) return true;   // asked in every tick
  log::Off(part, works ? std::string() : why);
  return found->Say(works, why);
}

std::string Say(const Routine& routine) {
  const game_image::Image& image = game_image::Get();
  if (!image.base || image.timestamp != kBuild) return "another build";
  return SayStart(Look(routine), PlaceOf);
}

void WaitForTheRoutine(const Site& site) {
  for (int i = 0; i < 2000 && !site.gone.load(std::memory_order_acquire); ++i) {
    Hook* hook = site.hook.load(std::memory_order_acquire);
    if (hook && hook->stands.load(std::memory_order_acquire) && !hook->inline_hook.Rundown().IsRetiring()) return;
    Sleep(1);
  }
}

bool In(const Site& site) {
  const Hook* hook = site.hook.load(std::memory_order_acquire);
  return hook && hook->inline_hook.installed() && !hook->dropped.load(std::memory_order_acquire);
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
  const char* const changing = " was being changed by another mod just then";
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
  config.preimages.push_back({name, config.target, HexOf(look.now)});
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
    const bool changed = status.code == kinhook::StatusCode::PreimageMismatch || status.code == kinhook::StatusCode::ForeignHookDetected;
    return refuse(name + (changed ? changing : " could not be hooked"), !changed);
  }
  if (!StillFits(look, hook->inline_hook.Receipt())) {
    const bool out = Withdraw(hook, site->routine);
    log::Line("routines: %s was changed while the plugin's hook went in, which is %s: %s", name.c_str(), out ? "out again" : "left in", SayStart(Look(site->routine), PlaceOf).c_str());
    if (out) {
      site->gone.store(true, std::memory_order_release);
      return refuse(name + changing, false);
    }
    hook->goes_on = 0;   // what stood there when it went in, from its own copy
  }
  hook->stands.store(true, std::memory_order_release);
  ++site->puts;
  site->why.clear();
  NobodyOver(site);
  return true;
}

bool TakeOut(Site* site) {
  if (!site->hook.load()) return true;
  if (!In(*site)) return NobodyInside(*site);
  Hook& ours = *site->hook.load();
  kinhook::hooks::InlineHook& hook = ours.inline_hook;
  const std::string name = Quoted(site->routine);
  if (hook.VerifyIntegrity()) {
    const kinhook::Status status = hook.Remove(2000);
    if (status) {
      site->gone.store(true, std::memory_order_release);
      return NobodyInside(*site);
    }
    if (status.code != kinhook::StatusCode::ForeignHookDetected) {
      if (hook.installed()) hook.Rundown().Reset();   // still in: calls go through it as before
      else site->gone.store(true, std::memory_order_release);
      log::Line("routines: %s could not be given back cleanly: %s", name.c_str(), kinhook::StatusCodeName(status.code));
      return false;
    }
  }
  const StartLook look = Look(site->routine);
  if (look.is != StartIs::Own) {
    // One that hooked it after the plugin calls on into the plugin's: that has to stay for it.
    site->was_over = true;
    log::Line("routines: %s has somebody else's hook over the plugin's, which stays, and the plugin with it: %s", name.c_str(), SayStart(look, PlaceOf).c_str());
    return false;
  }
  if (site->was_over) {
    log::Line("routines: %s has its own bytes back, but another mod that was over the plugin's hook may still go on into it: the plugin stays", name.c_str());
    return false;
  }
  // Whoever was there before the plugin has put the routine's own bytes back, over the plugin's jump.
  hook.Rundown().BeginRetire();
  site->gone.store(true, std::memory_order_release);
  const uintptr_t page = hook.trampoline();
  if (!NobodyInside(*site) || !kinhook::hooks::WaitUntilNoThreadInRange(page, page + kTrampolineBytes) || !NobodyInside(*site)) {
    log::Line("routines: the plugin's hook on %s was taken out by somebody else, but a thread is still in it: the plugin stays", name.c_str());
    return false;
  }
  ours.dropped.store(true, std::memory_order_release);
  log::Line("routines: the plugin's hook on %s was taken out by somebody else already", name.c_str());
  return true;
}

}  // namespace gta6d::routines
