#pragma once

// When each of the samples a video's picture is made of (core/render_samples.h) is in the film. They are spread over the time the
// shutter is open, half before the picture's own moment and half after it. Where the view cuts in that time half of them were of
// the shot before and half of the next: one picture of two places at once. A picture is of the shot it lies in, so its shutter
// opens with that, or closes before the next one begins, and all its samples are spread over what is left.

#include <algorithm>
#include <vector>

#include "core/camera_path.h"
#include "core/render_samples.h"

namespace gta6d {

class OpenShutter {
 public:
  static constexpr double kBesideACut = 0.01;   // film frames: a moment this near a cut is of the shot after it, as the sums go

  // Of the picture at `frame` of the film, `lasts` of its frames before the next one. `first`: the video's first picture, `next` as
  // FirstShutterOffset has it.
  OpenShutter(double frame, double lasts, int samples, float shutter, bool first, double next = 1.0)
      : frame_(frame), lasts_(lasts), next_(next), samples_(samples), shutter_(shutter), first_(first) {}

  // The camera flies `path`, of a film of `fps` frames a second: the shutter keeps to the shot that is at the picture's moment.
  void KeepToTheShotOf(const CameraPath& path, double fps) {
    if (samples_ <= 1 || fps <= 0) return;
    const std::vector<PathKey>& keys = path.keys();
    auto key = std::upper_bound(keys.begin(), keys.end(), Opens() / fps, [](double at, const PathKey& k) { return at < k.time; });
    if (key == keys.begin() && key != keys.end()) ++key;   // nothing is before the first of them
    for (; key != keys.end() && key->time * fps < Closes(); ++key) {
      if ((key - 1)->ease == KeyEase::Hold && !SameView(*(key - 1), *key)) KeepBeside(key->time * fps);
    }
  }
  // The same where the camera goes on and what it sees does not: somebody is put somewhere else at the frame `cut` of the film, as
  // where a recorded scene of the game cuts, and would be seen at both places. Not a number: nobody is.
  void KeepBeside(double cut) {
    const double opens = Opens(), closes = Closes();
    if (samples_ <= 1 || !(cut > opens && cut < closes)) return;
    const bool after = cut <= frame_ + kBesideACut;
    opens_ = after ? cut : opens;
    closes_ = std::max(opens_, after ? closes : cut - kBesideACut);
    spread_ = true;
  }

  // When it opens and closes, in frames of the film. Both are the picture's moment where it has one sample.
  double Opens() const { return spread_ ? opens_ : Usual(0) - Half(); }
  double Closes() const { return spread_ ? closes_ : Usual(samples_ - 1) + Half(); }

  // Where the `index`th sample is in the film, in its frames.
  double Moment(int index) const {
    return spread_ ? opens_ + (index + 0.5) / samples_ * (closes_ - opens_) : Usual(index);
  }

 private:
  double Usual(int index) const {
    return frame_ + (first_ ? FirstShutterOffset(index, samples_, shutter_, next_) : ShutterOffset(index, samples_, shutter_)) * lasts_;
  }
  double Half() const { return samples_ > 1 ? (Usual(1) - Usual(0)) / 2 : 0.0; }
  static bool SameView(const PathKey& a, const PathKey& b) {
    return std::equal(a.pose.position, a.pose.position + 3, b.pose.position) && a.pose.yaw == b.pose.yaw && a.pose.pitch == b.pose.pitch &&
           a.pose.roll == b.pose.roll && a.fov == b.fov;
  }

  double frame_, lasts_, next_;
  int samples_;
  float shutter_;
  bool first_, spread_ = false;
  double opens_ = 0, closes_ = 0;
};

}  // namespace gta6d
