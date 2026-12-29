#pragma once

// While the game's physics have a body it is the ped itself that rises and leans, and the first bone of its skeleton stands
// upright in it. Once the body lies on its own the ped is upright again, higher up, and the first bone lies. A recording's
// people are put upright, turned by their heading alone (core/body_play.h): what a ped leaned goes into its first bone, as the
// game has it itself a moment later. Without it who falls stands stiffly in the ground until the game lets go of them.

#include <cstdint>
#include <string>

#include "core/body_channels.h"
#include "core/body_track.h"

namespace gta6d {

// Off: a limp body is recorded standing, as it was before.
inline constexpr bool kFoldTheLean = true;

// `heading`: what the recording turns the body by, radians. `turn`: the ped's own rise, lean and heading, as the game has them
// (its rotation order 2): of a limp one its heading is another than `heading`. `rest`: how the first bone rests, for a pose
// that has no value of it. False, and nothing changed, when `turn` cannot be one.
bool FoldTheLean(float heading, const float turn[3], const RestBone& rest, BodyBone* first);

// Which of the two the game's own places of some bones speak for. The body stands at `place`, turned by `heading` (the film's
// axes); `is`: where the game says a bone is; `upright` and `folded`: where the pose has it within the body, without the lean
// and with it (BoneWithin).
class LeanCheck {
 public:
  void Add(const float place[3], float heading, const float is[3], const float upright[3], const float folded[3]);
  // Metres the bones are off at the mean; below 0: nothing was compared.
  float upright_off() const { return count_ > 0 ? static_cast<float>(upright_ / count_) : -1.0f; }
  float folded_off() const { return count_ > 0 ? static_cast<float>(folded_ / count_) : -1.0f; }
  // Whether the lean is to be folded: only where the game's places fit it as well as the pose without it, or better. With
  // nothing to compare, as of an animal whose skeleton has no such bones, a `limp` body's is: in every fall that was looked at
  // the first bone stood upright as long as the body was limp, so what leaned was the ped.
  bool Folds(bool limp) const { return count_ > 0 ? folded_ <= upright_ + kLeanWithin * count_ : limp; }
  static constexpr float kLeanWithin = 0.02f;   // metres: of one who stands upright the two are the same

 private:
  double upright_ = 0, folded_ = 0;
  int count_ = 0;
};

// What became of the poses that were looked at so, for the log.
struct LeanCount {
  uint64_t folded = 0, stand = 0;
  uint64_t not_compared = 0;                // of both: the game told the place of none of the bones
  double folded_off = 0, upright_off = 0;   // metres, over those that were compared
  void Add(bool folds, const LeanCheck& check);
  std::string Text() const;                 // empty: there were none
};

}  // namespace gta6d
