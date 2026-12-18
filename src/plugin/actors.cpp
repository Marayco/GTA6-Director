#include "plugin/actors.h"

#include <cmath>
#include <mutex>

#include "core/model_key.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"

namespace gta6d::actors {
namespace {

using natives::Args;
using natives::Call;

constexpr uint64_t kSetEntityAsMissionEntity = 0xF7D1A79123E63D77ull;
constexpr uint64_t kSetBlockingOfNonTemporaryEvents = 0x9268240B607556B2ull;
constexpr uint64_t kSetPedKeepTask = 0xF043FD1068E2C789ull;
constexpr uint64_t kTaskStandStill = 0x126CE6A66E641EC1ull;
constexpr uint64_t kSetEntityInvincible = 0x3BD903475A3C78C9ull;

// A ped is put by its feet (SET_ENTITY_COORDS) and read by its middle (GET_ENTITY_COORDS), which
// is about a metre higher: 1.027 m on the two story models measured on build 1.0.2.1 (2026-12-15).
// Measured again on every ped made, a few frames after it was put on its mark.
constexpr float kFeetGuess = 1.027f;
constexpr int kMeasureAfter = 4;   // frames after a put
// A put this much higher or lower than where the ped stood is counted (HeightChanges): the game brings the drawn body
// to a new height over the world's time, so while the world stands it is drawn at the old one.
constexpr float kHeightChange = 0.03f;

struct Ask {
  uint64_t id = 0;            // Make's number for it
  bool waiting = false;       // asked, not yet handed to the game
  std::string model;
  float place[3] = {};
  float heading = 0;
  bool grounded = true;
  uint32_t ticket = 0;        // the game is making it
};

struct Order {
  enum Kind { kMove, kShow, kGhost, kRemove } kind;
  uint64_t id;
};

std::mutex g_mutex;           // everything below
std::vector<Actor> g_cast;
std::vector<Order> g_orders;
// Several peds are made at once (the latency pass, 2026-12-18: made one after another, a film's four people took 4.7 s
// to come, the slowest alone 2.1 s). One place of the game's four (spawn.h) is left for a vehicle or a weapon.
constexpr size_t kAsksAtOnce = 3;
constexpr size_t kOutcomesKept = 64;   // ended asks nobody read
std::vector<Ask> g_asks;
std::vector<Making> g_outcomes;        // the ended asks, by `ask`, until Outcome reads them
uint64_t g_asked = 0;
Making g_making;
uint64_t g_ids = 0;
float g_feet = kFeetGuess;
int g_frame = 0;
uint64_t g_height_changes = 0;

// Frames since each actor was last put on its mark, by its id (for the measuring).
struct Put {
  uint64_t id = 0;
  int frame = 0;
};
std::vector<Put> g_puts;

void PutOnMark(const Actor& actor) {
  game::Put(actor.ped, actor.mark, actor.heading);
  game::Freeze(actor.ped, true);
  for (Put& put : g_puts) {
    if (put.id == actor.id) {
      put.frame = g_frame;
      return;
    }
  }
  g_puts.push_back({actor.id, g_frame});
}

// An ask has ended (with g_mutex held): its outcome is kept for Outcome, and is the last one State gives.
void Ended(const Ask& ask, bool failed, const std::string& note, uint64_t actor) {
  g_making.failed = failed;
  g_making.note = note;
  g_making.actor = actor;
  g_making.model = ask.model;
  g_making.ask = ask.id;
  ++g_making.serial;
  g_outcomes.push_back(g_making);
  if (g_outcomes.size() > kOutcomesKept) g_outcomes.erase(g_outcomes.begin());
}

void Fail(const Ask& ask, const std::string& why) {
  Ended(ask, true, why, 0);
  log::Line("actors: no ped: %s", why.c_str());
}

// The ped has come: it is made the film's.
void Settle(const natives::Entity& ped) {
  Call(kSetEntityAsMissionEntity, Args().E(ped).B(true).B(true));
  game::Show(ped, true);
  Call(kSetBlockingOfNonTemporaryEvents, Args().E(ped).B(true));
  Call(kSetPedKeepTask, Args().E(ped).B(true));
  Call(kTaskStandStill, Args().E(ped).I(-1));
  Call(kSetEntityInvincible, Args().E(ped).B(true));
}

void Step(float) {
  spawn::Step();
  std::lock_guard<std::mutex> lock(g_mutex);
  ++g_frame;

  for (auto ask = g_asks.begin(); ask != g_asks.end();) {
    if (ask->waiting && spawn::Busy()) {
      // The game is making as much as it takes at once: this ask's turn comes.
      ++ask;
      continue;
    }
    if (ask->waiting) {
      ask->waiting = false;
      float place[3] = {ask->place[0], ask->place[1], ask->place[2]};
      if (!ask->grounded) {
        // The floor under the place: a line straight down from a little above it. Not the ground the
        // game finds from 1,000 m up, which indoors is the roof.
        const float from[3] = {place[0], place[1] + 1.5f, place[2]};
        const float to[3] = {place[0], place[1] - 60.0f, place[2]};
        float hit[3];
        if (game::Probe(from, to, hit, game::Player(), game::kProbeStanding)) place[1] = hit[1];
        ask->place[1] = place[1];
      }
      std::string error;
      ask->ticket = spawn::AskPed(ModelKey(ask->model), game::ToGame(place), ask->heading, &error);
      if (!ask->ticket) {
        Fail(*ask, error);
        ask = g_asks.erase(ask);
        continue;
      }
      ++ask;
      continue;
    }
    // The ground there loaded: the game waits for it before it puts the ped down.
    if (g_frame % 10 == 0) game::LoadCollisionAt(ask->place);
    const spawn::Ticket ticket = spawn::Look(ask->ticket, true);
    if (ticket.stage == spawn::Stage::kFailed || ticket.stage == spawn::Stage::kNone) {
      Fail(*ask, ticket.stage == spawn::Stage::kNone ? "the ask was lost" : ticket.error);
      ask = g_asks.erase(ask);
      continue;
    }
    if (ticket.stage != spawn::Stage::kDone) {
      ++ask;
      continue;
    }
    Settle(ticket.entity);
    Actor actor;
    actor.id = ++g_ids;
    actor.model = ask->model;
    actor.ped = ticket.entity;
    actor.heading = ask->heading;
    for (int i = 0; i < 3; ++i) actor.mark[i] = actor.position[i] = ask->place[i];
    actor.there = true;
    PutOnMark(actor);
    g_cast.push_back(actor);
    log::Line("actors: %s is actor %llu (made in %d frames)", actor.model.c_str(), static_cast<unsigned long long>(actor.id),
              ticket.frames);
    Ended(*ask, false, std::string(), actor.id);
    ask = g_asks.erase(ask);
  }
  g_making.busy = g_asks.size() >= kAsksAtOnce;
  g_making.asks = g_asks.size();

  std::vector<Order> orders;
  orders.swap(g_orders);
  for (const Order& order : orders) {
    for (size_t i = 0; i < g_cast.size(); ++i) {
      Actor& actor = g_cast[i];
      if (actor.id != order.id) continue;
      if (order.kind == Order::kMove) {
        if (actor.there && std::fabs(actor.mark[1] - actor.position[1]) > kHeightChange) ++g_height_changes;
        PutOnMark(actor);
      } else if (order.kind == Order::kShow) {
        game::Show(actor.ped, actor.visible && !actor.ghost);
      } else if (order.kind == Order::kGhost) {
        // Held first and let go last: without anything to stand on it would fall through the ground.
        if (actor.ghost) game::Freeze(actor.ped, true);
        game::Collides(actor.ped, !actor.ghost);
        game::Show(actor.ped, actor.visible && !actor.ghost);
        if (!actor.ghost) game::Freeze(actor.ped, false);
      } else {
        natives::Entity ped = actor.ped;
        if (game::Exists(ped)) game::DeletePed(&ped);
        log::Line("actors: actor %llu is out of the game", static_cast<unsigned long long>(actor.id));
        for (size_t p = 0; p < g_puts.size(); ++p) {
          if (g_puts[p].id == actor.id) {
            g_puts.erase(g_puts.begin() + static_cast<ptrdiff_t>(p));
            break;
          }
        }
        g_cast.erase(g_cast.begin() + static_cast<ptrdiff_t>(i));
      }
      break;
    }
  }

  // Where each stands now; whether the game still has it, about once a second.
  for (Actor& actor : g_cast) {
    if (g_frame % 30 == 0) actor.there = game::Exists(actor.ped);
    if (!actor.there) continue;
    float at[3];
    if (game::Where(actor.ped, at, nullptr)) {
      for (const Put& put : g_puts) {
        // Standing on its mark, a few frames after it was put there: how high its middle is.
        const float up = at[1] - actor.mark[1];
        if (put.id == actor.id && g_frame - put.frame == kMeasureAfter && std::fabs(at[0] - actor.mark[0]) < 0.05f &&
            std::fabs(at[2] - actor.mark[2]) < 0.05f && up > 0.4f && up < 1.6f) {
          g_feet = up;
        }
      }
      actor.position[0] = at[0];
      actor.position[1] = at[1] - g_feet;
      actor.position[2] = at[2];
    }
  }
  g_making.can = true;
}

}  // namespace

void Init() { script_tick::AddFrame(&Step, "actors"); }

bool Make(const std::string& model, const float place[3], float heading, bool grounded, std::string* error, uint64_t* asked) {
  if (model.empty()) {
    *error = "which model?";
    return false;
  }
  if (!script_tick::Get().hooked) {
    *error = "the director is not on the game's script thread";
    return false;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_asks.size() >= kAsksAtOnce) {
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
  g_asks.push_back(ask);
  g_making.busy = g_asks.size() >= kAsksAtOnce;
  g_making.asks = g_asks.size();
  if (asked) *asked = ask.id;
  return true;
}

bool Outcome(uint64_t ask, Making* out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (auto it = g_outcomes.begin(); it != g_outcomes.end(); ++it) {
    if (it->ask != ask) continue;
    *out = *it;
    out->busy = g_asks.size() >= kAsksAtOnce;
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
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_cast;
}

bool Find(uint64_t id, Actor* out) {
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
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Actor& actor : g_cast) {
    if (actor.id != id) continue;
    for (int i = 0; i < 3; ++i) actor.mark[i] = place[i];
    actor.heading = heading;
    g_orders.push_back({Order::kMove, id});
    return true;
  }
  return false;
}

bool SetVisible(uint64_t id, bool visible) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Actor& actor : g_cast) {
    if (actor.id != id) continue;
    if (actor.visible != visible) {
      actor.visible = visible;
      g_orders.push_back({Order::kShow, id});
    }
    return true;
  }
  return false;
}

bool SetGhost(uint64_t id, bool gone) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Actor& actor : g_cast) {
    if (actor.id != id) continue;
    if (actor.ghost != gone) {
      actor.ghost = gone;
      g_orders.push_back({Order::kGhost, id});
    }
    return true;
  }
  return false;
}

bool Remove(uint64_t id) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Actor& actor : g_cast) {
    if (actor.id != id) continue;
    g_orders.push_back({Order::kRemove, id});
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
        g_puts.clear();
        g_orders.clear();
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

float FeetBelow() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_feet;
}

uint64_t HeightChanges() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_height_changes;
}

void HeightChanged() {
  std::lock_guard<std::mutex> lock(g_mutex);
  ++g_height_changes;
}

}  // namespace gta6d::actors
