#pragma once

// The game's own clips played on the film's actors (core/game_performances.h): the list packed into the plugin
// (data/performances.txt), their dictionaries asked for and let go, and a clip played at a moment of it, at a place,
// by the game's clip player (plugin/clip_player.h). The director decides which and when (KeepPerformances).

#include <string>
#include <vector>

#include "core/game_performances.h"
#include "plugin/natives.h"

namespace gta6d::performances {

// Reads the list. Before the script tick goes in.
void Init();
const std::vector<GamePerformance>& All();
// The performance of a clip's label; null for one the list does not have.
const GamePerformance* Find(const std::string& path);

// On the script thread. Whether its dictionary is in memory, asking the game for it when it is not: the film's
// performances are asked for ahead of their clips, so that none waits when its clip comes.
bool Ready(const GamePerformance& performance);
// Once a tick: a dictionary nothing asked for in a while is let go.
void Tidy();

struct Play {
  double phase = 0;       // where in the clip, 0 to 1
  float rate = 1.0f;      // of the world's time; 0 holds that moment
  float blend_in = 8.0f;  // how slowly it blends in from what the ped did: 0 at once, 8 over some tenths of a second
  float feet[3] = {};     // the mark, the director's space
  float heading = 0;      // radians, the director's
  // Played where the ped is, not from the mark: a ped fastened to a vehicle (core/car_perch.h), which an anchored
  // clip would pull off it. And over and over (a pose held for as long as the actor is there).
  bool where_it_is = false;
  bool loops = false;
};
// Plays it on the ped from that moment, its start at the mark facing the heading (or where it is). On the script
// thread.
bool Start(const natives::Entity& ped, const GamePerformance& performance, const Play& play, std::string* why);
// Ends whatever the ped plays at once, with whatever a clip put in its hands. On the script thread.
void Stop(const natives::Entity& ped);

}  // namespace gta6d::performances
