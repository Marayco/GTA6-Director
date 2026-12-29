// What a limp body leaned goes into the first bone of its skeleton (core/body_lean.h): it lies in the film as it lay, for
// the film puts everyone upright.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#include "check.h"
#include "core/body_channels.h"
#include "core/body_lean.h"
#include "core/body_track.h"
#include "core/turn_quat.h"

using namespace gta6d;

namespace {

constexpr float kPi = 3.14159265f;

struct Point {
  double x = 0, y = 0, z = 0;
};
Point operator+(const Point& a, const Point& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
double Apart(const Point& a, const Point& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
Point Turned(const TurnQuat& by, const Point& at) {
  const TurnQuat out = by * TurnQuat{at.x, at.y, at.z, 0} * TurnQuat{-by.x, -by.y, -by.z, by.w};
  return {out.x, out.y, out.z};
}
TurnQuat Heading(float heading) { return {0, 0, std::sin(heading * 0.5), std::cos(heading * 0.5)}; }
TurnQuat TurnOf(const float turn[4]) { return {turn[0], turn[1], turn[2], turn[3]}; }
float Degrees(const TurnQuat& a, const TurnQuat& b) {
  const double same = std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
  return static_cast<float>(2 * std::acos(std::min(1.0, same)) * 180 / 3.14159265358979);
}

// In the game's axes: where something at `within` the first bone is, of a body turned by `ped`.
Point Of(const TurnQuat& ped, const float turn[4], const float place[3], const Point& within) {
  return Turned(ped, Point{place[0], place[1], place[2]} + Turned(TurnOf(turn), within));
}

RestBone Rest(float up = 0) {
  RestBone rest{};
  rest.turn[3] = 1;
  rest.place[2] = up;
  rest.size[0] = rest.size[1] = rest.size[2] = 1;
  return rest;
}
BodyBone First(float x, float y, float z, float w, float right, float ahead, float up) {
  BodyBone bone;
  const float turn[4] = {x, y, z, w}, place[3] = {right, ahead, up};
  std::copy(turn, turn + 4, bone.turn);
  std::copy(place, place + 3, bone.place);
  bone.turn_is = bone.place_is = BodyIs::Value;
  return bone;
}
// A hip, a head and a foot, in metres within the first bone.
const Point kSome[] = {{0.1, 0.02, 0}, {0, 0.05, 0.62}, {-0.12, 0.1, -0.85}};

void TestWhoStandsStaysAsTheyAre() {
  for (const float heading : {-3.0f, -1.2f, 0.0f, 0.7f, 3.1f}) {
    const float turn[3] = {0, 0, heading};
    const BodyBone was = First(-0.24f, -0.015f, 0, 0.9707f, 0.001f, -0.015f, -0.028f);
    BodyBone first = was;
    CHECK(FoldTheLean(heading, turn, Rest(), &first));
    CHECK(Degrees(TurnOf(first.turn), TurnOf(was.turn)) < 0.1f);
    for (int i = 0; i < 3; ++i) CHECK(std::fabs(first.place[i] - was.place[i]) < 1e-5f);
  }
}

// A quarter turn onto the back or onto the face, at every heading: the body put upright by its heading, with this first
// bone, has each of its points where the game's leaning ped has them. Fails when the lean is left out.
void TestWhoLiesOnTheirBack() {
  for (int degrees = -180; degrees <= 180; degrees += 15) {
    for (const float rise : {kPi / 2, -kPi / 2}) {
      const float heading = static_cast<float>(degrees) * kPi / 180;
      const float turn[3] = {rise, 0, heading};
      const BodyBone was = First(0.1f, 0, 0, 0.99499f, 0, 0.02f, 0.05f);
      BodyBone first = was;
      CHECK(FoldTheLean(heading, turn, Rest(), &first));
      for (const Point& within : kSome) {
        CHECK(Apart(Of(Heading(heading), first.turn, first.place, within), Of(TurnQuatOf(turn), was.turn, was.place, within)) < 1e-4);
      }
      // Up the back is level now, and ahead of them or behind.
      const Point back = Of(Heading(heading), first.turn, first.place, {0, 0, 0.6});
      CHECK(std::fabs(back.z) < 0.2);
    }
  }
}

// On a slope and on stairs, and with the heading the game says of a limp one, which is another than its rotation's: 105
// degrees apart where somebody lay with a rise of -51 and a lean of 88.
void TestAnyLeanAndAnotherHeading() {
  const float turns[][4] = {{0.35f, 0, 0.4f, 0.4f},      {-1.2f, 0.3f, 2.0f, 2.1f},      {-0.89012f, 1.53589f, 0.5f, 2.33260f},
                            {1.38f, 0.25f, -1.85f, 4.66f}, {0.2f, 2.9f, 3.1f, -3.1f},     {-1.57079f, 0.8f, 1.0f, -2.4f}};
  for (const auto& one : turns) {
    const BodyBone was = First(-0.39341f, -0.06064f, 0.14878f, 0.90522f, 0.0072f, -0.022f, -0.0217f);
    BodyBone first = was;
    CHECK(FoldTheLean(one[3], one, Rest(), &first));
    for (const Point& within : kSome) {
      CHECK(Apart(Of(Heading(one[3]), first.turn, first.place, within), Of(TurnQuatOf(one), was.turn, was.place, within)) < 1e-4);
    }
  }
}

// A pose that has no value of the first bone: it rests, and that is what leans.
void TestARestingFirstBone() {
  RestBone rest = Rest(0.03f);
  rest.turn[0] = std::sin(0.1f);
  rest.turn[3] = std::cos(0.1f);
  const float turn[3] = {-1.4f, 0.2f, 1.0f}, place[3] = {0, 0, 0.03f};
  for (const BodyIs is : {BodyIs::Rest, BodyIs::Live}) {
    BodyBone first;
    first.turn_is = first.place_is = is;
    first.size_is = BodyIs::Rest;
    CHECK(FoldTheLean(0.6f, turn, rest, &first));
    CHECK(first.turn_is == BodyIs::Value && first.place_is == BodyIs::Value && first.size_is == BodyIs::Rest);
    for (const Point& within : kSome) {
      CHECK(Apart(Of(Heading(0.6f), first.turn, first.place, within), Of(TurnQuatOf(turn), rest.turn, place, within)) < 1e-4);
    }
  }
}

void TestWhatIsNoTurnChangesNothing() {
  constexpr float kNone = std::numeric_limits<float>::quiet_NaN();
  const BodyBone was = First(0, 0, 0, 1, 0, 0.01f, 0.02f);
  const float turns[][3] = {{kNone, 0, 0}, {0, std::numeric_limits<float>::infinity(), 0}, {-52, 88, 14}};   // the last in degrees
  for (const auto& turn : turns) {
    BodyBone first = was;
    CHECK(!FoldTheLean(1, turn, Rest(), &first) && std::memcmp(&first, &was, sizeof was) == 0);
  }
  const float fine[3] = {-1, 0, 0};
  BodyBone first = was;
  CHECK(!FoldTheLean(kNone, fine, Rest(), &first) && std::memcmp(&first, &was, sizeof was) == 0);
  first.turn[3] = 0;   // no turn at all
  CHECK(!FoldTheLean(1, fine, Rest(), &first));
}

// Eight falls out of recordings: the last sample of the limp body and the first of the one that lies on its own, at most a
// tenth of a second on. The places are the film's. `ped` is how the game had the ped lean then.
struct Fall {
  float limp_at[3], limp_heading, limp_turn[4], limp_place[3];
  float lies_at[3], lies_heading, lies_turn[4], lies_place[3];
  float ped[3];
};
constexpr Fall kFalls[] = {
    {{-2166.10498f, 2.57369f, -777.90997f}, 3.38354f, {-0.24304f, -0.01476f, -0.00108f, 0.96990f}, {0.00090f, -0.01500f, -0.02800f},
     {-2166.01758f, 3.34767f, -777.89099f}, 2.46942f, {-0.31715f, 0.66889f, 0.45418f, 0.49570f}, {0.07570f, 0.01080f, -0.81550f},
     {0.20999f, 1.82986f, 3.12466f}},
    {{1807.49438f, 2.68909f, -514.32941f}, 4.65997f, {0.05922f, 0.01342f, 0.01826f, 0.99799f}, {0.00200f, -0.01860f, 0.05420f},
     {1807.44080f, 3.50391f, -514.32947f}, 4.49112f, {0.67888f, 0.08110f, 0.07583f, 0.72581f}, {0.00000f, 0.00000f, -0.87070f},
     {1.38016f, 0.25412f, -1.85094f}},
    {{-2137.32373f, 2.55639f, -766.11353f}, -1.18308f, {-0.39341f, -0.06064f, 0.14878f, 0.90522f}, {0.00720f, -0.02200f, -0.02170f},
     {-2137.35327f, 3.34910f, -765.96985f}, -0.73405f, {0.75100f, 0.09806f, -0.03971f, -0.65177f}, {-0.04330f, 0.12900f, -0.83330f},
     {-0.80122f, -0.47263f, -1.08857f}},
    {{-2129.39746f, 2.71704f, -759.65698f}, 3.00752f, {-0.29125f, 0.02922f, 0.05788f, 0.95445f}, {-0.00070f, -0.01780f, -0.02630f},
     {-2129.29199f, 3.46236f, -759.60449f}, 2.50807f, {-0.39747f, 0.50365f, 0.36661f, 0.67376f}, {0.11030f, -0.00550f, -0.79240f},
     {-0.12917f, 1.23673f, 3.03550f}},
    {{1784.02124f, 2.77014f, -511.94507f}, 2.12393f, {0.01921f, -0.00319f, -0.07415f, 0.99706f}, {-0.00230f, -0.01410f, 0.05550f},
     {1784.03760f, 3.55631f, -511.89276f}, 1.71217f, {-0.08214f, -0.60425f, 0.06284f, 0.79005f}, {0.00000f, 0.00000f, -0.76930f},
     {-0.36054f, -1.29876f, 1.71461f}},
    {{1953.06995f, 2.54047f, -136.80994f}, 3.50002f, {-0.00855f, -0.04756f, 0.16652f, 0.98485f}, {-0.00140f, -0.01140f, 0.05620f},
     {1953.01758f, 3.32710f, -136.82597f}, 2.96587f, {0.22478f, 0.69226f, 0.24256f, 0.64142f}, {0.00000f, 0.00000f, -0.81940f},
     {0.33979f, 1.73098f, 2.99133f}},
    {{1954.82092f, 2.41962f, -139.77992f}, -1.12897f, {-0.01584f, -0.00993f, 0.19310f, 0.98100f}, {0.00320f, -0.00970f, 0.05640f},
     {1954.83557f, 3.22363f, -139.72795f}, -1.10850f, {-0.04368f, 0.55250f, -0.02900f, 0.83186f}, {0.00000f, 0.00000f, -0.76000f},
     {-0.44886f, 1.13930f, -1.30076f}},
    {{1979.24719f, 2.45177f, -201.58046f}, -0.84403f, {0.03569f, -0.01580f, -0.04873f, 0.99805f}, {0.00110f, 0.00220f, -0.03160f},
     {1979.23523f, 3.19904f, -201.55423f}, 0.99667f, {-0.36078f, 0.56696f, -0.30264f, 0.67587f}, {0.00000f, 0.00000f, -0.82160f},
     {-0.89087f, 1.53798f, 1.13351f}},
};
// The film's place as the game's axes.
Point GamePlace(const float at[3]) { return {at[0], -at[2], at[1]}; }

// Folded, the body is where it lies a moment later, hips and back; as it was recorded it stood there, half a metre off.
void TestTheRecordedFallsMeetTheLyingBody() {
  for (const Fall& fall : kFalls) {
    BodyBone first = First(fall.limp_turn[0], fall.limp_turn[1], fall.limp_turn[2], fall.limp_turn[3], fall.limp_place[0],
                           fall.limp_place[1], fall.limp_place[2]);
    const auto limp = [&](const BodyBone& bone, const Point& within) {
      return GamePlace(fall.limp_at) + Of(Heading(fall.limp_heading), bone.turn, bone.place, within);
    };
    const auto lies = [&](const Point& within) {
      return GamePlace(fall.lies_at) + Of(Heading(fall.lies_heading), fall.lies_turn, fall.lies_place, within);
    };
    const Point up_the_back = {0, 0, 0.6};
    CHECK(Apart(limp(first, up_the_back), lies(up_the_back)) > 0.5);
    CHECK(FoldTheLean(fall.limp_heading, fall.ped, Rest(), &first));
    CHECK(Apart(limp(first, {}), lies({})) < 0.08);
    CHECK(Apart(limp(first, up_the_back), lies(up_the_back)) < 0.08);
    CHECK(Degrees(Heading(fall.limp_heading) * TurnOf(first.turn), Heading(fall.lies_heading) * TurnOf(fall.lies_turn)) < 1);
  }
}

// Somebody shot who falls within a second, and whom the game's physics have until the recording ends. `folds`: as recorded
// now. `drops`: how far the ped came down, which is at the hips of a limp one.
constexpr float kFeetBelow = 0.98f;
BodyTrack Limp(bool folds, float drops, double until) {
  BodyTrack track;
  track.feet_below = kFeetBelow;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, 1}};
  for (int i = 0; i / 30.0 <= until + 1e-9; ++i) {
    const double t = i / 30.0;
    const float part = static_cast<float>(std::clamp(t, 0.0, 1.0)), heading = 0.8f;
    BodyBone body;
    body.place[0] = 10;
    body.place[1] = kFeetBelow - drops * part;
    body.place[2] = -20;
    body.turn[1] = std::sin(heading * 0.5f);
    body.turn[3] = std::cos(heading * 0.5f);
    body.place_is = body.turn_is = BodyIs::Value;
    BodyBone first = First(0.02f, 0, 0, 0.9998f, 0, -0.015f, 0.05f);
    const float turn[3] = {-kPi / 2 * part, 0.1f * part, heading + 0.3f * part};
    if (folds) FoldTheLean(heading, turn, Rest(), &first);
    writer.Add(t, layout, body, &first, 1);
  }
  writer.Finish();
  return track;
}

// Who fell long before the recording ended and lies limp at its end lies: their death is as it was recorded, not another.
void TestWhoIsLimpAtTheEndLies() {
  const float drops = kFeetBelow - 0.2f;
  CHECK(Limp(true, drops, 4).ends == BodyEnd::Lies && Limp(true, drops, 13).ends == BodyEnd::Lies);
  CHECK(Limp(true, 0.3f, 13).ends == BodyEnd::Lies);      // onto a bench
  CHECK(Limp(false, drops, 4).ends == BodyEnd::Fell);     // they were taken for one who sank, still upright
  CHECK(Limp(false, drops, 13).ends == BodyEnd::Moves);   // and later on for somebody who never fell
}

// On the way down they lean more and more, from standing to lying: a fall that is kept for the next pass (plugin/kept_falls.h)
// is seen as one, and not as somebody who sinks into the ground.
void TestTheFallIsSeenOnTheWay() {
  const BodyTrack track = Limp(true, kFeetBelow - 0.2f, 3);
  BodyReader reader;
  BodyPose pose;
  float last = 2;
  for (const double at : {0.0, 0.2, 0.4, 0.6, 0.8, 1.0}) {
    CHECK(reader.At(track, at, &pose) && pose.bones.size() == 1);
    if (pose.bones.size() != 1) return;
    const Point up = Turned(TurnOf(pose.bones.front().turn), {0, 0, 1});
    CHECK(up.z < last - 0.02);
    if (at == 0) CHECK(up.z > 0.99);
    last = static_cast<float>(up.z);
  }
  CHECK(last < 0.1f);
}

// The last pose is held to the film's end: ten seconds on they lie flat, their hips over the ground as a body's are.
void TestTheyLieWhileItIsHeld() {
  const BodyTrack track = Limp(true, kFeetBelow - 0.2f, 5);
  BodyReader reader;
  BodyPose pose;
  CHECK(reader.At(track, 15, &pose) && pose.bones.size() == 1);
  if (pose.bones.size() != 1) return;
  const BodyBone& first = pose.bones.front();
  const float heading = 2 * std::atan2(pose.body.turn[1], pose.body.turn[3]);
  const Point hips = GamePlace(pose.body.place) + Of(Heading(heading), first.turn, first.place, {});
  const Point head = GamePlace(pose.body.place) + Of(Heading(heading), first.turn, first.place, {0, 0, 0.62});
  CHECK(hips.z > 0.1 && hips.z < 0.3 && std::fabs(head.z - hips.z) < 0.15);
}

// The game's own places of the bones say whether the lean is to be folded: a limp one's do, and those of a ped whose rotation
// is said to lean while it stands do not, limp or not. With nothing to compare, as of an animal whose bones have other names, a
// limp one's is, and nobody else's. Fails when such a one is left standing.
void TestTheBonesSayWhetherItLeans() {
  const float place[3] = {1200, 31, -840}, heading = 2.2f;
  const auto film = [&](const Point& game) { return Point{place[0] + game.x, place[1] + game.z, place[2] - game.y}; };
  const float turn[3] = {-1.3f, 0.4f, 1.1f};
  const BodyBone was = First(0.05f, 0, 0, 0.99875f, 0, 0.01f, 0.04f);
  BodyBone first = was;
  CHECK(FoldTheLean(heading, turn, Rest(), &first));
  for (const bool leans : {true, false}) {
    LeanCheck check;
    CHECK(check.Folds(true) && !check.Folds(false) && check.folded_off() < 0 && check.upright_off() < 0);
    for (const Point& within : kSome) {
      const Point it = film(leans ? Of(TurnQuatOf(turn), was.turn, was.place, within) : Of(Heading(heading), was.turn, was.place, within));
      const TurnQuat upright = TurnOf(was.turn), folded = TurnOf(first.turn);
      const Point a = Point{was.place[0], was.place[1], was.place[2]} + Turned(upright, within);
      const Point b = Point{first.place[0], first.place[1], first.place[2]} + Turned(folded, within);
      const float is[3] = {static_cast<float>(it.x), static_cast<float>(it.y), static_cast<float>(it.z)};
      const float in_upright[3] = {static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(a.z)};
      const float in_folded[3] = {static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.z)};
      check.Add(place, heading, is, in_upright, in_folded);
    }
    CHECK(check.Folds(true) == leans && check.Folds(false) == leans);
    CHECK((leans ? check.folded_off() : check.upright_off()) < 0.001f && (leans ? check.upright_off() : check.folded_off()) > 0.3f);
  }
}

// What the log says of them: how far off the bones are is the mean of those that were compared alone.
void TestWhatTheLogSaysOfThem() {
  LeanCount count;
  CHECK(count.Text().empty());
  const float at[3] = {0, 0, 0}, is[3] = {0, 1, 0}, there[3] = {0, 0, 1.02f}, off[3] = {0, 0, 1.5f};
  LeanCheck fits, nothing;
  fits.Add(at, 0, is, off, there);
  count.Add(nothing.Folds(true), nothing);
  CHECK(count.Text() == "1 poses of limp bodies lean as their peds did, 0 stand; 1 of them could not be compared");
  count.Add(fits.Folds(true), fits);
  count.Add(nothing.Folds(false), nothing);
  CHECK(count.folded == 2 && count.stand == 1 && count.not_compared == 2);
  CHECK(count.Text() == "2 poses of limp bodies lean as their peds did, 1 stand; head and feet are 0.020 m from the game's with the lean "
                        "and 0.500 m without; 2 of them could not be compared");
}

}  // namespace

int main() {
  TestWhoStandsStaysAsTheyAre();
  TestWhoLiesOnTheirBack();
  TestAnyLeanAndAnotherHeading();
  TestARestingFirstBone();
  TestWhatIsNoTurnChangesNothing();
  TestTheRecordedFallsMeetTheLyingBody();
  TestWhoIsLimpAtTheEndLies();
  TestTheFallIsSeenOnTheWay();
  TestTheyLieWhileItIsHeld();
  TestTheBonesSayWhetherItLeans();
  TestWhatTheLogSaysOfThem();
  return test::Finish("body_lean_tests");
}
