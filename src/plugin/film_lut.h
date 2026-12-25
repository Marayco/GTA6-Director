#pragma once

// The open film's LUT (core/film.h FilmLook::lut), read from its file on a thread of its own: a large one takes a tenth of
// a second, which the game's frames do not have.

#include <string>

#include "core/cube_lut.h"

namespace gta6d::film_lut {

struct State {
  std::string name;      // the film's; empty for none
  bool reading = false;
  std::string problem;   // why it does not show
  std::string title;     // what the file calls itself
  int size = 0;          // points a side, once it is read
};

// The LUT the film has now, as often as one likes: it is read when it is another. One that could not be read is looked for
// again every few seconds.
void Want(const std::string& film_path, const std::string& name);
// It, once it is read; null for none.
CubeLutPtr Now();
State Get();
// Until it is read or cannot be, for a video.
void WaitFor(double seconds);
// The plugin leaves: the thread ends and none begins after it.
void Shutdown();

}  // namespace gta6d::film_lut
