// Unit tests for core/thing_ways.h: thinning, interpolation, shortest-path quaternion slerp,
// stays-visible behavior, visibility gaps, staging window selection, shifting, trimming, and memory accounting.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "check.h"
#include "core/thing_ways.h"

using namespace gta6d;

namespace {

constexpr double kPi = 3.14159265358979323846;

ThingWayKey Key(float t, float x, float y = 0.0f, float z = 0.0f, double yaw_deg = 0.0, bool shown = true) {
  ThingWayKey k;
  k.t = t;
  k.at[0] = x;
  k.at[1] = y;
  k.at[2] = z;
  const double half = yaw_deg * kPi / 360.0;
  k.turn[0] = 0.0f;
  k.turn[1] = 0.0f;
  k.turn[2] = static_cast<float>(std::sin(half));
  k.turn[3] = static_cast<float>(std::cos(half));
  k.shown = shown;
  return k;
}

float Dist3(const float a[3], const float b[3]) {
  return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

double QuatAngleDeg(const float a[4], const float b[4]) {
  double dot = std::fabs(static_cast<double>(a[0]) * b[0] + static_cast<double>(a[1]) * b[1] +
                         static_cast<double>(a[2]) * b[2] + static_cast<double>(a[3]) * b[3]);
  if (dot > 1.0) dot = 1.0;
  return 2.0 * std::acos(dot) * (180.0 / kPi);
}

void ThinningBasicsAndTolerances() {
  // Empty, 1-key, and 2-key inputs are returned unchanged.
  CHECK(ThinThingWay({}).empty());
  const std::vector<ThingWayKey> single = {Key(0.5f, 1.0f, 2.0f, 3.0f)};
  CHECK(ThinThingWay(single) == single);
  const std::vector<ThingWayKey> pair = {Key(0.0f, 0.0f), Key(1.0f, 0.001f)};
  CHECK(ThinThingWay(pair) == pair);

  // Stationary noise within 1 cm & 2 deg drops all intermediate points while keeping first and last.
  std::vector<ThingWayKey> jitter;
  for (int i = 0; i <= 50; ++i) {
    const float t = static_cast<float>(i) * 0.1f;
    const float dx = (i == 0 || i == 50) ? 0.0f : (i % 2 == 0 ? 0.004f : -0.004f);
    const double dyaw = (i == 0 || i == 50) ? 0.0 : (i % 2 == 0 ? 1.2 : -1.2);
    jitter.push_back(Key(t, dx, 0.0f, 0.0f, dyaw, true));
  }
  const std::vector<ThingWayKey> thinned_jitter = ThinThingWay(jitter);
  CHECK(thinned_jitter.size() == 2);
  CHECK(thinned_jitter.front() == jitter.front());
  CHECK(thinned_jitter.back() == jitter.back());

  // Linear elevator motion (smooth constant velocity) thins down to endpoints.
  std::vector<ThingWayKey> linear;
  for (int i = 0; i <= 200; ++i) {
    const float t = static_cast<float>(i) / 60.0f;
    linear.push_back(Key(t, 0.0f, t * 3.0f, 0.0f, 0.0, true));
  }
  const std::vector<ThingWayKey> thinned_linear = ThinThingWay(linear);
  CHECK(thinned_linear.size() == 2);
  CHECK(thinned_linear.front().t == 0.0f && thinned_linear.back().t == linear.back().t);

  // Midpoint deviation > 1 cm is kept; <= 1 cm is dropped.
  const std::vector<ThingWayKey> bump_big = {Key(0.0f, 0.0f), Key(1.0f, 0.05f), Key(2.0f, 0.0f)};
  CHECK(ThinThingWay(bump_big).size() == 3);
  const std::vector<ThingWayKey> bump_small = {Key(0.0f, 0.0f), Key(1.0f, 0.005f), Key(2.0f, 0.0f)};
  CHECK(ThinThingWay(bump_small).size() == 2);

  // Midpoint rotation > 2 deg is kept; <= 2 deg is dropped.
  const std::vector<ThingWayKey> rot_big = {Key(0.0f, 0.0f, 0.0f, 0.0f, 0.0), Key(1.0f, 0.0f, 0.0f, 0.0f, 5.0),
                                            Key(2.0f, 0.0f, 0.0f, 0.0f, 0.0)};
  CHECK(ThinThingWay(rot_big).size() == 3);
  const std::vector<ThingWayKey> rot_small = {Key(0.0f, 0.0f, 0.0f, 0.0f, 0.0), Key(1.0f, 0.0f, 0.0f, 0.0f, 1.5),
                                              Key(2.0f, 0.0f, 0.0f, 0.0f, 0.0)};
  CHECK(ThinThingWay(rot_small).size() == 2);

  // Visibility transitions are preserved, while long hidden runs collapse cleanly.
  std::vector<ThingWayKey> with_gap;
  with_gap.push_back(Key(0.0f, 0.0f, 0.0f, 0.0f, 0.0, true));
  with_gap.push_back(Key(1.0f, 5.0f, 0.0f, 0.0f, 0.0, true));
  for (int i = 0; i < 20; ++i) {
    with_gap.push_back(Key(1.1f + static_cast<float>(i) * 0.1f, 5.0f, 0.0f, 0.0f, 0.0, false));
  }
  with_gap.push_back(Key(4.0f, 10.0f, 0.0f, 0.0f, 0.0, true));
  with_gap.push_back(Key(5.0f, 15.0f, 0.0f, 0.0f, 0.0, true));
  const std::vector<ThingWayKey> thinned_gap = ThinThingWay(with_gap);
  CHECK(thinned_gap.size() == 5);
  CHECK(thinned_gap[0].shown && thinned_gap[1].shown && !thinned_gap[2].shown && thinned_gap[3].shown && thinned_gap[4].shown);
  CHECK(thinned_gap.front() == with_gap.front() && thinned_gap.back() == with_gap.back());
}

void ThinningCapsAt300Keys() {
  // Dense high-frequency curve that would exceed 300 keys at 1 cm / 2 deg tolerance.
  std::vector<ThingWayKey> wavy;
  for (int i = 0; i <= 1200; ++i) {
    const float t = static_cast<float>(i) * 0.05f;
    const float x = static_cast<float>(std::sin(t * 2.5)) * 2.0f;
    const float y = static_cast<float>(std::cos(t * 3.1)) * 2.0f;
    wavy.push_back(Key(t, x, y, 0.0f, static_cast<double>(i % 90) * 4.0, true));
  }
  const std::vector<ThingWayKey> thinned = ThinThingWay(wavy);
  CHECK(thinned.size() <= kThingWayMaxKeys);
  CHECK(thinned.size() > 10);
  CHECK(thinned.front() == wavy.front());
  CHECK(thinned.back() == wavy.back());

  // Pathological > 300 visibility flips still cap at 300 keys and preserve endpoints.
  std::vector<ThingWayKey> blink;
  for (int i = 0; i < 450; ++i) {
    blink.push_back(Key(static_cast<float>(i) * 0.1f, static_cast<float>(i), 0.0f, 0.0f, 0.0, (i % 2) == 0));
  }
  const std::vector<ThingWayKey> thinned_blink = ThinThingWay(blink);
  CHECK(thinned_blink.size() <= kThingWayMaxKeys);
  CHECK(thinned_blink.front() == blink.front());
  CHECK(thinned_blink.back() == blink.back());
}

void InterpolationAndShortestPathQuat() {
  ThingWay way;
  way.frame = 60;   // starts at 1.0 s at 60 fps
  way.model = 0x123456789ABCDEF0ull;
  way.kind = kThingWayElevatorCab;
  way.tag = 7;
  way.keys = {Key(0.0f, 10.0f, 20.0f, 30.0f, 170.0), Key(2.0f, 20.0f, 40.0f, 60.0f, -170.0)};

  // Negate second quaternion (same orientation, opposite hemisphere) to force shortest-path flip.
  for (int i = 0; i < 4; ++i) way.keys[1].turn[i] = -way.keys[1].turn[i];

  float at[3] = {};
  float turn[4] = {};

  // Empty way returns false.
  CHECK(!ThingWayAt(ThingWay{}, 60, 0.0, at, turn));
  // Before first key (moment < 60) returns false.
  CHECK(!ThingWayAt(way, 60, 59.0, at, turn));
  // Exact start key.
  CHECK(ThingWayAt(way, 60, 60.0, at, turn));
  CHECK(Dist3(at, way.keys[0].at) < 1e-5f);
  CHECK(QuatAngleDeg(turn, way.keys[0].turn) < 1e-3);

  // Midpoint (moment = 120 -> local_t = 1.0 s, share = 0.5):
  // Position halfway to (15, 30, 45); shortest-path yaw from +170 deg to -170 deg passes through 180 deg!
  CHECK(ThingWayAt(way, 60, 120.0, at, turn));
  const float expected_mid[3] = {15.0f, 30.0f, 45.0f};
  CHECK(Dist3(at, expected_mid) < 1e-4f);
  const ThingWayKey expected_rot = Key(1.0f, 0.0f, 0.0f, 0.0f, 180.0);
  CHECK(QuatAngleDeg(turn, expected_rot.turn) < 0.05);
  const double norm = std::sqrt(static_cast<double>(turn[0]) * turn[0] + static_cast<double>(turn[1]) * turn[1] +
                                static_cast<double>(turn[2]) * turn[2] + static_cast<double>(turn[3]) * turn[3]);
  CHECK(std::fabs(norm - 1.0) < 1e-5);

  // Exact end key (moment = 180 -> local_t = 2.0 s).
  CHECK(ThingWayAt(way, 60, 180.0, at, turn));
  CHECK(Dist3(at, way.keys[1].at) < 1e-5f);
  CHECK(QuatAngleDeg(turn, way.keys[1].turn) < 1e-3);

  // Null outputs are handled safely.
  CHECK(ThingWayAt(way, 60, 120.0, nullptr, nullptr));

  // Zero / degenerate quaternion normalizes cleanly to identity without NaN.
  ThingWay degen;
  degen.keys = {Key(0.0f, 0.0f)};
  degen.keys[0].turn[0] = degen.keys[0].turn[1] = degen.keys[0].turn[2] = degen.keys[0].turn[3] = 0.0f;
  CHECK(ThingWayAt(degen, 60, 0.0, at, turn));
  CHECK(turn[0] == 0.0f && turn[1] == 0.0f && turn[2] == 0.0f && turn[3] == 1.0f);
}

void StaysAndVisibilityGaps() {
  ThingWay way;
  way.frame = 0;
  way.stays = false;
  way.keys = {
      Key(0.0f, 0.0f, 0.0f, 0.0f, 0.0, true),
      Key(1.0f, 4.0f, 0.0f, 0.0f, 0.0, true),
      Key(2.0f, 99.0f, 0.0f, 0.0f, 0.0, false),   // disappears; hidden coords should not pull interpolation
      Key(4.0f, 10.0f, 0.0f, 0.0f, 0.0, true),
      Key(5.0f, 12.0f, 0.0f, 0.0f, 0.0, true),
  };

  float at[3] = {};
  float turn[4] = {};

  // Visible on [0, 1]: interpolates from 0 to 4.
  CHECK(ThingWayAt(way, 60, 30.0, at, turn));
  CHECK(std::fabs(at[0] - 2.0f) < 1e-4f);

  // Between visible key at t=1 and hidden key at t=2: holds t=1 pose (x=4), does NOT drift toward x=99.
  CHECK(ThingWayAt(way, 60, 90.0, at, turn));
  CHECK(std::fabs(at[0] - 4.0f) < 1e-4f);

  // Inside visibility gap [2, 4): returns false.
  CHECK(!ThingWayAt(way, 60, 120.0, at, turn));
  CHECK(!ThingWayAt(way, 60, 180.0, at, turn));
  CHECK(!ThingWayAt(way, 60, 239.0, at, turn));

  // Reappears at t=4 (frame 240) and interpolates to t=5 (frame 300).
  CHECK(ThingWayAt(way, 60, 240.0, at, turn) && std::fabs(at[0] - 10.0f) < 1e-4f);
  CHECK(ThingWayAt(way, 60, 270.0, at, turn) && std::fabs(at[0] - 11.0f) < 1e-4f);

  // After last key: false when stays == false, true at final pose when stays == true.
  CHECK(!ThingWayAt(way, 60, 301.0, at, turn));
  way.stays = true;
  CHECK(ThingWayAt(way, 60, 301.0, at, turn) && std::fabs(at[0] - 12.0f) < 1e-4f);
  CHECK(ThingWayAt(way, 60, 60000.0, at, turn) && std::fabs(at[0] - 12.0f) < 1e-4f);

  // If final key has shown == false, stays == true still returns false after the last key.
  way.keys.push_back(Key(6.0f, 12.0f, 0.0f, 0.0f, 0.0, false));
  CHECK(!ThingWayAt(way, 60, 360.0, at, turn));
  CHECK(!ThingWayAt(way, 60, 600.0, at, turn));
}

void WindowSelectionPriorityAndCaps() {
  const int fps = 60;
  const float camera[3] = {0.0f, 0.0f, 0.0f};
  const double moment = 600.0;   // 10.0 s

  std::vector<ThingWay> ways;
  const auto add = [&](int frame, float duration, float dist_x, bool stays = false) {
    ThingWay w;
    w.frame = frame;
    w.model = 0x1000u + ways.size();
    w.stays = stays;
    w.keys = {Key(0.0f, dist_x), Key(duration, dist_x)};
    ways.push_back(w);
  };

  add(600, 2.0f, 50.0f);           // [0] visible now, 50 m
  add(600, 2.0f, 10.0f);           // [1] visible now, 10 m (nearest visible)
  add(600 + 120, 2.0f, 2.0f);      // [2] starts in +2.0 s (within -3s lead), standby, 2 m (nearer than visible!)
  add(600 + 240, 2.0f, 1.0f);      // [3] starts in +4.0 s (outside -3s lead) -> excluded
  add(600 - 480, 2.0f, 5.0f);      // [4] ran 2..4 s -> ended 6.0 s ago (within +8s trail), standby, 5 m
  add(600 - 660, 2.0f, 5.0f);      // [5] ran -1..1 s -> ended 9.0 s ago (outside +8s trail) -> excluded
  add(600 - 660, 2.0f, 30.0f, true);  // [6] ended 9.0 s ago, stays == true -> visible now, 30 m!
  add(600, 2.0f, 250.5f);          // [7] visible now, > 250 m -> excluded by distance cap
  add(600, 2.0f, 250.0f);          // [8] visible now, exactly 250 m -> included

  const std::vector<size_t> wanted = ThingWaysWanted(ways, fps, moment, camera, 24);
  // Expected visible-now nearest-first: [1] (10m), [6] (30m), [0] (50m), [8] (250m)
  // Followed by standby nearest-first:  [2] (2m), [4] (5m)
  const std::vector<size_t> expected = {1, 6, 0, 8, 2, 4};
  CHECK(wanted == expected);

  // max_active cap keeps highest-priority (visible-now nearest-first) subset.
  const std::vector<size_t> capped = ThingWaysWanted(ways, fps, moment, camera, 3);
  const std::vector<size_t> expected_cap = {1, 6, 0};
  CHECK(capped == expected_cap);
  CHECK(ThingWaysWanted(ways, fps, moment, camera, 0).empty());

  // The default cap, with more ways than that about.
  std::vector<ThingWay> crowd;
  constexpr int kCrowd = static_cast<int>(kThingWaysMaxActive) + 16;
  for (int i = 0; i < kCrowd; ++i) {
    ThingWay w;
    w.frame = 600;
    w.keys = {Key(0.0f, static_cast<float>(kCrowd - i)), Key(5.0f, static_cast<float>(kCrowd - i))};
    crowd.push_back(w);
  }
  const std::vector<size_t> top = ThingWaysWanted(crowd, fps, moment, camera);
  CHECK(top.size() == kThingWaysMaxActive);
  CHECK(top.front() == static_cast<size_t>(kCrowd - 1) && top.back() == 16);   // the nearest one, and the last there is room for
}

// Where a scene cuts, its things stand elsewhere in the next row: they stay until then and do not glide there.
void AThingCutsWithItsScene() {
  ThingWay chair;
  for (int i = 0; i <= 20; ++i) {
    const bool after = i >= 10;
    chair.keys.push_back(Key(0.05f * static_cast<float>(i), after ? 1.4f : 0.0f, 0, 0, after ? 70.0 : 0.0));
  }
  ThingWay turned = chair, thin;
  for (ThingWayKey& key : turned.keys) key.at[0] = 0;   // only turned on the spot
  thin.keys = ThinThingWay(chair.keys);
  for (const ThingWay& way : {chair, turned, thin}) {
    for (double frame = 0; frame <= 60; frame += 0.25) {
      float at[3] = {}, turn[4] = {};
      CHECK(ThingWayAt(way, 60, frame, at, turn));
      const ThingWayKey& is = frame / 60 >= static_cast<double>(0.05f * 10.0f) ? way.keys.back() : way.keys.front();
      CHECK(Dist3(at, is.at) < 1e-3f);
      CHECK(QuatAngleDeg(turn, is.turn) < 0.1);
    }
  }
  // What is carried, thrown or set going goes on as smoothly as it was seen.
  ThingWay thrown;
  for (int i = 0; i <= 20; ++i) thrown.keys.push_back(Key(0.05f * static_cast<float>(i), i < 5 ? 0.0f : 0.4f * static_cast<float>(i - 4), 0, 0, i < 5 ? 0.0 : 15.0 * (i - 4)));
  float at[3] = {}, turn[4] = {};
  CHECK(ThingWayAt(thrown, 60, 60 * 0.225, at, turn));   // half-way through its first step
  CHECK(std::fabs(at[0] - 0.2f) < 1e-3f);
  CHECK(ThingWayAt(thrown, 60, 60 * 0.525, at, turn));
  CHECK(std::fabs(at[0] - 0.4f * 6.5f) < 1e-3f);
}

void WhatIsNearIsKept() {
  std::vector<ThingWayWeight> ways;
  for (int i = 0; i < 300; ++i) ways.push_back({false, i % 2 == 0, 60.0f - 0.1f * static_cast<float>(i)});   // luggage far off, much of it carried
  ways.push_back({false, false, 1.5f});   // the vault's door, that never moved
  ways.push_back({true, true, 120.0f});   // a cab
  const std::vector<size_t> kept = ThingWaysToKeep(ways, 64);
  CHECK(kept.size() == 64);
  CHECK(std::is_sorted(kept.begin(), kept.end()));
  CHECK(std::count(kept.begin(), kept.end(), size_t{300}) == 1);
  CHECK(std::count(kept.begin(), kept.end(), size_t{301}) == 1);
  CHECK(std::count(kept.begin(), kept.end(), size_t{0}) == 0);
  CHECK(ThingWaysToKeep(ways).size() == kThingWaysMostKept);
  ways.resize(10);
  CHECK(ThingWaysToKeep(ways).size() == 10);

  // What an explosion brought down far above everybody has a room of its own, the nearest to it first, and takes little of the others'.
  ways.clear();
  for (int i = 0; i < 300; ++i) ways.push_back({false, true, 2.0f});
  for (int i = 0; i < 40; ++i) ways.push_back({false, i != 0, 40.0f, 2.0f + 0.1f * static_cast<float>(i)});
  ways.push_back({false, true, 40.0f, 15.5f});
  const std::vector<size_t> with = ThingWaysToKeep(ways);
  CHECK(with.size() == kThingWaysMostKept && std::count_if(with.begin(), with.end(), [](size_t i) { return i >= 300; }) == 16);
  CHECK(std::count(with.begin(), with.end(), size_t{300}) == 0 && with.back() == 316);   // it stood still
}

// What gets no way beside somebody is told in one line: how many of which kind, each thing once, and the nearest of each by model.
void WhatIsLeftOutIsTold() {
  ThingWaysLeft left;
  CHECK(left.Text().empty());
  for (int look = 0; look < 5; ++look) {
    for (uint32_t i = 0; i < 6; ++i) left.Add(i, 0xAB00 + i, ThingWayLeft::Fastened, 1.4f - 0.1f * static_cast<float>(i));
    left.Add(50, 0xC2FC5F276A7AC865ull, ThingWayLeft::OfTheMap, 0.4f);
  }
  const std::string text = left.Text();
  CHECK(text == "1 of the map (0xC2FC5F276A7AC865), 6 fastened (0x000000000000AB05 0x000000000000AB04 0x000000000000AB03)");
  left.Clear();
  CHECK(left.Text().empty());
}

void ShiftAndTrimAndBytes() {
  const int fps = 60;
  std::vector<ThingWay> ways;

  // [0] frames [0, 60], stays=false -> completely before [120, 300), dropped by trim
  ThingWay before;
  before.frame = 0;
  before.keys = {Key(0.0f, 1.0f), Key(1.0f, 2.0f)};
  ways.push_back(before);

  // [1] frames [0, 60], stays=true -> stays visible into [120, 300), kept with frame = -120
  ThingWay stayed;
  stayed.frame = 0;
  stayed.stays = true;
  stayed.keys = {Key(0.0f, 3.0f), Key(1.0f, 4.0f)};
  ways.push_back(stayed);

  // [2] frames [90, 210], stays=false -> overlaps [120, 300), kept with frame = -30
  ThingWay overlap;
  overlap.frame = 90;
  overlap.keys = {Key(0.0f, 10.0f), Key(2.0f, 20.0f)};
  ways.push_back(overlap);

  // [3] frames [300, 360], stays=true -> starts at end (300), completely outside [120, 300), dropped
  ThingWay after;
  after.frame = 300;
  after.stays = true;
  after.keys = {Key(0.0f, 30.0f), Key(1.0f, 40.0f)};
  ways.push_back(after);

  // [4] single-key way exactly at frame 120 -> inside [120, 300), kept with frame = 0
  ThingWay exact_first;
  exact_first.frame = 120;
  exact_first.keys = {Key(0.0f, 50.0f)};
  ways.push_back(exact_first);

  // Bytes check before edits.
  const size_t expected_bytes = ways.size() * sizeof(ThingWay) + 9 * sizeof(ThingWayKey);
  CHECK(ThingWaysBytes(ways) == expected_bytes);
  CHECK(ThingWaysBytes({}) == 0);

  // Shift forward and backward (including negative start frame), checking pose invariance.
  float before_shift[3] = {}, after_shift[3] = {};
  CHECK(ThingWayAt(ways[2], fps, 150.0, before_shift, nullptr));
  ShiftThingWays(&ways, -150);
  CHECK(ways[2].frame == -60);
  CHECK(ThingWayAt(ways[2], fps, 0.0, after_shift, nullptr));
  CHECK(Dist3(before_shift, after_shift) < 1e-5f);
  ShiftThingWays(&ways, 150);   // restore
  CHECK(ways[2].frame == 90);

  // Trim to [120, 300).
  float orig_overlap[3] = {};
  CHECK(ThingWayAt(ways[2], fps, 150.0, orig_overlap, nullptr));
  TrimThingWays(&ways, 120, 300, fps);
  CHECK(ways.size() == 3);
  CHECK(ways[0].stays && ways[0].frame == -120);
  CHECK(ways[1].frame == -30);
  CHECK(ways[2].frame == 0);

  // Trimmed poses at frame 0 / frame 30 match pre-trim poses at frame 120 / frame 150.
  float trimmed_stayed[3] = {}, trimmed_overlap[3] = {}, trimmed_exact[3] = {};
  CHECK(ThingWayAt(ways[0], fps, 0.0, trimmed_stayed, nullptr) && std::fabs(trimmed_stayed[0] - 4.0f) < 1e-4f);
  CHECK(ThingWayAt(ways[1], fps, 30.0, trimmed_overlap, nullptr) && Dist3(orig_overlap, trimmed_overlap) < 1e-5f);
  CHECK(ThingWayAt(ways[2], fps, 0.0, trimmed_exact, nullptr) && std::fabs(trimmed_exact[0] - 50.0f) < 1e-4f);

  // The skeleton of a thing goes by the recording's seconds, not by those of a film that was cut in front of it.
  CHECK(std::fabs(ThingWaySeconds(ways[1], fps, 30.0) - (30.0 + 30.0) / fps) < 1e-6);
  CHECK(std::fabs(ThingWaySeconds(ways[0], fps, 0.0) - std::min<double>(120.0 / fps, ways[0].keys.back().t)) < 1e-6);
  CHECK(ThingWaySeconds(ways[2], fps, -500.0) == ways[2].keys.front().t && ThingWaySeconds(ways[2], fps, 1e7) == ways[2].keys.back().t);
  CHECK(ThingWaySeconds(ThingWay{}, fps, 5.0) == 0);

  // Empty trim range clears all ways; null pointer is safe.
  TrimThingWays(&ways, 100, 100, fps);
  CHECK(ways.empty());
  ShiftThingWays(nullptr, 10);
  TrimThingWays(nullptr, 0, 100, fps);
}

}  // namespace

int main() {
  ThinningBasicsAndTolerances();
  ThinningCapsAt300Keys();
  InterpolationAndShortestPathQuat();
  StaysAndVisibilityGaps();
  WindowSelectionPriorityAndCaps();
  AThingCutsWithItsScene();
  WhatIsNearIsKept();
  WhatIsLeftOutIsTold();
  ShiftAndTrimAndBytes();
  return test::Finish("thing_ways_tests");
}
