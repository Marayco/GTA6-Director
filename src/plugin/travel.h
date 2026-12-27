#pragma once

// A trip to a place (World > Go to a place, `place go`; core/places.h): the director's camera goes there at
// once, and the world streams in around it (the flight sets the game's focus on the camera every tick). The
// ground under the place is asked of the game each tick (the highest surface, a roof counts) until the answer
// has stood still a moment, and then the person's character is put on it, or on the water where a river or the
// sea is over the ground, facing the camera, which looks at it from a little way back and up. The way Kerosene's
// teleport lands (src/teleport.cpp: hold near the spot until its collision is in, settle, water over the ground),
// with the camera doing the holding: the world streams around the free camera here. A ground that never comes
// (off the map) leaves the character where it was and takes the camera back.

#include <cstdint>
#include <string>
#include <vector>

#include "core/places.h"

namespace gta6d::travel {

// The places the plugin carries (data/places.txt, packed in with the editor), read once.
const std::vector<Place>& Places();

struct State {
  bool going = false;
  std::string to;           // the place under way, or the last one gone to
  uint64_t ended = 0;       // trips ended since the plugin came
  bool ok = false;          // the last one got there
  bool water = false;       // ... onto the water
  float ground = 0;         // the height of what it landed on
  int ms = 0;               // how long the ground took to come in
  std::string said;         // how the last one ended, as a sentence
};

// Sets off for `place` (any thread): false, with the reason as a sentence, when it cannot now.
bool Go(const Place& place, std::string* error);
State Get();
// The director's camera is off (any thread): a trip under way is over, or it would go on when the camera is next on and put
// the character there.
void Cancel();
// Each tick of the director's camera, on the script thread (director::Tick).
void Step();

}  // namespace gta6d::travel
