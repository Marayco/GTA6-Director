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

// A move that keeps the weapon on a point while its clip lasts.
bool AimsAPoint(WeaponMove move);

// Where an actor standing at `feet` (the director's space, y up) points its weapon for a move that aims: `toward` is
// the place it faces (the chest of whom it aims at, a camera's lens, or null: straight ahead along `heading`, radians,
// the director's facing: 0 looks along -z). Aim uses the target or a point 10 m ahead.
// Low Ready and Aim at the Sky use scripted clips in KeepPerformances.
void WeaponMovePoint(WeaponMove move, const float feet[3], float heading, const float* toward, float out[3]);

// How far a point aimed at may move (seen from the actor's chest, radians) before the aim is told again.
inline constexpr float kWeaponAimTurn = 0.05f;
// The angle at the chest between two aim points, radians.
float AimTurnBetween(const float feet[3], const float a[3], const float b[3]);

// Whether the hand that holds the weapon is up, aiming at `point`: near the height of the face over the pelvis (at rest
// it is held over the hip), or stretched out toward the point. All in the director's space, metres.
struct AimReach {
  float rise = 0;    // the hand's height from the pelvis (0) to the face (1)
  float reach = 0;   // how far it is from the chest toward the point
  bool up() const { return rise > 0.5f || reach > 0.45f; }
};
AimReach AimReachOf(const float face[3], const float chest[3], const float pelvis[3], const float hand[3], const float point[3]);
// A film that stands runs the world until the weapon is up and this much longer, for the pose to come to rest; at most so
// long in all (the game may still be reading the moves in).
inline constexpr double kWeaponRests = 0.4;
inline constexpr double kWeaponRaisesWithin = 12.0;
// How far over the feet the chest is, metres: where a weapon is held from.
inline constexpr float kWeaponChestHeight = 1.35f;

}  // namespace gta6d
