#pragma once

// What of the film's scene holds still while pictures are taken of it.
//
// The game goes on loading under a video and a still, and the director goes on asking it: ground that is found moves a car that
// drives on it, and a car that was refused comes at the second ask. In the middle of the pictures that is a jump from one to the
// next, a still with the car at two heights, or a matte that is not of the car in the video.

namespace gta6d {

struct PicturesNow {
  bool video = false;   // a video is being made: its waits, the pass for its sound, its pictures
  bool still = false;   // a still is being taken: its waits, its views
  bool readies = false; // ... and nothing of it has been played yet: it waits for its place, before the pass for its sound
  bool begun = false;   // one of them has come to its first picture: until it and its layers are done, also between a video's two passes
};

// Pictures are being taken: nothing in them changes its place. Not before the first one, for nobody sees the scene then: the pass for
// a video's sound goes along the whole drive, and a still taken soon after the camera came waits for the place.
inline bool PicturesAreTaken(const PicturesNow& now) { return now.begun; }
// No car is asked for anew. From the pass for a video's sound on: one that came after it would drive through it unheard, and the waits
// would begin again. Before that one the game did not make at the first ask still comes: a video of a place that had just been opened
// waited three minutes for it, and was then made without the truck it is about.
inline bool CarsStay(const PicturesNow& now) { return (now.video && !now.readies) || now.still || PicturesAreTaken(now); }

}  // namespace gta6d
