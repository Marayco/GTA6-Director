// The script of the editor's hands (core/hands.h): what a person not at the machine has the
// pointer and the keys do.

#include "core/hands.h"

#include "check.h"

using namespace gta6d;

namespace {

using Kind = HandStep::Kind;

std::vector<HandStep> Steps(const std::string& script) {
  std::vector<HandStep> steps;
  std::string error;
  CHECK(ParseHands(script, &steps, &error));
  CHECK(error.empty());
  return steps;
}

bool Refused(const std::string& script) {
  std::vector<HandStep> steps = {HandStep{}};
  std::string error;
  const bool read = ParseHands(script, &steps, &error);
  return !read && steps.empty() && !error.empty();
}

// A pointer goes somewhere and a button goes down and up, each in a frame of its own.
void TestAPointerAndItsButtons() {
  const std::vector<HandStep> steps = Steps("move 600,258.5; down; up; at 10, 20 ; down right; up middle");
  CHECK(steps.size() == 6);
  CHECK(steps[0].kind == Kind::Move && steps[0].x == 600.0f && steps[0].y == 258.5f);
  CHECK(steps[1].kind == Kind::Down && steps[1].n == 0);
  CHECK(steps[2].kind == Kind::Up && steps[2].n == 0);
  CHECK(steps[3].kind == Kind::MoveClient && steps[3].x == 10.0f && steps[3].y == 20.0f);
  CHECK(steps[4].kind == Kind::Down && steps[4].n == 1);
  CHECK(steps[5].kind == Kind::Up && steps[5].n == 2);
  // A blank between the two numbers is as good as a comma (2026-12-15: "at 530 139" was refused).
  const std::vector<HandStep> blank = Steps("move 530 139; at  7\t8.5");
  CHECK(blank.size() == 2);
  CHECK(blank[0].kind == Kind::Move && blank[0].x == 530.0f && blank[0].y == 139.0f);
  CHECK(blank[1].kind == Kind::MoveClient && blank[1].x == 7.0f && blank[1].y == 8.5f);
}

// A click holds the button for two frames: a press and a release in the same frame is no click.
void TestAClickIsHeldAMoment() {
  const std::vector<HandStep> steps = Steps("click; click right");
  CHECK(steps.size() == 6);
  CHECK(steps[0].kind == Kind::Down && steps[1].kind == Kind::Wait && steps[1].n == 2 && steps[2].kind == Kind::Up);
  CHECK(steps[3].kind == Kind::Down && steps[3].n == 1 && steps[5].kind == Kind::Up && steps[5].n == 1);
}

void TestWaitingAndTheWheel() {
  const std::vector<HandStep> steps = Steps("wait; wait 30; wheel -12; wheel 3");
  CHECK(steps.size() == 4);
  CHECK(steps[0].kind == Kind::Wait && steps[0].n == 1);
  CHECK(steps[1].kind == Kind::Wait && steps[1].n == 30);
  CHECK(steps[2].kind == Kind::Wheel && steps[2].n == -12);
  CHECK(steps[3].kind == Kind::Wheel && steps[3].n == 3);
}

// A key with its modifiers: they go down before it and come up after it, in the opposite order.
void TestAKeyAndItsModifiers() {
  const std::vector<HandStep> one = Steps("key Enter");
  CHECK(one.size() == 2 && one[0].kind == Kind::KeyDown && one[0].n == 0x0D && one[1].kind == Kind::KeyUp && one[1].n == 0x0D);
  const std::vector<HandStep> chord = Steps("key Ctrl+Shift+k");
  CHECK(chord.size() == 6);
  CHECK(chord[0].kind == Kind::KeyDown && chord[0].n == kHandCtrl);
  CHECK(chord[1].kind == Kind::KeyDown && chord[1].n == kHandShift);
  CHECK(chord[2].kind == Kind::KeyDown && chord[2].n == 'K');
  CHECK(chord[3].kind == Kind::KeyUp && chord[3].n == 'K');
  CHECK(chord[4].kind == Kind::KeyUp && chord[4].n == kHandShift);
  CHECK(chord[5].kind == Kind::KeyUp && chord[5].n == kHandCtrl);
  const std::vector<HandStep> held = Steps("hold Alt; release Alt");
  CHECK(held.size() == 2 && held[0].kind == Kind::KeyDown && held[0].n == kHandAlt && held[1].kind == Kind::KeyUp);
  CHECK(HandKey("F2") == 0x71 && HandKey("f12") == 0x7B && HandKey("7") == '7' && HandKey("Delete") == 0x2E);
  CHECK(HandKey("Left") == 0x25 && HandKey(" space ") == 0x20 && HandKey("") == 0 && HandKey("F13") == 0 && HandKey("?") == 0);
}

// What is typed is the rest of its step as it stands, blanks and capitals kept.
void TestTyping() {
  const std::vector<HandStep> steps = Steps("type Lean Bar  Front; key Enter");
  CHECK(steps.size() == 3);
  CHECK(steps[0].kind == Kind::Text && steps[0].text == "Lean Bar  Front");
}

// A script that cannot be read does nothing at all: no half of it is carried out.
void TestAScriptThatCannotBeRead() {
  CHECK(Refused(""));
  CHECK(Refused(" ; ; "));
  CHECK(Refused("move 600"));
  CHECK(Refused("move 600,abc"));
  CHECK(Refused("move 600 abc"));
  CHECK(Refused("move 600 258 3"));
  CHECK(Refused("down; jump"));
  CHECK(Refused("click both"));
  CHECK(Refused("wait 0"));
  CHECK(Refused("wheel 0"));
  CHECK(Refused("key Ctrl+"));
  CHECK(Refused("key Hyper+K"));
  CHECK(Refused("type"));
  CHECK(Refused("move 1,2; down; key NoSuchKey"));
}

}  // namespace

int main() {
  TestAPointerAndItsButtons();
  TestAClickIsHeldAMoment();
  TestWaitingAndTheWheel();
  TestAKeyAndItsModifiers();
  TestTyping();
  TestAScriptThatCannotBeRead();
  return test::Finish("hands_tests");
}
