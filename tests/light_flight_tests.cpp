// A light flown with the camera's controls (core/light_flight.h): seen from the camera, at the flight's speed, turning as a
// camera turns, in the terms it is held in, and the controls back with the camera whatever becomes of the editor.

#include "core/light_flight.h"

#include <cmath>

#include "check.h"

using namespace gta6d;

namespace {

bool Near(float a, float b) { return std::abs(a - b) < 1e-4f; }

void SeenFromTheCamera() {
  FlyPose camera;
  camera.position[0] = 50;
  camera.yaw = 1.5707963f;   // along -x
  FlyTuning tuning;
  tuning.speed = 6;
  FlyInput input;
  input.right = 1;
  LightMove move = LightMoveOf(input, {}, false, 0, 0.05f, camera, tuning);
  CHECK(Near(move.metres[0], 0) && Near(move.metres[2], -0.3f) && Near(move.metres[1], 0) && move.turn == 0);
  input = {};
  input.forward = 1;   // in
  input.speed_scale = 2;
  move = LightMoveOf(input, {}, false, 0, 0.05f, camera, tuning);
  CHECK(Near(move.metres[0], -0.6f) && Near(move.metres[2], 0));
  CHECK(Near(LightMoveOf({}, {}, false, 2, 0.02f, camera, tuning).metres[0], -0.5f));
  CHECK(Near(LightMoveOf({}, {}, false, -1, 0.02f, camera, tuning).metres[0], 0.25f));
  CHECK(!LightMoveOf({}, {}, false, 0, 0.05f, camera, tuning).any());
  // A long pause of the game is no long way.
  CHECK(Near(LightMoveOf(input, {}, false, 0, 30.0f, camera, tuning).metres[0], -1.2f));
}

void OnAController() {
  const FlyPose camera;   // along -z
  FlyTuning tuning;
  tuning.speed = 2;
  PadFlight pad;
  pad.forward = 1;   // the left stick up
  LightMove move = LightMoveOf({}, pad, false, 0, 0.1f, camera, tuning);
  CHECK(Near(move.metres[1], 0.2f) && Near(move.metres[2], 0));
  pad = {};
  pad.up = 1;        // the right trigger
  pad.turn = 1;
  move = LightMoveOf({}, pad, false, 0, 0.1f, camera, tuning);
  CHECK(Near(move.metres[2], -0.2f) && Near(move.metres[1], 0) && Near(move.turn, -0.1f));
  pad = {};
  pad.up = 1;
  CHECK(Near(LightMoveOf({}, pad, true, 0, 0.1f, camera, tuning).metres[1], 0.2f));
}

void TheLightIsMoved() {
  Item light;
  light.light_shape = LightShape::Soft;
  LightAim now;
  now.position[0] = 4;
  now.yaw = 0.5f;
  now.pitch = 1.5f;
  LightMove move;
  move.metres[1] = 1;
  move.turn = 0.25f;
  move.tilt = 1;
  move.roll = 1;
  FlyLight(&light, now, move, {});
  CHECK(light.position[0] == 4 && light.position[1] == 1 && Near(light.light_yaw, 0.75f * 57.2957795f) && light.light_pitch < 89.1f);
  CHECK(light.light_pitch > 88.9f && Near(light.light_roll, 57.29578f));
  // With a car it turns with, in the car's terms.
  SubjectAt car;
  car.known = true;
  car.place.heading = 0.75f;
  light.light_follow = 7;
  now.pitch = 0;
  FlyLight(&light, now, move, car);
  CHECK(Near(light.light_yaw, 0) && Near(light.light_offset[1], 1));
  // One that shines at someone is moved and keeps its own direction for later.
  light = Item{};
  light.light_shape = LightShape::Spot;
  light.light_target = 3;
  FlyLight(&light, now, move, {});
  CHECK(light.position[1] == 1 && light.light_yaw == 0 && light.light_pitch == -30 && light.light_roll == 0);
}

void TheCameraGetsThemBack() {
  LightHands hands;
  LightMove move;
  move.metres[0] = 1;
  CHECK(!hands.Step(0.02f) && !hands.Take().any() && hands.on());   // asked for: nothing moved yet
  CHECK(hands.Step(0.02f));
  hands.Move(move);
  hands.Move(move);
  CHECK(hands.Take().metres[0] == 2 && !hands.Take().any());
  // The editor goes on asking for as long as it likes.
  for (int i = 0; i < 500; ++i) {
    CHECK(hands.Step(0.02f));
    hands.Take();
  }
  // It is silent: half a second, and what was asked for meanwhile is forgotten.
  int steps = 0;
  while (hands.Step(0.02f) && steps < 1000) {
    hands.Move(move);
    ++steps;
  }
  CHECK(steps >= 20 && steps <= 26 && !hands.on() && !hands.Take().any());
  hands.Let();
  CHECK(!hands.Step(0.02f));
}

}  // namespace

int main() {
  SeenFromTheCamera();
  OnAController();
  TheLightIsMoved();
  TheCameraGetsThemBack();
  return test::Finish("light_flight_tests");
}
