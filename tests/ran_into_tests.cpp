// Which vehicle one of a recording ran into (core/ran_into.h).
#include "core/ran_into.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

constexpr float kReach = 5.5f;   // two of 4.5 m, and kTouching

// `seconds` of a way along +x from `x`, 60 samples a second, `z` across, at speed_at(seconds) metres a second.
std::vector<BodySample> AWay(double seconds, float x, float z, const std::function<float(double)>& speed_at) {
  std::vector<BodySample> way;
  for (int i = 0; i <= static_cast<int>(seconds * 60); ++i) {
    BodySample sample;
    sample.seconds = i / 60.0;
    sample.place = {x, 2, z};
    way.push_back(sample);
    x += speed_at(sample.seconds) / 60.0f;
  }
  return way;
}

// 18.8 m/s, and from the second 2 on within a quarter of a second 6.2: as one was seen to lose it in a recording.
float RamsAtTwo(double seconds) { return seconds < 2 ? 18.8f : seconds > 2.25 ? 6.2f : 18.8f - static_cast<float>((seconds - 2) / 0.25) * 12.6f; }
const std::vector<BodySample>& TheirWay() {
  static const std::vector<BodySample> way = AWay(5, 0, 0, RamsAtTwo);
  return way;
}
constexpr float kThere = 18.8f * 2;   // where they are then

double Hit(const std::vector<BodySample>& way, const std::vector<BodySample>& other) { return HitAt(way, KnocksOf(way), other, kReach); }

void OneThatWaitsIsHit() {
  const std::vector<Knock> knocks = KnocksOf(TheirWay());
  CHECK(knocks.size() == 1 && knocks[0].from > 1.7 && knocks[0].from < 2.05 && knocks[0].until < 2.6);
  // It waits a length ahead and is pushed on at 8 m/s.
  const std::vector<BodySample> waits = AWay(5, kThere + 4.5f, 0, [](double seconds) { return seconds < 2 ? 0.0f : 8.0f; });
  const double at = Hit(TheirWay(), waits);
  CHECK(at > 1.7 && at < 2.5);
}

// Fails if one that has nothing to do with it is taken for the one that was hit.
void WhoIsOnlyThereIsNot() {
  const auto pushed = [](double seconds) { return seconds < 2 ? 0.0f : 8.0f; };
  CHECK(Hit(TheirWay(), AWay(5, kThere + 4.5f, 0, [](double) { return 0.0f; })) < 0);   // it stands on: a wall it was
  CHECK(Hit(TheirWay(), AWay(5, kThere - 34, 3, [](double) { return 17.0f; })) < 0);    // passed at the side
  CHECK(Hit(TheirWay(), AWay(5, kThere + 4.5f, 9, pushed)) < 0);                        // two lanes off
  CHECK(Hit(TheirWay(), {}) < 0);
  // The hardest braking, with one beside that drives off just then.
  const std::vector<BodySample> brakes = AWay(5, 0, 0, [](double seconds) { return seconds < 2 ? 18.0f : std::fmax(0.0f, 18.0f - static_cast<float>(seconds - 2) * 9.5f); });
  CHECK(KnocksOf(brakes).empty() && Hit(brakes, AWay(5, 36, 3, pushed)) < 0);
  CHECK(KnocksOf({}).empty() && KnocksOf({brakes.front()}).empty());
}

void WhoIsHitFromBehind() {
  const std::vector<BodySample> stands = AWay(5, 50, 0, [](double seconds) { return seconds < 3 ? 0.0f : 6.0f; });
  const std::vector<BodySample> comes = AWay(5, 9.5f, 0, [](double seconds) { return seconds < 3 ? 12.0f : 6.0f; });
  const double at = Hit(stands, comes);
  CHECK(at > 2.6 && at < 3.4);
}

// Fails if what was not seen is taken for a sudden change: where a recording has no samples, nothing is known of the speed.
void WhatWasNotSeenIsNoKnock() {
  std::vector<BodySample> way = AWay(5, 0, 0, [](double seconds) { return seconds < 2.5 ? 18.0f : 2.0f; });
  way.erase(std::remove_if(way.begin(), way.end(), [](const BodySample& one) { return one.seconds > 2 && one.seconds < 3; }), way.end());
  CHECK(SpeedThen(way, 2.5) < 0 && std::fabs(SpeedThen(way, 1) - 18) < 0.1f && std::fabs(SpeedThen(way, 4) - 2) < 0.1f);
  CHECK(KnocksOf(way).empty());
  CHECK(SpeedThen(way, -1) < 0 && SpeedThen(way, 9) < 0);
}

// The same while it is recorded, at 60 and at 20 ticks a second.
void ItIsKnownAtOnce() {
  for (const size_t each : {size_t{1}, size_t{3}}) {
    KnockWatch watch;
    double first = -1, last = -1;
    for (size_t i = 0; i < TheirWay().size(); i += each) {
      const BodySample& now = TheirWay()[i];
      watch.Add(now.seconds, now.place.data());
      if (!watch.Lately(now.seconds)) continue;
      if (first < 0) first = now.seconds;
      last = now.seconds;
    }
    CHECK(first > 2 && first < 2.3 && last > 2.5 && last < 3.2);
  }
  // Another vehicle, elsewhere: that is no knock.
  KnockWatch watch;
  const float here[3] = {0, 2, 0}, there[3] = {40, 2, 0};
  watch.Add(1.0, here);
  watch.Add(1.1, here);
  watch.Clear();
  for (int i = 0; i < 60; ++i) watch.Add(1.2 + i / 60.0, there);
  CHECK(!watch.Lately(2.2) && !watch.Lately(1.3));
}

}  // namespace

int main() {
  OneThatWaitsIsHit();
  WhoIsOnlyThereIsNot();
  WhoIsHitFromBehind();
  WhatWasNotSeenIsNoKnock();
  ItIsKnownAtOnce();
  return test::Finish("ran_into_tests");
}
