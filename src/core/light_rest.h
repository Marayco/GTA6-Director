#pragma once

// Whether the light of a picture rests, by what is seen of it: a video's first picture after a cut, and the first of all, is not
// taken before that.
//
// The game's picture goes to a new light in its own time, by the clock on the wall and whether the world stands or runs. Its
// exposure begins anew where it is told of the cut (core/cut_told.h): then a yard in the sun is right with the next pictures and a
// dark hall after three seconds. People who come out of the sun glow for two seconds more, whatever is told (measured 2026-12-28).
// So it is looked at four times a second, in small parts of the picture, for one person is a small part of it. A fixed wait was too
// long nearly always, and too short where the exposure was not told: then a picture stays white, or black, for as long as the world
// stands. That is told once more, once.
//
// Nothing here touches the game: plugin/director.cpp takes the pictures.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/cut_told.h"

namespace gta6d {

class LightRest {
 public:
  static constexpr uint32_t kAcross = 32, kDown = 18;   // the parts of a picture
  static constexpr double kApart = 0.25;       // seconds from one look to the next, and
  static constexpr uint64_t kFrames = 3;       // as many of the game's frames at least
  static constexpr double kMost = kLightComes; // seconds: then the video goes on as it is
  static constexpr float kShare = 0.015f;      // a part has changed by more than this share of what it was
  static constexpr float kLeast = 0.5f;        // ... and this (of 255): the picture is a little restless always
  static constexpr float kWhite = 245.0f;      // brighter, a part may be cut off at white: how far over that it is nobody sees,
  static constexpr double kWhiteFor = 1.0;     // so it is taken to change for as long after the light was begun,
  static constexpr float kWhiteLeast = 0.3f;   // and less than elsewhere is a change
  static constexpr float kCreeps = 0.2f;       // the whole picture going one way by this from look to look has not come to rest
  static constexpr int kCreepLooks = 3;
  static constexpr float kDark = 12.0f, kBright = 235.0f;   // a whole picture beyond these may be one whose light does not come

  enum class Now {
    Moves,       // look again
    TellAgain,   // have the light begin anew, then look again
    Rests,       // the picture may be taken
    Late,        // it may, too, for that was the longest
  };

  // `age`: seconds since the light was begun, at the first look.
  explicit LightRest(double age) : age_(age) {}

  // A look at `seconds` (any clock that goes forward): the brightness of the picture's parts (Parts), 0 to 255.
  Now Look(double seconds, const std::vector<float>& parts) {
    if (looks_ == 0) began_ = seconds;
    const double passed = seconds - began_;
    float sum = 0;
    for (const float part : parts) sum += part;
    const float mean = parts.empty() ? 0.0f : sum / static_cast<float>(parts.size()), step = mean - mean_;
    mean_ = mean;
    const bool moved = Moved(parts, age_ + passed);
    if (looks_ > 0) {
      const bool on = std::fabs(step) >= kCreeps;
      one_way_ = !on ? 0 : one_way_ > 0 && (step > 0) == up_ ? one_way_ + 1 : 1;
      up_ = step > 0;
    }
    const bool creeps = one_way_ > 0 && one_way_ >= std::min(looks_, kCreepLooks);
    const bool rests = looks_ > 0 && !moved && !creeps;
    before_ = parts;
    ++looks_;
    if (odd() && !told_again_ && (rests || passed >= kWhiteFor)) {
      told_again_ = true;
      looks_ = one_way_ = 0;
      age_ = 0;
      return Now::TellAgain;
    }
    if (rests) return Now::Rests;
    return passed >= kMost ? Now::Late : Now::Moves;
  }

  // Of the last look: the whole picture's brightness, and whether that is nearly all black or white.
  float mean() const { return mean_; }
  bool odd() const { return mean_ < kDark || mean_ > kBright; }

  // The brightness of the parts of a picture: 8 bits a channel, red, green, blue, `width` pixels to a row. Of a large one every
  // second or third pixel will do.
  static void Parts(const uint8_t* rgb, uint32_t width, uint32_t height, std::vector<float>* out) {
    out->assign(size_t{kAcross} * kDown, 0.0f);
    if (!rgb || width < kAcross || height < kDown) return;
    const uint32_t each = std::max(1u, width / 1920);
    for (uint32_t row = 0; row < kDown; ++row) {
      for (uint32_t column = 0; column < kAcross; ++column) {
        const uint32_t left = width * column / kAcross, right = width * (column + 1) / kAcross;
        const uint32_t top = height * row / kDown, bottom = height * (row + 1) / kDown;
        uint64_t red = 0, green = 0, blue = 0, count = 0;
        for (uint32_t y = top; y < bottom; y += each) {
          const uint8_t* pixel = rgb + (static_cast<size_t>(y) * width + left) * 3;
          for (uint32_t x = left; x < right; x += each, pixel += size_t{3} * each) {
            red += pixel[0];
            green += pixel[1];
            blue += pixel[2];
            ++count;
          }
        }
        (*out)[size_t{row} * kAcross + column] =
            static_cast<float>((0.21 * static_cast<double>(red) + 0.72 * static_cast<double>(green) + 0.07 * static_cast<double>(blue)) /
                               static_cast<double>(count));
      }
    }
  }

 private:
  bool Moved(const std::vector<float>& parts, double age) const {
    bool moved = looks_ > 0 && before_.size() != parts.size();
    for (size_t i = 0; i < parts.size() && !moved; ++i) {
      if (parts[i] > kWhite && age < kWhiteFor) return true;
      if (looks_ == 0) continue;
      const float most = std::max(parts[i], before_[i]) > kWhite ? kWhiteLeast : kShare * before_[i] + kLeast;
      moved = std::fabs(parts[i] - before_[i]) > most;
    }
    return moved;
  }

  double age_, began_ = 0;
  std::vector<float> before_;
  float mean_ = 0;
  int looks_ = 0;
  int one_way_ = 0;        // steps on end the whole picture went the same way
  bool up_ = false;
  bool told_again_ = false;
};

}  // namespace gta6d
