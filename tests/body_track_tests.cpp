#include <cmath>
#include <cstring>
#include <limits>
#include <tuple>
#include <vector>

#include "check.h"
#include "core/body_channels.h"
#include "core/body_track.h"

using namespace gta6d;

namespace {

void AboutY(float degrees, float turn[4]) {
  const float half = degrees * 0.00872664626f;
  turn[0] = 0;
  turn[1] = std::sin(half);
  turn[2] = 0;
  turn[3] = std::cos(half);
}

BodyLayout LayoutOf(std::vector<BodyGroup> groups) {
  BodyLayout layout;
  layout.groups = std::move(groups);
  return layout;
}

BodyBone Turned(float degrees) {
  BodyBone bone;
  AboutY(degrees, bone.turn);
  bone.turn_is = BodyIs::Value;
  return bone;
}

BodyBone Nowhere() { return BodyBone{}; }

float AngleOf(const BodyBone& bone) { return 2.0f * std::atan2(bone.turn[1], bone.turn[3]) * 57.2957795f; }

void TestTurnsPackSmall() {
  float most = 0;
  for (int i = 0; i < 4000; ++i) {
    float turn[4];
    float length = 0;
    for (int k = 0; k < 4; ++k) {
      turn[k] = std::sin(static_cast<float>(i) * (0.37f + 0.61f * static_cast<float>(k)) + static_cast<float>(k));
      length += turn[k] * turn[k];
    }
    for (float& v : turn) v /= std::sqrt(length);
    uint8_t packed[6];
    float back[4];
    PackTurn(turn, packed);
    UnpackTurn(packed, back);
    most = std::max(most, DegreesApart(turn, back));
  }
  CHECK(most < 0.01f);
  const float none[4] = {0, 0, 0, 1};
  uint8_t packed[6];
  float back[4];
  PackTurn(none, packed);
  UnpackTurn(packed, back);
  CHECK(std::memcmp(none, back, sizeof none) == 0);
  // Bytes no writer makes are still a turn.
  const uint8_t odd[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  UnpackTurn(odd, back);
  CHECK(std::fabs(back[0] * back[0] + back[1] * back[1] + back[2] * back[2] + back[3] * back[3] - 1.0f) < 1e-4f);
}

void TestMixGoesTheShortWay() {
  float a[4], b[4], out[4];
  AboutY(170, a);
  AboutY(-170, b);   // twenty degrees further on
  MixTurns(a, b, 0.5f, out);
  float half[4];
  AboutY(180, half);
  CHECK(DegreesApart(out, half) < 0.01f);
  for (float& v : b) v = -v;   // the same turn with the other sign
  MixTurns(a, b, 0.5f, out);
  CHECK(DegreesApart(out, half) < 0.01f);
  CHECK(DegreesApart(a, a) == 0.0f);
  AboutY(10, a);
  AboutY(11, b);
  CHECK(std::fabs(DegreesApart(a, b) - 1.0f) < 0.001f);
}

// A body of which everything happens: values that move, stay, rest and come back, places that leave the small form, few bones
// for a while, gaps, and a second set of clothes.
BodyTrack Eventful() {
  constexpr size_t kBody = 300;
  BodyTrack track;
  BodyWriter writer(&track);
  double t = 0.3;
  for (int i = 0; i < 900; ++i) {
    t += i % 211 == 210 ? 0.8 : 0.012 + 0.001 * (i * 7 % 23);
    const bool few = i / 25 % 5 == 3 || i > 860;
    const BodyLayout layout = i / 140 % 2 ? LayoutOf({{7, kBody}, {9, 12}}) : LayoutOf({{7, kBody}, {8, 20}});
    const auto bone_of = [&](size_t k) {
      BodyBone bone;
      const auto there = [&](size_t value) { return k % 7 < 5 || (static_cast<size_t>(i) / (9 + k % 11) + value) % 3 != 0; };
      const double way = std::sin(t * (1 + static_cast<double>(k % 5)) + static_cast<double>(k));
      if (k % 6 != 5 && there(0)) bone = Turned(k % 3 ? static_cast<float>(way * 50) : 17.0f);
      if (k % 4 == 1 && there(1)) {
        bone.place[k % 3] = static_cast<float>(way * (k % 8 == 1 ? 7 : 0.2));
        bone.place_is = BodyIs::Value;
      }
      if (k % 10 == 3 && there(2)) {
        bone.size[1] = static_cast<float>(1 + way * 0.2);
        bone.size_is = BodyIs::Value;
      }
      return bone;
    };
    std::vector<BodyBone> bones(layout.bones());
    for (size_t k = 0; k < (few ? 40 : bones.size()); ++k) bones[k] = bone_of(k);
    CHECK(writer.Add(t, layout, i / 100 % 4 == 2 ? Nowhere() : bone_of(1), bones.data(), bones.size()));
  }
  writer.Finish();
  return track;
}

// Read with what its blocks say kept, and of the body's own place alone, a track gives what it gives read anew each time, to
// the last bit: played, both this moment and the next as the player asks, played backwards, and jumped about in.
void TestWhatIsKeptReadsTheSame() {
  const BodyTrack track = Eventful();
  CHECK(track.layouts.size() == 2 && track.blocks.size() > 30);
  BodyReader kept, place;
  int moments = 0, differ = 0, few = 0;
  const auto ask = [&](double seconds) {
    BodyReader anew;
    BodyPose is, was;
    BodyBone body;
    const bool read = anew.At(track, seconds, &was) && kept.AtKept(track, seconds, &is) && place.BodyAt(track, seconds, &body);
    const bool same = read && is.layout == was.layout && is.bones.size() == was.bones.size() && std::memcmp(&is.body, &was.body, sizeof(BodyBone)) == 0 &&
                      std::memcmp(&body, &was.body, sizeof(BodyBone)) == 0 &&
                      std::memcmp(is.bones.data(), was.bones.data(), was.bones.size() * sizeof(BodyBone)) == 0;
    ++moments;
    differ += same ? 0 : 1;
  };
  for (const BodyBlock& block : track.blocks) few += block.low != 0 ? 1 : 0;
  CHECK(few > 5 && few < static_cast<int>(track.blocks.size()));
  const double from = track.first() - 0.1, until = track.last() + 0.1;
  for (double at = from; at < until; at += 1 / 60.0) {
    ask(at);
    ask(at + 1 / 60.0);
  }
  for (double at = until; at > from; at -= 1 / 41.0) ask(at);
  for (int i = 0; i < 1500; ++i) ask(from + (until - from) * (i * 7919 % 1500) / 1500.0);
  for (size_t i = 0; i < track.blocks.size(); ++i) {
    for (const uint32_t time : track.blocks[i * 17 % track.blocks.size()].times) ask(time / kBodyTicks);
  }
  CHECK(moments > 4000 && differ == 0);
}

// Let go of, the reader reads another track that is where the last one was.
void TestAKeptTrackIsForgotten() {
  BodyTrack track;
  const auto fill = [&](float degrees) {
    track.layouts.clear();
    track.blocks.clear();
    BodyWriter writer(&track);
    for (int i = 0; i < 10; ++i) {
      const BodyBone bone = Turned(degrees + static_cast<float>(i));
      writer.Add(i * 0.1, LayoutOf({{7, 1}}), Nowhere(), &bone, 1);
    }
    writer.Finish();
  };
  BodyReader reader;
  BodyPose pose;
  fill(10);
  CHECK(reader.AtKept(track, 0, &pose) && std::fabs(AngleOf(pose.bones[0]) - 10) < 0.05f);
  fill(50);
  reader.Forget();
  CHECK(reader.AtKept(track, 0, &pose) && std::fabs(AngleOf(pose.bones[0]) - 50) < 0.05f);
  const BodyTrack nothing;
  BodyBone body;
  CHECK(!reader.AtKept(nothing, 0, &pose) && !reader.BodyAt(nothing, 0, &body));
}

// Three bones: one swings, one never leaves its rest, one stands still at a value of its own.
void TestWhatGoesInComesOut() {
  BodyTrack track;
  BodyWriter writer(&track);
  const BodyLayout layout = LayoutOf({{7, 2}, {9, 1}});
  const auto swing = [](double t) { return static_cast<float>(40.0 * std::sin(t * 5.0)); };
  for (int i = 0; i < 200; ++i) {
    const double t = 0.25 + i / 45.0;
    BodyBone bones[3];
    bones[0] = Turned(swing(t));
    bones[0].place[0] = static_cast<float>(t) * 2.0f;   // leaves the small form at 3.27 m
    bones[0].place_is = BodyIs::Value;
    bones[2] = Turned(12.5f);
    bones[2].size[1] = 1.25f;
    bones[2].size_is = BodyIs::Value;
    CHECK(writer.Add(t, layout, Nowhere(), bones, 3));
  }
  writer.Finish();
  CHECK(writer.samples() == 200);
  CHECK(track.layouts.size() == 1);
  CHECK(std::fabs(track.first() - 0.25) < 1e-9);
  CHECK(track.blocks.size() == 7);   // 32 samples each, one of them shared with the next
  for (const BodyBlock& block : track.blocks) CHECK(BlockHolds(block, 3));
  for (size_t i = 1; i < track.blocks.size(); ++i) CHECK(track.blocks[i].times.front() == track.blocks[i - 1].times.back());
  BodyReader reader;
  BodyPose pose;
  float turn_off = 0, place_off = 0;
  for (int i = 0; i < 1000; ++i) {
    const double t = 0.25 + i * (199.0 / 45.0) / 999.0;
    CHECK(reader.At(track, t, &pose));
    CHECK(pose.bones.size() == 3 && pose.layout == 0);
    float right[4];
    AboutY(swing(t), right);
    turn_off = std::max(turn_off, DegreesApart(right, pose.bones[0].turn));
    place_off = std::max(place_off, std::fabs(pose.bones[0].place[0] - static_cast<float>(t) * 2.0f));
    CHECK(pose.bones[1].turn_is == BodyIs::Rest && pose.bones[1].place_is == BodyIs::Rest && pose.bones[1].size_is == BodyIs::Rest);
    CHECK(pose.bones[2].turn_is == BodyIs::Value && std::fabs(AngleOf(pose.bones[2]) - 12.5f) < 0.05f);
    CHECK(pose.bones[2].size_is == BodyIs::Value && std::fabs(pose.bones[2].size[1] - 1.25f) < 0.001f);
  }
  CHECK(turn_off < 0.12f);   // the way between two samples is straight, the swing is not
  CHECK(place_off < 0.0005f);
  // Before and after it the first and the last pose hold.
  CHECK(reader.At(track, -5, &pose) && std::fabs(AngleOf(pose.bones[0]) - swing(0.25)) < 0.05f);
  CHECK(reader.At(track, 100, &pose) && std::fabs(AngleOf(pose.bones[0]) - swing(0.25 + 199 / 45.0)) < 0.05f);
}

// Where the body was in the world goes with every pose, far from the world's middle too.
void TestWhereTheBodyWas() {
  BodyTrack track;
  BodyWriter writer(&track);
  const BodyLayout layout = LayoutOf({{7, 1}});
  const auto way = [](double t, int i) { return static_cast<float>(i == 0 ? -1850.0 + 3.0 * t : i == 1 ? 4.0 + 0.2 * std::sin(t * 9) : 1921.0 - t * t); };
  for (int i = 0; i < 90; ++i) {
    const double t = i / 30.0;
    BodyBone body = Turned(static_cast<float>(90 * t));
    for (int k = 0; k < 3; ++k) body.place[k] = way(t, k);
    if (i < 45) body.place_is = BodyIs::Value;
    const BodyBone bone = Turned(3);
    writer.Add(t, layout, body, &bone, 1);
  }
  writer.Finish();
  BodyReader reader;
  BodyPose pose;
  float off = 0;
  for (int i = 0; i < 45; ++i) {
    CHECK(reader.At(track, i / 30.0, &pose) && pose.body.place_is == BodyIs::Value && pose.bones.size() == 1);
    for (int k = 0; k < 3; ++k) off = std::max(off, std::fabs(pose.body.place[k] - way(i / 30.0, k)));
    CHECK(std::fabs(AngleOf(pose.body) - static_cast<float>(3 * i)) < 0.06f);
  }
  CHECK(off < 0.0006f);
  CHECK(reader.At(track, 2.5, &pose) && pose.body.place_is == BodyIs::Rest);   // it sat in something
}

// A moment has one pose, whatever was asked before it and in which direction the asking goes.
void TestAMomentHasOnePose() {
  BodyTrack track;
  BodyWriter writer(&track);
  const BodyLayout layout = LayoutOf({{7, 4}});
  for (int i = 0; i < 120; ++i) {
    BodyBone bones[4];
    for (int b = 0; b < 4; ++b) bones[b] = Turned(static_cast<float>(30.0 * std::sin(i * 0.1 * (b + 1))));
    writer.Add(i / 30.0, layout, Nowhere(), bones, 4);
  }
  writer.Finish();
  std::vector<std::vector<BodyBone>> forward;
  BodyPose pose;
  BodyReader reader;
  for (int i = 0; i <= 240; ++i) {
    reader.At(track, i / 60.0, &pose);
    forward.push_back(pose.bones);
  }
  for (int i = 240; i >= 0; --i) {
    reader.At(track, i / 60.0, &pose);
    CHECK(std::memcmp(pose.bones.data(), forward[static_cast<size_t>(i)].data(), pose.bones.size() * sizeof(BodyBone)) == 0);
  }
  BodyReader other;
  BodyPose fresh;
  other.At(track, 1.7, &fresh);
  reader.At(track, 1.7, &pose);
  CHECK(std::memcmp(pose.bones.data(), fresh.bones.data(), fresh.bones.size() * sizeof(BodyBone)) == 0);
}

void TestRestAndValueAreNeverMixed() {
  BodyTrack track;
  BodyWriter writer(&track);
  const BodyLayout layout = LayoutOf({{7, 1}});
  for (int i = 0; i < 10; ++i) {
    BodyBone bone = Turned(20);
    if (i >= 4 && i < 6) bone.turn_is = BodyIs::Rest;
    writer.Add(i * 0.1, layout, Nowhere(), &bone, 1);
  }
  writer.Finish();
  CHECK(track.blocks.size() == 1 && BlockHolds(track.blocks[0], 1));
  BodyReader reader;
  BodyPose pose;
  reader.At(track, 0.34, &pose);
  CHECK(pose.bones[0].turn_is == BodyIs::Value && std::fabs(AngleOf(pose.bones[0]) - 20) < 0.05f);
  reader.At(track, 0.36, &pose);
  CHECK(pose.bones[0].turn_is == BodyIs::Rest);
  reader.At(track, 0.45, &pose);
  CHECK(pose.bones[0].turn_is == BodyIs::Rest);
  reader.At(track, 0.56, &pose);
  CHECK(pose.bones[0].turn_is == BodyIs::Value && std::fabs(AngleOf(pose.bones[0]) - 20) < 0.05f);
}

void TestLayoutsAreNeverMixed() {
  BodyTrack track;
  BodyWriter writer(&track);
  const BodyLayout one = LayoutOf({{7, 1}}), other = LayoutOf({{7, 1}, {8, 1}});
  for (int i = 0; i < 20; ++i) {
    BodyBone bones[2] = {Turned(10), Turned(50)};
    if (i >= 10) bones[0] = Turned(30);
    writer.Add(i * 0.1, i < 10 ? one : other, Nowhere(), bones, i < 10 ? 1 : 2);
  }
  writer.Finish();
  CHECK(track.layouts.size() == 2 && track.blocks.size() == 2);
  BodyReader reader;
  BodyPose pose;
  reader.At(track, 0.94, &pose);
  CHECK(pose.layout == 0 && pose.bones.size() == 1 && std::fabs(AngleOf(pose.bones[0]) - 10) < 0.05f);
  reader.At(track, 0.96, &pose);
  CHECK(pose.layout == 1 && pose.bones.size() == 2 && std::fabs(AngleOf(pose.bones[0]) - 30) < 0.05f);
  // The change takes one sample: it is one stretch.
  const std::vector<BodyStretch> seen = SeenStretches(track);
  CHECK(seen.size() == 1 && std::fabs(seen[0].until - 1.9) < 1e-6);
}

// Someone far away: the game moves the big bones and leaves the small ones. Those come from the samples around.
void TestFewBonesAreFilled() {
  constexpr int kBones = 400;
  BodyTrack track;
  BodyWriter writer(&track);
  const BodyLayout layout = LayoutOf({{7, kBones}});
  const auto sample = [&](int i, bool few, float small) {
    std::vector<BodyBone> bones(kBones);
    for (int b = 0; b < kBones; ++b) {
      if (b < 100) bones[static_cast<size_t>(b)] = Turned(static_cast<float>(i));
      else if (!few && b < 300) bones[static_cast<size_t>(b)] = Turned(small);
    }
    CHECK(FewBones(bones.data(), bones.size()) == few);
    CHECK(writer.Add(i * 0.05, layout, Nowhere(), bones.data(), bones.size()));
  };
  for (int i = 0; i < 50; ++i) sample(i, i >= 10 && i < 45, i < 10 ? 10.0f : 30.0f);
  writer.Finish();
  BodyReader reader;
  BodyPose pose;
  reader.At(track, 1.35, &pose);   // half way between 0.45 and 2.25, two blocks apart from one of them
  CHECK(std::fabs(AngleOf(pose.bones[50]) - 27) < 0.05f);
  CHECK(pose.bones[200].turn_is == BodyIs::Value && std::fabs(AngleOf(pose.bones[200]) - 20) < 0.1f);
  CHECK(pose.bones[350].turn_is == BodyIs::Rest);   // at rest in the whole samples too
  reader.At(track, 0.2, &pose);
  CHECK(std::fabs(AngleOf(pose.bones[200]) - 10) < 0.05f);
  // No jump where the few begin.
  reader.At(track, 0.4501, &pose);
  CHECK(std::fabs(AngleOf(pose.bones[200]) - 10) < 0.1f);

  // AtKept with raw_out preserves the pre-FillIn low-LOD sample (used to keep detached cutscene
  // weapons/props locked in world space when FillIn alters their ancestor chain), and leaves
  // raw_out empty on normal full-LOD frames.
  BodyPose filled, raw;
  CHECK(reader.AtKept(track, 1.35, &filled, &raw));
  CHECK(!raw.bones.empty() && raw.bones.size() == filled.bones.size());
  CHECK(raw.bones[200].turn_is == BodyIs::Rest);
  CHECK(filled.bones[200].turn_is == BodyIs::Value && std::fabs(AngleOf(filled.bones[200]) - 20) < 0.1f);
  CHECK(std::fabs(AngleOf(raw.bones[50]) - 27) < 0.05f);
  CHECK(reader.AtKept(track, 0.2, &filled, &raw));
  CHECK(raw.bones.empty());

  // Never seen with all of them: the small ones are the game's.
  BodyTrack far_away;
  BodyWriter other(&far_away);
  for (int i = 0; i < 40; ++i) {
    std::vector<BodyBone> bones(kBones);
    for (size_t b = 0; b < 100; ++b) bones[b] = Turned(5);
    other.Add(i * 0.05, layout, Nowhere(), bones.data(), bones.size());
  }
  other.Finish();
  reader.At(far_away, 1.0, &pose);
  CHECK(pose.bones[50].turn_is == BodyIs::Value);
  CHECK(pose.bones[200].turn_is == BodyIs::Live);
}

// A thing in the hand is held at one place or at another: someone seen from far off, whose hands are not looked at for a
// while, has it where it was last or where it is next. All else goes the way between.
void TestWhatIsHeldStaysInTheHand() {
  constexpr size_t kBones = 400, kHand = 240, kNear = 241, kOther = 250;
  BodyTrack track;
  BodyWriter writer(&track);
  const BodyLayout layout = LayoutOf({{7, kBones}});
  for (int i = 0; i <= 20; ++i) {
    std::vector<BodyBone> bones(kBones);
    const bool few = i > 0 && i < 20, late = i == 20;
    for (size_t b = 0; b < (few ? 100 : 300); ++b) bones[b] = Turned(static_cast<float>(late ? 20 : i));
    for (const size_t b : {kHand, kNear, kOther}) {
      if (few) continue;
      bones[b].place[0] = 0.07f + (late ? (b == kNear ? 0.01f : 0.1f) : 0.0f);
      bones[b].place_is = BodyIs::Value;
    }
    CHECK(writer.Add(i * 0.05, layout, Nowhere(), bones.data(), bones.size()));
  }
  writer.Finish();
  std::vector<uint8_t> holds(kBones, 0);
  holds[kHand] = holds[kNear] = 1;
  BodyReader reader, kept;
  reader.HoldsWith(0, holds);
  kept.HoldsWith(0, holds);
  BodyPose pose, other;
  int changes = 0, between = 0;
  float last = 0.07f;
  for (int i = 0; i <= 200; ++i) {
    CHECK(reader.At(track, i * 0.005, &pose) && kept.AtKept(track, i * 0.005, &other));
    const float held = pose.bones[kHand].place[0], part = static_cast<float>(i) / 200;
    CHECK(held == other.bones[kHand].place[0]);
    between += std::fabs(held - 0.07f) > 0.001f && std::fabs(held - 0.17f) > 0.001f ? 1 : 0;
    changes += std::fabs(held - last) > 0.01f ? 1 : 0;
    last = held;
    CHECK(std::fabs(pose.bones[kOther].place[0] - (0.07f + 0.1f * part)) < 0.001f);
    CHECK(std::fabs(pose.bones[kNear].place[0] - (0.07f + 0.01f * part)) < 0.001f);   // the same hold, a hair off
    CHECK(std::fabs(AngleOf(pose.bones[kHand]) - 20 * part) < 0.1f);                  // a hand turns
  }
  CHECK(between == 0 && changes == 1);
  // What it was told goes with the track.
  kept.Forget();
  CHECK(kept.AtKept(track, 0.5, &other) && std::fabs(other.bones[kHand].place[0] - 0.12f) < 0.001f);
}

void TestGapsAreNotCovered() {
  BodyTrack track;
  BodyWriter writer(&track);
  const BodyLayout layout = LayoutOf({{7, 1}});
  const auto run = [&](double from, double until, float degrees) {
    for (double t = from; t < until; t += 0.1) {
      const BodyBone bone = Turned(degrees);
      writer.Add(t, layout, Nowhere(), &bone, 1);
    }
  };
  run(0, 2.05, 5);
  run(2.45, 4.05, 15);    // 0.45 s without one: joined
  run(6, 6.35, 25);       // too short to be played
  run(8, 10.05, 35);
  writer.Finish();
  const std::vector<BodyStretch> seen = SeenStretches(track);
  CHECK(seen.size() == 2);
  if (seen.size() == 2) {
    CHECK(std::fabs(seen[0].from) < 1e-6 && std::fabs(seen[0].until - 3.95) < 0.11);
    CHECK(std::fabs(seen[1].from - 8) < 1e-6);
  }
  BodyReader reader;
  BodyPose pose;
  reader.At(track, 4.5, &pose);
  CHECK(std::fabs(AngleOf(pose.bones[0]) - 15) < 0.05f);
  reader.At(track, 7.9, &pose);
  CHECK(std::fabs(AngleOf(pose.bones[0]) - 35) < 0.05f);
}

// Somebody on a bench is out of sight for six seconds and sits there still: they sat there all along. Not so one who moved,
// one who turned round, one who stands, or one of whom it is not known where they are.
void TestWhoSitsStaysSeated() {
  const BodyLayout whole = LayoutOf({{7, 2}}), few = LayoutOf({{7, 1}});
  const auto stretches = [&](float leans, float height, float moves, float turns, bool placed, bool other_bones = false) {
    BodyTrack track;
    BodyWriter writer(&track);
    const auto run = [&](double from, double until, float moved, float turned, const BodyLayout& layout) {
      for (double t = from; t < until; t += 0.1) {
        BodyBone body = Turned(turned);
        body.place[0] = 10 + moved;
        body.place_is = placed ? BodyIs::Value : BodyIs::Live;
        BodyBone bones[2] = {Turned(0), Turned(20)};
        const float half = leans * 3.14159265f / 360;
        bones[0].turn[0] = std::sin(half);
        bones[0].turn[1] = bones[0].turn[2] = 0;
        bones[0].turn[3] = std::cos(half);
        bones[0].place[2] = height;
        bones[0].place_is = BodyIs::Value;
        CHECK(writer.Add(t, layout, body, bones, layout.groups[0].bones));
      }
    };
    run(0, 3.05, 0, 0, whole);
    run(9, 12.05, moves, turns, other_bones ? few : whole);
    writer.Finish();
    return track.seen.size();
  };
  CHECK(stretches(50, 0, 0, 0, true) == 1);          // leans back
  CHECK(stretches(0, 0.2f, 0, 0, true) == 1);        // upright, on something
  CHECK(stretches(0, -0.8f, 0, 0, true) == 1);       // on the ground
  CHECK(stretches(50, 0, 0.02f, 2, true) == 1);
  CHECK(stretches(50, 0, 0, 0, true, true) == 1);
  CHECK(stretches(50, 0, 0.5f, 0, true) == 2);
  CHECK(stretches(50, 0, 0, 40, true) == 2);
  CHECK(stretches(0, 0, 0, 0, true) == 2);
  CHECK(stretches(50, 0, 0, 0, false) == 2);         // in a vehicle
}

void TestQuietBonesTakeNoRoom() {
  constexpr int kBones = 600;
  BodyTrack track;
  BodyWriter writer(&track);
  const BodyLayout layout = LayoutOf({{7, kBones}});
  for (int i = 0; i < 450; ++i) {   // ten seconds
    std::vector<BodyBone> bones(kBones);
    for (int b = 0; b < kBones; ++b) {
      bones[static_cast<size_t>(b)] = Turned(b < 80 ? static_cast<float>(30 * std::sin(i * 0.05 + b)) : static_cast<float>(b % 90));
    }
    writer.Add(i / 45.0, layout, Nowhere(), bones.data(), bones.size());
  }
  writer.Finish();
  CHECK(track.bytes() < 10 * 30 * 1024);   // thirty kilobytes a second
}

// Somebody who is followed no longer takes no more memory than their track, and goes on where they were when they are followed
// again at once. Fails when what is held stays: 384 people have 450 MB beside their tracks then.
void TestWhoIsNotFollowedHoldsNothing() {
  constexpr int kBones = 850;
  const BodyLayout layout = LayoutOf({{7, kBones}});
  std::vector<BodyBone> bones(kBones);
  const auto run = [&](BodyTrack* track, bool rests, double away) {
    BodyWriter writer(track);
    for (int i = 0; i < 200; ++i) {
      if (i == 110) {
        CHECK(writer.held() > (1u << 20));
        const size_t before = writer.samples();
        if (rests) writer.Rest();
        if (rests) writer.Rest();   // nothing more to do
        if (rests) CHECK(writer.held() == kBones * sizeof(BodyBone) + sizeof(BodyBone) && writer.samples() == before);
      }
      for (int k = 0; k < 40; ++k) bones[static_cast<size_t>(k)] = Turned(static_cast<float>(30 * std::sin(i * 0.12 + k)));
      BodyBone body = Turned(static_cast<float>(i));
      body.place_is = BodyIs::Value;
      body.place[0] = static_cast<float>(i) * 0.05f;
      CHECK(writer.Add(i / 30.0 + (i >= 110 ? away : 0), layout, body, bones.data(), bones.size()));
    }
    writer.Finish();
  };
  BodyTrack all_along, rested, away;
  run(&all_along, false, 0);
  run(&rested, true, 0.2);
  run(&away, true, 3);
  CHECK(all_along.seen.size() == 1 && rested.seen.size() == 1 && away.seen.size() == 2);
  CHECK(std::fabs(rested.seen.front().until - 199 / 30.0 - 0.2) < 1e-3);
  if (away.seen.size() == 2) CHECK(std::fabs(away.seen[0].until - 109 / 30.0) < 1e-3 && std::fabs(away.seen[1].from - 110 / 30.0 - 3) < 1e-3);
  BodyReader one, other;
  BodyPose a, b;
  float most = 0;
  for (int i = 0; i < 200; ++i) {
    CHECK(one.At(all_along, i / 30.0, &a) && other.At(rested, i / 30.0 + (i >= 110 ? 0.2 : 0), &b));
    for (size_t k = 0; k < 40; ++k) most = std::max(most, DegreesApart(a.bones[k].turn, b.bones[k].turn));
  }
  CHECK(most < 0.5f);
  // Between the two they are on their way, not at one of them.
  CHECK(other.At(rested, 109 / 30.0 + 0.1166, &b) && b.body.place[0] > 109.3f * 0.05f && b.body.place[0] < 109.7f * 0.05f);
  // One who had a place and no pose, and one with a single pose.
  BodyTrack none, single;
  BodyWriter writer(&none), once(&single);
  writer.Rest();
  CHECK(writer.held() == 0 && none.empty());
  CHECK(once.Add(1, layout, Nowhere(), bones.data(), bones.size()));
  once.Rest();
  CHECK(once.Add(1.1, layout, Nowhere(), bones.data(), bones.size()));
  once.Finish();
  CHECK(std::fabs(single.first() - 1) < 1e-3 && std::fabs(single.last() - 1.1) < 1e-3);
}

void TestWhatIsNotTaken() {
  BodyTrack track;
  BodyWriter writer(&track);
  const BodyLayout layout = LayoutOf({{7, 1}});
  BodyBone bone = Turned(5);
  CHECK(writer.Add(1.0, layout, Nowhere(), &bone, 1));
  CHECK(!writer.Add(1.0, layout, Nowhere(), &bone, 1));    // the same moment
  CHECK(!writer.Add(0.5, layout, Nowhere(), &bone, 1));    // an earlier one
  CHECK(!writer.Add(-1.0, layout, Nowhere(), &bone, 1));
  CHECK(!writer.Add(std::numeric_limits<double>::quiet_NaN(), layout, Nowhere(), &bone, 1));
  CHECK(!writer.Add(2.0, layout, Nowhere(), &bone, 0));
  const BodyBone two[2] = {bone, bone};
  CHECK(!writer.Add(2.0, layout, Nowhere(), two, 2));      // not as many as its groups say
  bone.turn[0] = std::numeric_limits<float>::quiet_NaN();
  bone.place[1] = std::numeric_limits<float>::infinity();
  bone.place_is = BodyIs::Value;
  CHECK(writer.Add(1.1, layout, Nowhere(), &bone, 1));
  writer.Finish();
  BodyReader reader;
  BodyPose pose;
  CHECK(reader.At(track, 1.1, &pose) && pose.bones[0].turn_is == BodyIs::Rest && pose.bones[0].place_is == BodyIs::Rest);
  BodyTrack nothing;
  CHECK(!reader.At(nothing, 0, &pose));
  CHECK(SeenStretches(nothing).empty());
  // One sample is a track too, and closing twice adds nothing.
  BodyTrack one;
  BodyWriter single(&one);
  bone = Turned(5);
  single.Add(0.5, layout, Nowhere(), &bone, 1);
  single.Finish();
  single.Finish();
  CHECK(one.blocks.size() == 1 && reader.At(one, 3, &pose));
  // Thirty-two samples fill a block, and the next one's first sample alone is none of its own.
  BodyTrack full;
  BodyWriter thirty_two(&full);
  for (int i = 0; i < 32; ++i) thirty_two.Add(i * 0.02, layout, Nowhere(), &bone, 1);
  thirty_two.Finish();
  CHECK(full.blocks.size() == 1);
}

void TestDamagedBlocks() {
  BodyTrack track;
  BodyWriter writer(&track);
  const BodyLayout layout = LayoutOf({{7, 3}});
  for (int i = 0; i < 20; ++i) {
    BodyBone bones[3] = {Turned(static_cast<float>(i * i)), Turned(4), Turned(static_cast<float>(-i))};
    bones[1].place[0] = 20.0f + static_cast<float>(i % 3);
    bones[1].place_is = BodyIs::Value;
    writer.Add(i * 0.02, layout, Nowhere(), bones, 3);
  }
  writer.Finish();
  const BodyBlock& good = track.blocks[0];
  CHECK(BlockHolds(good, 3));
  CHECK(!BlockHolds(good, 2) && !BlockHolds(good, 4) && !BlockHolds(good, 0));
  BodyBlock bad = good;
  bad.data.pop_back();
  CHECK(!BlockHolds(bad, 3));
  bad = good;
  bad.data.push_back(0);
  CHECK(!BlockHolds(bad, 3));
  bad = good;
  bad.times[3] = bad.times[2];
  CHECK(!BlockHolds(bad, 3));
  bad = good;
  bad.low = 1u << 20;
  CHECK(!BlockHolds(bad, 3));
  bad = good;
  bad.data[2] &= 0xFE;   // the first sample's key of the first bone, after where the body was
  CHECK(!BlockHolds(bad, 3));
  // Whatever one byte is changed to, what holds can be read without leaving the block.
  BodyReader reader;
  BodyPose pose;
  int held = 0;
  for (size_t at = 0; at < good.data.size(); ++at) {
    for (const uint8_t change : {uint8_t{0x01}, uint8_t{0x10}, uint8_t{0x80}, uint8_t{0xFF}}) {
      BodyTrack changed = track;
      changed.blocks[0].data[at] ^= change;
      if (!BlockHolds(changed.blocks[0], 3)) continue;
      ++held;
      for (int i = 0; i < 40; ++i) {
        if (!reader.At(changed, i * 0.01, &pose)) CHECK(false);
      }
    }
  }
  CHECK(held > 0);
}

// One who died and was made anew has a track from before and one from after: put together they are seen in both.
void TestTheTracksOfOneAreJoined() {
  const BodyLayout before = LayoutOf({{7, 2}}), after = LayoutOf({{8, 1}, {7, 2}});
  const auto add = [](BodyTrack* track, uint64_t model, double from, double until, const BodyLayout& layout, float degrees) {
    track->model = model;
    BodyWriter writer(track);
    for (int i = 0; from + i / 30.0 <= until; ++i) {
      BodyBone body = Turned(0);
      body.place[0] = degrees;
      body.place_is = BodyIs::Value;
      const std::vector<BodyBone> bones(layout.bones(), Turned(degrees));
      CHECK(writer.Add(from + i / 30.0, layout, body, bones.data(), bones.size()));
    }
    writer.Finish();
  };
  std::vector<BodyTrack> tracks(5);
  add(&tracks[0], 1, 18, 60, after, 30);
  add(&tracks[1], 2, 0, 60, before, 50);     // somebody else
  add(&tracks[2], 1, 0, 17.5, before, 10);
  add(&tracks[3], 1, 10, 20, before, 70);    // there with both of the first one's: not of that body
  const std::vector<int> of_one = TracksOfOne(tracks, 1);
  CHECK(of_one == std::vector<int>({0, 2}));
  CHECK(TracksOfOne(tracks, 1, {0}) == std::vector<int>({2}));
  CHECK(TracksOfOne(tracks, 3).empty());
  // Whether they were seen to the end of the recording is what it is of the one that is the last in time.
  SayWhoIsSeenToTheEnd(&tracks);
  CHECK(tracks[0].to_the_end && tracks[1].to_the_end && !tracks[2].to_the_end && !tracks[3].to_the_end && !tracks[4].to_the_end);
  std::vector<BodyTrack> later(2);
  add(&later[0], 1, 0, 40, before, 10);
  add(&later[1], 1, 41, 60, after, 30);
  SayWhoIsSeenToTheEnd(&later);
  JoinTracks(&later, TracksOfOne(later, 1));
  CHECK(later[0].to_the_end && std::fabs(later[0].last() - 60) < 0.05 && !later[1].to_the_end);
  later[0].to_the_end = false;
  add(&later[1], 1, 61, 70, after, 30);
  JoinTracks(&later, {0, 1});
  CHECK(!later[0].to_the_end);
  JoinTracks(&tracks, of_one);
  CHECK(tracks[0].to_the_end && !tracks[2].to_the_end);
  CHECK(tracks[2].empty() && tracks[2].seen.empty() && !tracks[1].empty() && !tracks[3].empty());
  const BodyTrack& joined = tracks[0];
  CHECK(joined.model == 1 && joined.first() == 0 && std::fabs(joined.last() - 60) < 0.05);
  CHECK(joined.layouts.size() == 2 && joined.seen.size() == 1);   // half a second without the body is no gap
  for (size_t i = 0; i < joined.blocks.size(); ++i) {
    CHECK(BlockHolds(joined.blocks[i], joined.layouts[joined.blocks[i].layout].bones()));
    if (i > 0) CHECK(joined.blocks[i].times.front() >= joined.blocks[i - 1].times.back());
  }
  BodyReader reader;
  BodyPose pose;
  for (const auto& [at, degrees, bones] : {std::make_tuple(5.0, 10.0f, size_t{2}), std::make_tuple(12.0, 10.0f, size_t{2}), std::make_tuple(30.0, 30.0f, size_t{3})}) {
    CHECK(reader.At(joined, at, &pose) && pose.bones.size() == bones);
    CHECK(std::fabs(AngleOf(pose.bones.back()) - degrees) < 0.05f && std::fabs(pose.body.place[0] - degrees) < 0.001f);
  }
}

void TestGroupKeys() {
  // Two bones of twenty words; the fourth of the turn and of the place do not count, nor what comes after.
  uint32_t bones[40] = {};
  for (uint32_t i = 0; i < 40; ++i) bones[i] = i * 2654435761u;
  const uint32_t key = BodyGroupKey(bones, 2, 20);
  bones[3] = 5;
  bones[7] = 5;
  bones[12] = 5;
  CHECK(BodyGroupKey(bones, 2, 20) == key);
  bones[20] ^= 1;
  CHECK(BodyGroupKey(bones, 2, 20) != key);
  CHECK(BodyGroupKey(bones, 1, 20) != key);
}

void TestCaptureProfilesAndSoAChunks() {
  const BodyLayout full = LayoutOf({{101, 20}, {202, 12}, {303, 8}});
  const auto make_sample = [&](int i, std::vector<BodyBone>* bones, BodyBone* body) {
    const double t = i / 36.0;
    *body = Turned(static_cast<float>(20.0 * std::sin(t * 1.2)));
    body->place[0] = static_cast<float>(t * 1.5);
    body->place[1] = 0.05f * static_cast<float>(std::sin(t * 6.0));
    body->place[2] = -2.0f;
    body->place_is = BodyIs::Value;
    bones->assign(full.bones(), BodyBone{});
    for (size_t b = 0; b < full.bones(); ++b) {
      const float amp = b < 20 ? 18.0f : 35.0f;
      const float freq = b < 20 ? 2.5f : 7.0f;
      (*bones)[b] = Turned(static_cast<float>(amp * std::sin(t * freq + static_cast<double>(b) * 0.4)));
      if (b % 5 == 0) {
        (*bones)[b].place[0] = static_cast<float>(0.02 * std::cos(t * 3.0 + static_cast<double>(b)));
        (*bones)[b].place_is = BodyIs::Value;
      }
    }
  };

  BodyTrack lossless, lead, npc;
  BodyWriter w_lossless(&lossless, kBodyProfileLossless);
  BodyWriter w_lead(&lead, kBodyProfileCompactLead);
  BodyWriter w_npc(&npc, kBodyProfileCompactNpc);
  std::vector<BodyBone> bones;
  BodyBone body;
  for (int i = 0; i < 180; ++i) {
    make_sample(i, &bones, &body);
    CHECK(w_lossless.Add(i / 36.0, full, body, bones.data(), bones.size()));
    CHECK(w_lead.Add(i / 36.0, full, body, bones.data(), bones.size()));
    CHECK(w_npc.Add(i / 36.0, full, body, bones.data(), bones.size()));
  }
  w_lossless.Finish();
  w_lead.Finish();
  w_npc.Finish();

  // Compact Lead keeps all 3 groups but shrinks via looser tolerances; Compact NPC keeps only Group 0.
  CHECK(lossless.layouts.size() == 1 && lossless.layouts[0].bones() == 40);
  CHECK(lead.layouts.size() == 1 && lead.layouts[0].bones() == 40);
  CHECK(npc.layouts.size() == 1 && npc.layouts[0].groups.size() == 1 && npc.layouts[0].bones() == 20);
  CHECK(lead.bytes() < lossless.bytes());
  CHECK(npc.bytes() < lead.bytes());

  // On playback, MatchGroups maps NPC Group 0 to 0 and Group 1+ to -1 so body_player leaves cloth/hair BodyIs::Live.
  const std::vector<int> matched = MatchGroups(npc.layouts[0], full);
  CHECK(matched.size() == 3 && matched[0] == 0 && matched[1] == -1 && matched[2] == -1);

  // Verify pose error stays within each profile's tolerance.
  BodyReader r_loss, r_lead, r_npc;
  BodyPose p_loss, p_lead, p_npc;
  float lead_g0_err = 0, lead_g1_err = 0, npc_g0_err = 0;
  for (int i = 0; i < 180; ++i) {
    const double t = i / 36.0;
    CHECK(r_loss.At(lossless, t, &p_loss) && r_lead.At(lead, t, &p_lead) && r_npc.At(npc, t, &p_npc));
    for (size_t b = 0; b < 20; ++b) {
      lead_g0_err = std::max(lead_g0_err, DegreesApart(p_loss.bones[b].turn, p_lead.bones[b].turn));
      npc_g0_err = std::max(npc_g0_err, DegreesApart(p_loss.bones[b].turn, p_npc.bones[b].turn));
    }
    for (size_t b = 20; b < 40; ++b) {
      lead_g1_err = std::max(lead_g1_err, DegreesApart(p_loss.bones[b].turn, p_lead.bones[b].turn));
    }
  }
  CHECK(lead_g0_err < 0.14f);
  CHECK(lead_g1_err < 0.35f);
  CHECK(npc_g0_err < 0.40f);

  // SoA chunk encode/decode must be bit-for-bit lossless across Eventful() (mixed layouts, rests, wide places, sizes).
  const BodyTrack eventful = Eventful();
  for (size_t bi = 0; bi < eventful.blocks.size(); bi += kBodyChunkBlocks) {
    const size_t bc = std::min<size_t>(kBodyChunkBlocks, eventful.blocks.size() - bi);
    BodyChunkBlockRef refs[kBodyChunkBlocks];
    for (size_t k = 0; k < bc; ++k) {
      const BodyBlock& blk = eventful.blocks[bi + k];
      refs[k].layout = blk.layout;
      refs[k].time_count = static_cast<uint16_t>(blk.times.size());
      refs[k].bones = eventful.layouts[blk.layout].bones();
      refs[k].data = blk.data.data();
      refs[k].size = blk.data.size();
    }
    std::vector<uint8_t> encoded;
    CHECK(EncodeBodyChunkSoA(refs, bc, &encoded));
    BodyDecodedChunk decoded;
    CHECK(DecodeBodyChunkSoA(encoded.data(), encoded.size(), refs, bc, &decoded));
    CHECK(decoded.count == bc);
    for (size_t k = 0; k < bc; ++k) {
      CHECK(decoded.size(static_cast<uint8_t>(k)) == refs[k].size);
      CHECK(std::memcmp(decoded.data(static_cast<uint8_t>(k)), refs[k].data, refs[k].size) == 0);
    }
  }
}

}  // namespace

int main() {
  TestTurnsPackSmall();
  TestMixGoesTheShortWay();
  TestWhatGoesInComesOut();
  TestWhereTheBodyWas();
  TestAMomentHasOnePose();
  TestWhatIsKeptReadsTheSame();
  TestAKeptTrackIsForgotten();
  TestRestAndValueAreNeverMixed();
  TestLayoutsAreNeverMixed();
  TestFewBonesAreFilled();
  TestWhatIsHeldStaysInTheHand();
  TestGapsAreNotCovered();
  TestWhoSitsStaysSeated();
  TestQuietBonesTakeNoRoom();
  TestWhoIsNotFollowedHoldsNothing();
  TestWhatIsNotTaken();
  TestDamagedBlocks();
  TestTheTracksOfOneAreJoined();
  TestGroupKeys();
  TestCaptureProfilesAndSoAChunks();
  return test::Finish("body_track_tests");
}
