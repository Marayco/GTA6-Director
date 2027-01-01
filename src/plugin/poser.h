#pragma once

// The film's actors posed by hand (core/pose_track.h): their bones turned over whatever the game plays on them.
//
// The way is Kerosene's (src/bodyshape.cpp, by KLVS, Z-ROX and Modmee), on build 1.0.2.1 and there only: the game poses a
// skeleton from its animations in one routine (game+0x4DA5740: the skeleton and two more arguments, on any of its threads).
// After it, the bones asked for are turned from where the game put them, and game+0x4DA4DB0 builds the skeleton's places
// from its turns again. The skeleton: +0 its buffer, 48 bytes a slot (turn x y z w, place at +16, size at +32; first the
// +0x1D8 slots within their parents, then the root, then the same slots within the body, then which slot a bone has);
// +0x1D4 how many bones. The routines' first bytes are looked at before one is hooked or called (plugin/routines.h), every
// reach into the game's memory is guarded, and one that faults ends it for this run. The hook goes in when an actor first
// has a pose.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/body_channels.h"
#include "core/health.h"
#include "core/pose_track.h"
#include "plugin/natives.h"

namespace gta6d::poser {

struct Bone {
  std::string name;      // "skel_l_forearm"
  Quat turn;             // in the bone's own directions, after the game's own
  float move[3] = {};    // metres, in its parent's directions
};

// On the script thread, in every tick for every actor that has a pose; `changed` says whether it differs from the last
// tick's. False with the reason. Tick, after all of them, gives those not asked for again back to the game.
bool Put(const natives::Entity& ped, const std::vector<Bone>& bones, bool* changed, std::string* why);
bool Tick(double frame);   // the film's, for Record; true when it let go of someone: a world that stands must pose them again
// In every frame of the game, the director's tick or none: a body whose ped is gone, or has another skeleton, is forgotten, so
// that nobody the game makes in its place is turned.
void Step(float seconds);
// Some actor has a pose, or is on its way back from one.
bool Any();

// A ped's joints as the game has them now, in the director's space, as PoseJoints() has them. False when it has no skeleton.
bool Stand(const natives::Entity& ped, PosedBody* body);

// Every bone of a ped as text, one a line: number, the bone it hangs on, slot, name hash if known, its turn and place
// within its parent and within the body.
bool Describe(const natives::Entity& ped, std::string* out, std::string* why);
// Bones watched as the game poses them, into a file (UTF-8 path): a line in each tick, the film's frame and for each bone
// where it is within the body and how it is turned there (3 and 4 numbers). A bone is its name, or # and its number. Off
// with no names.
bool Record(const natives::Entity& ped, const std::string& file, const std::vector<std::string>& names, std::string* why);

// On the script thread: whether every pose of the game goes through the plugin, for recorded movement
// (plugin/body_capture.h); the hook goes in when it is not in yet. False with the reason.
bool HookIn(std::string* why);
// Directly writes a full bone pose (turn, place, size) into a skeleton's local buffer and rebuilds its
// world bone matrices via kRebuild (0x4DA4DB0). Used to animate rigged CObjects (e.g. duffel bags) that
// do not run through the game's ped animation clip graph during playback.
bool WriteSkeletonPose(uintptr_t skeleton, const BodyBone* pose, const RestBone* rest, size_t count);
// Rebuilds a skeleton's model-space matrices from its local slots via kRebuild (0x4DA4DB0), guarded against faults.
bool RebuildSkeleton(uintptr_t skeleton);
// How the two routines begin in memory now, in words (core/routine_start.h).
std::string RoutinesNow();

// Takes the hook out. False when it had to stay, and with it the plugin.
bool Remove();

// How it stands, for plugin/health.h: from any thread, and nothing is tried by it.
health::Part Health();

}  // namespace gta6d::poser
