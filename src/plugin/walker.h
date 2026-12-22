#pragma once

// The game walks an actor's ped along a path: its own walk and run, with its starts, turns and stops.
//
// A ped is sent by the game's go-to task on foot (TASK_GO_TO_COORD_ANY_MEANS) to
// a place some metres ahead of it along the path, moved on as it goes, so it comes to no stand before
// the path's end (core/game_walk.h Pursue), or before the place where its plan stands (a take's pause). How fast it goes is the task's move blend ratio. While it walks, the film says where its plan has the
// ped (Steer) and the walker asks a little more or less speed of it, so that it is where the timeline
// shows it. Places are in the director's space, at the feet.

#include <cmath>
#include <cstdint>
#include <vector>

#include "core/walk.h"

namespace gta6d::walker {

struct State {
  uint64_t actor = 0;          // plugin/actors.h
  float speed_asked = 0;       // metres a second, as the plan has it
  float ratio = 0;             // the ratio its ped has
  float pace = 1;              // what its ped makes of a ratio: its speed over the measured one
  size_t points = 0;
  size_t next = 0;             // the leg of the path it is on, from 0
  float to_go = 0;             // metres of the path still ahead
  float gone = 0;              // metres it has made
  float along = 0;             // metres along the path, by where it is
  float wanted = -1;           // metres along the path the plan has it; below 0 when nobody said
  float worst = 0;             // the most it was off the plan, metres
  float speed = 0;             // metres a second now
  float seconds = 0;           // since it was sent off
  float moved_after = -1;      // seconds until it first moved; below 0 while it has not
  float arrived_after = -1;    // seconds until it stood at the last point; below 0 while it has not
  bool gave_up = false;        // it made no way for three seconds
  float stand_at = -1;         // metres along the path where the plan next stands; below 0 for nowhere before the end
  bool held = false;           // it waits there, until the plan goes on
  int retold = 0;              // how often its speed was told anew
  int jumps = 0;               // how many jumps it was given (Jump)
  bool jumping = false;        // it is in one: its go-to waits until it has landed
  float rate = 1;              // its legs' rate: over 1 for a speed beyond the fastest ratio (core/game_walk.h)
  float push = 0;              // the force it is pushed along with, behind its plan at a run (core/game_walk.h)
  float facing = 0;            // the way it faces (radians)
  float kept = 0;              // metres it was shifted toward its plan on the last tick (core/game_walk.h KeepOnPlan)
  bool seen = true;            // the camera sees it (Seen)
};

// Adds the walker's step to the script tick. Before script_tick::Install.
void Init();
// The walker counts the seconds the world moved (plugin/game_clock.h), not the wall's. At a film played at 0.25x it
// counted the wall's, found every walker four times too slow, and played its legs faster, pushed it and turned it four
// times too fast.
// Sends an actor's ped along the points at `speed` metres a second. `from` and `heading` (radians)
// are where the plan has it: a ped that stands far from there, or faces quite another way, is put
// there first (core/game_walk.h StaysWhereItStopped). Whatever it was doing ends.
void Go(uint64_t actor, std::vector<WalkPoint> points, float speed, const WalkPoint& from, float heading);
// Where the plan has it now: `metres` along the points it was sent (below 0: nowhere, it only goes at
// the speed), going at `speed`. `stand_at`: the metres along them where the plan next stands for a while
// (a take's pause); the ped is sent no further and stands there until that changes. Below 0: nowhere
// before the end. `face`: the way the plan has it face now (radians; not a number for none): while it stands where
// its plan stands, it is turned to it on the spot.
// `kept`: the director puts it on its plan each frame itself (Shifted), its legs going on.
void Steer(uint64_t actor, float metres, float speed, float stand_at = -1.0f, float face = NAN,
           bool run = false, bool kept = false);
// It was moved over the ground by this much, not by its own legs: what it makes of a ratio is learnt without that.
void Shifted(uint64_t actor, float x, float z);
// It jumps where it is, with the game's own jump, and goes on along its path once it has landed (a take's
// jump, Walk::jumps). On the next tick, or once it has been sent off.
void Jump(uint64_t actor);
// It stops and stands where it is. On the next tick.
void Halt(uint64_t actor);
bool Walking(uint64_t actor);
// Whether the walker still has anything of it: also a walk that was halted and is ended on the next tick.
bool Busy(uint64_t actor);
bool GaveUp(uint64_t actor);
// It stands at the last point of its path.
bool Arrived(uint64_t actor);
// Where it is and the way it faces, as the game last had it; false when it is not walked.
bool Where(uint64_t actor, float position[3], float* heading);
// The film is held (core/held_moment.h): each walker is frozen where it is and nothing of it goes on, until it is
// let go, when it is sent on from there.
void Hold(bool on);
// Warm up a timeline run in place after a seek.
void Pose(bool on);
bool Posed();
// Whether walkers are shifted onto their plans (core/game_walk.h KeepOnPlan); on unless switched off (`walk keep off`).
void Keep(bool on);
// Whether the camera sees the actor: one it does not is put on its plan each frame (core/game_walk.h KeepOnPlan).
void Seen(uint64_t actor, bool seen);
// One line a tick about an actor's walk into the log, for `seconds` (`walk trace <actor> <seconds>`).
void Trace(uint64_t actor, float seconds);
// A video's world stands between two of its steps, some ten ticks a picture, and the game's brains run on in each: a go-to
// asked again and again while nothing moved turned its ped away from its way, by a quarter of a turn within a second of the
// film, and the walkers of a video went sideways (2026-12-22). `stands`: those under way are frozen until the next step.
void BetweenSteps(bool stands);
bool Keeps();
std::vector<State> States();

}  // namespace gta6d::walker
