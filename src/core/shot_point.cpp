#include "core/shot_point.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "core/ride.h"

namespace gta6d {
namespace {

// Which of an actor's walks it is in at `frame`, or was in last; -1 before them all.
int WalkBy(const std::vector<Walk>& walks, int frame) {
  int on = -1;
  for (size_t i = 0; i < walks.size() && walks[i].start <= frame; ++i) on = static_cast<int>(i);
  return on;
}

// Whether the take `one` was recorded after `other`, by their names: "Recording 10" after "Recording 9", and "Take 1", which needs a
// film to be recorded in, after a recording.
bool Later(const std::string& one, const std::string& other) {
  const int kind = one.compare(0, 1, other, 0, 1);
  if (kind != 0) return kind > 0;
  return one.size() != other.size() ? one.size() > other.size() : one > other;
}

// How far beside a body with its chest at `chest` the line from `hand` along `way` (a metre long) goes, and how far on that is.
float Beside(const float hand[3], const float way[3], const float chest[3], float* on) {
  const float x = chest[0] - hand[0], z = chest[2] - hand[2], up = chest[1] - hand[1];
  const float flat = way[0] * way[0] + way[2] * way[2];
  const float there = flat > 1e-4f ? std::max(0.0f, (x * way[0] + z * way[2]) / flat) : 0.0f;
  const float y = std::clamp(way[1] * there, up - kFeetUnderTheChest, up + kHeadOverTheChest);
  *on = std::max(0.0f, x * way[0] + y * way[1] + z * way[2]);
  return std::hypot(x - way[0] * *on, y - way[1] * *on, z - way[2] * *on);
}

}  // namespace

bool WentTo(const Item& by, const GunShot& shot, const Item& whom, const std::vector<WalkBlock>& blocks, float went[3], bool* moved) {
  *moved = false;
  if (shot.at[0] == 0 && shot.at[1] == 0 && shot.at[2] == 0) return false;
  for (const Ride& ride : RidesOf(whom)) {
    if (shot.frame >= ride.from && (ride.until < 0 || shot.frame < ride.until)) return false;
  }
  const int on = WalkBy(whom.walks, shot.frame);
  if (on < 0 || on >= static_cast<int>(blocks.size()) || !IsTake(whom.walks[static_cast<size_t>(on)])) return false;
  const Walk& walk = whom.walks[static_cast<size_t>(on)];
  std::copy_n(shot.at, 3, went);
  // Who fires in a seat before their first walk is of the same recording as that.
  const size_t from = static_cast<size_t>(std::max(0, WalkBy(by.walks, shot.frame)));
  if (from < by.walks.size() && IsTake(by.walks[from]) && by.walks[from].name != walk.name) {
    *moved = whom.dies_at < 0 || whom.dies_at >= shot.frame;
    return !Later(walk.name, by.walks[from].name);
  }
  // As a key of the take it goes where the take's own places go.
  BodyKey at = walk.take.front();
  at.seconds += 1.0f;
  at.place = {shot.at[0], shot.at[1], shot.at[2]};
  const WalkBlock& block = blocks[static_cast<size_t>(on)];
  const OnPath now = TakeAt({walk.take.front(), at}, block.from, block.from_heading, at.seconds);
  std::copy_n(now.position.data(), 3, went);
  return true;
}

void ShotGoes(const float hand[3], const float went[3], bool moved, bool kills, float to[3]) {
  float way[3] = {went[0] - hand[0], went[1] - hand[1], went[2] - hand[2]};
  const float far_off = std::hypot(way[0], way[1], way[2]);
  if (!(far_off >= kLeastFromTheHand)) return;
  for (float& part : way) part /= far_off;
  if ((to[0] - hand[0]) * way[0] + (to[1] - hand[1]) * way[1] + (to[2] - hand[2]) * way[2] <= 0) return;
  float on = 0;
  const float beside = Beside(hand, way, to, &on);
  if (beside > (kills ? kMeetsTheBody : kFarthestBeside)) return;
  const float before = (on - far_off) / far_off;
  if (beside > kMeetsTheBody && before > kWellBefore && beside <= kMeetsTheBody + kCameraBesideTheHand * before) return;
  if (moved && beside > kBesideThemNow && std::fabs(on - far_off) <= kFarthestBeside) return;
  const float goes = (beside <= kMeetsTheBody ? std::max(far_off, on) : far_off) + kShotGoesOn;
  for (int i = 0; i < 3; ++i) to[i] = hand[i] + way[i] * goes;
}

}  // namespace gta6d
