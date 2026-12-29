#pragma once

// Several scenes as one finished video. Each scene's frames come one after another, as an export makes them, and go
// through one encoder into one file: nothing is encoded twice. Two scenes meet in a straight cut or in a crossfade, in
// which both pictures go on and the sound crosses over the same time. The last frames of a scene that is to be
// crossfaded are held back in a file of their own until the next scene's first ones are there to be mixed with them.
// Nothing here knows the game: plugin/director.cpp makes the scenes.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/video_writer.h"

namespace gta6d {

inline constexpr double kLeastCrossfade = 0.1;   // seconds; less is a straight cut
inline constexpr double kMostCrossfade = 5.0;

// Seconds of a crossfade as they are kept: 0 for a straight cut, and for anything that is no length.
double CrossfadeSeconds(double seconds);
// The frames a crossfade of `seconds` takes of a scene of `frames`: at most half of it, so that a scene between two of
// them has room for both.
int CrossfadeFrames(double seconds, int fps, int frames);
// The frames of the whole video: `frames` of each scene, `seconds[i]` of crossfade from the scene before into scene i
// (seconds[0] counts for nothing).
int64_t JoinedFrames(const std::vector<int>& frames, const std::vector<double>& seconds, int fps);

// Samples of 48 kHz sound from the video's first frame to its frame `index`. By the frame's own number, so rates that do
// not divide 48000 never drift.
inline int64_t SoundBefore(int64_t index, int fps) { return 48000 * index / (fps > 0 ? fps : 1); }

// Picture `k` (from 0) of a crossfade over `count` frames: `into` becomes the mix of the scene that goes and the one
// that comes (`bytes` of each).
void MixPicture(const uint8_t* going, const uint8_t* coming, size_t bytes, int k, int count, uint8_t* into);
// The sound under it: `samples` stereo pairs, at even power through the whole crossfade.
void MixSound(const int16_t* going, const int16_t* coming, uint32_t samples, int k, int count, int16_t* into);

// Where the joined frames go, in their order.
class JoinSink {
 public:
  virtual ~JoinSink() = default;
  virtual bool Open(uint32_t width, uint32_t height, int fps, std::string* error) = 0;
  virtual bool Frame(const uint8_t* rgb, uint32_t stride, std::string* error) = 0;
  virtual bool Sound(const int16_t* pcm, uint32_t samples, std::string* error) = 0;
  virtual bool Close(std::string* error) = 0;
  virtual bool hardware() const { return false; }
};

// An MP4 (core/video_writer.h). The scenes are made on a thread each, and the encoder is used on one of its own
// all through.
std::unique_ptr<JoinSink> JoinIntoFile(const std::string& path, int quality, bool sound);

// One scene, as its frames are about to come.
struct JoinScene {
  int number = 0;            // its place, 0 the first
  uint32_t width = 0, height = 0;
  int fps = 0;
  int frames = 0;
  double fade_out = 0;       // seconds of crossfade into the scene after it; 0: a straight cut
};

class JoinedVideo {
 public:
  // `sound`: the video has a sound track; a scene without any is silent in it. `keep`: the folder the frames held back
  // are kept in, on a disk with room for them.
  JoinedVideo(std::unique_ptr<JoinSink> sink, bool sound, std::string keep);
  ~JoinedVideo();
  JoinedVideo(const JoinedVideo&) = delete;
  JoinedVideo& operator=(const JoinedVideo&) = delete;

  // The next scene; or the one begun last once more, after it broke off: what the video has of it already is passed over
  // when it comes again.
  bool Begin(const JoinScene& scene, std::string* error);
  // The samples of sound that belong to frame `index` of the scene.
  uint32_t SamplesAt(int index) const;
  // The scene's next frame, `stride` pixels to a row, and SamplesAt of sound for it (null: silence).
  bool Write(const uint8_t* rgb, uint32_t stride, const int16_t* pcm, std::string* error);
  // Every frame of the scene came.
  bool SceneWhole() const { return begun_ && taken_ == scene_.frames; }
  // The video ends with the scene begun last, which is whole: the file plays from here on.
  bool Finish(std::string* error);
  // It ends in the middle of a scene, where the disk is nearly full: what there is of it plays.
  bool FinishHere(std::string* error);
  // The encoder or the disk gave up: nothing more can be written, and trying a scene again is of no use.
  bool broken() const { return broken_; }
  bool hardware() const { return sink_ && sink_->hardware(); }
  bool sound() const { return sound_; }
  int64_t frames() const { return written_; }
  uint32_t width() const { return width_; }
  uint32_t height() const { return height_; }

 private:
  class Held;
  bool Out(const uint8_t* rgb, uint32_t stride, const int16_t* pcm, uint32_t samples, std::string* error);
  bool FlushHeld(int from, int to, std::string* error);

  std::unique_ptr<JoinSink> sink_;
  std::unique_ptr<Held> held_;
  bool sound_ = false;
  bool begun_ = false, broken_ = false, finished_ = false;
  uint32_t width_ = 0, height_ = 0;
  int fps_ = 0;
  JoinScene scene_;
  int64_t start_ = 0;     // the video's frame the scene's first one is
  int64_t written_ = 0;
  int taken_ = 0;         // frames of the scene the video has, or holds back
  int next_ = 0;          // the scene's frame that comes next
  int cross_ = 0;         // its first frames, which are mixed with those held back
  int cross_from_ = 0;    // the first of the held ones they are mixed with
  int hold_ = 0;          // its last frames, which are held back
  int waiting_ = 0;       // held back and not in the video yet
  std::vector<uint8_t> other_, mix_;
  std::vector<int16_t> other_sound_, mix_sound_, silence_;
};

}  // namespace gta6d
