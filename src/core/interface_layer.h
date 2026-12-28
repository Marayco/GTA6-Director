#pragma once

// Which draw lays the game's interface (map, messages, ammo, subtitles) over the finished picture.
//
// The runner hands the window a frame in layers. The scene comes first: it is copied into the window's picture, or drawn
// over all of it. The interface is a layer of its own, blended over that with one draw of three vertices. The runner's
// own overlays are drawn the same way after it, with more numbers. A LayerFinder is told what happens to the window's
// picture, frame by frame, and knows the interface's draw once the same one has come once a frame for a while. Nothing
// here touches the game.

#include <cstdint>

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
