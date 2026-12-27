#include "core/reshade_picture.h"

#include <cstddef>

namespace gta6d {

void ReShadePicture::Finished(bool copied, bool wanted) {
  finished_ = running_ = true;
  missing_ = false;
  copied_ = copied;
  missed_ = wanted && !copied;
}

void ReShadePicture::FinishedElsewhere() {
  Finished(false, false);
  elsewhere_ = true;
}

void ReShadePicture::Switched(bool on) {
  if (on) return;   // they are finished again when they run
  running_ = missing_ = false;
}

ReShadePicture::Frame ReShadePicture::Presented(uint64_t now_ms) {
  Frame frame;
  if (ended_) {
    ever_ = true;
    told_ms_ = now_ms;
  }
  frame.tells = ever_ && now_ms - told_ms_ <= kQuietMs;
  if (!frame.tells) menu_ = running_ = missing_ = effects_ = false;
  if (ended_ && running_ && !finished_) {
    if (!missing_) missing_ms_ = now_ms;
    missing_ = true;
    if (now_ms - missing_ms_ >= kLoadMs) {
      running_ = missing_ = false;
      frame.gave_up = true;
    }
  }
  if (drew_) {
    effects_ = true;
    effects_ms_ = now_ms;
  } else if (now_ms - effects_ms_ > kQuietMs) {
    effects_ = false;
  }
  if (copied_) misses_ = 0;
  else if (missed_ && misses_ < kMostMissed) ++misses_;
  frame.menu = menu_;
  frame.effects = effects_ || missing_;
  frame.copied = copied_;
  frame.waits = missing_ || (missed_ && misses_ < kMostMissed);
  frame.uncopied = finished_ && !copied_ && !elsewhere_ && misses_ < kMostMissed;
  drew_ = finished_ = copied_ = missed_ = elsewhere_ = ended_ = false;
  return frame;
}

Chord ReShadeMenuKey(std::string_view setting) {
  Chord home;
  home.key = 0x24;
  int numbers[4] = {};
  size_t at = 0;
  bool digits = false;
  for (const char c : setting) {
    if (c == ',' || c == '\0') {
      if (!digits || ++at == 4) break;
      digits = false;
    } else if (c >= '0' && c <= '9' && numbers[at] < 1000) {
      numbers[at] = numbers[at] * 10 + (c - '0');
      digits = true;
    } else {
      return home;
    }
  }
  if ((at == 0 && !digits) || numbers[0] > 255) return home;
  Chord chord;
  chord.key = numbers[0];
  chord.ctrl = numbers[1] != 0;
  chord.shift = numbers[2] != 0;
  chord.alt = numbers[3] != 0;
  return chord;
}

}  // namespace gta6d
