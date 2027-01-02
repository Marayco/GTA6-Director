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
  CHECK(wanted.lamps.empty() && wanted.insides.empty() && !wanted.has_timecycle && wanted.lamp_presets.empty() &&
        LampsIn(places).empty() && tree.size() == 0 && film.Film(wanted.lamps, &tree).empty());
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

void MapGroupsAsRecorded() {
  constexpr uint64_t kBarricade = 0xA38F943FD77DB1C4ull, kHeistVault = 0x3967B9F248BA17B7ull, kCity = 0x1111222233334444ull;
  auto rec = std::make_shared<PlaceRecord>();
  rec->seconds = 10.0;
  rec->on = {{kCity, 0}};
  rec->changes = {{5.0, {kHeistVault, 0}}};
  WorldPlace wp;
  wp.from = 0;
  wp.kept = rec;
  const std::vector<WorldPlace> places = {wp};

  const RoomsWanted before = RoomsAt(places, 60, 30);
  CHECK(before.has_map_groups && before.map_groups_on == std::vector<uint64_t>{kCity} && before.Holds(60) && !before.Holds(150));
  const RoomsWanted after = RoomsAt(places, 150, 30);
  CHECK(after.has_map_groups && after.map_groups_on.size() == 2 && after.Holds(150));

  // Game is now post-heist: City ON, Barricade ON, HeistVault OFF.
  std::vector<MapGroup> game = {{kCity, 0}, {kBarricade, 0}, {kHeistVault, kGroupOff}};
  const auto apply = [&](const std::vector<MapGroupTold>& calls) {
    for (const MapGroupTold& c : calls) {
      for (MapGroup& g : game) {
        if (g.key == c.key) g.state = c.on ? uint8_t{0} : kGroupOff;
      }
    }
    return calls.size();
  };
  FilmMapGroups film;
  // Frame 60: Barricade goes OFF, City stays ON, HeistVault stays OFF.
  CHECK(apply(film.Film(before.has_map_groups, before.map_groups_on, game)) == 1);
  CHECK(game[0].on() && !game[1].on() && !game[2].on() && film.held().size() == 1);
  CHECK(apply(film.Film(before.has_map_groups, before.map_groups_on, game)) == 0);
  // Frame 150: HeistVault goes ON.
  CHECK(apply(film.Film(after.has_map_groups, after.map_groups_on, game)) == 1);
  CHECK(game[0].on() && !game[1].on() && game[2].on() && film.held().size() == 2);
  // What is in the way is told first, then what the recording saw switched, then the rest.
  CHECK(after.map_groups_changed == std::vector<uint64_t>{kHeistVault} && before.map_groups_changed == after.map_groups_changed);
  std::vector<MapGroupTold> calls = {{kCity, true}, {kBarricade, false}, {kHeistVault, true}};
  TellFirst(&calls, after.map_groups_changed);
  CHECK(calls[0].key == kBarricade && calls[1].key == kHeistVault && calls[2].key == kCity);
  // Closing the film restores both Barricade (ON) and HeistVault (OFF).
  CHECK(apply(film.Back(game)) == 2);
  CHECK(apply(film.Back(game)) == 0);
  CHECK(game[0].on() && game[1].on() && !game[2].on() && film.held().empty());
}

// The bank as in test5 of the testers' heist: its broken entrance was loaded and hidden from the first second, beside the whole one,
// and was seen from 37.2 s on. The shut vault of heist1 the same: the open one was in, unseen, for 28 seconds.
void AGroupThatIsKeptHiddenIsNotSeen() {
  constexpr uint64_t kWhole = 0xA38F943FD77DB1C4ull, kBroken = 0x313613C421065DEFull, kGlass = 0xF0A740F525152803ull;
  auto rec = std::make_shared<PlaceRecord>();
  rec->seconds = 60.0;
  rec->on = {{kBroken, kGroupHidden}, {kWhole, 1}};
  rec->changes = {{20.0, {kGlass, kGroupHidden}}, {37.0, {kBroken, 1}}, {37.0, {kWhole, kGroupOff}}, {37.0, {kGlass, 1}}, {38.0, {kBroken, 0}}, {38.0, {kGlass, 0}}};
  WorldPlace wp;
  wp.from = 0;
  wp.kept = rec;
  const std::vector<WorldPlace> places = {wp};
  for (const int second : {1, 25, 36}) CHECK(RoomsAt(places, second * 30, 30).map_groups_on == std::vector<uint64_t>{kWhole});
  for (const int second : {37, 38, 50}) CHECK(RoomsAt(places, second * 30, 30).map_groups_on == (std::vector<uint64_t>{kBroken, kGlass}));
  // A game that is itself about to swap them has the broken one loaded, and it is to be seen: it is asked for.
  const std::vector<MapGroup> game = {{kBroken, kGroupHidden}, {kWhole, 1}};
  FilmMapGroups film;
  CHECK(film.Film(true, {kWhole}, game).empty() && film.held().empty());
  const std::vector<MapGroupTold> calls = film.Film(true, {kBroken}, game);
  CHECK(calls.size() == 2 && film.held().size() == 2 && !film.held().at(kBroken).was && film.held().at(kWhole).was);
}

// Of a hundred groups that are not as recorded, only those of the scene are switched; the others stay as the game has them.
void OnlyTheScenesMapGroups() {
  const std::vector<MapGroup> now = {{1, 0}, {2, 0}, {3, kGroupOff}, {4, kGroupOff}, {5, 0}, {0, 0}};
  const std::vector<uint64_t> wanted = {1, 3, 4, 6};   // to go: 2 and 5; to come: 3, 4 and 6, which the table has not
  std::vector<uint64_t> asked;
  const auto scene = [&](uint64_t key) { asked.push_back(key); return key == 2 || key == 3; };
  CHECK(OfTheScene(wanted, now, scene) == (std::vector<uint64_t>{1, 3, 5}));
  std::sort(asked.begin(), asked.end());
  CHECK(asked == (std::vector<uint64_t>{2, 3, 4, 5, 6}));   // not the one that is as recorded
  FilmMapGroups film;
  const std::vector<MapGroupTold> calls = film.Film(true, OfTheScene(wanted, now, scene), now);
  CHECK(calls.size() == 2 && film.held().size() == 2 && film.held().count(2) && film.held().count(3));
  CHECK(OfTheScene(wanted, now, [](uint64_t) { return true; }) == wanted);
  CHECK(OfTheScene({}, now, [](uint64_t) { return false; }) == (std::vector<uint64_t>{1, 2, 5}));

  const std::vector<PieceBox> boxes = {{{100, 0, 0}, {10, 10, 10}}, {{0, 500, 0}, {1, 1, 1}}};
  const float here[3] = {0, 0, 0}, in_it[3] = {105, 5, -5}, corner[3] = {113, 14, 0};
  CHECK(AnyWithin(boxes, here, 91) && !AnyWithin(boxes, here, 89) && AnyWithin(boxes, in_it, 0));
  CHECK(AnyWithin(boxes, corner, 5.01f) && !AnyWithin(boxes, corner, 4.9f) && !AnyWithin({}, here, 1e6f));

  // Tall skyline structures (e.g. cell towers at 210..520 m with half_z = 17 m) are included by AnyWithinHorizon
  // while low street-level groups far away remain excluded.
  const std::vector<PieceBox> tall_tower = {{{-737.8f, -421.3f, 65.7f}, {4.0f, 4.0f, 17.0f}}};
  const std::vector<PieceBox> far_street = {{{-737.8f, -421.3f, 5.0f}, {10.0f, 10.0f, 3.0f}}};
  const float cam[3] = {-796.8f, 92.2f, 4.0f};   // ~517 m from tower
  CHECK(!AnyWithin(tall_tower, cam, 200.0f));
  CHECK(AnyWithinHorizon(tall_tower, cam, 200.0f, 8.0f, 1200.0f));
  CHECK(!AnyWithinHorizon(far_street, cam, 200.0f, 8.0f, 1200.0f));
  CHECK(AnyWithinHorizon(far_street, cam, 650.0f, 8.0f, 1200.0f));
}

void PreloadAndDestructionSwaps() {
  constexpr uint64_t kIntact = 0x14E1838367780F4Eull, kBoom = 0x837895FB0197BD25ull, kRubble = 0xCA7C2C69D8DA8C26ull;
  auto rec = std::make_shared<PlaceRecord>();
  rec->seconds = 120.0;
  rec->on = {{kIntact, 0}};
  rec->changes = {
      {57.0, {kIntact, 1}},
      {57.0, {kBoom, kGroupHidden}},
      {57.0, {kRubble, kGroupHidden}},
      {84.8, {kIntact, kGroupOff}},
      {84.8, {kBoom, 1}},
      {84.8, {kRubble, kGroupOff}},
      {87.9, {kBoom, kGroupOff}},
      {87.9, {kRubble, 0}},
  };
  WorldPlace wp;
  wp.from = 0;
  wp.kept = rec;
  const std::vector<WorldPlace> places = {wp};

  // Preload list includes state=2 groups while hidden, plus upcoming swaps within kMapGroupPreloadAhead.
  const RoomsWanted early = RoomsAt(places, 10 * 60, 60);
  CHECK(early.map_groups_on == std::vector<uint64_t>{kIntact} && early.map_groups_preload.empty());
  const RoomsWanted mid = RoomsAt(places, 60 * 60, 60);
  CHECK(mid.map_groups_on == std::vector<uint64_t>{kIntact});
  CHECK(std::binary_search(mid.map_groups_preload.begin(), mid.map_groups_preload.end(), kBoom));
  CHECK(std::binary_search(mid.map_groups_preload.begin(), mid.map_groups_preload.end(), kRubble));
  const RoomsWanted during = RoomsAt(places, 85 * 60, 60);
  CHECK(during.map_groups_on == std::vector<uint64_t>{kBoom});
  CHECK(!std::binary_search(during.map_groups_preload.begin(), during.map_groups_preload.end(), kBoom));
  CHECK(std::binary_search(during.map_groups_preload.begin(), during.map_groups_preload.end(), kRubble));
  const RoomsWanted after = RoomsAt(places, 90 * 60, 60);
  CHECK(after.map_groups_on == std::vector<uint64_t>{kRubble} && after.map_groups_preload.empty());

  // DestructionSwapsIn detects transient state=1 -> state=3 swaps paired with rubble state=0.
  const std::vector<DestructionSwap> swaps = DestructionSwapsIn(places, 60);
  CHECK(swaps.size() == 1);
  CHECK(swaps[0].group == kBoom && swaps[0].start_frame == 5088 && swaps[0].end_frame == 5274);

  // CollapseFracturePose is deterministic, leaves root bone 0 at rest, drops high bones downward as u increases, and stays finite.
  std::vector<RestBone> rest(16);
  std::vector<int16_t> parents(16, 0);
  parents[0] = -1;
  for (size_t i = 0; i < rest.size(); ++i) {
    rest[i].turn[3] = 1.0f;
    rest[i].size[0] = rest[i].size[1] = rest[i].size[2] = 1.0f;
    rest[i].place[2] = static_cast<float>(i) * 2.0f;
  }
  std::vector<BodyBone> p0, p50, p95, p50_again;
  CollapseFracturePose(rest.data(), parents.data(), rest.size(), 0.0f, kBoom, 30.0f, &p0);
  CollapseFracturePose(rest.data(), parents.data(), rest.size(), 0.5f, kBoom, 30.0f, &p50);
  CollapseFracturePose(rest.data(), parents.data(), rest.size(), 0.5f, kBoom, 30.0f, &p50_again);
  CollapseFracturePose(rest.data(), parents.data(), rest.size(), 0.95f, kBoom, 30.0f, &p95);
  CHECK(p0.size() == 16 && p0[0].place_is == BodyIs::Rest && p50[0].place_is == BodyIs::Rest);
  CHECK(p50[15].place_is == BodyIs::Value && p50[15].place[2] < rest[15].place[2]);
  CHECK(p95[15].place[2] < p50[15].place[2] && p95[15].place[2] >= -1.81f);
  CHECK(p50[15].place[2] == p50_again[15].place[2] && p50[15].turn[0] == p50_again[15].turn[0]);
}

// A group absent from the game's table is OFF (core/place_state.h): Film turns wanted absent groups ON, and Back
// restores groups that disappeared from the table while turned OFF.
void MapGroupsAbsentFromTable() {
  constexpr uint64_t kCity = 0x1111222233334444ull, kWasOn = 0x2222333344445555ull, kAbsentWanted = 0x3333444455556666ull,
                     kRefused = 0x4444555566667777ull;
  // The game's table only holds ON groups: turning one OFF removes it from the table.
  std::vector<MapGroup> game = {{kCity, 0}, {kWasOn, 0}};
  const auto has_on = [&](uint64_t key) {
    return std::any_of(game.begin(), game.end(), [&](const MapGroup& g) { return g.key == key && g.on(); });
  };
  const auto apply = [&](const std::vector<MapGroupTold>& calls) {
    for (const MapGroupTold& c : calls) {
      game.erase(std::remove_if(game.begin(), game.end(), [&](const MapGroup& g) { return g.key == c.key; }), game.end());
      if (c.on) game.push_back({c.key, 0});
    }
    return calls;
  };

  FilmMapGroups film;
  // kAbsentWanted is NOT in `game`, kWasOn is ON in `game` and not wanted; also pass unsorted wanted_on with a 0 entry.
  const std::vector<MapGroupTold> first = apply(film.Film(true, {kAbsentWanted, 0, kCity}, game));
  CHECK(first.size() == 2 && first[0].key == kWasOn && !first[0].on && first[1].key == kAbsentWanted && first[1].on);
  CHECK(has_on(kCity) && !has_on(kWasOn) && has_on(kAbsentWanted));
  CHECK(film.held().size() == 2 && film.held().count(kWasOn) && film.held().at(kWasOn).was &&
        film.held().count(kAbsentWanted) && !film.held().at(kAbsentWanted).was);
  // Steady state: nothing more told, both remain held even though kWasOn is absent from `game`.
  CHECK(film.Film(true, {kCity, kAbsentWanted}, game).empty() && film.held().size() == 2);

  // Back must turn kWasOn back ON (even though it disappeared from `game`) and turn kAbsentWanted back OFF.
  const std::vector<MapGroupTold> back = apply(film.Back(game));
  CHECK(back.size() == 2 && back[0].key == kWasOn && back[0].on && back[1].key == kAbsentWanted && !back[1].on);
  CHECK(has_on(kCity) && has_on(kWasOn) && !has_on(kAbsentWanted));
  CHECK(film.Back(game).empty() && film.held().empty());

  // Turning an absent-initially group ON then back OFF mid-film releases it from held_ once removed from `game`.
  CHECK(apply(film.Film(true, {kCity, kWasOn, kAbsentWanted}, game)).size() == 1 && has_on(kAbsentWanted));
  CHECK(apply(film.Film(true, {kCity, kWasOn}, game)).size() == 1 && !has_on(kAbsentWanted));
  CHECK(film.Film(true, {kCity, kWasOn}, game).empty() && film.held().empty());

  // An absent wanted group that the game refuses stops after kTries and is cleaned up on Back.
  size_t refused_calls = 0;
  for (int i = 0; i < 10; ++i) refused_calls += film.Film(true, {kCity, kWasOn, kRefused}, game).size();
  CHECK(refused_calls == FilmMapGroups::kTries && film.held().size() == 1);
  CHECK(film.Back(game).empty() && film.held().empty());

  // Plugin reload: a group left OFF and absent from `game` with was == true is still restored by Back.
  game = {{kCity, 0}};
  FilmMapGroups next;
  next.Left(kWasOn, true, false);
  const std::vector<MapGroupTold> restored = apply(next.Back(game));
  CHECK(restored.size() == 1 && restored[0].key == kWasOn && restored[0].on && has_on(kWasOn));
  CHECK(next.Back(game).empty() && next.held().empty());
}

void TimecycleAsRecorded() {
  constexpr uint32_t kRed = 0xAA001122u, kBlue = 0xBB003344u, kAlarm = 0xCC005566u, kPost = 0xDD007788u, kBad = 0xEE0099AAu;
  auto first = std::make_shared<PlaceRecord>(), second = std::make_shared<PlaceRecord>(), take = std::make_shared<PlaceRecord>();
  first->seconds = 10.0;
  first->timecycles = {{0.0, 0, 1.0f}, {2.0, kRed, 0.8f}, {5.0, kRed, 0.4f}, {8.0, 0, 1.0f}};
  second->seconds = 5.0;
  second->timecycles = {{0.0, kBlue, 1.0f}};
  take->seconds = 1.0;
  take->timecycles = {{0.0, kAlarm, 0.6f}};
  const std::vector<WorldPlace> places = {{0, false, 0, first}, {0, false, 900, second}, {5, true, 1000, take}};

  const auto same = [](const RoomsWanted& a, const RoomsWanted& b) {
    return a.has_timecycle == b.has_timecycle && a.timecycle_hash == b.timecycle_hash && a.timecycle_strength == b.timecycle_strength;
  };
  RoomsWanted held;
  int turns = 0;
  for (int frame = -100; frame < 1400; ++frame) {
    const RoomsWanted now = RoomsAt(places, frame, 60);
    CHECK(now.Holds(frame) && now.has_timecycle);
    if (!held.Holds(frame)) held = now, ++turns;
    CHECK(same(held, now));
  }
  CHECK(turns >= 6 && turns < 20);
  CHECK(RoomsAt(places, 0, 60).timecycle_hash == 0);
  CHECK(RoomsAt(places, 119, 60).timecycle_hash == 0);
  CHECK(RoomsAt(places, 120, 60).timecycle_hash == kRed && RoomsAt(places, 120, 60).timecycle_strength == 0.8f);
  CHECK(RoomsAt(places, 300, 60).timecycle_hash == kRed && RoomsAt(places, 300, 60).timecycle_strength == 0.4f);
  CHECK(RoomsAt(places, 480, 60).timecycle_hash == 0);
  CHECK(RoomsAt(places, 950, 60).timecycle_hash == kBlue);
  CHECK(RoomsAt(places, 1030, 60).timecycle_hash == kAlarm && RoomsAt(places, 1030, 60).timecycle_strength == 0.6f);
  CHECK(RoomsAt(places, 1061, 60).timecycle_hash == kBlue);

  // State machine: starting with no modifier in game.
  uint32_t game_hash = 0;
  float game_strength = 1.0f;
  const auto apply = [&](const TimecycleTold& cmd) {
    if (cmd.action == TimecycleTold::Action::Set) {
      game_hash = cmd.hash;
      game_strength = cmd.strength;
    } else if (cmd.action == TimecycleTold::Action::Clear) {
      game_hash = 0;
      game_strength = 1.0f;
    }
    return cmd.action;
  };

  FilmTimecycle tc;
  CHECK(apply(tc.Film(false, kRed, 0.8f, game_hash, game_strength)) == TimecycleTold::Action::None && !tc.held());
  CHECK(apply(tc.Film(true, 0, 1.0f, game_hash, game_strength)) == TimecycleTold::Action::None && !tc.held());
  CHECK(apply(tc.Film(true, kRed, 0.8f, game_hash, game_strength)) == TimecycleTold::Action::Set);
  CHECK(game_hash == kRed && game_strength == 0.8f && tc.held() && tc.was_hash() == 0);
  CHECK(apply(tc.Film(true, kRed, 0.8f, game_hash, game_strength)) == TimecycleTold::Action::None && tc.held());
  CHECK(apply(tc.Film(true, kRed, 0.4f, game_hash, game_strength)) == TimecycleTold::Action::Set);
  CHECK(game_hash == kRed && game_strength == 0.4f && tc.held());
  // Mid-film clear returns to pre-film 0 -> releases hold on confirmation.
  CHECK(apply(tc.Film(true, 0, 1.0f, game_hash, game_strength)) == TimecycleTold::Action::Clear);
  CHECK(game_hash == 0 && apply(tc.Film(true, 0, 1.0f, game_hash, game_strength)) == TimecycleTold::Action::None && !tc.held());

  // Set again, then Back() restores cleanly to 0.
  CHECK(apply(tc.Film(true, kBlue, 0.7f, game_hash, game_strength)) == TimecycleTold::Action::Set && tc.held());
  CHECK(apply(tc.Back(game_hash, game_strength)) == TimecycleTold::Action::Clear && game_hash == 0);
  CHECK(apply(tc.Back(game_hash, game_strength)) == TimecycleTold::Action::None && !tc.held());

  // Game already has a post-robbery modifier active; pre-robbery recording clears it, Back() restores original hash & strength.
  game_hash = kPost;
  game_strength = 0.9f;
  CHECK(apply(tc.Film(true, 0, 1.0f, game_hash, game_strength)) == TimecycleTold::Action::Clear);
  CHECK(game_hash == 0 && tc.held() && tc.was_hash() == kPost && tc.was_strength() == 0.9f);
  CHECK(apply(tc.Back(game_hash, game_strength)) == TimecycleTold::Action::Set);
  CHECK(game_hash == kPost && game_strength == 0.9f);
  CHECK(apply(tc.Back(game_hash, game_strength)) == TimecycleTold::Action::None && !tc.held());

  // Refused modifier stops after kTries and releases cleanly on Back().
  int tries = 0;
  for (int i = 0; i < 10; ++i) {
    if (tc.Film(true, kBad, 1.0f, game_hash, game_strength).action != TimecycleTold::Action::None) ++tries;
  }
  CHECK(tries == FilmTimecycle::kTries && tc.held());
  CHECK(tc.Back(game_hash, game_strength).action == TimecycleTold::Action::None && !tc.held());

  // Plugin reload handoff via Left().
  game_hash = kAlarm;
  game_strength = 0.6f;
  FilmTimecycle next;
  next.Left(kPost, 0.9f, kAlarm, 0.6f);
  CHECK(apply(next.Back(game_hash, game_strength)) == TimecycleTold::Action::Set);
  CHECK(game_hash == kPost && game_strength == 0.9f);
  CHECK(apply(next.Back(game_hash, game_strength)) == TimecycleTold::Action::None && !next.held());
}

void LampPresetsAsRecorded() {
  constexpr uint32_t kAlarm = 0x11110001u, kMonitor = 0x22220002u, kOther = 0x33330003u;
  constexpr uint32_t kRed = 0xAA01u, kBlue = 0xAA02u, kOrig = 0xAA03u, kDark = 0xBB01u, kOtherPreset = 0xCC01u, kBad = 0xDD01u;

  auto first = std::make_shared<PlaceRecord>(), take = std::make_shared<PlaceRecord>();
  first->seconds = 10.0;
  first->lamp_presets = {{0.0, kAlarm, 0}, {0.0, kMonitor, kDark}, {3.0, kAlarm, kRed}, {7.0, kAlarm, 0}};
  take->seconds = 2.0;
  take->lamp_presets = {{0.0, kAlarm, kBlue}};
  const std::vector<WorldPlace> places = {{0, false, 0, first}, {5, true, 300, take}};

  RoomsWanted held;
  int turns = 0;
  for (int frame = -60; frame < 700; ++frame) {
    const RoomsWanted now = RoomsAt(places, frame, 60);
    CHECK(now.Holds(frame));
    if (!held.Holds(frame)) held = now, ++turns;
    CHECK(held.lamp_presets == now.lamp_presets);
  }
  CHECK(turns >= 4 && turns < 15);
  CHECK(RoomsAt(places, 0, 60).lamp_presets.at(kAlarm) == 0 && RoomsAt(places, 0, 60).lamp_presets.at(kMonitor) == kDark);
  CHECK(RoomsAt(places, 180, 60).lamp_presets.at(kAlarm) == kRed);
  CHECK(RoomsAt(places, 350, 60).lamp_presets.at(kAlarm) == kBlue);
  CHECK(RoomsAt(places, 421, 60).lamp_presets.at(kAlarm) == 0);

  // Simulated game lamp presets: kOther is unrelated and must never be touched.
  std::map<uint32_t, uint32_t> game = {{kOther, kOtherPreset}};
  const auto apply = [&](const std::vector<LampPresetTold>& calls) {
    for (const LampPresetTold& c : calls) {
      if (c.clear) game.erase(c.target);
      else game[c.target] = c.preset;
    }
    return calls;
  };

  FilmLampPresets lp;
  // Frame 180: sets kAlarm -> kRed and kMonitor -> kDark.
  const auto c1 = apply(lp.Film({{kAlarm, kRed}, {kMonitor, kDark}}, game));
  CHECK(c1.size() == 2 && !c1[0].clear && !c1[1].clear && game[kAlarm] == kRed && game[kMonitor] == kDark && game[kOther] == kOtherPreset);
  CHECK(lp.Film({{kAlarm, kRed}, {kMonitor, kDark}}, game).empty() && lp.held().size() == 2);
  // Frame 421: kAlarm returns to 0 (matches was == 0) -> cleared and released from held_.
  const auto c2 = apply(lp.Film({{kAlarm, 0}, {kMonitor, kDark}}, game));
  CHECK(c2.size() == 1 && c2[0].target == kAlarm && c2[0].clear && game.count(kAlarm) == 0);
  CHECK(lp.Film({{kAlarm, 0}, {kMonitor, kDark}}, game).empty() && lp.held().size() == 1);
  // Back(): clears kMonitor (was == 0) via clear=true, leaves kOther intact.
  const auto b1 = apply(lp.Back(game));
  CHECK(b1.size() == 1 && b1[0].target == kMonitor && b1[0].clear && game.count(kMonitor) == 0 && game[kOther] == kOtherPreset);
  CHECK(lp.Back(game).empty() && lp.held().empty());

  // Pre-existing preset in game: recording clears it (preset 0), then switches it, then Back() restores kOrig with clear=false!
  game[kAlarm] = kOrig;
  const auto c3 = apply(lp.Film({{kAlarm, 0}}, game));
  CHECK(c3.size() == 1 && c3[0].target == kAlarm && c3[0].clear && game.count(kAlarm) == 0 && lp.held().at(kAlarm).was == kOrig);
  const auto c4 = apply(lp.Film({{kAlarm, kRed}}, game));
  CHECK(c4.size() == 1 && c4[0].target == kAlarm && !c4[0].clear && c4[0].preset == kRed && game[kAlarm] == kRed);
  const auto b2 = apply(lp.Back(game));
  CHECK(b2.size() == 1 && b2[0].target == kAlarm && !b2[0].clear && b2[0].preset == kOrig && game[kAlarm] == kOrig);
  CHECK(lp.Back(game).empty() && lp.held().empty());

  // Refused preset stops after kTries and cleans up on Back().
  size_t refused = 0;
  for (int i = 0; i < 10; ++i) refused += lp.Film({{kMonitor, kBad}}, game).size();
  CHECK(refused == FilmLampPresets::kTries && lp.held().size() == 1);
  CHECK(lp.Back(game).empty() && lp.held().empty());

  // Plugin reload handoff via Left().
  game[kAlarm] = kRed;
  FilmLampPresets next;
  next.Left(kAlarm, kOrig, kRed);
  const auto b3 = apply(next.Back(game));
  CHECK(b3.size() == 1 && b3[0].target == kAlarm && !b3[0].clear && b3[0].preset == kOrig && game[kAlarm] == kOrig);
  CHECK(next.Back(game).empty() && next.held().empty());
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
  MapGroupsAsRecorded();
  AGroupThatIsKeptHiddenIsNotSeen();
  OnlyTheScenesMapGroups();
  PreloadAndDestructionSwaps();
  MapGroupsAbsentFromTable();
  TimecycleAsRecorded();
  LampPresetsAsRecorded();
  return test::Finish("film_rooms_tests");
}
