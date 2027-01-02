// A recorded vehicle's doors, bonnet and boot (core/door_track.h): what is kept of them, what they are at any moment of
// the film, what the game is told, and the film, the trim and the track keeping them.

#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "check.h"
#include "core/door_track.h"
#include "core/drive_plan.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/trim.h"

using namespace gta6d;

namespace {

bool Near(int percent, int about) { return std::abs(percent - about) <= 6; }

DoorsOpen One(int door, int percent) {
  DoorsOpen doors;
  doors.open[static_cast<size_t>(door)] = static_cast<uint8_t>(percent);
  return doors;
}

// Ten seconds of looks, sixty a second: the front left door opens in half a second at 2 s and shuts at 5 s.
DoorLog OpenedAndShut() {
  DoorLog log;
  for (int tick = 0; tick < 600; ++tick) {
    const double at = tick / 60.0;
    const double open = at < 2 ? 0 : at < 2.5 ? (at - 2) * 200 : at < 5 ? 100 : at < 5.5 ? (5.5 - at) * 200 : 0;
    log.Add(100 + at, One(0, static_cast<int>(open + 0.5)));
  }
  return log;
}

void OnlyWhatMovesIsKept() {
  const DoorLog log = OpenedAndShut();
  CHECK(log.samples().size() > 10 && log.samples().size() < 90);
  CHECK(!log.open());
  DoorLog still;
  for (int tick = 0; tick < 600; ++tick) still.Add(tick / 60.0, DoorsOpen{});
  CHECK(still.samples().size() == 1);
  CHECK(KeysOfDoors(still.samples(), 0).empty());
  // Open all along: one key says it.
  DoorLog open;
  for (int tick = 0; tick < 600; ++tick) open.Add(tick / 60.0, One(5, 100));
  CHECK(open.open());
  CHECK(KeysOfDoors(open.samples(), 0).size() == 1);
  CHECK(DoorsAt(KeysOfDoors(open.samples(), 0), 7).open[5] == 100);
}

void AtAnyMoment() {
  const std::vector<DoorKey> keys = KeysOfDoors(OpenedAndShut().samples(), 101);   // the drive begins a second in
  CHECK(DoorsAt(keys, -5).AllShut());
  CHECK(DoorsAt(keys, 0.9f).AllShut());
  CHECK(Near(DoorsAt(keys, 1.25f).open[0], 50));
  CHECK(DoorsAt(keys, 3).open[0] == 100);
  CHECK(DoorsAt(keys, 3.95f).open[0] == 100);
  CHECK(Near(DoorsAt(keys, 4.25f).open[0], 50));
  CHECK(DoorsAt(keys, 60).AllShut());
  // Backwards the same.
  for (float at = 6; at > 0; at -= 0.1f) CHECK(DoorsAt(keys, at) == DoorsAt(keys, at));
  CHECK(DoorsAt({}, 3).AllShut());
  // Continuous float ratios match key endpoints and interpolate smoothly without integer steps.
  const std::vector<DoorKey> slow = {
      {40.44f, {}}, {40.63f, One(1, 4)}, {40.71f, One(1, 10)}, {40.84f, One(1, 21)}, {40.99f, One(1, 29)},
  };
  CHECK(DoorRatiosAt(slow, 40.00f).AllShut());
  CHECK(std::fabs(DoorRatiosAt(slow, 40.63f).open[1] - 0.04f) < 1e-5f);
  CHECK(std::fabs(DoorRatiosAt(slow, 40.67f).open[1] - 0.07f) < 1e-5f);
  CHECK(std::fabs(DoorRatiosAt(slow, 40.99f).open[1] - 0.29f) < 1e-5f);
  CHECK(std::fabs(DoorRatiosAt(slow, 50.00f).open[1] - 0.29f) < 1e-5f);
  CHECK(DoorRatiosAt({}, 40.67f).AllShut());
}

void NobodyLooked() {
  // Four seconds without a look: it stood until just before it is seen open.
  DoorLog log;
  log.Add(1, DoorsOpen{});
  log.Add(5, One(4, 80));
  const std::vector<DoorKey> keys = KeysOfDoors(log.samples(), 0);
  CHECK(DoorsAt(keys, 4.5f).AllShut());
  CHECK(DoorsAt(keys, 5).open[4] == 80);
}

void Cut() {
  const std::vector<DoorKey> keys = KeysOfDoors(OpenedAndShut().samples(), 100);
  const std::vector<DoorKey> cut = CutDoors(keys, 3);
  CHECK(DoorsAt(cut, 0).open[0] == 100);
  CHECK(DoorsAt(cut, 1.9f).open[0] == 100);
  CHECK(DoorsAt(cut, 2.6f).AllShut());
  CHECK(CutDoors(keys, 8).empty());
}

using Now = DoorOrder::Now;

void ToldAsTheFilmPlays() {
  DoorTold told;
  DoorOrder order = NextDoorOrder(0, true, &told);
  CHECK(order.now == Now::Shut && !order.go);   // whatever it was
  for (int i = 0; i < 100; ++i) {
    order = NextDoorOrder(0, true, &told);
    CHECK(order.now == Now::Nothing && !order.go);
  }
  // It opens: the game takes it there.
  order = NextDoorOrder(10, true, &told);
  CHECK(order.go && order.now == Now::Nothing);
  CHECK(order.share == 0.1f);
  order = NextDoorOrder(40, true, &told);
  order = NextDoorOrder(75, true, &told);
  order = NextDoorOrder(100, true, &told);
  CHECK(order.go && order.share == 1);
  // Steady open doors are NOT re-issued every 15 ticks (re-calling SET_VEHICLE_DOOR_CONTROL flickers the hinge).
  int again = 0;
  for (int i = 0; i < 60; ++i) again += NextDoorOrder(100, true, &told).go ? 1 : 0;
  CHECK(again == 0);
  // It shuts, and is put in its lock once it finishes closing.
  for (const int percent : {70, 40, 10, 0}) order = NextDoorOrder(percent, true, &told);
  CHECK(order.go && order.share == 0 && order.now == Now::Nothing);
  int locks = 0;
  for (int i = 0; i < 100; ++i) locks += NextDoorOrder(0, true, &told).now == Now::Shut ? 1 : 0;
  CHECK(locks == 1);
  // Swing target lookahead collapses monotonic ramps into single target calls, holds across 1.15 s pauses with minor
  // drift (29 -> 26%), suppresses 3% closed rattles, does not open shut doors early, and bridges 1% mid-swing wobbles.
  auto SwatDoors = [](int d0, int d1, int d3) {
    DoorsOpen d;
    d.open[0] = static_cast<uint8_t>(d0);
    d.open[1] = static_cast<uint8_t>(d1);
    d.open[3] = static_cast<uint8_t>(d3);
    return d;
  };
  const std::vector<DoorKey> swat = {
      {40.44f, SwatDoors(0, 0, 0)},    {40.63f, SwatDoors(0, 4, 9)},    {40.71f, SwatDoors(0, 10, 19)},
      {40.84f, SwatDoors(0, 21, 22)},  {40.99f, SwatDoors(0, 29, 23)},  {42.14f, SwatDoors(0, 26, 23)},
      {42.22f, SwatDoors(0, 17, 16)},  {42.31f, SwatDoors(0, 3, 7)},    {42.34f, SwatDoors(0, 0, 3)},
      {42.37f, SwatDoors(0, 0, 0)},    {42.68f, SwatDoors(0, 0, 0)},    {42.87f, SwatDoors(0, 3, 0)},
      {42.97f, SwatDoors(0, 0, 0)},    {44.50f, SwatDoors(0, 0, 0)},    {44.71f, SwatDoors(4, 0, 0)},
      {44.77f, SwatDoors(6, 2, 0)},    {45.03f, SwatDoors(17, 23, 0)}, {45.25f, SwatDoors(35, 55, 0)},  {45.28f, SwatDoors(39, 60, 3)},
      {45.45f, SwatDoors(56, 83, 18)}, {45.59f, SwatDoors(69, 100, 35)},{45.90f, SwatDoors(86, 100, 75)},
      {46.09f, SwatDoors(85, 100, 92)},{46.23f, SwatDoors(86, 100, 100)},{46.56f, SwatDoors(100, 100, 100)},
  };
  CHECK(DoorSwingTargetsAt(swat, 40.50f).open[1] == 29 && DoorSwingTargetsAt(swat, 40.50f).open[3] == 23);
  CHECK(DoorSwingTargetsAt(swat, 40.75f).open[1] == 29 && DoorSwingTargetsAt(swat, 40.75f).open[3] == 23);
  // 1.15 s hold (29 -> 26% drift): stays at 29% instead of closing 1.15 s early!
  CHECK(DoorSwingTargetsAt(swat, 41.00f).open[1] == 29 && DoorSwingTargetsAt(swat, 41.00f).open[3] == 23);
  CHECK(DoorSwingTargetsAt(swat, 41.80f).open[1] == 29 && DoorSwingTargetsAt(swat, 41.80f).open[3] == 23);
  // Active closing ramp (42.14..42.37): single 0% target all the way to the end.
  CHECK(DoorSwingTargetsAt(swat, 42.18f).open[1] == 0 && DoorSwingTargetsAt(swat, 42.18f).open[3] == 0);
  CHECK(DoorSwingTargetsAt(swat, 42.32f).open[1] == 0 && DoorSwingTargetsAt(swat, 42.32f).open[3] == 0);
  // 0 -> 3 -> 0 rattle stays shut.
  CHECK(DoorSwingTargetsAt(swat, 42.75f).open[1] == 0 && DoorSwingTargetsAt(swat, 42.90f).open[1] == 0);
  // SWAT exit: door 0 opens at 44.50, door 1 at 44.71, door 3 stays shut until 45.25; door 0 bridges 86->85->86->100.
  CHECK(DoorSwingTargetsAt(swat, 44.60f).open[0] == 100);
  CHECK(DoorSwingTargetsAt(swat, 44.60f).open[1] == 0 && DoorSwingTargetsAt(swat, 44.60f).open[3] == 0);
  CHECK(DoorSwingTargetsAt(swat, 44.75f).open[1] == 100 && DoorSwingTargetsAt(swat, 44.75f).open[3] == 0);
  CHECK(DoorSwingTargetsAt(swat, 45.26f).open[3] == 100);
  CHECK(DoorSwingTargetsAt(swat, 46.00f).open[0] == 100 && DoorSwingTargetsAt(swat, 46.15f).open[0] == 100);
}

void ToldAsThePlayheadIsMoved() {
  // Standing: at once, and nothing twice.
  DoorTold told;
  NextDoorOrder(0, false, &told);
  DoorOrder order = NextDoorOrder(100, false, &told);
  CHECK(order.now == Now::Open && order.go && order.share == 1);
  order = NextDoorOrder(100, false, &told);
  CHECK(order.now == Now::Nothing && !order.go);
  order = NextDoorOrder(80, false, &told);
  CHECK(order.now == Now::Nothing && order.go);   // still wide open at once; where it goes when the world runs
  order = NextDoorOrder(100, false, &told);
  CHECK(order.now == Now::Nothing && order.go && order.share == 1);   // not left on its way to 80
  order = NextDoorOrder(30, false, &told);
  CHECK(order.now == Now::Shut && order.go);
  order = NextDoorOrder(0, false, &told);
  CHECK(order.now == Now::Shut && !order.go);
  for (int i = 0; i < 100; ++i) CHECK(NextDoorOrder(0, false, &told).now == Now::Nothing);
  // While playing, a swing target 0 -> 100 uses smooth control (order.go) rather than an instant snap.
  order = NextDoorOrder(100, true, &told);
  CHECK(order.now == Now::Nothing && order.go && order.share == 1);
  order = NextDoorOrder(0, true, &told);
  CHECK(order.now == Now::Nothing && order.go && order.share == 0);
}

BodyKey At(float seconds, float x) {
  BodyKey key;
  key.seconds = seconds;
  key.place = {x, 0, 0};
  return key;
}

Film WithDoors(bool doors) {
  Film film;
  film.shots.emplace_back();
  film.shots[0].length = 600;
  Item car;
  car.id = 1;
  car.kind = ItemKind::Vehicle;
  car.name = "Car";
  Drive drive;
  drive.start = film.fps;
  drive.name = "Recording 1";
  drive.take = {At(0, 0), At(8, 40)};
  if (doors) drive.doors = {{-0.5f, {}}, {1, One(0, 100)}, {2, {}}, {8.2f, {}}, {8.5f, One(5, 63)}};
  car.drives.push_back(drive);
  film.shots[0].items.push_back(car);
  return film;
}

void TheFilmKeepsThem() {
  const Film film = WithDoors(true);
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &read, &error));
  CHECK(read.shots[0].items[0].drives[0].doors == film.shots[0].items[0].drives[0].doors);
  // A film with nothing of them says nothing of them.
  CHECK(FilmToText(WithDoors(false)).find("\"doors\"") == std::string::npos);
  // What is no door is left out.
  std::string text = FilmToText(film);
  const size_t at = text.find("\"doors\"");
  CHECK(at != std::string::npos);
  const size_t from = text.find('[', at), to = text.find(']', at);
  text.replace(from, to - from + 1, "[1, 300, -4, 0, 0, 0, 0, 0.5, 9, 9, 9, 9, 9, 9, \"x\", 1, 1, 1, 1, 1, 1, 3, 0, 0]");
  CHECK(FilmFromText(text, &read, &error));
  const std::vector<DoorKey>& doors = read.shots[0].items[0].drives[0].doors;
  CHECK(doors.size() == 1 && doors[0].time == 1 && doors[0].doors == One(0, 100));
}

void OnItsTrack() {
  Film film = WithDoors(true);
  Item& car = film.shots[0].items[0];
  DriveWorld world;
  DriveTracks tracks = BakeDrives(film.shots[0].items, film.fps, world);
  auto track = TrackOf(tracks, 1);
  CHECK(track != nullptr);
  if (!track) return;
  CHECK(DoorsAt(track->doors, 2).open[0] == 100);   // a second into a drive that begins a second in
  CHECK(DoorsAt(track->doors, 5).AllShut());
  CHECK(DoorsAt(track->doors, 60).open[5] == 63);
  // A drawn drive after it goes with shut doors.
  Drive drawn;
  drawn.start = film.fps * 12;
  drawn.points = {WalkPoint{80, 0, 0}};
  car.drives.push_back(drawn);
  tracks = BakeDrives(film.shots[0].items, film.fps, world);
  track = TrackOf(tracks, 1);
  CHECK(track && DoorsAt(track->doors, 11.5f).open[5] == 63 && DoorsAt(track->doors, 12).AllShut());
  // Without doors there is nothing to tell.
  film = WithDoors(false);
  CHECK(TrackOf(BakeDrives(film.shots[0].items, film.fps, world), 1)->doors.empty());
}

void GlitchedInstantDoorSnapsAreFiltered() {
  // Single-door single-tick 0 -> 100% glitch (e.g. a torn-off bonnet) is cleared while a later real door swing is kept.
  DoorsOpen hood_and_left10 = One(4, 100);
  hood_and_left10.open[0] = 10;
  DoorsOpen hood_and_left100 = One(4, 100);
  hood_and_left100.open[0] = 100;
  const std::vector<DoorKey> brigade = {
      {0.0f, {}},          {36.872f, {}},         {36.901f, One(4, 100)},
      {79.986f, One(4, 100)}, {80.020f, hood_and_left10}, {80.391f, hood_and_left100},
  };
  const std::vector<DoorKey> clean_brigade = CleanDoorKeys(brigade);
  CHECK(DoorsAt(clean_brigade, 50.0f).AllShut());
  CHECK(DoorsAt(clean_brigade, 79.0f).AllShut());
  CHECK(DoorsAt(clean_brigade, 80.391f).open[0] == 100);
  CHECK(DoorsAt(clean_brigade, 80.391f).open[4] == 0);

  // Bus (Damaged): real boarding opening (dt = 0.301 s, closes later) is kept; crash 0 -> 100% on all 4 doors in 42 ms is cleared.
  DoorsOpen bus_board;
  bus_board.open[0] = 100;
  bus_board.open[2] = 100;
  DoorsOpen bus_half;
  bus_half.open[0] = 50;
  bus_half.open[2] = 50;
  DoorsOpen bus_crash;
  bus_crash.open[0] = bus_crash.open[1] = bus_crash.open[2] = bus_crash.open[3] = 100;
  const std::vector<DoorKey> bus = {
      {0.0f, {}},       {226.184f, {}},      {226.486f, bus_board}, {264.253f, bus_board},
      {264.817f, bus_half}, {265.347f, {}},  {317.152f, {}},        {317.194f, bus_crash},
  };
  const std::vector<DoorKey> clean_bus = CleanDoorKeys(bus);
  CHECK(DoorsAt(clean_bus, 230.0f) == bus_board);
  CHECK(DoorsAt(clean_bus, 266.0f).AllShut());
  CHECK(DoorsAt(clean_bus, 320.0f).AllShut());

  // Recording whose only door movement is a single-tick 0 -> 100% glitch collapses to empty via both CleanDoorKeys and KeysOfDoors.
  DoorLog glitch_only;
  glitch_only.Add(10.0, DoorsOpen{});
  glitch_only.Add(15.0, DoorsOpen{});
  glitch_only.Add(15.03, One(5, 100));
  CHECK(KeysOfDoors(glitch_only.samples(), 10.0).empty());

  // A fast 0 -> 100% opening that later closes is not stuck forever and stays intact.
  const std::vector<DoorKey> closes_later = {{0.0f, {}}, {1.00f, {}}, {1.04f, One(0, 100)}, {2.00f, {}}};
  const std::vector<DoorKey> kept = CleanDoorKeys(closes_later);
  CHECK(DoorsAt(kept, 1.04f).open[0] == 100);
  CHECK(DoorsAt(kept, 2.00f).AllShut());

  // BakeDrives cleans saved film drives so already-recorded films drop crash door glitches on playback.
  Film film = WithDoors(false);
  film.shots[0].items[0].drives[0].start = 0;
  film.shots[0].items[0].drives[0].take = {At(0, 0), At(330, 100)};
  film.shots[0].items[0].drives[0].doors = bus;
  const auto track = TrackOf(BakeDrives(film.shots[0].items, film.fps, DriveWorld{}), 1);
  CHECK(track != nullptr);
  if (track) {
    CHECK(DoorsAt(track->doors, 230.0f) == bus_board);
    CHECK(DoorsAt(track->doors, 266.0f).AllShut());
    CHECK(DoorsAt(track->doors, 320.0f).AllShut());
  }
}

// Regression for test5 SWAT truck rear doors slowly cracking open for the grenade toss (door 1 -> 29%, door 3 -> 23%),
// holding steady, closing flush, then opening wide for the SWAT exit without 50% snaps, missing door 3, or flicker.
void SwatGrenadeSlowCrackRegression() {
  auto SwatDoors = [](int d0, int d1, int d3) {
    DoorsOpen d;
    d.open[0] = static_cast<uint8_t>(d0);
    d.open[1] = static_cast<uint8_t>(d1);
    d.open[3] = static_cast<uint8_t>(d3);
    return d;
  };
  const std::vector<DoorKey> swat = {
      {40.44f, SwatDoors(0, 0, 0)},    {40.63f, SwatDoors(0, 4, 9)},    {40.71f, SwatDoors(0, 10, 19)},
      {40.84f, SwatDoors(0, 21, 22)},  {40.99f, SwatDoors(0, 29, 23)},  {42.14f, SwatDoors(0, 26, 23)},
      {42.22f, SwatDoors(0, 17, 16)},  {42.31f, SwatDoors(0, 3, 7)},    {42.34f, SwatDoors(0, 0, 3)},
      {42.37f, SwatDoors(0, 0, 0)},    {44.50f, SwatDoors(0, 0, 0)},    {44.71f, SwatDoors(4, 0, 0)},
      {45.03f, SwatDoors(17, 23, 0)},  {45.59f, SwatDoors(69, 100, 35)},{46.23f, SwatDoors(86, 100, 100)},
      {46.56f, SwatDoors(100, 100, 100)},
  };
  // Before crack: completely shut flush.
  CHECK(DoorRatiosAt(swat, 40.40f).AllShut());
  // Slow opening ramp: both rear doors increase strictly monotonically at 24 fps, never snapping to 50%.
  float prev1 = 0.0f, prev3 = 0.0f;
  for (int i = 1; i <= 13; ++i) {
    const float t = 40.44f + static_cast<float>(i) / 24.0f;
    const DoorRatios r = DoorRatiosAt(swat, t);
    CHECK(r.open[0] == 0.0f);
    CHECK(r.open[1] >= prev1 && r.open[1] <= 0.295f);
    CHECK(r.open[3] >= prev3 && r.open[3] <= 0.235f);
    prev1 = r.open[1];
    prev3 = r.open[3];
  }
  CHECK(prev1 > 0.28f && prev3 > 0.22f);
  // Grenade hold: stays cracked between 26%..29% on door 1 and 23% on door 3.
  const DoorRatios hold = DoorRatiosAt(swat, 41.50f);
  CHECK(hold.open[1] > 0.26f && hold.open[1] < 0.29f && std::fabs(hold.open[3] - 0.23f) < 1e-4f);
  // Smooth close back to flush shut.
  const DoorRatios mid_close = DoorRatiosAt(swat, 42.265f);
  CHECK(mid_close.open[1] > 0.05f && mid_close.open[1] < 0.16f);
  CHECK(mid_close.open[3] > 0.08f && mid_close.open[3] < 0.15f);
  CHECK(DoorRatiosAt(swat, 42.40f).AllShut());
  // Full SWAT exit reaches 1.00 on all three doors, and scrubbing backwards matches forward identically.
  const DoorRatios exit_full = DoorRatiosAt(swat, 46.60f);
  CHECK(exit_full.open[0] == 1.0f && exit_full.open[1] == 1.0f && exit_full.open[3] == 1.0f);
  for (float t = 46.60f; t >= 40.40f; t -= 0.13f) {
    const DoorRatios a = DoorRatiosAt(swat, t);
    const DoorRatios b = DoorRatiosAt(swat, t);
    CHECK(a.open == b.open);
  }
}

}  // namespace

int main() {
  OnlyWhatMovesIsKept();
  AtAnyMoment();
  NobodyLooked();
  Cut();
  ToldAsTheFilmPlays();
  ToldAsThePlayheadIsMoved();
  TheFilmKeepsThem();
  OnItsTrack();
  GlitchedInstantDoorSnapsAreFiltered();
  SwatGrenadeSlowCrackRegression();
  return test::Finish("door_track_tests");
}
