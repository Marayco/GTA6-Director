// The world's doors in a film: what a recording keeps of them, how the film has them at a frame, and what the game is told.

#include <cmath>
#include <string>

#include "check.h"
#include "core/film_io.h"
#include "core/recording.h"
#include "core/take_gun.h"
#include "core/trim.h"
#include "core/world_doors.h"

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
    CHECK(shot.doors.size() == 1);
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

// The number of a door has all its 64 bits in a film's text, and the film is the same once it is opened. What cannot be is left
// out, and so are the doors of an actor who is gone.
void InTheText() {
  uint64_t id = 0;
  CHECK(DoorIdText(kShutter) == "fedcba9876543210" && DoorIdOf("fedcba9876543210", &id) && id == kShutter);
  CHECK(DoorIdOf("0123456789ABCDEF", &id) && id == kHouse);
  for (const char* wrong : {"", "123", "0123456789abcdeg", "0123456789abcdef0", "0000000000000000"}) CHECK(!DoorIdOf(wrong, &id));

  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  WorldDoor shutter = Door(kShutter, {{0, 0}, {60, 0.123f}, {90, 1}}, ann);
  shutter.type = 5;
  shutter.at[0] = 1234.5f;
  shutter.at[1] = -7;
  if (Shot* shot = doc.EditShot("Doors")) shot->doors = {shutter, Door(kHouse, {{30, -0.5f}}, 0, true), Door(9, {{0, 1}}, 777)};
  const std::string text = FilmToText(doc.film());
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error) && FilmToText(read) == text);
  const std::vector<WorldDoor>& doors = read.shots[0].doors;
  CHECK(doors.size() == 2);
  if (doors.size() == 2) {
    CHECK(doors[0].id == kShutter && doors[0].type == 5 && doors[0].by == ann && !doors[0].stood && doors[0].at[0] == 1234.5f && doors[0].at[1] == -7);
    CHECK(doors[0].keys.size() == 3 && doors[0].keys[1].frame == 60 && Near(doors[0].keys[1].open, 0.123f, 1e-4f));
    CHECK(doors[1].id == kHouse && doors[1].stood && doors[1].keys.size() == 1 && doors[1].keys[0].open == -0.5f);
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

// A door of the game's, with what its natives do to it.
struct Game {
  WorldDoorNow now;
  bool own_locks = false;     // the door is locked by itself, whatever scripts say
  bool closes = false;        // it shuts by itself, a bit each tick
  int told = 0;
  Game() { now.there = now.kept = true; }
  void Locks() { now.locked = now.script_says ? now.script_locks : own_locks; }
  void Hear(const HeldWorldDoor::Tell& tell) {
    using Lock = HeldWorldDoor::Lock;
    const auto says = [&](bool locks) {
      now.script_says = true;
      now.script_locks = locks;
      if (now.script == 0) now.script = 99;   // the director's
      Locks();
    };
    if (tell.lock == Lock::Open) says(false);
    if (tell.open) {
      ++told;
      if (!now.refuses && (!now.locked || tell.to == 0)) now.open = tell.to;
    }
    if (tell.lock == Lock::Says) says(true);
    if (tell.lock == Lock::SaysOpen) says(false);
    if (tell.lock == Lock::NobodySays || tell.lock == Lock::Unsaid) {
      now.script_says = now.script_locks = false;
      if (tell.lock == Lock::NobodySays) now.script = 0;
      Locks();
    }
  }
  void Tick() {
    if (closes) now.open = std::max(0.0f, now.open - 0.05f);
  }
};

// A shutter that shuts by itself stays where the film has it, and one the film has as it is by itself is never touched.
void ToldInEveryTick() {
  Game game;
  game.closes = true;
  HeldWorldDoor held;
  for (int i = 0; i < 20; ++i) {
    game.Hear(held.Film(0, game.now, true));
    game.Tick();
  }
  CHECK(game.told == 0 && !held.touched());
  for (int i = 0; i < 100; ++i) {
    game.Hear(held.Film(1, game.now, true));
    CHECK(game.now.open == 1);
    game.Tick();
  }
  game.Hear(held.Film(0, game.now, true));
  CHECK(game.now.open == 0 && held.touched());
  // Where the game has no room for one more it is left alone, and tried again.
  Game full;
  HeldWorldDoor waits;
  full.Hear(waits.Film(1, full.now, false));
  CHECK(full.told == 0 && !waits.touched());
  full.Hear(waits.Film(1, full.now, true));
  CHECK(full.now.open == 1);
}

// Every door is given back as it was, the lock too, whoever said it; and a second time changes nothing.
void GivenBack() {
  for (const bool own : {false, true}) {
    for (const int says : {0, 1, 2, 3}) {   // nobody, a script that it is locked, a script that it is not, one that says other things
      for (const float open : {0.0f, -0.4f}) {
        Game game;
        game.own_locks = own;
        game.now.script_says = says == 1 || says == 2;
        game.now.script_locks = says == 1;
        game.now.script = says ? 7 : 0;
        game.now.open = open;
        game.Locks();
        const WorldDoorNow before = game.now;
        HeldWorldDoor held;
        for (int i = 0; i < 10; ++i) game.Hear(held.Film(1, game.now, true));
        CHECK(game.now.open == 1 && !game.now.locked && held.unlocked() == before.locked);
        game.Hear(held.Back(game.now));
        CHECK(!held.LockAgain(game.now) && game.now.open == before.open && game.now.locked == before.locked);
        CHECK(game.now.script_says == before.script_says && game.now.script_locks == before.script_locks && game.now.script == before.script);
        const int told = game.told;
        game.Hear(held.Back(game.now));
        CHECK(game.told == told && !held.touched());
      }
    }
  }
}

// The lock comes back as the script goes that was told of it: it is taken off again. One whose own script has ended meanwhile is
// not locked again. And a lock that was said in a place of the game's which ours wiped is set once more.
void TheLockComesAndGoes() {
  Game game;
  game.own_locks = true;
  game.Locks();
  HeldWorldDoor held;
  game.Hear(held.Film(0.5f, game.now, true));
  CHECK(!game.now.locked && game.now.open == 0.5f);
  game.now.script_says = game.now.script_locks = false;
  game.now.script = 0;
  game.Locks();
  CHECK(game.now.locked);
  game.Hear(held.Film(0.6f, game.now, true));
  CHECK(!game.now.locked && game.now.open == 0.6f);
  game.own_locks = false;   // as if it had been locked elsewhere
  game.Hear(held.Back(game.now));
  CHECK(held.LockAgain(game.now));
  held.Back(game.now);
  CHECK(!held.LockAgain(game.now));

  Game mission;
  mission.now.script_says = mission.now.script_locks = mission.now.locked = true;
  mission.now.script = 7;
  HeldWorldDoor theirs;
  mission.Hear(theirs.Film(1, mission.now, true));
  CHECK(!mission.now.locked);
  mission.now.script_says = mission.now.script_locks = false;
  mission.now.script = 0;
  mission.Hear(theirs.Back(mission.now));
  CHECK(!mission.now.locked && !theirs.LockAgain(mission.now) && mission.now.open == 0);

  // One the game opened in another place than the script's is never locked by giving it back.
  Game open;
  open.now.script_says = open.now.script_locks = true;
  open.now.script = 7;
  open.now.locked = false;
  HeldWorldDoor kept;
  open.Hear(kept.Film(1, open.now, true));
  open.Hear(kept.Back(open.now));
  CHECK(!open.now.locked && !kept.LockAgain(open.now) && open.now.open == 0);
}

// Held by something for a while it is asked now and then, and follows again after; gone and back it is held on.
void RefusedAndGone() {
  Game game;
  game.now.refuses = true;
  HeldWorldDoor held;
  for (int i = 0; i < 90; ++i) game.Hear(held.Film(1, game.now, true));
  CHECK(game.told == 3 && game.now.open == 0);
  game.now.refuses = false;
  game.Hear(held.Film(1, game.now, true));
  CHECK(game.now.open == 1);
  game.now.there = false;
  CHECK(!held.Film(0.5f, game.now, true).any() && held.touched());
  game.now.there = true;
  game.now.open = 0;
  game.Hear(held.Film(0.5f, game.now, true));
  CHECK(game.now.open == 0.5f);
  // Its object is far away: it is given back all the same. Not when the game has forgotten it.
  game.now.there = false;
  HeldWorldDoor far = held;
  game.Hear(far.Back(game.now));
  CHECK(game.now.open == 0 && !far.touched());
  game.now.kept = false;
  CHECK(!held.Back(game.now).any() && !held.touched());
  // Handed to the next plugin.
  WorldDoorNow before;
  before.there = before.kept = before.locked = true;
  before.open = 0;
  Game left;
  left.own_locks = true;
  left.Hear({true, 1, HeldWorldDoor::Lock::Open});
  HeldWorldDoor next = HeldWorldDoor::Left(before, true);
  left.Hear(next.Back(left.now));
  CHECK(left.now.locked && !left.now.script_says);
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
  InTheText();
  ComesWithTheRecording();
  GoesWithItsTake();
  Trimmed();
  ToldInEveryTick();
  GivenBack();
  TheLockComesAndGoes();
  RefusedAndGone();
  Halves();
  return test::Finish("world_doors_tests");
}
