#pragma once

// The moving picture beside a scene's name: a few dozen small frames of the scene through its camera, kept in
// "Previews" beside its film.
// They are BC1 blocks (core/ram_preview.h), as the graphics card takes them, so showing one costs a copy of 40 KB.
// They come from what was drawn anyway: the scene as it played in the editor (PreviewReel), or its video as it was
// made (PreviewTaker). Nothing here touches a file; core/scene_previews.h reads and writes them.

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

inline constexpr int kPreviewFramesMost = 48;
inline constexpr int kPreviewRate = 12;              // frames for a second of the scene, while there is room for them
inline constexpr double kPreviewPlaysMost = 6.0;     // seconds: a longer scene is shown in this time
inline constexpr uint32_t kPreviewHeight = 216;
// The size of a preview's frames for a picture of that size: as high as that, in whole blocks of 4 pixels.
void PreviewSize(uint32_t picture_width, uint32_t picture_height, uint32_t* width, uint32_t* height);

using Bc1Frame = std::shared_ptr<const std::vector<uint8_t>>;

struct ScenePreview {
  uint32_t width = 0;
  uint32_t height = 0;
  double seconds = 0;              // how long the stretch of the scene is that the frames are spread over
  std::vector<Bc1Frame> frames;    // all of one size
};

// How many of the film's frames one of the preview's stands for, for a stretch of `length` frames at `fps`.
int PreviewGap(int length, double fps);
// The frame to show `since` seconds after the pointer came: from the first to the last, a rest there, and again.
int PreviewFrameAt(const ScenePreview& preview, double since);

// A preview as a file, and back. False with a reason when the text is none, or is cut short.
std::string PreviewBytes(const ScenePreview& preview);
bool ReadPreview(std::string_view bytes, ScenePreview* preview, std::string* error);
// The picture a list shows for the scene: where in the file its middle frame is, told from the file's first kPreviewHeader bytes.
struct StillPlace {
  uint64_t from = 0;
  size_t bytes = 0;
  uint32_t width = 0, height = 0;
};
inline constexpr size_t kPreviewHeader = 24;
bool FindStill(std::string_view header, StillPlace* place);
// Such pictures small, side by side on a sheet of BC1 blocks that the graphics card takes whole.
inline constexpr uint32_t kStillWidth = 128, kStillHeight = 72, kStillsAcross = 4, kStillsDown = 5;
inline constexpr int kStills = static_cast<int>(kStillsAcross * kStillsDown);
inline constexpr uint32_t kStillSheetWidth = kStillWidth * kStillsAcross, kStillSheetHeight = kStillHeight * kStillsDown;
// A frame made as small as one place of the sheet, its middle where it has another shape. Empty when it cannot be.
std::vector<uint8_t> StillOf(const std::string& frame, uint32_t width, uint32_t height);
// Puts it into its place, 0 to kStills - 1.
void PutStill(const std::vector<uint8_t>& still, int place, std::vector<uint8_t>* sheet);
// Where that is on the sheet, as shares of its size: half a pixel in, so that none of its neighbours shows at its edge.
void StillUv(int place, float from[2], float to[2]);
// Where the preview of a film's file is kept: "<its folder>\Previews\<its name>.preview".
std::string PreviewPathOf(const std::string& film_path);

// The frames of the open film as it was last seen playing: one for each gap of it, the newest in its place. An edit
// keeps them (a scene is still told by what it looked like a moment ago); another film or shot begins anew.
class PreviewReel {
 public:
  // The film plays and shows `frame`: whether a picture of it is wanted now, and `slot` to give with it.
  bool Wants(uint64_t document, int shot, int frame, int gap, int* slot);
  void Take(uint64_t document, int shot, int gap, int slot, uint32_t width, uint32_t height, Bc1Frame bc1);
  // The frames of the stretch from `first` to `last`, in order; none when it was not seen.
  ScenePreview Of(uint64_t document, int shot, int first, int last, double fps) const;
  // As if the film had just played like this: from its video.
  void Fill(uint64_t document, int shot, int first, int gap, const ScenePreview& preview);

 private:
  void Begin(uint64_t document, int shot, int gap);

  uint64_t document_ = 0;
  int shot_ = -1;
  int gap_ = 0;
  int last_slot_ = -1;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  std::map<int, Bc1Frame> frames_;   // by slot: the film's frame divided by the gap
};

// The preview of a video as it is written: which of its frames it takes, and those it took.
class PreviewTaker {
 public:
  PreviewTaker(int frames, double fps) : gap_(PreviewGap(frames, fps)), seconds_(fps > 0 ? frames / fps : 0) {}
  bool Wants(int frame) const { return frame % gap_ == 0; }
  // A frame of the video: red, green, blue, 8 or 16 bits each, `stride` pixels from one row to the next.
  void Take(const uint8_t* rgb, const uint16_t* deep, uint32_t width, uint32_t height, uint32_t stride);
  int gap() const { return gap_; }
  ScenePreview Made() const;

 private:
  int gap_ = 1;
  double seconds_ = 0;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  std::vector<Bc1Frame> frames_;
};

}  // namespace gta6d
