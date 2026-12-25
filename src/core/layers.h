#pragma once

// The layers of a still or a video: files beside the picture, of the same view at the same moment, to put it together
// anew in another program.
//
// - Depth: how far everything is along the view's axis, one channel of 16 bits: black at the camera, white at
//   `far_metres` and beyond, even steps between (metres = value / 65535 x far, written beside it).
// - Matte: white where the film's people and vehicles are, black elsewhere.
// - Clean plate: the picture without them, their shadows and the light they throw back.
// - Green screen: them alone on an even green, the street behind their edges taken off first.
// - Overlays: each of the film's overlays alone, and the picture without them (core/overlay_tracks.h).
//
// The matte is made from two depths of one view, with them and without: what lies nearer with them there is them. The
// game's depth is coarser than its picture (two thirds of it across), so one frame's edge is a staircase; the mean of
// several frames, each drawn from a place less than a pixel apart, is a smooth one.
//
// Nothing here knows the game or a file: plugin/director.cpp takes the frames and writes the files.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/render_samples.h"
#include "core/scene_depth.h"

namespace gta6d {

enum class Layer { Depth, Green, Matte, Clean, Overlays };   // the last is several files
inline constexpr Layer kLayers[] = {Layer::Depth, Layer::Green, Layer::Matte, Layer::Clean, Layer::Overlays};

inline constexpr float kDepthFar = 50.0f;                                  // metres, unless the person says
inline constexpr float kLeastDepthFar = 1.0f, kMostDepthFar = 10000.0f;

struct LayerChoice {
  bool depth = false, green = false, matte = false, clean = false, overlays = false;
  float far_metres = kDepthFar;   // what the depth has as white
  std::vector<int> who;           // the people and vehicles cut out, by item; none: all of the film's

  bool Has(Layer layer) const;
  void Set(Layer layer, bool on);
  bool Any() const { return depth || green || matte || clean || overlays; }
  bool Hides() const { return green || matte || clean; }     // the people and vehicles are taken away for it
  bool Cuts() const { return green || matte; }               // needs the two depths
  bool Plate() const { return green || clean; }              // needs the picture without them
  bool operator==(const LayerChoice& o) const {
    return depth == o.depth && green == o.green && matte == o.matte && clean == o.clean && overlays == o.overlays &&
           far_metres == o.far_metres && who == o.who;
  }
  bool operator!=(const LayerChoice& o) const { return !(*this == o); }
};

// "depth", "green", "matte", "clean", "overlays": as commands and settings say; and a file's word: "depth", "green screen",
// "matte", "clean plate" ("overlays" is in no file's name).
const char* LayerName(Layer layer);
const char* LayerFileWord(Layer layer);
// "depth,matte", "all" or "none": which layers, the rest of the choice as it was. False, and nothing changed, at a word
// that is none of them.
bool ParseLayers(std::string_view text, LayerChoice* out);
std::string LayersText(const LayerChoice& layers);
std::string LayersWords(const LayerChoice& layers);   // "depth, matte and clean plate"; "" without any
// "all", or items: "3,7".
bool ParseLayerWho(std::string_view text, LayerChoice* out);
// "C:\x\Shot depth.png" for "C:\x\Shot.png"; a path without .png or .mp4 at its end (a folder) gets the word alone.
std::string LayerPath(const std::string& picture, Layer layer);
// "C:\x\Shot depth.txt", the note beside a depth's picture.
std::string LayerNotePath(const std::string& file);
// The path of a still that has layers: with .png at its end when it has none, so that they are pictures by their names too.
std::string WithPng(const std::string& path);

// What is written beside a depth picture, so that another program can make metres of it again.
std::string DepthNote(const std::string& file, float far_metres);

// A plane as a file has it: 16 bits a value, even steps (never a picture's curve).
struct Plane16 {
  uint32_t width = 0, height = 0;
  std::vector<uint16_t> value;
};
// `full` becomes white (1 for a matte, the metres for a depth).
void CodePlane(const Plane& plane, float full, Plane16* out);

// One reading of the game's depth, packed: 2 bytes a place, right to 0.05 % of the distance.
struct DepthFrame {
  uint32_t width = 0, height = 0;
  DepthRange range;
  std::vector<uint16_t> near_weight;

  float Metres(size_t at) const;
};
// False when the numbers do not fit the size or the range is none.
bool PackDepth(const std::vector<float>& raw, uint32_t width, uint32_t height, const DepthRange& range, DepthFrame* out);

// Where those cut out are in the level: what stands no farther than `reach` metres from the middle of one of them is
// theirs, with what they hold.
struct CutPlace {
  float at[3] = {};
  float reach = 0;
};
struct CutView {
  FlyPose pose;                   // the view the two depths are of
  float fov = 0;                  // degrees from top to bottom
  std::vector<CutPlace> places;
};
// The arms and a long weapon, a hat, a fall: all of a person and of what is in their hands, from their middle.
inline constexpr float kPersonReach = 3.0f;
// A vehicle's: half its box from corner to corner, and those who lean out of it or stand on it.
float VehicleReach(float length, float width);

// 255 where `with` is nearer than everything `without` has at that place and right beside it, 0 elsewhere. Beside it
// too: the game moves its picture by less than a pixel from frame to frame, so an edge of the street is not quite
// where it was. With `view` only what is within reach of one of its places: far off, wires and leaves are thinner than
// the depth is fine, and stand in one reading and not in the next. False when the two are not of one size.
bool CutOut(const DepthFrame& with, const DepthFrame& without, std::vector<uint8_t>* covers, const CutView* view = nullptr);

// The mean of several cut-outs at a picture's size, each taken bilinear.
class CoverMean {
 public:
  void Clear();
  // False when `width` x `height`, the picture's, is not that of those before.
  bool Add(const std::vector<uint8_t>& covers, uint32_t from_width, uint32_t from_height, uint32_t width, uint32_t height);
  int count() const { return count_; }
  bool Mean(Plane* out) const;   // false with nothing added

 private:
  uint32_t width_ = 0, height_ = 0;
  std::vector<float> sum_;
  int count_ = 0;
};
// Takes away pieces of fewer than `least` pixels that hang together with nothing: a leaf that moved, a far edge.
void DropSpecks(uint32_t least, Plane* matte);
inline uint32_t LeastPiece(uint32_t width, uint32_t height) { return static_cast<uint32_t>(static_cast<uint64_t>(width) * height / 80000); }

// The metres at a picture's size, from readings of a view a fraction of a pixel apart: at each place the middle one of
// what they have there. Never a mean: between a head and the sky behind it that is a distance where nothing is.
bool DepthPlane(const std::vector<DepthFrame>& frames, uint32_t width, uint32_t height, Plane* out);

// Red, green, blue as the picture's own code values.
inline constexpr uint8_t kGreenScreen[3] = {0, 177, 64};

// The people of `picture` alone: at their edges what the clean plate has of the street is taken off them, and a few
// pixels beyond them have the colour of the nearest of them, so that a sharpened or bent picture takes in no street.
// Both not graded yet: a grade is no even step, and what is taken off after it leaves a dark rim. One size, or false.
bool OffThePlate(const Picture16& picture, const Picture16& clean, const Plane& matte, Picture16* alone);
// Them on the green, which nothing of the grade has touched: exactly kGreenScreen where the matte is black.
bool LayOnGreen(const Plane& matte, Picture16* alone);

// How far the world moved between a still's picture and its layers: `seconds` by its own clock over `frames` of the game,
// without the `step` that a standing world makes in each of them (thousands of frames of it are some milliseconds). 0 when
// the two are of one moment.
double MovedApart(double seconds, uint64_t frames, double step);

// The bend of the Look page's fisheye, as GradePicture bends the picture. `nearest`: for a depth, whose distances are
// taken as they are and not mixed.
void BendPlane(float fisheye, bool portrait, bool nearest, Plane* plane);
// Made smaller and cut to the frame as ShrinkRgb16 does it to the picture.
void ShrinkPlane(const Plane& plane, uint32_t out_width, uint32_t out_height, bool nearest, Plane* out);

}  // namespace gta6d
