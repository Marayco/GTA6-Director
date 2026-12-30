#include "plugin/mission.h"

#include <windows.h>

#include <atomic>
#include <mutex>
#include <vector>

#include "core/load_fade.h"
#include "plugin/fly.h"
#include "plugin/game.h"
#include "plugin/heat.h"
#include "plugin/hunt.h"
#include "plugin/keys.h"
#include "core/health.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/picture.h"
#include "plugin/script_gate.h"
#include "plugin/script_tick.h"

namespace gta6d::mission {
namespace {

constexpr uint64_t kGetPlayerWantedLevel = 0xF6740262543ACD06ull;
constexpr uint64_t kClearPlayerWantedLevel = 0x6D738559B1B46693ull;
constexpr uint64_t kLookEveryMs = 250;
constexpr uint64_t kAskAgainMs = 10000;    // a thread still there this long after it was asked is asked again
constexpr uint64_t kSettleMs = 30000;      // after a mission ended: the wanted level it left is cleared

std::mutex g_mutex;
State g_state;
std::atomic<bool> g_active{false};
std::atomic<bool> g_poll_requested{false};

// Owned by the script thread.
uint64_t g_looked = 0;
uint64_t g_settings_seen = ~0ull;
bool g_wish = false;
int32_t g_asked = 0;          // the thread asked to exit
uint64_t g_asked_at = 0;
uint64_t g_settle_until = 0;
std::vector<uint32_t> g_held;   // what this module holds at the gate
LoadFadeWatch g_load_fade;      // the black screen a load leaves when its mission is held

void Tell(const State& state) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_state = state;
}

// The person lets the mission run: the gate lets its scripts through again. Nothing here can
// start the mission (the flow's own call cannot be played back, plugin/script_gate.h): the game
// starts it when it next asks for it, which is when the save is loaded.
void LetRun(State* state) {
  for (const uint32_t hash : g_held) script_gate::Hold(hash, false);
  if (state->script) log::Line("mission: 0x%08X is no longer held; the game starts it when it next asks for it", state->script);
  state->script = 0;
  g_held.clear();
  g_asked = 0;
  g_settle_until = 0;
}

void Step(float) {
  if (script_gate::Left()) return;   // the wish is not kept on the way out: the gate would go in again behind it
  const uint64_t revision = keys::Revision();
  if (revision == g_settings_seen && !g_active.load(std::memory_order_relaxed) &&
      !g_poll_requested.load(std::memory_order_relaxed) && !fly::CameraOn()) {
    return;
  }
  const uint64_t now = GetTickCount64();
  if (revision == g_settings_seen && now - g_looked < kLookEveryMs) return;
  g_looked = now;
  g_poll_requested.store(false, std::memory_order_relaxed);
  State state;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    state = g_state;
  }
  if (revision != g_settings_seen) {
    g_settings_seen = revision;
    const bool wish = keys::Get().hold_mission;
    if (g_wish && !wish) LetRun(&state);
    g_wish = wish;
  }
  state.wish = g_wish;
  state.can = script_gate::Get().on;
  if (g_wish && !state.can) {
    std::string error;
    state.can = script_gate::Install(&error);
    state.problem = error;
    log::Off(health::part::kMissions, state.can ? std::string() : error);
  }
  state.refused = script_gate::Get().refused;

  const natives::Entity player = game::Player();
  const int32_t own = script_gate::ThisThread();
  const int32_t owner = player.valid() ? script_gate::OwnerOf(player) : 0;
  const bool mission = owner > 0 && owner != own;
  state.thread = mission ? owner : 0;
  if (g_wish && state.can && mission) {
    const uint32_t hash = script_gate::HashOf(owner);
    if (hash && !script_gate::Held(hash)) {
      if (script_gate::Hold(hash, true)) g_held.push_back(hash);
    }
    if (hash && (g_asked != owner || now - g_asked_at > kAskAgainMs)) {
      log::Line("mission: script 0x%08X (thread %d) has the player: asked to exit, and held", hash, owner);
      script_gate::AskToExit(owner);
      g_asked = owner;
      g_asked_at = now;
      state.script = hash;
    }
  } else if (g_asked && !mission && player.valid()) {
    // The thread asked has gone and the player is nobody's: the mission ended.
    log::Line("mission: 0x%08X ended; the game goes on without it", state.script);
    g_asked = 0;
    state.ended++;
    g_settle_until = now + kSettleMs;
    hunt::Forget();   // the stars kept from before were the mission's
  }
  if (now < g_settle_until && player.valid() && !mission) {
    if (natives::Call(kGetPlayerWantedLevel, natives::Args().E(player)).Int() > 0) {
      natives::Call(kClearPlayerWantedLevel, natives::Args().E(player));
      log::Line("mission: the wanted level the mission left was cleared");
      heat::ClearAsync();
    }
  }
  // The load's fade, which the held mission would have had lifted (plugin/picture.h).
  if (g_wish && state.can) {
    const picture::Fade fade = picture::Look();
    if (LiftLoadFadeNow(&g_load_fade, true, player.valid(), mission, fade.known && fade.load_out, now)) {
      picture::LiftLoadFade(800);
    }
  } else {
    LiftLoadFadeNow(&g_load_fade, false, player.valid(), mission, false, now);
  }
  state.held = g_wish && state.can && !mission;
  g_active.store(g_wish || g_asked != 0 || now < g_settle_until || !g_held.empty(), std::memory_order_relaxed);
  Tell(state);
}

}  // namespace

void Init() { script_tick::AddFrame(&Step, "mission"); }

State Get() {
  g_poll_requested.store(true, std::memory_order_relaxed);
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_state;
}

}  // namespace gta6d::mission
