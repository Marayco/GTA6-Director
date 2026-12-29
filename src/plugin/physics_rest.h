#pragma once

// The game's physics at rest while the film's world stands (core/physics_rest.h). Once a frame the game asks a routine of its own
// (game+0x7CE710 in build 1.0.2.1) whether its physics run in it: in its own pause they do not. Hooked, the answer is no in each
// frame besides that the director told to stand. All else in such a frame goes on: the scripts, the timers, the picture.
//
// Off until it is measured in the game (kPhysicsRest). Off, nothing is hooked and nothing is told, and the world stands in the longer
// frames of core/stand_step.h. `film rest on` puts it in.

#include <cstdint>
#include <string>

#include "core/health.h"
#include "core/physics_rest.h"

namespace gta6d::physics_rest {

inline constexpr bool kPhysicsRest = false;

// From any thread: whether they may rest from now on. Once the hook is in it stays when they may not, and counts.
void Allow(bool on);

// The rest of it is the script thread's.

// Whether they may, and can: the hook goes in when it is not in yet. False with the reason in the log.
bool Ready();
struct Stand {
  bool rests = false;   // the frames in which the world stands now rest: RestsWhileItStands, and Ready
  bool video = false;   // ... between the steps of a video
  bool room = false;    // many of them may still be let through (LetOnce::Next)
  bool views = false;   // a still's views are being read (LetOnce::Next)
};
void Holds(const Stand& stand);   // once a tick of the director's
void Tell(FrameTold next);        // how the next frame is
void GivenBack();                 // the game has its own steps again, and nothing rests before Holds says so
// Called by game_clock alone. At the first script call of each frame: the step told in the one before was made in it.
void NewFrame();
// And at the end of each tick: whether the next frame is to be one with the physics though the world stands (FrameTold::Once).
bool LetOne();

// Something was put somewhere in the world, or told to go there. In a video only once PutsInAVideo said so: at each picture the film
// puts everybody it has, and the next step is a few frames away.
void Put();
void PutsInAVideo(bool on);
// Something was told that the game may finish in its physics alone: a broken thing is to be whole again.
void Mended();

// Whether they rest while the world stands now: then nobody gives a thing back what a standing frame took from it.
bool Rests();

// From any thread:
struct State {
  bool on = false, in = false, faulted = false, rests = false, puts = false;
  PhysicsCounts counts;    // since the hook went in
  uint32_t waits = 0;      // the most work that waited for them in a frame at rest (PhysicsRest::kFull), since FromHere
  bool stuck = false;      // the game's switch was found off after a rest was over
};
State Get();
// The counts as a video begins, and in words what came since: "the game's physics ran 754 times for 754 frames told to ...".
// Nothing where nothing is counted.
PhysicsCounts FromHere();
std::string Since(const PhysicsCounts& from);

// Takes the hook out, once the game's own answer is back. False when it had to stay, and with it the plugin.
bool Remove();

// How it stands, for plugin/health.h: nothing is tried by it.
health::Part Health();

}  // namespace gta6d::physics_rest
