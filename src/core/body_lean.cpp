#include "core/body_lean.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/turn_quat.h"

namespace gta6d {

namespace {

constexpr float kMostTurn = 6.3f;      // radians: more is no turn of the game's
constexpr double kLeastTurn = 1e-6;    // of a bone's turn, squared: one of nothing but zeros

// Where a bone at `within` of a body is, in the film's axes: within a body x is to the right, y ahead and z up.
void Placed(const float place[3], float heading, const float within[3], float out[3]) {
  const float s = std::sin(heading), c = std::cos(heading);
  out[0] = place[0] + c * within[0] - s * within[1];
  out[1] = place[1] + within[2];
  out[2] = place[2] - s * within[0] - c * within[1];
}

float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

}  // namespace

bool FoldTheLean(float heading, const float turn[3], const RestBone& rest, BodyBone* first) {
  if (!std::isfinite(heading)) return false;
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(turn[i]) || std::fabs(turn[i]) > kMostTurn) return false;
  }
  const float* had = first->turn_is == BodyIs::Value ? first->turn : rest.turn;
  const float* at = first->place_is == BodyIs::Value ? first->place : rest.place;
  double length = 0;
  for (int i = 0; i < 4; ++i) length += static_cast<double>(had[i]) * had[i];
  if (!(length > kLeastTurn) || !std::isfinite(length) || !std::isfinite(at[0] + at[1] + at[2])) return false;
  const float back[3] = {0, 0, -heading};
  const TurnQuat lean = TurnQuatOf(back) * TurnQuatOf(turn);
  const TurnQuat turned = lean * TurnQuat{had[0], had[1], had[2], had[3]};
  const TurnQuat moved = lean * TurnQuat{at[0], at[1], at[2], 0} * TurnQuat{-lean.x, -lean.y, -lean.z, lean.w};
  const float to[4] = {static_cast<float>(turned.x), static_cast<float>(turned.y), static_cast<float>(turned.z),
                       static_cast<float>(turned.w)};
  const float place[3] = {static_cast<float>(moved.x), static_cast<float>(moved.y), static_cast<float>(moved.z)};
  std::memcpy(first->turn, to, sizeof to);
  std::memcpy(first->place, place, sizeof place);
  first->turn_is = first->place_is = BodyIs::Value;
  return true;
}

void LeanCheck::Add(const float place[3], float heading, const float is[3], const float upright[3], const float folded[3]) {
  float at[2][3];
  Placed(place, heading, upright, at[0]);
  Placed(place, heading, folded, at[1]);
  const float without = Apart(at[0], is), with = Apart(at[1], is);
  if (!std::isfinite(without) || !std::isfinite(with)) return;
  upright_ += without;
  folded_ += with;
  ++count_;
}

void LeanCount::Add(bool folds, const LeanCheck& check) {
  ++(folds ? folded : stand);
  if (check.folded_off() < 0) {
    ++not_compared;
    return;
  }
  folded_off += check.folded_off();
  upright_off += check.upright_off();
}

std::string LeanCount::Text() const {
  if (folded + stand == 0) return {};
  char text[160];
  std::snprintf(text, sizeof text, "%llu poses of limp bodies lean as their peds did, %llu stand", static_cast<unsigned long long>(folded),
                static_cast<unsigned long long>(stand));
  std::string out = text;
  if (const uint64_t compared = folded + stand - std::min(not_compared, folded + stand); compared > 0) {
    const double each = static_cast<double>(compared);
    std::snprintf(text, sizeof text, "; head and feet are %.3f m from the game's with the lean and %.3f m without", folded_off / each,
                  upright_off / each);
    out += text;
  }
  if (not_compared > 0) {
    std::snprintf(text, sizeof text, "; %llu of them could not be compared", static_cast<unsigned long long>(not_compared));
    out += text;
  }
  return out;
}

}  // namespace gta6d
