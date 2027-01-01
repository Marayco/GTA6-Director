#include "core/weapon_thing.h"

#include <map>

#include "check.h"

using namespace gta6d;

namespace {

constexpr uint32_t kRifle = 0x298D4E30, kSomeAmmo = 0x11223344;
constexpr float kPlace[3] = {1.5f, -2.5f, 3.5f};

struct Order {
  uint8_t bytes[kWeaponThingCells * 8] = {};
  template <typename T>
  T At(size_t offset) const {
    T value;
    std::memcpy(&value, bytes + offset, sizeof value);
    return value;
  }
};
Order Told(uint32_t weapon, uint32_t ammo) {
  uint64_t cells[kWeaponThingCells];
  std::memset(cells, 0xCC, sizeof cells);   // what the stack had
  WeaponThingOrder(weapon, ammo, kPlace, 0x7000, cells);
  Order out;
  std::memcpy(out.bytes, cells, sizeof cells);
  return out;
}

// As the game reads it, by bytes. Fails if a weapon is asked for without a list of parts: the game then makes nothing and
// never says so.
void AWeaponIsAskedForWithAListOfParts() {
  const Order order = Told(kRifle, 0);
  CHECK(order.At<uint32_t>(0x18) == kRifle);
  CHECK(order.At<uint64_t>(0x20) == 0x7000);
  CHECK(order.At<uint32_t>(0x10) == 0);
  CHECK(order.At<uint32_t>(0x14) == 0);
  uint64_t cells[kWeaponThingCells];
  WeaponThingOrder(kRifle, 0, kPlace, 0x7000, cells, 0x2EA7B09Bu);
  Order setup_order;
  std::memcpy(setup_order.bytes, cells, sizeof cells);
  CHECK(setup_order.At<uint32_t>(0x14) == 0x2EA7B09Bu);
  CHECK(setup_order.At<uint32_t>(0x18) == kRifle);
}

// Ammunition is looked at first: with a weapon's hash beside it the weapon would not count.
void AmmunitionIsAskedForAlone() {
  const Order order = Told(0, kSomeAmmo);
  CHECK(order.At<uint32_t>(0x10) == kSomeAmmo);
  CHECK(order.At<uint32_t>(0x14) == 0);   // or a set up weapon would be made
  CHECK(order.At<uint32_t>(0x18) == 0);
  CHECK(order.At<uint64_t>(0x20) == 0);
}

// Fails if it would be there to be picked up, be a copy of what a person carries, or be told rounds or a cancel token.
void TheRestOfTheOrderIsEmpty() {
  for (const Order& order : {Told(kRifle, 0), Told(0, kSomeAmmo)}) {
    CHECK(order.At<uint64_t>(0x00) == 0 && order.At<uint64_t>(0x08) == 0);
    CHECK(order.At<uint64_t>(0x28) == 0 && order.At<uint64_t>(0x30) == 0);
    CHECK(order.At<float>(0x40) == kPlace[0] && order.At<float>(0x44) == kPlace[1] && order.At<float>(0x48) == kPlace[2]);
    CHECK(order.At<uint64_t>(0x50) == 0 && order.At<uint64_t>(0x58) == 0);
    CHECK(order.At<uint32_t>(0x60) == 2);
    CHECK(order.At<uint8_t>(0x64) == 0 && order.At<uint8_t>(0x65) == 0 && order.At<uint8_t>(0x66) == 1 && order.At<uint8_t>(0x67) == 0);
    for (size_t at = 0x68; at < sizeof order.bytes; at += 8) CHECK(order.At<uint64_t>(at) == 0);
  }
}

void TheEmptyListHasRoomForOne() {
  uint8_t parts[kPartsBytes];
  std::memset(parts, 0xCC, sizeof parts);
  EmptyParts(parts);
  uint32_t many = 1, each = 0;
  std::memcpy(&many, parts + 8, 4);
  std::memcpy(&each, parts + 0x10, 4);
  CHECK(many == 0 && each == 4);
}

// The game's memory: pieces of it, and nothing between them.
struct Memory {
  std::map<uint64_t, std::vector<uint8_t>> pieces;
  void Room(uint64_t at, size_t size) { pieces[at].assign(size, 0); }
  template <typename T>
  void Put(uint64_t piece, size_t offset, T value) {
    std::memcpy(pieces.at(piece).data() + offset, &value, sizeof value);
  }
  ReadGame Read() const {
    return [this](uint64_t at, void* out, size_t size) {
      auto one = pieces.upper_bound(at);
      if (one == pieces.begin()) return false;
      --one;
      if (at + size > one->first + one->second.size()) return false;
      std::memcpy(out, one->second.data() + (at - one->first), size);
      return true;
    };
  }
};

constexpr uint64_t kTable = 0x10000, kList = 0x20000, kBase = 0x100000, kLooks = 0x30000;
constexpr uint32_t kOne = 0x1000, kTwo = 0x2000, kThree = 0x3000;

// Three kinds of ammunition and a place with none: the second as `kSomeAmmo`.
Memory Ammunition() {
  Memory memory;
  memory.Room(kTable, 0x40);
  memory.Put<uint32_t>(kTable, 0x14, 4);
  memory.Put<uint64_t>(kTable, 0x18, kList);
  memory.Room(kList, 16);
  const uint32_t places[4] = {kOne, 0, kTwo, kThree};
  for (size_t i = 0; i < 4; ++i) memory.Put(kList, i * 4, places[i]);
  const uint32_t hashes[3] = {5, kSomeAmmo, 0x99999999};
  for (int i = 0; i < 3; ++i) {
    const uint64_t at = kBase + kOne * static_cast<uint64_t>(i + 1);
    memory.Room(at, 0x38);
    memory.Put<uint8_t>(at, 0x19, 1);
    memory.Put<uint32_t>(at, 0x20, hashes[i]);
    memory.Put<uint32_t>(at, 0x2C, 2);
    memory.Put<uint64_t>(at, 0x30, kLooks);
  }
  memory.Room(kLooks, 16);
  memory.Put<uint64_t>(kLooks, 0, 0x40000);
  memory.Put<uint64_t>(kLooks, 8, 0x40100);
  return memory;
}

// Fails if ammunition is asked for that the game has not: its task then never ends.
void OnlyAmmunitionTheGameHasIsAskedFor() {
  const Memory all = Ammunition();
  CHECK(AmmoToBeMade(kTable, kBase, kSomeAmmo, all.Read()));
  CHECK(AmmoToBeMade(kTable, kBase, 5, all.Read()));
  CHECK(AmmoToBeMade(kTable, kBase, 0x99999999, all.Read()));
  CHECK(!AmmoToBeMade(kTable, kBase, kRifle, all.Read()));   // a weapon's hash is none of ammunition
  CHECK(!AmmoToBeMade(kTable, kBase, 0, all.Read()));
}

void AmmunitionNotLoadedOrWithoutALookIsNotAskedFor() {
  Memory not_loaded = Ammunition();
  not_loaded.Put<uint8_t>(kBase + kTwo, 0x19, 0);
  CHECK(!AmmoToBeMade(kTable, kBase, kSomeAmmo, not_loaded.Read()));
  Memory no_look = Ammunition();
  no_look.Put<uint32_t>(kBase + kTwo, 0x2C, 0);
  CHECK(!AmmoToBeMade(kTable, kBase, kSomeAmmo, no_look.Read()));
  Memory look_missing = Ammunition();
  look_missing.Put<uint64_t>(kLooks, 8, 0);
  CHECK(!AmmoToBeMade(kTable, kBase, kSomeAmmo, look_missing.Read()));
  Memory look_unread = Ammunition();
  look_unread.pieces.erase(kLooks);
  CHECK(!AmmoToBeMade(kTable, kBase, kSomeAmmo, look_unread.Read()));
}

// Nothing is known where the table cannot be read, or is none.
void ATableThatMakesNoSenseHasNothing() {
  CHECK(!AmmoToBeMade(0, kBase, kSomeAmmo, Ammunition().Read()));
  CHECK(!AmmoToBeMade(kTable, 0, kSomeAmmo, Ammunition().Read()));
  Memory many = Ammunition();
  many.Put<uint32_t>(kTable, 0x14, 0x7FFFFFFF);
  CHECK(!AmmoToBeMade(kTable, kBase, kSomeAmmo, many.Read()));
  Memory list_gone = Ammunition();
  list_gone.pieces.erase(kList);
  CHECK(!AmmoToBeMade(kTable, kBase, kSomeAmmo, list_gone.Read()));
  Memory one_gone = Ammunition();   // one of the others: the rest is looked at all the same
  one_gone.pieces.erase(kBase + kOne);
  CHECK(AmmoToBeMade(kTable, kBase, kSomeAmmo, one_gone.Read()));
}

void TheTakenPlacesAreCounted() {
  Memory memory;
  memory.Room(kTable, 0x40);
  memory.Put<uint32_t>(kTable, 0x0C, 4);
  memory.Put<uint64_t>(kTable, 0x28, kList);
  memory.Put<uint32_t>(kTable, 0x30, 0x80000001);
  memory.Room(kList, 16);
  const uint32_t states[4] = {0x80000001, 1, 0x80000000, 0x800A0001};
  for (size_t i = 0; i < 4; ++i) memory.Put(kList, i * 4, states[i]);
  CHECK(PlacesTaken(kTable, memory.Read()) == 2);
  CHECK(PlacesTaken(0, memory.Read()) == -1);
  memory.pieces.erase(kList);
  CHECK(PlacesTaken(kTable, memory.Read()) == -1);
}

// Fails if a box of ammunition is kept for what flies, or a thing the game says nothing of.
void AnotherModelIsNotKept() {
  CHECK(RightThing(7, 7) && RightThing(7, 0));
  CHECK(!RightThing(8, 7) && !RightThing(0, 7) && !RightThing(0, 0));
}

}  // namespace

// Fails if one the game did not make once is missing for as long as the film wants it, or if it is asked for without an end: each ask
// that is never answered holds a task for good.
void OneThatDidNotComeIsAskedForTwiceMore() {
  AsksForOne asks;
  CHECK(asks.May() && !asks.GivenUp());
  for (int i = 0; i < AsksForOne::kMost; ++i) {
    CHECK(asks.May());
    asks.Asked();
    CHECK(!asks.May() && !asks.GivenUp());   // it is on its way
    asks.DidNotCome();
  }
  CHECK(AsksForOne::kMost == 3 && !asks.May() && asks.GivenUp());
  // One that came and went, as beside another's explosion, is one of them.
  AsksForOne came;
  came.Asked();
  came.Came();
  CHECK(!came.May() && !came.GivenUp());
  came.DidNotCome();
  CHECK(came.May() && !came.GivenUp());
}

int main() {
  AWeaponIsAskedForWithAListOfParts();
  AmmunitionIsAskedForAlone();
  TheRestOfTheOrderIsEmpty();
  TheEmptyListHasRoomForOne();
  OnlyAmmunitionTheGameHasIsAskedFor();
  AmmunitionNotLoadedOrWithoutALookIsNotAskedFor();
  ATableThatMakesNoSenseHasNothing();
  TheTakenPlacesAreCounted();
  AnotherModelIsNotKept();
  OneThatDidNotComeIsAskedForTwiceMore();
  return test::Finish("weapon_thing_tests");
}
