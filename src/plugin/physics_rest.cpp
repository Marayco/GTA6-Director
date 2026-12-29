#include "plugin/physics_rest.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

#include <kinhook/core/memory.hpp>

#include "core/game_timer.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/routines.h"
#include "plugin/switched_off.h"

namespace gta6d::physics_rest {
namespace {

// Of build 1.0.2.1. It answers 0 in the game's own pause; what it answers is kept in kSwitch, and all that has to do with the
// physics goes by that byte until the next frame.
constexpr routines::Routine kAsks{"physics switch", 0x007CE710,
                                  {0x48, 0x83, 0xEC, 0x28, 0x80, 0x3D, 0xC5, 0xFB, 0x3E, 0x0A, 0x00, 0x75, 0x1C, 0xE8, 0x7E, 0xCF,
                                   0x7A, 0x04, 0x84, 0xC0, 0x75, 0x13, 0x8A, 0x05, 0xB5, 0xFB, 0x3E, 0x0A, 0x34, 0x01, 0x22, 0x05,
                                   0x9C, 0x6B, 0x28, 0x0A, 0x48, 0x83, 0xC4, 0x28, 0xC3, 0x31, 0xC0, 0xEB, 0xF7, 0xCC, 0xCC, 0xCC}};
constexpr uint32_t kSwitch = 0x6C6FA54, kRan = 0x9DD71A8, kWaits = 0x92A7FFC;

// Where the game writes its switch: mov [kSwitch], al. Where it counts how often the physics ran, in 31 bits: mov eax, [kRan];
// lea ecx, [rax+1]. And where it goes through the work put off until they run: mov eax, [kWaits]; test eax, eax.
struct Code {
  uint32_t rva;
  uint8_t is[12];
};
constexpr Code kCode[] = {{0x7CE6E7, {0x88, 0x05, 0x67, 0x13, 0x4A, 0x06, 0xE8, 0x4E, 0x00, 0x00, 0x00, 0x00}},
                          {0xAC6A58, {0x8B, 0x05, 0x4A, 0x07, 0x31, 0x09, 0x8D, 0x48, 0x01, 0x25, 0x00, 0x00}},
                          {0x3BE5987, {0x8B, 0x05, 0x6F, 0x26, 0x6C, 0x05, 0x85, 0xC0, 0x75, 0x00, 0x00, 0x00}}};
constexpr size_t kCodeBytes[] = {11, 12, 9};

constexpr uint32_t kLooksAfter = 5;   // frames after a rest
const char* const kFaulted = "it reached memory it could not read, and is off until the game starts again";

using AsksFn = uint8_t (*)();

uint8_t OnAsked();
routines::Site g_site(kAsks, reinterpret_cast<void*>(&OnAsked), &game_clock::WorldSeconds);
std::atomic<bool> g_on{kPhysicsRest}, g_faulted{false}, g_puts{false}, g_stuck{false};
health::Verdict g_found;
PhysicsRest g_rest;

// Written before the hook goes in.
const GameTimer* g_timer = nullptr;
const uint32_t* g_ran = nullptr;
const uint32_t* g_waiting = nullptr;

// The game's frame's own: no two of them at a time.
PhysicsCounts g_counts;
std::atomic<uint8_t> g_answer{1};       // the game's own, the last time it was asked
std::atomic<bool> g_rested{false};      // what it was given then
std::atomic<uint32_t> g_waits{0}, g_most_waits{0};
std::mutex g_told_mutex;
PhysicsCounts g_told;   // g_counts, for who asks

// The script thread's.
std::atomic<bool> g_rests{false};
Stand g_stand;
LetOnce g_let;
uint32_t g_rested_at = 0;
bool g_looked = true;

struct Frame {
  uint32_t frame = 0, ran = 0, waits = 0;
  float step = 0;
};
bool Read(Frame* now) {
  __try {
    const auto* const timer = static_cast<const volatile GameTimer*>(g_timer);
    now->frame = timer->frames;
    now->step = timer->step;
    now->ran = *static_cast<const volatile uint32_t*>(g_ran);
    now->waits = *static_cast<const volatile uint32_t*>(g_waiting);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

// Whether they rest in the frame the game asks for now. No native here, no line in the log and no waiting: it may be any thread.
bool RestNow() {
  if (g_faulted.load(std::memory_order_relaxed)) return false;
  Frame now;
  if (!Read(&now)) {
    g_faulted = true;
    return false;
  }
  const PhysicsRest::Said said = g_rest.Of(now.frame);
  const bool rests = g_rest.Rests(said, now.step, now.waits);
  // As the game's own count what is told is of the frames before this one.
  g_counts.solver = now.ran;
  if (const std::unique_lock<std::mutex> lock(g_told_mutex, std::try_to_lock); lock) g_told = g_counts;   // else the next frame's
  g_counts.Count(said, rests);
  g_waits.store(rests ? now.waits : 0, std::memory_order_relaxed);
  if (rests && now.waits > g_most_waits.load(std::memory_order_relaxed)) g_most_waits.store(now.waits, std::memory_order_relaxed);
  return rests;
}

uint8_t OnAsked() {
  const routines::Passing<AsksFn> pass(&g_site);
  if (!pass.admitted()) return pass.AtItsAddress()();
  const uint8_t runs = pass.Original()();
  const bool rests = runs != 0 && RestNow();
  g_answer.store(runs, std::memory_order_relaxed);
  g_rested.store(rests, std::memory_order_release);
  return rests ? uint8_t{0} : runs;
}

bool Known() {
  static const bool known = [] {
    const uintptr_t base = game_image::Get().base;
    bool same = base != 0;
    for (size_t i = 0; i < std::size(kCode); ++i) {
      uint8_t is[sizeof kCode[i].is] = {};
      same = same && kinhook::memory::ReadSafe(base + kCode[i].rva, is, kCodeBytes[i]) && std::memcmp(is, kCode[i].is, kCodeBytes[i]) == 0;
    }
    return same;
  }();
  return known;
}

bool HookIn(std::string* why) {
  if (switched_off::Is(SwitchedPart::PhysicsRest)) {
    *why = "it is switched off";
    return false;
  }
  if (g_faulted.load()) {
    *why = kFaulted;
    log::Off(health::part::kPhysics, *why);
    return false;
  }
  if (!g_timer && Known()) {
    const uintptr_t base = game_image::Get().base;
    g_ran = reinterpret_cast<const uint32_t*>(base + kRan);
    g_waiting = reinterpret_cast<const uint32_t*>(base + kWaits);
    g_timer = game::WorldTimer();
  }
  if (!g_timer) {
    *why = "the game's timers or its physics are not where they are known to be";
    return routines::Keep(&g_found, health::part::kPhysics, false, *why);
  }
  const int puts = g_site.puts;
  if (!routines::Keep(&g_found, health::part::kPhysics, routines::PutIn(&g_site, why), *why)) return false;
  if (g_site.puts != puts) log::Line("physics: they rest while the film's world stands");
  return true;
}

// Before the hook has gone in nobody asks how a frame was told.
bool Told() { return g_timer != nullptr && g_site.puts > 0; }

// The game keeps its switch as it was where it does not ask in a frame. Off then, its physics would stay off.
void LookAtTheSwitch() {
  uint8_t is = 0;
  const uint8_t should = g_answer.load(std::memory_order_relaxed);
  const bool stuck = kinhook::memory::ReadSafe(game_image::Get().base + kSwitch, &is, sizeof is) && (is != 0) != (should != 0);
  if (stuck) {
    log::Line("physics: the game's switch for them is still at %d after a rest was over, and the game last answered %d: it has not asked "
              "since",
              is, should);
  }
  g_stuck = stuck;
}

PhysicsCounts Counts() {
  std::lock_guard<std::mutex> lock(g_told_mutex);
  return g_told;
}

}  // namespace

void Allow(bool on) {
  g_on = on;
  if (!on) g_rest.Allow(false);
}

bool Ready() {
  if (!g_on.load(std::memory_order_relaxed)) return false;
  std::string why;
  return HookIn(&why) && game_clock::Read();
}

void Holds(const Stand& stand) {
  if (!Told()) return;
  g_stand = stand;
  g_rests.store(stand.rests, std::memory_order_release);
  if (const bool on = g_on.load(); on != g_rest.allowed()) g_rest.Allow(on);
}

void Tell(FrameTold next) {
  Frame now;
  if (Told() && Read(&now)) g_rest.Tell(next, now.frame);
}

void GivenBack() {
  Tell(FrameTold::Runs);
  g_stand = {};
  g_rests.store(false, std::memory_order_release);
}

void NewFrame() {
  Frame now;
  if (!Told() || !Read(&now)) return;
  g_rest.Made(now.frame);
  if (g_rest.allowed() && g_rest.Next() == FrameTold::Stands) {
    g_rested_at = now.frame;
    g_looked = false;
  } else if (!g_looked && now.frame - g_rested_at >= kLooksAfter) {
    g_looked = true;
    LookAtTheSwitch();
  }
}

bool LetOne() {
  if (!g_stand.rests || g_rest.Next() != FrameTold::Stands) {
    g_let.Forget();
    return false;
  }
  return g_let.Next(g_stand.room, g_waits.load(std::memory_order_relaxed), g_stand.views);
}

void Put() {
  if (g_stand.rests && (!g_stand.video || g_puts.load(std::memory_order_relaxed))) g_let.Ask();
}
void PutsInAVideo(bool on) { g_puts = on; }
void Mended() {
  if (g_stand.rests) g_let.Ask();
}

bool Rests() { return g_rests.load(std::memory_order_acquire); }

State Get() {
  State state;
  state.on = g_on && !switched_off::Is(SwitchedPart::PhysicsRest);
  state.in = routines::In(g_site);
  state.faulted = g_faulted;
  state.rests = g_rests;
  state.puts = g_puts;
  state.counts = Counts();
  state.waits = g_most_waits;
  state.stuck = g_stuck;
  return state;
}

PhysicsCounts FromHere() {
  g_most_waits = 0;
  return Counts();
}

std::string Since(const PhysicsCounts& from) {
  if (!routines::In(g_site)) return {};
  const PhysicsCounts now = Counts();
  const uint32_t ran = SolverRuns(from.solver, now.solver);
  const uint64_t told = now.told() - from.told(), repeated = now.repeated - from.repeated;
  char text[400];
  std::snprintf(text, sizeof text,
                "the game's physics ran %u times for %llu frames told to (%llu steps, %llu after something was put, %llu on purpose) and "
                "%llu that no script came before, and rested in %llu; at most %u pieces of work waited for them%s",
                ran, static_cast<unsigned long long>(told), static_cast<unsigned long long>(now.steps - from.steps),
                static_cast<unsigned long long>(now.once - from.once), static_cast<unsigned long long>(now.on_purpose - from.on_purpose),
                static_cast<unsigned long long>(repeated), static_cast<unsigned long long>(now.rested - from.rested), g_most_waits.load(),
                PhysicsAsTold(ran, told, repeated) ? "" : ": NOT as told");
  return text;
}

bool Remove() {
  Allow(false);
  // One more frame, and the game's own answer is in its switch again.
  for (int i = 0; i < 20 && routines::In(g_site) && g_rested.load(std::memory_order_acquire); ++i) Sleep(10);
  if (routines::In(g_site) && g_rested.load(std::memory_order_acquire)) LookAtTheSwitch();
  return routines::TakeOut(&g_site);
}

health::Part Health() {
  const bool off = switched_off::Is(SwitchedPart::PhysicsRest);
  health::Part part{health::part::kPhysics, off || g_faulted.load() ? health::Is::Off : g_found.is(), g_found.why()};
  if (off) {
    part.why = "it is switched off";
  } else if (g_faulted.load()) {
    part.why = kFaulted;
  } else if (!g_on.load()) {
    part.is = health::Is::NotTried;
    part.why = "it is not switched on";
  } else if (part.is == health::Is::Works) {
    part.why = "at most " + std::to_string(g_most_waits.load()) + " pieces of work waited for them";
    if (g_stuck.load()) part.why += "; the game's switch for them stayed off after a rest";
  }
  part.routines = {routines::ForHealth(kAsks)};
  return part;
}

}  // namespace gta6d::physics_rest
