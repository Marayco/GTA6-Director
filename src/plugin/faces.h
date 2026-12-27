#pragma once

// The game's own face clips on the film's actors, at a moment of the film's choosing. PLAY_FACIAL_ANIM (0x5363FF121E19A357)
// plays one from its start and no more; the routine under it (game+0x5D9AA60) also takes the moment it begins at, its rate
// and its strength, which is what a film needs. Read from build 1.0.2.1 and used there only:
//   game+0x526E340  the ped of an entity's reference     game+0x50BCCA0  its face, by the ped's index (+0x9C)
//   game+0x385050   a clip of a loaded dictionary        game+0x4B40, 0x4D9DAB0  the lock the native takes round them
// What it takes: +0x00 and +0x04 the seconds it blends in and out, +0x08 the seconds it lasts (0: to its end), +0x0C and
// +0x10 its first and last moment (0 to 1), +0x14 its rate, +0x18 its strength, +0x1C the face's channel (0, 1), +0x20 a
// filter, +0x24 flags. The face's own priority is at +0xF0: one that is lower than what plays is refused.

#include <cstdint>
#include <string>

#include "core/face_track.h"
#include "core/game_performances.h"
#include "core/health.h"
#include "plugin/natives.h"

namespace gta6d::faces {

// Reads the list (data/faces.txt). Before the script tick goes in.
void Init();
const std::vector<GamePerformance>& All();
const GamePerformance* Find(const std::string& path);

struct Show {
  uint32_t dict = 0, clip = 0;
  float phase = 0;
  float rate = 1;        // of the world's time; 0 holds that moment
  float blend_in = 0;    // seconds
  float blend_out = 0.2f;
  float seconds = 0;     // how long it lasts; 0 to the clip's end
  float strength = 1;
  int channel = 0;
  int priority = 50;
};
// On the script thread; the clip's dictionary is in memory. False with the reason.
bool Put(const natives::Entity& ped, const Show& show, std::string* why);
// Gives the face back to the game out of `last`, its phase the moment the clip is at now. On the script thread.
void Stop(const natives::Entity& ped, const Show& last);

// How it stands, for plugin/health.h: from any thread, and nothing is tried by it.
health::Part Health();

}  // namespace gta6d::faces
