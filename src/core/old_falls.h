#pragma once

// The falls in recordings made before 0.3.0. The game turns the whole body of one who is limp and keeps the first bone of
// its skeleton still in it, and only the way the body faced was recorded: the fallen stand upright in the film, with their
// hips at the floor. Their other bones are right, and so is where the hips were. Such a stretch is told by that bone, which
// does not move by a hair while the body does. As a body stops being limp the bone takes the whole lean over within one
// tick, and the hips stay where they are: from there on the recording shows how they lay, and how they came there follows
// from how far they had come down. Where it ends with somebody still limp, how they lie is told by the body itself
// (UpWhereTheyLie). A recording that has the lean of the body is not such a one: its first bone moves.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace gta6d {

struct BodyBone;
struct BodyRoot;

// Turns are x, y, z, w in the skeleton's axes: z up, y ahead. Those in the world have the film's heading as their turn about z.
struct OldFall {
  uint32_t from = 0, until = 0;          // its first and its last sample (kBodyTicks)
  float stood[4] = {0, 0, 0, 1};         // the first bone's turn in the world as they went limp
  float lies[4] = {0, 0, 0, 1};          // and at the end, when that is `known`
  float still[4] = {0, 0, 0, 1};         // its turn within the body, all along
  float faces = 0;                       // the heading at the end, radians
  bool known = false;
  std::vector<uint32_t> times;           // of its samples,
  std::vector<float> down;               // and how much of the way from the one turn to the other is behind them then
};
// `roots`: every sample of a track, in the order of time (core/body_track.h RootsOf).
std::vector<OldFall> OldFallsOf(const std::vector<BodyRoot>& roots);
// The one a moment lies in; null for none.
const OldFall* OldFallAt(const std::vector<OldFall>& falls, double ticks);
// Turns the first bone `root` of the pose at a moment as the body was turned then: `body` is where the body was, `lies`
// OldFall::lies or what LiesSo gives.
void LeanOver(const OldFall& fall, const float lies[4], double ticks, const BodyBone& body, BodyBone* root);

// A joint of a body that lies: where it is within the body, metres, how thick the body is round it, and whether it is one of
// those at the ends, which come down on the ground when nobody holds them.
struct LyingPoint {
  float place[3] = {};
  float thick = 0;
  bool end = false;
};
struct LyingJoint {
  const char* bone;
  float thick;
  bool end;
};
inline constexpr LyingJoint kLyingJoints[] = {
    {"skel_pelvis", 0.10f, false},     {"skel_spine3", 0.10f, false},     {"skel_neck1", 0.07f, false},   {"skel_l_upperarm", 0.07f, false},
    {"skel_r_upperarm", 0.07f, false}, {"skel_head", 0.12f, true},        {"skel_l_forearm", 0.045f, true}, {"skel_r_forearm", 0.045f, true},
    {"skel_l_hand", 0.035f, true},     {"skel_r_hand", 0.035f, true},     {"skel_l_calf", 0.06f, true},   {"skel_r_calf", 0.06f, true},
    {"skel_l_foot", 0.045f, true},     {"skel_r_foot", 0.045f, true},     {"skel_l_toe0", 0.03f, true},   {"skel_r_toe0", 0.03f, true},
};
// Which way is up for a body that lies on the ground, within the body: the one with which its ends lie lowest over the
// lowest of it. Of 11 falls whose end is known it is within 13 degrees of what was recorded, on its back or its belly as it
// was. False with too few of its joints.
bool UpWhereTheyLie(const std::vector<LyingPoint>& points, float up[3]);
// OldFall::lies for one that ends limp, facing as it was recorded.
void LiesSo(const OldFall& fall, const float up[3], float lies[4]);
// How far apart two such turns have what is up for the body, in degrees: whichever way it points on the ground.
float UpsApart(const float a[4], const float b[4]);

}  // namespace gta6d
