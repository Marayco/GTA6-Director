#pragma once

// A vehicle's damage in the game: its tyres, how damaged it is, and making it whole (core/vehicle_damage.h). All of it on
// the script thread.

#include <cstdint>

#include "core/vehicle_damage.h"
#include "plugin/natives.h"

namespace gta6d::damage {

// The wheels the game's scripts know of this vehicle, a bit a wheel; none for a boat.
uint8_t TyresOn(const natives::Entity& vehicle);
// How the tyres `on` it are. `had`: as they were at the last look; false when the game does not say. Asks once a wheel, and
// some more for one that is damaged.
bool ReadTyres(const natives::Entity& vehicle, uint8_t on, const TyresBurst& had, TyresBurst* out);
// Bursts one with the game's own bang, or mends it.
void BurstTyre(const natives::Entity& vehicle, int wheel, bool to_the_rim);
void MendTyre(const natives::Entity& vehicle, int wheel);
// Whether its tyres can burst at all: neither a bullet nor BurstTyre does anything to those that cannot.
void TyresCanBurst(const natives::Entity& vehicle, bool can);
bool TyresCanBurst(const natives::Entity& vehicle);

// Whether no window of it is broken, and which `of` them are there, up and whole, a bit each (core/vehicle_damage.h WindowLog).
// False when the game does not say. The second asks once a window.
bool WindowsWhole(const natives::Entity& vehicle, bool* whole);
bool WindowsUp(const natives::Entity& vehicle, uint16_t of, uint16_t* up);
// Breaks one with its shards and its noise, or takes its glass out without. Only one that is up and whole.
void SmashWindow(const natives::Entity& vehicle, int window);
void TakeWindowOut(const natives::Entity& vehicle, int window);

// How damaged it is. False when the game does not say.
bool Look(const natives::Entity& vehicle, DamageLook* look);
// Makes it whole: dents, glass, parts, tyres, bullet holes, engine. The game does most of it some ticks later, and shuts
// its doors; what it is fitted with is to be looked at again after it.
void Mend(const natives::Entity& vehicle);
// Takes the bullet holes and scratches off, and nothing else.
void Wash(const natives::Entity& vehicle);

// Has the game note how damaged and dirty it is; the note's number, 0 for none. It lasts as long as the game runs.
int Note(const natives::Entity& vehicle);
// Makes this one so. False when the game has no such note.
bool Restore(const natives::Entity& vehicle, int note);

}  // namespace gta6d::damage
