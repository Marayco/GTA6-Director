#pragma once

// Whether a pointer the game keeps leads to one of those in its stores (plugin/pools.h) that is there: not into the middle of one, to
// a place that is free, or anywhere else. What a thing hangs on may be gone by the time somebody looks what it is.

#include <cstdint>

namespace gta6d {

// The kinds the game has such a store for, as they are looked through: most things hang on people, vehicles and other things.
inline constexpr uint32_t kStoreKinds[] = {3, 2, 4, 1, 5, 6};

// The place of a store that starts there, kNoPlace where the pointer is outside of it or between two.
inline constexpr uint32_t kNoPlace = 0xFFFFFFFF;
constexpr uint32_t PlaceInStore(uint64_t pointer, uint64_t first, uint32_t size, uint32_t room) {
  if (size == 0 || pointer < first || (pointer - first) % size != 0 || (pointer - first) / size >= room) return kNoPlace;
  return static_cast<uint32_t>((pointer - first) / size);
}

// A store has its `first`, `size` and `room`, and says with Object(place) which one is there, 0 for none. One that could not be opened
// has no room.
template <typename Store>
bool IsInStore(const Store& store, uint64_t pointer) {
  const uint32_t place = PlaceInStore(pointer, store.first, store.size, store.room);
  return place != kNoPlace && store.Object(place) == pointer;
}

// The kind of the store that has it, 0 for none. `store_of` gives the store of a kind, asked for no more of them than it takes.
template <typename StoreOfKind>
uint32_t StoreThatHas(uint64_t pointer, StoreOfKind&& store_of) {
  for (const uint32_t kind : kStoreKinds) {
    if (IsInStore(store_of(kind), pointer)) return kind;
  }
  return 0;
}

}  // namespace gta6d
