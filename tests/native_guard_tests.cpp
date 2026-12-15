// The natives the `native` debug command refuses (core/native_guard.h): the game's asynchronous
// tasks, which took the game down when one was called bare.

#include "core/native_guard.h"

#include <cstring>

#include "check.h"

using namespace gta6d;

namespace {

// Each of the game's task natives is refused, with words that say what to use instead or why.
void TestTheTaskNativesAreRefused() {
  const uint64_t tasks[] = {
      0x84FAC91ED5FE7B56ull,   // VI_CREATE_PED_ASYNC
      0xE964952958DEF7B3ull,   // VI_CREATE_VEHICLE_ASYNC
      0xB5D931480F975EE7ull,   // VI_CREATE_OBJECT_ASYNC
      0x369B62E9F091CA37ull,   // VI_CREATE_WORLD_ITEM_ASYNC
      0xF6B90B9A3B4F8493ull,   // VI_GIVE_ITEM_TO_PED_ASYNC: the one that took the game down
  };
  for (uint64_t id : tasks) {
    const char* why = NativeNeedsItsSequence(id);
    CHECK(why != nullptr);
    if (!why) continue;
    CHECK(std::strstr(why, "_ASYNC") != nullptr);
    CHECK(std::strstr(why, "task") != nullptr);
    CHECK(std::strlen(why) > 40);
  }
  CHECK(std::strstr(NativeNeedsItsSequence(0xF6B90B9A3B4F8493ull), "actor give") != nullptr);
  CHECK(std::strstr(NativeNeedsItsSequence(0xE964952958DEF7B3ull), "car make") != nullptr);
  CHECK(std::strstr(NativeNeedsItsSequence(0x84FAC91ED5FE7B56ull), "actor make") != nullptr);
}

// The natives that answer at once stay callable: the ones the notes and the tests of the game use.
void TestTheOthersAreLeftAlone() {
  const uint64_t plain[] = {
      0x2FAB58182347222Aull,   // GET_MODEL_DIMENSIONS
      0x465FE2ABC5781BB4ull,   // GET_CURRENT_PED_WEAPON
      0x53E25C7ADC65CCAEull,   // SET_ENTITY_COORDS_NO_OFFSET
      0x73B58F071DF56F62ull,   // DELETE_VEHICLE
      0x3465D18749B305EBull,   // SET_VEHICLE_ENGINE_ON
      0,
  };
  for (uint64_t id : plain) CHECK(NativeNeedsItsSequence(id) == nullptr);
}

}  // namespace

int main() {
  TestTheTaskNativesAreRefused();
  TestTheOthersAreLeftAlone();
  return test::Finish("native_guard_tests");
}
