#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/camera_moves.h"
#include "core/camera_track.h"
#include "core/cast.h"

using namespace gta6d;

namespace {

constexpr float kDegree = 0.0174532925f;
constexpr float kAspect = 16.0f / 9.0f;
constexpr int kFps = 30;

bool Near(float a, float b, float tolerance = 1e-3f) { return std::fabs(a - b) <= tolerance; }

// A camera at head height, looking a little down and to one side, tipped by 5 degrees.
CameraView Framed() {
  CameraView view;
  view.position[0] = 12.0f;
  view.position[1] = 1.9f;
  view.position[2] = -4.0f;
  view.yaw = 0.8f;
  view.pitch = -0.12f;
  view.roll = 5 * kDegree;
  view.fov = 40.0f;
  return view;
}

// A point `ahead` metres along the view and `right` to its side, for a subject off the middle of the picture.
void PointFrom(const CameraView& view, float ahead, float right, float out[3]) {
  out[0] = view.position[0] - std::sin(view.yaw) * ahead + std::cos(view.yaw) * right;
  out[1] = view.position[1] - 0.6f;
  out[2] = view.position[2] - std::cos(view.yaw) * ahead - std::sin(view.yaw) * right;
}

MoveAim Standing(const CameraView& view, float ahead, float right) {
  std::vector<float> at(3);
  PointFrom(view, ahead, right, at.data());
  return [at](double, float point[3]) {
    for (int i = 0; i < 3; ++i) point[i] = at[static_cast<size_t>(i)];
    return true;
  };
}

// The same, walking away along x at 1.4 metres a second.
MoveAim Walking(const CameraView& view, float ahead, float right) {
  const MoveAim standing = Standing(view, ahead, right);
  return [standing](double frame, float point[3]) {
    standing(frame, point);
    point[0] += 1.4f * static_cast<float>(frame) / kFps;
    return true;
  };
}

Item CameraOf(const MoveKeys& keys) {
  Item camera;
  camera.kind = ItemKind::Camera;
  camera.keys = keys.frames;
  camera.views = keys.views;
  return camera;
}

// What the camera of the move sees at a frame, as the film plays it.
CameraView Seen(const MoveKeys& keys, float frame) {
  FlyPose pose;
  float fov = 0;
  CHECK(PathOf(CameraOf(keys), kFps).Sample(frame / kFps, &pose, &fov));
  return ViewOf(pose, fov);
}

float Away(const CameraView& a, const CameraView& b) {
  return std::sqrt((a.position[0] - b.position[0]) * (a.position[0] - b.position[0]) +
                   (a.position[1] - b.position[1]) * (a.position[1] - b.position[1]) +
                   (a.position[2] - b.position[2]) * (a.position[2] - b.position[2]));
}

float FarFrom(const CameraView& view, const MoveAim& subject, double frame) {
  float p[3];
  subject(frame, p);
  return std::sqrt((p[0] - view.position[0]) * (p[0] - view.position[0]) + (p[1] - view.position[1]) * (p[1] - view.position[1]) +
                   (p[2] - view.position[2]) * (p[2] - view.position[2]));
}

MoveKeys Made(const CameraView& start, const ReadyMove& move, int first, int last, const MoveAim& subject) {
  MoveKeys keys;
  std::string error;
  const bool made = MakeReadyMove(start, move, first, last, kFps, subject, &keys, &error);
  CHECK(made);
  if (!made) std::printf("%s\n", error.c_str());
  return keys;
}

// Every move, each way, with and without a subject: the first key and the film's first picture are the framed view, to the
// last digit, and the move ends on its last frame.
void TestEveryMoveBeginsOnTheFramedView() {
  const CameraView start = Framed();
  for (int kind = 0; kind < kReadyMoveKinds; ++kind) {
    for (int ways = 0; ways < 2; ++ways) {
      for (const MoveAim& subject : {MoveAim{}, Standing(start, 6, 1.2f), Walking(start, 6, -0.8f)}) {
        ReadyMove move;
        move.kind = static_cast<ReadyMoveKind>(kind);
        move.other_way = ways == 1;
        move.amount = ReadyMoveAmounts(move.kind).usual;
        const MoveKeys keys = Made(start, move, 30, 120, subject);
        CHECK(keys.frames.size() >= 2 && keys.frames.size() == keys.views.size());
        CHECK(keys.frames.front() == 30 && keys.frames.back() == 120);
        CHECK(SameView(keys.views.front(), start));
        const CameraView first = Seen(keys, 30);
        CHECK(SameView(first, start));
        // Nothing jumps on the way in: a sixtieth of a second later it is still almost there.
        const CameraView next = Seen(keys, 30.5f);
        CHECK(Away(first, next) < 0.06f && std::fabs(std::remainder(next.yaw - first.yaw, 6.2831853f)) < 0.01f);
        CHECK(std::fabs(next.fov - first.fov) < 0.5f);
        for (size_t i = 1; i < keys.frames.size(); ++i) CHECK(keys.frames[i] > keys.frames[i - 1]);
      }
    }
  }
}

// A push goes towards the subject, who stays at his place in the picture and grows, and stops in front of him.
void TestAPushGoesToTheSubject() {
  const CameraView start = Framed();
  const MoveAim subject = Standing(start, 6, 1.2f);
  ReadyMove move;
  move.amount = 3;
  MoveKeys keys = Made(start, move, 0, 90, subject);
  CHECK(keys.frames.size() == 2 && keys.views.back().ease == KeyEase::Ease);
  CHECK(Near(FarFrom(start, subject, 0) - FarFrom(keys.views.back(), subject, 0), 3, 1e-3f));
  float p[3], u0 = 0, v0 = 0, u1 = 0, v1 = 0;
  subject(0, p);
  CHECK(PictureOf(start, kAspect, p, &u0, &v0) && PictureOf(keys.views.back(), kAspect, p, &u1, &v1));
  CHECK(Near(u0, u1) && Near(v0, v1));
  move.amount = 40;
  keys = Made(start, move, 0, 90, subject);
  CHECK(keys.amount < 6 && FarFrom(keys.views.back(), subject, 0) > 0.5f);
  move.other_way = true;
  move.amount = 4;
  keys = Made(start, move, 0, 90, subject);
  CHECK(Near(FarFrom(keys.views.back(), subject, 0) - FarFrom(start, subject, 0), 4, 1e-3f));
  // Without anyone it goes along the view.
  move.other_way = false;
  keys = Made(start, move, 0, 90, {});
  CHECK(Near(keys.views.back().position[1], start.position[1] + 4 * std::sin(start.pitch)));
}

// Around the subject at one distance, by the angle asked for, his place in the picture kept at every frame.
void TestAnOrbitKeepsTheSubjectInItsPlace() {
  const CameraView start = Framed();
  for (const bool walks : {false, true}) {
    const MoveAim subject = walks ? Walking(start, 5, 1.0f) : Standing(start, 5, 1.0f);
    for (const bool right : {false, true}) {
      for (const float angle : {30.0f, 90.0f, 360.0f}) {
        ReadyMove move;
        move.kind = ReadyMoveKind::Orbit;
        move.other_way = right;
        move.amount = angle;
        const MoveKeys keys = Made(start, move, 0, 120, subject);
        float p[3], u0 = 0, v0 = 0;
        subject(0, p);
        CHECK(PictureOf(start, kAspect, p, &u0, &v0));
        float worst = 0, off = 0;
        for (int frame = 0; frame <= 120; ++frame) {
          const CameraView seen = Seen(keys, static_cast<float>(frame));
          float u = 0, v = 0;
          subject(frame, p);
          CHECK(PictureOf(seen, kAspect, p, &u, &v));
          worst = std::max(worst, std::hypot(u - u0, v - v0));
          off = std::max(off, std::fabs(FarFrom(seen, subject, frame) - FarFrom(start, subject, 0)));
        }
        CHECK(worst < 0.004f);
        CHECK(off < 0.02f);
        const float turned = std::remainder(keys.views.back().yaw - start.yaw, 6.2831853f);
        CHECK(Near(turned, std::remainder((right ? 1 : -1) * angle * kDegree, 6.2831853f), 1e-3f));
        CHECK(Near(keys.views.back().roll, start.roll) && Near(keys.views.back().pitch, start.pitch));
      }
    }
  }
  // The camera goes to its own left when it is asked to.
  ReadyMove move;
  move.kind = ReadyMoveKind::Orbit;
  move.amount = 10;
  const MoveKeys keys = Made(start, move, 0, 60, Standing(start, 5, 0));
  const float to_the_right = (keys.views.back().position[0] - start.position[0]) * std::cos(start.yaw) -
                             (keys.views.back().position[2] - start.position[2]) * std::sin(start.yaw);
  CHECK(to_the_right < -0.5f);
}

// Slides and cranes: the subject held in place by the camera's aim, or the aim held.
void TestASlideAndACraneHoldTheFraming() {
  const CameraView start = Framed();
  const MoveAim subject = Standing(start, 7, -1.5f);
  float p[3], u0 = 0, v0 = 0;
  subject(0, p);
  CHECK(PictureOf(start, kAspect, p, &u0, &v0));
  for (const ReadyMoveKind kind : {ReadyMoveKind::Slide, ReadyMoveKind::Crane}) {
    for (const bool other : {false, true}) {
      ReadyMove move;
      move.kind = kind;
      move.other_way = other;
      move.amount = 3;
      MoveKeys keys = Made(start, move, 0, 90, subject);
      for (int frame = 0; frame <= 90; frame += 3) {
        float u = 0, v = 0;
        CHECK(PictureOf(Seen(keys, static_cast<float>(frame)), kAspect, p, &u, &v));
        CHECK(std::hypot(u - u0, v - v0) < 0.004f);
      }
      CHECK(Near(Away(start, keys.views.back()), 3));
      move.framed = false;
      keys = Made(start, move, 0, 90, subject);
      CHECK(keys.frames.size() == 2 && Near(keys.views.back().yaw, start.yaw) && Near(keys.views.back().pitch, start.pitch));
      CHECK(Near(Away(start, keys.views.back()), 3));
    }
  }
  ReadyMove up;
  up.kind = ReadyMoveKind::Crane;
  up.amount = 3;
  CHECK(Near(Made(start, up, 0, 90, subject).views.back().position[1], start.position[1] + 3));
}

// The same when the camera goes by close to him, and when it is a car that goes by the camera.
void TestTheFramingHoldsWhereTheCameraTurnsFast() {
  const CameraView start = Framed();
  const MoveAim car = [start](double frame, float point[3]) {   // 15 metres a second, along the picture
    PointFrom(start, 8, static_cast<float>(frame) / kFps * 15 - 4, point);
    return true;
  };
  for (const bool passes : {false, true}) {
    const MoveAim subject = passes ? car : Standing(start, 3, 0);
    float p[3], u0 = 0, v0 = 0;
    subject(0, p);
    CHECK(PictureOf(start, kAspect, p, &u0, &v0));
    for (const ReadyMoveKind kind : {ReadyMoveKind::Slide, ReadyMoveKind::Crane}) {
      ReadyMove move;
      move.kind = kind;
      move.along = false;
      move.amount = passes ? 2.0f : 25.0f;
      const MoveKeys keys = Made(start, move, 0, 90, subject);
      float worst = 0;
      for (int frame = 0; frame <= 90; ++frame) {
        float u = 0, v = 0;
        subject(frame, p);
        CHECK(PictureOf(Seen(keys, static_cast<float>(frame)), kAspect, p, &u, &v));
        worst = std::max(worst, std::hypot((u - u0) * kAspect, v - v0));
      }
      CHECK(worst < 0.006f);
    }
  }
  // A usual one has no more keys for it.
  ReadyMove move;
  move.kind = ReadyMoveKind::Slide;
  move.amount = 2;
  CHECK(Made(start, move, 0, 90, Standing(start, 6, 0)).frames.size() == 11);
}

// What stands as far as the subject keeps its size and its place while the lens and the distance change.
void TestADollyZoomKeepsTheSubjectsSize() {
  const CameraView start = Framed();
  const MoveAim subject = Standing(start, 8, 1.4f);
  float feet[3], head[3];
  subject(0, feet);
  // A metre up as the camera has it, so that both are equally far along the lens.
  subject(0, head);
  head[0] += std::sin(start.yaw) * std::sin(start.pitch);
  head[1] += std::cos(start.pitch);
  head[2] += std::cos(start.yaw) * std::sin(start.pitch);
  const auto height = [&](const CameraView& view) {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    CHECK(PictureOf(view, kAspect, feet, &u0, &v0) && PictureOf(view, kAspect, head, &u1, &v1));
    return std::hypot((u1 - u0) * kAspect, v1 - v0);
  };
  for (const bool out : {false, true}) {
    ReadyMove move;
    move.kind = ReadyMoveKind::DollyZoom;
    move.other_way = out;
    move.amount = 4;
    const MoveKeys keys = Made(start, move, 0, 90, subject);
    CHECK(keys.views.back().fov > start.fov == !out);
    float off = 0;
    for (int frame = 0; frame <= 90; frame += 3) {
      off = std::max(off, std::fabs(height(Seen(keys, static_cast<float>(frame))) / height(start) - 1));
    }
    CHECK(off < 0.002f);
  }
  // As far as the lens goes, and no nearer than in front of him.
  ReadyMove far;
  far.kind = ReadyMoveKind::DollyZoom;
  far.amount = 50;
  MoveKeys keys = Made(start, far, 0, 90, subject);
  CHECK(keys.views.back().fov <= 120.01f && keys.amount < 8);
  far.other_way = true;
  far.amount = 50;
  CHECK(Made(start, far, 0, 90, subject).views.back().fov >= 4.99f);
}

// A subject that walks takes the camera along, unless it is told to stay.
void TestTheCameraGoesAlong() {
  const CameraView start = Framed();
  const MoveAim subject = Walking(start, 6, 0);
  CHECK(MovesBetween(subject, 0, 60) && !MovesBetween(Standing(start, 6, 0), 0, 60) && !MovesBetween({}, 0, 60));
  ReadyMove move;
  move.amount = 1;
  MoveKeys keys = Made(start, move, 0, 60, subject);
  CHECK(Near(FarFrom(start, subject, 0) - FarFrom(keys.views.back(), subject, 60), 1, 0.01f));
  move.along = false;
  keys = Made(start, move, 0, 60, subject);
  CHECK(keys.frames.size() == 2 && Near(Away(start, keys.views.back()), 1));
  // A roll is about nobody.
  move = {};
  move.kind = ReadyMoveKind::Roll;
  move.amount = 20;
  keys = Made(start, move, 0, 60, subject);
  CHECK(Away(start, keys.views.back()) == 0 && Near(keys.views.back().roll, start.roll - 20 * kDegree));
  move.amount = 360;
  move.other_way = true;
  keys = Made(start, move, 0, 60, subject);
  float rolled = 0, before = start.roll;
  for (int frame = 1; frame <= 60; ++frame) {
    const float now = Seen(keys, static_cast<float>(frame)).roll;
    rolled += std::remainder(now - before, 6.2831853f);
    before = now;
  }
  CHECK(Near(rolled, 6.2831853f, 0.01f));
}

// The ease: at rest at the ends that ease, at speed at those that do not.
void TestTheEaseIsTheOneAskedFor() {
  const CameraView start = Framed();
  const MoveAim subject = Standing(start, 6, 0);
  for (const ReadyMoveKind kind : {ReadyMoveKind::Push, ReadyMoveKind::Orbit, ReadyMoveKind::DollyZoom}) {
    for (const ReadyMoveEase ease : {ReadyMoveEase::Both, ReadyMoveEase::Start, ReadyMoveEase::End, ReadyMoveEase::None}) {
      ReadyMove move;
      move.kind = kind;
      move.amount = ReadyMoveAmounts(kind).usual;
      move.ease = ease;
      const MoveKeys keys = Made(start, move, 0, 120, subject);
      const float whole = Away(start, keys.views.back());
      const float early = Away(start, Seen(keys, 2.0f)) / whole;
      const float late = Away(keys.views.back(), Seen(keys, 118.0f)) / whole;
      const bool starts = ease == ReadyMoveEase::Both || ease == ReadyMoveEase::Start;
      const bool ends = ease == ReadyMoveEase::Both || ease == ReadyMoveEase::End;
      CHECK(starts ? early < 0.004f : early > 0.012f);
      CHECK(ends ? late < 0.004f : late > 0.012f);
    }
  }
}

void TestWhatCannotBeMadeSaysWhy() {
  const CameraView start = Framed();
  MoveKeys keys;
  std::string error;
  CHECK(!MakeReadyMove(start, {}, 10, 10, kFps, {}, &keys, &error) && !error.empty() && keys.frames.empty());
  error.clear();
  const MoveAim in_the_lens = [&](double, float point[3]) {
    for (int i = 0; i < 3; ++i) point[i] = start.position[i] + 0.1f;
    return true;
  };
  CHECK(!MakeReadyMove(start, {}, 0, 30, kFps, in_the_lens, &keys, &error) && !error.empty());
  // A short move has as many keys as it has frames for.
  ReadyMove orbit;
  orbit.kind = ReadyMoveKind::Orbit;
  orbit.amount = 180;
  CHECK(MakeReadyMove(start, orbit, 0, 4, kFps, Standing(start, 5, 0), &keys, &error) && keys.frames.size() == 5);
}

// In a camera that has keys: those the move covers are replaced, the others stay.
void TestAMoveGoesIntoACamera() {
  MoveKeys keys;
  std::string error;
  CHECK(MakeReadyMove(Framed(), {}, 20, 50, kFps, {}, &keys, &error));
  Item camera;
  camera.kind = ItemKind::Camera;
  camera.keys = {0, 20, 35, 50, 80};
  camera.views.resize(5);
  camera.views[0].fov = 11;
  camera.views[4].fov = 22;
  PutMoveKeys(keys, &camera);
  CHECK((camera.keys == std::vector<int>{0, 20, 50, 80}));
  CHECK(camera.views.size() == 4 && camera.views[0].fov == 11 && camera.views[3].fov == 22);
  CHECK(SameView(camera.views[1], Framed()));
  Item empty;
  empty.kind = ItemKind::Camera;
  PutMoveKeys(keys, &empty);
  CHECK(empty.keys == keys.frames);
}

void TestTheSubjectInViewIsTheOneInTheMiddle() {
  const CameraView view = Framed();
  Shot shot;
  const auto add = [&](int id, ItemKind kind, float ahead, float right) {
    Item item;
    item.id = id;
    item.kind = kind;
    item.marked = item.faced = true;
    PointFrom(view, ahead, right, item.position);
    item.position[1] = view.position[1] - 1.6f;
    shot.items.push_back(item);
  };
  PlanSource source;
  source.fps = kFps;
  CHECK(SubjectInView(shot, view, kAspect, 0, source) == 0);
  add(1, ItemKind::Actor, 9, 3.0f);
  add(2, ItemKind::Vehicle, 9, 0.4f);
  add(3, ItemKind::Actor, -5, 0);      // behind the camera
  add(4, ItemKind::Actor, 400, 0);     // a dot
  add(5, ItemKind::Light, 6, 0);
  CHECK(SubjectInView(shot, view, kAspect, 0, source) == 2);
  shot.items[1].hidden = true;
  CHECK(SubjectInView(shot, view, kAspect, 0, source) == 1);
  float point[3];
  const MoveAim aim = AimOf(shot, 1, source);
  CHECK(aim && aim(0, point) && Near(point[1], shot.items[0].position[1] + kChestHeight));
  CHECK(!AimOf(shot, 5, source) && !AimOf(shot, 77, source));
}

}  // namespace

int main() {
  TestEveryMoveBeginsOnTheFramedView();
  TestAPushGoesToTheSubject();
  TestAnOrbitKeepsTheSubjectInItsPlace();
  TestASlideAndACraneHoldTheFraming();
  TestTheFramingHoldsWhereTheCameraTurnsFast();
  TestADollyZoomKeepsTheSubjectsSize();
  TestTheCameraGoesAlong();
  TestTheEaseIsTheOneAskedFor();
  TestWhatCannotBeMadeSaysWhy();
  TestAMoveGoesIntoACamera();
  TestTheSubjectInViewIsTheOneInTheMiddle();
  return test::Finish("camera_moves_tests");
}
