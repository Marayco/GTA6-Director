#pragma once

// File > Export still, a small window of its own: what a still is made as. The game draws its picture at 10 bits a
// channel; a 16-bit PNG keeps every shade of it, where an 8-bit one rounds four together. Drawn
// larger (core/export_settings.h kSupersamples), the game makes its own picture finer. Nothing
// here knows the game or a file: plugin/director.cpp takes the still, ui/still_dialog.cpp shows
// these.

#include <cstdint>
#include <string>
#include <string_view>

#include "core/export_settings.h"
#include "core/json.h"
#include "core/layers.h"

namespace gta6d {

enum class StillFormat {
  Png,     // 8 bits a channel: opens anywhere
  Png16,   // 16 bits a channel: every shade the game drew, for grading
};
enum class StillPreset { Quick, Best };

struct StillSettings {
  StillFormat format = StillFormat::Png16;
  float supersample = 2.0f;     // the game draws at this many times the picture's size: 1, 1.5 or 2
  int height = 0;               // 0: the picture's own; a smaller one is made so in linear light
  bool hide_interface = true;   // the game's HUD off while it is taken, put back after
  // Finer than the game draws it (core/render_samples.h): the mean of `samples` of the game's frames, the camera
  // moved by less than a pixel between them; drawn as `parts` x `parts` narrower views joined into a picture
  // `parts` times as wide and high.
  int samples = 16;
  int parts = 2;
  // Through a real lens (core/real_lens.h): each view the mean of this many frames, taken from as many points of the
  // glass; 0 is the editor's own blur. They smooth the picture too, in `samples`' place, and leave the layers out: a layer
  // is cut out by one frame's depth, which a blurred edge has none of.
  int lens = 0;
  LayerChoice layers;           // files beside the picture (core/layers.h), written with any preset

  bool operator==(const StillSettings& other) const {
    return format == other.format && supersample == other.supersample && height == other.height &&
           hide_interface == other.hide_interface && samples == other.samples && parts == other.parts && lens == other.lens &&
           layers == other.layers;
  }
  bool operator!=(const StillSettings& other) const { return !(*this == other); }
};

// A preset sets the file and how large the game draws it; the size stays the person's.
void ApplyStillPreset(StillPreset preset, StillSettings* settings);
// The preset these settings are, or false when they are one's own.
bool StillPresetOf(const StillSettings& settings, StillPreset* out);
const char* StillFormatName(StillFormat format);   // "png", "png16": as commands and the file say

inline constexpr int kStillSampleChoices[] = {1, 8, 16, 32};
inline constexpr int kMostStillSamples = 64;
inline constexpr int kMostStillParts = 3;
// How far a part's view reaches into its neighbours', as a share of its own (where the two are blended).
inline constexpr float kStillPartOverlap = 0.12f;
// The game's frames a part is given to settle after the camera turned to it (its upscaler gathers a history
// again), and a sample after a nudge (the picture is about three presents behind the camera).
inline constexpr int kStillPartSettleFrames = 14;
inline constexpr int kStillSampleFrames = 3;

// A layer's edge is the mean of this many of the game's frames: of one alone it is a staircase. The picture is made of as
// many at least, so that the edges of the two are one.
inline constexpr int kLeastLayerSamples = 8;
int StillSamples(const StillSettings& settings);
// Whether the still is made of several of the game's frames.
inline bool Sampled(const StillSettings& s) { return StillSamples(s) > 1 || s.parts > 1; }
// The game's frames the street without its people is given: their light and shadows go out of it over about a second
// (within a level of what it stays at after 30 to 45). Their shape is gone from the depth with the next frame.
inline constexpr int kGoneFrames = 45;
inline constexpr int kShapeGoneFrames = 6;

// What will be made.
struct StillPlan {
  uint32_t width = 0;          // the file's size, 0 when the picture is not known
  uint32_t height = 0;
  uint32_t drawn_width = 0;    // the size the game draws it at
  uint32_t drawn_height = 0;
  float supersample = 1.0f;    // of those offered
  int samples = 1;             // frames of the game in each view
  int parts = 1;               // views across and down
  int bits = 8;                // a channel
  std::string layers;          // "depth and matte"; "" without any
  double estimate = 0;         // seconds it should take
  bool lens = false;           // the frames are taken through a real lens
};
// `rate`: frames a second the game draws at this moment, 0 when it is not known (core/export_settings.h SlowerRate).
StillPlan PlanStill(const StillSettings& settings, uint32_t picture_width, uint32_t picture_height, bool portrait = false, double rate = 0);

// "1920 x 1030 PNG, 16 bits a channel, drawn at 3840 x 2060, with depth and matte: about 4 s".
std::string StillSummary(const StillPlan& plan);
// Its estimate in words: "4 s", "6 min".
std::string StillTime(const StillPlan& plan);

// One option of `still export key=value ...`: preset=quick|best (sets the file and the supersample,
// so it comes first), format=png|png16, supersample=1|1.5|2, height=<pixels|picture>,
// interface=hide|show, samples=<1-64>, parts=1|2|3, lens=off|<32-256>, layers=none|all|<of depth,green,matte,clean,overlays>, depth-far=<metres>,
// who=all|<items, 3,7>. False with a reason when the key or the value is not one.
bool ApplyStillOption(std::string_view key, std::string_view value, StillSettings* settings, std::string* error);

// The settings as the editor keeps them in settings.json ("still"), and read back: what the value
// does not say, or says wrongly, stays as it was. Whom a layer cuts out is not kept: another film's items are others.
json::Value StillSettingsValue(const StillSettings& settings);
void ReadStillSettings(const json::Value& value, StillSettings* settings);

}  // namespace gta6d
