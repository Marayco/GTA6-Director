#pragma once

// The scene's props in the game (core/scene_props.h): each tick the director says which there are and where; this makes
// what is missing (spawn::AskObject), stands it there, held in place, moves it as the film moves it, and takes away what
// is no longer wanted.
//
// Keep on the script thread; the rest from any.

#include <cstdint>
#include <memory>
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
  std::string screen_movie;        // normalized Bink movie under movies/ (no .bk2), 0x<hex32>, or file:<path.bk2>; empty = none
  float screen_brightness = 1.0f;  // emissive shader brightness multiplier (0..100x)
};

// What the scene should have now. Once a tick; one asked for before and not now goes.
void Keep(const std::vector<Want>& wants);

// How a prop of the film stands.
struct Status {
  bool there = false;          // it is in the game
  bool making = false;         // the game was asked for it, or will be in a moment
  std::string why;             // why there is none
  int screen_slots = -1;       // render target slots on the model (-1 unknown yet, 0 none)
  uint32_t screen_rt_hash = 0; // slot-0 render target hash on the model (0 if none / projector-only)
  bool screen_rt_ready = false;
  bool led_shader_bound = false;  // dynamic LED screen shader slot bound on model's ext34
  bool movie_playing = false;     // requested screen_movie is loaded and bound
  std::string movie_why;          // status or problem with screen_movie
};
Status Of(int item);

// Models in Offered() verified by the running game to have a real video render target (slots > 0 and rt0 != 0)
// or known club/stage dynamic LED screen models.
struct ScreenCatalog {
  bool ready = false;
  size_t scanned = 0;
  size_t total = 0;
  std::vector<std::string> models;
  std::vector<uint32_t> rt0_hashes;
};
using ScreenCatalogPtr = std::shared_ptr<const ScreenCatalog>;
ScreenCatalogPtr ScreenModels();

// Incremented when a prop binds a ready Bink movie or changes screen brightness so a standing world runs briefly.
uint64_t ScreenMovieChanges();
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
// Removes any custom Bink loader hooks on plugin unload. False when a hook had to stay.
bool RemoveHooks();

}  // namespace gta6d::scene_props
