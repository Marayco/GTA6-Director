// How the insides of buildings were switched while a film was recorded: the game's table of the groups of map pieces, what a
// recorder keeps of two looks at it, how it goes along with the film's takes, and what is said of it against the game as it is now.

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/film_io.h"
#include "core/place_state.h"
#include "core/recorded_sky.h"
#include "core/recording.h"
#include "core/trim.h"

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
  inside.piece = 4711;
  inside.state = 4;
  inside.sets = std::move(sets);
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
  const auto its = BegunLater(kept, 102);
  CHECK(its->seconds == 8 && its->changes[0].seconds == 5.5 && its->insides[0].seconds == 0 && its->insides[3].seconds == 1.25);
  CHECK(!BegunLater(nullptr, 5));

  log.Clear();
  log.Groups(0, Look(4, {}));
  for (int i = 1; i <= 2500; ++i) log.Groups(i, Look(4, {i % 2 ? kDoorOpen : kDoorShut}));
  CHECK(log.Kept(2500).changes.size() == PlaceLog::kMostChanges && log.left_out() == 500);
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

// That of a take goes along with it; that of a whole recording stays where it is. Cut, both begin before the film.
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
  CHECK(cut.places.size() == 2 && cut.places[0].from == -1200 && cut.places[1].from == -330);
  TrimPlaces(&cut, 1000, 1200, kFps);   // the take was over 900 frames later, the recording long before
  CHECK(cut.places.empty());
  moved[0].start = 870;
  CarrySkies(&doc, ann, moved, {}, "Remove walk", "");
  CHECK(doc.shot().places.size() == 1 && !doc.shot().places[0].take);
  while (FilmToText(doc.film()) != before && doc.Undo()) {}
  CHECK(FilmToText(doc.film()) == before && doc.shot().places.size() == 1);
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

  const float there[3] = {110, 21, -300}, elsewhere[3] = {200, 21, -300};
  CHECK(AsRecordedText(places, there, Bank({7, 9})) == ", as in the recording");
  CHECK(AsRecordedText(places, there, Bank({7})) == "; the recording had it here with furniture 0x00000007 0x00000009");
  CHECK(AsRecordedText(places, there, {}) == "; the recording had 0000000000000b48 here with furniture 0x00000007 0x00000009");
  CHECK(AsRecordedText(places, elsewhere, Bank({7})).empty());
}

}  // namespace

int main() {
  TheTable();
  Changes();
  TheRecorder();
  OfARecording();
  OfATake();
  AgainstTheGame();
  return test::Finish("place_state_tests");
}
