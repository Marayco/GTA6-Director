#pragma once

// Exports made finer than the game draws its picture (the game draws 848 x 528 under Vodka and DLSS makes 1680 x
// 1050 of it).
//
// Three ways, all of the game's own frames:
// - samples: a frame of a still or a video is the mean of several of the game's frames, the camera turned by less
//   than a pixel between them (a run of offsets that covers the pixel evenly), so that edges, hair and the
//   flicker of the upscaler are smoothed as a film camera's sensor would have them;
// - a shutter: in a video those frames are spread over part of the frame's time (half of it is a film camera's
//   180 degrees), the world and the camera moving through it, which is motion blur;
// - parts: a still is drawn as 2 x 2 or 3 x 3 views each narrower than the picture, the camera turned to each from
//   the same place, and joined into one picture two or three times as large: the game's own detail at that size.
//   A turn about the camera's own place moves nothing in the picture against anything else, so each part is the
//   same picture as the whole, finer. What the game does to its whole picture (its exposure, its vignette, its
//   bloom) is put back on each part from a picture of the whole taken with them, cell by cell.
//
// The mean is taken in linear light. The grade of the Look page is done here to the finished picture (the game's
// pass would grade each part apart, and a grain averaged over the samples would be lost). Nothing here touches the
// game: plugin/director.cpp takes the frames.

#include <algorithm>
#include <cstdint>
#include <vector>

#include "core/fly_camera.h"
#include "core/grade.h"

namespace gta6d {

// --- the samples ---

inline constexpr int kMostSamples = 64;
inline constexpr int kMostParts = 3;

// The `index`th of a run of offsets within a pixel, each -0.5 to 0.5 across and down (Halton's bases 2 and 3,
// moved so that the run's mean is the pixel's middle). The first is the middle itself.
void SampleOffset(int index, float* across, float* down);
// The same in a run of `samples`, its mean the pixel's very middle however short it is: where one picture is made of more than the next
// (core/blur_plan.h), the picture would tremble by the difference.
void SampleOffset(int index, int samples, float* across, float* down);

// The pose turned within its own view so that it looks at what was at `across`, `up` in its picture: tangents of
// the angles from its middle (right and up positive), as a picture's place over its distance. Its place stays.
FlyPose TurnedInView(const FlyPose& pose, double across, double up);

// The pose turned by `across`, `down` pixels of a picture `height` pixels high whose field of view is `fov`
// degrees from top to bottom: what is in the picture moves the other way by as much.
FlyPose NudgedByPixels(const FlyPose& pose, float fov, uint32_t height, float across, float down);

// Where the `index`th of `samples` falls in a video frame's time, as a share of the time from one frame of the
// video to the next, from the frame's own moment: spread evenly over the open shutter (`shutter` 0 to 1 of the
// frame's time), its middle on the frame. 0 for a shutter of 0.
double ShutterOffset(int index, int samples, float shutter);

// The same for the video's first frame. The film begins with it, and nothing before that can be shown: with the shutter's
// middle on it, half its samples were that one moment, a sharp picture over a blur half as long. So it opens on the frame,
// for as long as any other's, but no longer than to where the next frame's opens (which matters from two thirds of the
// frame's time on: 240 degrees). `next`: how many times as long that frame is in the film, where a ramp makes it another
// length; one much longer opens so early that half of this one's shutter is all there is.
double FirstShutterOffset(int index, int samples, float shutter, double next = 1.0);

// The light of a 16-bit picture (display-coded, as the game's frame is read) and back.
float Linear16(uint16_t coded);
uint16_t Coded16(double linear);

// Precomputed 65,536-entry sRGB <-> linear tables (thread-safe lazy init) and fast interpolated 16-bit encoding
// matching Coded16 within <=1 LSB without per-pixel std::pow.
const float* Linear16Table();
const uint16_t* Coded16Table();

inline uint16_t LinearToSrgb16(float linear, const uint16_t* table) {
  const float scaled = linear * 65535.0f;
  const float at = scaled > 0.0f ? (scaled < 65535.0f ? scaled : 65535.0f) : 0.0f;
  const uint32_t lo = static_cast<uint32_t>(at);
  const uint32_t hi = lo < 65535u ? lo + 1u : 65535u;
  const float f = at - static_cast<float>(lo);
  const float lo_v = static_cast<float>(table[lo]);
  const float hi_v = static_cast<float>(table[hi]);
  return static_cast<uint16_t>(lo_v + (hi_v - lo_v) * f + 0.5f);
}

inline uint16_t LinearToSrgb16(float linear) { return LinearToSrgb16(linear, Coded16Table()); }

// --- frames the game drew without its bounced light ---
//
// Now and then the game draws a frame whose bounced light is gone (seen 2026-12-17 in build 1.0.2.1, with the world
// standing and running alike, about one frame in 20 to 60): lamps, headlights and the sky as before, everything they
// light a third as bright; the frames after it take the light back over about ten frames (-4%, -2.6%, -1.7%, ...).
// A sample of such a frame made the averaged stills and videos 3 to 6% darker. A frame is taken only when the frame
// after it is not brighter than it by more than kSteadyRise: the dark frame and the frames that recover are passed.
inline constexpr double kSteadyRise = 0.0015;
inline constexpr int kSteadyTries = 12;   // frames looked at before the last one is taken anyway

// The mean of a 16-bit picture's values (display-coded), from every 97th pixel: a frame's level, to compare frames.
double FrameLevel(const uint16_t* rgb, size_t values);

// Whether a frame of `level` may be taken, the next frame being of `next`.
inline bool SteadyLight(double level, double next) { return !(next > level * (1.0 + kSteadyRise)); }

// Which of a run of frames' levels would be taken by reading on from the first: the first that SteadyLight passes,
// or the last looked at after kSteadyTries.
size_t SteadyFrameOf(const double* levels, size_t count);

// --- lights under an open shutter ---
//
// The game's picture ends at white however strong a light is, and is read after that. A lamp that goes 16 times its width while the
// shutter is open is in each place for a sixteenth of the time: white by sixteen is a dark grey, and on film it is a bright line, for the
// lamp was many times as bright as white. How bright, the picture does not say. So what is near white is taken to be brighter, up to
// kStreakPeak at white itself, the frames are added up, and the mean is brought back the same way: where nothing moves the picture is
// what it was, to the last shade.
inline constexpr float kStreakFrom = 0.5f;   // of white, in light: below it nothing is changed (74 % of the way up as it is shown)
inline constexpr float kStreakPeak = 4.0f;   // two stops over white: a lamp's glow is more, a white wall in the sun is that
// The light taken for one of `light` (0 to 1), and back.
float StreakLight(float light);
float StreakShown(float light);

// The mean of pictures of one size, in linear light.
class LinearMean {
 public:
  // False when the picture is not the size of those before it. `streaks`: as above, for all of a picture's frames or none.
  bool Add(const uint16_t* rgb, uint32_t width, uint32_t height, bool streaks = false);
  // The same, a bright place counting for more, as the editor's blur has it at a film's `highlights` (its shader's shine).
  // The game's picture ends at white however strong a light is: a plain mean spreads such a light too thin to see.
  bool AddShining(const uint16_t* rgb, uint32_t width, uint32_t height, float highlights);
  int count() const { return count_; }
  uint32_t width() const { return width_; }
  uint32_t height() const { return height_; }
  // The mean, display-coded again, 16 bits a channel, `width` pixels to a row. False with nothing added.
  bool Mean(std::vector<uint16_t>* out) const;
  void Clear();

 private:
  std::vector<float> sum_;
  std::vector<float> weight_;   // of each pixel; empty while every frame counts the same
  uint32_t width_ = 0, height_ = 0;
  int count_ = 0;
  bool streaks_ = false;
};

// --- the parts of a large still ---

struct StillPart {
  FlyPose pose;          // the camera for it: the still's own place, turned toward the part
  float fov = 0;         // its field of view, degrees from top to bottom
  int column = 0;        // which part of the whole
  int row = 0;
};

// The parts of a still `parts` x `parts` times the size of a picture of shape `aspect` (width over height) seen
// from `pose` with a field of view of `fov` degrees: row by row from the top left. Each part's view covers its
// share of the whole and `overlap` of a share more on every side (where the parts are blended together).
std::vector<StillPart> PlanStillParts(const FlyPose& pose, float fov, float aspect, int parts, float overlap);

// Pictures of one size, 16 bits a channel, display-coded, `width` pixels to a row.
struct Picture16 {
  uint32_t width = 0, height = 0;
  std::vector<uint16_t> rgb;
};

// The large still out of its parts (pictures in PlanStillParts' order, each taken with its part's pose and field
// of view) and `whole` (the picture of the whole view, taken with `pose` and `fov`): `parts` times as wide and as
// high as a part's picture. Each part's light is matched to the whole's, cell by cell, before it is blended with
// its neighbours where they overlap. False when the pictures do not fit the plan.
bool JoinStillParts(const FlyPose& pose, float fov, int parts, float overlap, const std::vector<StillPart>& plan,
                    const std::vector<Picture16>& pictures, const Picture16& whole, Picture16* out);

// One channel, rows top to bottom, no picture's curve: how much of a matte is there (0 to 1), or metres.
struct Plane {
  uint32_t width = 0, height = 0;
  std::vector<float> value;
};
// Its value at a place in pixels (continuous: a pixel's middle is at +0.5), bilinear, the edges held.
float PlaneAt(const Plane& plane, double x, double y);
// The planes of a still's parts joined as JoinStillParts joins its pictures. `depth`: metres along each part's own axis,
// made metres along the whole's and taken from one part at each place, never mixed.
bool JoinStillPlanes(const FlyPose& pose, float fov, int parts, float overlap, const std::vector<StillPart>& plan,
                     const std::vector<Plane>& planes, bool depth, Plane* out);

// --- the grade, done to a finished picture ---

// The Look page's grade done to `picture` as the editor's pass does it to the game's frames (core/grade.h
// GradedPixel, the halation, the colour fringes, the phone's focus and exposure, and the grain, the same specks as the
// pass's, `frame` choosing them while the grain moves). A still joined of `parts` x `parts` views has as many pixels to
// each of the game's: the focus blurs as far over it as over the game's picture.
void GradePicture(const Grade& grade, unsigned frame, Picture16* picture, bool portrait = false, int parts = 1);

}  // namespace gta6d
