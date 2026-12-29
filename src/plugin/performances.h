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
const GamePerformance* OtherTurn(const GamePerformance& performance);
// Once a tick: a dictionary nothing asked for in a while is let go.
void Tidy();
// Before the first of a tick asks for anything: what the last script was lent went with it.
void TickBegins();

struct Play {
  double phase = 0;       // where in the clip, 0 to 1
  float rate = 1.0f;      // of the world's time; 0 holds that moment
  float blend_in = kClipBlendIn;
  float feet[3] = {};     // the mark, the director's space
  float feet_below = 1.0f;   // how far the ped's middle is above its feet (actors::Actor::feet_below)
  float heading = 0;      // radians, the director's
  // Played where the ped is, not from the mark: a ped fastened to a vehicle (core/car_perch.h), which an anchored
  // clip would pull off it. And over and over (a pose held for as long as the actor is there).
  bool where_it_is = false;
  bool loops = false;
  // Layered on the upper body only (secondary scripted anim task + upper-body bone mask), so a walking or seated
  // actor keeps moving / stays seated while performing the clip.
  bool upper_body = false;
  bool held = false;      // its body held fast where it is, as everyone who stands on a mark is: nothing pushes it off
  // Put where the clip has it at each moment, from the mark on (kClipPlaces). Not with `held`, which keeps it on the mark.
  bool goes = false;
  // Where its way has the body at this moment (its feet): there it is put, for the picture of this very tick. The game takes
  // how far that is from the mark for a step beside its way and lets it go by the clip's end: KeepOnTheWay takes it back.
  bool on_the_way = false;
  float now[3] = {};
  float now_heading = 0;
};
// Plays it on the ped from that moment, its start at the mark facing the heading (or where it is). On the script
// thread.
bool Start(const natives::Entity& ped, const GamePerformance& performance, const Play& play, std::string* why);
// Closes a hand round what it holds (core/hand_props.h GripFor): that moment of the clip (0..1) held, on that hand's fingers and prop
// bone alone, over whatever else the ped does. It has the layer a clip of the upper body plays on. On the script thread.
bool CloseHand(const natives::Entity& ped, const GamePerformance& grip, float phase, bool left, std::string* why);
// Puts someone in a clip that goes somewhere where the film has them now, if the game's step left them elsewhere: `now` their
// feet over the ground, `risen` how much higher the ground is there than where the clip was told. `last_y` is this function's
// own from tick to tick. On the script thread.
void KeepOnTheWay(const natives::Entity& ped, const float now[3], float heading, float risen, float* last_y);
// Ends whatever the ped plays at once, with whatever a clip put in its hands. On the script thread.
void Stop(const natives::Entity& ped);
// Ends only the ped's secondary (upper-body) task without disturbing walking or vehicle seating. On the script thread.
void StopUpperBody(const natives::Entity& ped);

}  // namespace gta6d::performances
