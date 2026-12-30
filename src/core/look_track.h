#pragma once

// Keyframeable Look (DoF focus/blur, exposure shift, fade, and the picture's brightness, sharpness,
// vignette and grain where the look is the editor's own pass), the time of day (core/day_time.h) and
// Speed-Ramp (time-remap) curves on a shot's timeline. Pure core math: nothing here touches the game or the UI.

#include <cstdint>
#include <string_view>
#include <vector>

#include "core/key_bend.h"
#include "core/key_ease.h"

namespace gta6d {

enum class LookChannel : uint8_t {
  DofFocus,  // metres (0.1..500)
  DofBlur,   // blur amount (0..2)
  Exposure,  // EV compensation shift (-6..6)
  Fade,      // black fade amount (0..1)
  Brightness,  // the middle tones (-1..1)
  Sharpness,   // 0 soft, 1 as it is, 3 sharpest
  Vignette,    // how dark the corners are (0..2)
  Grain,       // how strong the grain is (0..12)
  Contrast, Saturation, Temperature, Halation, Chromatic, Fisheye,
  ShadowTint,     // the darks' colour (-100 teal..100 amber)
  HighlightTint,  // the lights' colour (-100 blue..100 cream)
  Matte,          // blacks lifted and whites softened, as on faded film (0..100)
  Flare,          // the lens's ghosts and rays from bright lights (0..100)
  Streak,         // the line an anamorphic lens draws through them (0..100)
  Lut,            // how much of the film's LUT shows (0..100, core/cube_lut.h)
  Hour,           // the time of day (0..24), always forward from key to key (core/day_time.h)
  MotionBlur,     // real-time camera + temporal shutter motion blur (0..100)
};
inline constexpr int kLookChannelCount = 22;

struct LookKey {
  int frame = 0;
  float value = 0.0f;
  KeyEase ease = KeyEase::Smooth;
  KeyBend bend;
};

struct SpeedKey {
  int frame = 0;
  float speed = 1.0f;  // multiplier on top of Document::speed() (0.05..4.0)
  KeyEase ease = KeyEase::Smooth;
  KeyBend bend;
};

inline constexpr float kMinRampSpeed = 0.05f;
inline constexpr float kMaxRampSpeed = 4.0f;
inline constexpr int kMaxRampedExportFrames = 100000;

const char* LookChannelName(LookChannel channel);
bool LookChannelFromName(std::string_view name, LookChannel* out);
float ClampLookValue(LookChannel channel, float value);
float ClampRampSpeed(float speed);

// Upserts a key at `frame` (sorted ascending, unique frames) or removes the key at `frame`. A key there keeps its handles,
// and its ease too when none is given.
void SetLookKey(std::vector<LookKey>* keys, int frame, float value);
void SetLookKey(std::vector<LookKey>* keys, int frame, float value, KeyEase ease);
bool RemoveLookKey(std::vector<LookKey>* keys, int frame);
void SetSpeedKey(std::vector<SpeedKey>* keys, int frame, float speed, KeyEase ease = KeyEase::Smooth);
bool RemoveSpeedKey(std::vector<SpeedKey>* keys, int frame);

// Evaluates a scalar keyframe curve at `frame`. Uses monotone cubic Hermite (no overshoot) for
// Smooth, smoothstep/cubic shaping for Ease/EaseIn/EaseOut, linear for Linear, and step for Hold.
// Returns false when `keys` is empty.
bool SampleLookCurve(const std::vector<LookKey>& keys, double frame, float* out);
bool SampleFocusCurve(const std::vector<LookKey>& keys, double frame, bool optical, float* out);
// Evaluates the timeline speed multiplier at `frame` (1.0 when `keys` is empty).
float SampleSpeedRamp(const std::vector<SpeedKey>& keys, double frame);

// The handles of the key at `index` as the curve runs now: its own, and on a side without one what its ease and its
// neighbours make of it. No reach on a side the curve does not run to: before the first key, after the last, out of a key
// that holds and into the one after it. `optical`: the keys are focus distances pulled as SampleFocusCurve pulls them.
KeyBend LookHandles(const std::vector<LookKey>& keys, size_t index, bool optical = false);
KeyBend SpeedHandles(const std::vector<SpeedKey>& keys, size_t index);
// A key put on the curve where it runs at `frame`. In a stretch with handles the curve stays as it is on both sides of it.
// False between no two keys, and where there is a key.
bool InsertLookKey(std::vector<LookKey>* keys, int frame, bool optical = false);
bool InsertSpeedKey(std::vector<SpeedKey>* keys, int frame);
// Whether `frame` lies between two keys whose stretch has handles.
bool BentAt(const std::vector<LookKey>& keys, int frame);
bool BentAt(const std::vector<SpeedKey>& keys, int frame);

// Integrates film-frame timestamps for every output video frame of an export that uses a speed
// ramp (`keys` non-empty). Returns an empty vector when inputs are degenerate (`last <= first`).
std::vector<double> BuildRampedFrames(int first, int last, int film_fps, int out_fps, double base_speed,
                                      const std::vector<SpeedKey>& keys);

}  // namespace gta6d
