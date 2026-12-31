#pragma once

// The game's sound as Windows hands it to the recorder, put where it belongs (tool/game_audio.cpp).
//
// It comes in pieces of 10 ms, and Windows keeps only the last three of them for a recorder that is late, whatever room was
// asked for (measured 2026-12-30: 100 ms, 2 s and 10 s all give 480 samples). On a PC the game has all to itself the
// recorder is late now and then; what it missed is gone, and Windows does not say so. Put one behind the other, all that
// followed came too early by that much, for the rest of the video. But each piece has the moment it was heard, by the
// clock of the PC: it goes there, and what was missed is a short hole.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace gta6d {

inline constexpr int kSoundRate = 48000;   // samples a second, all through (core/film_sound.h)

class SoundPackets {
 public:
  // `stereo`: room for `room` pairs of samples.
  SoundPackets(int16_t* stereo, size_t room) : out_(stereo), room_(room) {}

  // The next piece, `count` pairs (`data` null: silence). `at`: when its first one was heard, in seconds since the
  // recording began; `now`: when it was read. A Windows that says no moment, or one that cannot be, is not believed.
  void Add(const int16_t* data, uint32_t count, double at, double now) {
    const double length = static_cast<double>(count) / kSoundRate;
    const bool told = std::isfinite(at) && at <= now + 0.05 && now - at <= length + 0.5;
    if (!told) at = now - length;
    // Not every piece is on its moment to the sample: only what a missed piece makes is one missed.
    const int64_t least = told ? kSoundRate / 200 : kSoundRate / 20;
    const int64_t off = std::llround(at * kSoundRate) - static_cast<int64_t>(count_);
    if (count_ == 0 && off > 0) {
      Quiet(static_cast<size_t>(off));   // it began before the first piece
    } else if (off >= least) {
      ++holes_;
      missed_ += static_cast<double>(off) / kSoundRate;
      Fill(static_cast<size_t>(off));
      fresh_ = 0;
    } else if (off <= -least || (count_ == 0 && off < 0)) {   // from before what is there already
      const uint32_t skip = static_cast<uint32_t>(std::min<int64_t>(-off, count));
      if (data) data += size_t{2} * skip;
      count -= skip;
      if (count_ > 0) fresh_ = 0;
    }
    const size_t from = count_, take = std::min<size_t>(count, room_ - count_);
    if (take == 0) return;
    if (data) std::memcpy(out_ + 2 * from, data, take * 4);
    else std::memset(out_ + 2 * from, 0, take * 4);
    count_ += take;
    // In again softly after a hole: a sound that begins in the middle clicks.
    for (size_t i = from; i < count_ && fresh_ < kEdge; ++i, ++fresh_) {
      for (int c = 0; c < 2; ++c) out_[2 * i + c] = static_cast<int16_t>(out_[2 * i + c] * static_cast<int>(fresh_) / static_cast<int>(kEdge));
    }
  }

  size_t count() const { return count_; }
  int holes() const { return holes_; }
  double missed() const { return missed_; }   // seconds in them

 private:
  static constexpr size_t kEdge = kSoundRate / 400;         // 2.5 ms
  static constexpr size_t kRingsOut = kSoundRate / 25;      // 40 ms

  void Quiet(size_t more) {
    more = std::min(more, room_ - count_);
    std::memset(out_ + 2 * count_, 0, more * 4);
    count_ += more;
  }
  // A hole: what was heard last, backwards and dying away. An engine or the rain goes on through a piece missed, and
  // nothing clicks where it begins.
  void Fill(size_t more) {
    const size_t last = count_;
    Quiet(more);
    for (size_t i = last; i < count_ && i - last < kRingsOut && i - last < last; ++i) {
      const size_t from = last - 1 - (i - last);
      const int left = static_cast<int>(kRingsOut - (i - last));
      for (int c = 0; c < 2; ++c) out_[2 * i + c] = static_cast<int16_t>(out_[2 * from + c] * left / static_cast<int>(kRingsOut));
    }
  }

  int16_t* out_;
  size_t room_, count_ = 0;
  size_t fresh_ = kEdge;   // samples since the last hole
  int holes_ = 0;
  double missed_ = 0;
};

}  // namespace gta6d
