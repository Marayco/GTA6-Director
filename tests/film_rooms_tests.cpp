// The lamps and the furniture of a film's insides as they were recorded (core/film_rooms.h), against a game that does with its lamps
// what the real one does: told of a kind in a place, it goes through every place inside that one.

#include <algorithm>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "check.h"
#include "core/film_rooms.h"
#include "core/lamp_state.h"

using namespace gta6d;

namespace {

constexpr uint32_t kNone = 0xFFFFFFFF;
constexpr uint32_t kTown = 0x10, kBank = 0x11, kLobby = 0x12, kVault = 0x13, kShop = 0x14;
constexpr uint32_t kCeiling = 0xA1, kScreens = 0xB2, kSigns = 0xC3;

struct Game {
  struct Place {
    uint32_t name, in;
  };
  struct Lamp {
    uint32_t kind, place;
    uint8_t marks;
  };
  std::vector<Place> places = {{kTown, kNone}, {kBank, 0}, {kLobby, 1}, {kVault, 1}, {kShop, 0}};
  std::vector<uint32_t> kinds = {kCeiling, kScreens, kSigns};
  std::vector<Lamp> lamps;
  size_t told = 0;

  // The first is none. Some are held at one of their looks (bit 1).
  Game() {
    lamps.push_back({0, 0, 0});
    for (uint32_t place = 0; place < places.size(); ++place) {
      for (uint32_t kind = 0; kind < kinds.size(); ++kind) {
        for (int i = 0; i < 3; ++i) lamps.push_back({kind, place, static_cast<uint8_t>(i == 1 ? 3 : 1)});
      }
    }
    lamps.push_back({0, kNone, 0});
  }
  bool Inside(uint32_t place, uint32_t in) const {
    for (; place != kNone; place = places[place].in) {
      if (place == in) return true;
    }
    return false;
  }
  void Tell(uint32_t place, uint32_t kind, bool on) {
    ++told;
    const auto number = std::find_if(places.begin(), places.end(), [&](const Place& one) { return one.name == place; }) - places.begin();
    for (Lamp& lamp : lamps) {
      if (lamp.place != kNone && kinds[lamp.kind] == kind && Inside(lamp.place, static_cast<uint32_t>(number))) lamp.marks = static_cast<uint8_t>((lamp.marks & ~1) | (on ? 1 : 0));
    }
  }
  void Tell(const std::vector<LampsTold>& calls) {
    for (const LampsTold& one : calls) Tell(one.place, one.kind, one.on);
  }
  std::vector<uint8_t> Marks() const {
    std::vector<uint8_t> all;
    for (const Lamp& lamp : lamps) all.push_back(lamp.marks);
    return all;
  }
  bool Are(uint32_t place, uint32_t kind, bool on) const {
    return std::all_of(lamps.begin() + 1, lamps.end(), [&](const Lamp& lamp) {
      return lamp.place == kNone || places[lamp.place].name != place || kinds[lamp.kind] != kind || (lamp.marks & 1) == on;
    });
  }
  LampTree::Read Read() const {
    return [this](uint32_t lamp) { return lamp < lamps.size() ? std::optional<uint8_t>(lamps[lamp].marks) : std::nullopt; };
  }
  // The lamps in two slices, and what happens between them.
  LampTree Tree(const std::vector<uint64_t>& keys, size_t slice = 7, const std::function<void()>& between = [] {}) const {
    std::vector<uint8_t> its_places(places.size() * kLampPlaceBytes, 0), its_kinds(kinds.size() * kLampKindBytes, 0xCD), its_lamps(lamps.size() * kLampBytes, 0xCD);
    const auto put = [](std::vector<uint8_t>* to, size_t at, uint32_t value) { std::memcpy(to->data() + at, &value, sizeof value); };
    for (size_t i = 0; i < places.size(); ++i) put(&its_places, i * kLampPlaceBytes, places[i].in), put(&its_places, i * kLampPlaceBytes + 0x28, places[i].name);
    for (size_t i = 0; i < kinds.size(); ++i) put(&its_kinds, i * kLampKindBytes + 0x10, kinds[i]);
    for (size_t i = 0; i < lamps.size(); ++i) {
      put(&its_lamps, i * kLampBytes, lamps[i].kind), put(&its_lamps, i * kLampBytes + 8, lamps[i].place);
      its_lamps[i * kLampBytes + 0x14] = lamps[i].marks;
    }
    LampTree tree;
    CHECK(tree.Places(its_places.data(), 2) && tree.Places(its_places.data() + 2 * kLampPlaceBytes, places.size() - 2));
    CHECK(tree.Kinds(its_kinds.data(), kinds.size()));
    tree.Want(keys);
    CHECK(tree.Lamps(its_lamps.data(), slice));
    between();
    for (size_t i = slice; i < lamps.size(); ++i) its_lamps[i * kLampBytes + 0x14] = lamps[i].marks;
    CHECK(tree.Lamps(its_lamps.data() + slice * kLampBytes, lamps.size() - slice));
    return tree;
  }
};

const uint64_t kBankCeiling = LampKey(kBank, kCeiling), kBankScreens = LampKey(kBank, kScreens), kLobbyCeiling = LampKey(kLobby, kCeiling),
               kVaultCeiling = LampKey(kVault, kCeiling);

// A robbery has put the bank out. The film has its lobby lit as recorded, and nothing it has no word on; afterwards the bank is as it was.
void TheBankIsLitAndDarkAgain() {
  Game game;
  for (const uint32_t kind : game.kinds) game.Tell(kBank, kind, false);
  game.told = 0;
  const std::vector<uint8_t> before = game.Marks();
  const std::map<uint64_t, bool> recorded = {{kLobbyCeiling, true}, {LampKey(kLobby, kScreens), true}, {LampKey(0x99, kSigns), true}, {LampKey(kLobby, 0x99), true}};
  std::vector<uint64_t> keys;
  for (const auto& [key, on] : recorded) keys.push_back(key);
  LampTree tree = game.Tree(keys);
  FilmLamps film;
  game.Tell(film.Film(recorded, &tree));
  CHECK(game.Are(kLobby, kCeiling, true) && game.Are(kLobby, kScreens, true) && game.Are(kLobby, kSigns, false));
  CHECK(game.Are(kVault, kCeiling, false) && game.Are(kBank, kCeiling, false) && game.Are(kShop, kCeiling, true));
  CHECK(game.told == 2 && film.held().size() == 2 && film.Film(recorded, &tree).empty());
  // The recorded robbery comes in the film: they go out in it, and nothing is held any more.
  game.Tell(film.Film({{kLobbyCeiling, false}, {LampKey(kLobby, kScreens), false}}, &tree));
  CHECK(game.Marks() == before && film.held().empty());
  game.Tell(film.Film(recorded, &tree));
  game.Tell(film.Back(&tree));
  CHECK(game.Marks() == before && film.held().empty() && film.Back(&tree).empty());
}

// The game goes through the places inside one too: those that are to be another are told after it, and those no recording speaks of
// are left as they are.
void PlacesInPlaces() {
  for (int is = 0; is < 16; ++is) {
    for (int wanted = 0; wanted < 8; ++wanted) {
      Game game;
      const auto bit = [&](int of, int at) { return (of >> at & 1) != 0; };
      game.Tell(kBank, kCeiling, bit(is, 0));
      game.Tell(kLobby, kCeiling, bit(is, 1));
      game.Tell(kVault, kCeiling, bit(is, 2));
      game.Tell(kShop, kCeiling, bit(is, 3));
      const std::vector<uint8_t> before = game.Marks();
      LampTree tree = game.Tree({kBankCeiling, kLobbyCeiling});
      FilmLamps film;
      std::map<uint64_t, bool> recorded = {{kBankCeiling, bit(wanted, 0)}};
      if (bit(wanted, 2)) recorded[kLobbyCeiling] = bit(wanted, 1);
      game.Tell(film.Film(recorded, &tree));
      CHECK(game.Are(kBank, kCeiling, bit(wanted, 0)) && game.Are(kLobby, kCeiling, bit(wanted, 2) ? bit(wanted, 1) : bit(is, 1)));
      CHECK(game.Are(kVault, kCeiling, bit(is, 2)) && game.Are(kShop, kCeiling, bit(is, 3)) && game.Are(kTown, kCeiling, true));
      game.Tell(film.Back(&tree));
      CHECK(game.Marks() == before && film.held().empty());
    }
  }
}

// Of which some are on and some off could not be given back: neither they nor what they are in is told.
void SomeOnAndSomeOff() {
  Game game;
  game.Tell(kBank, kCeiling, false);
  const auto lamp = std::find_if(game.lamps.begin() + 1, game.lamps.end(), [](const Game::Lamp& one) { return one.place == 3 && one.kind == 0; });
  lamp->marks = 1;   // one of the vault's
  const std::vector<uint8_t> before = game.Marks();
  LampTree tree = game.Tree({kBankCeiling, kVaultCeiling});
  FilmLamps film;
  CHECK(!tree.On(kVaultCeiling) && tree.On(kBankCeiling) == false);
  CHECK(film.Film({{kBankCeiling, true}, {kVaultCeiling, true}}, &tree).empty() && film.held().empty());
  LampTree lobby = game.Tree({kLobbyCeiling});
  game.Tell(film.Film({{kLobbyCeiling, true}}, &lobby));
  CHECK(game.Are(kLobby, kCeiling, true));
  game.Tell(film.Back(&lobby));
  CHECK(game.Marks() == before);
}

// The game itself switches them while the film is open: the film has them as recorded, and what the game wanted last comes back.
void TheGameSwitchesThemToo() {
  Game game;
  LampTree tree = game.Tree({kLobbyCeiling, kBankScreens});
  FilmLamps film;
  const std::map<uint64_t, bool> recorded = {{kLobbyCeiling, true}, {kBankScreens, true}};
  CHECK(film.Film(recorded, &tree).empty());
  game.Tell(kLobby, kCeiling, false);
  bool seen = false;
  for (size_t i = 0; i < tree.size(); ++i) seen = tree.SeeNext(game.Read()) || seen;
  CHECK(seen && !tree.See(game.Read()));
  game.Tell(film.Film(recorded, &tree));
  CHECK(game.Are(kLobby, kCeiling, true) && film.held().size() == 1);
  game.Tell(film.Back(&tree));
  CHECK(game.Are(kLobby, kCeiling, false));
  // What the film had put on the game has put out since: it stays out.
  game.Tell(film.Film(recorded, &tree));
  game.Tell(kLobby, kCeiling, false);
  CHECK(tree.See(game.Read()) && film.Back(&tree).empty() && film.held().empty());
}

// They are switched while the table is gone through: some of the lobby's are read as they were and some as they are. What the film
// holds of them it does not give up for that, and gives back after the next look.
void SwitchedWhileTheyAreRead() {
  for (const bool in_the_film : {true, false}) {
    Game game;
    game.Tell(kLobby, kCeiling, false);
    const std::vector<uint8_t> before = game.Marks();
    LampTree tree = game.Tree({kLobbyCeiling});
    FilmLamps film;
    game.Tell(film.Film({{kLobbyCeiling, true}}, &tree));
    CHECK(!tree.SwitchedMeanwhile(game.Read()) && !tree.some_on_some_off() && film.held().size() == 1);
    LampTree torn = game.Tree({kLobbyCeiling, kBankScreens}, 20, [&] { game.Tell(kLobby, kCeiling, false); });
    CHECK(torn.SwitchedMeanwhile(game.Read()) && torn.some_on_some_off() && !torn.On(kLobbyCeiling));
    game.Tell(kLobby, kCeiling, true);
    CHECK(film.Film({{kLobbyCeiling, true}}, &torn).empty() && film.held().size() == 1);
    CHECK(film.Back(&torn).empty() && film.held().size() == 1 && !film.held().begin()->second.was);
    if (film.held().empty()) continue;
    FilmLamps next;   // the next plugin has it from this one
    next.Left(kLobbyCeiling, film.held().at(kLobbyCeiling));
    LampTree whole = game.Tree({kLobbyCeiling, kBankScreens});
    CHECK(!whole.SwitchedMeanwhile(game.Read()) && !whole.some_on_some_off());
    FilmLamps& gives = in_the_film ? film : next;
    game.Tell(gives.Back(&whole));
    CHECK(game.Marks() == before && gives.held().empty());
  }
}

// The plugin goes with the film open: the next one gives back by what the first wrote down.
void ThroughTheNextPlugin() {
  Game game;
  game.Tell(kBank, kCeiling, false);
  const std::vector<uint8_t> before = game.Marks();
  std::map<uint64_t, FilmLamps::Held> left;
  {
    LampTree tree = game.Tree({kBankCeiling, kLobbyCeiling});
    FilmLamps film;
    game.Tell(film.Film({{kBankCeiling, true}, {kLobbyCeiling, true}}, &tree));
    left = film.held();
  }
  CHECK(left.size() == 2 && game.Are(kBank, kCeiling, true) && game.Are(kVault, kCeiling, false));
  FilmLamps next;
  std::vector<uint64_t> keys;
  for (const auto& [key, held] : left) next.Left(key, held), keys.push_back(key);
  LampTree tree = game.Tree(keys);
  game.Tell(next.Back(&tree));
  CHECK(game.Marks() == before && next.held().empty());
}

// Without a word on lamps in any recording nothing is told, whatever is on.
void AFilmWithoutTheRecord() {
  Game game;
  game.Tell(kBank, kCeiling, false);
  LampTree tree = game.Tree({});
  FilmLamps film;
  auto old = std::make_shared<PlaceRecord>();
  old->seconds = 10;
  old->insides = {{0, "camera", {}}, {1, "camera", {}}};
  old->insides[1].inside.name = 7;   // its furniture was not read
  const std::vector<WorldPlace> places = {{0, false, 0, old}};
  const RoomsWanted wanted = RoomsAt(places, 300, 60);
  CHECK(wanted.lamps.empty() && wanted.insides.empty() && LampsIn(places).empty() && tree.size() == 0 && film.Film(wanted.lamps, &tree).empty());
}

void TablesThatCannotBe() {
  std::vector<uint8_t> bytes(100 * kLampPlaceBytes, 0xCD);
  LampTree tree;
  CHECK(!tree.Places(bytes.data(), 2) && !tree.Kinds(bytes.data(), 0));
  Game game;
  game.places[0].in = 1;   // in each other
  CHECK(game.Tree({kLobbyCeiling}).size() == 1);
  std::vector<uint8_t> lamps(20 * kLampBytes, 0x7F);
  LampTree odd;
  odd.Want({kLobbyCeiling});
  CHECK(!odd.Lamps(lamps.data(), 20));
}

InsideSeen Inside(uint64_t name, std::vector<uint32_t> sets) {
  InsideSeen one;
  one.name = name;
  one.sets = std::move(sets);
  one.furniture_read = true;
  return one;
}

// What counts at a frame, and as long as it is said to: two recordings one after the other, and a take over the second.
void AtAFrame() {
  auto first = std::make_shared<PlaceRecord>(), second = std::make_shared<PlaceRecord>(), take = std::make_shared<PlaceRecord>();
  first->seconds = 10;
  first->lamps = {{1, {kLobbyCeiling, 0}}, {6, {kLobbyCeiling, kGroupOff}}, {6, {kBankScreens, kGroupOff}}};
  first->insides = {{0, "camera", Inside(1, {7, 9})}, {8, "Lucia", Inside(1, {7})}, {9, "Lucia", {}}};
  second->seconds = 5;
  second->lamps = {{0, {kLobbyCeiling, kGroupOff}}};
  take->seconds = 1;
  take->lamps = {{0.5, {kLobbyCeiling, 0}}};
  take->insides = {{0, "camera", Inside(2, {})}};
  const std::vector<WorldPlace> places = {{0, false, 0, first}, {0, false, 900, second}, {5, true, 1000, take}};
  const auto lamp = [&](int frame, uint64_t key) { return RoomsAt(places, frame, 60).lamps.at(key); };
  CHECK(lamp(-50, kLobbyCeiling) && lamp(0, kLobbyCeiling) && lamp(359, kLobbyCeiling) && !lamp(360, kLobbyCeiling) && !lamp(700, kLobbyCeiling));
  CHECK(!lamp(0, kBankScreens) && !lamp(2000, kBankScreens));   // it was first seen as it went out: as far as anybody knows it was before
  CHECK(!lamp(950, kLobbyCeiling) && lamp(1000, kLobbyCeiling) && lamp(1060, kLobbyCeiling) && !lamp(1061, kLobbyCeiling));
  const auto sets = [&](int frame) { return RoomsAt(places, frame, 60).insides.at(0).sets; };
  CHECK(RoomsAt(places, 0, 60).insides.size() == 2 && sets(0) == std::vector<uint32_t>({7, 9}) && sets(479) == std::vector<uint32_t>({7, 9}));
  CHECK(sets(480) == std::vector<uint32_t>{7} && sets(1500) == std::vector<uint32_t>{7});
  // As long as it holds it is the same, frame for frame.
  const auto same = [](const RoomsWanted& a, const RoomsWanted& b) {
    return a.lamps == b.lamps && std::equal(a.insides.begin(), a.insides.end(), b.insides.begin(), b.insides.end(), [](const InsideSeen& x, const InsideSeen& y) { return x.name == y.name && x.sets == y.sets; });
  };
  RoomsWanted held;
  CHECK(!held.Holds(0));
  int turns = 0;
  for (int frame = -100; frame < 1400; ++frame) {
    const RoomsWanted now = RoomsAt(places, frame, 60);
    CHECK(now.Holds(frame));
    if (!held.Holds(frame)) held = now, ++turns;
    CHECK(same(held, now));
  }
  CHECK(turns > 3 && turns < 15);
  CHECK(LampsIn(places) == std::vector<uint64_t>({kBankScreens, kLobbyCeiling}) || LampsIn(places) == std::vector<uint64_t>({kLobbyCeiling, kBankScreens}));
}

// The furniture: put in and taken out as recorded, and given back with how it was put in.
void Furniture() {
  std::vector<FurnitureOn> room = {{7, 2, true}, {8, 1, true}, {20, 0, false}};
  const auto tell = [&](const std::vector<FurnitureTold>& calls) {
    for (const FurnitureTold& one : calls) {
      CHECK(one.inside == 5);
      room.erase(std::remove_if(room.begin(), room.end(), [&](const FurnitureOn& had) { return had.set == one.set; }), room.end());
      if (one.on) room.push_back({one.set, one.how, true});
    }
  };
  const auto is = [&](std::vector<std::pair<uint32_t, int>> wanted) {
    std::vector<std::pair<uint32_t, int>> are;
    for (const FurnitureOn& one : room) are.emplace_back(one.set, one.how);
    std::sort(are.begin(), are.end());
    return are == wanted;
  };
  FilmFurniture film;
  tell(film.Film(5, true, room, {7, 9}));
  CHECK(is({{7, 2}, {9, 0}, {20, 0}}));   // 20 could not be put in again as it is: it stays
  CHECK(film.Film(5, true, room, {7, 9}).empty() && film.held().size() == 2 && film.insides() == std::vector<int>{5});
  tell(film.Film(5, true, room, {8}));          // a change in the recording
  CHECK(is({{8, 1}, {20, 0}}));
  tell(film.Back(5, room));
  CHECK(is({{7, 2}, {8, 1}, {20, 0}}) && film.Back(5, room).empty() && film.held().empty());

  // One the game refuses is asked for a few times and then no more, and not given back.
  size_t asked = 0;
  for (int i = 0; i < 20; ++i) asked += film.Film(5, true, room, {7, 8, 30}).size();
  CHECK(asked == FilmFurniture::kTries && film.Back(5, room).empty() && film.held().empty());

  // The next plugin puts back what is still as the first had it, and an inside that went takes its own along.
  tell(film.Film(5, true, room, {7, 9}));
  FilmFurniture next;
  for (const auto& [which, held] : film.held()) next.Left(which.first, which.second, held.was, held.how);
  CHECK(next.insides(true) == std::vector<int>{5});
  tell(next.Back(5, room));
  CHECK(is({{7, 2}, {8, 1}, {20, 0}}) && next.Back(5, room).empty() && next.held().empty());
  tell(film.Film(5, true, room, {9}));
  film.Gone(4);
  CHECK(!film.held().empty());
  film.Gone(5);
  CHECK(film.held().empty() && film.insides().empty());
}

// The game puts an inside's own set to those that are on only as it builds it: until then the film does not take it for missing, nor
// put it in and out again as its own. What was built goes when nobody is near, and the list stays: what is given back then is right.
void NotBuiltYet() {
  constexpr uint32_t kOwn = 7, kOther = 9;
  std::vector<FurnitureOn> on;
  bool built = false;
  const auto tell = [&](const std::vector<FurnitureTold>& calls) {
    for (const FurnitureTold& one : calls) {
      on.erase(std::remove_if(on.begin(), on.end(), [&](const FurnitureOn& had) { return had.set == one.set; }), on.end());
      if (one.on) on.push_back({one.set, one.how, true});
    }
    return calls.size();
  };
  const auto build = [&] {
    built = true;
    if (std::none_of(on.begin(), on.end(), [&](const FurnitureOn& one) { return one.set == kOwn; })) on.push_back({kOwn, 0, true});
  };
  FilmFurniture film;
  CHECK(tell(film.Film(5, built, on, {kOwn, kOther})) == 0 && film.held().empty() && on.empty());
  build();
  CHECK(tell(film.Film(5, built, on, {kOwn, kOther})) == 1 && film.held().size() == 1 && on.size() == 2);
  built = false;
  CHECK(tell(film.Film(5, built, on, {})) == 0);
  CHECK(tell(film.Back(5, on)) == 1 && tell(film.Back(5, on)) == 0 && film.held().empty());
  CHECK(on.size() == 1 && on[0].set == kOwn);
}

// The game keeps a set it is told to take out, without a word, for as long as it likes.
void TheGameKeepsOne() {
  std::vector<FurnitureOn> on;
  bool keeps = false;
  const auto tell = [&](const std::vector<FurnitureTold>& calls) {
    for (const FurnitureTold& one : calls) {
      if (one.on) on.push_back({one.set, one.how, true});
      else if (!keeps) on.erase(std::remove_if(on.begin(), on.end(), [&](const FurnitureOn& had) { return had.set == one.set; }), on.end());
    }
    return calls.size();
  };
  for (const bool in_the_film_too : {false, true}) {
    keeps = false;
    on.clear();
    FilmFurniture film;
    CHECK(tell(film.Film(5, true, on, {30})) == 1 && on.size() == 1 && film.insides(true).empty());
    keeps = true;
    // A change in the recording takes it out again.
    size_t asked = 0;
    for (int i = 0; in_the_film_too && i < 20; ++i) asked += tell(film.Film(5, true, on, {}));
    CHECK(asked == (in_the_film_too ? FilmFurniture::kTries : 0) && film.held().size() == 1);
    for (int i = 0; i < 20; ++i) CHECK(tell(film.Back(5, on)) == 1);
    CHECK(on.size() == 1 && film.held().size() == 1 && film.insides(true) == std::vector<int>{5} && !film.held().begin()->second.was);
    // Another film wants it, and then not any more.
    CHECK(tell(film.Film(5, true, on, {30})) == 0 && film.insides(true).empty() && film.held().size() == 1);
    keeps = false;
    CHECK(tell(film.Back(5, on)) == 1 && tell(film.Back(5, on)) == 0 && on.empty() && film.held().empty());
  }
}

}  // namespace

int main() {
  TheBankIsLitAndDarkAgain();
  PlacesInPlaces();
  SomeOnAndSomeOff();
  TheGameSwitchesThemToo();
  SwitchedWhileTheyAreRead();
  ThroughTheNextPlugin();
  AFilmWithoutTheRecord();
  TablesThatCannotBe();
  AtAFrame();
  Furniture();
  NotBuiltYet();
  TheGameKeepsOne();
  return test::Finish("film_rooms_tests");
}
