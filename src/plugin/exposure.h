#pragma once

// The game's own order to begin the exposure of its picture anew, of Xbox Series 1.0.2.1: what a cut of its camera gives it by
// itself. For a camera that rests, where a cut cannot be told, and for one that goes on through a world that stands, whose
// pictures go on too (core/cut_told.h).
//
//   game+0x7659800   how many frames on it still begins anew: 3 when it is told to, counted down to 0 by the frames
//
// Measured 2026-12-28 in a world that stood, the picture white after a jump into the sun (248 of 255): 3 written once, and 0.1 s
// later it was right (86) and stayed so. Nothing else of the picture was seen to jump. From the sun into a dark hall it takes
// longer: 54 in the first picture, 43 after half a second, 26 after two and 22.5 from five on. A cut that is told is no faster
// there: 63, 52 after half a second, 42 after one and 24 from three on.

namespace gta6d::exposure {

// Whether the game's code is what this was read from: looked at once, and said in the log when it is not.
bool Known();
// On the script thread. False when it is not known, or does not hold what it can hold; then nothing is written.
bool BeginAnew();

}  // namespace gta6d::exposure
