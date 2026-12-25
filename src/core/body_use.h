#pragma once

// Which recorded body movement a take plays: a track of a movement file (core/body_file.h) from a moment on.

#include <string>

namespace gta6d {

struct BodyUse {
  std::string file;    // the file's name, 16 digits; empty: the take has none
  int track = 0;
  float from = 0;      // the track's second at which the take begins
  bool on = true;      // false: the take is walked again by the game, as one without

  bool has() const { return !file.empty(); }
  bool operator==(const BodyUse& other) const {
    return file == other.file && track == other.track && from == other.from && on == other.on;
  }
};

}  // namespace gta6d
