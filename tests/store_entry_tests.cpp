// Whether what a thing hangs on is followed only where one of the game's stores has it (core/store_entry.h), on made-up memory.

#include <cstdint>
#include <cstring>
#include <vector>

#include "check.h"
#include "core/store_entry.h"

using namespace gta6d;

namespace {

// A store in memory of its own, read as plugin/pools.cpp reads the game's.
struct Made {
  uint32_t kind = 0;
  std::vector<uint8_t> memory;
  std::vector<uint32_t> states;
  uint64_t first = 0;
  uint32_t size = 0, room = 0;

  Made() = default;
  Made(uint32_t of, uint32_t each, uint32_t places) : kind(of), memory(static_cast<size_t>(each) * places), states(places), size(each), room(places) {
    first = reinterpret_cast<uint64_t>(memory.data());
  }
  uint64_t At(uint32_t place) const { return first + static_cast<uint64_t>(place) * size; }
  void Put(uint32_t place, uint32_t times = 1) {
    states[place] = 1;
    memory[static_cast<size_t>(place) * size + 0x30] = static_cast<uint8_t>(kind);
    const uint32_t number = times << 22 | kind << 17 | place;
    std::memcpy(memory.data() + static_cast<size_t>(place) * size + 0x9C, &number, 4);
  }
  uint64_t Object(uint32_t place) const {
    if (place >= room || !states[place]) return 0;
    const uint8_t* one = memory.data() + static_cast<size_t>(place) * size;
    uint32_t number = 0;
    std::memcpy(&number, one + 0x9C, 4);
    return one[0x30] == kind && (number & 0x3FFFFF) == (kind << 17 | place) ? At(place) : 0;
  }
};

void TestOnlyWhatIsThere() {
  Made people(3, 0x400, 16);
  people.Put(0);
  people.Put(5);
  CHECK(IsInStore(people, people.At(0)));
  CHECK(IsInStore(people, people.At(5)));
  CHECK(!IsInStore(people, people.At(6)));            // free
  CHECK(!IsInStore(people, people.At(5) + 0x10));     // the middle of one
  CHECK(!IsInStore(people, people.At(4) + 0x3F0));
  CHECK(!IsInStore(people, people.At(16)));           // past the last
  CHECK(!IsInStore(people, people.At(0) - 0x400));    // before the first
  CHECK(!IsInStore(people, 0));
  CHECK(!IsInStore(people, 0xFFFFFFFFFFFFFFFFull));
  people.states[5] = 0;   // it is gone, and its memory still says who it was
  CHECK(!IsInStore(people, people.At(5)));
}

void TestOneThatCouldNotBeOpened() {
  const Made none;
  CHECK(!IsInStore(none, 0));
  CHECK(!IsInStore(none, 0x1000));
}

void TestEveryStoreIsAskedAndNoMoreThanItTakes() {
  std::vector<Made> stores;
  for (uint32_t kind = 0; kind <= 7; ++kind) {
    stores.emplace_back(kind, 0x100u + 0x10u * kind, 8u);
    stores.back().Put(3);
  }
  for (Made& one : stores) one.first = reinterpret_cast<uint64_t>(one.memory.data());
  int asked = 0;
  const auto store_of = [&](uint32_t kind) -> const Made& {
    ++asked;
    return stores[kind];
  };
  for (uint32_t kind = 1; kind <= 6; ++kind) CHECK(StoreThatHas(stores[kind].At(3), store_of) == kind);
  asked = 0;
  CHECK(StoreThatHas(stores[3].At(3), store_of) == 3 && asked == 1);
  CHECK(StoreThatHas(stores[0].At(3), store_of) == 0);   // none of the six
  CHECK(StoreThatHas(stores[7].At(3), store_of) == 0);
  CHECK(StoreThatHas(stores[2].At(3) + 8, store_of) == 0);
  CHECK(StoreThatHas(stores[2].At(4), store_of) == 0);
}

}  // namespace

int main() {
  TestOnlyWhatIsThere();
  TestOneThatCouldNotBeOpened();
  TestEveryStoreIsAskedAndNoMoreThanItTakes();
  return test::Finish("store_entry_tests");
}
