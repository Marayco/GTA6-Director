#pragma once

// What an actor does with the weapon in its hands, as clips on its track: aim it, hold it low at the ready, point it at
// the sky, reload it.
//
// The Actor page's Aim at used to tell the game's fight (TASK_COMBAT_PED) for as long as it was set: a fighter kicks,
// shoots and moves as the game decides. A weapon move is a clip of the timeline, "Scenes/Weapon/<move>" (it is listed
// with the scenes, in the Weapon folder of the animation browser beside the game's own scenes with a weapon): while the
// playhead is in it the game aims the weapon at a point from where the actor stands, by its aim while going to a place
// (TASK_GO_TO_COORD_WHILE_AIMING_AT_COORD, sent to where the actor already is, with no shots and no end), or reloads
// it; before and after it the actor holds its weapon as it would.

#include <string>
#include <vector>

#include "core/film.h"

namespace gta6d {

enum class WeaponMove { None, Aim, LowReady, Skyward };

struct WeaponMoveInfo {
  WeaponMove move;
  const char* title;     // "Low Ready": the clip's name after "Scenes/Weapon/"
  float seconds;         // how long it is when it is put on the timeline
  const char* about;     // what it looks like, for a tooltip
};

// Every move, in the order the browser and the Actor page offer them.
const std::vector<WeaponMoveInfo>& WeaponMoves();

inline constexpr const char* kWeaponFolder = "Scenes/Weapon/";

// "Scenes/Weapon/Aim" for Aim; empty for None.
std::string WeaponMovePath(WeaponMove move);
// The move a clip's label names; None for any other label (a scene of the Weapon folder is a scene, not a move).
WeaponMove WeaponMoveOf(const std::string& label);
bool IsWeaponMovePath(const std::string& label);
const WeaponMoveInfo* WeaponMoveInfoOf(WeaponMove move);

// The clip of a weapon move the frame is in (its index in `clips`); -1 when it is in none.
int WeaponMoveAt(const std::vector<Clip>& clips, int frame);

// A move that keeps the weapon on a point while its clip lasts (every move so far).
bool AimsAPoint(WeaponMove move);

// Where an actor standing at `feet` (the director's space, y up) points its weapon for a move that aims: `toward` is
// the place it faces (the chest of whom it aims at, a camera's lens, or null: straight ahead along `heading`, radians,
// the director's facing: 0 looks along -z). Aim: at `toward` itself (10 m ahead with none); Low Ready: at the ground
// 2.2 m ahead; Skyward: steeply up ahead.
void WeaponMovePoint(WeaponMove move, const float feet[3], float heading, const float* toward, float out[3]);

// How far a point aimed at may move (seen from the actor's chest, radians) before the aim is told again.
inline constexpr float kWeaponAimTurn = 0.05f;
// The angle at the chest between two aim points, radians.
float AimTurnBetween(const float feet[3], const float a[3], const float b[3]);

// How much of the world's time the game needs to raise the weapon when an aim is told while the film stands.
inline constexpr float kWeaponRaiseSeconds = 1.0f;
// How far over the feet the chest is, metres: where a weapon is held from.
inline constexpr float kWeaponChestHeight = 1.35f;

}  // namespace gta6d
