#pragma once

// The chosen light as the picture shows it: a lamp of flat plates with bright edges at the light's place, the line it shines
// along, a circle of dots for the inner beam angle, a whole one for the outer angle and four lines from the lamp to it. This
// says where every plate, line and dot of it is in the picture, cut where it goes behind the camera; the editor draws them
// (src/ui/light_lamp_ui.cpp).

#include <vector>

#include "core/cast.h"
#include "core/film.h"
#include "core/light_place.h"

namespace gta6d {

struct LampPlate {
  std::vector<float> uv;   // (u, v) pairs of the picture, 0 to 1 across and down and beyond; convex, clockwise
  float alpha = 1;         // of the plates' usual one
};
struct LampLine {
  std::vector<float> uv;
  bool closed = false;
  bool dots = false;       // the points are dots, not joined
  float alpha = 1;
  float metre = 0;         // how much of the picture's height a metre is there: a near line is a thicker one
};
struct LampPicture {
  std::vector<LampPlate> plates;
  std::vector<LampLine> lines;
};

inline constexpr float kLampMetres = 0.34f;    // the lamp's box
inline constexpr float kLampLeast = 0.03f;     // of the picture's height: a lamp far away is drawn larger than it is
inline constexpr float kBeamDrawn = 1.4f;      // metres in front of the lamp its circles are
// Nearer to the camera than this the lamp fades, and at the nearer one it is gone: one that is where the camera is would
// cover the picture.
inline constexpr float kLampFades = 0.9f, kLampGone = 0.4f;

LampPicture LampInPicture(const CameraView& view, float aspect, const Item& light, const LightAim& aim, double time);

}  // namespace gta6d
