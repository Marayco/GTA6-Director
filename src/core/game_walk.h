#pragma once

// How fast the game's peds go on foot, and how one that is walked by the game is kept to the film's
// plan of the walk (core/walk_plan.h). Nothing here knows the game.
//
// The game takes the speed of a ped sent somewhere on foot as a "move blend ratio": 1 is its walk,
// 2 its run, and what lies between is a slower or a brisker walk, a jog. What each ratio gives was
// measured on 2026-12-15 on straights of 14 and 16 m, the ped facing the way it went: the metres a second it settles
// at. A run takes two seconds and more to come to its 5.3 m/s
// and is well under it round a corner; from 1.5 to 1.7 a ped goes from a brisk walk to a run of
// 4 m/s, and wavers between the two.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include "core/walk.h"

namespace gta6d {

// At 0.1 the ped did not set off; above 2.0 a ped goes no faster (2.5 and 3.0 as 2.0).
struct MoveRatio {
  float ratio;
  float speed;   // metres a second
};
inline constexpr MoveRatio kMoveRatios[] = {
    {0.25f, 0.81f}, {0.35f, 0.93f}, {0.5f, 1.13f}, {0.75f, 1.38f}, {1.0f, 1.68f}, {1.25f, 2.05f}, {1.5f, 2.29f}, {1.6f, 3.0f}, {1.7f, 4.0f}, {2.0f, 5.3f},
};

// The ratio that gives a speed: between two measured ones evenly, never outside what was measured.
inline float MoveRatioForSpeed(float speed) {
  const size_t count = sizeof(kMoveRatios) / sizeof(kMoveRatios[0]);
  if (!(speed > kMoveRatios[0].speed)) return kMoveRatios[0].ratio;
  for (size_t i = 1; i < count; ++i) {
    const MoveRatio& a = kMoveRatios[i - 1];
    const MoveRatio& b = kMoveRatios[i];
    if (speed <= b.speed) return a.ratio + (b.ratio - a.ratio) * (speed - a.speed) / (b.speed - a.speed);
  }
  return kMoveRatios[count - 1].ratio;
}

// The speed a ratio gives, the other way round.
inline float SpeedOfMoveRatio(float ratio) {
  const size_t count = sizeof(kMoveRatios) / sizeof(kMoveRatios[0]);
  if (!(ratio > kMoveRatios[0].ratio)) return kMoveRatios[0].speed;
  for (size_t i = 1; i < count; ++i) {
    const MoveRatio& a = kMoveRatios[i - 1];
    const MoveRatio& b = kMoveRatios[i];
    if (ratio <= b.ratio) return a.speed + (b.speed - a.speed) * (ratio - a.ratio) / (b.ratio - a.ratio);
  }
  return kMoveRatios[count - 1].speed;
}

// The speed to ask of a ped the plan has going at `speed` when it is `behind` metres short of where
// the plan has it (ahead of it: below 0): a little faster or slower, so that it comes back to the
// plan within a few steps and no one sees it hurry. Within kSteerSlack nothing is changed (the game's
// own walk wavers by that much), and it is never asked for less than three quarters or more than
// four thirds of the plan's speed: a walk stays a walk.
inline constexpr float kSteerSlack = 0.1f;        // metres
inline constexpr float kSteerGain = 0.3f;         // of the speed, for each metre behind
inline constexpr float kSteerSlowest = 0.75f;
inline constexpr float kSteerFastest = 4.0f / 3.0f;
inline float SteeredSpeed(float speed, float behind) {
  if (!std::isfinite(behind) || !(speed > 0.0f)) return speed;
  const float off = behind > kSteerSlack ? behind - kSteerSlack : behind < -kSteerSlack ? behind + kSteerSlack : 0.0f;
  return speed * std::clamp(1.0f + kSteerGain * off, kSteerSlowest, kSteerFastest);
}

// A sprint is beyond the fastest ratio: the person's recorded run went 5.9 m/s and the ped, at its run of 5.3,
// fell 9 m behind in seven seconds (2026-12-16). Its legs are played faster instead (SET_PED_MOVE_RATE_OVERRIDE,
// as Kerosene's Run Speed does: the game drops any rate above 1.15), by what the speed asked is over the fastest
// ratio's for this ped (`pace`, LearntPace). 1 for anything a ratio gives.
inline constexpr float kFastestLegRate = 1.15f;
inline float LegRateForSpeed(float speed, float pace) {
  const float fastest = kMoveRatios[sizeof(kMoveRatios) / sizeof(kMoveRatios[0]) - 1].speed * (pace > 0.0f ? pace : 1.0f);
  if (!std::isfinite(speed) || !(speed > fastest)) return 1.0f;
  return std::min(kFastestLegRate, speed / fastest);
}

// A run may come out of a hold ahead of its mark. Avoid braking down to
// walking speed to erase a small lead. Preserve slow authored paces.
inline float RunBlend(float speed, float asked, float pace) {
  const float floor = std::min(2.05f, asked);
  return MoveRatioForSpeed(std::max(floor, speed / (pace > 0 ? pace : 1.0f)));
}

// A runner behind its plan is pushed along the ground. A ped takes two and a half seconds to come to its run where
// the person sprinted off at once, and a recorded sprint came back 12 to 13 m behind the recording for the whole of
// it (2026-12-16), the leg rate above only keeping the gap from growing. As Kerosene's Run Speed (src/player.cpp):
// the game moves a ped on foot by its animation, which sets its velocity anew each frame, so a push of force type 1
// every frame adds a speed for as long as it lasts, and nothing builds up while it is on the ground (in the air it
// would: no push there). Kerosene measured 0.8 m/s a unit on the player; on an actor of the director's 3.9 units
// took it from its run to 14 m/s (2026-12-16), about 2. The push goes for the plan's speed and some more for each
// metre behind, once the ped goes at its own run and faces its way (pushed while it set off or turned, it slid
// sideways and went 12 m/s), ramped in; an integral corrects what the feed-forward gets wrong.
inline constexpr float kPushPerUnit = 2.0f;          // m/s more for each unit of force (an actor, measured)
inline constexpr float kPushMost = 2.0f;             // units: about 4 m/s more at most
inline constexpr float kPushFrom = 1.0f;             // metres behind before a runner is pushed
inline constexpr float kPushRunsFrom = 3.0f;         // m/s: the plan's speed from which it is a run
inline constexpr float kPushAtItsRun = 0.5f;         // of its own speed: slower (in the way, setting off) none
inline constexpr float kPushCatchUp = 0.5f;          // m/s more for each metre behind
inline constexpr float kPushCatchUpMost = 1.5f;      // m/s: feet seen to slide by a quarter at most
inline constexpr float kPushIntegral = 2.5f;         // about half a second to correct a steady error
inline constexpr float kPushIntegralMost = 0.5f;     // units: 1 m/s
inline constexpr float kPushRampSeconds = 0.3f;
struct RunPush {
  float integral = 0;
  float ramp = 0;
};
// The force for this frame (0: none, and the push starts anew). `plan_speed`: how fast the plan goes now; `behind`:
// metres the ped is short of where the plan has it; `own`: what its legs give it unpushed; `speed`: how fast it goes.
inline float RunPushForce(RunPush* push, float plan_speed, float behind, float own, float speed, float seconds) {
  const bool wanted = std::isfinite(plan_speed) && std::isfinite(behind) && std::isfinite(speed) && std::isfinite(own) &&
                      plan_speed >= kPushRunsFrom && behind > kPushFrom && own > 0.0f && speed >= kPushAtItsRun * own;
  if (!wanted) {
    *push = RunPush{};
    return 0.0f;
  }
  const float dt = std::clamp(seconds, 0.0f, 0.1f);
  const float target = plan_speed + std::min(kPushCatchUpMost, (behind - kPushFrom) * kPushCatchUp);
  const float ahead = std::max(0.0f, target - own) / kPushPerUnit;
  push->integral = std::clamp(push->integral + kPushIntegral * (target - speed) * dt / kPushPerUnit, -ahead, kPushIntegralMost);
  push->ramp = std::min(1.0f, push->ramp + dt / kPushRampSeconds);
  return std::clamp((ahead + push->integral) * push->ramp, 0.0f, kPushMost);
}

// Kept on its plan (their recorded sprint
// went at 7 m/s, the game's run with its legs played faster and pushed made 5.5, and the actor ended 57 m behind).
// A ped moved by the game's own legs must not be put anywhere: put each frame it stands with its legs still and only
// slides (2026-12-17, SET_ENTITY_COORDS_NO_OFFSET every tick: 3.0 m/s, all of it the shifts). So one under way is put
// on its plan only when it is further off than kKeepSnap (a scrub, a load, a fall); one that stands (`moving` false)
// is shifted toward where its plan stands, a part of what it is off (kKeepGain a second) and no faster than
// kKeepSpeed. One the camera does not see (`seen` false) is put where its plan has it: the game moves a ped far
// from the camera or out of its picture only every sixth frame or so, so its legs and a push make little way, and
// the person's sprint went 1 m/s slower than the plan out of the picture and stayed within 1 to 3 m of it in the
// Player view (2026-12-17). `off_x`, `off_z`: metres from it to the plan's place. The shift, in `x` and `z`.
inline constexpr float kKeepGain = 4.0f;    // of what it is off, a second
inline constexpr float kKeepSpeed = 3.0f;   // metres a second at most: past it feet are seen to slide
inline constexpr float kKeepSnap = 25.0f;   // metres: put, it stands a moment and gathers speed again
inline constexpr float kKeepWithin = 0.03f; // metres: nearer, it is left alone
// A walker of the film is kept on its plan each frame, its legs going on (SET_ENTITY_COORDS_NO_OFFSET that keeps its
// tasks, 2026-12-20; KeepOnPlan above is for a ped walked by hand, whose legs a shift would stop): the game's run is
// slower than the person's sprint and takes a moment to come to it, and by its legs alone an actor went metres behind the
// recording it was made from, its car and its camera. How far to move one that is `off` metres off. `at_once`: all of
// it (a drawn walk, which shares its frame with its camera; one the camera does not see). Else, for a take whose plan
// goes at `speed` in a frame of `seconds` of the film: by the plan's own way and a little more, so that a gap (a jump
// the game made shorter) closes in stride; further off than kTakeSnap it is put.
inline constexpr float kTakeSnap = 3.0f;      // metres
inline constexpr float kTakeCatchUp = 3.0f;   // metres a second
inline constexpr float kTakeWithin = 0.01f;   // metres: nearer, it is left alone
inline constexpr float kTakeShownWithin = 0.0005f;   // the same in a video's picture, the world standing for it
inline float WalkShift(float off, bool at_once, float speed, float seconds, float within = kTakeWithin) {
  if (!std::isfinite(off) || off <= within) return 0.0f;
  if (at_once || off > kTakeSnap) return off;
  return std::min(off, (std::max(0.0f, speed) + kTakeCatchUp) * std::max(0.0f, seconds));
}

// Moved along each frame, a walker keeps the height it was moved at: the game brings nobody down onto the ground who is put
// somewhere anew every frame, and one who ran down a beach ended 30 cm over it. How far up (or down, below 0) to move with it
// someone whose feet are `off` metres under the ground there (over it, below 0), in `seconds` of the film: a step or a kerb is
// taken in stride, not in a jump. `at_once`: all of it.
inline constexpr float kFeetRise = 3.0f;       // metres a second
inline constexpr float kFeetSink = 6.0f;
inline constexpr float kGroundOverFeet = 0.6f;   // metres: how far over and under their feet the ground is looked for
inline constexpr float kGroundUnderFeet = 1.5f;
inline constexpr float kGroundOverPlan = 1.5f;   // and of a place of the plan that has none so near
inline constexpr float kGroundUnderPlan = 3.0f;
inline float FeetShift(float off, bool at_once, float seconds) {
  if (!std::isfinite(off)) return 0.0f;
  if (at_once) return off;
  const float ran = std::max(0.0f, seconds);
  return std::clamp(off, -kFeetSink * ran, kFeetRise * ran);
}

// Someone who holds an aim of the film, in the game's own aim, which goes nowhere: the step or two the recording has them take
// meanwhile they are brought along, as one who comes to a stand is. From `at` to `to` (y up), in `seconds` of the film; `at_once`:
// all of it, a video's picture is made of it or the playhead was put elsewhere. False: they are left alone.
inline bool StepInAnAim(const float at[3], const float to[3], bool at_once, float seconds, float* x, float* z) {
  const float off_x = to[0] - at[0], off_z = to[2] - at[2], off = std::hypot(off_x, off_z);
  const float move = WalkShift(off, at_once, 0, seconds, at_once ? kTakeShownWithin : kTakeWithin);
  if (!(move > 0)) return false;
  *x = off_x / off * move;
  *z = off_z / off * move;
  return true;
}

inline void KeepOnPlan(float off_x, float off_z, float seconds, bool moving, bool seen, float* x, float* z) {
  *x = 0.0f;
  *z = 0.0f;
  const float off = std::hypot(off_x, off_z);
  if (!std::isfinite(off) || off <= kKeepWithin) return;
  if (!seen) {
    *x = off_x;
    *z = off_z;
    return;
  }
  if (moving && off <= kKeepSnap) return;
  const float dt = std::clamp(seconds, 0.0f, 0.1f);
  const float move = off > kKeepSnap ? off : std::min({off, off * kKeepGain * dt, kKeepSpeed * dt});
  *x = off_x / off * move;
  *z = off_z / off * move;
}

// Turning on the spot: a ped that stands is turned from `facing` toward `to` (radians), the short way, by at most
// kTurnRate a second; within kTurnSlack it is left as it is (`facing` itself comes back). The person turned half a
// turn in 0.77 s before a sprint (4.1 a second, 2026-12-16); the go-to's own turn took a ped two seconds for it.
inline constexpr float kTurnRate = 4.5f;     // radians a second
inline constexpr float kTurnSlack = 0.05f;   // radians
inline float TurnOnTheSpot(float facing, float to, float seconds) {
  constexpr float kTau = 6.28318531f;
  if (!std::isfinite(facing) || !std::isfinite(to)) return facing;
  const float off = std::remainder(to - facing, kTau);
  if (std::fabs(off) <= kTurnSlack) return facing;
  const float most = kTurnRate * std::clamp(seconds, 0.0f, 0.1f);
  return std::remainder(facing + std::clamp(off, -most, most), kTau);
}

// Someone who walks, as the film runs: turned to the way the plan has them there, by at most kTurnsWithThePlan a second
// of the film (a drawn path's corner is no jerk), none while none runs. The go-to that carries
// them turns when and by what it likes, a few degrees off either way, and differently each time.
inline constexpr float kTurnsWithThePlan = 8.0f;   // radians a second
inline float TurnWithThePlan(float facing, float to, float seconds) {
  constexpr float kTau = 6.28318531f;
  if (!std::isfinite(facing) || !std::isfinite(to)) return facing;
  const float off = std::remainder(to - facing, kTau);
  const float most = kTurnsWithThePlan * seconds;
  if (!(seconds > 0)) return facing;
  if (std::fabs(off) <= most) return std::remainder(to, kTau);
  return std::remainder(facing + std::copysign(most, off), kTau);
}

// The way a standing ped is turned to (TurnOnTheSpot); not a number for none. Where its plan stands (a pause in a take,
// or the take's end, which it stands on within kFacesAtTheEnd) the way the plan faces; sent off, the way it goes,
// once that is more than kFacesItsWay off. A turn after the person's last step, or in a take that hardly moved, was
// never made: only a pause before the path's end counted as standing (2026-12-18).
inline constexpr float kFacesAtTheEnd = 0.35f;   // metres
inline constexpr float kFacesItsWay = 0.3f;      // metres
inline float WayToFace(bool plan_stands, bool at_the_end, float from_end, float plan_faces, bool sent, float way,
                       float toward) {
  if (plan_stands || (at_the_end && from_end < kFacesAtTheEnd)) return plan_faces;
  return sent && way > kFacesItsWay ? toward : NAN;
}

// Not every ped goes as fast at the same ratio: on 2026-12-15 Jason walked 1.9 m/s at the ratio Lucia
// walked 1.7 at, and side by side he drew ahead until he was held back. So what a ped makes of its
// ratio is learnt as it goes: `pace` is its speed over the table's for the ratio it has (1 for a ped
// that goes as the table says), brought towards what it is seen to do over a second or so, and the
// ratio asked for is the table's for the speed wanted over that pace. `speed` is the ped's now,
// `told` the table's speed for the ratio it has; only a ped well under way says anything (one that
// starts, turns a corner or stops is slower for other reasons).
inline constexpr float kSlowestPaceLearnt = 0.75f;
inline constexpr float kFastestPaceLearnt = 1.3f;
inline float LearntPace(float pace, float speed, float told, float seconds) {
  if (!(told > 0.0f) || !(seconds > 0.0f) || !std::isfinite(speed)) return pace;
  const float seen = speed / told;
  if (seen < 0.6f || seen > 1.6f) return pace;   // not walking as told: starting, stopping, in the way
  return std::clamp(pace + (seen - pace) * std::min(1.0f, seconds * 0.8f), kSlowestPaceLearnt, kFastestPaceLearnt);
}

// A ped the game stopped walking (the film was stopped, the walk is over) is left where it came to a
// stand when that is within kLandMetres of where the plan has it, and at its height: it stops over a
// step or two of its own, and put onto the plan's place it would jump there. Further off it is put.
// Sent off again, it goes on from where it stands the same way (plugin/walker.cpp).
inline constexpr float kLandMetres = 2.0f;
inline constexpr float kLandHeight = 0.6f;
inline bool StaysWhereItStopped(const float ped[3], const float plan[3]) {
  return std::hypot(ped[0] - plan[0], ped[2] - plan[2]) <= kLandMetres && std::fabs(ped[1] - plan[1]) <= kLandHeight;
}

// --- where a walked ped is sent ---
//
// The game's go-to task slows a ped down for the place it is sent to over the last metre or two. Sent
// from point to point of a path it would creep along a rounded corner, whose points are a step apart
// (2026-12-15: 0.5 m/s through a corner drawn with Curve, the walk's own being 1.7). So it is sent to
// a place some metres ahead of it along the path, moved on as it goes, and comes to no stand before
// the path's end. A sharp corner it is to go through, not past: the place ahead stays on the corner
// until the ped is near it, and then goes on round it.

// The path a ped is walked on: where it sets off and the points after it, with the metres along it at
// each, and which of the points are sharp corners.
struct WalkedPath {
  std::vector<WalkPoint> points;
  std::vector<float> reached;
  std::vector<bool> sharp;
  float metres() const { return reached.empty() ? 0.0f : reached.back(); }
};
inline constexpr float kSharpTurn = 0.52f;   // radians (30 degrees): a rounded corner's pieces turn far less

inline WalkedPath MakeWalkedPath(const WalkPoint& from, const std::vector<WalkPoint>& points) {
  WalkedPath path;
  path.points.push_back(from);
  path.reached.push_back(0.0f);
  for (const WalkPoint& point : points) {
    const WalkPoint& before = path.points.back();
    const float leg = std::hypot(point[0] - before[0], point[2] - before[2]);
    if (!(leg > 0.01f)) continue;   // the same place twice
    path.reached.push_back(path.reached.back() + leg);
    path.points.push_back(point);
  }
  path.sharp.assign(path.points.size(), false);
  for (size_t i = 1; i + 1 < path.points.size(); ++i) {
    const float ax = path.points[i][0] - path.points[i - 1][0], az = path.points[i][2] - path.points[i - 1][2];
    const float bx = path.points[i + 1][0] - path.points[i][0], bz = path.points[i + 1][2] - path.points[i][2];
    path.sharp[i] = std::fabs(std::atan2(ax * bz - az * bx, ax * bx + az * bz)) > kSharpTurn;
  }
  return path;
}

// The place `metres` along it (its height between the points' heights).
inline WalkPoint PlaceOn(const WalkedPath& path, float metres) {
  if (path.points.empty()) return WalkPoint{};
  if (!(metres > 0.0f)) return path.points.front();
  for (size_t i = 1; i < path.points.size(); ++i) {
    if (metres > path.reached[i]) continue;
    const float t = (metres - path.reached[i - 1]) / (path.reached[i] - path.reached[i - 1]);
    const WalkPoint& a = path.points[i - 1];
    const WalkPoint& b = path.points[i];
    return WalkPoint{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
  }
  return path.points.back();
}

// How far ahead of a ped going at `speed` the place it is sent to lies, and how near a sharp corner
// it has to be for that place to go on round the corner.
inline float CarrotLead(float speed) { return std::clamp(1.0f + 1.6f * speed, 3.0f, 6.0f); }
// At a run the game's go-to brakes some metres before the place it was sent to and can stand further off the corner
// than a walker's reach: the person's recorded sprint stood a second at each of its corners (2026-12-17). A runner is
// let round from about a second away.
inline float SharpReach(float speed) {
  return speed <= 3.0f ? std::clamp(0.9f * speed, 1.2f, 3.5f) : std::clamp(1.1f * speed, 3.5f, 8.0f);
}
// A ped is looked for no further ahead of where it last was than this (a path that comes back near
// itself is not jumped along).
inline constexpr float kPursuitWindow = 4.0f;

struct Pursuit {
  float along = 0;     // metres along the path the ped is, never less than it was
  float carrot = 0;    // metres along the path of the place to send it to
  bool to_end = false; // that place is the path's end
};
// Where a ped at `ped` is along the path, having been `before` metres along it, and where to send it. `reach`: how
// near a sharp corner it has to be to be sent round it (below 0: SharpReach of the speed; a ped that stalled before
// one is given a reach that lets it round).
inline Pursuit Pursue(const WalkedPath& path, const float ped[3], float before, float speed, float reach = -1.0f) {
  Pursuit pursuit;
  const size_t count = path.points.size();
  if (count < 2) {
    pursuit.to_end = true;
    return pursuit;
  }
  before = std::clamp(before, 0.0f, path.metres());
  size_t first = 0;   // the leg `before` is on: from points[first] to points[first + 1]
  while (first + 2 < count && path.reached[first + 1] <= before) ++first;
  // The first sharp corner ahead that the ped is not yet near: nothing past it is looked at.
  size_t gate = count - 1;
  if (!(reach >= 0.0f)) reach = SharpReach(speed);
  for (size_t i = first + 1; i + 1 < count; ++i) {
    if (path.sharp[i] && std::hypot(ped[0] - path.points[i][0], ped[2] - path.points[i][2]) > reach) {
      gate = i;
      break;
    }
  }
  float best = -1;
  pursuit.along = before;
  for (size_t i = first; i < gate; ++i) {
    if (i > first && path.reached[i] > before + kPursuitWindow) break;
    const WalkPoint& a = path.points[i];
    const WalkPoint& b = path.points[i + 1];
    const float dx = b[0] - a[0], dz = b[2] - a[2];
    const float t = std::clamp(((ped[0] - a[0]) * dx + (ped[2] - a[2]) * dz) / (dx * dx + dz * dz), 0.0f, 1.0f);
    const float off = std::hypot(ped[0] - (a[0] + dx * t), ped[2] - (a[2] + dz * t));
    if (best >= 0 && !(off < best - 1e-4f)) continue;
    best = off;
    pursuit.along = std::max(before, path.reached[i] + (path.reached[i + 1] - path.reached[i]) * t);
  }
  pursuit.carrot = std::min(pursuit.along + CarrotLead(speed), path.reached[gate]);
  pursuit.to_end = pursuit.carrot >= path.metres() - 1e-3f;
  return pursuit;
}

// A take has the person stand at times (before the first step, to look round, at its end), and the
// game's go-to task never stands before its place. Its tasks cleared, a running ped ran on to the place
// it had been sent to all the same (2026-12-15: 4.7 m after the halt). So a ped is sent no further than
// the place where its plan next stands: the game's own stop brings it to a stand there, and it is sent
// on when the plan goes on. The place to send it to, in metres along its path: `carrot` as Pursue has
// it, or the stand (`stand`, below 0 for none ahead) when that is nearer; never behind the ped.
inline float CarrotBeforeAStand(float carrot, float along, float stand, bool* at_stand) {
  *at_stand = false;
  if (stand < 0) return carrot;
  const float place = std::max(stand, along);
  if (place > carrot) return carrot;
  *at_stand = true;
  return place;
}
// A ped that near the place its plan stands at waits there: it is told nothing, and a way not made is
// no way given up.
inline constexpr float kWaitsWithin = 0.15f;   // metres
// A ped that is behind its plan, or whose plan has slowed to less than a walk, goes on at the pace the
// plan last walked at (`walked`), not at the plan's speed of the moment: it arrives as the person did, a
// moment later (2026-12-15, in the game: asked for the plan's own speed, an actor behind a take that was
// coming to a stand slowed down with it a metre short, and shuffled the rest at the slowest walk there
// is). The pace the plan last walked at is its fastest of late: it follows a plan that speeds up at once
// and one that slows down only by kPaceFalls a second, and a plan that stands leaves it as it is (after a
// take's pause the ped sets off at the pace it came with).
inline constexpr float kSlowestWalk = 0.81f;   // kMoveRatios' first
inline constexpr float kBehindEnough = 0.3f;   // metres
inline constexpr float kPaceFalls = 0.2f;      // metres a second, each second
inline float WalkedPace(float walked, float speed, float seconds) {
  if (speed < kSlowestWalk) return std::max(walked, kSlowestWalk);
  return std::max(speed, walked - kPaceFalls * std::max(0.0f, seconds));
}
inline float SpeedForThePlan(float speed, float walked, float behind) {
  return speed < kSlowestWalk || behind > kBehindEnough ? std::max(speed, walked) : speed;
}

// A recorded way (a take) has the sway of the person's steps in it and the game's uneven samples: places
// a centimetre or two off the line, which read as sharp corners (MakeWalkedPath) the ped would creep up
// to. Thinned, it keeps the places a straight line between its neighbours would miss by more than
// `tolerance` (metres on the ground), and its last; a corner the person turned stays one.
inline constexpr float kThinTolerance = 0.05f;
inline std::vector<WalkPoint> ThinnedPath(const WalkPoint& from, const std::vector<WalkPoint>& points,
                                          float tolerance = kThinTolerance) {
  std::vector<WalkPoint> all;
  all.reserve(points.size() + 1);
  all.push_back(from);
  all.insert(all.end(), points.begin(), points.end());
  if (all.size() < 3) return points;
  std::vector<bool> keep(all.size(), false);
  keep.front() = keep.back() = true;
  // Each stretch between two kept places keeps the place furthest from its line, while that is too far.
  std::vector<std::pair<size_t, size_t>> open{{0, all.size() - 1}};
  while (!open.empty()) {
    const auto [a, b] = open.back();
    open.pop_back();
    if (b <= a + 1) continue;
    const float dx = all[b][0] - all[a][0], dz = all[b][2] - all[a][2];
    const float length = std::hypot(dx, dz);
    float worst = -1;
    size_t at = a;
    for (size_t i = a + 1; i < b; ++i) {
      const float px = all[i][0] - all[a][0], pz = all[i][2] - all[a][2];
      float off;
      if (length > 1e-4f) {
        const float t = std::clamp((px * dx + pz * dz) / (length * length), 0.0f, 1.0f);
        off = std::hypot(px - dx * t, pz - dz * t);
      } else {
        off = std::hypot(px, pz);   // there and back to the same place
      }
      if (off > worst) {
        worst = off;
        at = i;
      }
    }
    if (worst > tolerance) {
      keep[at] = true;
      open.push_back({a, at});
      open.push_back({at, b});
    }
  }
  std::vector<WalkPoint> thinned;
  for (size_t i = 1; i < all.size(); ++i) {
    if (keep[i]) thinned.push_back(all[i]);
  }
  return thinned;
}

// The ped is sent anew when the place ahead has moved this far from where it was last sent.
inline float CarrotStep(float speed) { return std::clamp(0.35f * speed, 0.5f, 1.5f); }

// A ped is told its ratio anew only when it differs by this much from the one it has, and not more
// often than every kRetellSeconds: the task is given again for it.
inline constexpr float kRetellRatio = 0.06f;
inline constexpr float kRetellSeconds = 0.4f;

}  // namespace gta6d
