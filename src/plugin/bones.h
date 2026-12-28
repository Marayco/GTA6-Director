#pragma once

// A ped's bones by name: the index a bone has in the ped's skeleton, as ATTACH_ENTITY_TO_ENTITY takes it.
//
// GTA VI's GET_PED_BONE_INDEX is not called anywhere Kerosene calls natives, so the plugin asks the skeleton
// itself, the way Kerosene's src/bodyshape.cpp does (openSkel, boneIndex): the ped's object gives its skeleton
// through its table's function at +0xA8, and the game's routine at game+0x746E0 (skeleton, joaat of the bone's
// lower-case name, out index) answers. Its first bytes are checked before it is ever called; every call is guarded.
//
// On the script thread.

#include <cstdint>
#include <string>

#include "core/health.h"
#include "plugin/natives.h"

namespace gta6d::bones {

// The bone's index in this ped's skeleton (e.g. "skel_r_hand"), or -1 with the reason.
bool CameraPoint(const natives::Entity& ped, int point, float out[3]);
bool FacePosition(const natives::Entity& ped, float out[3]);
// Where a bone is by its name (the director's space).
bool Place(const natives::Entity& ped, const std::string& name, float out[3]);
// The ped's skeleton in the game's memory (plugin/poser.h turns its bones). False with the reason.
bool SkeletonOf(const natives::Entity& ped, uintptr_t* skeleton, std::string* why);
// The same without asking it for a bone: whether the ped still has the skeleton that SkeletonOf gave.
bool SkeletonNow(const natives::Entity& ped, uintptr_t* skeleton, std::string* why);
bool PlaceIn(uintptr_t skeleton, int bone, float out[3]);   // where a bone of it is, by its number
int IndexOf(const natives::Entity& ped, const std::string& name, std::string* why);
// A bone's name for all of these where only its id is known: the game's skeletons have bones nobody has the name of.
std::string ById(uint32_t id);

// How it stands, for plugin/health.h: from any thread, and nothing is tried by it.
health::Part Health();

}  // namespace gta6d::bones
