// Who is put elsewhere from one tick to the next, as at the cuts of a cutscene: they are at the one place or at the other, in
// the pose they had there, and in the film all along. Who is thrown or falls fast goes the way they went. And what the log
// says of such leaps, and of a world that ran slower.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/body_file.h"
#include "core/body_play.h"
#include "core/body_track.h"
#include "core/drive_plan.h"
#include "core/film.h"
#include "core/leaps.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/slow_world.h"
#include "core/trim.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr char kFile[] = "0123456789abcdef";
constexpr char kStreet[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";
constexpr double kPi = 3.14159265358979;
constexpr double kTick = 0.027;       // seconds between two looks of the recorder
constexpr float kFeetBelow = 0.98f;   // a body's middle over its feet

std::vector<WayPoint> Way(int count, double tick, const std::vector<std::pair<int, float>>& steps, float speed = 1.5f) {
  std::vector<WayPoint> way;
  float x = 100;
  for (int i = 0; i < count; ++i) {
    if (i > 0) x += speed * static_cast<float>(tick);
    for (const auto& [at, by] : steps) x += at == i ? by : 0;
    way.push_back({i * tick, {x, 2, 200}, true});
  }
  return way;
}

void AStepAloneIsALeap() {
  const auto leaps = [](const std::vector<WayPoint>& way) { return LeapsOf(way, 0.5); };
  CHECK((leaps(Way(80, kTick, {{40, 5.0f}})) == std::vector<size_t>{40}));
  CHECK((leaps(Way(80, kTick, {{40, 1.1f}})) == std::vector<size_t>{40}));
  CHECK((leaps(Way(80, kTick, {{20, 5.0f}, {60, -9.0f}})) == std::vector<size_t>{20, 60}));
  CHECK((leaps(Way(80, kTick, {{1, 5.0f}, {79, 5.0f}})) == std::vector<size_t>{1, 79}));
  // Half a step to the side is none, nor is a walk, a run or a car.
  CHECK(leaps(Way(80, kTick, {{40, 0.4f}})).empty() && leaps(Way(80, kTick, {})).empty() && leaps(Way(80, kTick, {}, 60)).empty());
  // Hit by a car they are as fast in the ticks beside it: 40 m/s, less and less.
  CHECK(leaps(Way(80, kTick, {{40, 1.08f}, {41, 1.0f}, {42, 0.9f}, {43, 0.7f}, {44, 0.6f}, {45, 0.5f}})).empty());
  // Far off the game moves them only every fourth tick.
  std::vector<std::pair<int, float>> now_and_then;
  for (int i = 4; i < 80; i += 4) now_and_then.push_back({i, 0.8f});
  CHECK(leaps(Way(80, kTick, now_and_then, 0)).empty());
  // Two looks and no more: only what is too fast for a vehicle.
  CHECK(leaps(Way(2, kTick, {{1, 1.0f}})).empty() && leaps(Way(2, kTick, {{1, 5.0f}})).size() == 1);
  // Not seen for a while, or where they were is not known then.
  CHECK(LeapsOf(Way(20, 0.6, {{10, 50.0f}}), 0.5).empty());
  std::vector<WayPoint> way = Way(80, kTick, {{40, 5.0f}});
  way[40].placed = false;
  CHECK(leaps(way).empty() && leaps({}).empty());
}

// As the recorder asks it, with each tick, when what comes after is not known.
void TheRecorderKnowsALeapAtOnce() {
  const auto told = [](const std::vector<WayPoint>& way) {
    struct Sample {
      double seconds = 0;
      float place[3] = {};
    };
    std::vector<size_t> at;
    std::vector<Sample> samples;
    for (size_t i = 0; i < way.size(); ++i) {
      samples.push_back({way[i].seconds, {way[i].place[0], way[i].place[1], way[i].place[2]}});
      if (LeaptNow(samples, way[i].seconds, 0.75)) at.push_back(i);
      CHECK(!LeaptNow(samples, way[i].seconds + 0.01, 0.75));   // not of this tick
    }
    return at;
  };
  CHECK((told(Way(80, kTick, {{40, 5.0f}})) == std::vector<size_t>{40}));
  CHECK((told(Way(80, kTick, {{40, 1.1f}, {60, -9.0f}})) == std::vector<size_t>{40, 60}));
  // Not a car, nor an aeroplane that is as fast in each tick.
  CHECK(told(Way(80, kTick, {}, 60)).empty() && told(Way(80, kTick, {{1, -1.0f}}, 90)).size() <= 1);
  CHECK(told({}).empty() && told(Way(20, 1.0, {{10, 50.0f}})).empty());
}

// Someone who walks and is put `metres` on, `up` and turned by a right angle at a second: where they are, the way they face
// and how far an arm is raised then.
struct Cut {
  double at = 5;
  float metres = 5;
  float up = 1.5f;
  float turned = 90;
  float speed = 1.5f;
  int limbs = 1;       // bones raised like the arm
  int pose_early = 0;  // looks by which the pose of the new place comes before that place; below 0: after it
  // `after`: as it was from the cut on.
  WalkPoint Place(double t, bool after) const {
    const float went = speed * static_cast<float>(std::min(t, at)), on = speed * static_cast<float>(t - at);
    if (!after) return {110 + speed * static_cast<float>(t), 2, 210};
    const float faces = static_cast<float>(Heading(true));
    return {110 + went + metres + on * std::cos(faces), 2 + up, 210 - on * std::sin(faces)};
  }
  double Heading(bool after) const { return after ? turned * kPi / 180 : 0.0; }
  float Arm(double t, bool after) const { return (after ? 100.0f : 10.0f) + 8 * static_cast<float>(std::sin(t * 3)); }
};

BodyBone TurnedUp(double radians) {
  BodyBone bone;
  bone.turn[1] = static_cast<float>(std::sin(radians / 2));
  bone.turn[3] = static_cast<float>(std::cos(radians / 2));
  bone.turn_is = BodyIs::Value;
  return bone;
}
double AngleOf(const BodyBone& bone) { return 2.0 * std::atan2(bone.turn[1], bone.turn[3]) * 180 / kPi; }

// The body as the capture looked at it: every tick, the first of them at `first`.
BodyTrack BodyOf(const Cut& cut, double first, double until) {
  BodyTrack track;
  track.feet_below = kFeetBelow;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, static_cast<uint16_t>(1 + cut.limbs)}};
  for (int i = 0; first + i * kTick <= until; ++i) {
    const double t = first + i * kTick;
    const bool after = t >= cut.at, raised = first + (i + cut.pose_early) * kTick >= cut.at;
    BodyBone body = TurnedUp(cut.Heading(after));
    const WalkPoint at = cut.Place(t, after);
    for (size_t k = 0; k < 3; ++k) body.place[k] = at[k];
    body.place[1] += kFeetBelow;
    body.place_is = BodyIs::Value;
    std::vector<BodyBone> bones(static_cast<size_t>(1 + cut.limbs), TurnedUp(cut.Arm(t, raised) * kPi / 180));
    bones[0] = TurnedUp(0.1);
    writer.Add(t, layout, body, bones.data(), bones.size());
  }
  writer.Finish();
  return track;
}

float Apart(const WalkPoint& a, const float* b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// Wherever in the track's blocks it falls, no moment has a place or a pose between the two.
void NothingIsBetweenTwoPlaces() {
  for (const double at : {0.5, 0.838, 0.8639, 0.8911, 2.0}) {
    Cut cut;
    cut.at = at;
    const BodyTrack track = BodyOf(cut, 0, 4);
    CHECK(track.leaps.size() == 1);
    BodyReader reader, kept;
    BodyPose pose, other;
    BodyBone alone;
    float off = 0;
    double arm = 0;
    int sides = 0;
    bool same = true;
    for (double t = at - 0.2; t < at + 0.2; t += 0.001) {
      CHECK(reader.At(track, t, &pose) && kept.AtKept(track, t, &other) && reader.BodyAt(track, t, &alone));
      const bool after = AngleOf(pose.body) > 45;
      // Held at the last sample until the first one there.
      const double shows = after ? std::max(t, at) : std::min(t, at);
      WalkPoint feet = cut.Place(shows, after);
      feet[1] += kFeetBelow;
      off = std::max({off, Apart(feet, pose.body.place), Apart(feet, other.body.place), Apart(feet, alone.place)});
      const float raised = cut.Arm(shows, after);
      arm = std::max({arm, std::fabs(AngleOf(pose.bones[1]) - raised), std::fabs(AngleOf(other.bones[1]) - raised)});
      arm = std::max(arm, std::fabs(AngleOf(pose.body) - (after ? 90 : 0)));
      same = same && std::fabs(AngleOf(other.body) - AngleOf(pose.body)) < 0.01;
      sides |= after ? 2 : 1;
    }
    CHECK(off < 0.05f && arm < 1 && same && sides == 3);
  }
}

constexpr int kLimbs = 11;   // with the first bone as many as tell a pose
// The numbers of the last look before a leap at a second and of the first one from there on.
int FirstThere(double at) { return static_cast<int>(std::ceil(at / kTick - 1e-9)); }
bool IsLeap(const BodyLeap& leap, int before, int after, bool pose_first) {
  return leap.before == static_cast<uint32_t>(std::lround(before * kTick * kBodyTicks)) &&
         leap.after == static_cast<uint32_t>(std::lround(after * kTick * kBodyTicks)) && leap.pose_first == pose_first;
}

// How far a track's readers are from what somebody was at a moment, where nothing is shown between the looks `before` and
// `after`: every millisecond about them, and at each look's own time.
struct OffBy {
  double metres = 0, degrees = 0;   // the place, and the heading or the arm
  int sides = 0;
  bool the_same = true;             // At, AtKept and BodyAt
};
OffBy OffAbout(const BodyTrack& track, const Cut& cut, int before, int after) {
  std::vector<double> moments;
  for (int ms = -200; ms <= 200; ++ms) moments.push_back(cut.at + ms * 0.001);
  for (int i = before - 7; i <= after + 7; ++i) {
    moments.push_back(i * kTick);
    moments.push_back(std::lround(i * kTick * kBodyTicks) / kBodyTicks);
  }
  OffBy off;
  BodyReader reader, kept;
  BodyPose pose, other;
  BodyBone alone;
  const double was = before * kTick, is = after * kTick;
  for (const double t : moments) {
    CHECK(reader.At(track, t, &pose) && kept.AtKept(track, t, &other) && reader.BodyAt(track, t, &alone));
    // They go there with the first look that has something of the new place, as the picture cuts; a hair beside that is the rounding's.
    const double goes = (before + 1) * kTick;
    const bool there = std::fabs(t - goes) < 1e-4 ? AngleOf(pose.body) > 45 : t > goes;
    const double shows = there ? std::max(t, is) : std::min(t, was);
    WalkPoint feet = cut.Place(shows, there);
    feet[1] += kFeetBelow;
    off.metres = std::max<double>({off.metres, Apart(feet, pose.body.place), Apart(feet, other.body.place), Apart(feet, alone.place)});
    const double faces = cut.Heading(there) * 180 / kPi;
    off.degrees = std::max({off.degrees, std::fabs(AngleOf(pose.body) - faces), std::fabs(AngleOf(other.body) - faces), std::fabs(AngleOf(alone) - faces)});
    for (size_t i = 1; i < pose.bones.size(); ++i) {
      const double raised = cut.Arm(shows, there);
      off.degrees = std::max({off.degrees, std::fabs(AngleOf(pose.bones[i]) - raised), std::fabs(AngleOf(other.bones[i]) - raised)});
    }
    off.the_same = off.the_same && pose.layout == other.layout && std::equal(pose.body.place, pose.body.place + 3, alone.place) &&
                   DegreesApart(pose.body.turn, other.body.turn) < 0.01f && DegreesApart(pose.bones[1].turn, other.bones[1].turn) < 0.01f;
    off.sides |= there ? 2 : 1;
  }
  return off;
}

// The game gave out the new pose while they still stood at the old place, or in the very tick they were put elsewhere: either
// way nobody is seen in the pose of the one place at the other. Up to both ends of a block and beyond them.
void ThePoseComesWithThePlace() {
  for (const double at : {0.5, 0.83, 0.838, 0.8639, 0.88, 0.8911, 2.0}) {
    for (const int early : {1, 0}) {
      Cut cut;
      cut.at = at;
      cut.metres = 4;
      cut.limbs = kLimbs;
      cut.pose_early = early;
      const BodyTrack track = BodyOf(cut, 0, 4);
      const int after = FirstThere(at), before = after - 1 - early;
      CHECK(track.leaps.size() == 1 && IsLeap(track.leaps[0], before, after, early == 1));
      const OffBy off = OffAbout(track, cut, before, after);
      CHECK(off.metres < 0.01 && off.degrees < 1 && off.the_same && off.sides == 3);
      if (off.metres >= 0.01 || off.degrees >= 1) std::printf("  %.4f s, %d early: %.3f m and %.1f degrees off\n", at, early, off.metres, off.degrees);
      // Up to the look with the new pose, and from there on.
      BodyReader reader;
      BodyPose pose;
      const double middle = (track.leaps[0].before + track.leaps[0].after) / 2.0 / kBodyTicks;
      CHECK(reader.At(track, middle, &pose));
      if (middle * kBodyTicks * 2 == track.leaps[0].before + track.leaps[0].after) CHECK((AngleOf(pose.body) > 45) == (early == 1) && (AngleOf(pose.bones[1]) > 45) == (early == 1));
    }
    // A pose that comes after the place was so in the game too.
    Cut late;
    late.at = at;
    late.metres = 4;
    late.limbs = kLimbs;
    late.pose_early = -1;
    const BodyTrack track = BodyOf(late, 0, 4);
    const int after = FirstThere(at);
    CHECK(track.leaps.size() == 1 && IsLeap(track.leaps[0], after - 1, after, false));
    BodyReader reader;
    BodyPose pose;
    CHECK(reader.At(track, after * kTick, &pose) && AngleOf(pose.body) > 85 && AngleOf(pose.bones[1]) < 45);
  }
}

// Somebody look by look: where they are along one line, how far all their bones that move are turned, and which skeleton
// they have.
struct Look {
  double seconds = 0;
  float x = 0;
  float pose = 0;          // degrees
  uint32_t skeleton = 1;
  bool placed = true;
  bool rests = false;      // but for a few bones
};
// They walk, and their pose changes by `turns` from each look to the next.
std::vector<Look> Walking(int count, float turns = 0.5f) {
  std::vector<Look> looks;
  for (int i = 0; i < count; ++i) looks.push_back({i * kTick, 100 + 1.5f * static_cast<float>(i * kTick), 10 + turns * static_cast<float>(i)});
  return looks;
}
void PutOn(std::vector<Look>* looks, size_t from, float metres) {
  for (size_t i = from; i < looks->size(); ++i) (*looks)[i].x += metres;
}
void Turn(std::vector<Look>* looks, size_t from, float degrees) {
  for (size_t i = from; i < looks->size(); ++i) (*looks)[i].pose += degrees;
}
// The look `at` and all after it come so many seconds later, and until then they go on as they did.
void ComesLate(std::vector<Look>* looks, size_t at, double seconds) {
  const Look was = (*looks)[at - 1], is = (*looks)[at];
  const double longer = seconds / (is.seconds - was.seconds);
  for (size_t i = at; i < looks->size(); ++i) {
    (*looks)[i].seconds += seconds;
    (*looks)[i].x += (is.x - was.x) * static_cast<float>(longer);
    (*looks)[i].pose += (is.pose - was.pose) * static_cast<float>(longer);
  }
}
void Wait(std::vector<Look>* looks, size_t from, double seconds) {
  for (size_t i = from; i < looks->size(); ++i) (*looks)[i].seconds += seconds;
}
// `bones` of the body, the first `moving` of them turned, and `hair` that keeps still.
BodyTrack TrackOf(const std::vector<Look>& looks, int bones = 12, int moving = 12, int hair = 0) {
  BodyTrack track;
  track.feet_below = kFeetBelow;
  BodyWriter writer(&track);
  for (const Look& look : looks) {
    BodyLayout layout;
    layout.groups = {{look.skeleton, static_cast<uint16_t>(bones)}};
    if (hair > 0) layout.groups.push_back({77, static_cast<uint16_t>(hair)});
    BodyBone body;
    if (look.placed) {
      body = TurnedUp(0);
      body.place[0] = look.x;
      body.place_is = BodyIs::Value;
    }
    std::vector<BodyBone> all(static_cast<size_t>(bones + hair), TurnedUp(0.2));
    std::fill_n(all.begin(), std::min(moving, bones), TurnedUp(look.pose * kPi / 180));
    if (look.rests) std::fill(all.begin() + 3, all.end(), BodyBone{});
    writer.Add(look.seconds, layout, body, all.data(), all.size());
  }
  writer.Finish();
  return track;
}

// With 40 the first look at the new place: whether 39, the last one before it, is told to have the new pose, and that nobody
// is seen between the two ends in any case.
bool PoseFirst(const std::vector<Look>& looks, int bones = 12, int moving = 12, int hair = 0, size_t there = 40) {
  const BodyTrack track = TrackOf(looks, bones, moving, hair);
  const auto ticks = [&](size_t look) { return static_cast<uint32_t>(std::lround(looks[look].seconds * kBodyTicks)); };
  const auto leap = std::find_if(track.leaps.begin(), track.leaps.end(), [&](const BodyLeap& one) { return one.after == ticks(there); });
  CHECK(leap != track.leaps.end());
  if (leap == track.leaps.end()) return false;
  CHECK(leap->before == ticks(leap->pose_first ? there - 2 : there - 1));
  BodyReader reader, kept;
  BodyPose one, other;
  BodyBone alone;
  bool good = true;
  for (double t = 0; t <= looks.back().seconds; t += 0.001) {
    good = good && reader.At(track, t, &one) && kept.AtKept(track, t, &other) && reader.BodyAt(track, t, &alone);
    good = good && one.layout == other.layout && one.body.place[0] == alone.place[0] && std::fabs(other.body.place[0] - alone.place[0]) < 0.001f;
    if (t * kBodyTicks <= leap->before || t * kBodyTicks >= leap->after) continue;
    const Look& was = looks[leap->pose_first ? there - 2 : there - 1];
    const Look& shown = one.body.place[0] > (was.x + looks[there].x) / 2 ? looks[there] : was;
    good = good && std::fabs(one.body.place[0] - shown.x) < 0.001f && std::fabs(AngleOf(one.bones[0]) - shown.pose) < 0.1;
  }
  CHECK(good);
  return leap->pose_first;
}

// Only a pose that changes for itself just before the place does is taken for the new place's, and only where that can be
// told.
void OnlyAPoseOfTheNewPlaceIsToldFirst() {
  const auto looks = [](size_t pose_at, float degrees, float turns = 0.5f) {
    std::vector<Look> all = Walking(80, turns);
    PutOn(&all, 40, 5);
    Turn(&all, pose_at, degrees);
    return all;
  };
  CHECK(PoseFirst(looks(39, 60)));
  // It does not change at all, with the place, or a look after it.
  CHECK(!PoseFirst(looks(39, 0)) && !PoseFirst(looks(40, 60)) && !PoseFirst(looks(41, 60)));
  // By a little, as in one who runs, in each look; with 3 degrees in each it takes 9, with 6 it takes 18.
  CHECK(!PoseFirst(looks(39, 3)) && PoseFirst(looks(39, 4)));
  CHECK(!PoseFirst(looks(39, 0, 3)) && !PoseFirst(looks(39, 5.5f, 3)) && PoseFirst(looks(39, 6.5f, 3)));
  CHECK(!PoseFirst(looks(39, 1, 6)) && !PoseFirst(looks(39, 11, 6)) && PoseFirst(looks(39, 13, 6)));
  // More with the place than before it.
  std::vector<Look> both = looks(39, 20);
  Turn(&both, 40, 40);
  CHECK(!PoseFirst(both));

  // At the start of a track there is no look before that to show instead; or none before that one to compare.
  for (const size_t there : {size_t{1}, size_t{2}, size_t{3}}) {
    std::vector<Look> all = Walking(80);
    PutOn(&all, there, 5);
    Turn(&all, there - 1, 60);
    CHECK(PoseFirst(all, 12, 12, 0, there) == (there > 1));
  }
  // Nor is there after a while in which nobody looked, before either look; further back it does not matter.
  for (const size_t from : {size_t{38}, size_t{39}, size_t{40}}) {
    std::vector<Look> all = looks(39, 60);
    Wait(&all, from, 0.6);
    CHECK(PoseFirst(all) == (from == 38));
  }
  // The game made another skeleton of them: two poses of those are not compared.
  for (const size_t from : {size_t{38}, size_t{39}, size_t{40}}) {
    std::vector<Look> all = looks(39, 60);
    for (size_t i = from; i < all.size(); ++i) all[i].skeleton = 2;
    CHECK(PoseFirst(all) == (from == 38));
  }
  // With no look before those the step to the new place tells how they move: one who runs has turned a little more by chance.
  const auto unseen = [&](float degrees, float turns) {
    std::vector<Look> clothes = looks(39, degrees, turns), away = clothes;
    for (size_t i = 38; i < clothes.size(); ++i) clothes[i].skeleton = 2;
    Wait(&away, 38, 0.6);
    std::vector<Look> first = Walking(80, turns);
    PutOn(&first, 2, 5);
    Turn(&first, 1, degrees);
    const bool told = PoseFirst(clothes);
    CHECK(PoseFirst(away) == told && PoseFirst(first, 12, 12, 0, 2) == told);
    return told;
  };
  CHECK(!unseen(0.5f, 5) && !unseen(5.5f, 3) && unseen(6.5f, 3));
  // The look before that has no place: they were in a seat.
  std::vector<Look> sat = looks(39, 60);
  for (size_t i = 0; i < 39; ++i) sat[i].placed = false;
  CHECK(!PoseFirst(sat));
  // Too few bones tell nothing; it is the body's own that do, not its hair, and the first of them.
  CHECK(!PoseFirst(looks(39, 60), 7, 7) && PoseFirst(looks(39, 60), 8, 8));
  CHECK(PoseFirst(looks(39, 6), 12, 12, 40) && PoseFirst(looks(39, 5), 130, 90));
  for (const size_t rests : {size_t{36}, size_t{37}, size_t{38}, size_t{39}, size_t{40}}) {
    std::vector<Look> all = looks(39, 60);
    all[rests].rests = true;
    CHECK(PoseFirst(all) == (rests == 36));
  }

  // The game stands still for a moment and the look before the leap comes late, or the one before that, or the first at the
  // new place: they only went on for longer, a walker and one who runs. The new place's pose is told there as well.
  for (const size_t late : {size_t{38}, size_t{39}, size_t{40}}) {
    for (const double by : {0.03, 0.073, 0.2}) {
      for (const float turns : {1.5f, 3.0f, 5.0f}) {
        std::vector<Look> all = Walking(80, turns);
        ComesLate(&all, late, by);
        PutOn(&all, 40, 5);
        CHECK(!PoseFirst(all));
        if (turns > 1.5f) continue;
        Turn(&all, 39, 60);
        CHECK(PoseFirst(all));
      }
    }
  }
  // So it is with no look before those, for one who has turned a little more by chance.
  std::vector<Look> new_clothes = Walking(80, 1.5f);
  for (size_t i = 38; i < new_clothes.size(); ++i) new_clothes[i].skeleton = 2;
  ComesLate(&new_clothes, 39, 0.073);
  PutOn(&new_clothes, 40, 5);
  Turn(&new_clothes, 39, 1);
  CHECK(!PoseFirst(new_clothes));
  // What it changes with the place counts for more as well: 9.5 degrees in 27 ms are more than 12 in 100.
  std::vector<Look> slow = Walking(80);
  ComesLate(&slow, 39, 0.073);
  PutOn(&slow, 40, 5);
  Turn(&slow, 39, 10);
  CHECK(PoseFirst(slow));
  Turn(&slow, 40, 9);
  CHECK(!PoseFirst(slow));
  // But neither step counts for less where it is the longer one: they turned as far a look before, and more with the place.
  std::vector<Look> quick = looks(39, 6, 2), after = looks(39, 12);
  CHECK(PoseFirst(quick) && PoseFirst(after));
  ComesLate(&quick, 38, 0.073);
  CHECK(!PoseFirst(quick));
  ComesLate(&after, 40, 0.073);
  CHECK(PoseFirst(after));
  Turn(&after, 40, 14);
  CHECK(!PoseFirst(after));

  // Two steps that far one after the other are none, or the one that is far more than the other alone.
  std::vector<Look> twice = looks(39, 60);
  PutOn(&twice, 41, 6);
  CHECK(TrackOf(twice).leaps.empty());
  std::vector<Look> once = looks(40, 60);
  PutOn(&once, 40, 25);
  PutOn(&once, 41, 4);
  CHECK(!PoseFirst(once) && TrackOf(once).leaps.size() == 1);
}

// Far off the game makes few of the bones, and those are taken from the looks beside it that have them all: never from the one
// that has the new pose at the old place.
void WhatIsMissingIsNotOfTheOddLook() {
  constexpr int kBody = 40, kFar = 300;
  BodyTrack track;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, kBody}, {2, kFar}};
  for (int i = 0; i < 80; ++i) {
    const bool whole = i < 10 || i == 39 || i > 70;
    std::vector<BodyBone> bones(kBody + kFar);
    std::fill_n(bones.begin(), kBody, TurnedUp((i >= 39 ? 70 : 10) * kPi / 180));
    if (whole) std::fill_n(bones.begin() + kBody, kFar, TurnedUp((i == 39 ? 150 : 20) * kPi / 180));
    BodyBone body = TurnedUp(0);
    body.place[0] = i >= 40 ? 5.0f : 0.0f;
    body.place_is = BodyIs::Value;
    writer.Add(i * kTick, layout, body, bones.data(), bones.size());
  }
  writer.Finish();
  CHECK(track.leaps.size() == 1 && IsLeap(track.leaps[0], 38, 40, true));
  BodyReader reader, kept;
  BodyPose pose, other;
  double off = 0;
  for (double t = 0; t < 79 * kTick; t += 0.001) {
    CHECK(reader.At(track, t, &pose) && kept.AtKept(track, t, &other));
    off = std::max({off, std::fabs(AngleOf(pose.bones[kBody]) - 20), std::fabs(AngleOf(other.bones[kBody]) - 20)});
  }
  CHECK(off < 0.1);
}

// Read again from a file they are the same.
void AFileHasTheSameLeaps() {
  Cut cut;
  cut.at = 1;
  cut.limbs = kLimbs;
  cut.pose_early = 1;
  BodyFile file, back;
  file.tracks.push_back(BodyOf(cut, 0, 4));
  cut.pose_early = 0;
  file.tracks.push_back(BodyOf(cut, 0, 4));
  namespace fs = std::filesystem;
  const fs::path folder = fs::temp_directory_path() / "g6d_leaps_tests";
  std::string id, error;
  CHECK(WriteBodyFile(folder, file, &id, &error) && ReadBodyFile(BodyPathIn(folder, id), &back, &error) && back.tracks.size() == 2);
  for (size_t i = 0; i < std::min(back.tracks.size(), file.tracks.size()); ++i) {
    const std::vector<BodyLeap>&made = file.tracks[i].leaps, &read = back.tracks[i].leaps;
    CHECK(made.size() == 1 && read.size() == 1);
    if (made.size() != 1 || read.size() != 1) continue;
    CHECK(read[0].before == made[0].before && read[0].after == made[0].after && read[0].pose_first == (i == 0) && made[0].pose_first == (i == 0));
  }
  std::error_code none;
  fs::remove_all(folder, none);
}

// Hit by a car at 40 m/s they are on their way at every moment of it.
void WhoIsThrownGoesTheWay() {
  BodyTrack track;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, 1}};
  std::vector<float> way;
  float x = 0, speed = 1.5f;
  for (int i = 0; i < 60; ++i) {
    if (i == 30) speed = 40;
    if (i > 33) speed *= 0.8f;
    x += speed * static_cast<float>(kTick);
    way.push_back(x);
    BodyBone body = TurnedUp(0);
    body.place[0] = x;
    body.place_is = BodyIs::Value;
    const BodyBone bone = TurnedUp(0.2);
    writer.Add(i * kTick, layout, body, &bone, 1);
  }
  writer.Finish();
  CHECK(track.leaps.empty());
  BodyReader reader;
  BodyBone body;
  for (size_t i = 1; i < way.size(); ++i) {
    CHECK(reader.BodyAt(track, (static_cast<double>(i) - 0.5) * kTick, &body));
    CHECK(std::fabs(body.place[0] - (way[i] + way[i - 1]) / 2) < 0.02f);
  }
}

BodySample Sample(const Cut& cut, double t) {
  BodySample sample;
  sample.seconds = t;
  sample.place = cut.Place(t, t >= cut.at);
  sample.heading = static_cast<float>(cut.Heading(t >= cut.at));
  return sample;
}
// The recording with them in it, seen from `from` to `until`.
OtherTrack SeenBy(const Cut& cut, double from, double until, bool fought, double tick = kTick) {
  OtherTrack track;
  track.key = 3;
  track.kit = kStreet;
  track.name = "Passer-by";
  track.fought = fought;
  for (int i = 0; from + i * tick <= until; ++i) {
    OtherSample one;
    one.body = Sample(cut, from + i * tick);
    track.samples.push_back(one);
  }
  track.movement = 0;
  return track;
}
Document FilmWith(const OtherTrack& they, double seconds) {
  Document doc(GameFilm());
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i / 30.0 < seconds - 1e-9; ++i) {
    BodySample one;
    one.seconds = i / 30.0;
    one.place = {100, 2, 200};
    recording.body.push_back(one);
  }
  recording.movement = kFile;
  recording.movement_track = 0;
  recording.others = {they};
  AddRecordedWalk(&doc, 0, "player_story000_01", "You", "Jason", recording, MeasuredGaits());
  return doc;
}
const Item* Them(const Document& doc) {
  for (const Item& item : doc.shot().items) {
    if (item.name == "Passer-by") return &item;
  }
  return nullptr;
}

// At every quarter of a frame they are in the film, in a pose and at the place of that moment: where the recording has them
// before the cut, or after it.
void Plays(const Shot& shot, const Item& they, const BodyTrack& track, const Cut& cut, double from, double until, int fps, double late = 0) {
  const std::vector<WalkBlock> blocks = WalkBlocksOf(they, fps, MeasuredGaits());
  const std::vector<BodySpan> spans = BodySpansOf(they, blocks, fps, [&](const BodyUse&) { return &track; });
  BodyReader reader, other;
  int gone = 0, walked = 0, unplaced = 0, moments = 0;
  double off = 0, turned = 0, arm = 0, when = 0;
  for (double frame = from; frame < until; frame += 0.25) {
    ++moments;
    if (!InScene(shot, they, frame, fps, MeasuredGaits())) ++gone;
    const BodyMoment now = RealBodyAt(they, spans, frame, fps);
    if (!now.inside || now.body < 1) {
      ++walked;
      continue;
    }
    const BodySpan& span = spans[static_cast<size_t>(now.span)];
    const size_t walk = static_cast<size_t>(std::max(0, span.walk));
    BodyPose pose;
    WalkPoint place{};
    float heading = 0;
    if (!reader.At(track, now.seconds, &pose) ||
        !BodyPlace(track, &other, they.walks[walk], blocks[walk], span, pose.body, &place, &heading)) {
      ++unplaced;
      continue;
    }
    const bool after = AngleOf(pose.bones[1]) > 55;
    const double t = frame / fps + late, shows = after ? std::max(t, cut.at) : std::min(t, cut.at);
    const WalkPoint was = cut.Place(shows, after);
    off = std::max(off, static_cast<double>(Apart(was, place.data())));
    turned = std::max(turned, std::fabs(std::remainder(heading - cut.Heading(after), 2 * kPi)) * 180 / kPi);
    arm = std::max(arm, std::fabs(AngleOf(pose.bones[1]) - cut.Arm(shows, after)));
    when = std::max(when, after ? cut.at - t : t - cut.at);
  }
  CHECK(gone == 0);
  CHECK(walked == 0);
  CHECK(unplaced == 0);
  CHECK(off < 0.08 && turned < 1 && arm < 2);   // a frame's rounding and a tick of a walk
  CHECK(when < 0.06);
  if (gone + walked + unplaced > 0 || off >= 0.08 || turned >= 1 || arm >= 2 || when >= 0.06) {
    std::printf("  of %d: gone %d, walked %d, without a place %d; off by %.3f m, %.1f and %.1f degrees, %.3f s\n", moments, gone, walked,
                unplaced, off, turned, arm, when);
  }
}

// One of the street has a take for each place. The capture looks in ticks of its own: the last of them before the cut may lie
// after the recorder's, and the first one after it too.
void APasserByIsThereAcrossACut() {
  using Seen = std::pair<double, double>;
  for (const double looks : {0.0, 0.004, 0.013, 0.022}) {
    for (const auto& [at, tick] : {Seen{5.0, kTick}, Seen{5.0131, kTick}, Seen{7.77, kTick}, Seen{5.0121, 0.004}, Seen{5.0231, 0.004}}) {
      Cut cut;
      cut.at = at;
      const BodyTrack track = BodyOf(cut, looks, 12);
      const Document doc = FilmWith(SeenBy(cut, 0, 11.5, false, tick), 12);
      const int fps = doc.film().fps;
      const Item* they = Them(doc);
      CHECK(they && they->walks.size() == 2);
      if (!they || they->walks.size() != 2) continue;
      // The first take lasts up to the very frame the second begins at.
      const double first_here = std::ceil(at / tick - 1e-9) * tick;
      CHECK(they->walks[1].start == static_cast<int>(std::lround(first_here * fps)));
      const std::vector<WalkBlock> blocks = WalkBlocksOf(*they, fps, MeasuredGaits());
      CHECK(blocks[1].start == they->walks[1].start && blocks[0].start + blocks[0].frames == blocks[1].start);
      Plays(doc.shot(), *they, track, cut, 1, 11 * fps, fps);
      // Cut to begin with any of the frames about it, the first take is a frame or two and may begin after the capture's look.
      for (int first = blocks[1].start - 3; first <= blocks[1].start + 1; ++first) {
        Shot late = doc.shot();
        CHECK(TrimShot(&late, first, 11 * fps, fps, MeasuredGaits()));
        for (const Item& item : late.items) {
          if (item.name == "Passer-by") Plays(late, item, track, cut, 0, 3 * fps, fps, static_cast<double>(first) / fps);
        }
      }
    }
  }
}

// In a film made before, the first take ends with their last tick there and the second begins with the next, on a frame of
// its own: up to three frames of nobody.
void AnOldFilmHasThemThereToo() {
  Cut cut;
  const BodyTrack track = BodyOf(cut, 0.009, 12);
  Document doc = FilmWith(SeenBy(cut, 0, 11.5, false), 12);
  const int fps = doc.film().fps;
  const Item* made = Them(doc);
  CHECK(made && made->walks.size() == 2);
  if (!made || made->walks.size() != 2) return;
  for (const int hole : {1, 2, 3}) {
    Item old = *made;
    std::vector<BodyKey>& take = old.walks[0].take;
    const float ends = static_cast<float>(old.walks[1].start - hole + 0.3) / static_cast<float>(fps);
    const OnPath last = TakeAt(take, take.front().place, take.front().heading, ends);
    while (!take.empty() && take.back().seconds >= ends) take.pop_back();
    BodyKey key = take.back();
    key.seconds = ends;
    key.place = last.position;
    take.push_back(key);
    Plays(doc.shot(), old, track, cut, 1, 11 * fps, fps);
    // Cut to begin between the two they are there from the first frame on, where they were.
    const std::vector<WalkBlock> whole = WalkBlocksOf(old, fps, MeasuredGaits());
    CHECK(whole[0].start + whole[0].frames == whole[1].start - hole + 1);
    for (int first = whole[0].start + whole[0].frames - 1; first <= whole[1].start; ++first) {
      Shot late = doc.shot();
      for (Item& item : late.items) item = item.id == old.id ? old : item;
      CHECK(TrimShot(&late, first, 11 * fps, fps, MeasuredGaits()));
      const auto they = std::find_if(late.items.begin(), late.items.end(), [&](const Item& item) { return item.id == old.id; });
      CHECK(they != late.items.end() && they->walks.size() == (first < whole[1].start ? 2u : 1u));
      if (they != late.items.end()) Plays(late, *they, track, cut, 0, 5 * fps, fps, static_cast<double>(first) / fps);
    }
    // The second take put elsewhere by hand: up to its start nobody is seen where it was.
    const WalkPoint here = cut.Place(old.walks[1].body.from, true);
    SetApart(&old.walks[1], MarkOf(old), MarkHeading(old), {here[0] + 20, here[1], here[2]}, static_cast<float>(cut.Heading(true)));
    const std::vector<WalkBlock> blocks = WalkBlocksOf(old, fps, MeasuredGaits());
    const std::vector<BodySpan> spans = BodySpansOf(old, blocks, fps, [&](const BodyUse&) { return &track; });
    BodyReader reader, other;
    for (double frame = old.walks[1].start - 6; frame < old.walks[1].start + 6; frame += 0.25) {
      const BodyMoment now = RealBodyAt(old, spans, frame, fps);
      const size_t walk = frame < old.walks[1].start ? 0 : 1;
      BodyPose pose;
      WalkPoint place{};
      float heading = 0;
      CHECK(now.inside && spans[static_cast<size_t>(now.span)].walk == static_cast<int>(walk) && reader.At(track, now.seconds, &pose));
      CHECK(BodyPlace(track, &other, old.walks[walk], blocks[walk], spans[static_cast<size_t>(now.span)], pose.body, &place, &heading));
      const WalkPoint was = walk == 0 ? cut.Place(cut.at, false) : WalkPoint{here[0] + 20, here[1], here[2]};
      CHECK(Apart(was, place.data()) < 0.3f);
    }
  }
  // Two takes that were near enough in a film of 60 frames a second.
  for (const auto& [ends, next] : {std::pair<double, int>{5060.56, 5063}, {3195.87, 3197}, {4428.33, 4430}}) {
    WalkBlock one, other;
    one.start = 5;
    one.seconds = (ends - one.start) / 60;
    other.start = next;
    CHECK(GoesRightOn(one, other, 60));
  }
  // Who was gone for two seconds and is seen elsewhere is not there meanwhile, and nobody moves them.
  Item gone = *made;
  gone.walks[1].start += 2 * fps;
  const std::vector<WalkBlock> blocks = WalkBlocksOf(gone, fps, MeasuredGaits());
  const double between = gone.walks[1].start - fps;
  CHECK(!InScene(doc.shot(), gone, between, fps, MeasuredGaits()));
  CHECK(!RealBodyAt(gone, BodySpansOf(gone, blocks, fps, [&](const BodyUse&) { return &track; }), between, fps).any());
  // Nor is a take of the other's own that they only stood beside: one that is not switched to it.
  Item off = *made;
  off.walks[1].body.on = false;
  const std::vector<BodySpan> spans = BodySpansOf(off, WalkBlocksOf(off, fps, MeasuredGaits()), fps, [&](const BodyUse&) { return &track; });
  CHECK(spans.size() == 1 && spans[0].until <= off.walks[1].start && spans[0].reads_until > 1e8);
}

// Whoever is there for all of it has one take, and so has one of the street who is put less far off than tells two places
// apart: it stands still up to the cut. Cut to begin anywhere about it, the film has them where they were.
void OneTakeGoesOnOverACut() {
  for (const auto& [metres, fought] : {std::pair<float, bool>{5.0f, true}, {1.1f, true}, {1.1f, false}}) {
    Cut cut;
    cut.metres = metres;
    cut.up = metres > 2 ? 1.5f : 0.0f;
    const BodyTrack track = BodyOf(cut, 0.011, 12);
    const Document doc = FilmWith(SeenBy(cut, 0, 11.5, fought), 12);
    const int fps = doc.film().fps;
    const Item* they = Them(doc);
    CHECK(they && they->walks.size() == 1);
    if (!they || they->walks.size() != 1) continue;
    Plays(doc.shot(), *they, track, cut, 1, 11 * fps, fps);
    // Walked without the recorded body too: never on the way between the two.
    double off = 0;
    for (double frame = 1; frame < 11 * fps; frame += std::fabs(frame - 5 * fps) < 3 ? 0.01 : 0.25) {
      const Stand stand = StandOf(*they, frame, fps, MeasuredGaits());
      const double t = frame / fps;
      const WalkPoint there = cut.Place(std::min(t, cut.at), false), here = cut.Place(std::max(t, cut.at), true);
      off = std::max(off, static_cast<double>(std::min(Apart(there, stand.position.data()), Apart(here, stand.position.data()))));
    }
    CHECK(off < 0.08);
    if (off >= 0.08) std::printf("  %.3f m from either\n", off);
    for (const int beside : {-9, -6, -5, -4, -3, -2, -1, 0, 1, 2, 3, 9}) {
      Shot late = doc.shot();
      const int first = 5 * fps + beside;
      CHECK(TrimShot(&late, first, 11 * fps, fps, MeasuredGaits()));
      for (const Item& item : late.items) {
        if (item.name == "Passer-by") Plays(late, item, track, cut, 0.5, 5 * fps, fps, static_cast<double>(first) / fps);
      }
    }
  }
}

// Who is walked, as without a movement of their own, stands at the old place up to the cut, whatever is left out of the walk.
void WhoIsWalkedIsNotOnTheWay() {
  for (const float metres : {1.1f, 2.0f}) {
    for (const bool fought : {false, true}) {
      Cut cut;
      cut.metres = metres;
      cut.up = 0;
      OtherTrack track = SeenBy(cut, 0, 11.5, fought);
      track.movement = -1;
      const Document doc = FilmWith(track, 12);
      const int fps = doc.film().fps;
      const Item* they = Them(doc);
      CHECK(they && !they->walks.empty() && !they->walks[0].body.has());
      if (!they) continue;
      double off = 0;
      for (double frame = 4 * fps; frame < 6 * fps; frame += 0.02) {
        const Stand stand = StandOf(*they, frame, fps, MeasuredGaits());
        const double t = frame / fps;
        const WalkPoint there = cut.Place(std::min(t, cut.at), false), here = cut.Place(std::max(t, cut.at), true);
        off = std::max(off, static_cast<double>(std::min(Apart(there, stand.position.data()), Apart(here, stand.position.data()))));
      }
      CHECK(off < 0.08);
      if (off >= 0.08) std::printf("  put %.1f m on: %.3f m from either\n", metres, off);
    }
  }
}

// A take whose keys have something go on along x at 1.5 m/s, and from the second `at` to `lasts` later be put `metres` aside,
// turned by a right angle, on a slope.
std::vector<BodyKey> PutAside(double at, double lasts, float metres) {
  std::vector<BodyKey> take;
  const auto key = [&](double t, bool after) {
    BodyKey one;
    one.seconds = static_cast<float>(t);
    one.place = {100 + 1.5f * static_cast<float>(t), after ? 3.0f : 2.0f, 200 + (after ? metres : 0)};
    one.heading = after ? 1.7f : 0.1f;
    one.pitch = after ? 0.3f : 0.0f;
    one.roll = after ? -0.2f : 0.05f;
    take.push_back(one);
  };
  for (double t = 0; t < at - 0.1; t += 0.5) key(t, false);
  key(at, false);
  key(at + lasts, true);
  for (double t = std::ceil(at + lasts + 0.1); t <= 10; t += 0.5) key(t, true);
  return take;
}
constexpr float kAside[3] = {1.7f, 0.3f, -0.2f}, kAhead[3] = {0.1f, 0.0f, 0.05f};   // how it faces, rises and leans

// It faces and leans as at the one place or as at the other, and as at the one it is at.
void NothingIsHalfTurned() {
  for (const auto& [lasts, metres] : {std::pair<double, float>{0.002, 5.0f}, {0.02, 12.0f}, {0.027, 12.0f}}) {
    const std::vector<BodyKey> take = PutAside(5, lasts, metres);
    bool sides[2] = {};
    for (double t = 4.9; t < 5.1; t += 0.0001) {
      const OnPath on = TakeAt(take, take.front().place, take.front().heading, t);
      float pitch = 0, roll = 0, heading = 0;
      TakeTilt(take, t, &pitch, &roll, &heading);
      const bool after = on.position[2] > 200 + metres / 2;
      sides[after] = true;
      const float* const as = after ? kAside : kAhead;
      CHECK(std::fabs(on.position[2] - (after ? 200 + metres : 200)) < 0.01f && std::fabs(on.heading - as[0]) < 0.001f);
      CHECK(std::fabs(heading - as[0]) < 0.001f && std::fabs(pitch - as[1]) < 0.001f && std::fabs(roll - as[2]) < 0.001f);
    }
    CHECK(sides[0] && sides[1]);
  }
  // What goes fast goes the way, and turns on it.
  std::vector<BodyKey> take = PutAside(5, 0.1, 12);
  float pitch = 0, roll = 0, heading = 0;
  TakeTilt(take, 5.05, &pitch, &roll, &heading);
  CHECK(std::fabs(heading - 0.9f) < 0.05f && std::fabs(TakeAt(take, take.front().place, 0.1f, 5.05).position[2] - 206) < 0.01f);
}

// A film cut to begin, or to end, at a frame in the middle of such a step is the same from there on as before: a take is placed
// by its first key.
void CutInsideTheStepAllOfItStays() {
  constexpr int kFps = 60;
  struct Step {
    double at, lasts;
    float metres;
  };
  for (const Step& step : {Step{4.9996, 0.002, 5}, Step{4.9988, 0.002, 5}, Step{4.9984, 0.002, 5}, Step{4.995, 0.027, 12},
                           Step{4.98, 0.027, 12}, Step{4.997, 0.02, 12}, Step{4.985, 0.02, 12}, Step{4.945, 0.08, 30},
                           Step{4.96, 0.09, 30}}) {
    Shot shot;
    shot.length = 600;
    Item person;
    person.id = 2;
    person.kind = ItemKind::Actor;
    person.marked = true;
    Walk walk;
    walk.name = "Recording 1";
    walk.take = PutAside(step.at, step.lasts, step.metres);
    MoveMarkAlone(&person, walk.take.front().place, static_cast<float>(walk.take.front().heading * 180 / kPi));
    person.walks = {walk};
    Item car;
    car.id = 3;
    car.kind = ItemKind::Vehicle;
    car.kit = "Vehicles/Sedans/allander/Allander";
    Drive drive;
    drive.name = "Recording 1";
    drive.take = walk.take;
    for (BodyKey& key : drive.take) key.place[0] += 60;
    MoveMarkAlone(&car, drive.take.front().place, static_cast<float>(drive.take.front().heading * 180 / kPi));
    car.drives = {drive};
    shot.items = {person, car};
    const DriveTracks before = BakeDrives(shot.items, kFps, {});
    const auto drove = TrackOf(before, 3);
    CHECK(drove);
    for (int frame = 297; drove && frame < 304; ++frame) {
      const VehiclePose pose = TrackAt(*drove, frame);
      const float* const as = pose.position[2] > 200 + step.metres / 2 ? kAside : kAhead;
      CHECK(std::fabs(pose.heading - as[0]) < 0.001f && std::fabs(pose.pitch - as[1]) < 0.001f && std::fabs(pose.bank - as[2]) < 0.001f);
    }
    for (int beside = 296; beside < 305; ++beside) {
      for (const bool begins : {true, false}) {
        Shot part = shot;
        const int first = begins ? beside : 0, last = begins ? 599 : beside;
        CHECK(TrimShot(&part, first, last, kFps, MeasuredGaits()));
        const DriveTracks after = BakeDrives(part.items, kFps, {});
        const auto drives = TrackOf(after, 3);
        CHECK(part.items.size() == 2 && drives);
        if (part.items.size() != 2 || !drives || !drove) continue;
        double off = 0, turned = 0, car_off = 0, car_turned = 0;
        for (int frame = first; frame <= last; ++frame) {
          const Stand was = StandOf(person, frame, kFps, MeasuredGaits()), is = StandOf(part.items[0], frame - first, kFps, MeasuredGaits());
          off = std::max(off, static_cast<double>(Apart(was.position, is.position.data())));
          turned = std::max(turned, std::fabs(std::remainder(static_cast<double>(was.heading) - is.heading, 2 * kPi)));
          const VehiclePose stood = TrackAt(*drove, frame), stands = TrackAt(*drives, frame - first);
          for (int k = 0; k < 3; ++k) car_off = std::max<double>(car_off, std::fabs(stood.position[k] - stands.position[k]));
          car_turned = std::max(car_turned, std::fabs(std::remainder(static_cast<double>(stood.heading) - stands.heading, 2 * kPi)));
          car_turned = std::max<double>(car_turned, std::fabs(stood.pitch - stands.pitch) + std::fabs(stood.bank - stands.bank));
        }
        CHECK(off < 0.02 && turned < 0.017 && car_off < 0.02 && car_turned < 0.017);
        if (off >= 0.02 || turned >= 0.017 || car_off >= 0.02 || car_turned >= 0.017) {
          std::printf("  %.4f s for %.3f s, cut to %d..%d: %.2f m and %.0f degrees, the car %.2f m and %.0f degrees off\n", step.at,
                      step.lasts, first, last, off, turned * 180 / kPi, car_off, car_turned * 180 / kPi);
        }
      }
    }
  }
}

// Of one whose pose came first, a take that begins at that very look, at the first one at the new place or anywhere about them
// keeps where the recording had them to its end: one take over the leap, or one for each place.
void ATakeAboutTheLeapKeepsItsPlace() {
  for (const bool fought : {true, false}) {
    // The look with the new pose at the old place is on a frame, and the first one at the new place is.
    for (const int there : {201, 200}) {
      Cut cut;
      cut.at = there * kTick - 0.01;
      cut.metres = 4;
      cut.limbs = kLimbs;
      cut.pose_early = 1;
      const BodyTrack track = BodyOf(cut, 0, 12);
      const double before = (there - 2) * kTick, after = there * kTick;
      CHECK(track.leaps.size() == 1 && IsLeap(track.leaps[0], there - 2, there, true));
      const Document doc = FilmWith(SeenBy(cut, 0, 11.5, fought), 12);
      const int fps = doc.film().fps, on = static_cast<int>(std::lround(200 * kTick * fps));
      CHECK(std::fabs(on - 200 * kTick * fps) < 1e-9);
      for (int first = on - 6; first <= on + 4; ++first) {
        Shot shot = doc.shot();
        CHECK(TrimShot(&shot, first == on - 6 ? 0 : first, 11 * fps, fps, MeasuredGaits()));
        const auto they = std::find_if(shot.items.begin(), shot.items.end(), [](const Item& item) { return item.name == "Passer-by"; });
        CHECK(they != shot.items.end() && (fought ? they->walks.size() == 1 : they->walks.size() <= 2));
        if (they == shot.items.end()) continue;
        const std::vector<WalkBlock> blocks = WalkBlocksOf(*they, fps, MeasuredGaits());
        const std::vector<BodySpan> spans = BodySpansOf(*they, blocks, fps, [&](const BodyUse&) { return &track; });
        BodyReader reader, other;
        double off = 0, turned = 0, arm = 0;
        int missed = 0;
        for (size_t i = 0; i < they->walks.size(); ++i) {
          const Walk& walk = they->walks[i];
          for (double t = 0; t < TakeSeconds(walk.take); t += 0.002) {
            const double frame = blocks[i].start + t * fps;
            if (i + 1 < blocks.size() && frame >= blocks[i + 1].start) break;
            const BodyMoment now = RealBodyAt(*they, spans, frame, fps);
            BodyPose pose;
            WalkPoint place{};
            float heading = 0;
            if (!now.inside || spans[static_cast<size_t>(now.span)].walk != static_cast<int>(i) || !reader.At(track, now.seconds, &pose) ||
                !BodyPlace(track, &other, walk, blocks[i], spans[static_cast<size_t>(now.span)], pose.body, &place, &heading)) {
              ++missed;
              continue;
            }
            // In the leap they are where the body was at the one end of it or at the other, which the take may have at another
            // moment of it; the first of two takes keeps them so up to its end.
            const double second = walk.body.from + t;
            const bool new_pose = AngleOf(pose.bones[1]) > 55;
            OnPath took = TakeAt(walk.take, blocks[i].from, blocks[i].from_heading, t);
            double metres = Apart(took.position, place.data());
            if (second > before - 1e-6 && (!new_pose || second < after + 1e-6)) {
              metres = std::min<double>(metres, Apart(cut.Place(new_pose ? after : before, new_pose), place.data()));
              took.heading = static_cast<float>(cut.Heading(new_pose));
            }
            off = std::max(off, metres);
            turned = std::max(turned, std::fabs(std::remainder(static_cast<double>(heading) - took.heading, 2 * kPi)) * 180 / kPi);
            arm = std::max(arm, std::fabs(AngleOf(pose.bones[1]) - cut.Arm(now.seconds, place[0] > (cut.Place(before, false)[0] + cut.Place(after, true)[0]) / 2)));
          }
        }
        CHECK(missed == 0 && off < 0.02 && turned < 1 && arm < 3);
        if (missed > 0 || off >= 0.02 || turned >= 1 || arm >= 3) {
          std::printf("  %s, from frame %d, there at %.3f s: %d missed, %.3f m, %.1f degrees, the arm %.1f\n", fought ? "one take" : "two takes", first,
                      after, missed, off, turned, arm);
        }
      }
    }
  }
}

// What the log says of a recording's leaps: of all of them how many, by name those of the leads.
void TheLogSaysWhoWasPutElsewhere() {
  std::vector<Look> lead = Walking(200), other = Walking(200), gone = Walking(80);
  PutOn(&lead, 40, 4);
  Turn(&lead, 39, 60);
  PutOn(&lead, 100, -7);
  PutOn(&other, 20, 3);
  Wait(&gone, 40, 5);
  PutOn(&gone, 40, 30);
  const std::vector<BodyTrack> tracks = {TrackOf(other), TrackOf(lead), TrackOf(gone)};
  CHECK(tracks[2].leaps.size() == 1);
  CHECK(LeapsSaid(tracks, {1}) == "movement: 3 times somebody was put elsewhere from one tick to the next, 1 with the pose a tick before the place; "
                                  "the leads: 1.08 s 4.1 m (pose first), 2.70 s 7.0 m");
  CHECK(LeapsSaid(tracks, {}) == "movement: 3 times somebody was put elsewhere from one tick to the next, 1 with the pose a tick before the place");
  CHECK(LeapsSaid({tracks[2]}, {0}).empty() && LeapsSaid({}, {}).empty() && LeapsSaid({TrackOf(Walking(50))}, {0}).empty());
  std::vector<Look> often = Walking(400);
  for (size_t i = 1; i <= 11; ++i) PutOn(&often, i * 30, 5);
  const std::string said = LeapsSaid({TrackOf(often), tracks[1]}, {0, 1});
  // In the order of time, whoever it was.
  CHECK(said.find("the leads: 0.81 s 5.0 m, 1.08 s 4.1 m (pose first), 1.62 s 5.0 m, ") != std::string::npos);
  CHECK(said.find("movement: 13 times") == 0 && said.size() > 11 && said.substr(said.size() - 11) == " and 5 more");
}

// And of a world that ran slower than the frames, but for the speed the director told it.
void TheLogSaysWhenTheWorldWasSlow() {
  constexpr double kFrame = 0.02;
  struct Run {
    double seconds;
    double speed;
    float told = 1;
  };
  const auto said = [&](const std::vector<Run>& runs) {
    SlowWorld slow;
    double now = 0;
    for (const Run& run : runs) {
      for (int i = 0; i < static_cast<int>(std::lround(run.seconds / kFrame)); ++i) {
        now += kFrame;
        slow.Tick(now, kFrame, kFrame * run.speed, run.told);
        slow.Tick(now, 0, 0, 1);   // another tick in the same frame says nothing
      }
    }
    std::string text = slow.End();
    CHECK(slow.End().empty());
    return text;
  };
  CHECK(said({{2, 1}, {1, 0.1}, {2, 1}}) == "record: the game ran its world slower 1 times, 1.00 s in all, slowest 0.10: 2.0 s for 1.00 s");
  CHECK(said({{2, 1}, {1, 0.1, 0.1f}, {2, 1}}).empty() && said({{2, 0, 0.0f}}).empty());
  CHECK(said({{3, 1}}).empty() && said({{1, 1}, {1, 0.6}, {1, 1}}).empty() && said({{1, 1}, {0.08, 0.1}, {1, 1}}).empty() && said({}).empty());
  // To the recording's end; and what goes down and up again is one.
  CHECK(said({{1, 1}, {0.1, 0.4}, {0.5, 0.05}, {0.1, 0.4}, {1, 1}, {0.3, 0.2}}) ==
        "record: the game ran its world slower 2 times, 1.00 s in all, slowest 0.05: 1.0 s for 0.70 s, 2.7 s for 0.30 s");
  std::vector<Run> often;
  for (int i = 0; i < 10; ++i) often.insert(often.end(), {{0.8, 1}, {0.2, 0.1}});
  const std::string many = said(often);
  CHECK(many.find("slower 10 times, 2.00 s in all, slowest 0.10: 0.8 s for 0.20 s, 1.8 s for 0.20 s, ") != std::string::npos);
  CHECK(many.find("7.8 s for 0.20 s and 2 more") != std::string::npos && many.find("8.8 s") == std::string::npos);
}

// The samples of one who is there for all of it: another one just before the cut, where they still were; nothing for one who
// is thrown, and nothing in the middle of a jump that goes on.
void WhoIsPutElsewhereDoesNotGoThere() {
  Cut cut;
  cut.metres = 1.1f;
  cut.up = 0;
  std::vector<BodySample> samples;
  for (int i = 0; i * kTick <= 10; ++i) {
    samples.push_back(Sample(cut, i * kTick));
    samples.back().jumping = i * kTick > 4.8 && i * kTick < 5.3;
  }
  const std::vector<BodySample> way = WalkedOver(samples);
  CHECK(way.size() == samples.size() + 1);
  for (size_t i = 1; i < way.size(); ++i) {
    const float far_off = std::hypot(way[i].place[0] - way[i - 1].place[0], way[i].place[2] - way[i - 1].place[2]);
    CHECK(way[i].seconds > way[i - 1].seconds && (far_off < 0.06f || way[i].seconds - way[i - 1].seconds < 0.0021));
  }
  CHECK(JumpsOfBody(way).size() == 1);
  // The one before the cut is told from the look it was made of, which may be left out as one more of the same.
  const auto there = std::adjacent_find(way.begin(), way.end(), [](const BodySample& a, const BodySample& b) { return a.place == b.place; });
  CHECK(there != way.end() && there[0].heading != there[1].heading && std::fabs(there[0].heading - there[1].heading) < 1e-6f);
  // A vehicle is never told so: it has a rule of its own.
  CHECK(WalkedOver(samples, true).size() == samples.size());
  std::vector<BodySample> thrown;
  float x = 0;
  for (int i = 0; i < 80; ++i) {
    x += i >= 40 && i < 46 ? 1.08f : 0.03f;
    BodySample one;
    one.seconds = i * kTick;
    one.place = {x, 2, 0};
    thrown.push_back(one);
  }
  CHECK(WalkedOver(thrown).size() == thrown.size());
}

}  // namespace

int main() {
  AStepAloneIsALeap();
  TheRecorderKnowsALeapAtOnce();
  NothingIsBetweenTwoPlaces();
  ThePoseComesWithThePlace();
  OnlyAPoseOfTheNewPlaceIsToldFirst();
  WhatIsMissingIsNotOfTheOddLook();
  AFileHasTheSameLeaps();
  WhoIsThrownGoesTheWay();
  APasserByIsThereAcrossACut();
  AnOldFilmHasThemThereToo();
  OneTakeGoesOnOverACut();
  WhoIsWalkedIsNotOnTheWay();
  NothingIsHalfTurned();
  CutInsideTheStepAllOfItStays();
  WhoIsPutElsewhereDoesNotGoThere();
  ATakeAboutTheLeapKeepsItsPlace();
  TheLogSaysWhoWasPutElsewhere();
  TheLogSaysWhenTheWorldWasSlow();
  return test::Finish("leaps_tests");
}
