#pragma once

// The layers of a video (core/layers.h): a file for each in one folder with it, frame for frame the same view at the same
// moment, each as large, as fast and as long as it, so that an editing program has them on top of each other as they are.
//
// The film is gone through once more for them, without the people and vehicles cut out. They cannot be taken away and
// given back within one picture: the game takes some ten frames to have the light and the fine detail of what it shows
// again, and the video itself would show it. So the first time through, which makes the video as ever, what the layers
// need of each of its frames is kept in a file of its own: the depth round those cut out, the picture there and how
// light it is all over. The second time each frame is taken from the very same view, and compared with that.
//
// What moves by itself is not where it was: leaves, the city's traffic. The matte takes in only what is within reach of
// those cut out (core/layers.h CutView), and the plate behind them is as light as the video is there, frame by frame.
//
// Nothing here knows the game: plugin/video_layers.inl reads the frames and writes the files.

#include <cstdint>
#include <string>
#include <vector>

#include "core/layers.h"
#include "core/render_samples.h"

namespace gta6d {

// What a file beside the video is.
enum class TrackKind {
  Picture,      // a picture as the video is one, in its format; one over black too, which Add and Screen lay over another
  Cut,          // a picture that says how much it covers, for Normal and Multiply: always PNGs, an MP4 has no such thing
  Values,       // one channel in even steps, no picture's curve: 16 bits as PNGs, the 8 of an MP4 as one
  FineValues,   // the same, always PNGs: 8 bits lose some of it
};
TrackKind KindOf(Layer layer);
// A video asked for at "C:\x\Shot.mp4" (or as frames in "C:\x\Shot") that has layers: "C:\x\Shot\Shot.mp4".
std::string InItsFolder(const std::string& video);
// "C:\x\Shot\Shot - matte.mp4" for what is called "matte" beside "C:\x\Shot\Shot.mp4", and a folder of frames without
// the .mp4 for those that are always PNGs and beside a video of frames.
std::string TrackPath(const std::string& video, const std::string& word, TrackKind kind);
// One of them for LayersScript, by its place in the folder: "Shot - depth/depth 000001.png" for one of `frames`.
struct TrackFile {
  std::string name, file;
  bool frames = false;
  std::string blend;   // how it is laid over what is under it, as After Effects calls it: "SCREEN"; "" as it is
};
// A script for After Effects, to lie beside them: it makes a composition with each on a layer of its own, the first on top.
std::string LayersScript(const std::string& name, uint32_t width, uint32_t height, int fps, int frames, const std::vector<TrackFile>& files);
inline constexpr char kScriptsEnd[] = " - open in After Effects.jsx";   // its name, after the video's
// Whether something in the folder of the video (or frames) called `name` is what a video of that name is made of: itself,
// its frames, one of its layers (an overlay too, core/overlay_tracks.h), the script. Whatever else is there is the person's.
bool MadeWith(const std::string& name, const std::string& file);
// The folder what is kept between the two times through is in: "C:\x\Shot\Shot (for its layers)".
std::string KeptLayersFolder(const std::string& video);

// What the frames in `folder` are called before their number: `name`, unless that is longer than Windows takes, and then
// "frame". FitsWindows: whether a file of this name can be made at all.
std::string FramesName(const std::string& folder, const std::string& name);
// And what their sound is called, which lies with them: "<name>.wav".
std::string FramesSound(const std::string& folder, const std::string& name);
bool FitsWindows(const std::string& path);

// Whether the depth of a frame's `sample`th of `samples` is read: kLeastLayerSamples of them, spread over the open shutter
// and with the middle of all of them, so that an edge lies where the picture has it.
bool ReadsDepthOf(int sample, int samples);

// Places of a picture, row after row, that hang together: where the first of them is and how many.
struct Stretch {
  uint32_t first = 0, count = 0;
};
// A depth where it is within reach of one of a view's places, and nothing elsewhere: a tenth of the memory of all of it.
struct NearDepth {
  uint32_t width = 0, height = 0;
  DepthRange range;
  std::vector<Stretch> where;
  std::vector<uint16_t> near_weight;
};
// False when the depth is none.
bool KeepNear(const DepthFrame& depth, const CutView& view, NearDepth* out);
// As a whole depth again, with nothing where nothing was kept: CutOut finds in it what it finds in the one it was.
bool SpreadNear(const NearDepth& near_depth, DepthFrame* out);

// A picture where those cut out may be in it, and a little beyond.
struct NearPicture {
  uint32_t width = 0, height = 0;
  std::vector<Stretch> where;
  std::vector<uint16_t> rgb;
};
// 1 where one of the depths has something, at a picture's size and `beyond` pixels more all round.
void NearMask(const std::vector<NearDepth>& depths, uint32_t width, uint32_t height, int beyond, std::vector<uint8_t>* mask);
bool KeepNear(const Picture16& picture, const std::vector<uint8_t>& mask, NearPicture* out);
// What was kept, laid over another picture of its size. False when it is of another.
bool LayOver(const NearPicture& kept, Picture16* picture);

// How light a picture is, field by field, in even steps of light; below 0 where those cut out are.
struct LightField {
  static constexpr int kAcross = 32, kDown = 18;
  std::vector<float> light;
};
void LightOf(const Picture16& picture, const std::vector<uint8_t>* mask, LightField* out);
// How many times as light as `clean` the picture was: the game's eye gets used to a street without them a little otherwise.
// By what most of the fields agree on, for where those cut out stand each says something else. 1 where too few agree.
float PlateGain(const LightField& picture, const LightField& clean);
void Lighten(float gain, Picture16* picture);

// What is kept of one of the video's frames.
struct KeptSample {
  CutView view;
  NearDepth depth;
};
struct KeptFrame {
  std::vector<KeptSample> samples;   // those whose depth was read
  NearPicture picture;               // not graded; empty without a green screen
  LightField light;                  // empty where no picture without them is made
};
bool WriteKeptFrame(const std::string& file, const KeptFrame& frame, std::string* error);
bool ReadKeptFrame(const std::string& file, KeptFrame* frame, std::string* error);

}  // namespace gta6d
