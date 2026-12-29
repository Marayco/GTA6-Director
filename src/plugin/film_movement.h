#pragma once

// The recorded movement of the film in hand (core/body_store.h): read when the film uses it, put beside the film when it is
// saved, and kept in Documents\GTA6 Director\Movement meanwhile, where a crash, a carried film and a queued scene find it.
// Every call from under the director's lock; reading and writing is done on a thread of its own.

#include <memory>
#include <string>
#include <vector>

#include "core/body_play.h"
#include "core/body_store.h"
#include "core/film.h"

namespace gta6d::film_movement {

// A new recording's: its name for the film.
std::string Keep(std::shared_ptr<const BodyFile> file);
// With every frame: what the open film uses is read, and what it no longer uses leaves the memory.
void Follow(const Document& doc);
void Saved(const std::string& path, const Film& film);
// Waits until that is done, and all else the store was given. From any thread but the ones that draw or run the game's scripts.
void Settle();
// What is to be said to the person since the last call.
std::vector<std::string> ToSay();

std::shared_ptr<const BodyFile> Get(const std::string& id);
BodyStore::State StateOf(const std::string& id, std::string* why = nullptr);
bool Loading();   // some of the open film's is still being read
uint64_t Came();   // another number once more of it was read (BodyStore::came)

// The tracks by their use, for as long as this lives.
class Tracks {
 public:
  const BodyTrack* Of(const BodyUse& use);
  BodyTrackFor For() {
    return [this](const BodyUse& use) { return Of(use); };
  }

 private:
  std::vector<std::pair<std::string, std::shared_ptr<const BodyFile>>> files_;
};

void Shutdown();   // what was given to be written is written

}  // namespace gta6d::film_movement
