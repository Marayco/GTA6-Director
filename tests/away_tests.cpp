// The stretches in which nobody saw somebody a recording brought (core/away.h): they are where the takes and the rides beside them
// are, whatever is done to those.

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/actor_copy.h"
#include "core/away.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recorded_scene.h"
#include "core/ride.h"
#include "core/take_gun.h"
#include "core/trim.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr int kFps = 10;
constexpr int kCar = 7, kWho = 8;

Walk Take(int start, float seconds) {
  Walk walk;
  walk.start = start;
  walk.name = "Recording 1";
  walk.take.resize(2);
  walk.take[1].seconds = seconds;
  walk.take[1].place = {seconds, 0, static_cast<float>(start)};   // no two are the same
  return walk;
}
// Seen on foot up to the frame 100 and again from 200 to 300. They died at 50.
Item OnFoot() {
  Item they;
  they.id = kWho;
  they.kind = ItemKind::Actor;
  they.marked = they.faced = they.passing = true;
  they.walks = {Take(0, 10), Take(200, 10)};
  they.dies_at = 50;
  NobodySaw(&they, 100, 200);
  return they;
}
// On foot up to 100, in the car from 200 to 300, and on foot from 400 to 500.
Item Rider() {
  Item they = OnFoot();
  they.dies_at = -1;
  they.away.clear();
  they.walks[1].start = 400;
  they.rides = kCar;
  they.seat = 1;
  they.rides_from = 200;
  they.rides_until = 300;
  NobodySaw(&they, 100, 200);
  NobodySaw(&they, 300, 400);
  return they;
}
Shot With(const Item& they) {
  Shot shot = GameFilm().shots[0];
  shot.length = 900;
  Item car;
  car.id = kCar;
  car.kind = ItemKind::Vehicle;
  car.kit = "Vehicles/Sedans/allander/Allander";
  car.passing = true;
  Drive drive;
  drive.take = Take(0, 90).take;
  car.drives = {drive};
  shot.items.push_back(car);
  shot.items.push_back(they);
  return shot;
}
const Item* Who(const Shot& shot) {
  for (const Item& item : shot.items) {
    if (item.id == kWho) return &item;
  }
  return nullptr;
}
bool There(const Shot& shot, double frame) {
  const Item* they = Who(shot);
  CHECK(they);
  return they && InScene(shot, *they, frame, kFps, MeasuredGaits());
}
// Every half frame of the film.
std::vector<bool> AllOf(const Item& they) {
  const Shot shot = With(they);
  std::vector<bool> there;
  for (int half = 0; half < 2 * shot.length; ++half) there.push_back(There(shot, half / 2.0));
  return there;
}
bool Is(const Away& gone, int from, int until) { return gone.from == from && gone.until == until; }

void TheyAreGoneInBetween() {
  const Shot foot = With(OnFoot()), rider = With(Rider());
  CHECK(There(foot, 99) && There(foot, 100) && !There(foot, 100.5) && !There(foot, 199.5) && There(foot, 200) && There(foot, 600));
  CHECK(There(rider, 100) && !There(rider, 150) && There(rider, 200) && There(rider, 299));
  CHECK(!There(rider, 300.5) && !There(rider, 399) && There(rider, 400));
  Item never = OnFoot();
  NobodySaw(&never, 400, 400);
  CHECK(never.away.size() == 1);
}

// Who was found on the seat did not get in, and who was lost sight of on it did not get out.
void TheyNeitherGotInNorOut() {
  const Item they = Rider();
  const Ride ride = RidesOf(they).front();
  CHECK(FoundOnTheSeat(they, ride) && LostOnTheSeat(they, ride));
  Item got_in = they;
  got_in.away.erase(got_in.away.begin());
  got_in.walks[0] = Take(100, 10);
  CHECK(!FoundOnTheSeat(got_in, ride) && LostOnTheSeat(got_in, ride));
  Item got_out = they;
  got_out.away.pop_back();
  got_out.walks[1].start = 300;
  CHECK(FoundOnTheSeat(got_out, ride) && !LostOnTheSeat(got_out, ride));
  Ride stays = ride;
  stays.until = -1;
  CHECK(!LostOnTheSeat(they, stays));
}

// Lost sight of in a car that was seen on without them, they are in it for as long as that ride lasts, and gone from then on.
void TheyAreThereAsLongAsTheRide() {
  const auto gone = [](const std::vector<std::pair<int, int>>& rides) {
    Item they = OnFoot();
    they.away.clear();
    they.rides = kCar;
    they.seat = 1;
    they.rides_from = rides[0].first;
    they.rides_until = rides[0].second;
    for (size_t i = 1; i < rides.size(); ++i) they.later_rides.push_back(Ride{kCar, 1, rides[i].first, rides[i].second});
    NobodySaw(&they, 100, 200);
    return they.away;
  };
  const auto is = [](const std::vector<Away>& all, int from, int until, bool after, bool before) {
    return all.size() == 1 && Is(all[0], from, until) && all[0].after_ride == after && all[0].before_ride == before;
  };
  CHECK(is(gone({{10, 60}}), 100, 200, false, false));
  CHECK(is(gone({{10, 100}}), 100, 200, true, false));
  CHECK(is(gone({{10, 150}}), 150, 200, true, false));
  CHECK(is(gone({{100, 150}}), 150, 200, true, false));   // seen on it only once
  CHECK(is(gone({{10, 199}}), 199, 200, true, false));
  for (const int until : {200, 250, -1}) CHECK(gone({{10, until}}).empty());
  CHECK(is(gone({{10, 60}, {80, 150}}), 150, 200, true, false));
  CHECK(is(gone({{10, 150}, {200, 300}}), 150, 200, true, true));
  CHECK(is(gone({{200, 300}}), 100, 200, false, true));

  Item they = Rider();
  they.away.clear();
  they.rides_until = 350;
  NobodySaw(&they, 300, 400);
  CHECK(LostOnTheSeat(they, RidesOf(they).front()));
  const Shot shot = With(they);
  CHECK(There(shot, 299) && There(shot, 340) && !There(shot, 351) && !There(shot, 399) && There(shot, 400));
}

// All they do moved in time (the actor's menu), and moved back.
void AShiftTakesThemAlong() {
  const Item foot = OnFoot(), rider = Rider();
  Item later = foot;
  CHECK(ShiftWithGun(&later, 90, kFps) == 90 && later.away.size() == 1 && Is(later.away[0], 190, 290) && later.dies_at == 140);
  const std::vector<bool> was = AllOf(foot), is = AllOf(later);
  for (size_t half = 0; half + 180 < is.size(); ++half) CHECK(is[half + 180] == was[half]);
  // A ride keeps to its car's drive, and with it the end of a gap that is one of the ride's.
  Item moved = rider;
  CHECK(ShiftWithGun(&moved, 90, kFps) == 90 && Is(moved.away[0], 190, 200) && Is(moved.away[1], 300, 490));
  const Shot shot = With(moved);
  CHECK(There(shot, 150) && !There(shot, 195) && There(shot, 250) && !There(shot, 350) && !There(shot, 450) && There(shot, 500));
  // Dragged there and back a frame at a time, past the ride and all, they are what they were.
  for (const Item& one : {foot, rider}) {
    Item drawn = one;
    for (int i = 0; i < 350; ++i) CHECK(ShiftWithGun(&drawn, 1, kFps) == 1);
    for (int i = 0; i < 350; ++i) CHECK(ShiftWithGun(&drawn, -1, kFps) == -1);
    CHECK(AllOf(drawn) == AllOf(one));
    for (size_t i = 0; i < one.away.size(); ++i) CHECK(Is(drawn.away[i], one.away[i].from, one.away[i].until));
  }
  // What the menu puts into the film has it.
  Item put = foot;
  PutShifted(&put, later);
  CHECK(AllOf(put) == is && put.dies_at == 140 && put.walks[1].start == 290);
}

// One take moved by itself along the timeline, or taken away.
void ATakeMovedByItself() {
  Item they = Rider();
  std::vector<Walk> now = they.walks;
  now[1].start = 430;
  CarryAway(&they, now, kFps);
  they.walks = now;
  CHECK(Is(they.away[0], 100, 200) && Is(they.away[1], 300, 430));
  CHECK(!There(With(they), 415) && There(With(they), 430));
  now[0].start = 20;
  CarryAway(&they, now, kFps);
  they.walks = now;
  CHECK(Is(they.away[0], 120, 200) && Is(they.away[1], 300, 430) && There(With(they), 110) && !There(With(they), 130));
  // Without the take the hole is there still.
  now.erase(now.begin());
  CarryAway(&they, now, kFps);
  CHECK(Is(they.away[0], 120, 200) && Is(they.away[1], 300, 430));
}

// Cut before they come back, they stay away: in a film made longer afterwards, moved in time and opened again too.
void CutOffTheyStayAway() {
  Shot shot = With(OnFoot());
  CHECK(TrimShot(&shot, 0, 149, kFps, MeasuredGaits()));
  shot.length = 900;
  CHECK(Who(shot) && Who(shot)->away.size() == 1);
  CHECK(There(shot, 60) && !There(shot, 120) && !There(shot, 151) && !There(shot, 700));
  for (Item& item : shot.items) {
    if (item.id == kWho) CHECK(ShiftWithGun(&item, 30, kFps) == 30 && item.away[0].from == 130);
  }
  Film film = GameFilm();
  film.fps = kFps;
  film.shots = {shot};
  Film again;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &again, &error));
  CHECK(There(again.shots[0], 100) && !There(again.shots[0], 140) && !There(again.shots[0], 700));
  // Cut in the middle of the first hole and the third take, the rest is where it was.
  shot = With(Rider());
  CHECK(TrimShot(&shot, 150, 449, kFps, MeasuredGaits()));
  CHECK(!There(shot, 0) && !There(shot, 49) && There(shot, 50) && There(shot, 149) && !There(shot, 200) && There(shot, 250));
  CHECK(Who(shot) && FoundOnTheSeat(*Who(shot), RidesOf(*Who(shot)).front()) && LostOnTheSeat(*Who(shot), RidesOf(*Who(shot)).front()));
}

void AFilmKeepsThem() {
  Film film = GameFilm();
  film.fps = kFps;
  film.shots = {With(Rider())};
  Film again;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &again, &error));
  const Item* they = Who(again.shots[0]);
  CHECK(they && they->away.size() == 2);
  if (!they || they->away.size() != 2) return;
  Item moved = *they;
  CHECK(ShiftWithGun(&moved, 90, kFps) == 90 && Is(moved.away[0], 190, 200) && Is(moved.away[1], 300, 490));
}

// A copy has no seat: it is not there while the actor rode and nobody saw them get in.
void ACopyIsNotThereEither() {
  Item they = Rider();
  they.dies_at = 450;
  const Item copy = CopyOfActor(they, {3, 0, 0});
  const Shot shot = With(copy);
  Shot ours = shot;
  ours.items.back().id = kWho;
  for (const double frame : {110.0, 150.0, 199.0, 210.0, 299.0, 350.0, 399.0}) CHECK(!There(ours, frame));
  for (const double frame : {50.0, 100.0, 400.0, 460.0, 800.0}) CHECK(There(ours, frame));
  // On another film's rate it is all at the same seconds; who is gone for good stays so.
  Item faster = they;
  TrimAway(&faster, 0, 350);
  ToFrameRate(&faster, kFps, 24);
  CHECK(Is(faster.away[0], 240, 480) && Is(faster.away[1], 720, kMostFilmFrames));
}

}  // namespace

int main() {
  TheyAreGoneInBetween();
  TheyNeitherGotInNorOut();
  TheyAreThereAsLongAsTheRide();
  AShiftTakesThemAlong();
  ATakeMovedByItself();
  CutOffTheyStayAway();
  AFilmKeepsThem();
  ACopyIsNotThereEither();
  return test::Finish("away_tests");
}
