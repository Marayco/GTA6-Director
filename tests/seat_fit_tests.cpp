// An actor fitted to what it sits or leans on (core/seat_fit.h): bodies of a man's and a woman's size in several sitting
// poses, and crates, benches, slopes and logs met by lines as the game's would meet them.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/pose_track.h"
#include "core/seat_fit.h"

using namespace gta6d;

namespace {

constexpr float kDegree = 0.0174532925f;

struct V3 {
  float x, y, z;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// A thing of flat faces: a point is in it when it is behind all of them.
struct Face {
  V3 n;
  float d;
};
struct Solid {
  std::vector<Face> faces;
  uint64_t entity = 0;
};
using World = std::vector<Solid>;

// A box around `middle` (its foot), `w` wide, `h` high and `d` deep, its front turned to look along the heading.
Solid Box(V3 middle, float w, float h, float d, float heading, uint64_t entity) {
  const float a = heading * kDegree;
  const V3 out = {-std::sin(a), 0, -std::cos(a)}, side = {-out.z, 0, out.x}, up = {0, 1, 0};
  Solid box;
  box.entity = entity;
  box.faces = {{out, Dot(out, middle) + d / 2},   {out * -1, d / 2 - Dot(out, middle)}, {side, Dot(side, middle) + w / 2},
               {side * -1, w / 2 - Dot(side, middle)}, {up, middle.y + h},              {up * -1, -middle.y}};
  return box;
}
// The same with its top going down towards the front, by `slope` degrees from its middle.
Solid Sloped(V3 middle, float w, float h, float d, float slope, uint64_t entity) {
  Solid box = Box(middle, w, h, d, 0, entity);
  const V3 n = {0, std::cos(slope * kDegree), -std::sin(slope * kDegree)};
  box.faces[4] = {n, Dot(n, {middle.x, middle.y + h, middle.z})};
  return box;
}
// A log or a barrel lying across.
Solid Log(V3 middle, float w, float radius, uint64_t entity) {
  Solid log;
  log.entity = entity;
  log.faces = {{{1, 0, 0}, middle.x + w / 2}, {{-1, 0, 0}, w / 2 - middle.x}};
  for (int k = 0; k < 24; ++k) {
    const float a = 15.0f * kDegree * static_cast<float>(k);
    const V3 n = {0, std::sin(a), std::cos(a)};
    log.faces.push_back({n, Dot(n, middle) + radius});
  }
  return log;
}
const Solid kGround = Box({0, -2, 0}, 60, 2, 60, 0, 0);

int g_lines = 0;
// `within`: a line that begins inside a thing meets the face it goes out by.
RayFn Rays(World world, bool within = false) {
  world.push_back(kGround);
  return [world, within](const float from[3], const float to[3]) {
    ++g_lines;
    RayHit best;
    float nearest = 2;
    const V3 a = {from[0], from[1], from[2]}, way = V3{to[0], to[1], to[2]} - a;
    for (const Solid& solid : world) {
      float enter = 0, leave = 1;
      const Face *by = nullptr, *last = nullptr;
      for (const Face& face : solid.faces) {
        const float over = Dot(face.n, a) - face.d, along = Dot(face.n, way);
        if (std::fabs(along) < 1e-9f) {
          if (over > 0) leave = -1;
        } else if (along < 0) {
          if (-over / along > enter) enter = -over / along, by = &face;
        } else if (-over / along < leave) {
          leave = -over / along, last = &face;
        }
      }
      if (within && !by && last && leave >= 0) by = last, enter = leave;
      if (!by || enter > leave || enter >= nearest) continue;   // one that begins inside meets no face
      nearest = enter;
      best.hit = true;
      best.entity = solid.entity;
      const V3 at = a + way * enter;
      best.point[0] = at.x, best.point[1] = at.y, best.point[2] = at.z;
      best.normal[0] = by->n.x, best.normal[1] = by->n.y, best.normal[2] = by->n.z;
    }
    return best;
  };
}

struct Pose {
  float thigh = 0;         // degrees below level
  float shin = 0;          // degrees ahead of straight down
  float back = 0;          // degrees the back leans behind
  float splay = 12;        // degrees each thigh goes aside
  float up[2] = {0, 0};    // one leg raised, degrees
};
constexpr float kMan = 0.44f, kWoman = 0.40f;

int Joint(const char* key) { return PoseJointOf(key); }
V3 Of(const PosedBody& body, const char* key) {
  const float* at = body.joints[static_cast<size_t>(Joint(key))].at;
  return {at[0], at[1], at[2]};
}

// A body with the middle of its hips at `hips`, facing the heading.
PosedBody Body(V3 hips, float heading, float u, const Pose& pose) {
  const float a = heading * kDegree;
  const V3 ahead = {-std::sin(a), 0, -std::cos(a)}, right = {-ahead.z, 0, ahead.x}, up = {0, 1, 0};
  const float turn[3] = {0, heading, 0};
  PosedBody body;
  body.root = QuatOfTurn(turn);
  body.joints.resize(PoseJoints().size());
  const auto put = [&](const std::string& key, V3 at) {
    JointPlace& place = body.joints[static_cast<size_t>(Joint(key.c_str()))];
    place.there = true;
    place.turn = body.root;
    place.at[0] = at.x, place.at[1] = at.y, place.at[2] = at.z;
  };
  const V3 spine = up * std::cos(pose.back * kDegree) - ahead * std::sin(pose.back * kDegree);
  put("hips", hips + spine * (0.05f * u));
  put("belly", hips + spine * (0.3f * u));
  put("chest", hips + spine * (0.8f * u));
  put("neck", hips + spine * (1.2f * u));
  put("head", hips + spine * (1.45f * u));
  for (int s = 0; s < 2; ++s) {
    const float side = s == 0 ? -1.0f : 1.0f;
    const std::string l = s == 0 ? "l-" : "r-";
    const float down = (pose.thigh - pose.up[s]) * kDegree, aside = pose.splay * kDegree, fore = pose.shin * kDegree;
    const V3 hip = hips + right * (side * 0.2f * u);
    const V3 knee = hip + (ahead * std::cos(aside) + right * (side * std::sin(aside))) * (u * std::cos(down)) - up * (u * std::sin(down));
    const V3 ankle = knee + ahead * (0.97f * u * std::sin(fore)) - up * (0.97f * u * std::cos(fore));
    put(l + "thigh", hip);
    put(l + "calf", knee);
    put(l + "foot", ankle);
    put(l + "toes", ankle + ahead * (0.36f * u) - up * (0.15f * u));
    const V3 shoulder = hips + spine * (1.1f * u) + right * (side * 0.4f * u);
    const V3 elbow = shoulder - spine * (0.62f * u) + ahead * (0.1f * u);
    const V3 hand = elbow + ahead * (0.5f * u) - up * (0.1f * u);
    put(l + "shoulder", hips + spine * (1.05f * u) + right * (side * 0.05f * u));
    put(l + "arm", shoulder);
    put(l + "forearm", elbow);
    put(l + "hand", hand);
    for (const char* finger : {"thumb", "index", "middle", "ring", "little"}) put(l + finger, hand + ahead * (0.2f * u));
  }
  put("jaw", Of(body, "head"));
  return body;
}

bool Goes(const std::vector<LimbIn>& limbs, const std::string& name) {
  return std::any_of(limbs.begin(), limbs.end(), [&](const LimbIn& one) { return one.name == name; });
}

// The body as the film's mark and pose have it afterwards, built up again joint by joint.
bool FilmHasIt(const PosedBody& was, const std::vector<PoseTrack>& pose, const BodyFit& fit) {
  PosedBody moved = was;
  MoveWhole(&moved, fit.about, fit.turn, fit.move);
  const std::vector<PoseTrack> after = PoseWith(pose, 0, fit.joints);
  const auto turn_in = [](const std::vector<PoseTrack>& in, size_t j) {
    float turn[3] = {}, move[3] = {};
    for (const PoseTrack& track : in) {
      if (track.joint == PoseJoints()[j].key) PoseAt(track, 0, turn, move);
    }
    return QuatOfTurn(turn);
  };
  PosedBody now = moved;
  for (size_t j = 0; j < now.joints.size(); ++j) {
    const int above = PoseJoints()[j].parent;
    const Quat old_above = above < 0 ? moved.root : moved.joints[static_cast<size_t>(above)].turn;
    const Quat new_above = above < 0 ? now.root : now.joints[static_cast<size_t>(above)].turn;
    // What the joint is without its own turn, in the directions of the one it hangs on.
    const Quat rest = Times(Times(Back(old_above), moved.joints[j].turn), Back(turn_in(pose, j)));
    now.joints[j].turn = Times(new_above, Times(rest, turn_in(after, j)));
    if (above >= 0) {
      const float *at = moved.joints[j].at, *from = moved.joints[static_cast<size_t>(above)].at;
      const float off[3] = {at[0] - from[0], at[1] - from[1], at[2] - from[2]};
      float in[3], to[3];
      Turned(Back(old_above), off, in);
      Turned(new_above, in, to);
      for (int i = 0; i < 3; ++i) now.joints[j].at[i] = now.joints[static_cast<size_t>(above)].at[i] + to[i];
    }
    for (int i = 0; i < 3; ++i) {
      if (std::fabs(now.joints[j].at[i] - fit.body.joints[j].at[i]) > 0.004f) return false;
    }
  }
  return true;
}

bool g_ok = true;
void Expect(bool ok, const std::string& where, const char* what) {
  if (!ok) std::printf("  %s: %s\n", where.c_str(), what);
  CHECK(ok);
  g_ok = g_ok && ok;
}

struct Seat {
  float top;           // its height
  float front;         // how far along -z its front goes
  float floor = 0;     // what the feet stand on
};
void Told(const PosedBody& body) {
  for (const char* key : {"l-thigh", "l-calf", "l-foot", "l-toes", "r-calf", "r-foot"}) {
    const V3 at = Of(body, key);
    std::printf("    %s %.3f %.3f %.3f\n", key, at.x, at.y, at.z);
  }
}
// What holds of everyone who sits well on a thing whose front looks along -z.
BodyFit SitsOn(const World& world, const PosedBody& body, float u, const Seat& seat, const std::string& where, float slack = 0.02f) {
  const RayFn ray = Rays(world);
  std::vector<PoseTrack> pose;
  PoseTrack bent;   // turned by hand before: the fit goes on from there
  bent.joint = "l-calf";
  bent.keys.push_back({});
  bent.keys.back().turn[2] = 20;
  pose.push_back(bent);
  g_ok = true;
  g_lines = 0;
  const BodyFit fit = FitToSeat(body, pose, 0, true, ray);
  const int lines = g_lines;
  Expect(fit.kind == FitKind::Seat, where, fit.why.c_str());
  if (fit.kind != FitKind::Seat) return fit;
  const std::vector<LimbIn> limbs = LimbsThrough(fit.body, ray);
  Expect(limbs.empty(), where, limbs.empty() ? "" : limbs.front().name);
  const V3 left = Of(fit.body, "l-thigh"), right = Of(fit.body, "r-thigh");
  const float seat_gap = (left.y + right.y) / 2 - seat.top;
  Expect(seat_gap > 0.2f * u && seat_gap < 0.3f * u + slack, where, "the seat rests on the top");
  for (const char* side : {"l-", "r-"}) {
    const V3 knee = Of(fit.body, (std::string(side) + "calf").c_str()), ankle = Of(fit.body, (std::string(side) + "foot").c_str());
    Expect(-knee.z > seat.front + 0.03f && -knee.z < seat.front + 0.4f, where, "the knees are just past the edge");
    Expect(-ankle.z > seat.front, where, "the shins are in front of it");
    Expect(ankle.y > seat.floor + 0.18f * u, where, "no foot is in the floor");
  }
  Expect(FilmHasIt(body, pose, fit), where, "the film's mark and pose have it so");
  const BodyFit again = FitToSeat(fit.body, PoseWith(pose, 0, fit.joints), 0, true, ray);
  Expect(again.kind == FitKind::Seat && again.turn == 0 && std::hypot(again.move[0], again.move[1], again.move[2]) < 0.01f + slack, where, "fitted again it stays");
  Expect(lines < 700, where, "few lines");
  if (!g_ok) {
    std::printf("    turn %.1f move %.3f %.3f %.3f floor %d\n", fit.turn, fit.move[0], fit.move[1], fit.move[2], fit.floor ? 1 : 0);
    Told(fit.body);
  }
  return fit;
}

const Pose kChair = {0, 0, 5, 12, {0, 0}};
const Pose kTucked = {0, -25, 0, 15, {0, 0}};
const Pose kStretched = {10, 45, 15, 10, {0, 0}};
const Pose kLedge = {5, 10, 0, 8, {0, 0}};
const Pose kLow = {-35, 5, -10, 10, {0, 0}};
const Pose kPoses[] = {kChair, kTucked, kStretched, kLedge, kLow};

void TestACrate() {
  // Hips 0.55 over the ground, the crate lower, as high and higher; a man and a woman; each pose; stood in several places.
  int n = 0;
  for (float high : {0.3f, 0.45f, 0.6f, 0.9f}) {
    const World world = {Box({0, 0, 0}, 0.9f, high, 0.8f, 0, 7)};
    for (float u : {kMan, kWoman}) {
      for (const Pose& pose : kPoses) {
        for (const V3& at : {V3{0.1f, 0.55f, 0.3f}, V3{-0.2f, 0.55f, -0.25f}, V3{0.3f, 0.55f, -0.5f}}) {
          const std::string where = "crate " + std::to_string(high) + " u " + std::to_string(u) + " pose " + std::to_string(&pose - kPoses) + " place " + std::to_string(n++ % 3);
          const BodyFit fit = SitsOn(world, Body(at, 0, u, pose), u, {high, 0.4f}, where);
          Expect(fit.on.entity == 7, where, "it is the crate");
          Expect(std::fabs(fit.turn) < 0.01f, where, "facing the edge it keeps its heading");
          // The floor is in reach from a chair's height, and from a high crate with the thighs going down over its edge.
          if (high < 0.61f) Expect(fit.floor, where, "the feet are on the floor");
          if (high > 0.8f) Expect(!fit.floor, where, "the feet hang");
          const float behind = (Of(fit.body, "l-thigh").z + Of(fit.body, "r-thigh").z) / 2 + 0.4f;
          Expect(behind > 0.08f && behind < 0.45f, where, "the hips are on the crate");
          if (high == 0.6f && u == kMan) Expect(behind < 0.2f, where, "near its edge for the feet to reach the floor");
          if (fit.floor) {
            const float sole = std::min(Of(fit.body, "l-foot").y, Of(fit.body, "r-foot").y) - 0.21f * u;
            Expect(std::fabs(sole) < 0.02f, where, "the soles on the ground");
          }
        }
      }
    }
  }
}

void TestALegThroughTheCrate() {
  // As the clip has him: on the crate's top, but too far back, so that both shins go down through it.
  const World world = {Box({0, 0, 0}, 1.2f, 0.6f, 0.9f, 0, 7)};
  const PosedBody body = Body({0, 0.6f + 0.11f, 0.1f}, 0, kMan, kChair);
  const RayFn ray = Rays(world);
  const std::vector<LimbIn> limbs = LimbsThrough(body, ray);
  CHECK(Goes(limbs, "Right shin") && Goes(limbs, "Left shin") && Goes(limbs, "Right foot"));
  CHECK(!Goes(limbs, "Right thigh") && !Goes(limbs, "Body") && !Goes(limbs, "Left hand"));
  for (const LimbIn& one : limbs) CHECK(one.into.entity == 7 && one.depth > 0.05f && one.depth < 0.5f);
  CHECK(LimbsSaid(limbs, "the crate") == "Both shins go into the crate");
  CHECK(LimbsSaid({}, "the crate").empty());
  SitsOn(world, body, kMan, {0.6f, 0.45f}, "leg through the crate");
  // One leg alone in it: half his seat beyond the crate's end.
  const World aside = {Box({0.6f, 0, 0}, 1.2f, 0.6f, 0.9f, 0, 7)};
  const std::vector<LimbIn> right = LimbsThrough(body, Rays(aside));
  CHECK(Goes(right, "Right shin") && !Goes(right, "Left shin"));
  CHECK(LimbsSaid(right, "the crate") == "Right shin goes into the crate");
  std::vector<LimbIn> two(2);
  two[0].name = "Right thigh", two[1].name = "Body";
  CHECK(LimbsSaid(two, "the wall") == "Right thigh and body go into the wall");
  two.push_back({});
  two[2].name = "Head";
  CHECK(LimbsSaid(two, "the wall") == "Right thigh and 2 more go into the wall");
}

void TestWhatOnlyTouches() {
  // Sitting as he should, feet on the ground, hands on the knees; leaning at a wall; standing.
  const World chair = {Box({0, 0, 0.3f}, 0.9f, 0.45f, 0.6f, 0, 7)};
  CHECK(LimbsThrough(Body({0, 0.45f + 0.11f, 0.34f}, 0, kMan, kChair), Rays(chair)).empty());
  // The thighs pressed 4 cm into it, the soles into the ground.
  CHECK(LimbsThrough(Body({0, 0.45f + 0.07f, 0.34f}, 0, kMan, kChair), Rays({Box({0, 0, 0.3f}, 0.9f, 0.45f, 0.6f, 0, 7)})).empty());
  Pose stand;
  stand.thigh = 88;
  stand.splay = 0;
  const PosedBody standing = Body({0, 0.95f, 0}, 0, kMan, stand);
  CHECK(LimbsThrough(standing, Rays({Box({0, 0, 0.15f}, 3, 3, 0.02f, 0, 7)})).empty());
  // A body that nothing is known of.
  CHECK(LimbsThrough(PosedBody{}, Rays({})).empty());
  CHECK(FitToSeat(PosedBody{}, {}, 0, true, Rays({})).kind == FitKind::None);
}

void TestTwoCrates() {
  // A taller one beside the lower one: he sits on the one his hips are at, whole and clear of the other.
  const World world = {Box({0, 0, 0}, 0.8f, 0.5f, 0.8f, 0, 7), Box({0.8f, 0, 0}, 0.8f, 0.8f, 0.8f, 0, 8)};
  const BodyFit low = SitsOn(world, Body({0.3f, 0.58f, 0.1f}, 0, kMan, kChair), kMan, {0.5f, 0.4f}, "the lower of two");
  CHECK(low.on.entity == 7);
  CHECK(Of(low.body, "r-thigh").x < 0.33f);
  const BodyFit high = SitsOn(world, Body({0.65f, 0.9f, 0.1f}, 0, kWoman, kChair), kWoman, {0.8f, 0.4f}, "the higher of two");
  CHECK(high.on.entity == 8);
  CHECK(Of(high.body, "l-thigh").x > 0.45f);
  // Two as high side by side are one seat.
  const World even = {Box({-0.4f, 0, 0}, 0.8f, 0.5f, 0.8f, 0, 7), Box({0.4f, 0, 0}, 0.8f, 0.5f, 0.8f, 0, 8)};
  const BodyFit both = SitsOn(even, Body({0, 0.6f, 0.1f}, 0, kMan, kChair), kMan, {0.5f, 0.4f}, "two as one");
  CHECK(std::fabs(both.move[0]) < 0.02f);
}

void TestTurnedAside() {
  // Facing along a long bench, into it, and slantwise.
  const World bench = {Box({0, 0, 0}, 6, 0.45f, 0.5f, 0, 7)};
  const BodyFit along = FitToSeat(Body({0, 0.5f, -0.1f}, 90, kMan, kChair), {}, 0, true, Rays(bench));
  CHECK(along.kind == FitKind::Seat && std::fabs(std::fabs(along.turn) - 90) < 1);
  CHECK(LimbsThrough(along.body, Rays(bench)).empty());
  const World deck = {Box({0, 0, 2.6f}, 6, 0.45f, 6, 0, 7)};
  const BodyFit into = SitsOn(deck, Body({0, 0.5f, -0.2f}, 170, kMan, kChair), kMan, {0.45f, 0.4f}, "facing into it");
  CHECK(std::fabs(std::fabs(into.turn) - 170) < 1);
  const BodyFit slant = SitsOn({Box({0, 0, 0}, 3, 0.45f, 0.8f, 0, 7)}, Body({0, 0.5f, 0}, 30, kMan, kChair), kMan, {0.45f, 0.4f}, "slantwise");
  CHECK(std::fabs(slant.turn + 5) < 0.01f);   // to where 25 degrees are left
  // One who may not be turned is told so.
  const BodyFit fixed = FitToSeat(Body({0, 0.5f, -0.2f}, 170, kMan, kChair), {}, 0, false, Rays(deck));
  CHECK(fixed.kind == FitKind::None && !fixed.why.empty());
  // A crate that stands askew: turned to look out from the edge nearest.
  const World askew = {Box({0, 0, 0}, 0.9f, 0.5f, 0.9f, 25, 7), Box({-0.9f, 0, -1.0f}, 1.2f, 2, 0.5f, 60, 9)};
  const BodyFit out = FitToSeat(Body({0, 0.58f, 0}, 25, kMan, kChair), {}, 0, true, Rays(askew));
  CHECK(out.kind == FitKind::Seat && LimbsThrough(out.body, Rays(askew)).empty());
}

void TestSmallAndThin() {
  // A post's top smaller than the hips, and a bench as deep as a board.
  const BodyFit post = SitsOn({Box({0, 0, 0}, 0.2f, 0.6f, 0.2f, 0, 7)}, Body({0.1f, 0.66f, 0.15f}, 0, kMan, kChair), kMan, {0.6f, 0.1f}, "a post", 0.03f);
  CHECK(std::fabs((Of(post.body, "l-thigh").x + Of(post.body, "r-thigh").x) / 2) < 0.03f);
  // Only a board: its underside is free, the legs may swing under it.
  World bench = {Box({0, 0.4f, 0}, 1.8f, 0.05f, 0.3f, 0, 7)};
  const BodyFit board = SitsOn(bench, Body({0.2f, 0.5f, 0.2f}, 0, kWoman, kTucked), kWoman, {0.45f, 0.15f}, "a thin bench");
  CHECK(board.floor);
  CHECK(Of(board.body, "l-thigh").z < 0.12f);
  // With a back to it the body stays clear of that.
  bench.push_back(Box({0, 0.45f, 0.17f}, 1.8f, 0.4f, 0.04f, 0, 7));
  SitsOn(bench, Body({0.2f, 0.5f, 0.2f}, 0, kMan, kChair), kMan, {0.45f, 0.15f}, "a bench with a back");
}

void TestSlopedAndRound() {
  for (float u : {kMan, kWoman}) {
    SitsOn({Sloped({0, 0, 0}, 1.6f, 0.6f, 1.2f, 15, 7)}, Body({0, 0.7f, 0.1f}, 0, u, kLedge), u, {0.52f, 0.6f}, "a slope down", 0.05f);
    SitsOn({Sloped({0, 0, 0}, 1.6f, 0.5f, 1.0f, -12, 7)}, Body({0, 0.6f, 0.1f}, 0, u, kChair), u, {0.52f, 0.5f}, "a slope up", 0.08f);
    const BodyFit log = SitsOn({Log({0, 0.3f, 0}, 2, 0.3f, 7)}, Body({0.1f, 0.66f, 0.1f}, 0, u, kChair), u, {0.58f, 0.2f}, "a log", 0.06f);
    CHECK(std::fabs(Of(log.body, "l-thigh").z) < 0.25f);
  }
}

void TestAHighWall() {
  // Beside a wall whose top is out of reach there is no seat, and the ground is none for one who sits on something.
  const World world = {Box({0, 0, 0.6f}, 6, 3, 1, 0, 7)};
  const BodyFit none = FitToSeat(Body({0, 0.55f, -0.1f}, 0, kMan, kChair), {}, 0, true, Rays(world));
  CHECK(none.kind == FitKind::None && !none.why.empty());
  // Standing with the back a hand's breadth from it, he is brought to it; stuck in it by the hand, out.
  Pose stand;
  stand.thigh = 85;
  stand.splay = 2;
  for (float at : {-0.35f, 0.05f}) {
    const BodyFit lean = FitToSeat(Body({0, 0.93f, at}, 0, kMan, stand), {}, 0, true, Rays(world));
    CHECK(lean.kind == FitKind::Lean && lean.move[1] == 0);
    const float back = Of(lean.body, "chest").z;
    CHECK(back > 0.1f - 0.13f && back < 0.1f - 0.09f);
    CHECK(LimbsThrough(lean.body, Rays(world)).empty());
  }
  CHECK(FitToSeat(Body({0, 0.93f, -3}, 0, kMan, stand), {}, 0, true, Rays(world)).kind == FitKind::None);
}

void TestPerchedAndLying() {
  // Half sitting on a table's edge, the legs nearly straight.
  Pose half;
  half.thigh = 50;
  half.shin = 20;
  const World table = {Box({0, 0, 0}, 1.6f, 0.75f, 0.8f, 0, 7)};
  for (const V3& at : {V3{0, 0.78f, -0.2f}, V3{0, 0.9f, -0.45f}}) {
    const BodyFit fit = FitToSeat(Body(at, 0, kMan, half), {}, 0, true, Rays(table));
    CHECK(fit.kind == FitKind::Seat && fit.floor);
    CHECK(LimbsThrough(fit.body, Rays(table)).empty());
    CHECK(std::fabs(Of(fit.body, "l-thigh").y - (0.75f + 0.11f)) < 0.02f && std::fabs(Of(fit.body, "l-thigh").z + 0.4f) < 0.08f);
  }
  // Lying on the back, and with the legs crossed on it: laid on the top, no edge asked for.
  PosedBody lying = Body({0, 0.5f, 0.2f}, 0, kMan, {-5, 85, 90, 8, {0, 0}});
  const World bed = {Box({0, 0, 0}, 1.6f, 0.6f, 2.4f, 0, 7)};
  const BodyFit rest = FitToSeat(lying, {}, 0, true, Rays(bed));
  CHECK(rest.kind == FitKind::Rest && rest.joints.empty() && rest.turn == 0);
  CHECK(Of(rest.body, "chest").y > 0.68f && Of(rest.body, "chest").y < 0.75f);
  CHECK(LimbsThrough(rest.body, Rays(bed)).empty());
}

void TestALimbAlone() {
  // A hand in a crate beside him, a foot in the kerb before him: that limb comes out, the rest stays.
  const World world = {Box({0, 0, 0.3f}, 0.8f, 0.45f, 0.6f, 0, 7), Box({0.45f, 0, -0.1f}, 0.36f, 0.85f, 0.4f, 0, 8)};
  const PosedBody body = Body({0, 0.45f + 0.11f, 0.34f}, 0, kMan, kChair);
  PosedBody aside = body;
  const float out[3] = {0, 0, 30};
  TurnAt(&aside, Joint("r-arm"), QuatOfTurn(out));
  const RayFn ray = Rays(world);
  const std::vector<LimbIn> limbs = LimbsThrough(aside, ray);
  CHECK(!limbs.empty() && limbs.front().into.entity == 8);
  if (!limbs.empty()) {
    const BodyFit fit = BringOut(aside, {}, 0, limbs.front(), true, ray);
    CHECK(fit.kind == FitKind::Limb && !fit.joints.empty() && fit.joints.size() <= 2 && fit.move[0] == 0);
    CHECK(!Goes(LimbsThrough(fit.body, ray), limbs.front().name));
    CHECK(FilmHasIt(aside, {}, fit));
  }
  const World kerb = {Box({0, 0, 0.3f}, 0.8f, 0.45f, 0.6f, 0, 7), Box({0.2f, 0, -0.25f}, 0.4f, 0.15f, 0.3f, 0, 8)};
  const std::vector<LimbIn> feet = LimbsThrough(body, Rays(kerb));
  CHECK(!feet.empty());
  if (!feet.empty()) {
    const BodyFit fit = BringOut(body, {}, 0, feet.front(), true, Rays(kerb));
    CHECK(fit.kind == FitKind::Limb && !Goes(LimbsThrough(fit.body, Rays(kerb)), feet.front().name));
  }
}

void TestLinesFromWithin() {
  // A game that tells of the face a line leaves a thing by is told the same limbs, and the same fit.
  const World world = {Box({0, 0, 0}, 1.2f, 0.6f, 0.9f, 0, 7), Box({0.9f, 0, -0.2f}, 0.3f, 1.2f, 0.3f, 0, 8)};
  const PosedBody body = Body({0, 0.6f + 0.11f, 0.1f}, 0, kMan, kChair);
  const std::vector<LimbIn> outside = LimbsThrough(body, Rays(world)), within = LimbsThrough(body, Rays(world, true));
  CHECK(!outside.empty() && within.size() == outside.size());
  for (size_t i = 0; i < std::min(outside.size(), within.size()); ++i) {
    CHECK(std::string(outside[i].name) == within[i].name && std::fabs(outside[i].depth - within[i].depth) < 0.01f);
  }
  const BodyFit one = FitToSeat(body, {}, 0, true, Rays(world)), other = FitToSeat(body, {}, 0, true, Rays(world, true));
  CHECK(one.kind == other.kind && std::fabs(one.move[2] - other.move[2]) < 0.005f && std::fabs(one.move[1] - other.move[1]) < 0.005f);
}

void TestTwoThingsAtOnce() {
  // Only what goes into the same thing is told with it.
  std::vector<LimbIn> limbs(3);
  limbs[0].name = "Right shin", limbs[1].name = "Left hand", limbs[2].name = "Left shin";
  limbs[0].into.entity = limbs[2].into.entity = 7;
  limbs[1].into.entity = 8;
  CHECK(LimbsSaid(limbs, "the crate") == "Both shins go into the crate");
}

void TestTheFacingStaysWithinATurn() {
  Item actor;
  BodyFit fit;
  fit.kind = FitKind::Seat;
  fit.turn = 30;
  const float mark[3] = {0, 0, 0};
  PutFit(fit, 0, 600, mark, 350, &actor);
  CHECK(std::fabs(actor.heading - 20) < 0.01f && actor.faced && actor.marked);
}

float TurnAtFrame(const Item& actor, const char* joint, int frame) {
  float turn[3] = {}, move[3] = {};
  if (const PoseTrack* track = TrackOf(actor, joint)) PoseAt(*track, frame, turn, move);
  return turn[0];
}

void TestThePoseIsForItsClip() {
  // One who stands, sits from frame 200 to 400 and stands again has his legs bent in between alone.
  Item actor;
  const auto clip = [](const char* label, int start, int length) {
    Clip one;
    one.label = label, one.start = start, one.length = length;
    return one;
  };
  actor.clips = {clip("Scenes/Sit/Ledge (Male)", 200, 200)};
  JointTurn thigh, hips;
  thigh.joint = "l-thigh", thigh.turn[0] = -25;
  hips.joint = "hips", hips.move[1] = 0.1f;
  BendAt(&actor, 250, 600, {thigh});
  CHECK(TurnAtFrame(actor, "l-thigh", 0) == 0 && TurnAtFrame(actor, "l-thigh", 199) == 0);
  CHECK(TurnAtFrame(actor, "l-thigh", 200) == -25 && TurnAtFrame(actor, "l-thigh", 399) == -25);
  CHECK(TurnAtFrame(actor, "l-thigh", 400) == 0 && TurnAtFrame(actor, "l-thigh", 599) == 0);
  // Done again elsewhere in the clip, and with a joint more, it is the same pose.
  thigh.turn[0] = -30;
  BendAt(&actor, 390, 600, {thigh, hips});
  CHECK(TurnAtFrame(actor, "l-thigh", 200) == -30 && TurnAtFrame(actor, "l-thigh", 199) == 0 && TurnAtFrame(actor, "l-thigh", 400) == 0);
  CHECK(PoseFrames(actor.pose) == (std::vector<int>{0, 200, 400}) && actor.pose.size() == 2);
  // An arm turned by hand where it sits is turned there alone, too.
  JointTurn arm;
  arm.joint = "l-arm", arm.turn[0] = 40;
  actor.pose = PoseWith(actor.pose, 200, {arm});
  CHECK(TurnAtFrame(actor, "l-arm", 199) == 0 && TurnAtFrame(actor, "l-arm", 200) == 40);
  // To the film's end there is no key after it; over the whole film, or without a clip, one key alone. A gesture over it
  // is no clip of the legs.
  Item late, whole, none;
  late.clips = {clip("Scenes/Sit/Ledge (Male)", 240, 360)};
  whole.clips = {clip("Scenes/Sit/Ledge (Male)", 0, 600), clip("wave", 100, 50)};
  whole.clips.back().upper_body = true;
  BendAt(&late, 240, 600, {thigh});
  BendAt(&whole, 120, 600, {thigh});
  BendAt(&none, 120, 600, {thigh});
  CHECK(PoseFrames(late.pose) == (std::vector<int>{0, 240}) && TurnAtFrame(late, "l-thigh", 239) == 0 && TurnAtFrame(late, "l-thigh", 599) == -30);
  CHECK(PoseFrames(whole.pose).size() == 1 && PoseFrames(none.pose).size() == 1);
  // A pose of the person's own over the whole film stays one.
  Item own;
  own.clips = late.clips;
  own.pose = PoseWith({}, 240, {arm});
  BendAt(&own, 300, 600, {thigh});
  CHECK(PoseFrames(own.pose) == std::vector<int>{240});
}

void TestLimbNames() {
  CHECK(IsLimb("Right shin") && IsLimb("Body") && !IsLimb("Right leg") && !IsLimb(""));
}

void TestLinesAFewAtATime() {
  // Asked twenty a turn, the answer is the one of all at once.
  const World world = {Box({0, 0, 0}, 0.9f, 0.6f, 0.8f, 0, 7)};
  const PosedBody body = Body({0.1f, 0.6f, 0.2f}, 100, kMan, kChair);
  const BodyFit whole = FitToSeat(body, {}, 0, true, Rays(world));
  LineBook book;
  BodyFit fit;
  int turns = 0;
  const RayFn ray = Rays(world);
  while (turns < 100) {
    g_lines = 0;
    ++turns;
    const bool done = book.Turn(ray, 20, [&](const RayFn& known) { fit = FitToSeat(body, {}, 0, true, known); });
    CHECK(g_lines <= 20);
    if (done) break;
  }
  CHECK(turns > 2 && turns < 40);
  CHECK(fit.kind == whole.kind && fit.turn == whole.turn && fit.move[0] == whole.move[0] && fit.move[1] == whole.move[1] && fit.joints.size() == whole.joints.size());
}

}  // namespace

int main() {
  TestACrate();
  TestALegThroughTheCrate();
  TestWhatOnlyTouches();
  TestTwoCrates();
  TestTurnedAside();
  TestSmallAndThin();
  TestSlopedAndRound();
  TestAHighWall();
  TestPerchedAndLying();
  TestALimbAlone();
  TestLinesFromWithin();
  TestTwoThingsAtOnce();
  TestTheFacingStaysWithinATurn();
  TestThePoseIsForItsClip();
  TestLimbNames();
  TestLinesAFewAtATime();
  return test::Finish("seat_fit");
}
