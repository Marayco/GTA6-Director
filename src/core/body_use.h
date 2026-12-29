#pragma once

// Which recorded body movement a take plays: a track of a movement file (core/body_file.h) from a moment on.

#include <string>

namespace gta6d {

struct BodyUse {
  std::string file;    // the file's name, 16 digits; empty: the take has none
  int track = 0;
  float from = 0;      // the track's second at which the take begins
  bool on = true;      // false: the take is walked again by the game, as one without
  // The track's second at which the body was where the take begins, of a take that is only the place somebody who fell lies
  // at (core/trim.cpp); below 0: `from`.
  float meets = -1;
  // ... and at which they died, when that was before the take begins; below 0: it does not say.
  float died = -1;
  // Of a take that goes on where somebody stood while nobody saw them (core/stood_on.h): the track's second of the first look at
  // them, up to which that first pose is theirs, and the one of the last look, from which on the last pose is (core/body_play.h).
  // Below 0: the take has no such part. Where they were followed without their movement the game moves them, as ever.
  float held_until = -1;
  float held_from = -1;

  bool has() const { return !file.empty(); }
  bool operator==(const BodyUse& other) const {
    return file == other.file && track == other.track && from == other.from && on == other.on && meets == other.meets &&
           died == other.died && held_until == other.held_until && held_from == other.held_from;
  }
};

}  // namespace gta6d
