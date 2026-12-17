// The look an actor keeps (core/first_look.h).

#include "core/first_look.h"

#include "check.h"

using namespace gta6d;

namespace {

// Each new ped of an actor with the game's own outfit
// came in another random look. The first ped's look is read from the looks in memory and kept.
void TheLookInMemoryIsKept() {
  CHECK(FirstLook(4, {2}, 7) == 2);
  CHECK(FirstLook(4, {2}, 12345) == 2);
  CHECK(FirstLook(272, {25}, 1) == 25);
}

void OneOfSeveralInMemory() {
  for (uint32_t seed = 0; seed < 50; ++seed) {
    const int look = FirstLook(10, {3, 7}, seed);
    CHECK(look == 3 || look == 7);
  }
  // The same seed picks the same look.
  CHECK(FirstLook(10, {3, 7}, 22) == FirstLook(10, {3, 7}, 22));
}

void NoneInMemory() {
  for (uint32_t seed = 0; seed < 50; ++seed) {
    const int look = FirstLook(5, {}, seed);
    CHECK(look >= 0 && look < 5);
  }
  // Looks out of the model's range are not taken.
  for (uint32_t seed = 0; seed < 20; ++seed) CHECK(FirstLook(3, {9, -1}, seed) < 3);
}

void AModelWithoutLooks() {
  CHECK(FirstLook(0, {}, 1) == -1);
  CHECK(FirstLook(-1, {0}, 1) == -1);
  CHECK(FirstLook(1, {}, 99) == 0);
}

}  // namespace

int main() {
  TheLookInMemoryIsKept();
  OneOfSeveralInMemory();
  NoneInMemory();
  AModelWithoutLooks();
  return test::Finish("first_look_tests");
}
