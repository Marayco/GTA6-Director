#include "plugin/walker.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "core/game_walk.h"
#include "plugin/actors.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/script_tick.h"

namespace gta6d::walker {
namespace {

using natives::Args;
using natives::Call;

constexpr uint64_t kClearPedTasks = 0xE9500D321E10C3EDull;              // (ped, true, false)
constexpr uint64_t kTaskStandStill = 0x126CE6A66E641EC1ull;             // (ped, -1 for good)
// (ped, the place, move blend ratio, no vehicle, false, driving flags, -1): as the game's scripts send
// a ped somewhere on foot. TASK_GO_STRAIGHT_TO_COORD did nothing for the director's peds.
constexpr uint64_t kTaskGoToCoordAnyMeans = 0x8705C177A43BB734ull;
constexpr int kDrivingFlags = 786603;

// A ped that stands where the game stopped it (core/game_walk.h StaysWhereItStopped) and faces
// within kPutTurn of the plan's way is sent off from where it stands; another is put on the plan's
// place first.
constexpr float kPutTurn = 1.2f;
// Frames between the ped being put and being told: an order of the cast's that was on its way (a
// mark moved in the same tick) has put it by then, and it is unfrozen after that.
constexpr int kSettleFrames = 2;
// Within this of the last point the ped is left to the game's own stop: its speed is not told anew.
constexpr float kLeaveMetres = 1.2f;

struct Going {
  State state;
  WalkedPath path;              // from where the plan has it, through the points (core/game_walk.h)
  WalkPoint from{};
  float heading = 0;
  float ratio_told = 0;
  float told_at = -1;           // state.seconds when the ratio was last told
  bool told = false;            // its ped has the task for `target`
  bool told_end = false;        // and that is the path's end
  WalkPoint target{};
  double slow = 0;              // seconds it has stood near the end
  float pace = 1.0f;            // what its ped makes of a ratio (core/game_walk.h LearntPace)
  float last[3] = {};           // where it was a frame ago
  float at[3] = {};
  float facing = 0;
  int frames = 0;
  double still = 0;             // seconds without way made
  bool halt = false;
  float sent_at = 0;            // state.seconds when it was last sent off from a stand
  float walked = 1.4f;          // the pace its plan last walked at (core/game_walk.h SpeedForThePlan)
  bool jump_asked = false;      // Jump: it is to jump on this tick
  float jump_from = -1;         // state.seconds when it was given its jump; below 0 out of one
  bool jump_seen = false;       // the game has had it jumping since
  bool jump_told = false;       // it has the game's jump (a ped that stood is first sent a step)
  float jump_told_after = -1;   // seconds from the ask until it was given the jump
  float jump_told_speed = 0;    // and how fast it went then
  float jump_seen_after = -1;   // seconds from the ask until the game first had it jumping
  float jump_base = 0;          // its height when it was asked
  float jump_rose = 0;          // the most it has risen over that since
};

// A jump the game has not begun within this (the ped could not) is over; and one that lasts longer.
constexpr float kJumpStartsWithin = 1.0f;   // seconds
constexpr float kJumpLastsAtMost = 2.5f;
// The game's jump begins only for a ped under way: given to one that stood, held or loose, with its tasks cleared
// or not, it did nothing (2026-12-16). One slower than this is sent a step ahead first, and given the jump once it
// goes this fast, or after kJumpStepAtMost.
constexpr float kJumpsFrom = 1.1f;          // metres a second
constexpr float kJumpStepAtMost = 1.5f;     // seconds
constexpr float kJumpStepMetres = 3.0f;
constexpr float kJumpStepSpeed = 2.0f;      // metres a second

std::mutex g_mutex;
std::vector<Going> g_going;

float Flat(const float a[3], const WalkPoint& b) { return std::hypot(a[0] - b[0], a[2] - b[2]); }

float Turn(float from, float to) {
  constexpr float kPi = 3.14159265f;
  float turn = std::fmod(to - from, 2.0f * kPi);
  if (turn > kPi) turn -= 2.0f * kPi;
  if (turn < -kPi) turn += 2.0f * kPi;
  return std::fabs(turn);
}

void Tell(const natives::Entity& ped, const WalkPoint& point, float ratio) {
  const float place[3] = {point[0], point[1], point[2]};
  Call(kTaskGoToCoordAnyMeans,
       Args().E(ped).V(game::ToGame(place)).F(ratio).E(natives::Entity{}).B(false).I(kDrivingFlags).F(-1.0f));
}

void Step(float seconds) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (size_t i = 0; i < g_going.size();) {
    Going& going = g_going[i];
    actors::Actor actor;
    const bool there = actors::Find(going.state.actor, &actor) && actor.there;
    if (going.halt || !there) {
      if (there) {
        Call(kClearPedTasks, Args().E(actor.ped).B(true).B(false));
        Call(kTaskStandStill, Args().E(actor.ped).I(-1));
      }
      g_going.erase(g_going.begin() + static_cast<ptrdiff_t>(i));
      continue;
    }
    ++i;
    State& state = going.state;
    const float from[3] = {going.from[0], going.from[1], going.from[2]};
    if (going.frames == 0) {
      float facing = going.heading;
      float where[3] = {};
      game::Where(actor.ped, where, &facing);
      if (!StaysWhereItStopped(actor.position, from) || Turn(facing, going.heading) > kPutTurn) {
        game::Put(actor.ped, from, going.heading);
      }
      std::copy(actor.position, actor.position + 3, going.at);
      going.facing = facing;
    }
    if (going.frames++ < kSettleFrames) continue;
    if (going.frames == kSettleFrames + 1) {
      game::Freeze(actor.ped, false);
      Call(kClearPedTasks, Args().E(actor.ped).B(true).B(false));
      std::copy(actor.position, actor.position + 3, going.last);
    }
    std::copy(actor.position, actor.position + 3, going.at);
    float where[3] = {};
    game::Where(actor.ped, where, &going.facing);
    state.seconds += seconds;
    const float step = std::hypot(actor.position[0] - going.last[0], actor.position[2] - going.last[2]);
    std::copy(actor.position, actor.position + 3, going.last);
    state.gone += step;
    if (seconds > 0) state.speed += (step / seconds - state.speed) * std::min(1.0f, seconds * 8.0f);
    if (state.moved_after < 0 && Flat(actor.position, going.from) > 0.05f) state.moved_after = state.seconds;
    // A jump of its take: the game's own, from where it is and on the way it goes. Its go-to waits, and is
    // told anew once it has landed.
    if (going.jump_asked) {
      going.jump_asked = false;
      going.jump_from = state.seconds;
      going.jump_told = false;
      going.jump_told_after = -1;
      going.jump_seen = false;
      going.jump_seen_after = -1;
      going.jump_base = actor.position[1];
      going.jump_rose = 0;
      ++state.jumps;
      if (state.speed < kJumpsFrom) {
        const WalkPoint ahead{actor.position[0] - std::sin(going.facing) * kJumpStepMetres, actor.position[1],
                              actor.position[2] - std::cos(going.facing) * kJumpStepMetres};
        Tell(actor.ped, ahead, MoveRatioForSpeed(kJumpStepSpeed));
      }
    }
    if (going.jump_from >= 0) {
      const float since = state.seconds - going.jump_from;
      if (!going.jump_told && (state.speed >= kJumpsFrom || since >= kJumpStepAtMost)) {
        game::Jump(actor.ped);
        going.jump_told = true;
        going.jump_told_after = since;
        going.jump_told_speed = state.speed;
      }
      const bool in_it = going.jump_told && game::Jumping(actor.ped);
      if (in_it && !going.jump_seen) going.jump_seen_after = since;
      going.jump_seen = going.jump_seen || in_it;
      going.jump_rose = std::max(going.jump_rose, actor.position[1] - going.jump_base);
      const float told_since = going.jump_told ? since - going.jump_told_after : 0.0f;
      if ((going.jump_seen && !in_it) || (going.jump_told && !going.jump_seen && told_since > kJumpStartsWithin) ||
          since > kJumpLastsAtMost) {
        log::Line("walker: actor %llu %s its jump after %.2f s (given it at %.2f s, %.2f m/s; in it from %.2f s), %.2f m up at most",
                  static_cast<unsigned long long>(state.actor), going.jump_seen ? "landed from" : "was not seen in", since,
                  going.jump_told_after, going.jump_told_speed, going.jump_seen_after, going.jump_rose);
        going.jump_from = -1;
        going.told = false;   // sent on along its path
      }
    }
    state.jumping = going.jump_from >= 0;

    // Where it is along the path, and the place ahead of it to send it to (core/game_walk.h).
    const Pursuit pursuit = Pursue(going.path, actor.position, state.along, state.speed_asked);
    state.along = pursuit.along;
    state.to_go = going.path.metres() - pursuit.along;
    size_t leg = 0;
    while (leg + 2 < going.path.points.size() && going.path.reached[leg + 1] <= pursuit.along) ++leg;
    state.next = leg;
    // No further than where its plan next stands (a take's pause): the game's own stop brings it to a
    // stand there (core/game_walk.h CarrotBeforeAStand).
    bool at_stand = false;
    const float stand = state.stand_at >= 0 && state.stand_at < going.path.metres() - 0.05f ? state.stand_at : -1.0f;
    const float carrot_at = CarrotBeforeAStand(pursuit.carrot, pursuit.along, stand, &at_stand);
    const bool to_end = pursuit.to_end && !at_stand;
    const bool waiting = at_stand && carrot_at - pursuit.along < kWaitsWithin;
    state.held = waiting;
    const WalkPoint carrot = PlaceOn(going.path, carrot_at);
    const float from_end = Flat(actor.position, going.path.points.back());

    // The speed for where the plan has it, as a ratio.
    going.walked = WalkedPace(going.walked, state.speed_asked, seconds);
    float speed = SpeedForThePlan(state.speed_asked, going.walked, state.wanted >= 0 ? state.wanted - state.along : 0.0f);
    if (state.wanted >= 0) {
      const float behind = state.wanted - state.along;
      if (state.moved_after >= 0) state.worst = std::max(state.worst, std::fabs(behind));
      speed = SteeredSpeed(speed, behind);
    }
    // Near the end, and near a place it is to stand at, it is left to the game's own stop.
    const bool leave = (going.told_end && from_end < kLeaveMetres) || (at_stand && carrot_at - pursuit.along < kLeaveMetres);
    // What this ped makes of its ratio, once it is under way with it.
    if (going.told && !leave && !state.jumping && state.moved_after >= 0 && state.seconds - state.moved_after > 1.5f &&
        state.seconds - going.sent_at > 1.5f) {
      going.pace = LearntPace(going.pace, state.speed, SpeedOfMoveRatio(going.ratio_told), seconds);
    }
    state.pace = going.pace;
    const float ratio = MoveRatioForSpeed(speed / going.pace);
    const bool faster = going.told && !leave && std::fabs(ratio - going.ratio_told) >= kRetellRatio &&
                        state.seconds - going.told_at >= kRetellSeconds;
    const float carrot_moved = std::hypot(carrot[0] - going.target[0], carrot[2] - going.target[2]);
    const bool further = going.told && !going.told_end &&
                         (carrot_moved >= CarrotStep(state.speed_asked) || (to_end && carrot_moved > 0.02f));
    if (!waiting && !state.jumping && (!going.told || faster || further)) {
      if (going.told && faster && !further) ++state.retold;
      if (state.speed < 0.3f) going.sent_at = state.seconds;   // sent off from a stand: it gathers speed first
      going.told = true;
      going.told_end = to_end;
      going.target = carrot;
      going.ratio_told = ratio;
      going.told_at = state.seconds;
      state.ratio = ratio;
      Tell(actor.ped, carrot, ratio);
    }
    // It stands at the end: there, or as near as the game brings it.
    going.slow = going.told_end && from_end < 0.5f && state.speed < 0.08f ? going.slow + seconds : 0;
    if (going.told_end && state.arrived_after < 0 && ((from_end < 0.12f && state.speed < 0.15f) || going.slow > 0.5)) {
      state.arrived_after = state.seconds;
    }
    // No way made for three seconds, and not there: the game has no way for it.
    going.still = step > 0.002f || state.arrived_after >= 0 || waiting || state.jumping ? 0 : going.still + seconds;
    if (going.still > 3.0 && !state.gave_up) {
      state.gave_up = true;
      log::Line("walker: actor %llu makes no way %.2f m along its path of %.2f m",
                static_cast<unsigned long long>(state.actor), state.along, going.path.metres());
    }
  }
}

Going* Find(uint64_t actor) {
  for (Going& going : g_going) {
    if (going.state.actor == actor && !going.halt) return &going;
  }
  return nullptr;
}

}  // namespace

void Init() { script_tick::AddFrame(&Step); }

void Go(uint64_t actor, std::vector<WalkPoint> points, float speed, const WalkPoint& from, float heading) {
  if (points.empty()) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Going& going : g_going) {
    if (going.state.actor == actor) going.halt = true;   // what it did before ends first
  }
  Going going;
  going.state.actor = actor;
  going.state.speed_asked = speed;
  going.state.ratio = MoveRatioForSpeed(speed);
  going.state.points = points.size();
  going.from = from;
  going.heading = heading;
  going.path = MakeWalkedPath(from, points);
  // After the halted ones: the step ends those first (they are before it in the list).
  g_going.push_back(std::move(going));
}

void Steer(uint64_t actor, float metres, float speed, float stand_at) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (Going* going = Find(actor)) {
    going->state.wanted = metres < 0 ? -1.0f : metres;
    going->state.stand_at = stand_at < 0 ? -1.0f : stand_at;
    if (speed >= 0) going->state.speed_asked = speed;
  }
}

void Jump(uint64_t actor) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (Going* going = Find(actor)) going->jump_asked = true;
}

void Halt(uint64_t actor) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Going& going : g_going) {
    if (going.state.actor == actor) going.halt = true;
  }
}

bool Walking(uint64_t actor) {
  std::lock_guard<std::mutex> lock(g_mutex);
  return Find(actor) != nullptr;
}

bool Busy(uint64_t actor) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Going& going : g_going) {
    if (going.state.actor == actor) return true;
  }
  return false;
}

bool GaveUp(uint64_t actor) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const Going* going = Find(actor);
  return going && going->state.gave_up;
}

bool Arrived(uint64_t actor) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const Going* going = Find(actor);
  return going && going->state.arrived_after >= 0;
}

bool Where(uint64_t actor, float position[3], float* heading) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const Going* going = Find(actor);
  if (!going) return false;
  const bool begun = going->frames > kSettleFrames;
  if (!begun) return false;   // not yet sent off: it stands where the keeper has it
  for (int i = 0; i < 3; ++i) position[i] = going->at[i];
  if (heading) *heading = going->facing;
  return true;
}

std::vector<State> States() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<State> out;
  for (const Going& going : g_going) {
    if (!going.halt) out.push_back(going.state);
  }
  return out;
}

}  // namespace gta6d::walker
