#pragma once

// A recording's gun. The recorder reads, each tick the person's
// character is on foot, the weapon in its hand, whether the person aims and whether a shot left the weapon, whom
// the aim was on and where its line met the world (GunSample). The recording keeps that on the actor that plays
// the character, on the film's clock (Gunplay, Item::gun): it holds the weapon from that frame, aims and fires
// where the person did, and the person of the street it killed dies at its frame (Item::dies_at). A reload is
// not read: no native Kerosene calls tells one.

#include <cstdint>
#include <vector>

#include "core/world_time.h"

namespace gta6d {

// The game's "Unarmed": nothing in the hand, as 0 is.
inline constexpr uint32_t kUnarmedWeapon = 0x5595784Fu;

// One point along a thrown weapon's flight path, relative to its throw time.
struct FlightKey {
  float after = 0;    // seconds after the throw
  float at[3] = {};   // world position in director space
  float turn[3] = {}; // radians (pitch, roll, yaw), as game::Turn / game::SetTurn
};

// Where something thrown went off, and when: seconds after the throw, 0 when the recording did not see it. `blast`: with which
// of the game's explosions, by its number; -1 when none was seen (core/throw_watch.h).
struct Landed {
  float at[3] = {};
  float after = 0;
  int blast = -1;
  std::vector<FlightKey> flight;
  bool known() const { return after > 0; }
};

// Interpolated place and turn of a thrown weapon `after` seconds from its throw. False before it appears or from its blast on.
bool FlightAt(const Landed& landed, float after, float at[3], float turn[3]);

// One tick of the person's character, its seconds from the recording's start.
struct GunSample {
  double seconds = 0;
  uint32_t weapon = 0;     // which it has; 0 or kUnarmedWeapon for nothing in the hands
  int place = 0;           // ... and where on it, by the game's own numbers: 0 the right hand (core/gun_place.h)
  bool picked_up = false;  // they did not have it on them when the recording began (it is out of a boot, or off the ground)
  bool aiming = false;     // the person aims (IS_PLAYER_FREE_AIMING)
  bool shooting = false;   // a shot left the weapon in this tick (IS_PED_SHOOTING)
  bool reloading = false;  // the person is reloading (IS_PED_RELOADING)
  int target = -1;         // the person of the street the aim was on (core/recorded_scene.h OtherTrack::key); -1 none
  bool has_from = false;
  float from[3] = {};      // their feet, when known: how far an aim turned is seen from there
  bool has_at = false;
  float at[3] = {};        // where the aim's line met the world, or its far end when it met nothing (AimLineEnd)
  // The aim is not read but the way they face (core/followed_gun.h): whom its line meets for a moment is no target.
  bool guessed = false;
  // In a vehicle's seat: the shots count, each with its weapon. What is in the hand there the movement has (core/held_things.h).
  bool seat = false;
  // Of the shot that begins here: what it threw, when that was the last of a stack and something else is in the hand already
  // (core/gun_place.h ThrewTheLast); 0 for none.
  uint32_t threw = 0;
  Landed landed;   // of a shot that threw something
  // The game's setup of the weapon matching its attachments/suppressor (core/gun_setups.h); 0: plain or not looked at.
  uint32_t setup = 0;
  // Weapon object tint/paintjob index (GET_OBJECT_TINT_INDEX); 0: default finish.
  int tint = 0;
  // Exact attached CWeaponComponentInfo hashes (GET_PARTS_OF_WEAPON_OBJECT); empty if plain or legacy recording.
  std::vector<uint32_t> parts;
};

// On the film's clock, on the actor (Item::gun). From `frame` on it has `weapon` (0: nothing), at `place`: in the right hand, or
// elsewhere on it (core/gun_place.h).
struct GunHeld {
  int frame = 0;
  uint32_t weapon = 0;
  int place = 0;
};
// It aims from `from` to `until` (frames, both in) at the actor `target` (an item of the shot; 0: none), or
// at the place `at` when it has no target.
struct GunAim {
  int from = 0;
  int until = 0;
  int target = 0;
  float at[3] = {};
};
// A shot at `frame`: at the actor `target` (0: none), or at the place `at`.
struct GunShot {
  int frame = 0;
  int target = 0;
  float at[3] = {};
  // What it was made with, when that had left the hand by then (a thrown weapon), or it was made in a vehicle's seat; 0: what
  // is in the hand.
  uint32_t weapon = 0;
  Landed landed;
};
// Attachments/preset setup, paintjob tint, and exact component hash list for a weapon (core/gun_setups.h).
struct GunSetup {
  uint32_t weapon = 0;
  uint32_t setup = 0;
  int tint = 0;
  std::vector<uint32_t> parts;
};
struct Gunplay {
  std::vector<GunHeld> held;    // in the order of their frames, each another weapon than the one before, or at another place
  std::vector<GunAim> aims;     // in order, never overlapping
  std::vector<GunShot> shots;   // in order
  // Frames at which the person began reloading their weapon (IS_PED_RELOADING rising edge).
  std::vector<int> reloads;
  // The weapons they did not have on them until they were first in the hand. Empty in a film from before that was read.
  std::vector<uint32_t> picked_up;
  std::vector<GunSetup> setups;   // one a weapon, of those with a suppressor
  bool empty() const { return held.empty() && aims.empty() && shots.empty() && reloads.empty(); }
};

// How far the line from the camera is followed for where an aim or a shot went (metres).
inline constexpr float kAimReach = 200.0f;
// The end of that line from `from`, along a view's yaw and pitch (radians): the place of an aim at the sky, or at what is
// farther away.
void AimLineEnd(const float from[3], float yaw, float pitch, float end[3]);

// Two moments of aiming this close are one aim (seconds): the game drops the aim for a tick as the shot goes.
inline constexpr double kAimGap = 0.35;
// A long aim that turns by more than this (radians, seen from the chest) goes on as another one, which follows it without a
// frame between; none is shorter than so many seconds. One that stays on the same person does not. An aim also goes on as
// another one where the person began or ceased to play whom it is of (GunSample::guessed).
inline constexpr float kAimTurns = 0.2f;
inline constexpr double kAimPieceAtLeast = 0.25;
// A weapon that keeps firing (IS_PED_SHOOTING tick after tick) fires at most this often (seconds): ~1250 RPM ceiling
// so fast SMGs and assault rifles keep their true cadence and gunshot SFX without duplicating single-shot pulses.
inline constexpr double kShotEvery = 0.048;
// Reload rising edges closer than this (seconds) count as one reload.
inline constexpr double kReloadEvery = 0.5;
// A weapon that is at another place for less than this and back at the first (seconds) has not left it: the hand would flicker.
inline constexpr double kPlaceFlickers = 0.2;
// One that is nowhere for no longer than this and then at another place (seconds) was on its way there: put away, the game wants
// none and has it at no place for up to 0.35 s.
inline constexpr double kPlaceChanges = 0.4;

// The gun of a recording on the film's clock at `fps`: the samples (in the order of their seconds; one that
// does not come after the one before is left out), `items` the film's items made of the street's people (the
// item of the person whose OtherTrack::key is k is items[k], 0 for none). Nothing when no sample had a weapon in
// hand, aimed or shot. An aim is at the person it was on the longest; a guessed one only at who was on its line in most
// of its ticks, and else at the place ahead.
Gunplay GunplayOf(const std::vector<GunSample>& samples, int fps, const std::vector<int>& items);

// Which weapon `gun` has at `frame`, wherever on the body: the last held at or before it, the first one before them all; 0 for
// nothing. `has` is false when the gun holds no weapon at all (the actor holds what it is given otherwise). What is in the hand
// is another question (core/gun_place.h GunWishAt).
uint32_t HeldAt(const Gunplay& gun, double frame, bool* has);
// The setup, paintjob tint, and exact attachment parts the actor is given `weapon` in; 0 / empty for default.
uint32_t SetupOf(const Gunplay& gun, uint32_t weapon);
int TintOf(const Gunplay& gun, uint32_t weapon);
const std::vector<uint32_t>& PartsOf(const Gunplay& gun, uint32_t weapon);
void HasSetup(Gunplay* gun, uint32_t weapon, uint32_t setup);
void HasTint(Gunplay* gun, uint32_t weapon, int tint);
void HasParts(Gunplay* gun, uint32_t weapon, const std::vector<uint32_t>& parts);
// The same with its place; null when the gun holds no weapon at all.
const GunHeld* HoldAt(const Gunplay& gun, double frame);
// What `gun` has on the body with the hand empty at `frame`: what it draws next, else what it held last; not a weapon that was
// picked up before that was done. 0 for nothing.
uint32_t CarriedGunAt(const Gunplay& gun, double frame);
// The weapon that comes into the right hand after the one they have at `frame`, another than that; not one that is picked up
// before then. 0 for none.
uint32_t NextGunAt(const Gunplay& gun, double frame);
// The weapon an empty right hand draws after `frame` and no more than `lead` frames after it; 0 for none.
uint32_t DrawnWithin(const Gunplay& gun, double frame, double lead);
// A recorded body has its hand at the weapon as that is told to be there, and the game takes a moment for it: so long before
// (seconds).
inline constexpr double kDrawnAhead = 0.25;
// The game counts a throw when the weapon is out of the hand: it is of what the hand held until then, at most so long before
// (seconds).
inline constexpr double kThrownWithin = 0.5;
// What `shot`, one of `gun`'s, was made with when the hand is empty at its frame: what is kept with it, else what the hand held
// until shortly before (a film saved without it). 0 when something is in the hand, or nothing was. A gun on the body is in none.
uint32_t LeftTheHand(const Gunplay& gun, const GunShot& shot, int fps);
// What the hand held until the very frame of `shot` when it has something else from there on; 0 for none. Nothing fires in the
// frame it comes into the hand: when that was a thing to throw, it was thrown. A film from before GunSample::threw has the last
// of a stack as a shot of the gun that came next.
uint32_t GaveWayAt(const Gunplay& gun, const GunShot& shot);
// ... or with what is in the hand still. 0: nobody knows.
uint32_t ShotWith(const Gunplay& gun, const GunShot& shot, int fps);
// Whether `shot` can leave fire and marks where it went, as no bullet does. `heavy`, `thrown`: the kind of what it was made with.
// Where nothing is known of its landing (a film from before that was kept, a recording that ended first) what is thrown goes
// off all the same.
bool ShotBurns(const GunShot& shot, bool heavy, bool thrown);
// The frame what `shot` threw goes off at in the film, once it is known (GunShot::landed).
int GoesOffAt(const GunShot& shot, int fps);
// How the film makes a shot with `weapon` again when the hand has `in_hand`. That gun fires; before it has come into the hand a
// bullet goes from there. Of what is `thrown`, and of a launcher that is not in the hand, nothing does: the game has no grenade and
// no rocket to let go of then, and keeps the weapon it makes for the try for good, in a store of 450. What went off in the
// recording the film sets off itself (core/world_blasts.h AllBlasts).
enum class ShotBy { kGun, kBullet, kNothing };
ShotBy HowToShoot(uint32_t weapon, bool thrown, uint32_t in_hand);
// Where something is thrown to from `from`, for a line that met the world at `at`: there, or as far on the way as an arm throws.
inline constexpr float kThrowReach = 40.0f;   // metres
void ThrowTo(const float from[3], const float at[3], float to[3]);
// About where something came down that nobody saw land, thrown from `from` at `whom`, the shot aimed at `at`. Null for one who sits
// in a vehicle then: their place in the film is where they got in, and the shot's own aim is what there is.
void ThrownAbout(const float* from, const float* whom, const float at[3], float to[3]);
// The aim `frame` is in (an index of gun.aims), or -1.
int AimAt(const Gunplay& gun, double frame);
// Whether the aim `now` (indices of gun.aims) is the next stretch of the same long aim as `was`; and the frame that long
// aim began at.
bool AimGoesOn(const Gunplay& gun, int was, int now);
int AimRunFrom(const Gunplay& gun, int aim);
// The aim that begins after `frame` and within `lead` frames of it (an index of gun.aims), or -1: a fight played
// back starts that much ahead, the game's fighter taking over a second to turn and raise its weapon.
int AimComing(const Gunplay& gun, double frame, double lead);
// How long before an aim its fight is begun (seconds): the game's fighter, told at the aim's first frame, had its
// pistol up 1.3 s later (2026-12-17), when the person had theirs up from that frame.
inline constexpr double kFightLead = 1.2;

// How an aim is played back.
//   Hold   the weapon kept on whom or what the person aimed at (the game's aim while going to a place, as a weapon
//          move's: core/weapon_moves.h), up within half a second of the world, and fired at the frames the person fired.
//   Fight  the game's own fight with whom the person aimed at, only for an aim the film is played into and only when asked
//          for (`fights`): it takes over a second to raise the weapon, shoots and reloads when it chooses, another time in
//          each take, and never with a police officer's model.
enum class AimBy { None, Fight, Hold };
struct AimNow {
  int aim = -1;          // an index of Gunplay::aims
  AimBy by = AimBy::None;
};
// How long before its aim a held weapon is raised, and how late into one a fight may still begin (seconds).
inline constexpr double kHoldLead = 0.5;
inline constexpr double kFightLate = 0.25;
// What this gun's actor does at `frame`. `runs`: the film plays, or a video's frames move it on. `was`: what it did until
// now; an aim ends as it began, but a fight does not outlast its film's running. `fights` false: every aim is held.
AimNow AimToPlay(const Gunplay& gun, double frame, int fps, bool runs, const AimNow& was, bool fights = true);
// Whether `gun` fires at the actor `target` at `frame`, or a frame or two from it: the shot that kills them is its own.
bool ShotAt(const Gunplay& gun, int target, int frame);
// How long before their death a shot at somebody is the one that killed them (seconds): they were hit more than once, or
// were first seen dead when they had fallen.
inline constexpr double kKilledWithin = 2.0;
// Whether `gun` has the shot that kills the actor `target`, who dies at `dies_at`: at them, up to kKilledWithin before it
// (or a frame or two after). The film adds a shot of its own only to a gun that has none.
bool ShotDead(const Gunplay& gun, int target, int dies_at, int fps);
// The film playing from `before` to `now` (frames): the shots it passed, `before` left out and `now` in. One at the film's
// first frame has no frame before it: it is passed as the film leaves that. None when the film went back, on by more than
// `within` frames (the playhead was put there), or `before` is below 0.
std::vector<int> ShotsPlayed(const Gunplay& gun, double before, double now, double within);
std::vector<int> ReloadsPlayed(const Gunplay& gun, double before, double now, double within);
// The same for a film that came to the end of its loop at `last` and went on from `first` to `now`: those of the loop's end,
// and those from its beginning on, `first` in.
std::vector<int> ShotsPlayedRound(const Gunplay& gun, double before, double last, double first, double now, double within);
std::vector<int> ReloadsPlayedRound(const Gunplay& gun, double before, double last, double first, double now, double within);

// Whether an actor that dies at `dies_at` (Item::dies_at; below 0: never) is dead at `frame`.
inline bool DeadAt(int dies_at, double frame) { return dies_at >= 0 && frame >= dies_at; }
// Whether an actor whose ped is dead (`down`) is to have a living one at `frame`: before its death, and when it has none (any
// more) and it was the film that `killed` it. Who died of something else in a film without its death lies there.
inline bool AliveAgain(int dies_at, double frame, bool killed, bool down) {
  return down && (dies_at >= 0 ? !DeadAt(dies_at, frame) : killed);
}
// How a film that meets what happens in it as `film` says (core/world_time.h) meets that death at `frame`: it plays through one no more
// than `within` frames ago. Who died before that, or is dead in its first frame, was put past it and lies there: nothing waits.
inline Meets DeathMet(Meets film, int dies_at, double frame, double within) {
  return dies_at > 0 && DeadAt(dies_at, frame) && frame - dies_at < within ? film : Meets::PutPast;
}

}  // namespace gta6d
