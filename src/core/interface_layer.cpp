#include "core/interface_layer.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace gta6d {

void LayerFinder::Copied() {
  filled_ = true;
  copied_ = true;
}

bool LayerFinder::Draw(uint64_t pipeline, int numbers, bool hide) {
  if (!filled_) {   // the scene itself
    filled_ = true;
    return false;
  }
  if (numbers > kMostNumbers) return false;
  if (draws_++ == 0) first_ = pipeline;
  if (!known_ || pipeline != pipeline_) return false;
  if (++matches_ != 1 || !hide) return false;
  left_out_ = true;
  return true;
}

void LayerFinder::FrameDone() {
  ++counts_.frames;
  ++(draws_ == 0 ? counts_.none : draws_ == 1 ? counts_.one : counts_.more);
  counts_.left_out += left_out_ ? 1 : 0;
  counts_.copied = copied_;
  if (known_ && matches_ > 1) {   // two alike: neither can be told from the other
    known_ = false;
    ++counts_.forgot;
    counts_.in_a_row = 0;
  } else if (matches_ == 1) {
    counts_.in_a_row = 0;
  } else if (draws_ > 1) {
    counts_.in_a_row = 0;
  } else if (draws_ == 1) {
    counts_.in_a_row = first_ == looked_at_ ? counts_.in_a_row + 1 : 1;
    looked_at_ = first_;
    if (counts_.in_a_row >= kFramesToKnow) {
      counts_.forgot += known_ ? 1 : 0;
      known_ = true;
      pipeline_ = first_;
      counts_.in_a_row = 0;
    }
  }
  filled_ = copied_ = left_out_ = false;
  draws_ = matches_ = 0;
  first_ = 0;
}

void LayerFinder::Forget() {
  known_ = false;
  pipeline_ = looked_at_ = first_ = 0;
  counts_.in_a_row = 0;
  filled_ = copied_ = left_out_ = false;
  draws_ = matches_ = 0;
}

int PicturesBehind::Find(const void* picture) const {
  if (!picture) return -1;
  for (int i = 0; i < kMost; ++i) {
    if (pictures_[i] == picture) return i;
  }
  return -1;
}

void PicturesBehind::WindowFilled() {
  if (found_ && ++since_ > kLost) Forget();
}

void PicturesBehind::CopiedToWindow(const void* picture) {
  if (!picture) return;
  if (Find(picture) >= 0) {
    in_a_row_ = std::min(in_a_row_ + 1, kEnough);
    return;
  }
  in_a_row_ = 0;
  pictures_[next_] = picture;
  next_ = (next_ + 1) % kMost;
}

void PicturesBehind::HandedOver(const void* picture) {
  if (Find(picture) < 0) return;
  found_ = true;
  since_ = 0;
}

void PicturesBehind::Forget() { *this = PicturesBehind(); }

int PicturesBehind::count() const {
  return static_cast<int>(std::count_if(std::begin(pictures_), std::end(pictures_), [](const void* one) { return one != nullptr; }));
}

bool StillThePicture(float before, float after) {
  if (!std::isfinite(before) || !std::isfinite(after)) return false;
  return !BrightEnough(before) || after > before * 0.5f;
}

bool BrightEnough(float before) { return before >= 0.01f; }
bool ClearlyBright(float before) { return before >= 0.05f; }

bool ScriptsStand::Frame(uint64_t ticks, double age_ms) {
  if (ticks != ticks_) pictures_ = 0;
  ticks_ = ticks;
  pictures_ = std::min(pictures_ + 1, kPictures);
  return pictures_ == kPictures && age_ms >= kAfterMs;
}

}  // namespace gta6d
