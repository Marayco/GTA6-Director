#include "core/mark_ground.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace gta6d {
namespace {

constexpr double kUnused = 10.0;      // seconds: a thing that is gone is forgotten
constexpr double kAnew = 5.0;         // one that stands still is looked under again
constexpr double kGoing = 0.4;        // ... and one that goes, as often as this at the most
constexpr double kGiveUp = 1.5;       // no answer: the scripts sleep
constexpr float kEase = 0.06f;
constexpr float kOver = 0.6f;         // looked for from this far over it, as an actor's feet are (core/cast.h kFloorReach)
constexpr float kUnder = 60.0f;
constexpr float kSteep = 0.7f;        // steeper it is a wall, a step or a table
constexpr float kOff = 0.35f;         // so far over the ground it does not stand on it
constexpr float kFoot = 0.1f;         // what stands is no farther than this from the ground beside it
constexpr float kStep = 0.04f;        // it rises to one side as it falls to the other, or it is a step, and a mark lies flat

float Flat(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[2] - b[2]); }

}  // namespace

void MarkGround::Clear() {
  all_.clear();
  asking_ = waits_ = 0;
}

void MarkGround::Next(double now) {
  passed_ = static_cast<float>(std::clamp(now - now_, 0.0, 0.25));
  now_ = now;
  for (auto it = all_.begin(); it != all_.end();) {
    it = now < it->second.used || now - it->second.used > kUnused ? all_.erase(it) : std::next(it);
  }
  if (asking_ != 0 && (all_.count(asking_) == 0 || now - asking_since_ > kGiveUp || now < asking_since_)) {
    const auto one = all_.find(asking_);
    if (one != all_.end()) one->second.told = now;   // the others first
    asking_ = 0;
  }
  if (asking_ == 0 && waits_ != 0) {
    asking_ = waits_;
    asking_since_ = now;
    reach_[0] = 0;   // where, it says itself
  }
  waits_ = 0;
}

void MarkGround::Solve(One* one) {
  one->slope[0] = one->slope[1] = one->bend[0] = one->bend[1] = 0;
  one->found = met_[0];
  if (own_) {
    one->found = false;
    for (int i = 1; i < kPlaces; ++i) one->found = one->found || (met_[i] && std::fabs(height_[i] - height_[0]) < kFoot + kSteep * reach_[(i - 1) / 2]);
  }
  if (!met_[0]) {
    one->over = 0;   // nothing under it: at its own height
    return;
  }
  for (int axis = 0; axis < 2; ++axis) {
    const int a = 1 + axis * 2, b = a + 1;
    const float up = height_[a] - height_[0], down = height_[b] - height_[0];
    const float reach = reach_[axis];
    if (!met_[a] || !met_[b] || std::fabs(up) > kSteep * reach || std::fabs(down) > kSteep * reach) continue;
    if (std::fabs(up + down) > kStep + 0.12f * reach) continue;
    one->slope[axis] = (up - down) / (2 * reach);
    one->bend[axis] = (up + down) / (2 * reach * reach);
  }
  one->over = height_[0] - place_[1];
}

GroundThere MarkGround::Under(int key, const float place[3], float heading, float side, float ahead, const Ask& ask, bool own) {
  One& one = all_[key];
  one.used = now_;
  if (asking_ == key) {
    if (reach_[0] <= 0) {
      std::copy(place, place + 3, place_);
      heading_ = heading;
      reach_[0] = std::max(0.2f, side);
      reach_[1] = std::max(0.2f, ahead);
      std::fill(known_, known_ + kPlaces, false);
      own_ = known_[0] = met_[0] = own;
      height_[0] = place[1];
      asked_ += own ? kPlaces - 1 : kPlaces;
    }
    const float s = std::sin(heading_), c = std::cos(heading_);
    const float way[2][2] = {{c * reach_[0], -s * reach_[0]}, {-s * reach_[1], -c * reach_[1]}};   // along x and z: to its right, ahead
    bool all = true;
    for (int i = 0; i < kPlaces; ++i) {
      if (known_[i]) continue;
      const int axis = (i - 1) / 2;
      const float to_there = i == 0 ? 0.0f : i % 2 ? 1.0f : -1.0f;
      const float x = place_[0] + way[axis][0] * to_there, z = place_[2] + way[axis][1] * to_there;
      const float over = i == 0 ? kOver : std::max(kOver, kSteep * reach_[axis]);
      const float from[3] = {x, place_[1] + over, z}, to[3] = {x, place_[1] - kUnder, z};
      known_[i] = ask(from, to, &height_[i], &met_[i]);
      all = all && known_[i];
    }
    if (all) {
      const bool first = !one.known;
      Solve(&one);
      one.known = true;
      one.told = now_;
      std::copy(place_, place_ + 3, one.place);
      one.heading = heading_;
      asking_ = 0;
      // One just come into the picture lies right at once if it was not drawn far from it.
      if (first && std::fabs(one.over) < 0.03f) one.shown_over = one.over;
    }
  } else {
    const bool gone_on = Flat(one.place, place) > 0.3f * std::min(side, ahead) || std::fabs(one.place[1] - place[1]) > 0.1f ||
                         std::cos(one.heading - heading) < 0.995f;
    if ((!one.known || now_ - one.told > (gone_on ? kGoing : kAnew)) && (waits_ == 0 || one.told < waits_told_)) {
      waits_ = key;
      waits_told_ = one.told;
    }
  }
  // A slope holds for the place it was found at and a little around it, and keeps its way when the thing turns there.
  const float away = one.known ? Flat(one.place, place) : 0, reach = std::max(side, ahead);
  const float holds = 1.0f - std::clamp((away - 2 * reach) / (2 * reach + 1.0f), 0.0f, 1.0f);
  const float turned = one.known ? heading - one.heading : 0, s = std::sin(turned), c = std::cos(turned);
  const float slope[2] = {(c * one.slope[0] + s * one.slope[1]) * holds, (c * one.slope[1] - s * one.slope[0]) * holds};
  const float ease = 1.0f - std::exp(-passed_ / kEase);
  float over = one.over;
  if (one.over < -kOff) {
    over += one.place[1] - place[1];
    one.shown_over -= place[1] - one.last;
  }
  one.last = place[1];
  one.shown_over += (over - one.shown_over) * ease;
  for (int i = 0; i < 2; ++i) {
    one.shown_slope[i] += (slope[i] - one.shown_slope[i]) * ease;
    one.shown_bend[i] += (one.bend[i] * holds * std::max(0.0f, 2 * c * c - 1) - one.shown_bend[i]) * ease;
  }
  GroundThere there;
  there.height = place[1] + one.shown_over;
  std::copy(one.shown_slope, one.shown_slope + 2, there.slope);
  std::copy(one.shown_bend, one.shown_bend + 2, there.bend);
  there.known = one.known;
  there.found = one.known && one.found;
  return there;
}

}  // namespace gta6d
