#pragma once

// The game's studio lights (core/studio_light.h) through its own natives: the ones its photo mode lights a scene with. The
// film's lights that are a spot or a softbox are put on them every tick, and everything is taken away again when no light
// wants them, the film changes, the camera goes off or the plugin leaves. Without them, or when the game does not switch them
// on, those lights shine every way as the film's others do.

#include <string>
#include <vector>

#include "core/studio_light.h"

namespace gta6d::studio_lights {

struct State {
  bool offered = false;    // the game has them, as far as is known: false once it turned out not to
  bool on = false;
  bool coming = false;     // asked for, or about to be: they are there some frames later
  std::string why;         // why the film's do not shine as studio lights; empty while nothing is wrong
  int held = 0;            // how many the game keeps for the film now
};

// On the script thread, each tick of the director's camera, the places and directions in the director's space. The keys of
// those that shine as studio lights; the caller shows the others otherwise.
std::vector<int> Show(const std::vector<StudioLight>& lights, double seconds);
// On the thread that draws, each picture: ends the pause the game puts itself in as the lights come on.
void OnFrame();
// On the script thread: all of it away. Nothing when there is nothing.
void Release();
// What a plugin that leaves while the game's scripts stand could not take away (core/left_behind.h): whether it had
// switched them on, and its lights. The next one takes them away on the script thread.
bool Left(std::vector<int>* lights);
void TakeAway(const std::vector<int>& lights);
// From any thread.
State Get();

// For trying them out (the `light studio` command): off they are never asked for; how the game counts a spot's angle; which
// way a softbox's width runs.
void Allow(bool allowed);
void HalfCone(bool half);
void WidthUp(bool up);
std::string Describe();

}  // namespace gta6d::studio_lights
