#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#include "check.h"
#include "core/body_channels.h"

using namespace gta6d;

namespace {

float None() {
  const uint32_t bits = 0xFFFFFFFFu;
  float value;
  std::memcpy(&value, &bits, 4);
  return value;
}
bool IsNone(float value) {
  uint32_t bits;
  std::memcpy(&bits, &value, 4);
  return bits == 0xFFFFFFFFu;
}

void AboutY(float degrees, float turn[4]) {
  const float half = degrees * 0.00872664626f;
  turn[0] = 0;
  turn[1] = std::sin(half);
  turn[2] = 0;
  turn[3] = std::cos(half);
}

// Four bones in a chain, each a metre from the last. The last one's turn shares its place with nothing that moves.
struct Rig {
  alignas(16) float frame[64];
  BoneChannels channels[4];
  RestBone rest[4];
  int16_t parents[4] = {-1, 0, 1, 2};

  Rig() {
    std::memset(channels, 0, sizeof channels);
    for (size_t i = 0; i < 4; ++i) {
      channels[i].turn = static_cast<uint16_t>(i * 12);
      channels[i].place = static_cast<uint16_t>(i * 12 + 4);
      channels[i].size = static_cast<uint16_t>(i * 12 + 8);
      RestBone& bone = rest[i];
      std::memset(&bone, 0, sizeof bone);
      bone.turn[3] = 1;
      bone.place[0] = i == 0 ? 0.0f : 1.0f;
      bone.size[0] = bone.size[1] = bone.size[2] = 1;
    }
    channels[3].turn = 48 | kSharedChannel;
    for (float& v : frame) v = None();
  }
  std::vector<BodyBone> Read() const {
    RawBone raw[4];
    ReadChannels(frame, channels, 4, raw);
    std::vector<BodyBone> bones;
    for (size_t i = 0; i < 4; ++i) bones.push_back(Meaning(raw[i], rest[i]));
    return bones;
  }
};

BodyBone Turned(float degrees) {
  BodyBone bone;
  AboutY(degrees, bone.turn);
  bone.turn_is = BodyIs::Value;
  return bone;
}

BodyShares All(float share) { return BodyShares{{share, share, share}}; }

void TestReadingTellsRestFromValue() {
  Rig rig;
  std::vector<BodyBone> bones = rig.Read();
  for (const BodyBone& bone : bones) CHECK(bone.turn_is == BodyIs::Rest && bone.place_is == BodyIs::Rest && bone.size_is == BodyIs::Rest);
  AboutY(30, rig.frame + 12);
  rig.frame[12 + 4] = 1.5f;              // of the place only the first number: the others are the rest's
  rig.frame[24 + 4] = 1.0f;              // the rest's own place, written out
  rig.frame[24 + 5] = rig.frame[24 + 6] = 0.0f;
  bones = rig.Read();
  CHECK(bones[1].turn_is == BodyIs::Value && std::fabs(bones[1].turn[1] - std::sin(0.2617994f)) < 1e-6f);
  CHECK(bones[1].place_is == BodyIs::Value && bones[1].place[0] == 1.5f && bones[1].place[1] == 0 && bones[1].place[2] == 0);
  CHECK(bones[2].place_is == BodyIs::Rest);
}

void TestAPoseIsWrittenAndReadBack() {
  Rig from, to;
  AboutY(30, from.frame + 0);
  AboutY(-70, from.frame + 24);
  from.frame[4] = 0.1f;
  from.frame[5] = 0.9f;
  from.frame[6] = 0.2f;
  const std::vector<BodyBone> pose = from.Read();
  AboutY(5, to.frame + 0);
  AboutY(6, to.frame + 12);   // the pose has this one at rest
  WrittenChannels told;
  WriteChannels(to.frame, 64, to.channels, to.rest, pose.data(), nullptr, 4, All(1), &told);
  const std::vector<BodyBone> back = to.Read();
  CHECK(std::memcmp(back.data(), pose.data(), pose.size() * sizeof(BodyBone)) == 0);
  CHECK(IsNone(to.frame[12]) && IsNone(to.frame[15]));
  CHECK(to.frame[7] == 1.0f);   // the fourth number of a place that was at rest
  CHECK(told.shared == 0 && told.outside == 0);
  const PoseApart apart = Compare(pose.data(), back.data(), to.rest, to.parents, 4, nullptr);
  CHECK(apart.degrees == 0 && apart.centimetres == 0 && apart.compared == 4);
}

void TestSharedPlacesAreLeftAlone() {
  Rig rig;
  std::vector<BodyBone> pose(4, Turned(40));
  pose[2].turn_is = BodyIs::Live;
  AboutY(11, rig.frame + 24);
  rig.frame[48] = 0.25f;
  WrittenChannels told;
  WriteChannels(rig.frame, 64, rig.channels, rig.rest, pose.data(), nullptr, 4, All(1), &told);
  CHECK(rig.frame[48] == 0.25f && told.shared == 1);
  CHECK(std::fabs(rig.Read()[2].turn[1] - std::sin(0.0959931f)) < 1e-5f);   // the game's own
  // Nor is anything written past the frame's end.
  Rig small;
  told = {};
  WriteChannels(small.frame, 14, small.channels, small.rest, pose.data(), nullptr, 4, All(1), &told);
  CHECK(told.outside > 0 && IsNone(small.frame[12]) && IsNone(small.frame[13]) && IsNone(small.frame[24]));
}

void TestPartOfAPose() {
  Rig rig;
  AboutY(10, rig.frame + 0);
  std::vector<BodyBone> pose(4, Turned(50));
  pose[0].place_is = BodyIs::Value;
  pose[0].place[1] = 1.0f;
  const uint8_t parts[4] = {kBodyLower, kBodyUpper, kBodyLower, kBodyLower};
  BodyShares own = All(0.25f);
  own.of[kBodyUpper] = 0;
  WrittenChannels told;
  WriteChannels(rig.frame, 0, rig.channels, rig.rest, pose.data(), parts, 4, own, &told);
  float right[4];
  AboutY(20, right);
  std::vector<BodyBone> now = rig.Read();
  CHECK(DegreesApart(now[0].turn, right) < 0.2f);
  CHECK(std::fabs(now[0].place[1] - 0.25f) < 1e-6f);    // from the rest's place, for the frame had none
  CHECK(now[1].turn_is == BodyIs::Rest);                // the game's own
  AboutY(12.5f, right);
  CHECK(DegreesApart(now[2].turn, right) < 0.2f);
  // Back to rest by half: from where it is to the bone's rest.
  std::vector<BodyBone> rests(4);
  AboutY(20, rig.frame + 0);
  WriteChannels(rig.frame, 0, rig.channels, rig.rest, rests.data(), nullptr, 4, All(0.5f), &told);
  AboutY(10, right);
  CHECK(DegreesApart(rig.Read()[0].turn, right) < 0.01f);
  // None of it.
  const Rig before = rig;
  WriteChannels(rig.frame, 0, rig.channels, rig.rest, pose.data(), nullptr, 4, All(0), &told);
  CHECK(std::memcmp(before.frame, rig.frame, sizeof rig.frame) == 0);
  // A number that is none never gets into the game.
  pose[0].turn[0] = std::numeric_limits<float>::quiet_NaN();
  WriteChannels(rig.frame, 0, rig.channels, rig.rest, pose.data(), nullptr, 1, All(1), &told);
  CHECK(std::isfinite(rig.frame[0]));
}

void TestThePartsOfABody() {
  //                          root pelvis thigh spine chest head jaw eye hair arm
  const int16_t parents[10] = {-1, 0, 1, 1, 3, 4, 5, 5, 6, 4};
  CHECK((PartsOf(parents, 10, 3, 5) == std::vector<uint8_t>{0, 0, 0, 1, 1, 1, 2, 2, 2, 1}));
  CHECK((PartsOf(parents, 10, -1, -1) == std::vector<uint8_t>(10, 0)));
  const int16_t odd[3] = {5, 1, 900};   // none before itself
  CHECK((PartsOf(odd, 3, -1, -1) == std::vector<uint8_t>(3, 0)));
}

void TestTheHandsOfABody() {
  //                          root arm.r hand.r finger tip holds.r arm.l hand.l finger holds.l
  const int16_t parents[10] = {-1, 0, 1, 2, 3, 0, 0, 6, 7, 7};
  CHECK((HandsOf(parents, 10, 2, 5, 7, 9) == std::vector<uint8_t>{0, 0, 0, 1, 1, 1, 0, 0, 2, 2}));   // one that holds may hang elsewhere
  CHECK((HandsOf(parents, 10, 2, -1, -1, -1) == std::vector<uint8_t>{0, 0, 0, 1, 1, 0, 0, 0, 0, 0}));
  CHECK((HandsOf(parents, 10, -1, -1, -1, -1) == std::vector<uint8_t>(10, 0)));
}

void TestGroupsAreFoundAgain() {
  BodyLayout recorded, now;
  recorded.groups = {{1, 100}, {2, 20}, {3, 5}, {3, 5}, {4, 7}};
  now.groups = {{1, 100}, {3, 5}, {9, 20}, {2, 20}, {3, 5}, {3, 5}};
  const std::vector<int> found = MatchGroups(recorded, now);
  CHECK((found == std::vector<int>{0, 120, -1, 100, 125, -1}));
  // The body of another make of the same skeleton, by its number of bones; no other group.
  now.groups = {{7, 100}, {8, 20}};
  CHECK((MatchGroups(recorded, now) == std::vector<int>{0, -1}));
  now.groups = {{7, 99}};
  CHECK((MatchGroups(recorded, now) == std::vector<int>{-1}));
  CHECK(MatchGroups(recorded, BodyLayout{}).empty());
  CHECK((MatchGroups(BodyLayout{}, now) == std::vector<int>{-1}));
}

void TestHowFarTwoPosesAreApart() {
  Rig rig;
  std::vector<BodyBone> a(4), b(4);
  b[1] = Turned(90);   // two metres of chain behind it go round a quarter
  const PoseApart apart = Compare(a.data(), b.data(), rig.rest, rig.parents, 4, nullptr);
  CHECK(std::fabs(apart.degrees - 90) < 0.01f && apart.turned == 1);
  CHECK(std::fabs(apart.centimetres - 282.84f) < 0.1f && apart.moved == 3);
  const uint8_t skip[4] = {0, 1, 1, 1};
  CHECK(Compare(a.data(), b.data(), rig.rest, rig.parents, 4, skip).degrees == 0);
  b[1].turn_is = BodyIs::Live;
  CHECK(Compare(a.data(), b.data(), rig.rest, rig.parents, 4, nullptr).compared == 3);
}

void TestAWrittenFrameIsKnownAgain() {
  Rig rig;
  const uint64_t before = SumOfTurns(rig.frame, rig.channels, 4);
  rig.frame[48] = 0.25f;   // a shared one says nothing
  rig.frame[4] = 0.25f;    // nor does a place
  CHECK(SumOfTurns(rig.frame, rig.channels, 4) == before);
  rig.frame[13] = 0.25f;
  CHECK(SumOfTurns(rig.frame, rig.channels, 4) != before);
}

void TestABonesPlaceWithinTheBody() {
  Rig rig;
  std::vector<BodyBone> pose(4);
  float at[3] = {};
  CHECK(BoneWithin(pose.data(), rig.rest, rig.parents, 4, 3, at) && std::fabs(at[0] - 3) < 1e-6f && at[1] == 0 && at[2] == 0);
  pose[1] = Turned(90);   // the way it turns takes x to -z
  CHECK(BoneWithin(pose.data(), rig.rest, rig.parents, 4, 3, at) && std::fabs(at[0] - 1) < 1e-6f && std::fabs(at[2] + 2) < 1e-6f);
  CHECK(!BoneWithin(pose.data(), rig.rest, rig.parents, 4, -1, at) && !BoneWithin(pose.data(), rig.rest, rig.parents, 4, 4, at));
}

}  // namespace

int main() {
  TestReadingTellsRestFromValue();
  TestAPoseIsWrittenAndReadBack();
  TestSharedPlacesAreLeftAlone();
  TestPartOfAPose();
  TestThePartsOfABody();
  TestTheHandsOfABody();
  TestGroupsAreFoundAgain();
  TestHowFarTwoPosesAreApart();
  TestABonesPlaceWithinTheBody();
  TestAWrittenFrameIsKnownAgain();
  return test::Finish("body_channels_tests");
}
