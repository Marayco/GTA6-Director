#pragma once

// The wheels of a video's vehicles. The game's picture is a moment, without a shutter: at 24 frames a second a wheel of five
// spokes at 10 m/s turns by 70 degrees from picture to picture, where the next spoke stands as this one did, and it looks as if
// it stood still (measured 2026-12-30: the wheels turn in the game while the video is made, and the pictures show none of it).
// A film camera's open shutter smears them. So a shot of a video in which a vehicle near enough to be looked at goes that fast
// is made with one (ExportSettings::wheels), also where the person asked for none, each picture of as many of the game's frames as it asks
// for (core/blur_plan.h: four were a wheel with four times its spokes); every other shot is made as before.

#include <vector>

#include "core/away.h"
#include "core/drive_plan.h"

namespace gta6d {

// A wheel may turn by this much (degrees) from picture to picture and is still seen to turn the right way.
inline constexpr float kWheelTurnSeen = 25.0f;
inline constexpr float kWheelRadius = 0.34f;     // metres
// Nobody sees the wheels of a vehicle farther away than this (metres), with a lens of 50 degrees; a longer one sees farther.
inline constexpr float kWheelsSeen = 60.0f;
// Faster than this (metres a second) it was put somewhere else, as at a cut.
inline constexpr float kWheelsFastest = 110.0f;

// A picture of the video: its moment in the film and the next one's (frames), where the camera is, and whether the view is
// another shot's than that of the picture before.
struct WheelPicture {
  double frame = 0;
  double next = 0;
  float eye[3] = {0, 0, 0};
  float looks[3] = {0, 0, 0};   // the way the lens looks, of length 1; all 0: not known, and it may see all round
  float fov = 50.0f;
  bool cuts = false;
};
struct WheelsOf {
  const DriveTrack* track = nullptr;
  const std::vector<Away>* away = nullptr;   // when it is not in the scene
};

// How many metres of tread a vehicle's fastest wheels have turned by `frame` over what the road turned them: in its burnouts
// (WheelSlip), and as the wheels of its recording did. It stood on the spot with a rim in 24 sharp pictures a second.
double SlipAt(const DriveTrack& track, double frame);
// How far (degrees, never negative) a vehicle's wheels turn between two frames of the film.
float WheelTurn(const DriveTrack& track, double from, double to);
// For each picture whether it is made with the shutter open: all of a shot's, or none.
std::vector<char> OpenForWheels(const std::vector<WheelPicture>& pictures, const std::vector<WheelsOf>& vehicles);

}  // namespace gta6d
