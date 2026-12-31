#pragma once

// Where a weapon is on somebody. Which weapon they have and what is in their right hand are two questions: a rifle hangs on the
// back while both hands do something else, and the game goes on wanting a weapon in a hand that has nothing in it. The recorder
// keeps the place with the weapon (core/gunplay.h GunHeld::place), and an actor has it in the right hand only where the person had.
//
// The places are the game's own numbers, as GET_CURRENT_PED_WEAPON takes them. SET_CURRENT_PED_WEAPON takes 0, 1 and 14 to 17
// alone: what hangs anywhere else can be read and not told.

#include <cstddef>
#include <cstdint>
#include <iterator>

#include "core/gunplay.h"

namespace gta6d {

inline constexpr int kAtTheRightHand = 0;   // the bone wh_r_hand, also of a long gun that is carried low, walked, run or crouched with
inline constexpr int kAtTheLeftHand = 1;    // wh_l_hand
// A long gun that is in no hand. It hangs on the back (measured 2026-12-28: bone 513 of a lead, 478 of a guard), where the game
// shows it on the person's own character and on nobody a film makes. By the names in the game's data it may hang low at a hand as
// well, which was not seen: how far it is from that says so (HangsAtTheRightHand).
inline constexpr int kOnTheBack = 9;
inline constexpr int kOnTheBody[] = {2, 3, kOnTheBack, 10};
inline constexpr size_t kBack = 2;          // which of those kOnTheBack is

// A gun that was in the left hand (e.g. left-shoulder lean/aim) goes into the actor's left hand (kAtTheLeftHand).
inline constexpr bool kGunInTheLeftHand = true;
// A gun that hung on the body is what an actor with empty hands keeps on it, to be seen there; until then that is what it draws
// next (CarriedGunAt).
inline constexpr bool kGunsOnTheBody = false;

inline bool IsAWeapon(uint32_t weapon) { return weapon != 0 && weapon != kUnarmedWeapon; }
inline bool InAHand(int place) { return place == kAtTheRightHand || place == kAtTheLeftHand; }
bool IsAPlace(double number);   // one of those above: of a film's file

// How far the object of a weapon is from the bones of the hands (metres); below 0 where nobody knows.
struct FromTheHands {
  float right = -1, left = -1;
};
inline constexpr float kHangsWithin = 0.12f;
inline bool HangsAtTheRightHand(const FromTheHands& off) {
  return off.right >= 0 && off.left >= 0 && off.right <= kHangsWithin && off.right < off.left;
}

// What the game answers of somebody's weapons: at each place, one in a hand only once its object is there, and the one it wants in
// the right hand, there or not.
struct GunAnswers {
  uint32_t right = 0, left = 0;
  uint32_t body[std::size(kOnTheBody)] = {};   // at kOnTheBody
  uint32_t wanted = 0;
  FromTheHands hangs;                          // of the object at kOnTheBack
};
// The one question for "in the hand", of the recorder, of who keeps an actor's weapon and of its aims and shots: what is in the
// right hand; 0 for nothing. What is only wanted is not, and what is on the back only where it hangs at the hand.
uint32_t InTheRightHand(const GunAnswers& has);
uint32_t InTheHands(const GunAnswers& has);   // ... or in the left one
// Whether `weapon`, told to be in the hand, has come: it is in the right hand, or in the left where one is told to be there. One
// that is only wanted, which it is from the moment it was told, or was given and hangs on the back, has not: it is told again.
bool HasCome(const GunAnswers& has, uint32_t weapon, bool left = kGunInTheLeftHand);

// The weapon somebody has, and where, at one look of the recorder.
struct GunThere {
  uint32_t weapon = 0;   // 0 for nothing
  int place = kAtTheRightHand;
  double seen_at = -1;   // the second a weapon was last at one of the places; below 0: never
  double had_at = -1;    // ... and in a hand,
  uint32_t had = 0;      // ... and which
};
// On its way up or down a weapon is at no place and only wanted, for 0.1 to 0.35 s (measured 2026-12-28): for so long (seconds) after
// one was somewhere it stays where it was. After that nothing is in the hand: the game wanted a pistol for 13 seconds that was
// nowhere, and a rifle for 5 with a phone in the hand.
inline constexpr double kWantedBridges = 0.4;
GunThere WhereTheGunIs(const GunAnswers& has, const GunThere& last, double seconds);

// What a look at somebody's hands is of (plugin/body_capture.cpp): one of the weapons there are, or things. The object of a weapon
// is at the hand before any place has it: for kWantedBridges from when one was first only wanted, what hangs there may be that
// and no thing they hold, and the look says nothing. A gun on the back is in no hand, which may well have a phone in it.
enum class HandsHave { Things, AWeapon, OneOnItsWay };
// `listed`: whether something is one of the weapons there are; a phone is a weapon to the game and none of them. `since`: the
// second one was first only wanted, below 0 for none, kept by who looks.
HandsHave WhatTheHandsHave(const GunAnswers& has, bool (*listed)(uint32_t weapon), double seconds, double* since);

// Of a shot that begins at `seconds`: the last thing of a stack is gone from the hand when the game counts the throw, and what
// they had before is in it already, or wanted there, which fires nothing. `before`: the tick before; `throws`: what was in the hand
// then is a thing to throw. What was thrown, or 0: the shot is of what is in the hand.
uint32_t ThrewTheLast(const GunThere& before, const GunThere& now, double seconds, bool throws);

// Somebody throws one after the other out of a stack. A moment after a throw the game brings the next one, and until that is in the
// hand it says the weapon is at the back: 18 frames of 60 (the tester's sticky bombs). Told so, an actor puts it away and draws it anew
// each time. `weapon`: what was thrown at the frame `thrown`, and is in the hand again from `until` on.
struct NextOfAStack {
  uint32_t weapon = 0;
  int thrown = 0;
  int until = 0;
};
inline constexpr double kNextComesWithin = 0.35;   // seconds it is at no hand
// Whether `frame` lies between such two; of a throw the recording followed (GunShot::landed).
bool BetweenTwoThrows(const Gunplay& gun, double frame, int fps, NextOfAStack* out);

// What an actor does with its hands at a moment of the film.
struct GunHands {
  bool raised = false;   // it aims, or does a weapon move: with the weapon it has
  int dies_at = -1;      // Item::dies_at
  int fps = 30;
};
// What the game is told of the weapon of an actor.
struct GunWish {
  bool recorded = false;         // its gun says so; else the weapon it was given counts
  uint32_t has = 0;              // the weapon it has, wherever that is
  uint32_t weapon = 0;           // in the hand at `place`; 0 for none
  int place = kAtTheRightHand;
  uint32_t carry = 0;            // on it with empty hands
  uint32_t next = 0;             // drawn after what is in the hand: given while that is, so that it is loaded by then
};
GunWish GunWishAt(const Gunplay& gun, double frame, const GunHands& hands, bool left = kGunInTheLeftHand, bool on_the_body = kGunsOnTheBody);

// What is in the hand of somebody who died is read for so long after it (seconds), and is out of it by then: the dead let go.
inline constexpr double kDeadHandSeconds = 1.5;
// From which frame on an actor that dies at `dies_at` has let go of what it had in the hand, and has it no more: where the
// recording saw that, else kDeadHandSeconds later. -1: never, there was nothing in it. A gun put away before stays on it.
int LetsGoAt(const Gunplay& gun, int dies_at, int fps);

}  // namespace gta6d
