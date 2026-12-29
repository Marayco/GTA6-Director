// A camera turned to somebody's face or mounted on it (core/bone_camera.h), with a flight that takes a view with its next step.

#include <cmath>

#include "check.h"
#include "core/bone_camera.h"
#include "core/fly_camera.h"

using namespace gta6d;

namespace {

bool Near(float a, float b, float within = 1e-4f) { return std::fabs(a - b) <= within; }

// The flight as the director's tick has it (plugin/fly.h): what is put there waits for the step after the tick.
struct Flight {
  FlyPose pose;
  FlyAsked waits;
  unsigned long long asked = 0;
  void Place(const FlyPose& view) {
    waits.place = true;
    waits.place_pose = view;
    waits.place_order = ++asked;
  }
  FlyPose Coming() const { return TakeAsked(pose, waits).pose; }
  void Step() {
    pose = Coming();
    waits = FlyAsked();
  }
};

void KeepOnTheBone(Flight& flight, CameraRig rig, const float point[3]) {
  FlyPose view = flight.Coming();
  float angles[3] = {view.yaw, view.pitch, view.roll};
  if (!AtTheBone(rig, point, view.position, angles)) return;
  view.yaw = angles[0];
  view.pitch = angles[1];
  flight.Place(view);
}

// Along 10 m in 30 ticks, turned as it was keyed.
FlyPose OnThePath(int tick) {
  FlyPose pose;
  pose.position[0] = static_cast<float>(tick) / 3.0f;
  pose.position[1] = 1.5f;
  pose.yaw = 0.3f + 0.01f * static_cast<float>(tick);
  pose.roll = 0.002f * static_cast<float>(tick);
  return pose;
}

// The angle between where a view looks and a point.
float Off(const FlyPose& view, const float point[3]) {
  const float to[3] = {point[0] - view.position[0], point[1] - view.position[1], point[2] - view.position[2]};
  const float look[3] = {-std::sin(view.yaw) * std::cos(view.pitch), std::sin(view.pitch), -std::cos(view.yaw) * std::cos(view.pitch)};
  const float along = (to[0] * look[0] + to[1] * look[1] + to[2] * look[2]) / std::hypot(to[0], to[1], to[2]);
  return std::acos(std::fmin(1.0f, along));
}

void ACameraThatAimsFliesItsPath() {
  Flight flight;
  flight.pose = OnThePath(0);
  float face[3] = {5, 1.7f, -4};
  for (int tick = 0; tick <= 30; ++tick) {
    face[0] = 5 + 0.02f * static_cast<float>(tick);   // who walks
    flight.Place(OnThePath(tick));
    KeepOnTheBone(flight, CameraRig::Watch, face);
    flight.Step();
    const FlyPose path = OnThePath(tick);
    CHECK(Near(flight.pose.position[0], path.position[0]) && Near(flight.pose.position[1], path.position[1]));
    CHECK(Near(flight.pose.roll, path.roll));
    CHECK(Off(flight.pose, face) < 1e-3f);
  }
  // Paused: nothing is put, and it stays while the face it looks at still moves.
  for (int tick = 0; tick < 10; ++tick) {
    face[1] += 0.01f;
    KeepOnTheBone(flight, CameraRig::Watch, face);
    flight.Step();
    CHECK(Near(flight.pose.position[0], 10) && Off(flight.pose, face) < 1e-3f);
  }
  // Where the person flies it then, it stays, and it turns to the face again.
  flight.pose.position[2] = 3;
  for (int tick = 0; tick < 5; ++tick) {
    KeepOnTheBone(flight, CameraRig::Watch, face);
    flight.Step();
  }
  CHECK(Near(flight.pose.position[2], 3) && Near(flight.pose.position[0], 10) && Off(flight.pose, face) < 1e-3f);
  // A move by command is taken too: it was undone by the place asked for after it.
  flight.waits.move = true;
  flight.waits.move_pose.position[0] = -7;
  flight.waits.move_order = ++flight.asked;
  KeepOnTheBone(flight, CameraRig::Watch, face);
  flight.Step();
  CHECK(Near(flight.pose.position[0], -7) && Off(flight.pose, face) < 1e-3f);
}

void ACameraOnAHeadTurnsWithItsPath() {
  Flight flight;
  float eyes[3] = {2, 1.6f, 1};
  for (int tick = 0; tick <= 30; ++tick) {
    eyes[2] = 1 - 0.05f * static_cast<float>(tick);
    flight.Place(OnThePath(tick));   // its place is where the plan has the eyes, its look the turn of the person
    KeepOnTheBone(flight, CameraRig::Eyes, eyes);
    flight.Step();
    CHECK(Near(flight.pose.yaw, OnThePath(tick).yaw));
    CHECK(Near(std::hypot(flight.pose.position[0] - eyes[0], flight.pose.position[1] - eyes[1], flight.pose.position[2] - eyes[2]), kEyeAhead));
  }
  const FlyPose there = flight.pose;
  for (int tick = 0; tick < 10; ++tick) {
    KeepOnTheBone(flight, CameraRig::Eyes, eyes);
    flight.Step();
  }
  CHECK(Near(flight.pose.yaw, there.yaw) && Near(flight.pose.position[0], there.position[0]) && Near(flight.pose.position[2], there.position[2]));
}

void AViewInsideThePointKeepsItsOwnTurn() {
  float position[3] = {1, 2, 3}, angles[3] = {0.5f, 0.1f, 0};
  const float point[3] = {1, 2.02f, 3};
  CHECK(!AtTheBone(CameraRig::Watch, point, position, angles));
  CHECK(angles[0] == 0.5f && angles[1] == 0.1f && position[1] == 2);
}

}  // namespace

int main() {
  ACameraThatAimsFliesItsPath();
  ACameraOnAHeadTurnsWithItsPath();
  AViewInsideThePointKeepsItsOwnTurn();
  return test::Finish("bone_camera_tests");
}
