#include "plugin/actors.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>

#include "core/asks_at_once.h"
#include "core/model_key.h"
#include "core/stand_step.h"
#include "plugin/fly.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/log.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"
#include "plugin/weapon_things.h"

namespace gta6d::actors {
namespace {

using natives::Args;
using natives::Call;

constexpr uint64_t kSetEntityAsMissionEntity = 0xF7D1A79123E63D77ull;
constexpr uint64_t kSetBlockingOfNonTemporaryEvents = 0x9268240B607556B2ull;
constexpr uint64_t kSetPedKeepTask = 0xF043FD1068E2C789ull;
constexpr uint64_t kTaskStandStill = 0x126CE6A66E641EC1ull;
constexpr uint64_t kSetEntityInvincible = 0x3BD903475A3C78C9ull;

// A put this much higher or lower than where the ped stood is counted (HeightChanges): the game brings the drawn body
// to a new height over the world's time, so while the world stands it is drawn at the old one.
constexpr float kHeightChange = 0.03f;

struct Ask {
  uint64_t id = 0;            // Make's number for it
  bool waiting = false;       // asked, not yet handed to the game
  uint64_t given_at = 0;      // GetTickCount64 when it was handed over
  std::string model;
  float place[3] = {};
  float heading = 0;
  bool grounded = true;
  bool seen = true;
  uint32_t ticket = 0;        // the game is making it
};

struct Order {
  enum Kind { kMove, kShow, kGhost, kRemove } kind;
  uint64_t id;
};

std::mutex g_mutex;           // everything below
std::vector<Actor> g_cast;
std::vector<int> g_still_frames;   // parallel to g_cast: consecutive paused frames with unchanged position
std::vector<Order> g_orders;
std::atomic<bool> g_has_cast{false};
std::atomic<bool> g_has_work{false};   // !g_cast.empty() || !g_asks.empty() || !g_orders.empty()
std::atomic<bool> g_can_set{false};
// Several peds are made at once (the latency pass, 2026-12-18: made one after another, a film's four people took 4.7 s
// to come, the slowest alone 2.1 s): PeopleForSync, and those that take long hold up nobody (core/asks_at_once.h).
// Keep up to 256 completed outcomes so large crowded scenes never lose outcomes before the director polls them.
constexpr size_t kOutcomesKept = 256;   // ended asks nobody read
std::vector<Ask> g_asks;
void UpdateCastFlagsLocked() {
  const bool cast = !g_cast.empty();
  g_has_cast.store(cast, std::memory_order_release);
  g_has_work.store(cast || !g_asks.empty() || !g_orders.empty(), std::memory_order_release);
}
std::vector<Making> g_outcomes;        // the ended asks, by `ask`, until Outcome reads them
uint64_t g_asked = 0;
Making g_making;
// While more are under way than the few: how many at most, since when, and what this step's part of the tick was.
struct Crowd {
  size_t most = 0;
  uint64_t since = 0;
  int ticks = 0;
  double all_ms = 0, worst_ms = 0;
};
Crowd g_crowd;
bool Full() { return AsksFull(g_asks, GetTickCount64(), PeopleForSync(spawn::FastSync())); }   // with g_mutex held
uint64_t g_ids = 0;
int g_frame = 0;
uint64_t g_height_changes = 0;

void PutOnMark(Actor& actor) {
  game::Put(actor.ped, actor.mark, actor.heading);
  // It is put by its feet (SET_ENTITY_COORDS) and read by its middle (GET_ENTITY_COORDS): the game says at once how far
  // that is above them. One height for all, the last ped's put, had every other body's feet up to 11 cm off (2026-12-22).
  float at[3] = {};
  if (game::Where(actor.ped, at, nullptr)) {
    const float up = at[1] - actor.mark[1];
    const bool human = game::Human(actor.ped);
    if (human ? (up > 0.4f && up < 1.6f) : (up >= 0.0f && up < 2.5f)) actor.feet_below = up;
    actor.position[0] = at[0];
    actor.position[1] = at[1] - actor.feet_below;
    actor.position[2] = at[2];
  }
  game::Freeze(actor.ped, true);
  ++actor.puts;
  actor.going = false;
}

// An ask has ended (with g_mutex held): its outcome is kept for Outcome, and is the last one State gives.
void Ended(const Ask& ask, bool failed, const std::string& note, uint64_t actor, uint32_t late = 0) {
  g_making.failed = failed;
  g_making.note = note;
  g_making.late = late;
  g_making.actor = actor;
  g_making.model = ask.model;
  g_making.ask = ask.id;
  ++g_making.serial;
  g_outcomes.push_back(g_making);
  if (g_outcomes.size() > kOutcomesKept) g_outcomes.erase(g_outcomes.begin());
}

void Fail(const Ask& ask, const std::string& why, uint32_t late = 0) {
  Ended(ask, true, why, 0, late);
  log::Line("actors: no ped: %s", why.c_str());
}

// The ped has come: it is made the film's.
void Settle(const natives::Entity& ped, bool seen) {
  Call(kSetEntityAsMissionEntity, Args().E(ped).B(true).B(true));
  game::Show(ped, seen);
  if (seen) game::SetAlpha(ped, 255);
  if (!seen) game::Collides(ped, false);
  Call(kSetBlockingOfNonTemporaryEvents, Args().E(ped).B(true));
  Call(kSetPedKeepTask, Args().E(ped).B(true));
  Call(kTaskStandStill, Args().E(ped).I(-1));
  Call(kSetEntityInvincible, Args().E(ped).B(true));
  game::Unseatable(ped, true);   // the film says when it leaves its seat, not the wall its bike is played into
}

// With g_mutex held: an order that takes nobody out is carried out.
void Carry(const Order& order, Actor& actor) {
  if (order.kind == Order::kMove) {
    if (actor.there && std::fabs(actor.mark[1] - actor.position[1]) > kHeightChange) ++g_height_changes;
    PutOnMark(actor);
  } else if (order.kind == Order::kShow) {
    const bool shown = actor.visible && !actor.ghost;
    game::Show(actor.ped, shown);
    if (shown) game::SetAlpha(actor.ped, 255);
    game::Collides(actor.ped, shown);
  } else if (order.kind == Order::kGhost) {
    // Held first and let go last: without anything to stand on it would fall through the ground.
    const bool shown = actor.visible && !actor.ghost;
    if (!shown) game::Freeze(actor.ped, true);
    game::Collides(actor.ped, shown);
    game::Show(actor.ped, shown);
    if (shown) {
      game::SetAlpha(actor.ped, 255);
      game::Freeze(actor.ped, false);
    }
  }
}

// With g_mutex held, on the script thread: drains all queued orders immediately.
void DrainOrders() {
  if (g_orders.empty()) return;
  std::vector<Order> orders;
  orders.swap(g_orders);
  for (const Order& order : orders) {
    for (size_t i = 0; i < g_cast.size(); ++i) {
      Actor& actor = g_cast[i];
      if (actor.id != order.id) continue;
      if (order.kind != Order::kRemove) {
        Carry(order, actor);
        g_still_frames[i] = 0;
      } else {
        natives::Entity ped = actor.ped;
        if (game::Exists(ped)) game::DeletePed(&ped);
        log::Line("actors: actor %llu is out of the game", static_cast<unsigned long long>(actor.id));
        g_cast.erase(g_cast.begin() + static_cast<ptrdiff_t>(i));
        g_still_frames.erase(g_still_frames.begin() + static_cast<ptrdiff_t>(i));
      }
      break;
    }
  }
}

// With g_mutex held: what the many at once cost, one line when they are through.
void CountTheCrowd(double ms) {
  if (g_asks.size() > kPeopleAsked.few) {
    if (g_crowd.most == 0) g_crowd.since = GetTickCount64();
    g_crowd.most = std::max(g_crowd.most, g_asks.size());
  }
  if (g_crowd.most == 0) return;
  ++g_crowd.ticks;
  g_crowd.all_ms += ms;
  g_crowd.worst_ms = std::max(g_crowd.worst_ms, ms);
  if (!g_asks.empty()) return;
  log::Line("actors: up to %zu asked for at once, for %.1f s: %.2f ms of a tick, at most %.2f", g_crowd.most,
            static_cast<double>(GetTickCount64() - g_crowd.since) / 1000, g_crowd.all_ms / g_crowd.ticks, g_crowd.worst_ms);
  g_crowd = Crowd{};
}

void Step(float) {
  spawn::Step();
  weapon_things::Step();   // what came is held and hidden in this very tick
  game::HoldThoseLetGo();
  if (!g_has_work.load(std::memory_order_acquire) && g_can_set.load(std::memory_order_relaxed)) return;
  const auto start = std::chrono::steady_clock::now();
  std::lock_guard<std::mutex> lock(g_mutex);
  ++g_frame;

  const fly::State view = fly::Get();
  float cam_at[3] = {view.position[0], view.position[1], view.position[2]};
  if (!view.flying) game::Where(game::Player(), cam_at, nullptr);
  const auto dist_sq = [&](const Ask& ask) {
    const float dx = ask.place[0] - cam_at[0];
    const float dz = ask.place[2] - cam_at[2];
    return dx * dx + dz * dz;
  };

  // Pass 1: poll active in-flight asks first so finished spawns immediately free slots,
  // and request collision for the nearest in-flight ped so foreground actors land first.
  const Ask* nearest_in_flight = nullptr;
  float nearest_d2 = 0.0f;
  for (auto ask = g_asks.begin(); ask != g_asks.end();) {
    if (ask->waiting) {
      ++ask;
      continue;
    }
    const spawn::Ticket ticket = spawn::Look(ask->ticket, true);
    if (ticket.stage == spawn::Stage::kFailed || ticket.stage == spawn::Stage::kNone) {
      Fail(*ask, ticket.stage == spawn::Stage::kNone ? "the ask was lost" : ticket.error,
           ticket.stage == spawn::Stage::kFailed ? ticket.late : 0);
      ask = g_asks.erase(ask);
      continue;
    }
    if (ticket.stage != spawn::Stage::kDone) {
      const float d2 = dist_sq(*ask);
      if (!nearest_in_flight || d2 < nearest_d2) {
        nearest_in_flight = &(*ask);
        nearest_d2 = d2;
      }
      ++ask;
      continue;
    }
    Settle(ticket.entity, ask->seen);
    Actor actor;
    actor.id = ++g_ids;
    actor.model = ask->model;
    actor.ped = ticket.entity;
    actor.heading = ask->heading;
    for (int i = 0; i < 3; ++i) actor.mark[i] = actor.position[i] = ask->place[i];
    actor.there = true;
    PutOnMark(actor);
    if (!ask->seen) {
      actor.visible = false;
      actor.ghost = true;
      game::Collides(actor.ped, false);
    }
    g_cast.push_back(actor);
    g_still_frames.push_back(0);
    log::Line("actors: %s is actor %llu (made in %d frames)", actor.model.c_str(), static_cast<unsigned long long>(actor.id),
              ticket.frames);
    Ended(*ask, false, std::string(), actor.id);
    ask = g_asks.erase(ask);
  }
  if (g_frame % 10 == 0 && nearest_in_flight) game::LoadCollisionAt(nearest_in_flight->place);

  // Pass 2: launch waiting asks prioritizing visible foreground actors closest to the camera first.
  while (!spawn::Busy()) {
    size_t best_idx = g_asks.size();
    bool best_seen = false;
    float best_d2 = 0.0f;
    for (size_t i = 0; i < g_asks.size(); ++i) {
      if (!g_asks[i].waiting) continue;
      const float d2 = dist_sq(g_asks[i]);
      const bool better = best_idx == g_asks.size() || (g_asks[i].seen && !best_seen) ||
                          (g_asks[i].seen == best_seen && d2 < best_d2);
      if (better) {
        best_idx = i;
        best_seen = g_asks[i].seen;
        best_d2 = d2;
      }
    }
    if (best_idx == g_asks.size()) break;
    Ask& ask = g_asks[best_idx];
    ask.waiting = false;
    ask.given_at = GetTickCount64();
    float place[3] = {ask.place[0], ask.place[1], ask.place[2]};
    if (!ask.grounded) {
      // The floor under the place: a line straight down from a little above it. Not the ground the
      // game finds from 1,000 m up, which indoors is the roof.
      const float from[3] = {place[0], place[1] + 1.5f, place[2]};
      const float to[3] = {place[0], place[1] - 60.0f, place[2]};
      float hit[3];
      if (game::Probe(from, to, hit, game::Player(), game::kProbeStanding)) place[1] = hit[1];
      ask.place[1] = place[1];
    }
    std::string error;
    ask.ticket = spawn::AskPed(ModelKey(ask.model), game::ToGame(place), ask.heading, &error);
    if (!ask.ticket) {
      Fail(ask, error);
      g_asks.erase(g_asks.begin() + static_cast<ptrdiff_t>(best_idx));
    }
  }
  g_making.busy = Full();
  g_making.asks = g_asks.size();

  DrainOrders();

  // Where each stands now; whether the game still has it, about once a second.
  // Skip redundant game::Where on ghost or frozen/paused unchanged actors (polled at 2 Hz staggered).
  const bool world_runs = WorldWentOn(game_clock::LastRan());
  for (size_t i = 0; i < g_cast.size(); ++i) {
    Actor& actor = g_cast[i];
    if (g_frame % 30 == 0) actor.there = game::Exists(actor.ped);
    if (!actor.there) continue;
    if (world_runs) g_still_frames[i] = 0;
    const bool frozen_still = actor.ghost || (!world_runs && g_still_frames[i] >= 2);
    if (frozen_still && (static_cast<uint64_t>(g_frame) + actor.id) % 30 != 0) continue;
    float at[3];
    if (game::Where(actor.ped, at, nullptr)) {
      const float nx = at[0];
      const float ny = at[1] - actor.feet_below;
      const float nz = at[2];
      const bool moved = std::fabs(nx - actor.position[0]) > 0.001f ||
                         std::fabs(ny - actor.position[1]) > 0.001f ||
                         std::fabs(nz - actor.position[2]) > 0.001f;
      actor.position[0] = nx;
      actor.position[1] = ny;
      actor.position[2] = nz;
      if (!world_runs) g_still_frames[i] = moved ? 0 : std::min(g_still_frames[i] + 1, 10);
    }
  }
  g_making.can = true;
  CountTheCrowd(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  UpdateCastFlagsLocked();
  g_can_set.store(true, std::memory_order_release);
}

}  // namespace

void Init() { script_tick::AddFrame(&Step, "actors"); }

bool Make(const std::string& model, const float place[3], float heading, bool grounded, std::string* error, uint64_t* asked, bool seen) {
  if (model.empty()) {
    *error = "which model?";
    return false;
  }
  if (!script_tick::Get().hooked) {
    *error = "the director is not on the game's script thread";
    return false;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  if (Full()) {
    *error = "other peds are still being made";
    return false;
  }
  Ask ask;
  ask.id = ++g_asked;
  ask.waiting = true;
  ask.model = model;
  for (int i = 0; i < 3; ++i) ask.place[i] = place[i];
  ask.heading = heading;
  ask.grounded = grounded;
  ask.seen = seen;
  g_asks.push_back(ask);
  g_making.busy = Full();
  g_making.asks = g_asks.size();
  UpdateCastFlagsLocked();
  if (asked) *asked = ask.id;
  return true;
}

bool Outcome(uint64_t ask, Making* out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (auto it = g_outcomes.begin(); it != g_outcomes.end(); ++it) {
    if (it->ask != ask) continue;
    *out = *it;
    out->busy = Full();
    out->asks = g_asks.size();
    out->can = g_making.can;
    g_outcomes.erase(it);
    return true;
  }
  return false;
}

bool Asking(uint64_t ask) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Ask& one : g_asks) {
    if (one.id == ask) return true;
  }
  return false;
}

Making State() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_making;
}

std::vector<Actor> List() {
  if (!g_has_cast.load(std::memory_order_acquire)) return {};
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_cast;
}

bool Find(uint64_t id, Actor* out) {
  if (!g_has_cast.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Actor& actor : g_cast) {
    if (actor.id == id) {
      *out = actor;
      return true;
    }
  }
  return false;
}

bool Move(uint64_t id, const float place[3], float heading) {
  if (!g_has_cast.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Actor& actor : g_cast) {
    if (actor.id != id) continue;
    for (int i = 0; i < 3; ++i) actor.mark[i] = place[i];
    actor.heading = heading;
    actor.going = true;
    g_orders.push_back({Order::kMove, id});
    UpdateCastFlagsLocked();
    return true;
  }
  return false;
}

bool SetVisible(uint64_t id, bool visible, bool left_out) {
  if (!g_has_cast.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Actor& actor : g_cast) {
    if (actor.id != id) continue;
    actor.left_out = left_out;
    if (actor.visible != visible) {
      actor.visible = visible;
      g_orders.push_back({Order::kShow, id});
      UpdateCastFlagsLocked();
    }
    return true;
  }
  return false;
}

bool SetGhost(uint64_t id, bool gone) {
  if (!g_has_cast.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Actor& actor : g_cast) {
    if (actor.id != id) continue;
    if (actor.ghost != gone) {
      actor.ghost = gone;
      g_orders.push_back({Order::kGhost, id});
      UpdateCastFlagsLocked();
    }
    return true;
  }
  return false;
}

void DoNow(const std::vector<uint64_t>& ids) {
  if (!g_has_work.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (size_t i = 0; i < g_cast.size(); ++i) {
    Actor& actor = g_cast[i];
    if (std::find(ids.begin(), ids.end(), actor.id) == ids.end()) continue;
    const bool comes = !actor.ghost && std::any_of(g_orders.begin(), g_orders.end(), [&](const Order& order) {
      return order.id == actor.id && order.kind == Order::kGhost;
    });
    for (auto order = g_orders.begin(); order != g_orders.end();) {
      const bool now = order->id == actor.id && order->kind != Order::kRemove && (order->kind != Order::kMove || comes);
      if (now) {
        Carry(*order, actor);
        g_still_frames[i] = 0;
      }
      order = now ? g_orders.erase(order) : std::next(order);
    }
  }
  UpdateCastFlagsLocked();
}

void ApplyOrdersNow() {
  if (!g_has_work.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  DrainOrders();
  UpdateCastFlagsLocked();
}

bool Remove(uint64_t id) {
  if (!g_has_cast.load(std::memory_order_acquire)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Actor& actor : g_cast) {
    if (actor.id != id) continue;
    g_orders.push_back({Order::kRemove, id});
    UpdateCastFlagsLocked();
    return true;
  }
  return false;
}

void RemoveAllNow(std::vector<LeftEntity>* left) {
  std::string error;
  const bool ran = script_tick::Run(
      [] {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (Actor& actor : g_cast) {
          natives::Entity ped = actor.ped;
          if (game::Exists(ped)) game::DeletePed(&ped);
        }
        if (!g_cast.empty()) log::Line("actors: %zu peds taken out of the game", g_cast.size());
        g_cast.clear();
        g_still_frames.clear();
        g_orders.clear();
        UpdateCastFlagsLocked();
      },
      script_tick::kLeavingWaitMs, &error);
  if (ran) return;
  // The job was given up: it never ran, and the cast is as it was.
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Actor& actor : g_cast) {
    if (!actor.ped.valid()) continue;
    LeftEntity one;
    one.a = actor.ped.a;
    one.b = actor.ped.b;
    one.model = ModelKey(actor.model);
    left->push_back(one);
  }
  log::Line("actors: the cast stays in the game (%zu peds, for the next plugin to take out): %s", g_cast.size(), error.c_str());
}

uint64_t HeightChanges() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_height_changes;
}

void HeightChanged() {
  std::lock_guard<std::mutex> lock(g_mutex);
  ++g_height_changes;
  std::fill(g_still_frames.begin(), g_still_frames.end(), 0);
}

}  // namespace gta6d::actors
