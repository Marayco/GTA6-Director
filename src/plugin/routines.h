#pragma once

// The game's own routines the plugin calls or hooks at places known of build 1.0.2.1: whether they are there
// (core/routine_start.h), and the hooks on them beside those of other mods.
//
// One that another mod has hooked is hooked on top: the plugin's jump goes over the other's, never over more than that, and
// what the plugin calls as the original is the other's hook, which goes on into the game's routine. Taken out, the other's
// jump is back as it was. Of what the other does meanwhile:
//  - It hooks after the plugin: its hook goes on into the plugin's. While it is there the plugin's stays in, and with it
//    the plugin (TakeOut). With a jump of more than five or six bytes it writes over the place where the plugin's original
//    goes on in the routine: nothing here can keep it from that.
//  - Or its jump, back over the plugin's, leads past it: it was made before the plugin's. The bytes do not tell the two
//    apart, the calls that come do (PutIn). The plugin does not go on top once more: were its own hook under there after
//    all, it would call itself without end.
//  - It takes its hook out from under the plugin's: one that looks first leaves it there; one that just writes the
//    routine's own bytes back takes the plugin's jump out with them. PutIn sees that and hooks the routine anew. The hook
//    from before is kept in memory: a thread may still be on its way through it.
//  - It leaves just while the plugin's goes in: the plugin's would go on to where nothing is any more. No call goes through
//    it before the routine was looked at once more, and it is out again when the other is gone. One with a five byte jump
//    that leaves in the last moment and only later frees its memory is not seen.

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include <kinhook/hooks/hook_engine.hpp>

#include "core/health.h"
#include "core/routine_start.h"

namespace gta6d::routines {

struct Routine {
  const char* name;   // "skeleton pose": the game's ... routine
  uint32_t rva;
  uint8_t starts[kStartBytes];
};

// Whether the routine is there to be called, somebody's hook on it or not; else the reason, a part of a sentence. What was
// seen of one that does not begin with its own bytes is logged, once for each thing seen.
bool There(const Routine& routine, std::string* why, StartLook* look = nullptr);
// For plugin/health.h.
inline health::Routine ForHealth(const Routine& routine) { return {routine.name, routine.rva, routine.starts, sizeof routine.starts}; }
// Keeps what a part found, and says in the log why it is off (log::Off). Gives `works` back.
bool Keep(health::Verdict* found, const char* part, bool works, const std::string& why);
// What its first bytes are now, in words.
std::string Say(const Routine& routine);

struct Hook {
  kinhook::hooks::InlineHook inline_hook;
  // Where the other mod's jump goes, when it keeps that address in the routine's first bytes: gone from there at any
  // moment, it is kept here. 0 for none.
  uintptr_t goes_on = 0;
  // It was looked at once more after it went in, and calls may go through it.
  std::atomic<bool> stands{false};
  // Somebody else wrote over it, or the plugin itself did (routines.cpp): it is not in, whatever inline_hook says.
  std::atomic<bool> dropped{false};
};

// A routine the plugin hooks. `detour` has its own type and makes a Passing first.
struct Site {
  // `moved`: the seconds the world has moved so far. Null: the clock on the wall.
  Site(const Routine& of, void* with, double (*moved)() = nullptr) : routine(of), detour(with), world(moved) {}
  Site(const Site&) = delete;
  Site& operator=(const Site&) = delete;

  const Routine& routine;
  void* const detour;
  double (*const world)();
  std::atomic<Hook*> hook{nullptr};   // never freed
  std::atomic<uintptr_t> target{0};
  std::atomic<bool> gone{true};
  std::atomic<int> inside{0};
  std::atomic<uint64_t> calls{0};     // that came to the detour
  // The script thread's.
  uint64_t looked = 0;         // GetTickCount64
  int puts = 0;                // how often it went in
  std::vector<uint8_t> over;   // what the routine begins with while somebody else's bytes are over the plugin's; else empty
  uint64_t over_calls = 0;     // calls, and the world's seconds, when the last call was seen to come through those
  double over_world = 0;
  bool passed_by = false;      // no call comes through them
  bool was_over = false;       // somebody else's were, at any time: that one may go on into the plugin's for good
  std::string why;             // why it is not in, or in vain
  bool for_good = false;       // and is not tried again
};

// On the script thread. The hook goes in when it is not in yet, or no longer. False with the reason, also when it is in and
// no call comes to it: to be asked again now and then.
bool PutIn(Site* site, std::string* why);
bool In(const Site& site);
// Takes it out, or finds that somebody else has: true when no thread is in it any more. False when it had to stay, and with
// it the plugin.
bool TakeOut(Site* site);

// A call that is not admitted has to wait: until the hook is out, or in.
void WaitForTheRoutine(const Site& site);

// One call that came to the detour. `Fn` is the routine's type.
template <typename Fn>
class Passing {
 public:
  explicit Passing(Site* site) : site_(site) {
    site->inside.fetch_add(1, std::memory_order_acq_rel);
    site->calls.fetch_add(1, std::memory_order_relaxed);
    Hook* hook = site->hook.load(std::memory_order_acquire);
    // The original first: where there is one the hook is in, and its rundown counts.
    original_ = hook ? hook->inline_hook.Original<Fn>() : nullptr;
    if (!original_ || !hook->stands.load(std::memory_order_acquire)) return;
    admitted_ = hook->inline_hook.Rundown().TryEnter();
    if (hook->goes_on) original_ = reinterpret_cast<Fn>(hook->goes_on);
  }
  ~Passing() {
    admitted_.Release();
    site_->inside.fetch_sub(1, std::memory_order_acq_rel);
  }
  Passing(const Passing&) = delete;
  Passing& operator=(const Passing&) = delete;

  bool admitted() const { return admitted_.engaged(); }
  Fn Original() const { return original_; }
  // For a call that is not admitted: the routine at its own address, in a moment.
  Fn AtItsAddress() const {
    WaitForTheRoutine(*site_);
    return reinterpret_cast<Fn>(site_->target.load(std::memory_order_acquire));
  }

 private:
  Site* site_;
  Fn original_ = nullptr;
  kinhook::lifecycle::CallbackRundown::Guard admitted_;
};

}  // namespace gta6d::routines
