#pragma once

// What hangs on somebody, a bag on the back, a radio on the shoulder, and what a hand holds beside a weapon in the other one.
// The recorder asks here which of the objects the game has fastened to somebody it keeps, and the director which of the
// recorded ones an actor has at a moment of the film. Nothing here touches the game.
//
// Clothes are never among them: they are part of a body's skeleton (plugin/body_rig.h) and no objects. Nor is a weapon, which has
// a record of its own that says where on them it is (core/gun_place.h): its model alone is a black block.

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/body_play.h"
#include "core/gun_place.h"
#include "core/held_things.h"

namespace gta6d {

// --- the recorder's side ---------------------------------------------------------------------------------------------

// One of the game's objects that is fastened to somebody, at one look at them.
struct FastenedThing {
  HeldThing thing;
  bool is_weapon = false;   // it is the object of something the game counts as a weapon, as a phone is one
  uint32_t weapon = 0;      // ... of this; 0 where that could not be read
  int number = -1;          // of its bone in their skeleton, for the log
  uint32_t object = 0;      // its own number among the game's objects (plugin/pools.h Near), 0 for none told: it names this one as
                            // long as it is there, also when nobody has it. For whoever follows a thing that is put down; no rule
                            // here goes by it
};
struct ArmedHands {
  bool right = false, left = false;
};
// The hands that have one of the weapons there are in them (`listed`, as for WhatTheHandsHave).
ArmedHands HandsWithAGun(const GunAnswers& has, bool (*listed)(uint32_t weapon));

// Of one person at the same time, in the recording as in the film.
inline constexpr size_t kMostOnSomebody = 6;
// Weapon-only hand bones (wh_r / wh_l): regular hand props fasten to ph_r / ph_l, never weapon bones.
inline constexpr uint32_t kWeaponRightBone = 0x7D177861u;
inline constexpr uint32_t kWeaponLeftBone = 0x83C1537Cu;
inline bool IsWeaponHandBone(uint32_t bone) { return bone == kWeaponRightBone || bone == kWeaponLeftBone; }
// What of it all is kept: no weapon and nothing in a hand that has one, which is of the gun, and a parachute's canopy neither,
// which the film makes itself (core/chute.h). `told`: weapons can be told from things here (plugin/pools.h Weapons). Where they
// cannot, nothing on the body is kept, nor in the other hand of somebody armed. A weapon that could not be read is kept as
// anything else in the hands of somebody without one, and not beside one. No more than kMostOnSomebody, the hands' first.
std::vector<HeldThing> KeptOfALook(const std::vector<FastenedThing>& on_them, const ArmedHands& guns, bool told,
                                   bool (*listed)(uint32_t weapon));
// Whether the look told what is in the hands. Not when one has a thing that would be kept and hangs on a bone without an id, by
// which nothing can be fastened again: that is not the same as an empty hand.
bool HandsTold(const std::vector<FastenedThing>& on_them, const ArmedHands& guns, bool told, bool (*listed)(uint32_t weapon));

// --- the film's ------------------------------------------------------------------------------------------------------

// What has an actor's hands at a moment of the film.
struct HandsNow {
  bool dead = false;
  bool falls = false;                              // ... and the recording's fall is shown
  bool taken_right = false, taken_left = false;    // by a weapon, or by a prop of the film's
  bool chute = false;                              // the film shows a parachute of its own on them
};
// Whether an actor has a recorded thing then. The hands let go of theirs when they die, but where the recording shows the fall:
// then it says how long. What hangs on the body has nothing to do with the hands, and stays on the dead.
bool HasTheThing(const HeldThing& thing, const HandsNow& now);

// A thing of the recording at a moment of the film.
struct ThingNow {
  int span = 0;                       // of BodySpansOf
  int index = 0;                      // of its track's `held`: the same from tick to tick
  const HeldThing* thing = nullptr;   // the track's own
  double in = 0;                      // seconds until it is there, 0 or less from then on
};
// What the hands hold, weapons on a seat too, while a take plays that has it, and what they will within `ahead` seconds.
std::vector<ThingNow> HeldInTheFilm(const std::vector<BodySpan>& spans, const BodyTrackFor& track_for, double time, int fps, double ahead);
// The frame from which on an actor lies dead and the recording does not say what is on them: Item::dies_at with no fall recorded for
// it, or the beginning of a death they perform, once `time` is past that (core/performance.h DeathAt). Below 0: there is none.
int DiesInTheFilmAlone(const Item& actor, const std::vector<BodySpan>& spans, double time);
// What hangs on the body. It does not come and go with the takes: between two, after the last and before the first it is what it
// was at the end of the one before, or at the beginning. From `dies` on (DiesInTheFilmAlone) it is what it was then: the recording
// may go on with somebody who lived.
std::vector<ThingNow> WornInTheFilm(const std::vector<BodySpan>& spans, const BodyTrackFor& track_for, double time, int fps, double ahead,
                                    int dies = -1);
// Whether one that hangs on the body is made beside the `has` things of the recording they have already, the hands' first. What is
// there `now` always is: a look keeps no more than there are places. The next ones wait for a place, for one thing that is taken
// otherwise again and again would leave none.
inline bool RoomOnThem(size_t has, bool now) { return now || has < kMostOnSomebody; }
// Whether any of an actor's takes has something on the body: most have not, and nothing more is asked for them.
bool WearsAnything(const Item& actor, const BodyTrackFor& track_for);

// Of the things on all the actors' bodies so many are in the film at the same time, those nearest the camera: each is one more
// object to make. Those who have theirs keep them until others are clearly nearer (core/body_follow.h).
inline constexpr int kMostWorn = 48;
inline constexpr float kWornOutOfSight = 10000.0f;   // metres that somebody who is not shown counts farther
class WornShare {
 public:
  // `away`: metres from the camera to whom each belongs. Whether each is there from now on.
  std::vector<bool> Of(const std::vector<std::string>& keys, const std::vector<float>& away);

 private:
  std::map<std::string, int> places_;
};

// Things of the film that were just taken out. The game may have them for a moment longer, on whom they were, and they are not
// its own then.
using GameReference = std::array<uint64_t, 2>;   // to one of its things or people; {}: none
class GoneLately {
 public:
  void Add(const GameReference& thing, uint64_t model, const GameReference& on) { gone_.push_back({thing, on, model, 0}); }
  // Whether one that is fastened to `on` is one of them: by its reference, or by its model where the game has none for it any more.
  bool Has(const GameReference& thing, uint64_t model, const GameReference& on) const;
  void Tick();

 private:
  static constexpr int kTicks = 60;   // from then on it is one the game made meanwhile
  struct One {
    GameReference thing, on;
    uint64_t model;
    int ticks;
  };
  std::vector<One> gone_;
};

}  // namespace gta6d
