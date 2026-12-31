// The world's doors in a film: what a recording keeps of them, how the film has them at a frame, and what the game is told.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <string>

#include "check.h"
#include "core/film_io.h"
#include "core/left_behind.h"
#include "core/recording.h"
#include "core/take_gun.h"
#include "core/trim.h"
#include "core/world_doors.h"
#include "core/door_pieces.h"

using namespace gta6d;

namespace {

constexpr int kFps = 60;
constexpr uint64_t kShutter = 0xFEDCBA9876543210ull, kHouse = 0x0123456789ABCDEFull;

bool Near(float a, float b, float within = 0.011f) { return std::fabs(a - b) <= within; }

WorldDoorLook Seen(uint64_t id, float open, float x = 0) {
  WorldDoorLook look;
  look.id = id;
  look.type = 1;
  look.at[0] = x;
  look.open = open;
  return look;
}
float Wanted(const Shot& shot, uint64_t id, double frame) {
  for (const DoorWanted& one : DoorsWanted(shot, frame)) {
    if (one.id == id) return one.open;
  }
  return -9;
}
WorldDoor Door(uint64_t id, std::vector<WorldDoorKey> keys, int by = 0, bool stood = false) {
  WorldDoor door;
  door.id = id;
  door.by = by;
  door.stood = stood;
  door.keys = std::move(keys);
  return door;
}

// How far the shutter is up at a second: shut until 2, up over a second and a half as somebody lifts it, down again from 6 to 7.
float Lifted(double t) {
  if (t < 2) return 0;
  if (t < 3.5) return static_cast<float>((t - 2) / 1.5);
  if (t < 6) return 1;
  return t < 7 ? static_cast<float>(7 - t) : 0.0f;
}

// Lifted by hand at the game's own pace, it is where it was at every frame, and a door nobody touched or passed is not kept. Fails
// if only its beginning and its end are kept, or if it creeps through the time it stood.
void LiftedByHand() {
  for (const double tick : {1 / 120.0, 1 / 47.0, 1 / 30.0}) {
    WorldDoorLog log;
    for (double t = 0; t < 9; t += tick) log.Look(t, {Seen(kShutter, Lifted(t)), Seen(kHouse, -0.3f, 50)}, {{8, 0, 0}});
    const std::vector<RecordedDoor> kept = log.Kept();
    CHECK(kept.size() == 1 && kept[0].id == kShutter && !kept[0].stood);
    if (kept.size() != 1) continue;
    CHECK(kept[0].samples.size() < 130);
    Shot shot;
    shot.length = 9 * kFps;
    shot.doors = DoorsOfTake(kept, kFps, 0);
    CHECK(shot.doors.size() == 2);   // it goes up, rests, and comes down
    for (int frame = 0; frame < 9 * kFps; ++frame) CHECK(Near(Wanted(shot, kShutter, frame), Lifted(frame / 60.0), 0.045f));
    CHECK(Wanted(shot, kShutter, 60) == 0 && Wanted(shot, kShutter, 5 * kFps) == 1 && Wanted(shot, kShutter, 8.5 * kFps) == 0);
    CHECK(Wanted(shot, kHouse, 60) == -9);
  }
}

// One that somebody passes is kept as it stood then, on whichever side. One that rattles in its lock stands shut.
void OnlyPassed() {
  WorldDoorLog log;
  for (int i = 0; i < 300; ++i) log.Look(i / 60.0, {Seen(kHouse, -0.7f, 20), Seen(kShutter, i % 2 ? 0.004f : 0.0f, 22), Seen(7, 0, 90)}, {{static_cast<float>(i) * 0.1f, 1, 0}});
  const std::vector<RecordedDoor> kept = log.Kept();
  CHECK(kept.size() == 2);
  for (const RecordedDoor& door : kept) {
    CHECK(door.stood && door.samples.size() == 1);
    CHECK(door.samples[0].open == (door.id == kHouse ? -0.7f : 0.0f) && door.samples[0].seconds > 2.5 && door.samples[0].seconds < 3.5);
  }
  Shot shot;
  shot.doors = DoorsOfTake(kept, kFps, 0);
  CHECK(Near(Wanted(shot, kHouse, 0), -0.7f) && Near(Wanted(shot, kHouse, 5000), -0.7f) && Wanted(shot, kShutter, 0) == 0);
}

// Gone from around the person for a while, a door that is found elsewhere moved at the end of that, not slowly all along.
void MovedUnseen() {
  WorldDoorLog log;
  log.Look(0, {Seen(kHouse, 0)}, {});
  log.Look(1, {Seen(kHouse, 0)}, {});
  log.Look(20, {Seen(kHouse, 1)}, {});
  log.Look(20, {Seen(kHouse, 0.5f)}, {});   // the same moment again
  Shot shot;
  shot.doors = DoorsOfTake(log.Kept(), kFps, 0);
  CHECK(Wanted(shot, kHouse, 15 * kFps) == 0 && Wanted(shot, kHouse, 19 * kFps) == 0 && Wanted(shot, kHouse, 20 * kFps) == 1);
  // What the game does not say, or has no number for, is nothing.
  log.Clear();
  log.Look(0, {Seen(0, 1), Seen(kHouse, NAN)}, {{0, 0, 0}});
  CHECK(log.seen() == 0 && log.Kept().empty());
}

// A door that eases to its place moves less and less from look to look: it ends up where it came to rest, not where it was the last
// time it had moved far enough to be noted.
void ComesToRest() {
  WorldDoorLog log;
  log.Look(0, {Seen(kHouse, 0)}, {});
  log.Look(0.1, {Seen(kHouse, 0.5f)}, {});
  log.Look(0.2, {Seen(kHouse, 0.504f)}, {});
  log.Look(3, {Seen(kHouse, 0.504f)}, {});
  const std::vector<RecordedDoor> kept = log.Kept();
  CHECK(kept.size() == 1 && kept[0].samples.back().seconds == 3 && Near(kept[0].samples.back().open, 0.504f, 0.0001f));
  Shot shot;
  shot.doors = DoorsOfTake(kept, kFps, 0);
  CHECK(Near(Wanted(shot, kHouse, 3 * kFps), 0.504f, 0.0006f));
}

// Two takes with one door: the one under way has it, then the one that was last, and before both the first of them. One that only
// passed it does not count beside them.
void TwoTakes() {
  Shot shot;
  shot.doors = {Door(kHouse, {{100, 0}, {200, 1}}), Door(kHouse, {{120, 0.5f}, {130, 0.25f}}), Door(kHouse, {{160, -1}}, 0, true)};
  CHECK(Wanted(shot, kHouse, 0) == 0 && Near(Wanted(shot, kHouse, 110), 0.1f));
  CHECK(Near(Wanted(shot, kHouse, 125), 0.375f));
  CHECK(Near(Wanted(shot, kHouse, 160), 0.6f) && Wanted(shot, kHouse, 900) == 1);
  CHECK(DoorsWanted(shot, 0).size() == 1);
  shot.doors.erase(shot.doors.begin(), shot.doors.begin() + 2);
  CHECK(Wanted(shot, kHouse, 0) == -1);
}

// A door of a recording that lasts so long, near all the time, open as `open` has it at a second.
std::vector<WorldDoor> SeenAllAlong(uint64_t id, double seconds, const std::function<float(double)>& open, int by = 0) {
  WorldDoorLog log;
  for (int i = 0; i <= static_cast<int>(seconds * 60); ++i) log.Look(i / 60.0, {Seen(id, open(i / 60.0))}, {});
  return DoorsOfTake(log.Kept(), kFps, by);
}
float Ramp(double t, double from, double until) { return static_cast<float>(std::clamp((t - from) / (until - from), 0.0, 1.0)); }

// Two go through one door in two recordings that both begin with the film, and the recorder saw the door all along in both: it opens
// for each of them. It fails while a take counts from its first look at a door to its last, wherever it moved between them.
void TwoGoThroughOneDoor() {
  const auto jason = [](double t) { return t < 4.5 ? Ramp(t, 3, 3.5) : 1 - Ramp(t, 4.5, 5); };
  const auto lucia = [](double t) { return Ramp(t, 8, 8.5); };   // she leaves it open, and her recording ends before his
  for (const bool first : {false, true}) {
    Shot shot;
    shot.doors = SeenAllAlong(kHouse, first ? 20 : 12, first ? std::function<float(double)>(jason) : lucia);
    const std::vector<WorldDoor> other = SeenAllAlong(kHouse, first ? 12 : 20, first ? std::function<float(double)>(lucia) : jason);
    shot.doors.insert(shot.doors.end(), other.begin(), other.end());
    CHECK(shot.doors.size() == 3 && std::none_of(shot.doors.begin(), shot.doors.end(), [](const WorldDoor& door) { return door.stood; }));
    CHECK(Wanted(shot, kHouse, 2 * kFps) == 0 && Wanted(shot, kHouse, 4 * kFps) == 1 && Wanted(shot, kHouse, 6 * kFps) == 0);
    CHECK(Near(Wanted(shot, kHouse, 8.25 * kFps), 0.5f, 0.03f) && Wanted(shot, kHouse, 9 * kFps) == 1);
    CHECK(Wanted(shot, kHouse, 13 * kFps) == 1 && Wanted(shot, kHouse, 25 * kFps) == 1);
  }
  // The last look at one may be a little off where it came to rest: it does not move until then for that.
  Shot rests;
  rests.doors = SeenAllAlong(kHouse, 20, lucia);
  const std::vector<WorldDoor> eased = SeenAllAlong(kHouse, 20, [](double t) { return t < 19 ? 0.75f * Ramp(t, 3, 3.5) : 0.76f; });
  rests.doors.insert(rests.doors.end(), eased.begin(), eased.end());
  CHECK(Near(Wanted(rests, kHouse, 5 * kFps), 0.76f) && Wanted(rests, kHouse, 10 * kFps) == 1 && Wanted(rests, kHouse, 19.5 * kFps) == 1);
  // One that moved before the take began only stood in it, and does not count beside one that moves.
  RecordedDoor before;
  before.id = kHouse;
  before.samples = {{-5, 0}, {-4, 1}, {10, 1}};
  Shot late;
  late.doors = SeenAllAlong(kHouse, 12, [](double t) { return Ramp(t, 8, 8.5); });
  const std::vector<WorldDoor> stood = DoorsOfTake({before}, kFps, 0);
  CHECK(stood.size() == 1 && stood[0].stood && stood[0].keys.size() == 1 && stood[0].keys[0].open == 1);
  late.doors.insert(late.doors.end(), stood.begin(), stood.end());
  CHECK(Wanted(late, kHouse, 0) == 0 && Wanted(late, kHouse, 7 * kFps) == 0 && Wanted(late, kHouse, 9 * kFps) == 1);
}

// He goes through it and comes back much later, and she goes through it meanwhile and leaves it open: so it stays behind her until he
// is there again, also in a film that is cut anywhere. It fails while a take has the door from its first movement to its last.
void SheGoesThroughItBetween() {
  const auto jason = [](double t) { return t < 10 ? Ramp(t, 3, 3.5) - Ramp(t, 4.5, 5) : Ramp(t, 18, 18.5) - Ramp(t, 19.5, 20); };
  const auto lucia = [](double t) { return Ramp(t, 8, 8.5); };
  const std::vector<WorldDoor> his = SeenAllAlong(kHouse, 25, jason), hers = SeenAllAlong(kHouse, 25, lucia);
  CHECK(his.size() == 4 && hers.size() == 1);   // it opens and shuts, both times
  Shot alone, shot;
  alone.doors = his;
  int off = 0;
  for (int frame = 0; frame < 25 * kFps; ++frame) off += !Near(Wanted(alone, kHouse, frame), jason(frame / 60.0), 0.02f);
  CHECK(off == 0);
  for (const bool first : {false, true}) {
    shot.doors = first ? his : hers;
    shot.doors.insert(shot.doors.end(), (first ? hers : his).begin(), (first ? hers : his).end());
    CHECK(Wanted(shot, kHouse, 4 * kFps) == 1 && Wanted(shot, kHouse, 6 * kFps) == 0 && Near(Wanted(shot, kHouse, 8.25 * kFps), 0.5f, 0.03f));
    for (int frame = 9 * kFps; frame < 17.9 * kFps; ++frame) off += Wanted(shot, kHouse, frame) != 1;
    CHECK(off == 0);
    CHECK(Near(Wanted(shot, kHouse, 18.25 * kFps), 0.5f, 0.03f));
    CHECK(Wanted(shot, kHouse, 19 * kFps) == 1 && Wanted(shot, kHouse, 24 * kFps) == 0);
    for (const double from : {2.0, 4.0, 6.0, 8.25, 12.0, 18.25, 22.0}) {
      Shot cut = shot;
      const int begins = static_cast<int>(from * kFps), ends = std::min(begins + 14 * kFps, 25 * kFps);
      TrimDoors(&cut, begins, ends);
      for (int frame = begins; frame < ends; ++frame) off += !Near(Wanted(shot, kHouse, frame), Wanted(cut, kHouse, frame - begins), 1e-3f);
      CHECK(off == 0);
    }
  }
}

// A gate that takes half a minute moves less than a step from one of its looks to the next, but it does not rest: it is where it was
// at every frame, in one piece for each way. And a door that is left ajar and falls shut later is shut in the end, not ajar for ever.
void SlowlyIsNoRest() {
  for (const double pace : {0.015, 0.03, 0.2}) {
    const auto gate = [&](double t) { return Ramp(t, 2, 2 + 1 / pace) - Ramp(t, 10 + 1 / pace, 10 + 2 / pace); };
    const double seconds = 15 + 2 / pace;
    Shot shot;
    shot.doors = SeenAllAlong(kHouse, seconds, gate);
    CHECK(shot.doors.size() == 2 && !shot.doors[0].stood && !shot.doors[1].stood);
    int off = 0;
    for (int frame = 0; frame < seconds * kFps; ++frame) off += !Near(Wanted(shot, kHouse, frame), gate(frame / 60.0), 0.025f);
    CHECK(off == 0 && Wanted(shot, kHouse, 6 * kFps + kFps / pace) == 1);
  }
  Shot ajar;
  ajar.doors = SeenAllAlong(kHouse, 20, [](double t) { return t < 10 ? Ramp(t, 3, 3.5) - 0.988f * Ramp(t, 4, 4.5) : 0.0f; });
  CHECK(ajar.doors.size() == 2 && Near(Wanted(ajar, kHouse, 8 * kFps), 0.012f, 0.0121f) && Wanted(ajar, kHouse, 15 * kFps) == 0);
  // Also one that hardly moved at all.
  Shot loose;
  loose.doors = SeenAllAlong(kHouse, 12, [](double t) { return t < 8 ? 0.016f - 0.024f * Ramp(t, 3, 3.2) : 0.0f; });
  CHECK(Near(Wanted(loose, kHouse, 5 * kFps), -0.008f, 1e-4f) && Wanted(loose, kHouse, 10 * kFps) == 0);
}

// The number of a door has all its 64 bits in a film's text, and the film is the same once it is opened. What cannot be is left
// out, and so are the doors of an actor who is gone.
void InTheText() {
  uint64_t id = 0;
  CHECK(DoorIdText(kShutter) == "fedcba9876543210" && DoorIdOf("fedcba9876543210", &id) && id == kShutter);
  CHECK(DoorIdOf("0123456789ABCDEF", &id) && id == kHouse);
  for (const char* wrong : {"", "123", "0123456789abcdeg", "0123456789abcdef0", "0000000000000000"}) CHECK(!DoorIdOf(wrong, &id));

  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  const int car = doc.AddItem(ItemKind::Vehicle, "Car");
  WorldDoor shutter = Door(kShutter, {{0, 0}, {60, 0.123f}, {90, 1}}, ann);
  shutter.ride = car;
  shutter.type = 5;
  shutter.at[0] = 1234.5f;
  shutter.at[1] = -7;
  if (Shot* shot = doc.EditShot("Doors")) shot->doors = {shutter, Door(kHouse, {{30, -0.5f}}, 0, true), Door(9, {{0, 1}}, 777), Door(8, {{0, 1}}, ann)};
  if (Shot* shot = doc.EditShot("Doors")) shot->doors.back().ride = 777;
  const std::string text = FilmToText(doc.film());
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error) && FilmToText(read) == text);
  const std::vector<WorldDoor>& doors = read.shots[0].doors;
  CHECK(doors.size() == 2);
  if (doors.size() == 2) {
    CHECK(doors[0].id == kShutter && doors[0].type == 5 && doors[0].by == ann && doors[0].ride == car && !doors[0].stood && doors[0].at[0] == 1234.5f && doors[0].at[1] == -7);
    CHECK(doors[0].keys.size() == 3 && doors[0].keys[1].frame == 60 && Near(doors[0].keys[1].open, 0.123f, 1e-4f));
    CHECK(doors[1].id == kHouse && doors[1].stood && doors[1].ride == 0 && doors[1].keys.size() == 1 && doors[1].keys[0].open == -0.5f);
  }
  // Without any the text says nothing of them.
  CHECK(FilmToText(GameFilm()).find("world_doors") == std::string::npos);
  const auto with = [&](const std::string& entry) {
    std::string made = FilmToText(GameFilm());
    const size_t at = made.find("\"items\"");
    CHECK(at != std::string::npos);
    made.insert(at, "\"world_doors\": [" + entry + "], ");
    Film out;
    CHECK(FilmFromText(made, &out, &error));
    return out.shots[0].doors.size();
  };
  CHECK(with(R"({"id": "0123456789abcdef", "at": [1, 2, 3], "keys": [0, 0, 10, 1]})") == 1);
  CHECK(with(R"({"id": 81985529216486895, "at": [1, 2, 3], "keys": [0, 0, 10, 1]})") == 0);
  CHECK(with(R"({"id": "0123456789abcdef", "at": [1, 2, 3], "keys": [10, 0, 10, 1]})") == 0);
  CHECK(with(R"({"id": "0123456789abcdef", "at": [1, 2, 3], "keys": [0, 0, 10, 7]})") == 0);
  CHECK(with(R"({"id": "0123456789abcdef", "at": [1, 2, 3], "keys": [0, 0, 10]})") == 0);
  CHECK(with(R"({"id": "0123456789abcdef", "at": [1, 2, 3], "keys": []})") == 0);
  CHECK(with(R"({"id": "0123456789abcdef", "at": [1, 1e30, 3], "keys": [0, 0]})") == 0);
  CHECK(with(R"({"id": "0123456789abcdef", "at": [1, 2, 3], "keys": [0, 0], "by": 777})") == 0);
  CHECK(with(R"({"id": "0123456789abcdef", "at": [1, 2, 3], "keys": [0, 0], "ride": 777})") == 0);
}

// A lorry that goes along x at `speed` from x = -20 at the film's start.
Item Lorry(int id, float speed) {
  Item item;
  item.id = id;
  item.kind = ItemKind::Vehicle;
  Drive drive;
  for (int i = 0; i <= 120; ++i) {
    BodyKey key;
    key.seconds = static_cast<float>(i) / 30;
    key.place[0] = -20 + speed * key.seconds;
    drive.take.push_back(key);
  }
  item.drives.push_back(drive);
  return item;
}
const DoorWanted* Of(const std::vector<DoorWanted>& all, uint64_t id) {
  const auto at = std::find_if(all.begin(), all.end(), [&](const DoorWanted& one) { return one.id == id; });
  return at == all.end() ? nullptr : &*at;
}

// A door that something breaks is recorded as broken when it is, with nothing after that; in the film nobody holds it from then on, and
// before that it stands. Whole again, as after a new attempt, it stays broken in this recording.
void BreaksAsItWasSeen() {
  WorldDoorLog log;
  for (int i = 0; i < 300; ++i) {
    const double t = i / 30.0;
    WorldDoorLook door = Seen(kHouse, t < 4 ? 0.0f : 0.3f), other = Seen(kShutter, 0, 2);
    door.broken = i >= 150;   // it stood ajar for a second first
    other.broken = true;      // broken before anybody looked
    log.Look(t, {door, other}, {{{0, 0, 0}, true}});
  }
  const std::vector<RecordedDoor> kept = log.Kept();
  CHECK(kept.size() == 2 && kept[0].id == kHouse && kept[0].broke && !kept[1].broke);
  Shot shot;
  shot.doors = DoorsOfTake(kept, kFps, 0);
  CHECK(DoorBreaks(shot, kFps).size() == 1 && std::fabs(DoorBreaks(shot, kFps)[0].frame - 300) <= 2);
  std::vector<DoorWanted> wanted = DoorsWanted(shot, 290);
  CHECK(Of(wanted, kHouse) && !Of(wanted, kHouse)->off && Near(Of(wanted, kHouse)->open, 0.3f));
  wanted = DoorsWanted(shot, 400);
  CHECK(Of(wanted, kHouse) && Of(wanted, kHouse)->off && Of(wanted, kShutter) && !Of(wanted, kShutter)->off);
  // In the text, and cut.
  Document doc(GameFilm());
  if (Shot* now = doc.EditShot("Doors")) now->doors = shot.doors;
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error) && FilmToText(read) == FilmToText(doc.film()));
  CHECK(DoorBreaks(read.shots[0], kFps).size() == 1);
  Shot early = shot, late = shot;
  TrimDoors(&early, 0, 200);
  CHECK(DoorBreaks(early, kFps).empty());
  TrimDoors(&late, 100, 500);
  CHECK(DoorBreaks(late, kFps).size() == 1 && std::fabs(DoorBreaks(late, kFps)[0].frame - 200) <= 2);
}

// A recording of before says nothing of it. There a door broke that swung away to its last look with something fast right at it, and
// with it the one beside it that only stood there; not one that is opened by hand, by a slow car or by a script, nor one further off.
void BreaksWithWhatDrivesThroughIt() {
  const auto swings = [](std::vector<WorldDoorKey> keys) {
    WorldDoor door = Door(kHouse, std::move(keys));
    door.type = 1;
    return door;
  };
  const std::vector<WorldDoorKey> hit = {{94, 0}, {96, -0.05f}, {98, -0.11f}, {100, -0.17f}, {102, -0.22f}};
  const auto shot_of = [&](const WorldDoor& door, float speed) {
    Shot shot;
    shot.items.push_back(Lorry(7, speed));
    WorldDoor beside = Door(kShutter, {{0, 0}}, 0, true), away = Door(5, {{0, 0}}, 0, true);
    beside.type = away.type = 1;
    beside.at[2] = 1.5f;
    away.at[2] = 9;
    shot.doors = {door, beside, away};
    return shot;
  };
  const Shot shot = shot_of(swings(hit), 12);
  const std::vector<DoorBreak> breaks = DoorBreaks(shot, kFps);
  CHECK(breaks.size() == 2);
  for (const DoorBreak& one : breaks) CHECK((one.id == kHouse || one.id == kShutter) && one.frame == 102 && Near(one.push[0], 12, 0.1f));
  CHECK(!Of(DoorsWanted(shot, 101), kHouse)->off && Of(DoorsWanted(shot, 102), kHouse)->off && Of(DoorsWanted(shot, 200), kShutter)->off);
  CHECK(!Of(DoorsWanted(shot, 200), 5)->off);
  CHECK(DoorBreaks(shot_of(swings(hit), 3), kFps).empty());                                                               // slowly
  CHECK(DoorBreaks(shot_of(swings({{94, 0}, {96, -0.05f}, {98, -0.11f}, {100, -0.17f}, {102, -0.171f}}), 12), kFps).empty());   // it came to rest
  CHECK(DoorBreaks(shot_of(swings({{94, 0}, {99, 0}, {100, -0.3f}, {101, -0.6f}, {102, -0.9f}}), 12), kFps).empty());           // a script's
  CHECK(DoorBreaks(shot_of(swings({{94, 0}, {102, -1}}), 12), kFps).empty());
  Shot later = shot;   // somebody opens it after that: it was whole
  later.doors.push_back(swings({{400, 0}, {430, 1}}));
  CHECK(DoorBreaks(later, kFps).empty());
  Shot hidden = shot;
  hidden.items[0].hidden = true;
  CHECK(DoorBreaks(hidden, kFps).empty());
}

Recording OnFoot(double seconds) {
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i <= static_cast<int>(seconds * 30); ++i) {
    BodySample sample;
    sample.seconds = i / 30.0;
    sample.place = {static_cast<float>(i) * 0.05f, 0, 0};
    recording.body.push_back(sample);
  }
  return recording;
}
RecordedDoor Opened(uint64_t id, double from, double to) {
  RecordedDoor door;
  door.id = id;
  door.samples = {{0, 0}, {from, 0}, {to, 1}, {to + 5, 1}};
  return door;
}

// A recording brings its doors, in the same step; made again it has those of the new one alone, and with the actor who plays the
// person they go.
void ComesWithTheRecording() {
  Document doc(GameFilm());
  Recording first = OnFoot(8), again = OnFoot(8);
  first.doors = {Opened(kShutter, 1, 2), Opened(kHouse, 3, 4)};
  again.doors = {Opened(kHouse, 5, 6)};
  const std::string before = FilmToText(doc.film());
  const int actor = AddRecordedWalk(&doc, 0, "cs_lucia", "Lucia", "", first, MeasuredGaits()).item;
  CHECK(actor > 0 && doc.shot().doors.size() == 2 && doc.shot().doors[0].by == actor);
  CHECK(Wanted(doc.shot(), kShutter, 60) == 0 && Wanted(doc.shot(), kShutter, 120) == 1);
  CHECK(doc.Undo() && FilmToText(doc.film()) == before);
  CHECK(doc.Redo() && doc.shot().doors.size() == 2);
  const int same = AddRecordedWalk(&doc, actor, "cs_lucia", "Lucia", "", again, MeasuredGaits()).item;
  CHECK(same == actor && doc.shot().doors.size() == 1 && Wanted(doc.shot(), kHouse, 240) == 0 && Wanted(doc.shot(), kHouse, 360) == 1);
  CHECK(doc.RemoveItem(actor, "Remove") && DoorsWanted(doc.shot(), 360).empty());
}

// Asked for in every tick, the doors of a film are sorted once for as long as it stays as it is, and there is always what DoorsWanted
// has: in every frame, paused, after an edit that leaves the list elsewhere in memory, after the undo of it, without the actor who
// brought them, in another shot and in another film, also of two just opened, which are both at their first revision and in their
// first shot. It fails if they are sorted in every tick, or if an edit, the other shot or the other film goes unseen, paused or not.
void SortedOnceForAFilm() {
  Document doc(GameFilm());
  Recording recording = OnFoot(8);
  recording.doors = {Opened(kShutter, 1, 2), Opened(kHouse, 3, 4), Opened(5, 2, 6)};
  const int actor = AddRecordedWalk(&doc, 0, "cs_lucia", "Lucia", "", recording, MeasuredGaits()).item;
  FilmsDoors films;
  const auto all_there = [&](const Document& of, size_t count) {
    bool same = true;
    for (int tick = 0; tick < 200; ++tick) {
      const double frame = tick < 10 || tick >= 150 ? 405 : tick * 2.7;   // paused first, where it was paused before, and at last
      const std::vector<DoorWanted> wanted = DoorsWanted(of.shot(), frame);
      const std::vector<DoorWanted>& is = films.Wanted(of, frame);
      same = same && wanted.size() == count && std::equal(is.begin(), is.end(), wanted.begin(), wanted.end(), [](const DoorWanted& a, const DoorWanted& b) {
               return a.id == b.id && a.open == b.open && std::equal(a.at, a.at + 3, b.at);
             });
    }
    return same;
  };
  CHECK(all_there(doc, 3) && films.made() == 1);
  std::vector<WorldDoor>& doors = doc.EditShot("Put")->doors;
  for (int i = 0; i < 40; ++i) doors.insert(doors.begin(), Door(kHouse, {{i * 10, 0.5f}, {i * 10 + 5, 1}}));
  doors.push_back(Door(9, {{0, -1}}, 0, true));
  CHECK(all_there(doc, 4) && films.made() == 2);
  CHECK(doc.Undo() && all_there(doc, 3) && films.made() == 3);
  CHECK(doc.RemoveItem(actor, "Remove") && all_there(doc, 0) && films.made() == 4);
  CHECK(doc.Undo() && all_there(doc, 3) && films.made() == 5);
  Film* film = doc.EditFilm("Shot");
  film->shots.push_back(film->shots[0]);
  film->shots[1].doors.pop_back();
  CHECK(all_there(doc, 3) && films.made() == 6);
  doc.SelectShot(1);
  CHECK(all_there(doc, 2) && films.made() == 7);
  const Document other(doc.film());
  CHECK(all_there(other, 3) && films.made() == 8 && all_there(other, 3) && films.made() == 8);
  Film with_one = GameFilm(), with_three = GameFilm();
  with_one.shots[0].doors = {Door(kHouse, {{0, 0}, {60, 1}})};
  with_three.shots[0].doors = {Door(kShutter, {{0, 0}, {60, 1}}), Door(kHouse, {{0, 1}, {60, 0}}), Door(5, {{30, 0}, {90, 1}})};
  const Document one(with_one), three(with_three);
  CHECK(one.revision() == three.revision() && one.shot_index() == three.shot_index());
  films = FilmsDoors{};
  CHECK(all_there(one, 1) && films.made() == 1);
  CHECK(all_there(three, 3) && films.made() == 2);
  CHECK(all_there(one, 1) && films.made() == 3);
}

// The vault of the Cartel Heist as the tester's recording has it: at a cut a script puts its door wide open to the far side within two
// frames, has something else stand there while it is drilled, and shuts it again as fast before it is opened. The player saw a shut
// vault all that time. It fails if the film shows it open, or if a door somebody throws open to the far side is taken for that.
void AVaultPutAsideIsShut() {
  Shot shot;
  shot.doors = {Door(kHouse, {{25624, 0}, {25625, -0.2801238f}, {25626, -1}}),
                Door(kHouse, {{31938, -1}, {31939, -0.435759485f}, {31940, 0.0217678268f}, {31951, 0.0384173878f}, {32036, 0.127498046f}, {32262, 0.98f}, {32532, 1}})};
  CHECK(Wanted(shot, kHouse, 20000) == 0 && Wanted(shot, kHouse, 25625) == 0 && Wanted(shot, kHouse, 28800) == 0 && Wanted(shot, kHouse, 31939) == 0);
  CHECK(Wanted(shot, kHouse, 31951) > 0.03f && Wanted(shot, kHouse, 32100) > 0.13f && Wanted(shot, kHouse, 32100) < 0.98f && Wanted(shot, kHouse, 32700) == 1);
  // In one take, too.
  WorldDoor whole = shot.doors[0];
  whole.keys.insert(whole.keys.end(), shot.doors[1].keys.begin(), shot.doors[1].keys.end());
  shot.doors = {whole};
  CHECK(Wanted(shot, kHouse, 28800) == 0 && Wanted(shot, kHouse, 32700) == 1);
  // Pushed open to the far side over half a second it is open, and so is one that is thrown open and stays so, or falls shut again.
  shot.doors = {Door(kHouse, {{100, 0}, {130, -1}, {400, -1}, {402, 0}, {500, 0}, {540, 1}})};
  CHECK(Wanted(shot, kHouse, 300) == -1);
  shot.doors = {Door(kHouse, {{100, 0}, {102, -1}})};
  CHECK(Wanted(shot, kHouse, 300) == -1);
  shot.doors = {Door(kHouse, {{100, 0}, {102, -1}, {200, -1}, {260, 0}, {300, 0}, {340, 1}})};
  CHECK(Wanted(shot, kHouse, 150) == -1);
}

Walk TakeOf(int start, float seconds, const char* name) {
  Walk take;
  take.start = start;
  take.name = name;
  for (int i = 0; i <= 10; ++i) {
    BodyKey key;
    key.seconds = seconds * static_cast<float>(i) / 10.0f;
    key.place = {static_cast<float>(i), 0, static_cast<float>(start)};
    take.take.push_back(key);
  }
  return take;
}

// The doors of a take go along with it in time, and away with it; those of another actor's stay. A take that is put over an older
// one has its doors in place of those.
void GoesWithItsTake() {
  Item ann;
  ann.id = 2;
  ann.kind = ItemKind::Actor;
  ann.marked = true;
  ann.walks = {TakeOf(100, 2, "Take 1"), TakeOf(400, 2, "Take 2")};
  Shot shot;
  shot.length = 1000;
  shot.items = {ann};
  shot.doors = {Door(kShutter, {{120, 0}, {150, 1}}, 2), Door(kHouse, {{420, 0}, {450, 1}}, 2), Door(kHouse, {{0, -1}}, 0)};
  Shot moved = shot;
  std::vector<Walk> now = ann.walks;
  now[0].start = 200;
  CarryDoors(&moved.doors, 2, ann.walks, now, kFps);
  CHECK(moved.doors.size() == 3 && Wanted(moved, kShutter, 220) == 0 && Wanted(moved, kShutter, 250) == 1 && Near(Wanted(moved, kShutter, 235), 0.5f));
  CHECK(Wanted(moved, kHouse, 450) == 1 && Wanted(moved, kHouse, 300) == -1);
  Shot gone = shot;
  CarryDoors(&gone.doors, 2, ann.walks, {ann.walks[1]}, kFps);
  CHECK(gone.doors.size() == 2 && Wanted(gone, kShutter, 150) == -9 && Wanted(gone, kHouse, 450) == 1);
  Shot shifted = shot;
  ShiftDoors(&shifted.doors, 2, -130);
  CHECK(shifted.doors[0].keys.size() == 2 && shifted.doors[0].keys[0].frame == 0 && shifted.doors[0].keys[1].frame == 20 && shifted.doors[2].keys[0].frame == 0);

  Shot placed = shot;
  const Walk take = TakeOf(390, 3, "Take 3");
  PlaceDoors(&placed.doors, ann, take, {Door(kShutter, {{0, 1}, {60, 0}})}, kFps, MeasuredGaits());
  PlaceTake(&placed.items[0], take, {}, kFps, MeasuredGaits());
  // The take that was there goes on after it, with its door.
  const std::vector<Walk>& walks = placed.items[0].walks;
  CHECK(walks.size() == 3 && walks[1].name == "Take 3" && walks[1].start == 390 && walks[2].start > 400);
  if (walks.size() != 3) return;
  const int later = walks[2].start;
  CHECK(Wanted(placed, kShutter, 150) == 1 && Near(Wanted(placed, kShutter, 420), 0.5f) && Wanted(placed, kShutter, 450) == 0);
  CHECK(Wanted(placed, kHouse, later + 20) == 0 && Near(Wanted(placed, kHouse, later + 35), 0.5f) && Wanted(placed, kHouse, later + 50) == 1);
}

// A film that is cut has each door as it was at every frame that is left.
void Trimmed() {
  Shot whole;
  whole.length = 1000;
  whole.doors = {Door(kShutter, {{100, 0}, {200, 1}, {300, 0.5f}}), Door(kShutter, {{600, 0}, {700, 1}}), Door(kShutter, {{650, -1}}, 0, true),
                 Door(kHouse, {{400, 1}}, 0, true), Door(5, {{900, 0.25f}, {950, 1}}), Door(5, {{980, 0}, {990, 1}})};
  for (const auto& [first, last] : {std::pair{0, 999}, {150, 649}, {350, 500}, {350, 899}, {250, 640}, {0, 80}, {720, 890}, {960, 985}}) {
    Shot cut = whole;
    TrimDoors(&cut, first, last + 1);
    CHECK(DoorsWanted(cut, 0).size() == 3);
    for (int frame = first; frame <= last; ++frame) {
      for (const uint64_t id : {kShutter, kHouse, uint64_t{5}}) {
        const float was = Wanted(whole, id, frame), is = Wanted(cut, id, frame - first);
        if (!Near(was, is, 1e-3f)) CHECK(Near(was, is, 1e-3f));
      }
    }
    CHECK(true);
    for (const WorldDoor& door : cut.doors) CHECK(!door.keys.empty() && door.keys.front().frame >= 0 && door.keys.back().frame <= last - first);
  }
  // As a part of the whole trim.
  Shot shot = whole;
  CHECK(TrimShot(&shot, 150, 649, kFps, MeasuredGaits()) && Near(Wanted(shot, kShutter, 25), 0.75f));
}

// Of takes with one door that overlap where the film is cut the one that had it keeps it, however they stand in the list, also when it
// is cut once more. It fails if all of those that began before the cut count as one the other's equal, or if of two that end together
// the list says which was the last.
void CutWhereTwoOverlap() {
  Shot whole;
  whole.length = 1200;
  whole.doors = {Door(kHouse, {{300, 0}, {500, 0.9f}, {900, 0.2f}}), Door(kHouse, {{0, 1}, {450, 0.1f}, {600, 0.6f}}), Door(kShutter, {{200, 0}, {700, 1}}),
                 Door(kShutter, {{100, 0}, {700, 0.4f}}), Door(kShutter, {{150, 0}, {650, 0.7f}})};
  const auto same = [&](const Shot& cut, int first, int last) {
    bool all = true;
    for (int frame = first; frame <= last; ++frame) {
      for (const uint64_t id : {kHouse, kShutter}) all = all && Near(Wanted(whole, id, frame), Wanted(cut, id, frame - first), 1e-3f);
    }
    return all;
  };
  CHECK(Near(Wanted(whole, kHouse, 500), 0.9f) && Wanted(whole, kShutter, 800) == 1);
  Shot cut = whole;
  TrimDoors(&cut, 400, 1100);
  CHECK(same(cut, 400, 1099));
  Shot twice = cut;
  TrimDoors(&twice, 50, 700);
  CHECK(same(twice, 450, 1099));
}

// --- what is of a ride ---

BodySample Sits(double seconds) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {static_cast<float>(seconds) * 9, 0, 0};
  return sample;
}
// On foot until `in`, in the car until `out`, and on foot again up to 25 s.
Recording Drove(double in, double out, std::vector<RecordedDoor> doors) {
  Recording recording;
  recording.seconds = 25;
  recording.car_from = in;
  for (int i = 0; i <= 25 * 30; ++i) {
    const double t = i / 30.0;
    if (t >= in && t < out) {
      recording.car.push_back(Sits(t));
      continue;
    }
    BodySample walks = Sits(t < in ? in : out);
    walks.seconds = t;
    walks.place[2] = static_cast<float>(t < in ? t - in : t - out);
    recording.body.push_back(walks);
  }
  recording.doors = std::move(doors);
  return recording;
}
RecordedDoor Moves(uint64_t id, std::vector<RecordedDoor::Sample> samples) {
  RecordedDoor door;
  door.id = id;
  door.samples = std::move(samples);
  return door;
}
Recorded Drives(Document* doc, int car, int driver, const char* kit, const Recording& recording) {
  RecordedDriver who;
  who.item = driver;
  who.kit = kit;
  who.picked = driver != 0;
  return AddRecordedDrive(doc, car, "gauntlet", "Car", "", recording, MeasuredGaits(), &who);
}
const Item& ItemNow(const Document& doc, int id) {
  const std::vector<Item>& items = doc.shot().items;
  return *std::find_if(items.begin(), items.end(), [&](const Item& item) { return item.id == id; });
}
constexpr uint64_t kGate = 0x77, kAcross = 0x78;

// A gate opens for the car at 8 s; one more is still opening as they get out at 15 s; they get out and open the house's door. The walk
// is dragged over the ride and back without letting go, and all they do moved in time to the film's start and back: the gates are where
// they were, and the house's door is with the walk. It fails without the mark: the drag wipes what lies under the walk, or takes it along.
void TheWalkIsDraggedOverTheRide() {
  Document doc(GameFilm());
  const Recording recording = Drove(0, 15, {Moves(kGate, {{0, 0}, {8, 0}, {9, 1}, {25, 1}}), Moves(kAcross, {{0, 0}, {14, 0}, {16, 1}, {25, 1}}),
                                            Moves(kHouse, {{0, 0}, {20, 0}, {21, 1}, {25, 1}})});
  const Recorded made = Drives(&doc, 0, 0, "cs_lucia", recording);
  CHECK(made.item != 0 && made.driver != 0 && ItemNow(doc, made.driver).walks.size() == 1);
  if (ItemNow(doc, made.driver).walks.size() != 1) return;
  const Shot before = doc.shot();
  int rides = 0, walks = 0;
  for (const WorldDoor& door : before.doors) {
    CHECK(door.by == made.driver && (door.ride == 0 || door.ride == made.item));
    rides += door.ride != 0;
    walks += door.ride == 0;
  }
  CHECK(rides == 2 && walks == 2);   // the one that opens across the seam has a part in each
  int off = 0;
  for (int frame = 0; frame < 25 * kFps; ++frame) off += !Near(Wanted(before, kAcross, frame), Ramp(frame / 60.0, 14, 16));
  CHECK(off == 0);
  CHECK(Wanted(before, kGate, 450) == 0 && Wanted(before, kGate, 560) == 1 && Wanted(before, kHouse, 1190) == 0 && Wanted(before, kHouse, 1270) == 1);

  const std::vector<Walk> taken = ItemNow(doc, made.driver).walks;
  const auto drag_to = [&](int start) {
    std::vector<Walk> now = taken;
    now[0].start = start;
    CarryDoors(&doc, made.driver, ItemNow(doc, made.driver).walks, now, "Move walk", "drag");
    doc.EditItem(made.driver, "Move walk", "drag")->walks = now;
  };
  const int began = taken[0].start;
  for (int start = began; start >= 400; start -= 50) drag_to(start);
  CHECK(Wanted(doc.shot(), kGate, 450) == 0 && Wanted(doc.shot(), kGate, 560) == 1);
  CHECK(Wanted(doc.shot(), kHouse, 1190 - (began - 400)) == 0 && Wanted(doc.shot(), kHouse, 1270 - (began - 400)) == 1);
  for (int start = 400; start <= began; start += 50) drag_to(start);
  drag_to(began);
  doc.EndGesture();
  for (int frame = 0; frame < 25 * kFps; frame += 7) {
    for (const uint64_t id : {kGate, kAcross, kHouse}) off += !Near(Wanted(doc.shot(), id, frame), Wanted(before, id, frame), 1e-3f);
  }
  CHECK(off == 0);
  ShiftDoors(&doc, made.driver, -began, "Shift", "shift");
  CHECK(Wanted(doc.shot(), kGate, 450) == 0 && Wanted(doc.shot(), kGate, 560) == 1 && Wanted(doc.shot(), kHouse, 1270 - began) == 1);
  ShiftDoors(&doc, made.driver, began, "Shift", "shift");
  doc.EndGesture();
  CHECK(Wanted(doc.shot(), kGate, 450) == 0 && Near(Wanted(doc.shot(), kGate, 510), 0.5f, 0.03f));
  CHECK(Wanted(doc.shot(), kHouse, 1190) == 0 && Wanted(doc.shot(), kHouse, 1270) == 1);
}

// The gate goes with the bar of its drive, also there and back, and away with the drive, with the car, or with neither when somebody
// else gets the seat by hand. What was done on foot stays.
void TheGateGoesWithItsDrive() {
  Document doc(GameFilm());
  const Recording recording = Drove(0, 15, {Moves(kGate, {{0, 0}, {8, 0}, {9, 1}, {11, 1}, {12, 0}}), Moves(kHouse, {{0, 0}, {20, 0}, {21, 1}})});
  const Recorded made = Drives(&doc, 0, 0, "cs_lucia", recording);
  CHECK(made.item != 0 && doc.shot().doors.size() == 3);   // the gate's two, up and down
  if (doc.shot().doors.size() != 3) return;
  const auto drives_to = [&](std::vector<Drive> now) {
    CarryRideDoors(&doc, made.item, ItemNow(doc, made.item).drives, now, "Move drive", "bar");
    doc.EditItem(made.item, "Move drive", "bar")->drives = std::move(now);
  };
  std::vector<Drive> drives = ItemNow(doc, made.item).drives;
  CHECK(drives.size() == 1 && !drives[0].take.empty());
  for (const int start : {60, 120, 180}) {
    drives[0].start = start;
    drives_to(drives);
  }
  CHECK(Wanted(doc.shot(), kGate, 600) == 0 && Wanted(doc.shot(), kGate, 730) == 1 && Wanted(doc.shot(), kGate, 910) == 0);
  CHECK(Wanted(doc.shot(), kHouse, 1190) == 0 && Wanted(doc.shot(), kHouse, 1270) == 1);
  // A drive drawn beside it changes nothing.
  Drive drawn;
  drawn.start = 2000;
  drives.push_back(drawn);
  drives_to(drives);
  drives[0].start = 0;
  drives.pop_back();
  drives_to(drives);
  doc.EndGesture();
  CHECK(Wanted(doc.shot(), kGate, 450) == 0 && Wanted(doc.shot(), kGate, 600) == 1 && Wanted(doc.shot(), kGate, 730) == 0);
  const std::string text = FilmToText(doc.film());
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error) && FilmToText(read) == text && read.shots[0].doors.size() == 3);
  for (const WorldDoor& door : read.shots[0].doors) CHECK(door.ride == (door.id == kGate ? made.item : 0));
  // On foot by hand: the car drives on, and through its gate.
  Item* off = doc.EditItem(made.driver, "On foot");
  off->rides = 0;
  CHECK(Wanted(doc.shot(), kGate, 600) == 1 && doc.Undo());
  drives_to({});
  CHECK(Wanted(doc.shot(), kGate, 600) == -9 && Wanted(doc.shot(), kHouse, 1270) == 1 && doc.Undo() && Wanted(doc.shot(), kGate, 600) == 1);
  CHECK(doc.RemoveItem(made.item, "Remove") && Wanted(doc.shot(), kGate, 600) == -9 && Wanted(doc.shot(), kHouse, 1270) == 1);
  CHECK(FilmToText(doc.film()).find("\"ride\"") == std::string::npos && doc.Undo() && Wanted(doc.shot(), kGate, 600) == 1);
}

// Two drive the car of the film one after the other, each in a take of their own: the gate of the first drive goes with it, and the
// door the first one opened on foot stays, for they still walk to it. It fails if only those lose doors who are in the new recording,
// or have nothing else to do.
void AnotherDrivesTheCar() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann"), bob = doc.AddItem(ItemKind::Actor, "Bob");
  const Recording hers = Drove(5, 25, {Moves(kHouse, {{0, 0}, {2, 0}, {3, 1}}), Moves(kGate, {{0, 0}, {10, 0}, {11, 1}, {14, 1}, {15, 0}})});
  const Recorded first = Drives(&doc, 0, ann, "a_f_test", hers);
  CHECK(first.driver == ann && Wanted(doc.shot(), kGate, 720) == 1 && Wanted(doc.shot(), kHouse, 200) == 1);
  const Recorded second = Drives(&doc, first.item, bob, "a_m_test", Drove(0, 25, {Moves(kShutter, {{0, 0}, {10, 0}, {11, 1}})}));
  CHECK(second.item == first.item && second.driver == bob && !ItemNow(doc, ann).walks.empty() && ItemNow(doc, ann).rides == 0);
  CHECK(Wanted(doc.shot(), kGate, 720) == -9 && Wanted(doc.shot(), kHouse, 200) == 1 && Wanted(doc.shot(), kShutter, 720) == 1);
  // Also when somebody had put her on another seat of it meanwhile.
  CHECK(doc.Undo());
  doc.EditItem(ann, "Seat")->seat = 1;
  Drives(&doc, first.item, bob, "a_m_test", Drove(0, 25, {}));
  CHECK(Wanted(doc.shot(), kGate, 720) == -9 && Wanted(doc.shot(), kHouse, 200) == 1);
}

// --- what there is room for ---

// So many doors are near on a long way through a town that there is no room for more: those that did nothing go, longest gone first,
// and the garage at its end is in the recording, as are the one that moved and the one that was passed at its beginning.
void ALongWayThroughTown() {
  WorldDoorLog log;
  const double tick = 1 / 10.0;
  double now = 0;
  uint64_t next = 100000;
  for (; now < 200; now += tick) {
    std::vector<WorldDoorLook> near_by;
    for (int i = 0; i < 5; ++i) near_by.push_back(Seen(next++, 0, 500));
    if (now < 5) near_by.push_back(Seen(kHouse, now < 2 ? 0.0f : 1.0f, 500));
    if (now < 5) near_by.push_back(Seen(kShutter, 0.5f, 1));
    log.Look(now, near_by, {{0, 0, 0}});
    CHECK(log.seen() <= WorldDoorLog::kMostSeen);
  }
  for (int i = 0; i <= 20; ++i, now += tick) log.Look(now, {Seen(9, static_cast<float>(i) / 20, 500)}, {});
  const std::vector<RecordedDoor> kept = log.Kept();
  CHECK(kept.size() == 3 && !log.left_out().came && log.left_out().kept == 0);
  CHECK(std::count_if(kept.begin(), kept.end(), [](const RecordedDoor& door) { return door.id == 9 && door.samples.back().open == 1; }) == 1);
  // With all of them passed there is none to go, and it says so.
  WorldDoorLog all;
  for (uint64_t id = 1; id <= WorldDoorLog::kMostSeen + 5; ++id) all.Look(static_cast<double>(id), {Seen(id, 0, 1)}, {{0, 0, 0}});
  CHECK(all.seen() == WorldDoorLog::kMostSeen && all.left_out().came && all.left_out().kept == WorldDoorLog::kMostSeen - WorldDoorLog::kMostKept);
  all.Clear();
  CHECK(all.seen() == 0 && !all.left_out().came);
}

// People of the street pass more doors than are kept: those of the person and the other lead are among them, whatever their number.
void TheLeadsOwnDoorsFirst() {
  WorldDoorLog log;
  std::vector<WorldDoorLook> doors;
  std::vector<DoorPasser> people;
  for (int i = 1; i <= 600; ++i) {
    doors.push_back(Seen(static_cast<uint64_t>(i), 0, static_cast<float>(i) * 10));
    if (i <= 590) people.push_back({{static_cast<float>(i) * 10, 0, 0}});
  }
  log.Look(0, doors, people);
  people.push_back({{6000, 0, 0}, true});   // one nobody else passed, and one somebody of the street had passed already
  people.push_back({{5900, 0, 0}, true});
  doors[2].open = 1;
  log.Look(1, doors, people);
  const std::vector<RecordedDoor> kept = log.Kept();
  const auto has = [&](uint64_t id) { return std::any_of(kept.begin(), kept.end(), [&](const RecordedDoor& door) { return door.id == id; }); };
  CHECK(kept.size() == WorldDoorLog::kMostKept && kept[0].id == 3 && !kept[0].stood && has(600) && has(590) && !has(589));
  CHECK(log.left_out().kept == 591 - WorldDoorLog::kMostKept);
}

// A door that opens and shuts more often than there is room for stands from then on, and does not creep to where it was last seen.
void OpensAndShutsForever() {
  WorldDoorLog log;
  double now = 0;
  const double tick = 1 / 60.0;
  for (int i = 0; i < 8000; ++i, now += tick) log.Look(now, {Seen(kHouse, static_cast<float>(std::abs(i % 50 - 25)) / 25)}, {});
  const double busy = now;
  for (; now < busy + 60; now += tick) log.Look(now, {Seen(kHouse, 0)}, {});
  const std::vector<RecordedDoor> kept = log.Kept();
  CHECK(kept.size() == 1 && kept[0].samples.size() <= WorldDoorLog::kMostSamples && log.left_out().moves == 1);
  Shot shot;
  shot.doors = DoorsOfTake(kept, kFps, 0);
  const double ends = kept[0].samples.back().seconds;
  CHECK(ends > 90 && ends < busy);
  const float stands = Wanted(shot, kHouse, std::ceil(ends * kFps) + 1);
  for (double t = ends + 0.1; t < now; t += 0.5) CHECK(Wanted(shot, kHouse, t * kFps) == stands);
}

// A gate opens for a car, which is far beyond the 60 m by the time it shuts again. One that has not moved is not looked at from there.
void TheGateShutsBehindTheCar() {
  WorldDoorLog log;
  for (int tick = 0; tick <= 600; ++tick) {
    const double seconds = tick / 60.0;
    const float car[3] = {static_cast<float>(std::max(0.0, seconds - 3) * 25), 0, 0};
    WorldDoorLook gate, house, far;
    gate.id = 1;
    gate.open = static_cast<float>(seconds < 5 ? std::clamp(seconds - 1, 0.0, 1.0) : std::clamp((9 - seconds) / 4, 0.0, 1.0));
    house.id = 2;
    house.at[1] = 10;
    far.id = 3;
    far.at[1] = 500;
    const std::vector<WorldDoorLook> looks = log.ToLookAt({gate, house, far}, car, nullptr);
    CHECK(looks.size() == (std::hypot(car[0], 10.0f) <= kDoorsSeenWithin ? 2u : 1u));
    log.Look(seconds, looks, {});
  }
  const std::vector<RecordedDoor> kept = log.Kept();
  CHECK(log.seen() == 2 && kept.size() == 1);
  if (kept.size() != 1) return;
  CHECK(kept[0].id == 1 && kept[0].samples.back().open == 0 && kept[0].samples.back().seconds > 8.9);
  // The picture alone has it near as well, and with neither known none is.
  const float there[3] = {0, 450, 0};
  WorldDoorLook far;
  far.id = 3;
  far.at[1] = 500;
  CHECK(WorldDoorLog{}.ToLookAt({far}, nullptr, there).size() == 1 && WorldDoorLog{}.ToLookAt({far}, nullptr, nullptr).empty());
}

// One of the game's doors, with the places where its lock is said: its own, over that the scripts', over that those which go as a
// script says something, and over all who holds it.
struct Game {
  WorldDoorNow now;
  bool own_locks = false;
  bool closes = false;        // it shuts by itself, a bit each tick
  int told = 0;
  Game() { now.there = now.kept = true; }
  void Locks() { now.locked = !now.held && (now.over_says ? now.over_locks : now.script_says ? now.script_locks : own_locks); }
  void OverSays(bool locks) {
    now.over_says = true;
    now.over_locks = locks;
    Locks();
  }
  void Says(bool locks, uint32_t script = 99) {   // the director's
    now.script_says = true;
    now.script_locks = locks;
    if (now.script == 0) now.script = script;
    now.over_says = now.over_locks = false;
    Locks();
  }
  // The script ends that said something first.
  void Ends() {
    now.script_says = now.script_locks = false;
    now.script = 0;
    Locks();
  }
  void Hear(const HeldWorldDoor::Tell& tell) {
    using Lock = HeldWorldDoor::Lock;
    if (tell.unlock) Says(false);
    if (tell.open) {
      ++told;
      if (!now.held && !now.broken && (!now.locked || tell.to == 0)) now.open = tell.to;
    }
    if (tell.lock == Lock::Says) Says(true);
    if (tell.lock == Lock::NobodySays || tell.lock == Lock::Unsaid) {
      now.script_says = now.script_locks = false;
      if (tell.lock == Lock::NobodySays) now.script = 0;
      Locks();
    }
  }
  void Film(HeldWorldDoor* held, float wanted) {
    Hear(held->Film(wanted, now, [] { return true; }));
  }
  void Back(HeldWorldDoor* held) {
    Hear(held->Back(now));
    if (held->LockAgain(now)) Says(true);
  }
  void Holds(bool holds) {
    now.held = holds;
    Locks();
  }
  void Tick() {
    if (closes) now.open = std::max(0.0f, now.open - 0.05f);
  }
};

// As the plugin that goes writes it down and the next one reads it.
HeldWorldDoor HandedOn(const HeldWorldDoor& held) {
  LeftGame left;
  left.doors.push_back(held.Leave(0x25A));
  const LeftGame read = ReadLeftGame(LeftGameText(left));
  CHECK(read.doors.size() == 1);
  return read.doors.empty() ? HeldWorldDoor{} : HeldWorldDoor::Left(read.doors[0]);
}

// A shutter that shuts by itself stays where the film has it, and one the film has as it is by itself is never touched.
void ToldInEveryTick() {
  Game game;
  game.closes = true;
  HeldWorldDoor held;
  int asked = 0;
  const auto may = [&] {
    ++asked;
    return true;
  };
  for (int i = 0; i < 20; ++i) {
    game.Hear(held.Film(0, game.now, may));
    game.Tick();
  }
  CHECK(game.told == 0 && !held.touched() && asked == 0);
  for (int i = 0; i < 100; ++i) {
    game.Hear(held.Film(1, game.now, may));
    CHECK(game.now.open == 1);
    game.Tick();
  }
  game.Hear(held.Film(0, game.now, may));
  CHECK(game.now.open == 0 && held.touched() && asked == 1);
  // Where the game has no room for one more it is left alone, and tried again.
  Game full;
  HeldWorldDoor waits;
  full.Hear(waits.Film(1, full.now, [] { return false; }));
  CHECK(full.told == 0 && !waits.touched());
  full.Film(&waits, 1);
  CHECK(full.now.open == 1);
}

// Every door is given back as it was, the lock too, whoever said it and wherever, also one that stood open and locked; by this
// plugin or by the next. And a second time changes nothing.
void GivenBack() {
  for (int kind = 0; kind < 2 * 4 * 3 * 2 * 2 * 2; ++kind) {
    const bool own = kind % 2 != 0, handed = kind / 2 % 2 != 0;
    const int says = kind / 4 % 4;   // nobody, a script that it is locked, a script that it is not, one that says other things
    const int over = kind / 16 % 3;  // over that nothing, that it is locked, that it is not
    const float open = kind / 48 % 2 ? -0.4f : 0.0f, wanted = kind / 96 % 2 ? 0.0f : 1.0f;
    Game game;
    game.own_locks = own;
    game.now.script_says = says == 1 || says == 2;
    game.now.script_locks = says == 1;
    game.now.script = says ? 7 : 0;
    game.now.over_says = over != 0;
    game.now.over_locks = over == 1;
    game.now.open = open;
    game.Locks();
    const WorldDoorNow before = game.now;
    HeldWorldDoor held;
    for (int i = 0; i < 10; ++i) game.Film(&held, wanted);
    CHECK(game.now.open == wanted && held.touched() == (open != wanted));
    if (!held.touched()) continue;
    CHECK(((held.Leave(1).how & LeftDoor::kUnlocked) != 0) == (before.locked && wanted != 0));
    if (handed) held = HandedOn(held);
    game.Back(&held);
    CHECK(game.now.open == before.open && game.now.locked == before.locked && !held.touched());
    // A lock that was over the scripts' word and went with ours is one of ours now.
    if (over != 1) {
      CHECK(game.now.script_says == before.script_says && game.now.script_locks == before.script_locks && game.now.script == before.script);
      CHECK(game.now.over_says == before.over_says);
    }
    const int told = game.told;
    CHECK(!held.Back(game.now).any() && !held.LockAgain(game.now) && game.told == told);
  }
}

// What the game and its scripts do with the lock while the film has the door open is theirs when it is given back.
void TheLockComesAndGoes() {
  // Its own comes back as the script goes that was told of ours, and is taken off again.
  Game game;
  game.own_locks = true;
  game.Locks();
  HeldWorldDoor held;
  game.Film(&held, 0.5f);
  CHECK(!game.now.locked && game.now.open == 0.5f);
  game.Ends();
  CHECK(game.now.locked);
  game.Film(&held, 0.6f);
  CHECK(!game.now.locked && game.now.open == 0.6f);
  HeldWorldDoor opened = held;
  Game day = game;
  game.Back(&held);
  CHECK(game.now.locked && !game.now.script_says && game.now.script == 0 && game.now.open == 0);
  // The game unlocks it meanwhile, as it does a shop's in the morning: it stays unlocked.
  day.own_locks = false;
  day.Back(&opened);
  CHECK(!day.now.locked && !day.now.script_says && day.now.open == 0);

  // It is locked only after the film's first touch, by the game or by a mission: taken off for the film, and back after it.
  for (const int by : {0, 1, 2}) {
    Game late;
    HeldWorldDoor its;
    late.Film(&its, 1);
    if (by == 0) late.own_locks = true;
    if (by == 1) late.Says(true, 7);
    if (by == 2) late.OverSays(true);
    late.Locks();
    CHECK(late.now.locked);
    for (int i = 0; i < 3; ++i) late.Film(&its, 1);
    CHECK(!late.now.locked && late.now.open == 1);
    late.Back(&its);
    CHECK(late.now.locked && late.now.open == 0 && (by != 0 || !late.now.script_says));
  }
  // Locked by the game and unlocked for the film, and then locked over that: what is kept of the scripts' word is not our own.
  Game twice;
  twice.own_locks = true;
  twice.Locks();
  HeldWorldDoor both;
  twice.Film(&both, 1);
  twice.OverSays(true);
  twice.Film(&both, 1);
  CHECK(!twice.now.locked);
  twice.Back(&both);
  CHECK(twice.now.locked && !twice.now.script_says && twice.now.script == 0);

  // Something else is said over ours by then: it stays, whether that is a lock or none.
  for (const bool locks : {false, true}) {
    Game other;
    other.Says(true, 7);
    HeldWorldDoor its;
    other.Film(&its, 1);
    other.OverSays(locks);
    other.Back(&its);
    CHECK(other.now.over_says && other.now.locked == locks && !other.now.script_says && other.now.open == 0);
  }
  // Or a script says that it is locked, where we had said that it is not, and the film has it shut: it stays locked.
  Game spoken;
  spoken.own_locks = true;
  spoken.Locks();
  HeldWorldDoor shut;
  spoken.Film(&shut, 1);
  spoken.Film(&shut, 0);
  spoken.Says(true);
  spoken.own_locks = false;
  spoken.Back(&shut);
  CHECK(spoken.now.locked && spoken.now.script_locks);
  // One that stood open and unlocked and was locked while the film had it shut stays so.
  Game closed;
  closed.now.open = 0.8f;
  HeldWorldDoor was_open;
  closed.Film(&was_open, 0);
  closed.own_locks = true;
  closed.Locks();
  closed.Back(&was_open);
  CHECK(closed.now.locked && closed.now.open == 0 && !closed.now.script_says && !was_open.touched());

  // A mission's lock goes with the mission: nobody says it again in its name, also not when the game's own had to be taken off since.
  for (const bool again : {false, true}) {
    Game mission;
    mission.Says(true, 7);
    HeldWorldDoor theirs;
    mission.Film(&theirs, 1);
    CHECK(!mission.now.locked && mission.now.script == 7);
    mission.Ends();
    mission.own_locks = again;
    mission.Locks();
    mission.Film(&theirs, 1);
    CHECK(!mission.now.locked && mission.now.script == (again ? 99u : 0u));
    mission.own_locks = false;
    mission.Back(&theirs);
    CHECK(!mission.now.locked && !mission.now.script_says && mission.now.script == 0 && mission.now.open == 0);
  }

  // Nor when another script has said something of the door by then.
  Game next;
  next.Says(true, 7);
  HeldWorldDoor its;
  next.Film(&its, 1);
  next.Ends();
  next.Says(false, 5);
  next.Back(&its);
  CHECK(!next.now.locked && !next.now.script_locks && next.now.open == 0);

  // One the game opened in another place than the script's is never locked by giving it back.
  Game open;
  open.Says(true, 7);
  open.OverSays(false);
  HeldWorldDoor kept;
  open.Film(&kept, 1);
  open.Back(&kept);
  CHECK(!open.now.locked && open.now.script_locks && open.now.open == 0);
}

// Held by something for a while it is asked now and then, and follows again after; gone and back it is held on.
void RefusedAndGone() {
  Game game;
  game.Holds(true);
  HeldWorldDoor held;
  for (int i = 0; i < 90; ++i) game.Film(&held, 1);
  CHECK(game.told == 3 && game.now.open == 0);
  game.Holds(false);
  game.Film(&held, 1);
  CHECK(game.now.open == 1);
  game.now.there = false;
  CHECK(!held.Film(0.5f, game.now, [] { return true; }).any() && held.touched());
  game.now.there = true;
  game.now.open = 0;
  game.Film(&held, 0.5f);
  CHECK(game.now.open == 0.5f);
  // Its object is far away: it is given back all the same. Not when the game has forgotten it.
  game.now.there = false;
  HeldWorldDoor far = held;
  game.Back(&far);
  CHECK(game.now.open == 0 && !far.touched());
  game.now.kept = false;
  CHECK(!held.Back(game.now).any() && !held.touched());
  // One that is broken by then has only its lock back, and is not asked for again.
  Game broken;
  broken.own_locks = true;
  broken.Locks();
  HeldWorldDoor off;
  broken.Film(&off, 1);
  broken.now.broken = true;
  const int told = broken.told;
  broken.Back(&off);
  CHECK(!off.touched() && broken.told == told && broken.now.locked && !broken.now.script_says);
}

// A passer-by has a hand on it as the film is closed: it is asked for again until they let go, with its lock, by this plugin or the
// next. The lock does not go back before that, or it would stand open and locked.
// The leaf of a door that a truck drove through. Fails if it stands still, goes through the ground, against the truck or on for ever,
// if it does not lie flat in the end, or if two that break together fly as one.
void TheLeavesFlyIn() {
  DoorBreak door;
  door.id = 7;
  door.frame = 100;
  door.push[0] = -12.0f;
  door.push[2] = -4.0f;
  const float at[3] = {-942.0f, 3.96f, 1248.0f};
  CHECK(!DoorLeafAt(door, at, 250, 0, -kLeafReady - 1).wanted && !DoorLeafAt(door, at, 250, 0, kLeafLies + 1).wanted);
  const DoorLeafNow before = DoorLeafAt(door, at, 250, 0, -0.5);
  CHECK(before.wanted && !before.flies && before.position[1] < at[1] - 10);
  for (int which = 0; which < 5; ++which) {
    float last = -1;
    for (double t = 0; t <= 5; t += 0.02) {
      const DoorLeafNow now = DoorLeafAt(door, at, 250, which, t);
      const float gone = -((now.position[0] - at[0]) * 12 + (now.position[2] - at[2]) * 4) / std::hypot(12.0f, 4.0f);
      CHECK(now.flies && now.position[1] >= at[1] && now.position[1] < at[1] + 1.5f && gone >= last - 0.001f && gone < 20);
      CHECK(std::fabs(now.tilt[0]) <= 180.0f);
      last = gone;
    }
    const DoorLeafNow lies = DoorLeafAt(door, at, 250, which, 5), later = DoorLeafAt(door, at, 250, which, 9);
    CHECK(last > 4 && std::fabs(std::fabs(lies.tilt[0]) - 90) < 0.1f && lies.position[1] == at[1] && lies.position[0] == later.position[0]);
  }
  const DoorLeafNow first = DoorLeafAt(door, at, 250, 0, 1), second = DoorLeafAt(door, at, 250, 1, 1);
  CHECK(std::hypot(first.position[0] - second.position[0], first.position[2] - second.position[2]) > 0.5f);
  // Hit from the other side it goes the other way, and its top over that way too.
  DoorBreak other = door;
  other.push[0] = 12;
  other.push[2] = 4;
  CHECK(DoorLeafAt(other, at, 250, 0, 1).position[0] > at[0] && DoorLeafAt(other, at, 250, 0, 5).tilt[0] * DoorLeafAt(door, at, 250, 0, 5).tilt[0] < 0);
}

void TheFrontBursts() {
  FrontDoor left, right, slow, late;
  left.frame = 100;
  left.at[0] = -941.7f, left.at[1] = 3.96f, left.at[2] = 1246.9f;
  left.heading = 250;
  left.push[0] = -12, left.push[2] = -4;
  right = left;
  right.frame = 98;
  right.at[0] = -942.5f, right.at[2] = 1249.0f;
  slow = left;
  slow.push[0] = -2, slow.push[2] = 0;
  late = left;
  late.frame = 400;
  CHECK(FrontsOf({}, 30).empty() && FrontsOf({slow}, 30).empty());
  CHECK(FrontsOf({left, right, late}, 30).size() == 2);
  const std::vector<Front> fronts = FrontsOf({left, right}, 30);
  CHECK(fronts.size() == 1 && fronts[0].frame == 98 && fronts[0].half > 2 && fronts[0].half < 3);
  // It runs from one door to the other.
  CHECK(std::fabs(fronts[0].along[0] * -0.8f + fronts[0].along[1] * 2.1f) / std::hypot(0.8f, 2.1f) > 0.95f);
  int low = 0, high = 0;
  for (int which = 0; which < kFrontPieces; ++which) {
    CHECK(!FrontPieceAt(fronts[0], which, -kLeafReady - 1).wanted && !FrontPieceAt(fronts[0], which, kLeafLies + 1).wanted);
    const DoorLeafNow before = FrontPieceAt(fronts[0], which, -0.01);
    CHECK(before.wanted && !before.flies && before.position[1] < -20);
    DoorLeafNow last = FrontPieceAt(fronts[0], which, 0.15);
    CHECK(last.flies);
    for (double t = 0.16; t <= 4; t += 0.01) {
      const DoorLeafNow now = FrontPieceAt(fronts[0], which, t);
      const float step = std::hypot(now.position[0] - last.position[0], now.position[2] - last.position[2]);
      CHECK(now.position[1] >= 3.96f && now.position[1] < 8 && step < 0.2f && std::fabs(now.position[1] - last.position[1]) < 0.12f);
      CHECK(now.position[0] <= last.position[0] + 0.02f && std::fabs(now.tilt[0]) <= 180);
      last = now;
    }
    CHECK(last.position[1] == 3.96f && std::fabs(last.tilt[0]) < 0.1f && std::fabs(last.tilt[1]) < 0.1f);
    const float far = std::hypot(last.position[0] - fronts[0].middle[0], last.position[2] - fronts[0].middle[2]);
    if (far < 5) ++low;
    if (far > 7) ++high;
  }
  CHECK(low > 3 && high > 3);
}

// Reproduces the exact Cartel Heist bank crash: a 7.40 x 3.09 m Police Riot backing at ~12.5 m/s into three glass doors
// whose rear bumper is already past the doorway plane at the break frame. Fails if any corner of any leaf or front shard
// penetrates the truck's hull at any moment from impact through rest.
void LeavesAndShardsClearTheTruck() {
  HitVehicle hit;
  hit.size = {7.40f, 3.09f};
  hit.height = 3.0f;
  hit.from = 2187.0;
  hit.rate = 60.0;
  const float hdg = -1.92f;   // forward (+0.94, +0.34), backing along (-0.94, -0.34)
  const float way[2] = {std::sin(hdg), std::cos(hdg)};   // (-0.940, -0.342)
  // Start at f=2187 with center at [-939.28, 3.97, 1249.73] (rear bumper already ~0.45 m past doorway!).
  for (int i = 0; i <= 180; ++i) {
    const float t = static_cast<float>(i) / 60.0f;
    const float dist = t < 0.7f ? 12.2f * t : (12.2f * 0.7f + 4.0f + std::min(1.8f, 3.0f * (t - 0.7f)));
    HitVehicle::Sample s;
    s.position[0] = -939.28f + way[0] * dist;
    s.position[1] = 3.97f;
    s.position[2] = 1249.73f + way[1] * dist;
    s.heading = hdg;
    hit.samples.push_back(s);
  }
  const auto inside_hull = [&](const PropBox& box, const DoorLeafNow& now, double frame) {
    const double idx = std::clamp(frame - hit.from, 0.0, static_cast<double>(hit.samples.size() - 1));
    const size_t i = std::min(hit.samples.size() - 2, static_cast<size_t>(std::floor(idx)));
    const float u = static_cast<float>(idx - static_cast<double>(i));
    float vp[3];
    for (int c = 0; c < 3; ++c) vp[c] = hit.samples[i].position[c] + (hit.samples[i + 1].position[c] - hit.samples[i].position[c]) * u;
    const float vfwd[2] = {-std::sin(hdg), -std::cos(hdg)}, vrgt[2] = {std::cos(hdg), -std::sin(hdg)};
    float corners[8][3];
    PropCorners(box, now.position, now.heading, now.tilt, corners);
    for (int k = 0; k < 8; ++k) {
      if (corners[k][1] >= vp[1] + hit.height) continue;
      const float dx = corners[k][0] - vp[0], dz = corners[k][2] - vp[2];
      const float along = dx * vfwd[0] + dz * vfwd[1];
      const float across = dx * vrgt[0] + dz * vrgt[1];
      if (std::fabs(along) < hit.size.length * 0.5f && std::fabs(across) < hit.size.width * 0.5f) return true;
    }
    return false;
  };
  const PropBox box_left{{-1.023f, -0.09f, -0.01f}, {0.0f, 0.09f, 2.20f}};
  const PropBox box_right{{0.0f, -0.09f, -0.01f}, {1.011f, 0.09f, 2.20f}};
  struct Case { float at[3]; double frame; PropBox box; };
  const Case cases[3] = {
      {{-941.709f, 3.962f, 1246.890f}, 2188.0, box_left},
      {{-942.395f, 3.962f, 1248.769f}, 2187.0, box_right},
      {{-942.473f, 3.962f, 1248.971f}, 2188.0, box_left},
  };
  std::vector<FrontDoor> fdoors;
  for (int i = 0; i < 3; ++i) {
    DoorBreak door;
    door.id = static_cast<uint64_t>(i + 1);
    door.frame = cases[i].frame;
    door.push[0] = way[0] * 12.2f;
    door.push[2] = way[1] * 12.2f;
    door.vehicle = 16;
    const PiecePath path = BuildDoorLeafPath(door, cases[i].at, 70.0f, cases[i].box, i, &hit, 60);
    for (int f = 0; f <= 180; ++f) {
      const double sec = static_cast<double>(f) / 60.0;
      const DoorLeafNow now = path.At(sec);
      CHECK(now.flies && now.position[1] >= 3.95f && !inside_hull(cases[i].box, now, door.frame + f));
    }
    const DoorLeafNow rest = path.At(3.0);
    CHECK(std::fabs(std::fabs(rest.tilt[0]) - 90.0f) < 0.2f && rest.position[1] == cases[i].at[1]);
    FrontDoor fd;
    fd.frame = door.frame;
    fd.heading = 70.0f;
    fd.vehicle = 16;
    std::copy_n(cases[i].at, 3, fd.at);
    std::copy_n(door.push, 3, fd.push);
    fdoors.push_back(fd);
  }
  const std::vector<Front> fronts = FrontsOf(fdoors, 60);
  CHECK(fronts.size() == 1 && fronts[0].vehicle == 16);
  const PropBox shard_box{{-0.38f, -0.42f, -0.04f}, {0.38f, 0.42f, 0.05f}};
  for (int k = 0; k < kFrontPieces; ++k) {
    const PiecePath path = BuildFrontPiecePath(fronts[0], shard_box, k, &hit, 60);
    for (int f = 0; f <= 180; ++f) {
      const DoorLeafNow now = path.At(static_cast<double>(f) / 60.0);
      if (now.flies) CHECK(!inside_hull(shard_box, now, fronts[0].frame + f));
    }
  }
}

void HeldAsTheFilmCloses() {
  for (const double lets_go : {0.0, 3.0, 30.0}) {
    for (const bool handed : {false, true}) {
      Game game;
      game.own_locks = true;
      game.Locks();
      HeldWorldDoor held;
      game.Film(&held, 1);
      game.Holds(true);
      game.Back(&held);
      CHECK(held.touched() && !game.now.locked && game.now.open == 1 && !held.LockAgain(game.now));
      if (handed) held = HandedOn(held);
      DoorsAskedAgain again;
      again.Begin(500);
      int asked = 0;
      double last = 0;
      for (int tick = 1; tick <= 3600; ++tick) {
        const double seconds = tick / 60.0;
        if (seconds >= lets_go && game.now.held) game.Holds(false);
        if (!again.Due(500 + seconds)) continue;
        ++asked;
        last = seconds;
        game.Back(&held);
        if (!held.touched()) again.Stop();
      }
      CHECK(!again.on());
      if (lets_go < DoorsAskedAgain::kFor) {
        CHECK(!held.touched() && game.now.open == 0 && game.now.locked && !game.now.script_says);
        CHECK(last >= lets_go && last < lets_go + 2 * DoorsAskedAgain::kEvery);
      } else {
        // Not for ever, and the film goes on from what it was before.
        CHECK(held.touched() && asked > 30 && asked < 60 && last < DoorsAskedAgain::kFor + 2 * DoorsAskedAgain::kEvery);
        game.Film(&held, 0.7f);
        game.Back(&held);
        CHECK(!held.touched() && game.now.open == 0 && game.now.locked);
      }
    }
  }
}

// What the game's record says, bit by bit.
void AsTheGameSaysIt() {
  WorldDoorRecord record;
  record.object = true;
  record.open = 0x3800;
  WorldDoorNow now = NowOf(record);
  CHECK(now.there && now.kept && now.open == 0.5f && !now.locked && !now.held && !now.broken && !now.told);
  CHECK(!now.script_says && !now.over_says && now.script == 0);
  record.is = 1u | 1u << 21;
  record.use = 3;
  now = NowOf(record);
  CHECK(now.locked && now.held && !now.broken && now.told);
  record.is = 1u << 19 | 1u << 21;   // somebody has it off its hinges yet
  CHECK(NowOf(record).held && !NowOf(record).broken);
  for (const uint32_t broken : {1u << 19, 1u << 20, 1u << 20 | 1u << 21}) {
    record.is = broken;
    CHECK(NowOf(record).broken && !NowOf(record).held);
  }
  record.is = 0;
  record.use = 1;
  // What one says counts only where it says something of it.
  record.scripts = {8, 9};
  record.over[0] = {0, 1};
  record.over[1] = {2, 3};
  now = NowOf(record);
  CHECK(!now.told && !now.script_says && !now.script_locks && now.script != 0 && !now.over_says && !now.over_locks);
  record.script = 5;
  record.scripts = {1, 1};
  record.over[2] = {1, 0};
  now = NowOf(record);
  CHECK(now.script_says && now.script_locks && now.script == 5 && now.over_says && !now.over_locks);
  record.over[0] = {1, 1};
  CHECK(!NowOf(record).over_locks);   // the highest counts
  record.over[2] = {};
  CHECK(NowOf(record).over_says && NowOf(record).over_locks);
  // Pushed over its stop it is wide open; with no number it is none.
  record.open = 0x3E00;
  CHECK(NowOf(record).open == 1);
  record.open = 0xC000;
  CHECK(NowOf(record).open == -1);
  record.open = 0x7E00;
  CHECK(!NowOf(record).there && !NowOf(record).kept);
  record.open = 0;
  record.object = false;
  CHECK(!NowOf(record).there && NowOf(record).kept);
  // Of the scripts' word it matters to whom the rest of it belongs: only of the lock nothing is said any more.
  Game game;
  game.own_locks = true;
  game.now.script = 0xFFFFFFFF;
  game.Locks();
  HeldWorldDoor held;
  CHECK(held.Film(1, game.now, [] { return true; }).unlock);
  game.now.script = 99;
  game.Says(false);
  CHECK(held.Back(game.now).lock == HeldWorldDoor::Lock::Unsaid);
}

// A drive through the whole city, hundreds of doors in every street and a film that moves them all: the game keeps a record of each
// that was told something for the rest of the session, and ends itself when a door comes and none is left.
void AWholeSession() {
  constexpr int kStore = 1250, kStreet = 400;
  std::vector<uint8_t> records(kStore, 0);
  int places = 2478 - 300, moved = 0;
  for (int street = 0; street < 12; ++street) {
    std::vector<size_t> here;
    for (size_t i = 0; i < records.size() && here.size() < kStreet; ++i) {
      if (records[i] != 0) continue;
      records[i] = 1;
      here.push_back(i);
    }
    CHECK(here.size() == kStreet);
    for (int tick = 0; tick < 5; ++tick) {
      DoorRoom room;
      room.places = places;
      for (const uint8_t use : records) room.Count(use);
      for (const size_t i : here) {
        const bool told = (records[i] & 2) != 0;
        if (told || !room.Take(told)) continue;
        records[i] |= 2;
        --places;
        ++moved;
      }
    }
    for (uint8_t& use : records) use &= 2;
    CHECK(std::count(records.begin(), records.end(), uint8_t{0}) >= kStreet + DoorRoom::kLeftForTheGame);
  }
  CHECK(moved > kStreet && moved < kStore - kStreet);
  // One that has its record already may always be told more, and of the two the one that has less left decides.
  DoorRoom room;
  CHECK(room.Take(true) && !room.Take(false) && room.records == 0);
  room.records = 1000;
  room.places = DoorRoom::kLeftForTheGame + 30;
  int taken = 0;
  for (int i = 0; i < 400; ++i) taken += room.Take(false) ? 1 : 0;
  CHECK(taken == 30 && room.records == 970);
}

// The recorder and the keeper of the scenery ask in one tick, the film before and after it gives doors back: the game's records are
// gone through once in each, and once more where a door was told something, so that whoever looks at it again sees it as it is now.
// It fails if each who asks has them read, if what was read before a door was told something or in the tick before is handed out
// again, or if doors that could not be read are.
void ReadOnceInATick() {
  DoorsReadLast<std::vector<WorldDoorLook>> last;
  float is = 0;   // how far the game has the door open
  int reads = 0;
  bool can = true;
  const auto read = [&](std::vector<WorldDoorLook>* doors) {
    ++reads;
    doors->assign(1, Seen(kHouse, is));
    return can;
  };
  const auto asked = [&](uint64_t tick) {
    const std::vector<WorldDoorLook>* const doors = last.Get(tick, read);
    return doors && doors->size() == 1 ? doors->front().open : -9.0f;
  };
  for (uint64_t tick = 0; tick < 60; ++tick) {
    is = static_cast<float>(tick) / 60;
    CHECK(asked(tick) == is && asked(tick) == is);
  }
  CHECK(reads == 60);
  is = 1;
  last.Told();
  CHECK(asked(59) == 1 && asked(59) == 1 && reads == 61);
  can = false;
  CHECK(asked(60) == -9 && asked(60) == -9 && reads == 63);
  can = true;
  CHECK(asked(60) == 1 && asked(60) == 1 && reads == 64);
  can = false;
  last.Told();
  CHECK(asked(60) == -9 && asked(60) == -9 && reads == 66);
}

void Halves() {
  CHECK(HalfFloat(0) == 0 && HalfFloat(0x3C00) == 1 && HalfFloat(0xBC00) == -1 && HalfFloat(0x3800) == 0.5f);
  CHECK(Near(HalfFloat(0x3555), 0.33325f, 1e-5f) && HalfFloat(0x0001) > 0 && HalfFloat(0x0001) < 1e-7f);
  CHECK(std::isnan(HalfFloat(0x7E00)) && std::isinf(HalfFloat(0x7C00)));
}

}  // namespace

int main() {
  LiftedByHand();
  OnlyPassed();
  MovedUnseen();
  ComesToRest();
  TwoTakes();
  TwoGoThroughOneDoor();
  SheGoesThroughItBetween();
  SlowlyIsNoRest();
  InTheText();
  BreaksAsItWasSeen();
  BreaksWithWhatDrivesThroughIt();
  ComesWithTheRecording();
  SortedOnceForAFilm();
  AVaultPutAsideIsShut();
  GoesWithItsTake();
  Trimmed();
  CutWhereTwoOverlap();
  TheWalkIsDraggedOverTheRide();
  TheGateGoesWithItsDrive();
  AnotherDrivesTheCar();
  ALongWayThroughTown();
  TheLeadsOwnDoorsFirst();
  OpensAndShutsForever();
  TheGateShutsBehindTheCar();
  ToldInEveryTick();
  GivenBack();
  TheLockComesAndGoes();
  RefusedAndGone();
  TheLeavesFlyIn();
  TheFrontBursts();
  LeavesAndShardsClearTheTruck();
  HeldAsTheFilmCloses();
  AsTheGameSaysIt();
  AWholeSession();
  ReadOnceInATick();
  Halves();
  return test::Finish("world_doors_tests");
}
