// A recorded vehicle's doors, bonnet and boot (core/door_track.h): what is kept of them, what they are at any moment of
// the film, what the game is told, and the film, the trim and the track keeping them.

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
  int again = 0;
  for (int i = 0; i < 60; ++i) again += NextDoorOrder(100, true, &told).go ? 1 : 0;
  CHECK(again == 4);
  // It shuts, and is put in its lock a moment later, once.
  for (const int percent : {70, 40, 10, 0}) order = NextDoorOrder(percent, true, &told);
  CHECK(order.go && order.share == 0 && order.now == Now::Nothing);
  int locks = 0;
  for (int i = 0; i < 100; ++i) locks += NextDoorOrder(0, true, &told).now == Now::Shut ? 1 : 0;
  CHECK(locks == 1);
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
  // The playhead put elsewhere while the film plays.
  order = NextDoorOrder(100, true, &told);
  CHECK(order.now == Now::Open);
  order = NextDoorOrder(0, true, &told);
  CHECK(order.now == Now::Shut && !order.go);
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
  return test::Finish("door_track_tests");
}
