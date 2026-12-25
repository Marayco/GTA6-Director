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
    reach_ = 0;   // where, it says itself
  }
  waits_ = 0;
}

void MarkGround::Solve(One* one) {
  float low = height_[0];
  int side = 0;
  one->slope[0] = one->slope[1] = 0;
  one->found = met_[0];
  if (own_) {
    one->found = false;
    for (int i = 1; i < kPlaces; ++i) one->found = one->found || (met_[i] && std::fabs(height_[i] - height_[0]) < kFoot + kSteep * reach_);
  }
  if (!met_[0]) {
    one->over = 0;   // nothing under it: at its own height
    return;
  }
  for (int axis = 0; axis < 2; ++axis) {
    const int a = 1 + axis * 2, b = a + 1;
    const float up = height_[a] - height_[0], down = height_[b] - height_[0];
    if (!met_[a] || !met_[b] || std::fabs(up) > kSteep * reach_ || std::fabs(down) > kSteep * reach_) continue;
    if (std::fabs(up + down) > kStep + 0.12f * reach_) continue;
    one->slope[axis] = (up - down) / (2 * reach_);
    low += (up + down) * 0.5f;
    ++side;
  }
  // The plane through all of them: in the middle of a hump a long mark would cut into its sides.
  one->over = (side ? height_[0] + (low - height_[0]) / static_cast<float>(side) * 0.5f : height_[0]) - place_[1];
}

GroundThere MarkGround::Under(int key, const float place[3], float reach, const Ask& ask, bool own) {
  One& one = all_[key];
  one.used = now_;
  if (asking_ == key) {
    if (reach_ <= 0) {
      std::copy(place, place + 3, place_);
      reach_ = std::max(0.2f, reach);
      std::fill(known_, known_ + kPlaces, false);
      own_ = known_[0] = met_[0] = own;
      height_[0] = place[1];
      asked_ += own ? kPlaces - 1 : kPlaces;
    }
    static constexpr float kAround[kPlaces][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    bool all = true;
    for (int i = 0; i < kPlaces; ++i) {
      if (known_[i]) continue;
      const float x = place_[0] + kAround[i][0] * reach_, z = place_[2] + kAround[i][1] * reach_;
      const float over = i == 0 ? kOver : std::max(kOver, kSteep * reach_);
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
      asking_ = 0;
      // One just come into the picture lies right at once if it was not drawn far from it.
      if (first && std::fabs(one.over) < 0.03f) one.shown_over = one.over;
    }
  } else {
    const bool gone_on = Flat(one.place, place) > 0.3f * reach || std::fabs(one.place[1] - place[1]) > 0.1f;
    if ((!one.known || now_ - one.told > (gone_on ? kGoing : kAnew)) && (waits_ == 0 || one.told < waits_told_)) {
      waits_ = key;
      waits_told_ = one.told;
    }
  }
  // A slope holds for the place it was found at and a little around it.
  const float away = one.known ? Flat(one.place, place) : 0;
  const float holds = 1.0f - std::clamp((away - 2 * reach) / (2 * reach + 1.0f), 0.0f, 1.0f);
  const float ease = 1.0f - std::exp(-passed_ / kEase);
  one.shown_over += (one.over - one.shown_over) * ease;
  for (int i = 0; i < 2; ++i) one.shown_slope[i] += (one.slope[i] * holds - one.shown_slope[i]) * ease;
  return {place[1] + one.shown_over, {one.shown_slope[0], one.shown_slope[1]}, one.known, one.known && one.found};
}

}  // namespace gta6d
