#pragma once

// Clothes that follow recorded movement (plugin/body_player.h). The game works out how cloth hangs in a job of its own,
// before it poses the skeleton, from the same frame of numbers: with the recording's put in only afterwards, a coat would
// hang on the body the animation meant. So the pose is written there first. The job (game+0x048B0590) is hooked on build
// 1.0.2.1 alone, once its first bytes were seen there; every reach is guarded, and a fault ends this for the run while
// the bodies go on.

#include <cstdint>
#include <string>

#include "core/health.h"

namespace gta6d::body_cloth {

// On the script thread, when someone moves as recorded: the hook goes in when it is not in yet. False with the reason, once
// written to the log.
bool HookIn(std::string* why);
void Allow(bool on);   // for checks in the game

// Hair and clothes put on their bodies anew in the frames the world runs in from here on (core/stand_step.h HairAnew), of those
// who move as recorded alone. It is the game's own order for it, bit 0x10 of the byte at +0x207 of what the job works on: the
// game sets it itself as it readies a piece (game+0x02BA65DB) and by one of its orders for all that somebody wears
// (game+0x02B9FBC4), and its routine takes it back once done (game+0x05088BC4). From the script thread, each tick.
void Anew(bool on);
// The same for the one whose skeleton this is, who was put elsewhere while the film runs, in the next frames the world goes on in
// (core/stand_step.h HairOfOne). AnewRan: once a tick, before anybody is put, with the seconds the world went on since the last.
void AnewOf(uintptr_t skeleton);
void AnewRan(double world);
void AllowAnew(bool on);   // for its trial: kHairAnew until then. What State has of it begins anew
bool AnewAllowed();
// While a video is made its world goes on in steps and stands in between (core/exact_step.h). Hair sways by how its wearer's speed
// changes from one frame to the next: of somebody on a moving bus it went from 20 m/s to none and back at each picture, and was thrown
// aside in one and hung straight down in the next. On, a frame the world stands in is one of no time to it, and what it knows of its
// wearer's way stays that of the last step. From the script thread, each tick.
void ByPictures(bool on);
void AllowByPictures(bool on);   // for its trial

struct State {
  bool in = false, allowed = true, faulted = false;
  uint64_t jobs = 0;       // of anyone's cloth
  uint64_t unknown = 0;    // whose numbers are laid out in another way than the body's: left as they are
  uint64_t followed = 0;   // of a body that moves as recorded
  uint64_t anew = 0;       // of those, put on the body anew
  uint64_t kept = 0;       // jobs in frames the world stood in for a video (ByPictures)
  uint64_t leapt = 0;      // of these, of one who leapt while the film ran
  float speed = 0, turn = 0;   // the largest that was reported to one of these as it was, m/s and radians/s (core/stand_step.h kHairAnew)
};
State Get();

// Takes the hook out. False when it had to stay, and with it the plugin.
bool Remove();

// How it stands, for plugin/health.h: from any thread, and nothing is tried by it.
health::Part Health();

}  // namespace gta6d::body_cloth
