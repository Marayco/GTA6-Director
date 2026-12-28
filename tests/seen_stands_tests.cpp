// Where the film's people and vehicles stood in the picture on the screen (core/seen_stands.h).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.h"
#include "core/cast.h"
#include "core/drive_plan.h"
#include "core/seen_stands.h"

namespace gta6d {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kTall = 1080;   // points of the picture's height, for the distances below
constexpr float kAspect = 16.0f / 9.0f;

SeenFilm FilmAt(double time, float x) {
  SeenFilm film;
  film.time = time;
  SeenStand one;
  one.item = 7;
  one.marked = true;
  one.place[0] = one.body[0] = x;
  film.stands.push_back(one);
  return film;
}

void TestAFrameIsFoundAndOneLeftOutIsBetween() {
  SeenFilms films;
  SeenFilm seen;
  CHECK(!films.Seen(5, &seen));
  for (int f = 100; f < 110; ++f) {
    if (f != 104 && f != 105) films.Push(static_cast<uint64_t>(f), FilmAt(f, f * 0.1f));
  }
  CHECK(films.Seen(103, &seen) && seen.time == 103);
  CHECK(films.Seen(104, &seen) && std::fabs(seen.time - 104) < 1e-4 && std::fabs(seen.Find(7)->place[0] - 10.4f) < 1e-4f);
  // A picture frame generation made between two frames.
  CHECK(films.Seen(103.5, &seen) && std::fabs(seen.time - 103.5) < 1e-4 && std::fabs(seen.Find(7)->place[0] - 10.35f) < 1e-4f);
  CHECK(films.Seen(105, &seen) && std::fabs(seen.time - 105) < 1e-4);
  CHECK(films.Seen(109, &seen) && seen.time == 109);
  CHECK(films.Seen(112, &seen) && seen.time == 109);   // the last ones were left out: the newest there is
  CHECK(!films.Seen(130, &seen));                      // told long ago
  CHECK(!films.Seen(99, &seen));                       // and before all that is kept
  CHECK(seen.Find(8) == nullptr);
}

void TestNothingIsBetweenTwoEndsOfAJump() {
  SeenFilms films;
  SeenFilm seen;
  films.Push(10, FilmAt(300, 0));
  films.Push(12, FilmAt(0, 50));   // a click on the ruler
  CHECK(films.Seen(11, &seen) && seen.time == 300 && seen.Find(7)->place[0] == 0);
  // The short way round.
  SeenFilm a = FilmAt(1, 0), b = FilmAt(2, 0);
  a.stands[0].heading = kPi - 0.1f;
  b.stands[0].heading = -kPi + 0.1f;
  films.Push(20, a);
  films.Push(22, b);
  CHECK(films.Seen(21, &seen) && std::fabs(std::fabs(seen.Find(7)->heading) - kPi) < 1e-3f);
}

void TestVehiclesAndPropsAreKeptAsTheyWerePut() {
  Shot shot;
  Item car, prop, camera;
  car.id = 3;
  car.kind = ItemKind::Vehicle;
  car.position[0] = 5;
  car.heading = 90;
  prop.id = 4;
  prop.kind = ItemKind::Prop;
  prop.position[2] = -2;
  prop.tilt[1] = 30;
  camera.id = 5;
  camera.kind = ItemKind::Camera;
  shot.items = {car, prop, camera};
  SeenFilms films;
  SeenFilm film, seen;
  AddThings(shot, &film);
  films.Push(20, film);
  shot.items[1].position[2] = 8;   // an undo
  shot.items[0].hidden = true;
  film = SeenFilm();
  AddThings(shot, &film);
  films.Push(21, film);
  CHECK(films.Seen(20, &seen) && seen.stands.size() == 2);
  CHECK(seen.Find(4)->place[2] == -2 && seen.Find(4)->tilt[1] == 30 && std::fabs(seen.Find(3)->heading - kPi / 2) < 1e-5f);
  CHECK(films.Seen(21, &seen) && seen.stands.size() == 1 && seen.Find(4)->place[2] == 8 && !seen.Find(5));
}

// A picture a few frames behind: how far, in points of a picture 1080 high, the mark is from what it marks.
struct Apart {
  double most = 0, sum = 0;
  int count = 0;
  void Add(const CameraView& view, const float mark[3], const float thing[3]) {
    float mu = 0, mv = 0, u = 0, v = 0;
    if (!PictureOf(view, kAspect, mark, &mu, &mv) || !PictureOf(view, kAspect, thing, &u, &v)) return;
    const double apart = std::hypot((mu - u) * kAspect, mv - v) * kTall;
    most = std::max(most, apart);
    sum += apart;
    ++count;
  }
};

void TestADriveAndAWalkInAPictureBehindThem() {
  constexpr int kFps = 30, kFrames = 300;
  // A car that gathers speed to 20 m/s through a bend, a pose for each of the film's frames, and a person at 1.4 m/s.
  DriveTrack track;
  float x = -40, z = -18, heading = -kPi / 2;
  for (int f = 0; f <= kFrames; ++f) {
    VehiclePose pose;
    pose.position[0] = x;
    pose.position[1] = kVehicleRest;
    pose.position[2] = z;
    pose.heading = heading;
    track.poses.push_back(pose);
    const float speed = std::min(20.0f, 4.0f * f / kFps);
    heading += 0.25f * speed / 20.0f / kFps;
    x += -std::sin(heading) * speed / kFps;
    z += -std::cos(heading) * speed / kFps;
  }
  const auto walker = [&](double time, float out[3]) {
    out[0] = -2.0f + 1.4f * static_cast<float>(time) / kFps;
    out[1] = 0;
    out[2] = -5.0f - 0.3f * std::sin(static_cast<float>(time) * 0.05f);
  };
  const auto camera = [&](double time) {
    CameraView view;
    view.position[0] = 0.8f * static_cast<float>(time) / kFps;
    view.position[1] = 1.6f;
    view.yaw = 0.35f * std::sin(static_cast<float>(time) * 0.04f);
    view.pitch = -0.08f;
    view.fov = 50;
    return view;
  };
  for (int lag = 1; lag <= kMostPictureLag; ++lag) {
    SeenFilms films;
    PoseHistory<CameraView> cameras;
    Apart car_before, car_after, person_before, person_after;
    std::vector<double> times;
    double time = 0;
    for (uint64_t frame = 0; time < kFrames - 2; ++frame) {
      times.push_back(time);
      cameras.Push(frame, camera(time));
      // The film's lock is missed now and then: nothing is told of such a frame, and the world goes on.
      if (frame % 37 != 36) {
        SeenFilm film;
        film.time = time;
        SeenStand stand;
        stand.item = 1;
        stand.marked = true;
        walker(time, stand.place);
        film.stands.push_back(stand);
        films.Push(frame, film);
      }
      if (frame >= 40) {
        const uint64_t shown = frame - static_cast<uint64_t>(lag);
        CameraView view;
        CHECK(cameras.Seen(shown, &view));
        const VehiclePose car = TrackAt(track, times[shown]), newest = TrackAt(track, time);
        float person[3], person_newest[3];
        walker(times[shown], person);
        walker(time, person_newest);
        SeenFilm seen;
        CHECK(films.Seen(static_cast<double>(shown), &seen));
        car_before.Add(view, newest.position, car.position);
        car_after.Add(view, TrackAt(track, seen.time).position, car.position);
        person_before.Add(view, person_newest, person);
        person_after.Add(view, seen.Find(1)->place, person);
      }
      time += (frame % 5 == 4 ? 0.021 : 0.0155) * kFps;   // the game's frames are not even
    }
    std::printf("  picture %d behind, points of 1080: drive %.1f (most %.1f) -> %.2f (most %.2f), walk %.1f (most %.1f) -> %.2f (most %.2f)\n",
                lag, car_before.sum / car_before.count, car_before.most, car_after.sum / car_after.count, car_after.most,
                person_before.sum / person_before.count, person_before.most, person_after.sum / person_after.count,
                person_after.most);
    CHECK(car_before.count > 50 && person_before.count > 50);
    CHECK(car_before.most > 10.0 * lag);     // what was seen of it: the mark ran ahead
    CHECK(person_before.most > 2.0 * lag);
    CHECK(car_after.sum / car_after.count < 0.05 && person_after.sum / person_after.count < 0.05);
    CHECK(car_after.most < 5.0 && person_after.most < 2.0);   // where a frame left out was no even one
  }
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::TestAFrameIsFoundAndOneLeftOutIsBetween();
  gta6d::TestNothingIsBetweenTwoEndsOfAJump();
  gta6d::TestVehiclesAndPropsAreKeptAsTheyWerePut();
  gta6d::TestADriveAndAWalkInAPictureBehindThem();
  return test::Finish("seen_stands_tests");
}
