#include "plugin/walker.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <mutex>

#include "core/game_walk.h"
#include "plugin/actors.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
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
// (ped, rate): its legs played faster, at most 1.15 (core/game_walk.h LegRateForSpeed); told every frame while it is
// over 1, as Kerosene's Run Speed does (src/player.cpp).
constexpr uint64_t kSetPedMoveRateOverride = 0x5AF5C62EF7A407F0ull;
// A runner behind its plan pushed along the ground (core/game_walk.h RunPushForce), as Kerosene's Run Speed does, and
// only while it is on its feet on the ground: in the air a push would add up (src/player.cpp runBoost). (ped, force
// type 1, the force, no offset, bone 0, a world direction, no up, the force relative, false, true), as Kerosene pushes
// a ped the way a world vector says (src/engine_vicehook.cpp push).
constexpr uint64_t kApplyForceToEntity = 0xCCC0F63B0EA170A2ull;
constexpr uint64_t kIsEntityInAir = 0xB68DFF497791C813ull;   // (ped)
constexpr uint64_t kIsPedFalling = 0x0E3B205C046D5EFDull;    // (ped)
constexpr uint64_t kIsPedRagdoll = 0xA7E3A4AAB81B1688ull;    // (ped)
constexpr uint64_t kIsPedOnFoot = 0x4C80A64DFE011982ull;     // (ped)
constexpr float kPushTurn = 0.6f;   // radians between the way it faces and the way to its carrot, at most

// Turning on the spot (core/game_walk.h TurnOnTheSpot): a ped that stands while its plan stands faces the way the plan
// does, and one sent off from a stand faces its way before it goes.
constexpr float kTurnsBelow = 0.8f;   // metres a second: slower, it is turned; faster, the go-to steers it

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
  float rate_told = 1.0f;       // its legs' rate (kSetPedMoveRateOverride)
  RunPush push;                 // a runner behind its plan pushed along (core/game_walk.h)
  bool run = false;
  bool kept = false;            // the director puts it on its plan (Steer)
  float shifted[2] = {0, 0};    // ... by this much since the last tick (Shifted)
  float legs = 0;               // metres a second its own legs give it, over the last moments
  float put_for = 0;            // seconds until its way over the ground is its legs' again (Shifted)
  bool posing = false;
  bool held_still = false;      // frozen where it is while the film is held (Hold)
  bool between = false;         // ... and between two steps of a video's world (BetweenSteps)
  float face = NAN;             // the way its plan faces now (Steer); not a number when nobody said
  float stalled = 0;            // seconds it has stood while its plan runs (before a corner it was sent to)
  bool seen = true;             // the camera sees it (Seen)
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
bool g_pose = false;
bool g_hold = false;            // Hold: a paused or frozen film holds its walkers where they are
bool g_keep = true;             // Keep: walkers are shifted onto their plans
uint64_t g_trace_actor = 0;     // Trace: one line a tick about this actor's walk into the log, until g_trace_until
ULONGLONG g_trace_until = 0;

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

void Step(float) {
  // The world's seconds in which they went from where the last tick saw them to where they are. While the world stands it
  // moves a hair a frame (its timer's least step), by which nothing is measured.
  const double moved = game_clock::Last().world;
  const float seconds = moved > 1e-4 ? static_cast<float>(moved) : 0.0f;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (size_t i = 0; i < g_going.size();) {
    Going& going = g_going[i];
    actors::Actor actor;
    const bool there = actors::Find(going.state.actor, &actor) && actor.there;
    if (going.halt || !there) {
      if (there) {
        if ((going.held_still || going.between) && !actor.ghost) game::Freeze(actor.ped, false);   // (a ghost would fall)
        if (going.rate_told != 1.0f) Call(kSetPedMoveRateOverride, Args().E(actor.ped).F(1.0f));
        Call(kClearPedTasks, Args().E(actor.ped).B(true).B(false));
        Call(kTaskStandStill, Args().E(actor.ped).I(-1));
      }
      g_going.erase(g_going.begin() + static_cast<ptrdiff_t>(i));
      continue;
    }
    ++i;
    State& state = going.state;
    // Held: frozen where it is (the game's time scale 0 still lets about a hundredth of the time by, and a held
    // runner crept 5 cm a second), and nothing counted: three seconds without way would give its walk up.
    // Warm the native gait in place. Director keeps the runner on the exact
    // camera mark, so distance travelled cannot tell us when to hold the pose.
    if (g_hold || (g_pose && going.posing && state.seconds >= 1.35f)) {
      if (!going.held_still) game::Freeze(actor.ped, true);
      going.held_still = true;
      going.between = false;
      continue;
    }
    bool measured_anew = false;   // it was let go in this tick: how it went before says nothing of its legs
    if (going.held_still) {
      going.held_still = false;
      if (!actor.ghost) game::Freeze(actor.ped, false);
      std::copy(actor.position, actor.position + 3, going.last);
      going.shifted[0] = going.shifted[1] = 0;
      measured_anew = true;
      if (!going.run) going.told = false;   // a running task survives the hold; another is told again
    }
    going.posing = g_pose && state.wanted >= 0;
    const float from[3] = {going.from[0], going.from[1], going.from[2]};
    if (going.frames == 0) {
      float facing = going.heading;
      float where[3] = {};
      game::Where(actor.ped, where, &facing);
      if (going.posing || !StaysWhereItStopped(actor.position, from) || Turn(facing, going.heading) > kPutTurn) {
        game::Put(actor.ped, from, going.heading);
      } else if (state.wanted >= 0 && Flat(actor.position, going.from) < .08f &&
                 std::fabs(actor.position[1] - from[1]) < .25f) {
        // The actors step already placed this timeline walker on its mark.
        // Start the task this tick. Only a new placement needs to settle.
        going.frames = kSettleFrames;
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
    // Under way it lives in its world's time: a tick in which the world stood (most of a video's) is none of its ticks, or
    // the way it was put in it was lost to its speed, and it was taken for one who stands.
    if (seconds <= 0 && going.told) {
      // Its legs' rate holds for one frame, and the next may move the world.
      if (going.rate_told > 1.0f) Call(kSetPedMoveRateOverride, Args().E(actor.ped).F(going.rate_told));
      continue;
    }
    state.seconds += seconds;
    const float step_x = actor.position[0] - going.last[0], step_z = actor.position[2] - going.last[2];
    const float step = std::hypot(step_x, step_z);
    const float own_x = step_x - going.shifted[0], own_z = step_z - going.shifted[1];
    std::copy(actor.position, actor.position + 3, going.last);
    going.shifted[0] = going.shifted[1] = 0;
    state.gone += step;
    if (seconds > 0 && !measured_anew) {
      state.speed += (step / seconds - state.speed) * std::min(1.0f, seconds * 8.0f);
      going.legs += (std::hypot(own_x, own_z) / seconds - going.legs) * std::min(1.0f, seconds * 8.0f);
      // Put on its plan it makes no way of its own on the ground, whatever its legs do: nothing is learnt of its pace.
      going.put_for = own_x != step_x || own_z != step_z ? 1.0f : std::max(0.0f, going.put_for - seconds);
    }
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

    // The pace it goes at: the plan's, or behind it the pace the plan last walked at (core/game_walk.h). The place it
    // is sent to lies as far ahead as that pace wants: by the plan's own speed a runner behind a plan come to its stand
    // was sent three metres on, slowed for it and crept the last 5 m (2026-12-16).
    going.walked = WalkedPace(going.walked, state.speed_asked, seconds);
    const float planned = SpeedForThePlan(state.speed_asked, going.walked, state.wanted >= 0 ? state.wanted - state.along : 0.0f);
    // Where it is along the path, and the place ahead of it to send it to (core/game_walk.h).
    // Stalled before a corner it was sent to (the go-to stopped short of it): let round it.
    going.stalled = state.speed < 0.5f && planned > 2.0f && going.told && !going.told_end && state.moved_after >= 0 ? going.stalled + seconds : 0.0f;
    const Pursuit pursuit = Pursue(going.path, actor.position, state.along, planned, going.stalled > 0.25f ? 1e9f : -1.0f);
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
    float speed = SpeedForThePlan(state.speed_asked, going.walked, state.wanted >= 0 ? state.wanted - state.along : 0.0f);
    if (state.wanted >= 0) {
      const float behind = state.wanted - state.along;
      if (state.moved_after >= 0) state.worst = std::max(state.worst, std::fabs(behind));
      speed = SteeredSpeed(speed, behind);
    }
    // Near the end, and near a place it is to stand at, it is left to the game's own stop.
    const bool leave = (going.told_end && from_end < kLeaveMetres) || (at_stand && carrot_at - pursuit.along < kLeaveMetres);
    // What this ped makes of its ratio, once it is under way with it.
    if (going.told && !leave && !state.jumping && going.put_for <= 0 && going.rate_told <= 1.0f && going.push.ramp <= 0.0f && state.moved_after >= 0 &&
        state.seconds - state.moved_after > 1.5f && state.seconds - going.sent_at > 1.5f) {
      going.pace = LearntPace(going.pace, going.legs, SpeedOfMoveRatio(going.ratio_told), seconds);
    }
    state.pace = going.pace;
    // Enter the hold at playback pace to avoid overshooting on resume.
    if (going.posing) speed = state.speed_asked;
    const bool run = going.run && !waiting && !state.jumping;
    const float ratio = run ? RunBlend(speed, state.speed_asked, going.pace) : MoveRatioForSpeed(speed / going.pace);
    // Faster than the fastest ratio (a recorded sprint): its legs played faster.
    const float rate = leave || waiting || state.jumping ? 1.0f : LegRateForSpeed(speed, going.pace);
    if (rate > 1.0f || going.rate_told != 1.0f) Call(kSetPedMoveRateOverride, Args().E(actor.ped).F(rate));
    going.rate_told = rate;
    state.rate = rate;
    // Behind its plan at a run: pushed along toward the carrot, on the ground only.
    float push = 0;
    if (!leave && !waiting && !state.jumping && state.wanted >= 0) {
      const float own = SpeedOfMoveRatio(going.ratio_told) * going.pace * rate;
      push = RunPushForce(&going.push, planned, state.wanted - state.along, own, state.speed, seconds);
    } else {
      going.push = RunPush{};
    }
    const float dx = carrot[0] - actor.position[0], dz = carrot[2] - actor.position[2];
    const float way = std::hypot(dx, dz);
    // Only along the way it faces: a ped still turning to it would slide sideways.
    if (push > 0 && (way <= 0.3f || Turn(going.facing, std::atan2(-dx, -dz)) > kPushTurn)) {
      push = 0;
      going.push = RunPush{};
    }
    if (push > 0) {
      const bool grounded = !Call(kIsEntityInAir, Args().E(actor.ped)).Bool() && !Call(kIsPedFalling, Args().E(actor.ped)).Bool() &&
                            !game::Jumping(actor.ped) && !Call(kIsPedRagdoll, Args().E(actor.ped)).Bool() &&
                            Call(kIsPedOnFoot, Args().E(actor.ped)).Bool();
      if (grounded) {
        const float force[3] = {dx / way * push, 0.0f, dz / way * push};
        const natives::Vec3 none{};
        Call(kApplyForceToEntity,
             Args().E(actor.ped).I(1).V(game::ToGame(force)).V(none).I(0).B(false).B(true).B(true).B(false).B(true));
      } else {
        push = 0;
        going.push = RunPush{};
      }
    }
    state.push = push;
    // Kept on its plan (core/game_walk.h KeepOnPlan): the way its legs did not make, shifted, on its feet only.
    state.kept = 0;
    if (!going.kept && !g_pose && g_keep && state.wanted >= 0 && !state.jumping && going.told) {
      const WalkPoint plan = PlaceOn(going.path, std::clamp(state.wanted, 0.0f, going.path.metres()));
      float x = 0, z = 0;
      // Offscreen position corrections interrupt native locomotion for several frames.
      // Keep a runner moving through camera cuts, with the same large-error snap as on screen.
      KeepOnPlan(plan[0] - where[0], plan[2] - where[2], seconds, !waiting || state.speed > kTurnsBelow, going.seen || run, &x, &z);
      if ((x != 0 || z != 0) && !Call(kIsEntityInAir, Args().E(actor.ped)).Bool() &&
          !Call(kIsPedRagdoll, Args().E(actor.ped)).Bool() && Call(kIsPedOnFoot, Args().E(actor.ped)).Bool()) {
        const float origin[3] = {where[0] + x, where[1], where[2] + z};
        game::Shift(actor.ped, origin);
        state.kept = std::hypot(x, z);
      }
    }
    // Standing, it is turned on the spot: while the plan stands, the way the plan faces (the person looked round, or
    // turned before setting off); sent off, the way it goes. The go-to's own turn took a ped two seconds to come round
    // half a turn and three to reach its run, where the person turned in 0.8 s and sprinted (2026-12-16).
    if (!state.jumping && state.speed < kTurnsBelow) {
      const float to = WayToFace(waiting, pursuit.to_end, from_end, going.face, going.told, way, std::atan2(-dx, -dz));
      if (std::isfinite(to)) {
        const float turned = TurnOnTheSpot(going.facing, to, seconds);
        if (turned != going.facing) {
          game::Face(actor.ped, turned);
          going.facing = turned;
        }
      }
    }
    state.facing = going.facing;
    const bool faster = going.told && !leave && std::fabs(ratio - going.ratio_told) >= kRetellRatio &&
                        state.seconds - going.told_at >= kRetellSeconds;
    const float carrot_moved = std::hypot(carrot[0] - going.target[0], carrot[2] - going.target[2]);
    const bool further = going.told && !going.told_end &&
                         (carrot_moved >= CarrotStep(planned) || (to_end && carrot_moved > 0.02f));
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
      if (state.actor == g_trace_actor && GetTickCount64() < g_trace_until) {
        log::Line("walk told: %llu to %.2f %.2f ratio %.2f", static_cast<unsigned long long>(state.actor), carrot[0], carrot[2], ratio);
      }
    }
    if (state.actor == g_trace_actor && GetTickCount64() < g_trace_until) {
      const WalkPoint plan = PlaceOn(going.path, std::clamp(state.wanted, 0.0f, going.path.metres()));
      log::Line("walk trace: %llu dt %.4f at %.2f %.2f off %.3f step %.3f legs %.2f speed %.2f along %.2f wanted %.2f carrot %.2f%s planned %.2f "
                "ratio %.2f rate %.2f push %.2f told %d stalled %.2f facing %.2f",
                static_cast<unsigned long long>(state.actor), seconds, where[0], where[2],
                state.wanted >= 0 ? std::hypot(where[0] - plan[0], where[2] - plan[2]) : -1.0f, step, going.legs, state.speed, state.along,
                state.wanted, carrot_at, to_end ? " (end)" : "", planned, going.ratio_told, rate, push, going.told ? 1 : 0,
                going.stalled, going.facing);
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

void Init() { script_tick::AddFrame(&Step, "walker"); }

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

void Steer(uint64_t actor, float metres, float speed, float stand_at, float face, bool run, bool kept) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (Going* going = Find(actor)) {
    going->state.wanted = metres < 0 ? -1.0f : metres;
    going->state.stand_at = stand_at < 0 ? -1.0f : stand_at;
    going->face = face;
    going->run = run;
    going->kept = kept;
    if (speed >= 0) going->state.speed_asked = speed;
  }
}

void Shifted(uint64_t actor, float x, float z) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (Going* going = Find(actor)) {
    going->shifted[0] += x;
    going->shifted[1] += z;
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

void BetweenSteps(bool stands) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Going& going : g_going) {
    if (going.halt || going.held_still || going.between == stands) continue;
    if (stands && (!going.told || g_hold || going.state.jumping || going.jump_asked)) continue;
    actors::Actor actor;
    if (!actors::Find(going.state.actor, &actor) || !actor.there || (stands && !game::OnItsFeet(actor.ped))) continue;
    if (stands || !actor.ghost) game::Freeze(actor.ped, stands);
    going.between = stands;
  }
}

void Trace(uint64_t actor, float seconds) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_trace_actor = actor;
  g_trace_until = GetTickCount64() + static_cast<ULONGLONG>(std::max(0.0f, seconds) * 1000.0f);
}

void Seen(uint64_t actor, bool seen) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (Going& going : g_going) {
    if (going.state.actor == actor) going.seen = going.state.seen = seen;
  }
}

void Keep(bool on) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_keep = on;
}

bool Keeps() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_keep;
}

bool Posed() {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const auto& going : g_going)
    if (!going.halt && going.state.wanted >= 0 && !going.held_still) return false;
  return true;
}

void Pose(bool on) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_pose = on;
}

void Hold(bool on) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_hold = on;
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
