#pragma once

// The scene's props in the game (core/scene_props.h): each tick the director says which there are and where; this makes
// what is missing (spawn::AskObject), stands it there, held in place, moves it as the film moves it, and takes away what
// is no longer wanted.
//
// Keep on the script thread; the rest from any.

#include <cstdint>
#include <string>
#include <vector>

#include "core/left_behind.h"
#include "core/prop_list.h"
#include "core/scene_props.h"
#include "plugin/natives.h"

namespace gta6d::scene_props {

struct Want {
  int item = 0;            // the film's item
  std::string name;        // its model's name, for the log
  uint64_t model = 0;      // core/model_key.h
  float position[3] = {};  // where its foot is (the director's space)
  float heading = 0;       // degrees, as the film has them
  float tilt[2] = {};
  bool solid = true;
};

// What the scene should have now. Once a tick; one asked for before and not now goes.
void Keep(const std::vector<Want>& wants);

// How a prop of the film stands.
struct Status {
  bool there = false;   // it is in the game
  bool making = false;  // the game was asked for it, or will be in a moment
  std::string why;      // why there is none
};
Status Of(int item);
// Whether one is still to be made: an export waits for it.
bool AnyToCome();
// Asks the game once more for one it did not make.
void AskAgain(int item);

// The prop the editor has in hand (0: none): it goes where the pointer is on the ground, and is no ground itself.
void SetInHand(int item);
bool InHand(const natives::Entity& object);
// Which prop of the film an object of the game is; 0 for none.
int ItemOf(const natives::Entity& object);

// The objects the picker offers (data/props.txt, packed in the plugin's file), read once.
PropListPtr Offered();

// A model's box, as the game says it (GET_MODEL_DIMENSIONS). False while it is not known: it is asked for in the next
// tick, and a model the game knows no box of stays without.
bool BoxOf(uint64_t model, PropBox* box);

// How it stands, as JSON; with `places` (on the script thread only) where the game has each.
std::string State(bool places);

// All of them out of the game now; what cannot be taken out is written to `left`.
void RemoveAllNow(std::vector<LeftEntity>* left);

}  // namespace gta6d::scene_props
