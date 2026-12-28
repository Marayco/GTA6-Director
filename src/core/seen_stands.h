#pragma once

// Where the film was, and where its people stood, in each of the game's last frames.
//
// The picture on the screen is one to three frames older than the film (core/seen_pose.h). A mark drawn with the camera
// of the picture but where a car or a walking person is now runs ahead of them: at 20 m/s and three frames of 60 a second
// by a metre. The marks take both from the frame in the picture.

#include <cstdint>
#include <memory>
#include <vector>

#include "core/seen_pose.h"

namespace gta6d {

struct Shot;

// An actor, a vehicle or a prop.
struct SeenStand {
  int item = 0;
  bool marked = false;     // its ring belongs at `place`; else at its mark in the film
  float place[3] = {};     // at the feet, where its ring is drawn
  float heading = 0;       // radians
  float body[3] = {};      // at the feet, where an actor's figure is
  float tilt[2] = {};      // degrees, a prop's (Item::tilt)
};

struct SeenFilm {
  double time = 0;         // the moment of the film its people and vehicles are at (Document::scene_time)
  std::vector<SeenStand> stands;
  const SeenStand* Find(int item) const;
};
// Adds the shot's vehicles and props where the film has them, a vehicle on its mark: they are put there in the same tick.
void AddThings(const Shot& shot, SeenFilm* film);

class SeenFilms {
 public:
  // What the picture of the game's frame `frame` shows, told once everybody is where that frame has them.
  void Push(uint64_t frame, SeenFilm film);
  // What the picture of the moment `frame` shows, between two frames for a generated one (core/shown_frame.h). A frame
  // nothing was told of (the film was busy) is taken between its neighbours too. False when nothing near it is kept.
  bool Seen(double frame, SeenFilm* out) const;
  void Clear() { kept_.Clear(); }

 private:
  static constexpr size_t kKept = 16;
  PoseHistory<std::shared_ptr<const SeenFilm>, kKept> kept_;
};

}  // namespace gta6d
