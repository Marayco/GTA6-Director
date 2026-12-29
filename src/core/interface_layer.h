#pragma once

// Which draw lays the game's interface (map, messages, ammo, subtitles) over the finished picture.
//
// The runner hands the window a frame in layers. The scene comes first: it is copied into the window's picture, or drawn
// over all of it. The interface is a layer of its own, blended over that with one draw of three vertices. The runner's
// own overlays are drawn the same way after it, with more numbers. A LayerFinder is told what happens to the window's
// picture, frame by frame, and knows the interface's draw once the same one has come once a frame for a while. Nothing
// here touches the game.
//
// A runner that is given one picture, with the interface in it already, lays nothing over the scene: there the finder looks
// in vain. The game has laid the interface over the scene by itself, and its own draw is left out instead (ChooseHideWay).

#include <cstdint>
#include <vector>

namespace gta6d {

class LayerFinder {
 public:
  // So many frames, each with that one draw and no other of its kind.
  static constexpr int kFramesToKnow = 30;
  // A layer's draw is given so many 32-bit numbers at most; the runner's own overlays have more.
  static constexpr int kMostNumbers = 3;

  // Something was copied into the window's picture: the scene is in it.
  void Copied();
  // A draw of three vertices into it, with `pipeline` (0: not known) and `numbers` 32-bit root constants (below 0: not
  // known). True when it is to be left out: it is the interface's, the first of its kind in this frame, and `hide`.
  bool Draw(uint64_t pipeline, int numbers, bool hide);
  // The picture goes to the window.
  void FrameDone();
  // Begins again, as after the window's pictures were made anew.
  void Forget();

  // Whether anything of this frame came since the last one was done.
  bool begun() const { return filled_ || draws_ > 0; }

  bool knows() const { return known_; }
  uint64_t pipeline() const { return known_ ? pipeline_ : 0; }

  // What the frames had, for the log and the commands.
  struct Counts {
    uint64_t frames = 0;
    uint64_t none = 0;       // no draw over the scene
    uint64_t one = 0;        // exactly one
    uint64_t more = 0;       // several: which is the interface's cannot be told, or was told before
    uint64_t left_out = 0;   // frames the interface's was left out of
    uint64_t forgot = 0;     // times the draw known came twice in a frame, or another took its place
    bool copied = false;     // the last frame's scene was copied, not drawn
    int in_a_row = 0;        // towards kFramesToKnow
  };
  const Counts& counts() const { return counts_; }

 private:
  bool known_ = false;
  uint64_t pipeline_ = 0;
  uint64_t looked_at_ = 0;   // the draw that came in the last frames
  Counts counts_;
  // This frame.
  bool filled_ = false;
  bool copied_ = false;
  int draws_ = 0;
  int matches_ = 0;
  uint64_t first_ = 0;
  bool left_out_ = false;
};

// Whether a picture without its interface is still the picture: `before` and `after` are its brightness, 0 to 1. The
// interface covers little of it; without the scene it would be black. A picture that is all but black already says
// nothing: it is let through, and another has to show it (BrightEnough).
bool StillThePicture(float before, float after);
bool BrightEnough(float before);
// Bright enough that the interface itself, small and bright, makes little of it: nothing less is asked of a picture that is
// compared without anybody having asked for it.
bool ClearlyBright(float before);

// Whether anything goes with the interface, and what of it: a picture that is still the picture says nothing of that. Told
// from three of one moment, with it, without it and with it again, each in small parts.
struct PictureParts {
  static constexpr uint32_t kSide = 16;   // pixels
  uint32_t width = 0, height = 0;         // the picture's
  std::vector<float> light;               // each part's brightness, 0 to 1, rows top to bottom
};
// `rgb`: 8 bits a channel, rows top to bottom.
PictureParts InParts(const uint8_t* rgb, uint32_t width, uint32_t height);

struct WhatWent {
  // A sign on the screen is of so many parts at least; a lamp that flickered once may be of fewer.
  static constexpr int kLeast = 3;
  int parts = 0;    // all of them, 0 when the three cannot be compared
  int alike = 0;    // the same with it and with it again
  int went = 0;     // of those: another without it

  // The world stood meanwhile: where all of the picture moves, nothing can be told.
  bool stood() const { return parts > 0 && alike * 10LL >= parts * 9LL; }
  bool seen() const { return stood() && went >= kLeast; }
};
WhatWent Went(const PictureParts& with, const PictureParts& without, const PictureParts& again);

// The pictures behind the window's. A runner that presents through a layer in between (as for frame generation) is given
// that layer's pictures and draws its frames into those; only copies of them reach the window, with the interface already
// in them. Told what is copied into the window's pictures and what is handed over to be presented, this says which
// pictures the frames are put together in. Pictures are compared, never used.
class PicturesBehind {
 public:
  static constexpr int kMost = 8;
  // So many copies into the window of pictures that are all noted: none is looked for any more.
  static constexpr int kEnough = 64;
  // So many without one of them handed over in between: they are others by now.
  static constexpr int kLost = 30;

  // Something is copied into one of the window's pictures now; and what it was, while that is looked at.
  void WindowFilled();
  void CopiedToWindow(const void* picture);
  // `picture` was handed over to be presented: one that is copied to the window and handed over is the runner's own.
  void HandedOver(const void* picture);
  // Begins again, as after the window's pictures were made anew.
  void Forget();

  // Whether `picture` may be one of them, and whether the frames are put together in such pictures.
  bool Has(const void* picture) const { return Find(picture) >= 0; }
  bool found() const { return found_; }
  // Whether the copies into the window are still to be looked at.
  bool looks() const { return in_a_row_ < kEnough; }
  int count() const;
  // Every place for one, an empty one as null.
  template <typename Fn>
  void Each(Fn&& fn) const {
    for (const void* one : pictures_) fn(one);
  }

 private:
  int Find(const void* picture) const;

  const void* pictures_[kMost]{};
  int next_ = 0;
  int in_a_row_ = 0;   // copies of noted pictures
  int since_ = 0;      // times the window's were filled since one was handed over
  bool found_ = false;
};

// The ways to leave the interface out of the picture. Layer: the runner's draw that lays it over the scene is left out.
// Drawing: the game's own draw that does (plugin/interface_draw.h).
enum class HideWay { None, Layer, Drawing };

struct HideWays {
  bool layer_known = false;
  bool layer_proven = false;     // it was left out before, and that left the picture whole
  uint64_t in_vain = 0;          // presents in a row the layer was looked for and was not known
  bool drawing = false;          // the game's own draw may be left out, and there is one
  bool drawing_proven = false;   // that was seen to take the interface away, and it alone
  HideWay now = HideWay::None;   // the way in use
  bool exports = false;          // pictures are being made with it: they are to be alike
};
// So many presents the layer has to be known in. It takes LayerFinder::kFramesToKnow frames where there is one.
inline constexpr uint64_t kPresentsToKnow = 600;

// The layer wherever it is known, and the game's own draw only when that was looked for in vain for so long. A way that is
// proven is not left for one that is not: until that was compared too, the interface would be back in the picture. While
// pictures are made the second way neither begins nor ends.
HideWay ChooseHideWay(const HideWays& is);

// Whether the game's scripts stand, as in its pause menu, looked at once a frame. One long frame is not that: the
// scripts and the pictures then wait for each other, while in the menu pictures go on coming.
class ScriptsStand {
 public:
  static constexpr double kAfterMs = 1000;
  static constexpr int kPictures = 5;

  // `ticks`: how often the scripts have run; `age_ms`: how long ago they last did, below 0 before the first.
  bool Frame(uint64_t ticks, double age_ms);

 private:
  uint64_t ticks_ = 0;
  int pictures_ = 0;   // since they last ran
};

}  // namespace gta6d
