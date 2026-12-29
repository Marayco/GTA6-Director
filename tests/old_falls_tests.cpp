// The falls of recordings from before 0.3.0, which have the way the fallen faced and not how they lay: told by the first bone
// that keeps still, and turned as the end of the fall shows it, or as the body's own joints lie best on the ground.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

#include "check.h"
#include "core/body_file.h"
#include "core/body_track.h"
#include "core/old_falls.h"

using namespace gta6d;

namespace {

constexpr float kPi = 3.14159265f;
constexpr double kTick = 0.027;
constexpr double kLimp = 2, kStops = 5;    // seconds: they fall, and stop being limp
constexpr float kStands = 1.0f, kLies = 0.14f;   // the hips over the ground

// Turns x, y, z, w; z up, y ahead.
struct Quat {
  float at[4] = {0, 0, 0, 1};
};
Quat About(float x, float y, float z, float degrees) {
  const float half = degrees * kPi / 360, s = std::sin(half);
  return {{x * s, y * s, z * s, std::cos(half)}};
}
Quat operator*(const Quat& a, const Quat& b) {   // first b, then a
  const float *p = a.at, *q = b.at;
  return {{p[3] * q[0] + p[0] * q[3] + p[1] * q[2] - p[2] * q[1], p[3] * q[1] - p[0] * q[2] + p[1] * q[3] + p[2] * q[0],
           p[3] * q[2] + p[0] * q[1] - p[1] * q[0] + p[2] * q[3], p[3] * q[3] - p[0] * q[0] - p[1] * q[1] - p[2] * q[2]}};
}
Quat Back(const Quat& q) { return {{-q.at[0], -q.at[1], -q.at[2], q.at[3]}}; }
float UprightAxis(const Quat& q) { return 1 - 2 * (q.at[0] * q.at[0] + q.at[1] * q.at[1]); }
Quat TurnOf(const BodyBone& bone) { return {{bone.turn[0], bone.turn[1], bone.turn[2], bone.turn[3]}}; }
float Heading(const BodyBone& body) { return 2 * std::atan2(body.turn[1], body.turn[3]) * 180 / kPi; }
// The first bone as it was in the world.
Quat InTheWorld(const BodyBone& body, const BodyBone& root) { return About(0, 0, 1, Heading(body)) * TurnOf(root); }

const Quat kStill = About(1, 0, 0, 4);       // the first bone's turn in one who is limp
constexpr float kFaces = 30, kSpins = 70;    // degrees
const Quat kLiesSo = About(0, 0, 1, 160) * About(1, 0, 0, -86) * About(0, 1, 0, 7);   // on their back

struct Told {
  double seconds = 0;
  BodyBone body, root;
  float limbs = 0;   // degrees their other bones are turned
};
float HipsAt(double t) { return kStands - (kStands - kLies) * static_cast<float>(std::clamp((t - kLimp) / 0.8, 0.0, 1.0)); }

// Somebody who walks, falls at kLimp, comes to lie within a second and stops being limp at kStops, as an old recording has it
// up to `until`. `stands_up`: how the game leaves being limp, the body over its hips and the lean in the bone.
std::vector<Told> Fall(double until, bool stands_up = true) {
  std::vector<Told> told;
  for (int i = 0; i * kTick <= until; ++i) {
    const double t = i * kTick;
    Told one;
    one.seconds = t;
    one.body.turn_is = one.body.place_is = one.root.turn_is = one.root.place_is = BodyIs::Value;
    const float fell = static_cast<float>(std::clamp((t - kLimp) / 0.8, 0.0, 1.0));
    const bool limp = t >= kLimp && t < kStops;
    float faces = kFaces + kSpins * fell;
    Quat root = kStill;
    float over = 0;   // of the bone within the body
    if (t < kLimp) root = About(1, 0, 0, 4 + 3 * static_cast<float>(std::sin(t * 9)));
    if (!limp && t >= kStops && stands_up) {
      faces = 45;
      root = Back(About(0, 0, 1, faces)) * kLiesSo;
      over = -0.78f;
    }
    std::copy(root.at, root.at + 4, one.root.turn);
    one.root.place[2] = over;
    one.body.place[0] = static_cast<float>(1.4 * std::min(t, kLimp + 0.8));
    one.body.place[1] = 10 + HipsAt(t) - over;
    one.body.turn[1] = std::sin(faces * kPi / 360);
    one.body.turn[3] = std::cos(faces * kPi / 360);
    told.push_back(one);
  }
  return told;
}
BodyTrack TrackOf(const std::vector<Told>& told, int limbs = 0) {
  BodyTrack track;
  track.feet_below = kStands;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, static_cast<uint16_t>(2 + limbs)}};
  for (const Told& one : told) {
    std::vector<BodyBone> bones(static_cast<size_t>(2 + limbs));
    bones[0] = one.root;
    bones[1].turn_is = BodyIs::Value;
    bones[1].turn[0] = std::sin(static_cast<float>(one.seconds));
    bones[1].turn[3] = std::cos(static_cast<float>(one.seconds));
    for (size_t i = 2; i < bones.size(); ++i) {
      bones[i].turn_is = BodyIs::Value;
      std::copy_n(About(0, 1, 0, one.limbs).at, 4, bones[i].turn);
    }
    writer.Add(one.seconds, layout, one.body, bones.data(), bones.size());
  }
  writer.Finish();
  return track;
}

// What a reader makes of a fall, looked at every hundredth of a second.
struct Seen {
  float off_at_rest = 0;        // degrees from how they lay, in the last two seconds before the end of being limp
  float off_after = 0;          // and after it
  float highest_low = -1;       // the upright axis while the hips are under 0.4 m
  float jumps = 0;              // the most it turns in a hundredth of a second
  float hips = 0;               // metres the hips are off
  bool the_same = true;         // At and AtKept
};
Seen Look(const BodyTrack& track, BodyReader* reader, double until, const float* told = nullptr) {
  Seen seen;
  BodyReader kept;
  if (told) kept.LiesAt(0, told);
  BodyPose pose, other;
  Quat last;
  for (double t = kLimp - 0.5; t < until; t += 0.01) {
    CHECK(reader->At(track, t, &pose) && kept.AtKept(track, t, &other));
    const Quat world = InTheWorld(pose.body, pose.bones[0]);
    seen.the_same = seen.the_same && DegreesApart(world.at, InTheWorld(other.body, other.bones[0]).at) < 0.02f;
    const float off = DegreesApart(world.at, kLiesSo.at);
    if (t > kLimp + 1 && t < kStops) seen.off_at_rest = std::max(seen.off_at_rest, off);
    if (t >= kStops + kTick) seen.off_after = std::max(seen.off_after, off);
    const float hips = pose.body.place[1] + pose.bones[0].place[2] - 10;
    if (t > kLimp && hips < 0.4f) seen.highest_low = std::max(seen.highest_low, UprightAxis(world));
    if (t > kLimp - 0.4) seen.jumps = std::max(seen.jumps, DegreesApart(world.at, last.at));
    seen.hips = std::max(seen.hips, std::fabs(hips - HipsAt(t)));
    last = world;
  }
  return seen;
}

// The end shows how they lay: they come to lie so as they come down, and lie so from then on.
void TheEndOfAFallShowsHowTheyLay() {
  const BodyTrack track = TrackOf(Fall(7));
  CHECK(track.falls.size() == 1 && track.falls[0].known && track.leaps.size() == 1 && track.ends == BodyEnd::Lies);
  if (track.falls.size() != 1) return;
  CHECK(std::fabs(track.falls[0].from / kBodyTicks - kLimp) < 0.03 && std::fabs(track.falls[0].until / kBodyTicks - kStops) < 0.03);
  BodyReader reader;
  const Seen seen = Look(track, &reader, 7);
  CHECK(seen.off_at_rest < 1 && seen.off_after < 1);
  CHECK(seen.highest_low < 0.7f);     // not on their feet with the hips at the knees
  CHECK(seen.jumps < 6);
  CHECK(seen.hips < 0.03f && seen.the_same);
  if (seen.off_at_rest >= 1) std::printf("  they lie %.0f degrees off\n", seen.off_at_rest);
  // Their other bones are as they were recorded.
  BodyPose pose;
  CHECK(reader.At(track, 3.3, &pose) && DegreesApart(pose.bones[1].turn, About(1, 0, 0, 3.3f * 360 / kPi).at) < 0.1f);
  // Where they were and faced is told without the bones as with them.
  BodyBone body;
  CHECK(reader.BodyAt(track, 4, &body) && std::fabs(Heading(body) - (kFaces + kSpins)) < 0.1f);
}

// A recording made since has the lean in the bone: it is played as it is. Nor is one a fall who goes down a stair, stands on a
// lift, is looked at from so far that nothing of them moves, or only stumbles.
void NoOtherIsAnOldFall() {
  std::vector<Told> leans = Fall(7);
  for (Told& one : leans) {
    if (one.seconds < kLimp || one.seconds >= kStops) continue;
    const float part = static_cast<float>(std::clamp((one.seconds - kLimp) / 0.8, 0.0, 1.0));
    Quat world;
    MixTurns((About(0, 0, 1, kFaces) * kStill).at, kLiesSo.at, part, world.at);
    const Quat root = Back(About(0, 0, 1, Heading(one.body))) * world;
    std::copy(root.at, root.at + 4, one.root.turn);
  }
  const BodyTrack newer = TrackOf(leans);
  CHECK(newer.falls.empty());
  BodyReader reader;
  CHECK(Look(newer, &reader, 7).off_at_rest < 3);

  const auto falls = [](const std::vector<Told>& told) { return TrackOf(told).falls.size(); };
  std::vector<Told> lift = Fall(7, false), lies_on = Fall(4), stumbles = Fall(7, false);
  for (Told& one : lift) one.body.place[0] = 0;   // straight down
  for (Told& one : lift) std::copy(kStill.at, kStill.at + 4, one.root.turn);
  CHECK(falls(lift) == 0);
  // The lift is on another floor after a cut, and one who sits still all along is put on another chair, lower and to the side.
  std::vector<Told> cut = lift, parked = lift;
  for (Told& one : cut) one.body.place[0] = one.seconds > 4 ? 1.2f : 0.0f;
  CHECK(falls(cut) == 0);
  for (Told& one : parked) {
    one.body.place[0] = one.seconds > 4 ? 0.8f : 0.0f;
    one.body.place[1] = one.seconds > 4 ? 10.0f : 11.2f;
  }
  CHECK(falls(parked) == 0);
  // Limp to the end and pushed aside as they lie there, they fell all the same.
  std::vector<Told> pushed = Fall(4.9);
  for (Told& one : pushed) one.body.place[0] += one.seconds > 3.5 ? 0.7f : 0.0f;
  CHECK(falls(pushed) == 1);
  // Limp for a moment and on their feet again, no lower and as upright as before.
  for (Told& one : stumbles) {
    one.body.place[1] = 10 + kStands - (one.seconds >= kLimp && one.seconds < 2.5 ? 0.3f : 0.0f);
    if (one.seconds >= 2.5) one.root.turn[0] = std::sin(0.05f * static_cast<float>(std::sin(one.seconds * 9)));
  }
  CHECK(falls(stumbles) == 0);
  // The same falls, but still on their way down as the recording ends.
  lies_on.erase(std::remove_if(lies_on.begin(), lies_on.end(), [](const Told& one) { return one.seconds > kLimp + 0.65; }), lies_on.end());
  CHECK(falls(lies_on) == 0);
}

// Out of sight after the fall and seen there again, they lay there all along; and a film file has nothing of all that.
void WhoFellIsThereUntilSeenAgain() {
  std::vector<Told> told = Fall(12);
  told.erase(std::remove_if(told.begin(), told.end(), [](const Told& one) { return one.seconds > 4 && one.seconds < 9; }), told.end());
  const BodyTrack track = TrackOf(told);
  CHECK(track.falls.size() == 1 && track.falls[0].known && track.seen.size() == 1);
  BodyReader reader;
  CHECK(Look(track, &reader, 12).off_at_rest < 1);
  // Seen again somewhere else, that is not how they lay there.
  for (Told& one : told) one.body.place[0] += one.seconds > 8 ? 6.0f : 0.0f;
  const BodyTrack elsewhere = TrackOf(told);
  CHECK(elsewhere.seen.size() == 2 && (elsewhere.falls.empty() || !elsewhere.falls[0].known));

  namespace fs = std::filesystem;
  const fs::path folder = fs::temp_directory_path() / "g6d_old_falls_tests";
  BodyFile file, back;
  file.tracks = {track};
  std::string id, error;
  CHECK(WriteBodyFile(folder, file, &id, &error) && ReadBodyFile(BodyPathIn(folder, id), &back, &error));
  CHECK(back.tracks.size() == 1 && BodyIdOf(back) == id);
  if (back.tracks.size() == 1) {
    const BodyTrack& read = back.tracks[0];
    CHECK(read.falls.size() == 1 && read.falls[0].known && read.leaps.size() == track.leaps.size() && read.ends == track.ends);
    BodyReader other;
    CHECK(Look(read, &other, 12).off_at_rest < 1);
    // The samples themselves are what was recorded: it is only read otherwise.
    const std::vector<BodyRoot> roots = RootsOf(read);
    CHECK(roots.size() == told.size() && UprightAxis(TurnOf(roots[roots.size() / 2].root)) > 0.95f);
  }
  std::error_code none;
  fs::remove_all(folder, none);
}

// Who is put elsewhere as a fall ends, or in the tick after it, has no pose that came before the place: the one that changes
// there is the fall's end.
void TheEndOfAFallIsNoPoseOfTheNextPlace() {
  std::vector<Told> after = Fall(7), with = Fall(7, false);
  const auto up = static_cast<size_t>(std::ceil(kStops / kTick));   // the first look at them no longer limp
  for (size_t i = up; i < after.size(); ++i) after[i].limbs = 60;
  for (size_t i = up + 1; i < after.size(); ++i) after[i].body.place[0] += 6;
  for (size_t i = up - 1; i < with.size(); ++i) with[i].limbs = 60;
  for (size_t i = up; i < with.size(); ++i) {
    with[i].body.place[0] += 8;
    std::copy_n(About(1, 0, 0, 10 + 3 * static_cast<float>(std::sin(with[i].seconds * 9))).at, 4, with[i].root.turn);
  }
  const auto at = [](size_t look) { return static_cast<uint32_t>(std::lround(static_cast<double>(look) * kTick * kBodyTicks)); };
  const BodyTrack one = TrackOf(after, 10), other = TrackOf(with, 10);
  CHECK(one.falls.size() == 1 && one.falls[0].until == at(up - 1) && one.leaps.size() == 2);
  if (one.leaps.size() == 2) {
    CHECK(one.leaps[0].before == at(up - 1) && one.leaps[0].after == at(up) && !one.leaps[0].pose_first);
    CHECK(one.leaps[1].before == at(up) && one.leaps[1].after == at(up + 1) && !one.leaps[1].pose_first);
  }
  CHECK(other.falls.size() == 1 && other.falls[0].until == at(up - 1) && other.leaps.size() == 1);
  if (other.leaps.size() == 1) CHECK(other.leaps[0].before == at(up - 1) && other.leaps[0].after == at(up) && !other.leaps[0].pose_first);
  // Each look is shown as it was.
  for (const BodyTrack* track : {&one, &other}) {
    BodyReader reader;
    BodyPose pose;
    bool good = true;
    const std::vector<Told>& told = track == &one ? after : with;
    for (size_t i = up - 3; i < up + 4; ++i) {
      good = good && reader.At(*track, at(i) / kBodyTicks, &pose) && std::fabs(pose.body.place[0] - told[i].body.place[0]) < 0.001f &&
             DegreesApart(pose.bones[3].turn, About(0, 1, 0, told[i].limbs).at) < 0.1f;
    }
    CHECK(good);
  }
}

// Where the joints are of somebody who lies on a floor, within a body of 1.75 m: x to their right, y ahead of them, z to the head.
std::vector<LyingPoint> Lying(bool on_the_back) {
  const float side = on_the_back ? 1.0f : -1.0f;
  // Pelvis, spine, neck, two shoulders; head, two elbows, two hands, two knees, two ankles, two toes, as in kLyingJoints.
  const float back[16][3] = {{0, 0, 0},           {0, -0.01f, 0.38f},     {0, -0.02f, 0.55f},     {-0.18f, -0.02f, 0.5f},
                             {0.18f, -0.02f, 0.5f}, {0, 0.02f, 0.66f},      {-0.33f, -0.06f, 0.3f}, {0.4f, -0.05f, 0.42f},
                             {-0.38f, -0.06f, 0.05f}, {0.6f, -0.06f, 0.55f}, {-0.12f, 0.02f, -0.43f}, {0.16f, 0.10f, -0.4f},
                             {-0.15f, -0.05f, -0.84f}, {0.2f, -0.05f, -0.8f}, {-0.22f, 0.08f, -0.93f}, {0.28f, 0.09f, -0.9f}};
  const float belly[16][3] = {{0, 0, 0},           {0, 0.0f, 0.38f},       {0, -0.02f, 0.55f},     {-0.18f, 0.03f, 0.5f},
                              {0.18f, 0.03f, 0.5f}, {0, 0.03f, 0.66f},      {-0.4f, 0.06f, 0.55f},  {0.36f, 0.06f, 0.3f},
                              {-0.3f, 0.07f, 0.78f}, {0.4f, 0.06f, 0.05f},  {-0.12f, 0.04f, -0.43f}, {0.14f, 0.05f, -0.42f},
                              {-0.12f, 0.02f, -0.85f}, {0.16f, 0.03f, -0.84f}, {-0.1f, 0.07f, -0.97f}, {0.2f, 0.07f, -0.95f}};
  std::vector<LyingPoint> out;
  for (size_t i = 0; i < std::size(kLyingJoints); ++i) {
    LyingPoint point;
    std::copy_n(side > 0 ? back[i] : belly[i], 3, point.place);
    point.thick = kLyingJoints[i].thick;
    point.end = kLyingJoints[i].end;
    out.push_back(point);
  }
  return out;
}

// Whose recording ends with them limp: their own joints say which side is up. Without them it is played as it was recorded.
void WhoIsLimpToTheEndLiesOnTheGround() {
  std::vector<Told> told = Fall(kStops - 0.01);
  const BodyTrack track = TrackOf(told);
  CHECK(track.falls.size() == 1 && !track.falls[0].known && track.ends == BodyEnd::Lies);
  if (track.falls.size() != 1) return;
  BodyReader as_recorded;
  CHECK(Look(track, &as_recorded, kStops - 0.03).off_at_rest > 60);
  for (const bool on_the_back : {true, false}) {
    float up[3], lies[4];
    CHECK(UpWhereTheyLie(Lying(on_the_back), up));
    CHECK(up[1] * (on_the_back ? 1.0f : -1.0f) > 0.96f);   // within 15 degrees of straight out of the chest, or of the back
    LiesSo(track.falls[0], up, lies);
    BodyReader reader;
    reader.LiesAt(0, lies);
    const Seen seen = Look(track, &reader, kStops - 0.03, lies);
    CHECK(seen.highest_low < 0.7f && seen.jumps < 6 && seen.hips < 0.03f && seen.the_same);
    BodyPose pose;
    CHECK(reader.At(track, 4.5, &pose));
    const Quat world = InTheWorld(pose.body, pose.bones[0]);
    CHECK(UprightAxis(world) < 0.35f && UpsApart(world.at, lies) < 1);
    // What is up for the body points up in the world now: `up` is within the body, whose own turn the bone's stands for.
    const Quat body = world * Back(kStill);
    const float* const q = body.at;
    const float x = 2 * (q[0] * q[2] - q[3] * q[1]), y = 2 * (q[1] * q[2] + q[3] * q[0]);   // the heights of its axes
    CHECK(x * up[0] + y * up[1] + UprightAxis(body) * up[2] > 0.999f);
    // They face the way they did: the head did not go round to the other side.
    CHECK(std::fabs(std::remainder(Heading(pose.body) - (kFaces + kSpins), 360.0f)) < 0.2f);
    // Forgotten with the track.
    reader.Forget();
    CHECK(reader.At(track, 4.5, &pose) && UprightAxis(InTheWorld(pose.body, pose.bones[0])) > 0.9f);
  }
  std::vector<LyingPoint> few = Lying(true);
  few.resize(7);
  float up[3];
  CHECK(!UpWhereTheyLie(few, up) && !UpWhereTheyLie({}, up));
}

}  // namespace

int main() {
  TheEndOfAFallShowsHowTheyLay();
  NoOtherIsAnOldFall();
  WhoFellIsThereUntilSeenAgain();
  TheEndOfAFallIsNoPoseOfTheNextPlace();
  WhoIsLimpToTheEndLiesOnTheGround();
  return test::Finish("old_falls_tests");
}
