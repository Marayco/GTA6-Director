#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <string>

#include "check.h"
#include "core/fly_camera.h"
#include "core/gamepad.h"
#include "core/dualsense.h"

using namespace gta6d;

namespace {

bool Near(float a, float b, float tolerance = 1e-4f) { return std::fabs(a - b) <= tolerance; }

void TestDualSense() {
  PadState pad;
  uint8_t usb[64]{1, 128, 128, 128, 128, 0, 0, 0, 8};
  CHECK(DecodeDualSense(usb, sizeof(usb), &pad));
  CHECK(pad.buttons == 0 && FlightOf(pad, {}).idle());
  uint8_t bt[78]{1, 0, 255, 255, 0, 0x21, 0x41, 0, 255, 127};
  for (size_t size : {10u, 78u}) {
    CHECK(DecodeDualSense(bt, size, &pad));
    CHECK(pad.left_x == -1 && pad.left_y == -1 && pad.right_x == 1 && pad.right_y == 1);
    CHECK(pad.buttons == (kPadUp | kPadRight | kPadA | kPadLeftBumper | kPadLeftStick));
    CHECK(pad.left_trigger == 1 && Near(pad.right_trigger, 127.0f / 255));
  }
  uint8_t full[78]{0x31, 0, 128, 128, 128, 128, 0, 255, 0, 0xd8, 0x82};
  CHECK(DecodeDualSense(full, sizeof(full), &pad));
  CHECK(pad.buttons == (kPadB | kPadX | kPadY | kPadRightBumper | kPadRightStick));
  CHECK(pad.left_trigger == 0 && pad.right_trigger == 1);
  CHECK(!DecodeDualSense(full, 64, &pad));
  CHECK(!DecodeDualSense(nullptr, 0, &pad));
  CHECK(!DecodeDualSense(usb, 9, &pad));
  usb[8] = 15;
  CHECK(!DecodeDualSense(usb, sizeof(usb), &pad));
  usb[8] = 0x18;
  CHECK(DecodeDualSense(usb, sizeof(usb), &pad));
  PadPresses presses;
  CHECK(presses.Step(pad.buttons, 1) == std::vector<PadPress>{PadPress::PlayPause});
  CHECK(presses.Step(pad.buttons, 2).empty());
  for (auto layout : {PadLayout::Standard, PadLayout::Drone}) {
    const auto& sony = PadRows(layout, true);
    CHECK(std::string(sony[8].control) == "Cross");
    CHECK(std::string(sony[9].control) == "Square");
    CHECK(std::string(PadRows(layout)[8].control) == "A");
  }
}

void TestAStickAtRestAsksForNothing() {
  const PadSettings usual;
  float x = 1, y = 1;
  ShapeStick(0, 0, usual, &x, &y);
  CHECK(x == 0 && y == 0);
  // A worn stick rests a little off its middle.
  ShapeStick(0.16f, -0.15f, usual, &x, &y);
  CHECK(x == 0 && y == 0);
  PadState pad;
  pad.left_x = 0.2f;
  pad.right_y = -0.2f;
  pad.left_trigger = 0.05f;
  CHECK(FlightOf(pad, usual).idle());
}

void TestTheDeadZoneEndsWithoutAStep() {
  const PadSettings usual;
  float x = 0, y = 0;
  ShapeStick(usual.dead_zone + 0.01f, 0, usual, &x, &y);
  CHECK(x > 0 && x < 0.01f);
  ShapeStick(1, 0, usual, &x, &y);
  CHECK(Near(x, 1) && y == 0);
  // The corner of a square stick asks for no more than its edge.
  ShapeStick(1, 1, usual, &x, &y);
  CHECK(Near(std::sqrt(x * x + y * y), 1));
}

void TestTheDirectionOfAStickIsKept() {
  PadSettings settings;
  settings.response = 2.5f;
  float x = 0, y = 0;
  ShapeStick(0.6f, -0.3f, settings, &x, &y);
  CHECK(x > 0 && y < 0);
  CHECK(Near(y / x, -0.5f));
}

void TestTheResponseBendsTheMiddleAndNotTheEnd() {
  PadSettings even, fine;
  even.response = 1;
  fine.response = 2.5f;
  float even_x = 0, fine_x = 0, y = 0;
  ShapeStick(0.5f, 0, even, &even_x, &y);
  ShapeStick(0.5f, 0, fine, &fine_x, &y);
  CHECK(Near(even_x, (0.5f - even.dead_zone) / (1 - even.dead_zone)));
  CHECK(fine_x < even_x * 0.7f && fine_x > 0);
  ShapeStick(0, 1, fine, &fine_x, &y);
  CHECK(Near(y, 1));
}

void TestTheStandardLayout() {
  PadSettings settings;
  PadState pad;
  pad.left_y = 1;
  PadFlight flight = FlightOf(pad, settings);
  CHECK(Near(flight.forward, 1) && flight.right == 0 && flight.ahead == 0);
  pad = {};
  pad.left_x = -1;
  CHECK(Near(FlightOf(pad, settings).right, -1));
  pad = {};
  pad.right_x = 1;
  pad.right_y = 0;
  CHECK(Near(FlightOf(pad, settings).turn, settings.look_speed * 0.0174533f));
  pad = {};
  pad.right_y = 1;
  CHECK(FlightOf(pad, settings).look_up > 0);
  settings.invert_look = true;
  CHECK(FlightOf(pad, settings).look_up < 0);
  settings.invert_look = false;
  pad = {};
  pad.right_trigger = 1;
  CHECK(Near(FlightOf(pad, settings).up, 1));
  pad.left_trigger = 1;
  CHECK(Near(FlightOf(pad, settings).up, 0));
  pad.right_trigger = 0;
  CHECK(Near(FlightOf(pad, settings).up, -1));
}

void TestTheDroneLayout() {
  PadSettings settings;
  settings.layout = PadLayout::Drone;
  PadState pad;
  pad.left_y = 1;
  PadFlight flight = FlightOf(pad, settings);
  CHECK(Near(flight.up, 1) && flight.forward == 0 && flight.ahead == 0);
  pad = {};
  pad.left_x = 1;
  CHECK(FlightOf(pad, settings).turn > 0);
  pad = {};
  pad.right_y = 1;
  flight = FlightOf(pad, settings);
  CHECK(Near(flight.ahead, 1) && flight.look_up == 0);
  pad = {};
  pad.right_trigger = 1;
  CHECK(FlightOf(pad, settings).look_up > 0);
  settings.invert_look = true;
  CHECK(FlightOf(pad, settings).look_up < 0);
}

void TestTheHeldButtons() {
  PadSettings settings;
  PadState pad;
  pad.buttons = kPadLeftBumper;
  CHECK(FlightOf(pad, settings).roll == -1);
  pad.buttons = kPadRightBumper;
  CHECK(FlightOf(pad, settings).roll == 1);
  pad.buttons = kPadLeftBumper | kPadRightBumper;
  CHECK(FlightOf(pad, settings).roll == 0);
  pad.buttons = kPadRight;
  CHECK(FlightOf(pad, settings).zoom == 1);
  pad.buttons = kPadLeftStick;
  CHECK(FlightOf(pad, settings).fast);
}

void TestAButtonIsPressedOnce() {
  PadPresses presses;
  CHECK((presses.Step(kPadA, 1.0) == std::vector<PadPress>{PadPress::KeyHere}));
  CHECK(presses.Step(kPadA, 1.01).empty());
  CHECK(presses.Step(kPadA, 9.0).empty());
  CHECK(presses.Step(0, 9.1).empty());
  CHECK((presses.Step(kPadB | kPadX, 9.2) == std::vector<PadPress>{PadPress::PlayPause, PadPress::Undo}));
  CHECK((presses.Step(kPadRightStick | kPadB, 9.3) == std::vector<PadPress>{PadPress::Level}));
  CHECK((presses.Step(kPadY, 9.4) == std::vector<PadPress>{PadPress::LightOrCamera}));
}

void TestTheSpeedGoesOnWhileItsButtonIsHeld() {
  PadPresses presses;
  int steps = 0;
  for (int i = 0; i <= 200; ++i) {   // two seconds, looked at every 10 ms
    for (const PadPress press : presses.Step(kPadUp, 5.0 + i * 0.01)) steps += press == PadPress::Faster ? 1 : 100;
  }
  CHECK(steps >= 12 && steps <= 15);
  CHECK(presses.Step(0, 7.1).empty());
  CHECK((presses.Step(kPadDown, 7.2) == std::vector<PadPress>{PadPress::Slower}));
  CHECK(presses.Step(kPadDown, 7.3).empty());
  // Both ways at once is neither.
  CHECK(presses.Step(kPadDown | kPadUp, 7.4).empty());
}

void TestAButtonHeldFromBeforeIsNoPress() {
  PadPresses presses;
  presses.Hold(kPadA | kPadUp);
  CHECK(presses.Step(kPadA | kPadUp, 3.0).empty());
  CHECK(presses.Step(kPadA | kPadUp, 30.0).empty());
  CHECK(presses.Step(0, 31.0).empty());
  CHECK((presses.Step(kPadA, 32.0) == std::vector<PadPress>{PadPress::KeyHere}));
}

void TestSettingsAreBroughtIntoTheirRanges() {
  PadSettings wild;
  wild.dead_zone = 7;
  wild.response = -3;
  wild.look_speed = std::numeric_limits<float>::infinity();
  const PadSettings clean = CleanPad(wild);
  CHECK(clean.dead_zone == kPadDeadZoneMost && clean.response == 1 && clean.look_speed == PadSettings{}.look_speed);
  CHECK(CleanPad(PadSettings{}) == PadSettings{});
  PadState pad;
  pad.left_x = std::numeric_limits<float>::quiet_NaN();
  pad.left_trigger = std::numeric_limits<float>::quiet_NaN();
  CHECK(FlightOf(pad, wild).idle());
}

// Every control either layout uses is told, once.
void TestTheRowsTellTheLayouts() {
  for (const PadLayout layout : {PadLayout::Standard, PadLayout::Drone}) {
    std::set<std::string> controls;
    for (const PadRow& row : PadRows(layout)) {
      CHECK(controls.insert(row.control).second);
      CHECK(row.does[0] != 0);
    }
    CHECK(controls.size() == 12);
  }
}

// The names' hashes as the game's own table of controls has them.
void TestTheControlsAreTheGamesOwn() {
  const auto has = [](int type, uint32_t action) {
    const auto& all = PadControls();
    return std::any_of(all.begin(), all.end(), [&](const PadControl& c) { return c.type == type && c.action == action; });
  };
  CHECK(has(0, 0xD9D0E1C0u));   // jump
  CHECK(has(0, 0x8FFC75D6u));   // sprint
  CHECK(has(0, 0x4D8FB4C1u));   // move, left and right
  CHECK(has(0, 0xFDA83190u));   // move, ahead and back
  CHECK(has(0, 0x4CF871D0u));   // the phone
  CHECK(has(0, 0x07CE1E61u));   // attack
  CHECK(has(1, 0xA987235Fu));   // look
  CHECK(has(2, 0xD82E0BD2u));   // pause
}

// Along the ground whatever the camera looks at, and no faster with a stick into a corner.
void TestFlyingLevel() {
  FlyPose pose;
  pose.pitch = -1.2f;
  FlyInput input;
  input.ahead = 1;
  FlyTuning tuning;
  FlyPose next = StepFly(pose, input, 1.0f, tuning);
  CHECK(Near(next.position[1], 0) && Near(next.position[2], -tuning.speed, 1e-3f));
  input.right = 1;
  next = StepFly(pose, input, 1.0f, tuning);
  CHECK(Near(std::hypot(next.position[0], next.position[2]), tuning.speed, 1e-3f));
}

}  // namespace

int main() {
  TestDualSense();
  TestAStickAtRestAsksForNothing();
  TestTheDeadZoneEndsWithoutAStep();
  TestTheDirectionOfAStickIsKept();
  TestTheResponseBendsTheMiddleAndNotTheEnd();
  TestTheStandardLayout();
  TestTheDroneLayout();
  TestTheHeldButtons();
  TestAButtonIsPressedOnce();
  TestTheSpeedGoesOnWhileItsButtonIsHeld();
  TestAButtonHeldFromBeforeIsNoPress();
  TestSettingsAreBroughtIntoTheirRanges();
  TestTheRowsTellTheLayouts();
  TestTheControlsAreTheGamesOwn();
  TestFlyingLevel();
  return test::Finish("gamepad_tests");
}
