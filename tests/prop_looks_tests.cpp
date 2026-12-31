// Which objects of a recording have their skeleton recorded (core/prop_looks.h), and what a film keeps of them.

#include "core/bags.h"
#include "core/prop_looks.h"

#include <cmath>
#include <vector>

#include "check.h"
#include "core/film_tracks.h"

using namespace gta6d;

namespace {

RestBone Rest(float up) {
  RestBone bone{};
  bone.turn[3] = 1;
  bone.place[2] = up;
  bone.size[0] = bone.size[1] = bone.size[2] = 1;
  return bone;
}

// The game's own numbers for a bone at rest are values too, and say nothing of a shape.
void WhatIsOffItsRest() {
  const std::vector<RestBone> rest = {Rest(0), Rest(0.1f), Rest(0.2f)};
  std::vector<BodyBone> pose(3);
  CHECK(!HowFarOffRest(pose.data(), rest.data(), 3).any());
  for (size_t i = 0; i < 3; ++i) {
    pose[i].turn_is = pose[i].place_is = pose[i].size_is = BodyIs::Value;
    pose[i].place[2] = rest[i].place[2] + 0.001f;
  }
  OffItsRest off = HowFarOffRest(pose.data(), rest.data(), 3);
  CHECK(!off.any() && std::fabs(off.centimetres - 0.1f) < 0.01f);
  pose[1].turn[0] = std::sin(0.2f);
  pose[1].turn[3] = std::cos(0.2f);
  pose[2].size[1] = 1.2f;
  off = HowFarOffRest(pose.data(), rest.data(), 3);
  CHECK(off.bones == 2 && std::fabs(off.degrees - 22.9f) < 0.2f && std::fabs(off.size - 0.2f) < 0.001f);
  for (BodyBone& bone : pose) bone.turn_is = bone.place_is = bone.size_is = BodyIs::Live;   // nothing is known of it
  CHECK(!HowFarOffRest(pose.data(), rest.data(), 3).any());
}

// One whose skeleton comes a second after it is not given up at the first look.
void ItsSkeletonComesLater() {
  PropLook look;
  int looks = 0;
  double had = -1;
  for (int tick = 0; tick < 600 && had < 0; ++tick) {
    const double now = tick / 60.0;
    if (!look.Due(now)) continue;
    ++looks;
    if (now >= 1.1) had = now;
    else look.HasNone(now);
  }
  CHECK(had > 0 && had < 1.4 && looks <= 6);
  for (int tick = 0; tick < 60 * 60; ++tick) {   // and what never has one costs a look every five seconds
    const double now = 10 + tick / 60.0;
    if (!look.Due(now)) continue;
    ++looks;
    look.HasNone(now);
  }
  CHECK(looks < 30 && looks > 15);
  look.Never();
  CHECK(!look.Due(1e9));
}

void WhoHasATrack() {
  int instead = 5;
  std::vector<PropWorth> all;
  // The money of a table: a few of it, and there is room left for the bag.
  for (int i = 0; i < 29; ++i) {
    if (PropGetsATrack(all, 0x3c10, false, &instead)) all.push_back({0x3c10, false, 100});
    CHECK(instead == -1);
  }
  CHECK(all.size() == kLooseOfAModel && PropGetsATrack(all, 0x63c1, false, &instead) && instead == -1);
  // Full of loose things: one on somebody's back takes the place of the one that was there the shortest, one that lies about does not.
  while (all.size() < kPropTracks) all.push_back({0x100 + all.size(), false, 200});
  all[7].samples = 20;
  CHECK(!PropGetsATrack(all, 0x999, false, &instead) && instead == -1);
  CHECK(PropGetsATrack(all, 0x3c10, true, &instead) && instead == 7);
  for (PropWorth& one : all) one.held = true;
  CHECK(!PropGetsATrack(all, 0x63c1, true, &instead) && instead == -1);
}

BodyTrack TrackOf(uint64_t model, bool prop, int samples) {
  BodyTrack track;
  track.model = model;
  track.feet_below = prop ? kPropTrackFeet : 1.0f;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups.push_back({0x1234, 2});
  std::vector<BodyBone> bones(2);
  BodyBone body;
  body.place_is = BodyIs::Value;
  for (int i = 0; i < samples; ++i) {
    bones[1].turn_is = BodyIs::Value;
    bones[1].turn[0] = std::sin(0.3f);
    bones[1].turn[3] = std::cos(0.3f);
    writer.Add(i * 3.0, layout, body, bones.data(), bones.size());
  }
  writer.Finish();
  return track;
}

// A street with more people than a film keeps tracks of, and the bag of one of them, added last as the recorder does it.
void ABagInACrowdIsKept() {
  BodyFile file;
  for (int i = 0; i < 100; ++i) file.tracks.push_back(TrackOf(0x10, false, 4 + i % 3));
  file.tracks.push_back(TrackOf(0x63c1, true, 3));
  const std::vector<int> now = KeepTracks(&file, {0, 1, 2}, {}, kBodyMostTracks);
  CHECK(file.tracks.size() == kBodyMostTracks && now.back() >= 0 && file.tracks[static_cast<size_t>(now.back())].is_prop());
}

// The hands of somebody in a crowd are looked at every few seconds, and what they carry with them: between two looks it has its shape.
void ItsShapeBetweenTwoLooks() {
  const BodyTrack track = TrackOf(0x63c1, true, 3);
  BodyReader reader;
  BodyPose pose;
  CHECK(reader.AtKept(track, 4.5, &pose) && pose.bones.size() == 2);
  if (pose.bones.size() == 2) CHECK(pose.bones[1].turn_is == BodyIs::Value && std::fabs(pose.bones[1].turn[0] - std::sin(0.3f)) < 1e-3f);
}

}  // namespace

// A bag of the crew's is full as its bones rest, but for its strap, which is the game's to show. Other things are left as they are.
void AFullBag() {
  CHECK(IsALootBag(0x63C15DFB3B6BAB3F) && IsALootBag(0xB0AD09C94AAE77B6) && !IsALootBag(0x3B93627D58ED76D7) && !IsALootBag(0));
  const std::vector<BodyBone> full = FullLootBag(kLootBagBones);
  CHECK(full.size() == kLootBagBones && FullLootBag(12).empty());
  int live = 0;
  for (const BodyBone& bone : full) {
    CHECK(bone.turn_is == BodyIs::Rest && bone.place_is == BodyIs::Rest);
    live += bone.size_is == BodyIs::Live;
  }
  CHECK(live == 1 && full[kLootBagStrap].size_is == BodyIs::Live);
}

int main() {
  AFullBag();
  WhatIsOffItsRest();
  ItsSkeletonComesLater();
  WhoHasATrack();
  ABagInACrowdIsKept();
  ItsShapeBetweenTwoLooks();
  return test::Finish("prop_looks_tests");
}
