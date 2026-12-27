#pragma once

// The fall of an actor who dies in the film and whose fall was not recorded: the game has it fall once, and how it did is
// kept for as long as the film is open, so that every later pass over the film shows the same fall and the same place
// (core/body_track.h keeps it, plugin/body_player.h shows it). The script thread's.

#include <memory>
#include <string>

#include "core/body_file.h"
#include "core/walk_plan.h"
#include "plugin/natives.h"

namespace gta6d::kept_falls {

// Whose fall it is: the actor, as whom it is cast, and where and when the film has it die. At another place, or with another
// body, it is another fall.
struct Of {
  uint64_t film = 0;
  int item = 0;
  std::string kit;   // Item::kit
  int dies_at = 0;
  WalkPoint at{};
};
struct Fall {
  std::shared_ptr<const BodyFile> file;   // one track, from the death on
  double last = 0;                        // its last second: they lie still
};

// The game has just killed it.
void Begin(const Of& of, const natives::Entity& ped);
// With every tick it lies there dead by the game. True while its fall is still followed.
bool Follow(int item, const natives::Entity& ped);
// Null when none is kept.
const Fall* Find(const Of& of);
// Whether the one the game killed is to go for one that shows the fall kept: true once.
bool TakesOver(int item);

}  // namespace gta6d::kept_falls
