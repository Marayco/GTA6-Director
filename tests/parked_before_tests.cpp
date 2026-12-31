// A parked car that something happened to while it was watched: it is in the film as it was until then, and what came to it comes
// when it came (core/parked_before.h, core/vehicle_damage.h).

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/door_track.h"
#include "core/drive_plan.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/parked_before.h"
#include "core/police_car.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/trim.h"
#include "core/vehicle_damage.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr double kTick = 1.0 / 30;
constexpr double kEnd = 8;   // seconds
constexpr int kNoted = -81;   // the game's note of the car after it was hit
constexpr size_t kLeftDoor = 0, kLid = 4;
const DamageLook kBlasted = {1, 0.4f, true};
const TyresBurst kFlat = {0x33, 0};

DoorsOpen Open(size_t door) {
  DoorsOpen doors;
  doors.open[door] = 100;
  return doors;
}

// As the recorder asks: `asked` counts the notes the game was told to take.
DamageNote Look(double seconds, const DamageLook& look, const TyresBurst& tyres, int note, int* asked = nullptr) {
  return NoteOf(seconds, look, tyres, [&] {
    if (asked) ++*asked;
    return note;
  });
}
// A car when it was first seen, at `seconds`.
ParkedBefore Seen(double seconds, const DamageLook& look = {}, const TyresBurst& tyres = {}, int note = 0) {
  ParkedBefore before;
  before.first_seen = seconds;
  NoteBefore(look, tyres, [note] { return note; }, &before);
  return before;
}

// What the recorder keeps of a car (plugin/record.cpp): where it was, its damage and its doors.
struct Followed {
  OtherTrack track;
  DamageLog damage;
  DoorLog doors;
  Followed(const std::string& name, int key, float x) : x_(x) {
    track.vehicle = true;
    track.key = key;
    track.kit = "Vehicles/Sedans/allander/Allander";
    track.name = name;
  }
  void Pose(double seconds) {
    OtherSample one;
    one.body.seconds = seconds;
    one.body.place = {x_, 2, 200};
    one.body.engine = engine_;
    track.samples.push_back(one);
  }
  // It was parked, and was hit at `now`, or only aimed at. It is looked at every five ticks.
  void Disturbed(ParkedBefore before, double now, bool hit = true) {
    track.stood = true;
    before.seen = std::max(before.first_seen, now - 5 * kTick);
    engine_ = before.engine;
    for (const double seconds : StoodThere(&before, now, hit)) Pose(seconds);
    damage.Stood(before.damage, before.unnoted);
    doors = DoorsBefore(before);
  }
  // It is there now.
  void MovesTo(float x) { x_ = x; }
  // Every tick in [from, until).
  void Stands(double from, double until) {
    for (int i = 0; from + i * kTick < until - 1e-9; ++i) Pose(from + i * kTick);
  }
  OtherTrack Done() {
    track.damage = damage.Recorded();
    track.doors = doors.samples();
    return track;
  }

 private:
  float x_;
  bool engine_ = true;
};

// Hit at `hit`: all four tyres, the glass, the bonnet; followed to the end.
OtherTrack Blasted(const std::string& name, int key, const ParkedBefore& before, double hit) {
  Followed car(name, key, 100 + static_cast<float>(key) * 5);
  car.Disturbed(before, hit);
  car.Stands(hit, kEnd);
  car.doors.Add(hit, Open(kLid));
  car.damage.Noted(Look(hit, kBlasted, kFlat, kNoted));
  car.damage.Tyres(hit, kFlat);
  return car.Done();
}

// The film of a recording of somebody who stands by, saved and opened again.
Film FilmOf(const std::vector<OtherTrack>& others) {
  Recording recording;
  recording.seconds = kEnd;
  for (int i = 0; i * kTick < kEnd - 1e-9; ++i) {
    BodySample body;
    body.seconds = 50 + i * kTick;
    body.place = {98 + static_cast<float>(i) * 0.01f, 2, 206};
    recording.body.push_back(body);
  }
  recording.others = others;
  Document doc(GameFilm());
  AddRecordedWalk(&doc, 0, "player_story000_00", "Lucia", "", recording, MeasuredGaits());
  Film film;
  std::string why;
  CHECK(FilmFromText(FilmToText(doc.film()), &film, &why));
  return film;
}
const Item* ItemOf(const Film& film, const std::string& name) {
  if (film.shots.empty()) return nullptr;
  for (const Item& item : film.shots.front().items) {
    if (item.name == name && item.drives.size() == 1) return &item;
  }
  return nullptr;
}
std::shared_ptr<const DriveTrack> CarOf(const Film& film, const std::string& name) {
  const Item* item = ItemOf(film, name);
  return item ? TrackOf(BakeDrives(film.shots.front().items, film.fps, DriveWorld{}), item->id) : nullptr;
}
// Whether "Car" is in the scene then, and whether at x.
bool IsThere(const Film& film, double seconds) {
  const Item* car = ItemOf(film, "Car");
  return car && InScene(film.shots.front(), *car, seconds * film.fps, film.fps, MeasuredGaits());
}
bool IsAt(const Film& film, double seconds, float x) {
  if (!IsThere(film, seconds)) return false;
  const Drive& drive = ItemOf(film, "Car")->drives.front();
  const BodyKey& first = drive.take.front();
  const OnPath on = TakeAt(drive.take, first.place, first.heading, seconds - static_cast<double>(drive.start) / film.fps);
  return std::fabs(on.position[0] - x) < 0.1f;
}
TyresBurst Tyres(const std::shared_ptr<const DriveTrack>& car, float seconds) {
  return car ? TyresAt(car->tyres, seconds) : Sound(0xFF, 0xFF);
}
DoorsOpen Doors(const std::shared_ptr<const DriveTrack>& car, float seconds) {
  return car ? DoorsAt(car->doors, seconds) : DoorsOpen{};
}

// Whole at 1 s, hit at 3.5 s. Fails when it is broken from the start.
void WholeUntilItWasHit() {
  int asked = 0;
  CHECK(Look(1, {}, {}, kNoted, &asked).condition == 0 && asked == 0);   // nor is there anything to note of it
  const Film film = FilmOf({Blasted("Car", 1, Seen(1), 3.5)});
  const auto car = CarOf(film, "Car");
  CHECK(car && car->condition == 0 && car->found == DamageLook{});
  CHECK(Tyres(car, 0) == TyresBurst{} && Tyres(car, 1) == TyresBurst{} && Tyres(car, 3.45f) == TyresBurst{});
  CHECK(Tyres(car, 3.52f) == kFlat && Tyres(car, 7) == kFlat);
  CHECK(Doors(car, 0).AllShut() && Doors(car, 1).AllShut() && Doors(car, 3.3f).AllShut() && Doors(car, 3.6f) == Open(kLid));
  // One the game never told the damage of before is taken for whole, too.
  ParkedBefore silent;
  silent.first_seen = 1;
  const auto other = CarOf(FilmOf({Blasted("Car", 1, silent, 3.5)}), "Car");
  CHECK(other && other->condition == 0 && Tyres(other, 1) == TyresBurst{} && Tyres(other, 3.52f) == kFlat);
}

// Dented, with a door open, when it was first seen. Fails when the look after the hit counts for the start, or none does.
void DamagedBeforeItWasHit() {
  const DamageLook dented = {0.3f, 0.2f, true};
  ParkedBefore before = Seen(1, dented, {}, -70);
  before.doors = Open(kLeftDoor);
  const auto car = CarOf(FilmOf({Blasted("Car", 1, before, 3.5)}), "Car");
  CHECK(car && car->condition == -70 && car->found == dented);
  CHECK(Tyres(car, 1) == TyresBurst{} && Tyres(car, 3.45f) == TyresBurst{} && Tyres(car, 3.52f) == kFlat);
  CHECK(Doors(car, 0) == Open(kLeftDoor) && Doors(car, 3.3f) == Open(kLeftDoor) && Doors(car, 3.6f) == Open(kLid));
}

// With one tyre flat when it was first seen: that one all along, the others at the hit.
void ATyreWasFlatBefore() {
  const TyresBurst one = {0x01, 0};
  const auto car = CarOf(FilmOf({Blasted("Car", 1, Seen(1, {0.05f, 0, false}, one, -71), 3.5)}), "Car");
  CHECK(car && car->condition == -71);
  CHECK(Tyres(car, 0) == one && Tyres(car, 3.45f) == one && Tyres(car, 3.52f) == kFlat);
}

// Two at once, each as it was itself.
void TwoInOneTick() {
  const Film film = FilmOf({Blasted("Whole", 1, Seen(1), 3.5), Blasted("Dented", 2, Seen(0.5, {0.3f, 0.2f, false}, {}, -70), 3.5)});
  const auto whole = CarOf(film, "Whole"), dented = CarOf(film, "Dented");
  CHECK(whole && whole->condition == 0 && Tyres(whole, 1) == TyresBurst{} && Tyres(whole, 3.52f) == kFlat);
  CHECK(dented && dented->condition == -70 && Tyres(dented, 1) == TyresBurst{} && Tyres(dented, 3.52f) == kFlat);
}

// It came into sight a tick before the blast: whole for that tick, and so before it. One that was hit when it was first seen is
// not known any other way.
void SeenFirstInTheTickOfTheBlast() {
  const auto car = CarOf(FilmOf({Blasted("Car", 1, Seen(3.5 - kTick), 3.5)}), "Car");
  CHECK(car && car->condition == 0 && Tyres(car, 0) == TyresBurst{} && Tyres(car, 3.45f) == TyresBurst{} && Tyres(car, 3.52f) == kFlat);
  const auto late = CarOf(FilmOf({Blasted("Car", 1, Seen(3.5, kBlasted, kFlat, -72), 3.6)}), "Car");
  CHECK(late && late->condition == -72 && late->found == kBlasted && Tyres(late, 0) == kFlat && Tyres(late, 3.55f) == kFlat);
}

// Whole at 1 s, hit at 2 s, it gave way to others at `gone` and was seen again from `back` on, at `x`.
Film CameBack(double gone, double back, float x) {
  Followed car("Car", 1, 105);
  car.Disturbed(Seen(1), 2);
  car.Stands(2, gone);
  car.damage.Noted(Look(2, kBlasted, kFlat, kNoted));
  car.damage.Tyres(2, kFlat);
  car.MovesTo(x);
  car.Stands(back, kEnd);
  car.damage.Noted(Look(back, kBlasted, kFlat, -90));
  return FilmOf({car.Done()});
}

// Fails when it is broken before it was hit, whichever piece of its way is the longer one.
void GaveWayAndCameBack() {
  for (const bool longer_after : {true, false}) {
    const double gone = longer_after ? 3 : 6, back = longer_after ? 4 : 7;
    for (const float x : {105.0f, 107.0f}) {   // where it was, or pushed a little as it came back: it stood there meanwhile
      const Film film = CameBack(gone, back, x);
      const auto track = CarOf(film, "Car");
      CHECK(IsThere(film, 0) && IsThere(film, (gone + back) / 2));
      CHECK(track && track->condition == 0 && track->found == DamageLook{});
      CHECK(Tyres(track, 0) == TyresBurst{} && Tyres(track, 1) == TyresBurst{} && Tyres(track, 1.95f) == TyresBurst{});
      CHECK(Tyres(track, 2.05f) == kFlat && IsAt(film, 1, 105) && IsAt(film, back - 0.1, 105) && IsAt(film, 7.5, x));
    }
    // Somewhere else: the film has the longer piece alone. The second is not there before, as nobody knows how it came there.
    const Film film = CameBack(gone, back, 125);
    const auto track = CarOf(film, "Car");
    CHECK(IsThere(film, 1) == !longer_after && IsThere(film, 5));
    CHECK(track && track->condition == (longer_after ? -90 : 0) && track->found == (longer_after ? kBlasted : DamageLook{}));
    CHECK(Tyres(track, 5) == kFlat && (longer_after || Tyres(track, 1) == TyresBurst{}));
  }
  // Nothing noted at a later look leaves what was noted before.
  DamageLog log;
  log.Noted({1, -70, {0.3f, 0, false}});
  log.Noted({5, 0, {}});
  const auto noted_at = [&](double seconds) {
    const RecordedDamage noted = log.Recorded();
    return NotedAt({0, noted.condition, noted.found}, noted.later, seconds).condition;
  };
  CHECK(noted_at(6) == -70);
  log.Noted({7, -71, {0.4f, 0, false}});
  CHECK(noted_at(0) == -70 && noted_at(6.9) == -70 && noted_at(7) == -71);
}

// Thrown so far between the look that saw it in its place and the next that nothing goes that fast in a twentieth of a second: it is
// the same car, and stands there until the blast.
void ThrownFarBetweenTwoLooks() {
  Followed car("Car", 1, 105);
  car.Disturbed(Seen(1), 2);
  car.MovesTo(110);
  car.Stands(2, kEnd);
  car.damage.Noted(Look(2, kBlasted, kFlat, kNoted));
  car.damage.Tyres(2, kFlat);
  const Film film = FilmOf({car.Done()});
  const auto track = CarOf(film, "Car");
  CHECK(IsAt(film, 0, 105) && IsAt(film, 1.8, 105) && IsAt(film, 3, 110));
  CHECK(track && track->taken && track->condition == 0 && Tyres(track, 1) == TyresBurst{} && Tyres(track, 2.05f) == kFlat);
}

// Damaged before, when there was no room for one more note, or the game did not say and it was only aimed at: the look at it when it
// is followed says how it was all along. Fails when it is whole then, or when what a blast did to it is taken for that.
void NobodyNotedItBefore() {
  const DamageLook dented = {0.3f, 0.2f, true};
  const TyresBurst one = {0x01, 0};
  const auto followed = [&](const ParkedBefore& before, bool hit, const DamageLook& found, const TyresBurst& tyres) {
    Followed car("Car", 1, 105);
    car.Disturbed(before, 3.5, hit);
    car.Stands(3.5, kEnd);
    car.damage.Noted(Look(3.5, found, tyres, -70));
    car.damage.Tyres(3.5, tyres);
    return CarOf(FilmOf({car.Done()}), "Car");
  };
  ParkedBefore no_room = Seen(1, dented, one, 0);
  CHECK(no_room.damaged() && no_room.damage.condition == 0);
  const auto aimed_at = followed(no_room, false, dented, one);
  CHECK(aimed_at && aimed_at->condition == -70 && aimed_at->found == dented && Tyres(aimed_at, 1) == one);
  const auto pushed = followed(no_room, true, dented, one);
  CHECK(pushed && pushed->condition == -70 && Tyres(pushed, 1) == one);
  const auto blown = followed(no_room, true, kBlasted, kFlat);
  CHECK(blown && blown->condition == 0 && Tyres(blown, 1) == one && Tyres(blown, 3.52f) == kFlat);
  ParkedBefore silent;
  silent.first_seen = 1;
  const auto unsaid = followed(silent, false, dented, one);
  CHECK(unsaid && unsaid->condition == -70 && unsaid->found == dented && Tyres(unsaid, 1) == one && Tyres(unsaid, 5) == one);
  // One that is known to have been whole was hit since, though it was only aimed at.
  CHECK(!Seen(1).damaged());
  const auto whole = followed(Seen(1), false, dented, one);
  CHECK(whole && whole->condition == 0 && Tyres(whole, 1) == TyresBurst{} && Tyres(whole, 3.52f) == one);
}

// A film cut to begin after the blast: the car's body is as broken as its tyres. Fails when it is whole on flat tyres.
void CutAfterTheBlast() {
  Film film = FilmOf({Blasted("Car", 1, Seen(1), 3.5)});
  const Item* car = ItemOf(film, "Car");
  CHECK(car && car->drives.front().later_damage.size() == 1);
  if (!car) return;
  const DamageNote noted = car->drives.front().later_damage.front();
  CHECK(std::abs(noted.seconds - 3.5) < 0.001 && noted.condition == kNoted && noted.found == kBlasted);
  const auto cut = [&](double from, bool passing) {
    Film trimmed = film;
    Shot& shot = trimmed.shots.front();
    shot.length = 12 * film.fps;
    for (Item& item : shot.items) item.passing = item.passing && passing;
    CHECK(TrimShot(&shot, static_cast<int>(from * film.fps), shot.length - 1, film.fps, MeasuredGaits()));
    return trimmed;
  };
  const Film after = cut(5, true), before = cut(2, true);
  const auto broken = CarOf(after, "Car");
  CHECK(broken && broken->condition == kNoted && broken->found == kBlasted && Tyres(broken, 0) == kFlat && Doors(broken, 0) == Open(kLid));
  CHECK(ItemOf(after, "Car") && ItemOf(after, "Car")->drives.front().later_damage.empty());
  const auto whole = CarOf(before, "Car");
  CHECK(whole && whole->condition == 0 && Tyres(whole, 1) == TyresBurst{} && Tyres(whole, 1.6f) == kFlat);
  // ... and cut once more, now after it.
  film = before;
  const auto twice = CarOf(cut(2, true), "Car");
  CHECK(twice && twice->condition == kNoted && twice->found == kBlasted && Tyres(twice, 0) == kFlat);
  // Its drive was over by then, and it stands there yet.
  film = FilmOf({Blasted("Car", 1, Seen(1), 3.5)});
  const auto stands = CarOf(cut(kEnd + 1, false), "Car");
  CHECK(stands && stands->condition == kNoted && stands->found == kBlasted && Tyres(stands, 0) == kFlat);
}

// The notes are the game's of this run: a film opened in another has none of them, and all else as it was.
void OfAnotherRunNothingIsNoted() {
  NameTheRun(5);
  const std::string text = FilmToText(FilmOf({Blasted("Car", 1, Seen(1), 3.5)}));
  Film film;
  std::string why;
  CHECK(FilmFromText(text, &film, &why) && ItemOf(film, "Car") && ItemOf(film, "Car")->drives.front().later_damage.size() == 1);
  NameTheRun(6);
  CHECK(FilmFromText(text, &film, &why) && ItemOf(film, "Car") && ItemOf(film, "Car")->drives.front().later_damage.empty());
  CHECK(Tyres(CarOf(film, "Car"), 1) == TyresBurst{} && Tyres(CarOf(film, "Car"), 4) == kFlat);
  NameTheRun(0);
}

// Traffic nobody sits in is followed like any other: it is there from when it was seen, not from the start of the film.
void TrafficDidNotStandThere() {
  CHECK(Moves(13) && !Moves(0) && !Moves(0.3f));
  CHECK(!StoodAllAlong(false, 13, false) && StoodAllAlong(false, 0.1f, false) && StoodAllAlong(true, 13, false));
  CHECK(!StoodAllAlong(true, 0, true) && !StoodAllAlong(false, 0, true));   // a trailer
  Followed car("Car", 1, 105);
  car.track.stood = StoodAllAlong(false, 13, false);
  for (int i = 0; 4 + i * kTick < kEnd - 1e-9; ++i) {
    car.MovesTo(105 + static_cast<float>(13 * i * kTick));
    car.Pose(4 + i * kTick);
  }
  const Film film = FilmOf({car.Done()});
  CHECK(!IsThere(film, 1) && IsAt(film, 5, 118));
  // One that waited at a light has its engine on, one somebody left has not.
  for (const bool on : {true, false}) {
    ParkedBefore before = Seen(1);
    before.engine = on;
    const Film waited = FilmOf({Blasted("Car", 1, before, 3.5)});
    const Item* item = ItemOf(waited, "Car");
    CHECK(item && item->drives.front().engine_off.empty() == on);
  }
}

// One that is followed with the traffic was parked there if its engine was off: what was seen of it before counts. Fails when one without its
// people that waited at a light counts as parked: it is said to have stood there all along, and nobody asks who drives it later.
void WhatWaitedAtALightWasNotPushed() {
  ParkedBefore before = Seen(1);
  CHECK(WasPushedOff(before, 3.5) && WasPushedOff(before, 1.05));
  CHECK(!WasPushedOff(before, -1) && !WasPushedOff(before, 1));   // it stands there yet, or was on its way when it was first seen
  before.engine = true;
  CHECK(!WasPushedOff(before, 3.5));
}

// Every other vehicle, followed from its first look on, begins with that look, as before.
void OneThatDrovePastBeginsWithItsFirstLook() {
  Followed car("Car", 1, 105);
  car.Stands(0, kEnd);
  car.damage.Noted(Look(0, {0.2f, 0, false}, {0x10, 0}, -73));
  car.damage.Tyres(0, {0x10, 0});
  car.damage.Tyres(4, {0x11, 0});
  const auto track = CarOf(FilmOf({car.Done()}), "Car");
  CHECK(track && track->condition == -73 && Tyres(track, 0) == (TyresBurst{0x10, 0}) && Tyres(track, 4.1f) == (TyresBurst{0x11, 0}));
}

// No gap that ends a track, one pose at the least, none after it is followed.
void ItStandsThereWithoutAGap() {
  for (const double now : {1.01, 1.04, 1.5, 1.53, 1.55, 1.56, 3.5, 60.0}) {
    ParkedBefore before;
    before.first_seen = 1;
    before.seen = std::max(1.0, now - 0.03);
    const std::vector<double> at = StoodThere(&before, now, true);
    CHECK(!at.empty() && at.front() == 1 && at.back() < now && before.until == at.back());
    CHECK(before.damage.tyres.size() == 1 && before.damage.tyres.front().seconds == 1);
    double last = 1;
    for (const double seconds : at) {
      CHECK(seconds - last < kOtherMostGap && (seconds > last || seconds == 1));
      last = seconds;
    }
    CHECK(now - last < 0.11);
  }
  ParkedBefore now;
  now.first_seen = now.seen = 2;
  CHECK(StoodThere(&now, 2, true).empty() && now.until == 2);
  // Up to the last look that saw it there; one that nobody looked at for long, not from then on.
  ParkedBefore looked, unseen;
  looked.first_seen = unseen.first_seen = 1;
  looked.seen = 3.4;
  unseen.seen = 1.5;
  const std::vector<double> until_the_look = StoodThere(&looked, 3.6, true), for_long = StoodThere(&unseen, 3.6, true);
  CHECK(until_the_look.back() == 3.4 && looked.until == 3.4 && for_long.back() >= 3.0 && 3.6 - for_long.back() < kOtherMostGap);
}

// A boat has no tyres to look at: none is said of it, whole or not.
void ABoatHasNoTyres() {
  ParkedBefore boat;
  boat.first_seen = 1;
  StoodThere(&boat, 3, true);
  DamageLog log;
  log.Stood(boat.damage);
  log.Noted(Look(3, kBlasted, {}, kNoted));
  const RecordedDamage damage = log.Recorded();
  CHECK(damage.tyres.empty() && damage.condition == 0 && damage.later.size() == 1);
}

// A film from before has the first key of the tyres at the start whenever they were looked at, so one that was hit and one that
// had been left with flat tyres are the same film: it stays as it is, read, played and saved.
void AFilmFromBeforeStaysAsItIs() {
  Followed car("Car", 1, 105);
  car.track.stood = true;
  ParkedBefore before;
  before.first_seen = 1;
  for (const double seconds : StoodThere(&before, 3.5, true)) car.Pose(seconds);
  car.Stands(3.5, kEnd);
  car.damage.Noted(Look(3.5, kBlasted, kFlat, kNoted));
  car.damage.Tyres(3.5, kFlat);
  const Film film = FilmOf({car.Done()});
  Film again;
  std::string why;
  CHECK(FilmFromText(FilmToText(film), &again, &why) && FilmToText(again) == FilmToText(film));
  const auto track = CarOf(again, "Car");
  CHECK(track && track->condition == kNoted && Tyres(track, 0) == kFlat && Tyres(track, 7) == kFlat);
}

// The window somebody breaks to get in is told from those that were down as it stood there.
void AWindowIsBrokenToGetIn() {
  ParkedBefore before;
  before.damage.tyres = {{0, {}}};
  before.windows = uint16_t{0x3E};
  WindowLog log = WindowsBefore(before);
  log.Add(4.0, false, 0x3C);
  CHECK(log.broken() == 0x02);
  // Nobody had asked: whichever is not up.
  before.windows.reset();
  log = WindowsBefore(before);
  log.Add(4.0, false, 0x3C);
  CHECK(log.broken() == (kEveryWindow & ~0x3C));
  // One was broken before: which one is not known.
  before.damage.found.glass = true;
  log = WindowsBefore(before);
  log.Add(4.0, false, 0x3C);
  CHECK(log.broken() == 0);
}

}  // namespace

int main() {
  WholeUntilItWasHit();
  DamagedBeforeItWasHit();
  ATyreWasFlatBefore();
  TwoInOneTick();
  SeenFirstInTheTickOfTheBlast();
  GaveWayAndCameBack();
  ThrownFarBetweenTwoLooks();
  NobodyNotedItBefore();
  CutAfterTheBlast();
  OfAnotherRunNothingIsNoted();
  TrafficDidNotStandThere();
  WhatWaitedAtALightWasNotPushed();
  OneThatDrovePastBeginsWithItsFirstLook();
  ItStandsThereWithoutAGap();
  ABoatHasNoTyres();
  AFilmFromBeforeStaysAsItIs();
  AWindowIsBrokenToGetIn();
  return test::Finish("parked_before_tests");
}
