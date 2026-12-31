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
  std::string screen_movie;        // normalized Bink movie under movies/ (no .bk2), 0x<hex32>, or file:<name.bk2>; empty = none
  float screen_brightness = 1.0f;  // emissive shader brightness multiplier (0..100x)
};

// What the scene should have now. Once a tick; one asked for before and not now goes. `export_seconds`: where the film's
// scene is while an export is made, for the screens' videos to go by; below 0 they play by themselves.
void Keep(const std::vector<Want>& wants, double export_seconds);

// How a prop of the film stands.
struct Status {
  bool there = false;          // it is in the game
  bool making = false;         // the game was asked for it, or will be in a moment
  std::string why;             // why there is none
  bool has_screen = false;     // one a video can be shown on
  bool movie_playing = false;  // its video is loaded and on its screen
  std::string movie_why;       // why the video does not play, in words for the page; empty while it is loading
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
// Whether one is still to be made, or its video still loads (for a few seconds at most): an export waits for it.
bool AnyToCome();
// Asks the game once more for one it did not make, or for its video.
void AskAgain(int item);

// The prop the editor has in hand (0: none): it goes where the pointer is on the ground, and is no ground itself.
void SetInHand(int item);
bool InHand(const natives::Entity& object);
// The object of one of them, none while it is not there.
natives::Entity ObjectOf(int item);
// Which prop of the film an object of the game is; 0 for none.
int ItemOf(const natives::Entity& object);
// Script thread: one of them is broken. It is taken out of the game and made again; false for what is none of them.
bool MakeAnew(const natives::Entity& object);

// The objects the picker offers (data/props.txt, packed in the plugin's file), read once.
PropListPtr Offered();

// A model's box, as the game says it (GET_MODEL_DIMENSIONS). False while it is not known: it is asked for in the next
// tick, and a model the game knows no box of stays without.
bool BoxOf(uint64_t model, PropBox* box);

// How it stands, as JSON; with `places` (on the script thread only) where the game has each.
std::string State(bool places);

// All of them out of the game now; what cannot be taken out is written to `left`.
void RemoveAllNow(std::vector<LeftEntity>* left);
// The screens still brighter or darker than they are by themselves, after that: for the next plugin.
std::vector<LeftScreen> ScreensLeft();
// What a plugin before this one left so; and, on the script thread, an object of such a model as it was, before it goes.
void TakeOverScreens(const std::vector<LeftScreen>& left);
void ScreenAsItWas(const natives::Entity& object, uint64_t model);
// Removes any custom Bink loader hooks on plugin unload. False when a hook had to stay.
bool RemoveHooks();

}  // namespace gta6d::scene_props
