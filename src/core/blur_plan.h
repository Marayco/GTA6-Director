#pragma once

// How many of the game's frames each of a video's pictures is made of, for the blur of its open shutter (core/open_shutter.h).
//
// The game draws moments. Added up they are a smear only where nothing goes far between two of them: a car that crosses 90 pixels
// while the shutter is open is four cars side by side in a picture of four frames, and a wheel has four times its spokes. As many as
// that car asks for in every picture, and a talk by a window takes as long to make as a chase. So each picture has its own number,
// from what the film itself knows: how the camera flies, where its vehicles and people go, and how far wheels turn.
//
// Lengths on the picture are in pixels of one 1080 lines high, whatever the video's size: they are seen under the same angle.

#include <cstdint>
#include <functional>
#include <vector>

#include "core/fly_camera.h"

namespace gta6d {

// Temporal sampling accuracy for motion blur (Export) and tap budget for real-time preview (Look).
enum class MotionBlurQuality : uint8_t {
  Low = 0,
  Medium = 1,
  High = 2,
  Maximum = 3,
};

struct MotionBlurSpec {
  int min_samples;   // minimum temporal samples on moving frames
  int max_samples;   // maximum temporal samples cap
  float apart;       // max pixels between adjacent sub-frames (at 1080p)
  int preview_taps;  // real-time viewport shader tap cap
  int usual_est;     // average samples estimate (calm shot)
  int driving_est;   // average samples estimate (driving / fast wheels shot)
};

inline constexpr MotionBlurSpec MotionBlurSpecOf(MotionBlurQuality quality) {
  switch (quality) {
    case MotionBlurQuality::Low:     return {2,  8, 12.0f,  6, 3,  6};
    case MotionBlurQuality::Medium:  return {2, 16,  8.0f, 12, 4,  8};
    case MotionBlurQuality::High:    return {2, 32,  6.0f, 20, 4,  9};
    case MotionBlurQuality::Maximum: return {4, 32,  3.0f, 32, 8, 16};
  }
  return {2, 32, 6.0f, 20, 4, 9};
}

inline const char* MotionBlurQualityName(MotionBlurQuality quality) {
  switch (quality) {
    case MotionBlurQuality::Low:     return "low";
    case MotionBlurQuality::Medium:  return "medium";
    case MotionBlurQuality::High:    return "high";
    case MotionBlurQuality::Maximum: return "maximum";
  }
  return "high";
}

inline constexpr int kMostFittedSamples = 32;
// Two of a picture's frames are no farther apart than this, while the whole way is short enough for it (kFittedEvenly).
inline constexpr float kFittedApart = 6.0f;
// On a longer way they may be farther: each frame is a fainter part of the picture then, and so is the step from one to the next.
inline constexpr float kFittedEvenly = 64.0f;
// The least where the city's own people and traffic are about, of which the film knows nothing.
inline constexpr int kLeastAmongOthers = 4;

// What is not in the film is taken to be this far from the camera (metres): as near as the nearest thing of the film that is seen, but
// within these, and the farther one where there is none.
inline constexpr float kSurroundsNearest = 5.0f, kSurroundsUsual = 15.0f;
// Hands and feet of somebody who stands (metres a second), and with their own speed on top where they go.
inline constexpr float kLimbs = 0.5f;
// Whatever goes faster than this (metres a second) was put somewhere else, as where a scene of the game cuts.
inline constexpr float kPutElsewhere = 110.0f;

struct BlurView {
  FlyPose pose;
  float fov = 50.0f;
};
// A picture: when its shutter opens and closes (frames of the film), the camera's view at both, and how far the world goes meanwhile.
struct BlurPicture {
  double opens = 0, closes = 0;
  BlurView from, to;
  double world = 0;    // seconds; 0 in a freeze of the shot
  bool cuts = false;   // it is another shot's than the picture before
};
// A vehicle or somebody of the film.
struct BlurThing {
  std::function<void(double frame, float place[3], float* heading)> at;
  std::function<bool(double frame)> there;       // whether it is in the scene; empty: always
  std::function<double(double frame)> rolled;    // a vehicle's: the metres its wheels have rolled; empty: it has none
  float half = 0;                                // half its length, metres
  bool limbs = false;                            // somebody, with hands and feet that go farther than they do
};

// How far (pixels at 1080 lines) whatever goes farthest on the picture goes while its shutter is open. `aspect`: width over height.
// `jump`, if given: the frame of the film at which a thing that is seen is put somewhere else meanwhile, not a number for none.
float PixelsMoved(const BlurPicture& picture, const std::vector<BlurThing>& things, int fps, double aspect, double* jump = nullptr);

// The game's frames a picture is made of in which something goes that far: 1 where nothing goes a pixel.
int SamplesFor(float pixels, MotionBlurQuality quality = MotionBlurQuality::High);

// The number for each of a video's pictures, worked out as it is asked for: a long film of a whole street takes too long at once.
// Within a shot it at most halves from one picture to the next, so that no blur comes or goes in one step.
class FittedSamples {
 public:
  using PictureAt = std::function<BlurPicture(int index)>;
  FittedSamples(int pictures, int fps, double aspect, std::vector<BlurThing> things, PictureAt picture_at, int least_running = 1,
                MotionBlurQuality quality = MotionBlurQuality::High);
  int Of(int index);
  // Where in the film something seen in the picture is put somewhere else while its shutter is open; not a number for nowhere.
  double Jump(int index) { return At(index).jump; }

 private:
  struct Known {
    int samples = 0;
    double jump = 0;
    bool cuts = false;
  };
  const Known& At(int index);

  std::vector<Known> known_;
  std::vector<BlurThing> things_;
  PictureAt picture_at_;
  int fps_;
  double aspect_;
  int least_running_;
  MotionBlurQuality quality_;
};

}  // namespace gta6d
