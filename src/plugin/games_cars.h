#pragma once

// The game's own vehicles that a recording had the person in, or somebody who goes with them (core/games_car.h): whose they
// were as it ended, before the camera is on and the film moves anything, and where. One the film took over goes back there once
// the film has it no more, out of sight until the camera is off and its place is free, and the game may do with it what it likes.
//
// But for SeeThem, FilmMayHave, LookOf, Taken and Left all of it is for the script thread.

#include <vector>

#include "core/left_behind.h"
#include "core/vehicle_parts.h"
#include "plugin/natives.h"

namespace gta6d::record {
struct Played;
}

namespace gta6d::games_cars {

// As a recording ends, before the camera comes on: reads them on the script thread. Waits for that a moment.
void SeeThem(const record::Played& played);
// Whether the film may take it over. Not one a script of the game has, nor one the game said nothing of. Any thread.
bool FilmMayHave(const natives::Entity& car);
// The look it had then; none for one the film may have, which is read once it is the film's. Any thread.
std::vector<VehiclePart> LookOf(const natives::Entity& car);

// The film has taken it over (vehicles::Adopt), any thread; and the game keeps it for the film from now on.
void Taken(const natives::Entity& car);
void Claim(const natives::Entity& car);
// It is let go for the person where it is now; the film has it again, and is about to move it.
void LetGo(const natives::Entity& car);
void TakenBack(const natives::Entity& car);
// The film stood the person's character beside it.
void PutOut(const natives::Entity& car);

// The film has it no more: home, unless the person drove on with it. False where it stays as it is now, for that or because
// nothing is known of it.
bool BringHome(const natives::Entity& car);
// The game may take it away again, if nobody else has claimed it. What BringHome sent home is so once it is there.
void Release(const natives::Entity& car);

// Those that are not home yet, for the next plugin (once no tick comes any more), and that plugin's part.
std::vector<LeftHome> Left();
void TakeOver(const std::vector<LeftHome>& left);

}  // namespace gta6d::games_cars
