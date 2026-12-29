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

PictureParts InParts(const uint8_t* rgb, uint32_t width, uint32_t height) {
  constexpr uint32_t kSide = PictureParts::kSide;
  PictureParts out;
  out.width = width;
  out.height = height;
  const uint32_t across = (width + kSide - 1) / kSide, down = (height + kSide - 1) / kSide;
  out.light.assign(static_cast<size_t>(across) * down, 0.0f);
  for (uint32_t row = 0; row < down; ++row) {
    const uint32_t top = row * kSide, bottom = std::min(top + kSide, height);
    for (uint32_t column = 0; column < across; ++column) {
      const uint32_t left = column * kSide, right = std::min(left + kSide, width);
      uint64_t sum = 0;
      for (uint32_t y = top; y < bottom; ++y) {
        const uint8_t* pixel = rgb + (static_cast<size_t>(y) * width + left) * 3;
        for (uint32_t x = left; x < right; ++x, pixel += 3) sum += 21u * pixel[0] + 72u * pixel[1] + 7u * pixel[2];
      }
      const float pixels = static_cast<float>((bottom - top) * (right - left));
      out.light[static_cast<size_t>(row) * across + column] = static_cast<float>(sum) / (pixels * 25500.0f);
    }
  }
  return out;
}

WhatWent Went(const PictureParts& with, const PictureParts& without, const PictureParts& again) {
  constexpr float kAlike = 2.0f / 255, kAnother = 5.0f / 255;   // a standing world's noise stays below the one
  WhatWent out;
  const auto fits = [&](const PictureParts& one) {
    return one.width == with.width && one.height == with.height && one.light.size() == with.light.size();
  };
  if (!fits(without) || !fits(again)) return out;
  out.parts = static_cast<int>(with.light.size());
  for (size_t i = 0; i < with.light.size(); ++i) {
    if (std::fabs(with.light[i] - again.light[i]) > kAlike) continue;
    ++out.alike;
    const float gone = without.light[i];
    out.went += std::fabs(gone - with.light[i]) >= kAnother && std::fabs(gone - again.light[i]) >= kAnother ? 1 : 0;
  }
  return out;
}

HideWay ChooseHideWay(const HideWays& is) {
  const HideWay layer = is.layer_known ? HideWay::Layer : HideWay::None;
  if (!is.drawing) return layer;
  const bool in_use = is.now == HideWay::Drawing;
  if (is.exports) return in_use ? HideWay::Drawing : layer;
  if (!is.layer_known) return in_use || is.in_vain >= kPresentsToKnow ? HideWay::Drawing : HideWay::None;
  return in_use && is.drawing_proven && !is.layer_proven ? HideWay::Drawing : HideWay::Layer;
}

bool ScriptsStand::Frame(uint64_t ticks, double age_ms) {
  if (ticks != ticks_) pictures_ = 0;
  ticks_ = ticks;
  pictures_ = std::min(pictures_ + 1, kPictures);
  return pictures_ == kPictures && age_ms >= kAfterMs;
}

}  // namespace gta6d
