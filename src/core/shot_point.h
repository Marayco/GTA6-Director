#pragma once

// Where a shot of the film's at one of its people goes. The recording has where the line of the person's aim met the world as they
// fired (GunShot::at): their head, a leg, the wall beside them. The shot goes there again, along with whom it was at when that one
// was moved or turned by hand since. Only where that says nothing it goes to the chest.

#include <vector>

#include "core/film.h"
#include "core/gunplay.h"
#include "core/walk_plan.h"

namespace gta6d {

// The place `shot`, one of `by`'s, was fired at `whom`, as the film has them now (`blocks`: whom's walks, core/performance_carry.h
// BlocksByPlan). It goes with the take they are in at that frame, or were in last: one shot dead stays where it left them. A take
// recorded for an actor while the film played has its shots where the film had everybody then: no move of theirs is in it, which
// the names of the two takes tell. False when nothing is known: a shot without a place, or at somebody on a seat or without a take.
bool WentTo(const Item& by, const GunShot& shot, const Item& whom, const std::vector<WalkBlock>& blocks, float went[3]);

// Nearer to the hand than this (metres) the aim's line met something at the weapon itself: a metre from who fires.
inline constexpr float kLeastFromTheHand = 0.55f;
// A bullet told to end on a surface may end before it: it is told to go on for so long (metres).
inline constexpr float kShotGoesOn = 0.3f;
// Seen from the chest a body reaches so far down and up, and a line that passes its middle within kMeetsTheBody (metres) meets it. Of
// 42 shots that killed somebody on foot in the films looked at 38 went by within 0.21 m, down to the shins, the others by 0.30 to 0.48.
inline constexpr float kFeetUnderTheChest = 1.3f;
inline constexpr float kHeadOverTheChest = 0.45f;
inline constexpr float kMeetsTheBody = 0.25f;
// None of 400 shots at somebody on foot went by them farther than 2.1 m. One that would was fired at somebody who is elsewhere now:
// moved in time, or by hand after the take.
inline constexpr float kFarthestBeside = 3.0f;
// Where a shot goes that leaves the weapon at `hand` and went to `went` (WentTo). `to` is the chest of whom it is at, and then where
// it goes: to that place and a little past it, and past their body when the line met something before them, for glass lets a bullet
// through. It stays at the chest when the place is at the weapon or behind who fires, when they are not there any more, and when
// the shot `kills` and would go by them.
void ShotGoes(const float hand[3], const float went[3], bool kills, float to[3]);

}  // namespace gta6d
