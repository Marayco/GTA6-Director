#pragma once

// The film's cast in the game: the peds this director made.
//
// A ped is asked for from any thread and made on the game's script thread over some frames
// (plugin/spawn.h). Once it is there it is shown, made the director's own (the game does not take
// it away), told to stand still and kept on its mark. Places are in the director's space
// (plugin/game.h), headings in radians.

#include <cstdint>
#include <string>
#include <vector>

#include "core/feet_height.h"
#include "core/left_behind.h"
#include "plugin/natives.h"

namespace gta6d::actors {

// How far a grown person's middle is above their feet, about: a body not measured.
inline constexpr float kMiddleOverFeet = kPersonMiddleOverFeet;

struct Actor {
  uint64_t id = 0;            // the director's own number for it, never used twice
  std::string model;          // the model's name, such as "cs_abel"
  natives::Entity ped;
  float mark[3] = {};         // where the director keeps it, at the feet
  float heading = 0;
  float position[3] = {};     // where the game has it now, at the feet
  // How far its middle, which is where the game says a ped is, is above its feet: its own body's (0.945 to 1.055 m on
  // the peds of two films, 2026-12-22), read as it is put on its mark.
  float feet_below = kMiddleOverFeet;
  bool visible = true;
  bool left_out = false;      // not visible, but only for a layer of a video or a still: in the scene it is as before
  bool ghost = false;         // out of the scene (SetGhost)
  bool there = false;         // the game still has it
  uint32_t puts = 0;          // how often it was put on its mark, which ends where a clip had it
  bool going = false;         // a new mark it is put on in the next step
};

// How the last ask went (State), or one ask (Outcome).
struct Making {
  bool can = false;           // the game's scripts run and this build can make peds
  bool busy = false;          // as many asks run as are taken at once: Make refuses another
  size_t asks = 0;            // asks under way
  uint64_t ask = 0;           // the ask this is the outcome of (Make's `asked`)
  uint64_t serial = 0;        // counts finished asks
  bool failed = false;
  std::string note;
  uint32_t late = 0;          // spawn ask number still held by the game after timeout (0: none)
  uint64_t actor = 0;         // the actor made
  std::string model;
};

// Adds the cast's step to the script tick. Before script_tick::Install.
void Init();
// Asks for a ped of this model with its feet at `place`. Returns at once: Outcome(`asked`) says how it went once it
// has ended. With `grounded` false the ped is put on the ground under the place. Several are made at once; false
// (and why) when as many are under way as the game is given at once. With `seen` false it comes as a ghost and not visible.
bool Make(const std::string& model, const float place[3], float heading, bool grounded, std::string* error,
          uint64_t* asked = nullptr, bool seen = true);
// How an ask ended, once it has (and only once: it is forgotten then). False while it is under way, and for an ask
// nobody read for 64 asks after.
bool Outcome(uint64_t ask, Making* out);
// Whether an ask is still under way.
bool Asking(uint64_t ask);
// The last ask that ended, and whether another is taken now.
Making State();
std::vector<Actor> List();
bool Find(uint64_t id, Actor* out);
// A new mark. False for an actor there is none of.
bool Move(uint64_t id, const float place[3], float heading);
// `left_out`: Actor::left_out, of one who is not to be seen.
bool SetVisible(uint64_t id, bool visible, bool left_out = false);
// Out of the scene without leaving it, on foot (a passer-by of a recording outside its take,
// core/recorded_scene.h): not drawn, met by nothing, held where it stands; and back, drawn as SetVisible
// has it. Its invincibility is left as it was.
bool SetGhost(uint64_t id, bool gone);
// On the script thread: what SetVisible and SetGhost asked for these is done at once and not in the next step, in the picture after
// this tick. One who comes into the scene by it is put on a mark they were given too.
void DoNow(const std::vector<uint64_t>& ids);
// On the script thread: synchronously drains all queued actor orders (show, ghost, move, remove) immediately so
// pending hide/ghost state is applied before leaving the director camera or exiting.
void ApplyOrdersNow();
// Takes it out of the game. Done on the next tick.
bool Remove(uint64_t id);
// Takes every ped out, on the script thread, waiting for it (the plugin is leaving). Those it could not take
// out (the game's scripts stood) are added to `left`, for the next plugin (core/left_behind.h).
void RemoveAllNow(std::vector<LeftEntity>* left);

// How many puts have taken a ped to another height (more than 3 cm up or down from where it stood). The game brings
// the drawn body there over the world's time: while the world stands the director lets it run a moment.
uint64_t HeightChanges();
// One more of those, for a ped the plugin moved some other way (fastened to an anchor at another height:
// director.cpp KeepClimbs).
void HeightChanged();

}  // namespace gta6d::actors
