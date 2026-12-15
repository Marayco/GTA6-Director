#include "core/native_guard.h"

namespace gta6d {

namespace {

struct Bound {
  uint64_t id;
  const char* why;
};

constexpr Bound kBound[] = {
    {0x84FAC91ED5FE7B56ull, "VI_CREATE_PED_ASYNC starts a task of the game's: make a ped with `actor make`, which pins the task and waits for it"},
    {0xE964952958DEF7B3ull, "VI_CREATE_VEHICLE_ASYNC starts a task of the game's: make a vehicle with `car make`, which pins the task and waits for it"},
    {0xB5D931480F975EE7ull, "VI_CREATE_OBJECT_ASYNC starts a task of the game's and nothing here pins and waits for it yet: called bare it takes the game down"},
    {0x369B62E9F091CA37ull, "VI_CREATE_WORLD_ITEM_ASYNC starts a task of the game's and nothing here pins and waits for it yet: called bare it takes the game down"},
    {0xF6B90B9A3B4F8493ull, "VI_GIVE_ITEM_TO_PED_ASYNC starts a task of the game's: give an item with `actor give`, which pins the task and waits for it (called bare it took the game down on 2026-12-15)"},
};

}  // namespace

const char* NativeNeedsItsSequence(uint64_t id) {
  for (const Bound& bound : kBound) {
    if (bound.id == id) return bound.why;
  }
  return nullptr;
}

}  // namespace gta6d
