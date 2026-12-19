#pragma once

// The film's own lights: the game draws a light at a place for one frame when a script asks
// (DRAW_LIGHT_WITH_RANGE), so a light of the film is asked for again in every
// tick for as long as it is on. Nothing is made in the game and nothing has to be taken away: a
// light that is no longer asked for is gone in the next frame. Places are in the director's space.

#include <cstdint>
#include <vector>

namespace gta6d::lights {

struct Light {
  int key = 0;                 // whose it is: the film's item, or a number of the command's
  float position[3] = {};      // metres
  uint8_t colour[3] = {255, 255, 255};
  float range = 10.0f;         // metres the light reaches
  float power = 300.0f;        // the game's own measure: 100 dim, 1000 floods
};

// Adds the lights' step to the script tick. Before script_tick::Install.
void Init();
void DrawOnce(int64_t frame);
// The film's lights, drawn from the next tick on in place of those before. From any thread.
void Show(std::vector<Light> lights);
std::vector<Light> Shown();
// Lights by hand (the `light` command), drawn besides the film's.
void Hold(std::vector<Light> lights);
std::vector<Light> Held();
// Ticks in which lights were drawn, and how many in the last.
uint64_t Drawn(size_t* last);

}  // namespace gta6d::lights
