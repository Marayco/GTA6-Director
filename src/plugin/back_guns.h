#pragma once

// The long guns somebody has on them and in no hand, for a recording (core/back_guns.h): read where the game keeps them
// (core/back_gun_look.h), whether they are shown or not.
//
// On the script thread.

#include <vector>

#include "core/back_guns.h"
#include "plugin/body_rig.h"

namespace gta6d::back_guns {

// Of somebody whose skeleton is read. False when it could not be told, which is not the same as nothing.
bool On(const body_rig::Rig& rig, std::vector<BackGun>* out);
// Whether the game shows the person their own gun on this one's back: it is the person's character, or goes with them.
bool HasTheGames(const natives::Entity& ped);
// Whether something is seen on the bone of the right hand that weapons hang on: one that is drawn is there for up to 0.36 s before
// any of the game's places has it. Goes through all the game's objects.
bool AtTheHand(const natives::Entity& ped);

}  // namespace gta6d::back_guns
