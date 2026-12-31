#pragma once

// A ped's skeleton as recorded movement needs it (core/body_track.h): its groups of bones, how each bone rests and which
// one it hangs on. Read out of the game's memory on build 1.0.2.1, every reach guarded: the skeleton has a count of groups
// at +0x14 and their addresses from +0x18 on; a group has its bones' rests at +0x28 (0x50 bytes each: turn, place, size)
// and their number at +0x6C, the first one also which bone each hangs on at +0x40 (the later groups' are together at the
// skeleton's +0x198), and a table from a bone's id to its number: how much room it has at +0x18, 0 at +0x1C when there is
// none, and at +0x20 where it is, an id and a number each, FFFFFFFF where it is empty. The first group is the body, the others are what it wears and its hair.

#include <cstdint>
#include <string>
#include <vector>

#include "core/body_channels.h"
#include "core/body_lean.h"
#include "core/body_track.h"
#include "plugin/natives.h"

namespace gta6d::body_rig {

struct Rig {
  natives::Entity ped;
  bool object = false;               // `ped` is an object: a bag, a laptop. No hands, feet or head then, and no parts
  uintptr_t skeleton = 0;
  std::vector<uintptr_t> groups;     // where they are
  std::vector<uint16_t> counts;      // the bones of each
  BodyLayout layout;                 // those with bones
  std::vector<RestBone> rest;        // every bone, one group after the other
  std::vector<int16_t> parents;
  std::vector<uint8_t> parts;        // core/body_channels.h BodyPart
  std::vector<uint8_t> hands;        // core/body_channels.h HandBit
  int feet[2] = {-1, -1};            // the bones of its left and its right foot
  int palms[2] = {-1, -1};           // of its right and its left hand, which the bones in `hands` hang on
  int weapon_hands[2] = {-1, -1};    // wh_r_hand and wh_l_hand (right/left weapon attachment bones)
  int arms[2][4] = {{-1, -1, -1, -1}, {-1, -1, -1, -1}};   // [right, left] x [clavicle, upperarm, forearm, hand]
  int head = -1;
  std::vector<uint32_t> bone_ids;    // cached bone index -> joaat id (populated in Read)
  size_t bones() const { return rest.size(); }
};

// On the script thread. False with the reason.
bool Read(const natives::Entity& ped, Rig* rig, std::string* why);
// The same of an object (bones::SkeletonOfObject).
bool ReadObject(const natives::Entity& object, Rig* rig, std::string* why);
// On the script thread: whether the ped still has this skeleton with these groups.
bool Still(const Rig& rig);
// Whether a skeleton has these groups now. Reads the game's memory as it is: the caller guards it. From any thread.
bool HasGroups(uintptr_t skeleton, const uintptr_t* groups, const uint16_t* counts, size_t count);
// The id of one of the body's bones, joaat of its name, by its number. 0: it could not be read. Most have an older number
// below 0x10000 for a second one, which is given only where there is no other.
uint32_t IdOf(const Rig& rig, int bone);
// The pose the skeleton has, all of the game's own turns over its animation included. Bones the game leaves out at this
// distance are BodyIs::Live.
bool Posed(const Rig& rig, std::vector<BodyBone>* bones);
// Folds what the ped leans (`turn`, core/body_lean.h) into the pose it has right now, for a body put at `place` and turned by
// `heading`: where the game's own places of its head and its feet say that the lean is theirs, for it is only while the ped's
// rotation is the one its bones hang in; `limp`: whether the game's physics have it, which decides where those places are not
// known. `check` says how far off they are. On the script thread.
bool FoldLean(const Rig& rig, const float place[3], float heading, const float turn[3], bool limp, std::vector<BodyBone>* bones,
              LeanCheck* check);

}  // namespace gta6d::body_rig
