// How the insides of buildings were switched while a film was recorded: the game's table of the groups of map pieces, what a
// recorder keeps of two looks at it, how it goes along with the film's takes, and what is said of it against the game as it is now.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/film_io.h"
#include "core/place_state.h"
#include "core/recorded_sky.h"
#include "core/recording.h"
#include "core/table_looks.h"
#include "core/trim.h"
#include "core/world_doors.h"

using namespace gta6d;

namespace {

constexpr int kFps = 60;

template <typename T>
void Put(std::vector<uint8_t>* table, size_t at, T value) {
  std::memcpy(table->data() + at, &value, sizeof value);
}

// A table as the game makes one: each group goes into the first free place from its key's own block on.
std::vector<uint8_t> TableOf(uint32_t blocks, const std::vector<MapGroup>& groups) {
  std::vector<uint8_t> table(blocks * kGroupBlockBytes);
  for (uint32_t block = 0; block < blocks; ++block) std::memset(table.data() + block * kGroupBlockBytes, 0x80, 16);
  for (const MapGroup& group : groups) {
    const uint32_t low = static_cast<uint32_t>(group.key);
    for (uint32_t block = (low >> 7) & (blocks - 1);; block = (block + 1) & (blocks - 1)) {
      const size_t from = block * kGroupBlockBytes;
      size_t i = 0;
      while (i < 16 && !(table[from + i] & 0x80)) ++i;
      if (i == 16) continue;
      table[from + i] = static_cast<uint8_t>(low & 0x7F);
      Put(&table, from + i * 0x20 + 0x10, group.key);
      Put(&table, from + i * 0x20 + 0x1C, static_cast<uint32_t>(group.key % 5 + 1));
      Put(&table, from + i * 0x20 + 0x20, uint64_t{0x10000} + group.key);
      table[from + i * 0x20 + 0x28] = group.state;
      break;
    }
  }
  return table;
}
std::vector<MapGroup> Look(uint32_t blocks, const std::vector<MapGroup>& groups) {
  std::vector<MapGroup> places;
  CHECK(MapGroupsOf(TableOf(blocks, groups).data(), blocks, &places));
  CHECK(places.size() == blocks * 16);
  return places;
}
bool Is(const std::vector<MapGroup>& groups, const std::vector<MapGroup>& wanted) {
  return std::equal(groups.begin(), groups.end(), wanted.begin(), wanted.end(),
                    [](const MapGroup& a, const MapGroup& b) { return a.key == b.key && a.state == b.state; });
}

const MapGroup kDoorOpen{0x1111, 0}, kDoorShut{0x1111, 3}, kMoney{0x92345678ABCDEF01ull, 0}, kNoMoney{0x92345678ABCDEF01ull, 3}, kStreet{0x1191, 0};

// The table is read as the game reads it, and one that cannot be is not read at all.
void TheTable() {
  std::vector<MapGroup> many;
  for (uint64_t i = 1; i <= 1200; ++i) many.push_back({i * 0x9E3779B97F4A7C15ull, static_cast<uint8_t>(i % 4)});
  std::vector<MapGroup> read = Look(128, many);
  read.erase(std::remove_if(read.begin(), read.end(), [](const MapGroup& group) { return group.key == 0; }), read.end());
  const auto by_key = [](const MapGroup& a, const MapGroup& b) { return a.key < b.key; };
  std::sort(read.begin(), read.end(), by_key);
  std::sort(many.begin(), many.end(), by_key);
  CHECK(Is(read, many));

  std::vector<uint8_t> table = TableOf(2, {kDoorOpen, kMoney});
  std::vector<MapGroup> places;
  CHECK(MapGroupsOf(table.data(), 2, &places));
  size_t money = 0;
  while (money < places.size() && places[money].key != kMoney.key) ++money;
  CHECK(PiecesOfGroup(table.data(), money).count == kMoney.key % 5 + 1 && PiecesOfGroup(table.data(), money).at == 0x10000 + kMoney.key);
  size_t none = 0;
  while (none < places.size() && places[none].key != 0) ++none;
  CHECK(PiecesOfGroup(table.data(), none).count == 0);
  // Sizes that are none, a state there is not, and a key whose byte is another's.
  for (const uint32_t blocks : {0u, 3u, 96u, 2048u}) CHECK(!CanBeGroupBlocks(blocks));
  for (const uint32_t blocks : {1u, 128u, 1024u}) CHECK(CanBeGroupBlocks(blocks));
  CHECK(!MapGroupsOf(table.data(), 3, &places) && places.empty());
  std::vector<uint8_t> broken = table;
  broken[money / 16 * kGroupBlockBytes + money % 16 * 0x20 + 0x28] = 4;
  CHECK(!MapGroupsOf(broken.data(), 2, &places) && places.empty());
  broken = table;
  broken[money / 16 * kGroupBlockBytes + money % 16] ^= 1;
  CHECK(!MapGroupsOf(broken.data(), 2, &places) && places.empty());
}

// A table whose count is as it should each time and whose groups cannot be is given up after three looks, and stays so. One look in
// between that went to its end counts, one that only began does not.
void GivenUp() {
  std::vector<uint8_t> broken = TableOf(2, {kDoorOpen, kMoney});
  std::memset(broken.data(), 0x7E, 16);
  const std::vector<uint8_t> sound = TableOf(2, {kDoorOpen, kMoney});
  const auto look = [](TableLooks* looks, const std::vector<uint8_t>& table) {   // as plugin/place_state.cpp has it
    std::vector<MapGroup> places;
    if (!looks->another()) return false;
    if (looks->Part(CanBeGroupBlocks(2)) && looks->Part(MapGroupsOf(table.data(), 2, &places))) looks->Through();
    return true;
  };
  TableLooks looks;
  for (int i = 0; i < 3; ++i) CHECK(look(&looks, broken));
  CHECK(!looks.another() && !look(&looks, sound));
  looks.Through();   // a longer look that had begun before
  CHECK(!looks.another());
  looks = {};
  for (int i = 0; i < 10; ++i) CHECK(look(&looks, broken) && look(&looks, broken) && look(&looks, sound));
}

// What two looks have different, forth and back, in one table and in one the game made larger meanwhile.
void Changes() {
  const std::vector<MapGroup> before = {kDoorShut, kMoney, kStreet}, after = {kDoorOpen, kNoMoney, kStreet, {0x2222, 1}, {0x3333, 3}};
  for (const uint32_t blocks : {4u, 8u}) {
    const std::vector<MapGroup> a = Look(4, before), b = Look(blocks, after);
    CHECK(Is(GroupChanges(a, b), {kDoorOpen, {0x2222, 1}, kNoMoney}));   // one that comes switched off is no change
    CHECK(Is(GroupChanges(b, a), {kDoorShut, {0x2222, 3}, kMoney}));
    CHECK(GroupChanges(a, a).empty() && GroupChanges(b, b).empty());
  }
  // Gone from the table, and in another place of it.
  CHECK(Is(GroupChanges(Look(4, before), Look(4, {kStreet, kDoorShut})), {kNoMoney}));
}

InsideSeen Bank(std::vector<uint32_t> sets = {}) {
  InsideSeen inside;
  inside.name = 0xB48;
  inside.middle[0] = 100, inside.middle[1] = 20, inside.middle[2] = -300.5f;
  inside.reach = 25;
  inside.asked_at[0] = 110, inside.asked_at[1] = 20, inside.asked_at[2] = -300.5f;
  inside.piece = 4711;
  inside.state = 4;
  inside.sets = std::move(sets);
  inside.furniture_read = true;
  return inside;
}
InsideSeen NotBuilt() {   // its own sets are not on yet
  InsideSeen inside = Bank();
  inside.furniture_read = false;
  return inside;
}

// A recorder keeps what was on, what changed, and the insides as they change; no more than it has room for.
void TheRecorder() {
  PlaceLog log;
  CHECK(!log.saw_groups());
  log.Groups(100, Look(4, {kDoorShut, kMoney, kStreet}));
  log.Groups(101, Look(4, {kDoorShut, kMoney, kStreet}));
  log.Groups(107.5, Look(4, {kDoorOpen, kMoney, kStreet}));
  log.Inside(100.25, "camera", {});
  log.Inside(101.25, "camera", Bank());
  InsideSeen comes = Bank();
  comes.state = 2;
  log.Inside(102.25, "camera", comes);   // the same one still: how much of it is there is no change
  log.Inside(102.5, "Lucia", Bank());
  log.Inside(103.25, "camera", Bank({7}));
  log.Inside(104.25, "camera", {});
  CHECK(log.saw_groups() && log.left_out() == 0);
  const auto kept = std::make_shared<const PlaceRecord>(log.Kept(110));
  CHECK(Is(kept->on, {kStreet, kMoney}) && kept->changes.size() == 1 && kept->changes[0].seconds == 107.5);
  CHECK(kept->changes[0].now.key == kDoorOpen.key && kept->changes[0].now.on() && kept->insides.size() == 5);
  CHECK(kept->insides[0].inside.name == 0 && kept->insides[2].who == "Lucia" && kept->insides[3].inside.sets.size() == 1);
  // Begun later, with the camera in the bank by then.
  const auto its = BegunLater(kept, 102);
  CHECK(its->seconds == 8 && its->changes[0].seconds == 5.5 && its->insides.size() == 4 && its->insides[0].seconds == 0);
  CHECK(its->insides[0].inside.name == 0xB48 && its->insides[1].who == "Lucia" && its->insides[2].seconds == 1.25);
  CHECK(!BegunLater(nullptr, 5) && !PartOf(nullptr, 5, 6) && BegunLater(kept, 0) == kept && PartOf(kept, 0, 110) == kept);

  // Seen before the game has built it: what stands in it is a change once that is known, and none when it is not known any more.
  PlaceLog unbuilt;
  unbuilt.Inside(1, "camera", NotBuilt());
  unbuilt.Inside(2, "camera", NotBuilt());
  unbuilt.Inside(3, "camera", Bank());
  unbuilt.Inside(4, "camera", NotBuilt());
  unbuilt.Inside(5, "camera", Bank({7}));
  const PlaceRecord seen = unbuilt.Kept(6);
  CHECK(seen.insides.size() == 3 && !seen.insides[0].inside.furniture_read && seen.insides[1].seconds == 3 && seen.insides[1].inside.furniture_read);
  CHECK(seen.insides[2].seconds == 5 && seen.insides[2].inside.sets == std::vector<uint32_t>{7});

  // The lamps in it: as first seen, and each change. Of one begun later, or a part, those before it count as it begins.
  const uint64_t ceiling = LampKey(5, 6), screens = LampKey(5, 7);
  log.Lamps(101, {{ceiling, 0}, {screens, 0}});
  log.Lamps(102, {{ceiling, 0}});   // the others were not all alike then
  log.Lamps(105, {{ceiling, kGroupOff}, {screens, 0}});
  const auto lit = std::make_shared<const PlaceRecord>(log.Kept(110));
  CHECK(lit->lamps.size() == 3 && lit->lamps[2].seconds == 105 && lit->lamps[2].now.key == ceiling && !lit->lamps[2].now.on());
  const auto from = BegunLater(lit, 103), robbed = PartOf(lit, 106, 109), early = PartOf(lit, 0, 102);
  CHECK(from->lamps.size() == 3 && from->lamps[0].seconds == 0 && from->lamps[0].now.on() && from->lamps[2].seconds == 2);
  CHECK(robbed->lamps.size() == 2 && robbed->lamps[1].seconds == 0 && robbed->lamps[1].now.key == ceiling && !robbed->lamps[1].now.on());
  CHECK(early->lamps.size() == 2);

  log.Clear();
  log.Groups(0, Look(4, {}));
  for (int i = 1; i <= 2500; ++i) log.Groups(i, Look(4, {i % 2 ? kDoorOpen : kDoorShut}));
  CHECK(log.Kept(2500).changes.size() == PlaceLog::kMostChanges && log.left_out() == 500);
}

// A part of one: what was switched before it is so from its start on, and what comes after it is not in it.
void APart() {
  auto record = std::make_shared<PlaceRecord>();
  record->seconds = 20;
  record->on = {kStreet, {0x2222, 0}, kMoney};
  record->changes = {{2, kDoorOpen}, {3, {0x2222, 3}}, {4, {kStreet.key, 1}}, {5, kDoorShut}, {5, kDoorOpen}, {6, {0x2222, 3}}, {9, kNoMoney}, {15, kDoorShut}};
  record->insides = {{0, "camera", {}}, {1, "Lucia", Bank()}, {4, "camera", Bank()}, {8, "camera", Bank({7})}, {9, "camera", {}}, {16, "Lucia", {}}};
  const auto part = PartOf(record, 8, 14);
  CHECK(part->seconds == 6 && Is(part->on, {kDoorOpen, {kStreet.key, 1}, kMoney}));
  CHECK(part->changes.size() == 1 && part->changes[0].seconds == 1 && part->changes[0].now.key == kMoney.key);
  CHECK(part->insides.size() == 3 && part->insides[0].who == "Lucia" && part->insides[0].seconds == 0);
  CHECK(part->insides[1].seconds == 0 && part->insides[1].inside.sets == std::vector<uint32_t>{7} && part->insides[2].seconds == 1);
  CHECK(PartOf(record, 0, 5)->seconds == 5 && PartOf(record, 0, 5)->on.size() == 3 && PartOf(record, 18, 50)->seconds == 2);
}

std::shared_ptr<const PlaceRecord> Record(double seconds, std::vector<MapGroup> on = {kDoorOpen}) {
  auto record = std::make_shared<PlaceRecord>();
  record->seconds = seconds;
  record->on = std::move(on);
  record->changes = {{1.25, kMoney}, {2.5, kDoorShut}};
  record->insides = {{0.5, "camera", Bank({7, 9})}, {3, "Lucia", {}}};
  return record;
}
Recording OnFoot(double seconds) {
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i <= static_cast<int>(seconds * 5); ++i) {
    BodySample sample;
    sample.seconds = i / 5.0;
    sample.place = {static_cast<float>(i) * 0.05f, 0, 0};
    recording.body.push_back(sample);
  }
  return recording;
}
Walk TakeAt(int start, double seconds) {
  Walk walk;
  walk.start = start;
  walk.name = "Take";
  for (int i = 0; i <= static_cast<int>(seconds * 5); ++i) {
    BodyKey key;
    key.seconds = static_cast<float>(i) / 5;
    key.place = {static_cast<float>(i) * 0.05f, 0, 0};
    walk.take.push_back(key);
  }
  return walk;
}

// A recording brings its own into the film in its step of undo; made anew it has the new one, made anew without one none.
void OfARecording() {
  Document doc(GameFilm());
  const std::string before = FilmToText(doc.film());
  Recording recording = OnFoot(20);
  recording.place = Record(20);
  const int lead = AddRecordedWalk(&doc, 0, "cs_lucia", "Lucia", "", recording, MeasuredGaits()).item;
  CHECK(doc.shot().places.size() == 1 && doc.shot().places[0].by == lead && !doc.shot().places[0].take && doc.shot().places[0].from == 0);
  const std::string text = FilmToText(doc.film());
  Recording again = OnFoot(20);
  again.place = Record(20, {kStreet});
  AddRecordedWalk(&doc, lead, "cs_lucia", "Lucia", "", again, MeasuredGaits());
  CHECK(doc.shot().places.size() == 1 && doc.shot().places[0].kept == again.place);
  AddRecordedWalk(&doc, lead, "cs_lucia", "Lucia", "", OnFoot(20), MeasuredGaits());
  CHECK(doc.shot().places.empty());
  CHECK(doc.Undo() && doc.Undo() && FilmToText(doc.film()) == text && doc.Undo() && FilmToText(doc.film()) == before);

  Recording drive = OnFoot(20);
  std::swap(drive.car, drive.body);
  drive.place = recording.place;
  RecordedDriver driver;
  driver.kit = "cs_lucia";
  const Recorded made = AddRecordedDrive(&doc, 0, "Game/Car", "Car", "", drive, MeasuredGaits(), &driver);
  CHECK(made.driver > 0 && doc.shot().places.size() == 1 && doc.shot().places[0].by == made.driver);
  // Whoever played it goes: the recording is there yet, until another lies over it.
  CHECK(doc.RemoveItem(made.driver, "Remove actor") && PlacesOf(doc.shot()).size() == 1);
  AddRecordedWalk(&doc, 0, "cs_jason", "Jason", "", again, MeasuredGaits());
  CHECK(doc.shot().places.size() == 1 && doc.shot().places[0].kept == again.place);
}

// That of a take goes along with it; that of a whole recording stays where it is. Cut, both begin with the film.
void OfATake() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  const auto item = [&] { return *std::find_if(doc.shot().items.begin(), doc.shot().items.end(), [&](const Item& one) { return one.id == ann; }); };
  doc.EditShot("Recording")->places = {{0, false, 0, Record(30)}};
  doc.EndGesture();
  const std::string before = FilmToText(doc.film());
  const Walk take = TakeAt(600, 20);
  AddPlaceOfTake(&doc, ann, take, 600, Record(20.5), MeasuredGaits(), {}, "Record a take", "record-take");   // it ran on a little
  AddPlaceOfTake(&doc, 77, take, 600, Record(20), MeasuredGaits(), {}, "Record a take", "record-take");   // nobody
  AddPlaceOfTake(&doc, ann, TakeAt(600, 0), 600, Record(20), MeasuredGaits(), {}, "Record a take", "record-take");
  CHECK(doc.shot().places.size() == 2 && doc.shot().places[1].take && doc.shot().places[1].by == ann && doc.shot().places[1].from == 600);
  CHECK(doc.shot().places[1].kept->seconds == 20);   // it ends with its take
  doc.EditItem(ann, "Record a take", "record-take")->walks = {take};
  doc.EndGesture();

  std::vector<Walk> moved = {take};
  moved[0].start = 900;
  CarrySkies(&doc, ann, item().walks, moved, "Move walk", "");
  CHECK(doc.shot().places[0].from == 0 && doc.shot().places[1].from == 900);
  doc.EditItem(ann, "Move walk")->walks = moved;
  ShiftSkies(&doc, ann, -30, "Move performances in time", "");
  CHECK(doc.shot().places[0].from == 0 && doc.shot().places[1].from == 870);
  Shot cut = doc.shot();
  cut.length = 3000;
  CHECK(TrimShot(&cut, 1200, 1499, kFps, MeasuredGaits()));
  CHECK(cut.places.size() == 2 && cut.places[0].from == 0 && cut.places[1].from == 0);
  CHECK(cut.places[0].kept->seconds == 5 && cut.places[1].kept->seconds == 5 && Is(cut.places[1].kept->on, {kMoney}));   // the door was shut by then
  Shot late = doc.shot();
  TrimPlaces(&late, 870 + 1200, 3000, kFps);   // both are over by then
  CHECK(late.places.empty());
  moved[0].start = 870;
  CarrySkies(&doc, ann, moved, {}, "Remove walk", "");
  CHECK(doc.shot().places.size() == 1 && !doc.shot().places[0].take);
  while (FilmToText(doc.film()) != before && doc.Undo()) {}
  CHECK(FilmToText(doc.film()) == before && doc.shot().places.size() == 1);
}

// Where the film was cut into a take, its record goes on belonging to it: moved with it by hand and by frames, gone with it, and not
// before. So also where the cut ends within the take, and with another take right behind it.
void OfATakeThatWasCut() {
  const Walk first = TakeAt(600, 20);
  Walk second = TakeAt(1800, 10);
  second.name = "Another";
  for (const auto& [from, last] : {std::make_pair(900, 2399), std::make_pair(1700, 2399), std::make_pair(0, 899), std::make_pair(700, 1100)}) {
    Document doc(GameFilm());
    const int ann = doc.AddItem(ItemKind::Actor, "Ann");
    AddPlaceOfTake(&doc, ann, first, 600, Record(23), MeasuredGaits(), {}, "Record a take", "");
    doc.EditItem(ann, "Record a take")->walks = {first};
    AddPlaceOfTake(&doc, ann, second, 1800, Record(10, {kStreet}), MeasuredGaits(), {}, "Record a take", "");
    doc.EditItem(ann, "Record a take")->walks = {first, second};
    Shot* shot = doc.EditShot("Trim");
    shot->length = 3000;
    CHECK(TrimShot(shot, from, last, kFps, MeasuredGaits()));
    const auto walks = [&] { return std::find_if(doc.shot().items.begin(), doc.shot().items.end(), [&](const Item& one) { return one.id == ann; })->walks; };
    const auto begin_together = [&] {
      const std::vector<Walk> are = walks();
      const std::vector<WorldPlace>& places = doc.shot().places;
      return are.size() == places.size() && std::equal(are.begin(), are.end(), places.begin(), [](const Walk& walk, const WorldPlace& place) { return walk.start == place.from; });
    };
    CHECK(!walks().empty() && begin_together());
    std::vector<Walk> moved = walks();
    for (size_t i = 0; i < moved.size(); ++i) moved[i].start += 500 + 40 * static_cast<int>(i);
    CarrySkies(&doc, ann, walks(), moved, "Move walk", "");
    doc.EditItem(ann, "Move walk")->walks = moved;
    CHECK(begin_together());
    ShiftSkies(&doc, ann, -200, "Move performances in time", "");
    for (Walk& walk : moved) walk.start -= 200;
    doc.EditItem(ann, "Move performances in time")->walks = moved;
    CHECK(begin_together());
    // The first goes, and the other stays; then that goes too.
    while (!moved.empty()) {
      const std::vector<Walk> left(moved.begin() + 1, moved.end());
      CarrySkies(&doc, ann, moved, left, "Remove walk", "");
      doc.EditItem(ann, "Remove walk")->walks = moved = left;
      CHECK(begin_together());
    }
    CHECK(doc.shot().places.empty());
  }
}

// One recording after the other against the game, as all of them at once by sets.
void ManyRecordings() {
  std::vector<MapGroup> now;
  for (uint64_t i = 1; i <= 1100; ++i) now.push_back({i * 0x9E3779B97F4A7C15ull, static_cast<uint8_t>(i % 4)});
  std::vector<WorldPlace> places;
  std::set<uint64_t> were, are, off_now, on_now;
  for (uint64_t take = 0; take < 7; ++take) {
    auto record = std::make_shared<PlaceRecord>();
    for (uint64_t i = 1 + take * 50; i <= 700 + take * 50; i += 1 + take % 3) record->on.push_back({i * 0x9E3779B97F4A7C15ull, 0});
    std::sort(record->on.begin(), record->on.end(), [](const MapGroup& a, const MapGroup& b) { return a.key < b.key; });
    for (uint64_t i = 990; i <= 1010; ++i) record->changes.push_back({1, {(i % 7 + 1097) * 0x9E3779B97F4A7C15ull, static_cast<uint8_t>(i % 2 * 3)}});
    for (const MapGroup& group : record->on) were.insert(group.key);
    for (const PlaceRecord::Change& change : record->changes) {
      if (change.now.on()) were.insert(change.now.key);
    }
    places.push_back({0, false, 0, record});
  }
  for (const MapGroup& group : now) {
    if (group.on()) are.insert(group.key);
  }
  std::set_difference(were.begin(), were.end(), are.begin(), are.end(), std::inserter(off_now, off_now.end()));
  std::set_difference(are.begin(), are.end(), were.begin(), were.end(), std::inserter(on_now, on_now.end()));
  const GroupsApart apart = GroupsApartFrom(places, now);
  CHECK(!off_now.empty() && !on_now.empty());
  CHECK(apart.off_now == std::vector<uint64_t>(off_now.begin(), off_now.end()) && apart.on_now == std::vector<uint64_t>(on_now.begin(), on_now.end()));
}

// Against the game as it is now: which were on then and are off, and the other way round, those that hold the film's insides first.
void AgainstTheGame() {
  const std::vector<WorldPlace> places = {{0, false, 0, Record(20)}};   // the door open at first, the money there from 1.25 s on
  GroupsApart apart = GroupsApartFrom(places, Look(4, {kDoorOpen, kNoMoney, kStreet}));
  CHECK(apart.off_now == std::vector<uint64_t>{kMoney.key} && apart.on_now == std::vector<uint64_t>{kStreet.key});
  CHECK(PiecesIn(places) == std::vector<uint32_t>{4711});
  CHECK(GroupsApartText(apart, {kStreet.key}) ==
        "1 groups of map pieces were on in the recording and are off now, 1 the other way round, 1 of them hold pieces of insides this film is in:"
        " +1191* -92345678abcdef01");
  apart = GroupsApartFrom(places, Look(4, {kDoorOpen, kMoney}));
  CHECK(GroupsApartText(apart, {}) ==
        "0 groups of map pieces were on in the recording and are off now, 0 the other way round, 0 of them hold pieces of insides this film is in");
  apart = {};
  for (uint64_t key = 1; key <= 100; ++key) apart.on_now.push_back(key);
  const std::string text = GroupsApartText(apart, {99});
  CHECK(std::count(text.begin(), text.end(), '+') == 40 && text.find(": +63* +1 +2 ") != std::string::npos);

}

// The inside where the camera rests, against the recordings. The bank's reach is a sphere of 25 m: the street before it, the roof and
// the rooms beside it are in that as well.
void TheInsideAsRecorded() {
  const std::vector<WorldPlace> places = {{0, false, 0, Record(20)}};   // in the bank, with furniture 7 and 9
  const float there[3] = {110, 21, -300}, street[3] = {82, 20, -300.5f}, elsewhere[3] = {200, 21, -300};
  int asked = 0;
  const auto stands = [&](const InsideSeen& as) {
    return [&asked, as](const float at[3]) {
      ++asked;
      CHECK(at[0] == 110 && at[1] == 20 && at[2] == -300.5f);   // where somebody was in it, not its middle
      return as;
    };
  };
  InsideSeen vault = Bank({3}), off = Bank({7, 9});
  vault.name = 0x77;
  off.off = true;
  // In the bank itself.
  CHECK(AsRecordedText(places, there, Bank({7, 9}), stands({})) == ", as in the recording");
  CHECK(AsRecordedText(places, there, Bank({7}), stands({})) == "; the recording had it with furniture 0x00000007 0x00000009");
  CHECK(AsRecordedText(places, there, off, stands({})) == "; the recording had it with furniture 0x00000007 0x00000009, switched on");
  CHECK(asked == 0);
  // In the street before it, and in another inside that is next to it: nothing is wrong while the bank stands as it did.
  CHECK(AsRecordedText(places, street, {}, stands(Bank({7, 9}))).empty() && asked == 1);
  CHECK(AsRecordedText(places, street, vault, stands(Bank({7, 9}))).empty() && asked == 2);
  // It is gone, is another, is switched off, or has other furniture.
  const std::string was = "; the recording was in 0000000000000b48, 28 m from here, with furniture 0x00000007 0x00000009: ";
  CHECK(AsRecordedText(places, street, {}, stands({})) == was + "there is none now");
  CHECK(AsRecordedText(places, street, {}, stands(vault)) == was + "now 0000000000000077 is there");
  CHECK(AsRecordedText(places, street, {}, stands(off)) == was + "it is switched off now");
  CHECK(AsRecordedText(places, street, vault, stands(Bank({7}))) == was + "it has furniture 0x00000007 now");
  // Of one the game has not built nobody knows its furniture, but whether it is switched off.
  InsideSeen off_too = NotBuilt();
  off_too.off = true;
  CHECK(AsRecordedText(places, there, NotBuilt(), stands({})).empty() && AsRecordedText(places, street, {}, stands(NotBuilt())).empty());
  CHECK(AsRecordedText(places, street, {}, stands(off_too)) == was + "it is switched off now");
  asked = 0;
  CHECK(AsRecordedText(places, elsewhere, {}, stands({})).empty() && AsRecordedText({}, there, {}, stands({})).empty());
  CHECK(asked == 0);
  // Two recordings, before and after a robbery: as one of them is as it was. Each is asked for once, and only the nearest few.
  std::vector<WorldPlace> both = places;
  auto robbed = std::make_shared<PlaceRecord>(*Record(20));
  robbed->insides[0].inside.sets = {8};
  both.push_back({0, false, 0, robbed});
  CHECK(AsRecordedText(both, there, Bank({7, 9}), stands({})) == ", as in the recording" && AsRecordedText(both, there, Bank({8}), stands({})) == ", as in the recording");
  CHECK(AsRecordedText(both, street, {}, stands(Bank({8}))).empty() && asked == 1);
  auto many = std::make_shared<PlaceRecord>();
  for (int i = 0; i < 9; ++i) {
    InsideSeen one = Bank();
    one.name = static_cast<uint64_t>(i + 1);
    one.asked_at[0] = 100.0f - static_cast<float>(i);
    many->insides.push_back({static_cast<double>(i), "camera", one});
  }
  std::vector<float> looked;
  const auto as_then = [&](const float at[3]) {
    looked.push_back(at[0]);
    InsideSeen one = Bank();
    one.name = static_cast<uint64_t>(101 - at[0]);
    return one;
  };
  const std::vector<WorldPlace> of_many = {{0, false, 0, many}};
  const std::vector<float> nearest = {92, 93, 94, 95};
  CHECK(AsRecordedText(of_many, street, {}, as_then).empty() && looked == nearest);
}

// A film knows by its recordings that its bank has an inside, however far off the view is. It is a sphere, and so is what is known.
void TheRecordingWasInOne() {
  auto kept = std::make_shared<PlaceRecord>();
  const std::vector<WorldPlace> film = {{0, false, 0, kept}};
  const InsideSeen bank = Bank();
  const float hall[3] = {bank.middle[0] + 3, bank.middle[1], bank.middle[2]}, street[3] = {bank.middle[0] + 200, bank.middle[1], bank.middle[2]};
  float was_at[3] = {7, 7, 7};
  const auto recorded = [&](const std::vector<WorldPlace>& places, const float place[3]) { return InsideRecordedAt(places, place, was_at); };
  CHECK(!recorded({}, hall) && !recorded(film, hall) && was_at[0] == 7);
  kept->insides = {{0, "camera", InsideSeen{}}, {4, "Jason", bank}};
  CHECK(recorded(film, hall) && was_at[0] == bank.asked_at[0] && was_at[2] == bank.asked_at[2] && !recorded(film, street));
  const float origin[3] = {};
  CHECK(!recorded(film, origin));   // out in the street has no name
  kept->insides[1].inside.off = true;
  CHECK(!recorded(film, hall));
}

// Timecycle modifiers and lamp presets: recorded changes, slicing/trimming carry-over, Any(), and JSON round-trip.
void TimecyclesAndLampPresets() {
  constexpr uint32_t kTcRed = 0xAAAA1111u, kTcBlue = 0xBBBB2222u;
  constexpr uint32_t kTargetA = 0x101u, kTargetB = 0x202u;
  constexpr uint32_t kPreset1 = 0xA01u, kPreset2 = 0xA02u, kPresetB = 0xB01u;

  PlaceLog log;
  log.Timecycle(100.0, 0, 0.25f);        // hash 0 normalizes strength to 1.0f
  log.Timecycle(101.0, 0, 0.9f);         // deduped
  log.Timecycle(102.0, kTcRed, 0.75f);
  log.Timecycle(103.0, kTcRed, 0.75001f);   // within epsilon: deduped
  log.Timecycle(104.0, kTcRed, 0.5f);       // strength changed
  log.Timecycle(106.0, kTcBlue, 1.0f);
  log.Timecycle(108.0, 0, 1.0f);            // cleared

  log.LampPresets(100.0, {});               // anchors baseline at 100.0
  log.LampPresets(102.0, {{kTargetA, kPreset1}});
  log.LampPresets(103.0, {{kTargetA, kPreset1}});   // deduped
  log.LampPresets(104.0, {{kTargetA, kPreset2}, {kTargetB, kPresetB}});
  log.LampPresets(107.0, {{kTargetB, kPresetB}});   // kTargetA cleared
  log.LampPresets(109.0, {});                       // kTargetB cleared

  const auto kept = std::make_shared<const PlaceRecord>(log.Kept(110.0));
  CHECK(kept->timecycles.size() == 5);
  CHECK(kept->timecycles[0].seconds == 100.0 && kept->timecycles[0].hash == 0 && kept->timecycles[0].strength == 1.0f);
  CHECK(kept->timecycles[1].seconds == 102.0 && kept->timecycles[1].hash == kTcRed && kept->timecycles[1].strength == 0.75f);
  CHECK(kept->timecycles[2].seconds == 104.0 && kept->timecycles[2].hash == kTcRed && kept->timecycles[2].strength == 0.5f);
  CHECK(kept->timecycles[3].seconds == 106.0 && kept->timecycles[3].hash == kTcBlue && kept->timecycles[3].strength == 1.0f);
  CHECK(kept->timecycles[4].seconds == 108.0 && kept->timecycles[4].hash == 0 && kept->timecycles[4].strength == 1.0f);

  // Baselines at 100.0 for both targets, then transitions at 102, 104, 107, 109 (sorted by seconds).
  CHECK(kept->lamp_presets.size() == 7);
  for (size_t i = 1; i < kept->lamp_presets.size(); ++i) CHECK(kept->lamp_presets[i].seconds >= kept->lamp_presets[i - 1].seconds);
  CHECK(kept->lamp_presets[0].seconds == 100.0 && kept->lamp_presets[0].target == kTargetA && kept->lamp_presets[0].preset == 0);
  CHECK(kept->lamp_presets[1].seconds == 100.0 && kept->lamp_presets[1].target == kTargetB && kept->lamp_presets[1].preset == 0);
  CHECK(kept->lamp_presets[2].seconds == 102.0 && kept->lamp_presets[2].target == kTargetA && kept->lamp_presets[2].preset == kPreset1);
  CHECK(kept->lamp_presets[5].seconds == 107.0 && kept->lamp_presets[5].target == kTargetA && kept->lamp_presets[5].preset == 0);
  CHECK(kept->lamp_presets[6].seconds == 109.0 && kept->lamp_presets[6].target == kTargetB && kept->lamp_presets[6].preset == 0);

  // First call already active does not synthesize a prior 0 baseline.
  PlaceLog started_on;
  started_on.LampPresets(10.0, {{kTargetA, kPreset1}});
  const PlaceRecord on_rec = started_on.Kept(15.0);
  CHECK(on_rec.lamp_presets.size() == 1 && on_rec.lamp_presets[0].seconds == 10.0 && on_rec.lamp_presets[0].preset == kPreset1);

  // Slicing carries active timecycle and active lamp presets into seconds == 0 of the trimmed clip.
  const auto shifted = BegunLater(kept, 100.0);
  CHECK(shifted->seconds == 10.0 && shifted->timecycles.size() == 5 && shifted->timecycles[1].seconds == 2.0);
  const auto mid = PartOf(kept, 105.0, 108.0);
  CHECK(mid->seconds == 3.0 && mid->timecycles.size() == 3);
  CHECK(mid->timecycles[0].seconds == 0.0 && mid->timecycles[0].hash == kTcRed && mid->timecycles[0].strength == 0.5f);
  CHECK(mid->timecycles[1].seconds == 1.0 && mid->timecycles[1].hash == kTcBlue && mid->timecycles[1].strength == 1.0f);
  CHECK(mid->timecycles[2].seconds == 3.0 && mid->timecycles[2].hash == 0);
  CHECK(mid->lamp_presets.size() == 3);
  CHECK(mid->lamp_presets[0].seconds == 0.0 && mid->lamp_presets[0].target == kTargetA && mid->lamp_presets[0].preset == kPreset2);
  CHECK(mid->lamp_presets[1].seconds == 0.0 && mid->lamp_presets[1].target == kTargetB && mid->lamp_presets[1].preset == kPresetB);
  CHECK(mid->lamp_presets[2].seconds == 2.0 && mid->lamp_presets[2].target == kTargetA && mid->lamp_presets[2].preset == 0);

  const auto late = PartOf(kept, 108.5, 110.0);
  CHECK(late->timecycles.size() == 1 && late->timecycles[0].seconds == 0.0 && late->timecycles[0].hash == 0);
  CHECK(late->lamp_presets.size() == 3 && late->lamp_presets[2].seconds == 0.5 && late->lamp_presets[2].target == kTargetB && late->lamp_presets[2].preset == 0);

  // Any() recognizes timecycle-only and lamp_preset-only records; PutPlace + JSON round-trip preserves them.
  {
    Document doc(GameFilm());
    auto tc_only = std::make_shared<PlaceRecord>();
    tc_only->seconds = 6.0;
    tc_only->timecycles = {{0.0, 0, 1.0f}, {2.5, kTcRed, 0.75f}};
    std::vector<WorldPlace> list;
    CHECK(PutPlace(&list, {0, false, 0, tc_only}, [](const WorldPlace&) { return false; }) && list.size() == 1);
    doc.EditShot("TC")->places = list;
    const std::string text = FilmToText(doc.film());
    CHECK(text.find("timecycles") != std::string::npos && text.find("lamp_presets") == std::string::npos);
    Film back;
    std::string err;
    CHECK(FilmFromText(text, &back, &err) && back.shots[0].places.size() == 1);
    const PlaceRecord& read = *back.shots[0].places[0].kept;
    CHECK(read.timecycles.size() == 2 && read.timecycles[1].seconds == 2.5 && read.timecycles[1].hash == kTcRed && read.timecycles[1].strength == 0.75f);
  }
  {
    Document doc(GameFilm());
    auto lp_only = std::make_shared<PlaceRecord>();
    lp_only->seconds = 6.0;
    lp_only->lamp_presets = {{0.0, kTargetA, kPreset1}, {3.0, kTargetA, 0}};
    std::vector<WorldPlace> list;
    CHECK(PutPlace(&list, {0, false, 0, lp_only}, [](const WorldPlace&) { return false; }) && list.size() == 1);
    doc.EditShot("LP")->places = list;
    const std::string text = FilmToText(doc.film());
    CHECK(text.find("lamp_presets") != std::string::npos && text.find("timecycles") == std::string::npos);
    Film back;
    std::string err;
    CHECK(FilmFromText(text, &back, &err) && back.shots[0].places.size() == 1);
    const PlaceRecord& read = *back.shots[0].places[0].kept;
    CHECK(read.lamp_presets.size() == 2 && read.lamp_presets[0].target == kTargetA && read.lamp_presets[0].preset == kPreset1);
    CHECK(read.lamp_presets[1].seconds == 3.0 && read.lamp_presets[1].target == kTargetA && read.lamp_presets[1].preset == 0);
  }
  // Empty timecycles / lamp_presets remain backward compatible (neither key is emitted).
  {
    Document doc(GameFilm());
    doc.EditShot("Plain")->places = {{0, false, 0, Record(10)}};
    const std::string text = FilmToText(doc.film());
    CHECK(text.find("timecycles") == std::string::npos && text.find("lamp_presets") == std::string::npos);
  }

  // Caps are enforced.
  PlaceLog capped;
  for (int i = 0; i < 2500; ++i) {
    capped.Timecycle(i, static_cast<uint32_t>(i + 1), 1.0f);
    capped.LampPresets(i, {{kTargetA, static_cast<uint32_t>((i % 2) + 1)}});
  }
  const PlaceRecord cap_rec = capped.Kept(2500);
  CHECK(cap_rec.timecycles.size() == PlaceLog::kMostTimecycles && cap_rec.lamp_presets.size() == PlaceLog::kMostLampPresets);
}

// What drives through a front takes it along: the map's groups that were switched within a second after are switched with the doors.
// Those of before, those of later, and those round a door that nothing drove through stay as they were.
void AFrontGoesWithItsDoors() {
  auto record = std::make_shared<PlaceRecord>();
  record->seconds = 60;
  const auto change = [&](double seconds, uint64_t key, uint8_t state) {
    PlaceRecord::Change one;
    one.seconds = seconds;
    one.now.key = key;
    one.now.state = state;
    record->changes.push_back(one);
  };
  change(36.0, 1, 1);
  change(36.9, 2, 1);
  change(37.2, 3, 1);
  change(37.2, 4, 0);
  change(38.2, 5, 1);
  WorldPlace place;
  place.from = 60;   // a second into the film
  place.kept = record;
  DoorBreak door;
  door.id = 9;
  door.frame = (36.5 + 1) * 60;
  CHECK(PlacesAsTheyBreak({place}, {door}, 60)[0].kept == place.kept && PlacesAsTheyBreak({place}, {}, 60)[0].kept == place.kept);
  door.push[0] = -12;
  const std::vector<WorldPlace> now = PlacesAsTheyBreak({place}, {door}, 60);
  CHECK(now.size() == 1 && now[0].kept != place.kept && now[0].kept->changes.size() == 5 && record->changes[1].seconds == 36.9);
  const double wanted[] = {36.0, 36.5 + kFrontGoes, 36.5 + kFrontGoes, 36.5 + kFrontGoes, 38.2};
  for (size_t i = 0; i < now[0].kept->changes.size(); ++i) {
    CHECK(now[0].kept->changes[i].now.key == i + 1 && std::fabs(now[0].kept->changes[i].seconds - wanted[i]) < 1e-9);
  }
}

}  // namespace

int main() {
  AFrontGoesWithItsDoors();
  TheTable();
  GivenUp();
  Changes();
  APart();
  TheRecorder();
  OfARecording();
  OfATake();
  OfATakeThatWasCut();
  ManyRecordings();
  AgainstTheGame();
  TheInsideAsRecorded();
  TheRecordingWasInOne();
  TimecyclesAndLampPresets();
  return test::Finish("place_state_tests");
}
