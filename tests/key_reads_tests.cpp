// What the host's key reads are answered (core/key_reads.h).

#include "core/key_reads.h"

#include "check.h"

using namespace gta6d;

namespace {

// The director's key is down, whatever else holds.
void TestThePressedKeyIsDown() {
  CHECK(AnswerKeyRead(true, false, true, false) == KeyRead::kDown);
  CHECK(AnswerKeyRead(true, true, true, false) == KeyRead::kDown);
  CHECK(AnswerKeyRead(true, false, true, true) == KeyRead::kDown);
}

// With the editor up, the game reads no key of the machine's.
void TestTheEditorHoldsTheKeysBack() {
  CHECK(AnswerKeyRead(false, true, false, true) == KeyRead::kUp);
  CHECK(AnswerKeyRead(false, true, true, false) == KeyRead::kUp);
}

// A key typed in another program while the director presses one for the game stays the person's
// (2026-12-16: the game's pause map opened during a headless recording, twice).
void TestTheDesktopsKeysStayOutOfAPress() {
  CHECK(AnswerKeyRead(false, false, true, false) == KeyRead::kUp);
  // The person in the game's window plays along: their keys are read.
  CHECK(AnswerKeyRead(false, false, true, true) == KeyRead::kKeyboard);
  // No press: the game's own question for the window in front decides, as it always did.
  CHECK(AnswerKeyRead(false, false, false, false) == KeyRead::kKeyboard);
  CHECK(AnswerKeyRead(false, false, false, true) == KeyRead::kKeyboard);
}

}  // namespace

int main() {
  TestThePressedKeyIsDown();
  TestTheEditorHoldsTheKeysBack();
  TestTheDesktopsKeysStayOutOfAPress();
  return test::Finish("key_reads_tests");
}
