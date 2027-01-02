#pragma once

// The film's props in the game: objects in an actor's hands and cash on the floor around it (core/hand_props.h).
//
// Each tick the director says, for each actor, what it should have; this makes what is missing (spawn::AskObject),
// fastens a hand's prop to the hand's bone (plugin/bones.h, ATTACH_ENTITY_TO_ENTITY), holds a floor piece where it
// goes (fastened to the ped too: Want), and takes away what is no longer wanted. A prop is never solid: nothing runs
// into it, and it never falls.
//
// On the script thread, but State and RemoveAllNow.

#include <cstdint>
#include <string>
#include <vector>

#include "core/left_behind.h"
#include "plugin/natives.h"

namespace gta6d::props {

// Want::bone for a thing fastened to the ped as a whole: to its skeleton's root, which has the ped's own directions (x to
// the right, y ahead, z up) and moves with its pose.
inline constexpr char kThePedItself[] = "ped";

struct Want {
  std::string key;         // unique for its owner: "right", "left", "floor 3"
  uint64_t model = 0;      // core/model_key.h
  // In a hand: fastened to this bone of the ped, so far from it and so turned (metres; radians, as this build's attach
  // takes them; the bone's own axes).
  std::string bone;
  float offset[3] = {};
  float rotation[3] = {};
  bool seen = true;        // drawn when the owner is; one that is not yet is made and fastened already
  bool awaited = false;    // a still and a video wait until it is on its owner (AnyToCome)
  // It hangs on the body, and in no hand: made once most of what the film asks the game for has come, and never when the game
  // has given its owner the same thing itself.
  bool on_body = false;
  // Not 0: this weapon as a thing by itself (spawn::AskWeaponThing), on its bone, and `model` is 0. It is drawn only once it is
  // fastened, and one the game does not make is not asked for again.
  uint32_t weapon = 0;
  uint32_t setup = 0;      // weapon ready setup hash (core/gun_setups.h) when weapon != 0
  int tint = 0;            // weapon tint index when weapon != 0
  std::vector<uint32_t> parts;  // exact CWeaponComponentInfo hashes when weapon != 0
  // Else it lies on the ground under `place` (the director's space), turned to `heading` (radians), and stays there
  // whatever the ped does. It is fastened to a person all the same: the game shows a "pick it up" mark and prompt by
  // cash lying loose or fastened to a prop (the game's loot), and none by cash a person has on them (seen in the game,
  // 2026-12-18). Not the actor, whose walk carried it half a metre about, but a stand-in: a person of the actor's
  // model the owner has besides, not drawn, met by nothing and held where `StandIn` puts it.
  float place[3] = {};
  float heading = 0;
};

// Where the owner's stand-in stands, for what lies on the ground (the director's space; radians).
struct StandIn {
  uint64_t model = 0;
  float place[3] = {};
  float heading = 0;
};

// What this owner (an actor's item) should have now, fastened to this ped (or to its stand-in, made when one of the
// wants lies on the ground). What is in a hand is `seen` or not, as the actor is: the game draws it by itself.
void Keep(int owner, const natives::Entity& ped, const std::vector<Want>& wants, const StandIn& stand_in, bool seen = true);
// A stand-in of its own for `key` (below 0: never an owner's item), held where `at` says, not drawn and met by nothing:
// what a climbing actor is fastened to (plugin/director.cpp KeepClimbs). Invalid until it is made. It is kept while it
// is asked for each tick, as an owner's things are, and goes at the EndTick of a tick it was not.
natives::Entity Anchor(int key, const StandIn& at);
// The stand-ins there are: the film's, never the street's people to be taken out (plugin/population.h).
std::vector<natives::Entity> StandIns();
// Whether an `awaited` one is still to be made or fastened (core/made_ask.h ThingToCome): as with the scene's props, one the
// game failed to make a few times is waited for no more.
bool AnyToCome();
// What this owner has in its hands drawn or not from here on, as Keep's `seen` has it: where no Keep comes.
void Show(int owner, bool seen);
// Every owner not kept since the last call loses what it had. Once a tick, after the owners' Keep.
void EndTick();
// How it stands, as JSON: each owner's props, made or waiting, and why one failed; with `with_places` (on the script
// thread only) where each is.
std::string State(bool with_places = false);
// Whether this object is one of the film's props (hand/chute/floor), or a weapon made as a thing by itself (plugin/weapon_things.h).
bool Owns(const natives::Entity& object);
struct ActiveObject {
  natives::Entity entity;
  uint64_t model = 0;
  int owner = 0;
};
// Active visible non-weapon props spawned by props::Keep (for rigged prop skeleton playback).
void ActiveObjects(std::vector<ActiveObject>* out);
// All the props out of the game now; what cannot be taken out is written to `left`.
void RemoveAllNow(std::vector<LeftEntity>* left);

}  // namespace gta6d::props
