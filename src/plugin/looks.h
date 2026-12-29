#pragma once

// A ped's looks: the whole outfits its model has.
//
// A model such as cs_mandy has a list of looks in the game's outfit data; a ped of it normally gets
// one at random. The game's own routines put a ped into a chosen one. Which routines, and how to
// wait for a look's files, is Kerosene's finding (github.com/ACDevkit/Kerosene, src/looks.cpp,
// after the Protagonist Swap Mod and a pull request by dschmidt10); this is the director's own code
// that calls them. They are not natives: they are found by their place in build 1.0.2.1, each
// checked by its first bytes before the first call, and every call is guarded: a fault switches the
// looks off until the plugin is loaded again.
//
// Everything here is for the game's script thread (plugin/script_tick.h) unless it says otherwise.

#include <string>
#include <vector>

#include "core/health.h"
#include "core/look_worn.h"
#include "plugin/natives.h"

namespace gta6d::looks {

// Adds the looks' step to the script tick. Before script_tick::Install.
void Init();

// Whether this build's routines are where the director knows them. Any thread.
bool Ready(std::string* why);

// How many looks the ped's model has: 0 for a model with none of its own, -1 when it cannot be read.
int Count(const natives::Entity& ped, std::string* why);
// How many looks a model has, by its key (core/model_key.h). -1 when the game does not know it.
int CountOf(uint64_t model, std::string* why);

// Asks for look `index` (from 0) on the ped. With `donor` not 0 it is that model's look instead of
// the ped's own. Returns at once: the look goes on over the next frames, when its files are in.
// False, with the reason, when it cannot even be asked for.
bool Wear(const natives::Entity& ped, int index, uint64_t donor, std::string* error);

// Which of a model's looks, by its key (core/model_key.h), have their files in memory now (Kerosene's looks::loaded,
// src/looks.cpp): what the game brought in for its own people, and the director for the film's. False, with the reason,
// when they cannot be read.
bool ResidentOf(uint64_t model, std::vector<int>* out, std::string* why);

// Which of its own model's looks the ped wears (core/look_worn.h): from 0, or -1 with why in `seen`. Of any ped, also one
// the game made.
int Shown(const natives::Entity& ped, LookSeen* seen);

// How the last ask for a ped went. Any thread.
struct Worn {
  int index = -1;        // the look last asked for; -1 for none
  uint64_t donor = 0;
  bool busy = false;     // still being put on
  bool failed = false;
  std::string note;      // why it failed
  double seconds = 0;    // how long it took
};
Worn Of(const natives::Entity& ped);
// Forgets what is known of a ped (it is gone).
void Forget(const natives::Entity& ped);

// How it stands, for plugin/health.h: from any thread, and nothing is tried by it.
health::Part Health();

}  // namespace gta6d::looks
