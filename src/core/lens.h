#pragma once

// The lens of the game's camera, in the Look page's terms.
//
// GTA VI's depth of field is a lens's: an aperture as an f-number and a focus distance in metres
// (measured in build 1.0.2.1). The film keeps a blur amount from 0 to 2 instead
// (core/look_track.h), the same number in every game the director runs in, so a film's keys mean a
// soft or a sharp picture and not one game's unit.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

#include "core/fly_camera.h"

namespace gta6d {

// An aperture so small that nothing is blurred at any focus distance: depth of field "off" for a
// camera that has had a lens (the game keeps the lens once a camera was given one).
inline constexpr float kSharpFNumber = 1000.0f;
// Below about f/1 the game's blur grows no further (f/0.5 and f/1 measured alike).
inline constexpr float kWidestFNumber = 0.7f;
// The blur amount that is f/1.4.
inline constexpr float kBlurOfFNumber = 1.4f;

// The f-number of a blur amount: 1 is f/1.4, 0.5 is f/2.8 (the Look page's own), 0.1 is f/14, and
// 0 is no blur at all. The blur circle of a lens goes with 1/N, so the amount is in proportion to
// what is seen.
inline float FNumberOfBlur(float blur) {
  if (!(blur > 0.02f)) return kSharpFNumber;
  return std::max(kWidestFNumber, kBlurOfFNumber / blur);
}

// The editor's own lens, done to the game's picture by its depth (plugin/overlay.cpp's grade pass).
//
// A still of parts looks at one shot through several narrower, turned cameras (core/render_samples.h). A
// real lens would blur more there: its focal length grows. What is wanted is the shot's own lens, cut
// out and enlarged, so every constant is the shot's and a part only says how it sees the shot.
struct LensView {
  FlyPose pose;
  float fov = 0;   // degrees from top to bottom
};
struct BokehLens {
  float most = 0;      // the largest disc's radius in pixels at 1080p; 0 is no lens
  float power = 0;     // 1 / the metres in focus, along the shot's axis
  float scale = 0;     // pixels of radius for each 1/m away from that
  float axis[3] = {1, 0, 0};   // metres along the shot's axis for each metre along the view's: at its middle, and
                               // for each half picture to the right and up
};

namespace lens_detail {
inline float Tall(float fov) { return std::tan(std::clamp(fov, 1.0f, 179.0f) * 0.00872664626f); }
}  // namespace lens_detail

inline BokehLens BokehOf(float most, float blur, float focus, const LensView& shot, const LensView& view, float aspect) {
  BokehLens lens;
  const float shot_tall = lens_detail::Tall(shot.fov), tall = lens_detail::Tall(view.fov);
  const float grown = shot_tall / tall;
  const float mm = 12.0f / shot_tall;
  lens.most = most * grown;
  lens.power = 1.0f / focus;
  // f/1.4 at a blur of 1, on a frame 24 mm high.
  lens.scale = grown * mm * mm * blur * (1080.0f / (2.0f * 24.0f * 1400.0f)) / (1.0f - std::min(0.95f, mm / (1000.0f * focus)));
  float from[16], to[16];
  WriteFlyMatrix(shot.pose, to);
  WriteFlyMatrix(view.pose, from);
  float along[3] = {};   // the shot's way ahead, on the view's own right, up and back
  for (int row = 0; row < 3; ++row)
    for (int i = 0; i < 3; ++i) along[row] -= from[row * 4 + i] * to[8 + i];
  lens.axis[0] = -along[2];
  lens.axis[1] = along[0] * tall * aspect;
  lens.axis[2] = along[1] * tall;
  return lens;
}

// Where a pixel looks around itself for the light spread over it: a spiral, turned by `turn` and moved out by `inside` of
// one look's share of the disc. One frame alone has the spiral as it is, each look the golden angle on from the last. The
// looks of the frames averaged into one picture are one finer spiral together: from frame to frame it turns by a share of
// the golden angle and of some whole circles, as many of those as keep the looks farthest from each other (kLookCircles, by
// trying them all). Turned by an even share of one circle, the frames of 17, 21 or 34 lay in line, and a small light's disc
// was a pinwheel.
struct LookPattern {
  float turn = 0, inside = 0.5f;
};
inline constexpr unsigned char kLookCircles[64] = {
    0,  1,  0,  2, 1,  5, 2,  2,  4,  1,  6,  11, 2,  1, 14, 1, 2,  8, 13, 4,  7,  18, 16, 12, 7,  8,  14, 25, 4,  13, 4,  11,
    21, 27, 18, 4, 28, 7, 29, 30, 23, 11, 35, 5,  15, 6, 30, 1, 33, 7, 10, 18, 12, 39, 6,  55, 33, 34, 44, 49, 42, 51, 11, 41};
inline LookPattern LookPatternOf(int sample, int samples) {
  if (samples < 2) return LookPattern();
  const int frame = ((sample % samples) + samples) % samples;
  const double circles = frame * (0.3819660113 + kLookCircles[std::min(samples, 64) - 1]) / samples;
  return {static_cast<float>((circles - std::floor(circles)) * 6.283185307), (static_cast<float>(frame) + 0.5f) / static_cast<float>(samples)};
}

// Whether so many looks in all are too few to show a disc of the radius `most` pixel by pixel: fewer than one for each six
// pixels of it or so, and a light of two or three pixels is found by some of its places and not by others.
inline bool TooFewLooks(int looks, float most) { return static_cast<float>(looks) * 2 < most * most; }

// The signed radius of the disc of a surface `power` (1 / its metres along the view's axis), seen at `x`, `y`
// (-1 to 1, up); in front of the focus it is below 0. The pass's own sum (disk() in its shader): a change here is
// a change there. Turning a view stretches its picture by the shot's metres to the power 1.5.
inline float DiscOf(const BokehLens& lens, float power, float x, float y) {
  const float ahead = std::max(0.1f, lens.axis[0] + lens.axis[1] * x + lens.axis[2] * y);
  return std::clamp((lens.power - power / ahead) * lens.scale, -lens.most, lens.most) * ahead * std::sqrt(ahead);
}

// The focus view (grade.ps.hlsl) tints from a disc of this radius on, and fully from four times that, about one pixel: at
// f/2.8 and 5 m the farthest there is comes to no more.
inline constexpr float kFocusTintFrom = 0.3f;

// From how many metres on that view tints nothing at the picture's middle. 0: it tints nothing at all. Below 0: some of what
// is behind the focus is tinted.
inline float SharpBeyond(const BokehLens& lens) {
  if (!(lens.scale > 0) || !(lens.most > kFocusTintFrom)) return 0;
  const float room = kFocusTintFrom / lens.scale;   // in 1/m, to either side of the focus
  return lens.power > room ? -1 : 1 / (lens.power + room);
}

// The game's own lens for a view of the shot: the shot's opening in millimetres, not its f-number, and the shot's
// plane of focus where the view's middle crosses it.
struct NativeLens { float f_number = kSharpFNumber, focus = 0; };
inline NativeLens NativeOf(float f_number, float focus, const LensView& shot, const LensView& view) {
  const BokehLens seen = BokehOf(1, 1, focus, shot, view, 1);
  NativeLens lens{f_number, focus / std::max(0.1f, seen.axis[0])};
  if (f_number < kSharpFNumber) lens.f_number = std::min(kSharpFNumber, f_number * seen.most);
  return lens;
}

// A critically damped pull in optical power. At the chosen duration a step is 95% settled.
// Repeated script ticks on one film sample must not speed up a pull or creep during a pause.
struct FocusPull {
  double time = -1, power = 0, velocity = 0;
  float Sample(double seconds, float metres, float duration) {
    if (seconds < time || seconds - time > 0.5) power = velocity = 0;
    const double dt = seconds - time;
    time = seconds;
    if (!(metres >= 0.1f && metres <= 500.0f)) {
      velocity = 0;
    } else if (!power || !(duration > 0)) {
      power = 1.0 / metres;
      velocity = 0;
    } else if (dt > 0) {
      const double omega = 4.744 / duration;
      const double target = 1.0 / metres;
      const double difference = power - target;
      const double rate = velocity + omega * difference;
      const double decay = std::exp(-omega * dt);
      power = target + (difference + rate * dt) * decay;
      velocity = (velocity - rate * omega * dt) * decay;
    }
    return power > 0 ? static_cast<float>(1.0 / power) : 0.0f;
  }
};

// An autofocus where the view cuts, or the film is put elsewhere while it plays. The distance read before that was another
// shot's, and no lens is pulled from there: the new one is in focus from its first picture on. The moment after its first is
// taken anew too, as whoever the scene puts elsewhere with the cut may be read once more where they were.
struct FocusAtCuts {
  static constexpr int kMoments = 2;
  uint64_t cuts = 0;
  double time = -1;
  int left = 0;   // moments
  // In each tick. `now`: how many of the views the camera was given so far were cut to, the one the distance is read in among
  // them (fly::State::cuts). `seconds`: the film's time. `read`: there was a distance to read. Whether the pull begins anew
  // with it. With none at the cut itself it begins with the first that comes.
  bool Anew(uint64_t now, double seconds, bool read) {
    const bool goes_on = std::exchange(time, seconds) != seconds, cut = std::exchange(cuts, now) != now;
    if (cut) left = kMoments;
    else if (goes_on && left > 0) --left;
    return cut || (left > 0 && read);
  }
};

}  // namespace gta6d
