#pragma once

// Has the lamps and the furniture of the insides a film is in as they were recorded, and gives them back (core/film_rooms.h). All of
// it on the game's script thread. Of Xbox Series 1.0.2.1, beside the tables plugin/place_state.h names:
//
//   game+0x75289A0   the kinds of lamps, game+0x752899C how many
//   0xB8D9D4CC1D4995AA (place, kind, on)   puts the lamps of one kind in a place on or off, and in every place inside that one:
//                    game+0x21BE6D0 sets bit 0 of their marks and nothing else, and how bright a thing shines is asked for by that
//                    bit each time it is drawn (game+0x4BD60). 0x7CCAEC052B6D8675 (place, on) is the same for all kinds. Both
//                    are read, and not tried in the running game yet.
//   0xEE3128C6E8B2F554 (inside, set, how, at once)   puts a set of furniture on, 0xF85AE000CC47E5D3 (inside, set, at once) takes it off,
//                    but not always: with four askers for the inside or more the game keeps some, without a word (game+0x3E94095)
//   0xDF6B189FEBC2F881 (hash), 0x3AB3C0C80248B363 (strength), 0x29CB6E04F1C0B50D ()   primary script timecycle modifier set/strength/clear
//   0xD8D86CF6ABAE9BD1 (target, preset), 0xC46319F18F5AA1F3 (target)   lamp preset apply and restore to time-of-day schedule
//
// The lamps are found by going through the tables once for a film, a part in each tick, some 1.5 s; after that one lamp a tick is
// looked at, whether the game has switched it itself. Should some be switched while the tables are gone through, that begins anew. Until kRoomsAsRecorded is on the tables are gone through once for a film all
// the same, and the log says what would be told.

#include <cstdint>
#include <functional>
#include <vector>

#include "core/film.h"
#include "core/left_behind.h"
#include "core/puffs.h"

namespace gta6d::film_rooms {

// From any thread: whether the film may switch them from now on. What it had switched goes back when it may not.
void Allow(bool on);
bool Allowed();
// The same for the map's groups alone: a mission's own version of a place.
void AllowGroups(bool on);
// How many of the map's groups films had shown so far: one more is one that begins to load.
uint64_t GroupsShown();
bool GroupsAllowed();

// Each tick a film is shown: which one, at which frame of its scene, and how its recordings had the insides (asked for only when the
// film is another than in the last tick).
struct Shown {
  uint64_t film = 0, revision = 0;
  int shot = 0;
  int frame = 0, fps = 60;
  bool operator==(const Shown& o) const { return film == o.film && revision == o.revision && shot == o.shot && fps == o.fps; }
};
void Keep(const Shown& shown, const std::function<std::vector<WorldPlace>()>& recorded);
// Drives transient destruction map-group swaps (e.g. exploding cell towers: fireballs, rising smoke plumes,
// and scrub-safe multi-bone fracture skeleton collapse). Call each tick before `film_puffs::Keep`.
void StepDestructions(double frame, int fps, bool runs, const std::vector<WorldBlast>& recorded_blasts, std::vector<Puff>* puffs);
// The film is not shown any more: all of it is as it was before.
void GiveBack(const char* why);

// For the next plugin what is not given back yet, and from the one before.
void Left(LeftGame* left);
void GiveBackLeft(const LeftGame& left);
// A step of every frame, for that, and for what the game did not give back at once as the film went.
void Step(float);

}  // namespace gta6d::film_rooms
