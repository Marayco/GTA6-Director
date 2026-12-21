#include "check.h"
#include "core/film_io.h"
#include "core/tire_smoke.h"

#include <cmath>
#include <string>
#include <vector>

using namespace gta6d;

int main() {
  DriveTrack track;
  track.fps = 60;
  track.poses.resize(121);
  for (int i = 0; i <= 120; ++i) track.poses[i].position[2] = -10.0f - i * 0.10f;
  const VehicleSize size{4.6f, 1.9f};
  const auto at = [&](double frame, int amount = 100, float seconds = 1.8f) {
    std::vector<TireCloud> out;
    EmitTireSmoke(track, frame, size, amount, seconds, &out);
    return out;
  };
  CHECK(at(60).empty());  // driving straight
  {
    DriveTrack still = track;
    for (auto& pose : still.poses) pose.position[2] = -10;
    still.burnout_frames = {12, 72};
    std::vector<TireCloud> clouds;
    EmitTireSmoke(still, 10, size, 100, 1, &clouds);
    CHECK(clouds.empty());
    EmitTireSmoke(still, 60, size, 100, 1, &clouds);
    CHECK(clouds.empty());
    clouds.clear();
    EmitTireSmoke(still, 140, size, 100, 1, &clouds);
    CHECK(clouds.empty());
  }
  for (int i = 0; i <= 120; ++i) track.poses[i].position[0] = i * 0.06f;
  CHECK(at(60, 0).empty());
  {
    std::vector<TireCloud> clouds;
    EmitTireSmoke(track, 60, size, 100, 1, &clouds, 0, 2);
    CHECK(clouds.empty());
    track.burnout_frames = {0, 120};
    CHECK(at(60).empty());
    track.burnout_frames.clear();
  }
  const auto drift = at(60.25);
  CHECK(drift.size() >= 2 && drift.size() % 2 == 0);
  if (drift.size() >= 2) {
    CHECK(drift[0].center[0] < drift[1].center[0]);
    CHECK(drift[0].center[2] > track.poses[60].position[2]);
    CHECK(!at(165).empty());
    CHECK(at(165, 100, 0.5f).empty());
    CHECK(at(240).empty());
    const auto back = at(60.25, 200);
    CHECK(back.size() == drift.size());
    if (back.size() == drift.size()) {
      for (size_t i = 0; i < drift.size(); ++i) {
        CHECK(back[i].seed == drift[i].seed);
        CHECK(back[i].center[0] == drift[i].center[0]);
        CHECK(back[i].density == 2 * drift[i].density);
      }
    }
    std::vector<SmokeSprite> sprites;
    CameraView view;
    ProjectTireSmoke(view, track.poses[60], size, drift, &sprites);
    CHECK(sprites.size() == drift.size());
    if (!sprites.empty()) CHECK(sprites.front().radius > 0 && std::isfinite(sprites.front().x));
    if (!sprites.empty()) {
      const auto& body = sprites.front();
      for (int axis = 0; axis < 8; ++axis) CHECK(body.low[axis] < body.high[axis]);
      CHECK(body.feather > 0);
      CHECK(body.low[4] < -0.06f && body.high[4] > 0);
      // The opening of the mask stays aligned when moving the camera.
      const float before = body.low[0];
      view.position[0] = 2;
      sprites.clear();
      ProjectTireSmoke(view, track.poses[60], size, drift, &sprites);
      CHECK(!sprites.empty() && sprites.front().low[0] < before);
    }
    sprites.clear();
    view.yaw = 3.14159265f;
    ProjectTireSmoke(view, track.poses[60], size, drift, &sprites);
    CHECK(sprites.empty());
  }

  Film film;
  film.shots.emplace_back();
  film.shots.front().items.emplace_back();
  Item& car = film.shots.front().items.front();
  car.id = 1;
  car.kind = ItemKind::Vehicle;
  car.name = "Car";
  CHECK(FilmToText(film).find("tire_smoke") == std::string::npos);
  const auto round_trip = [&](int amount, float linger) {
    Film copy;
    std::string why;
    CHECK(FilmFromText(FilmToText(film), &copy, &why));
    if (!copy.shots.empty() && !copy.shots.front().items.empty()) {
      const Item& saved = copy.shots.front().items.front();
      CHECK(saved.tire_smoke == amount && saved.smoke_linger == linger);
    } else {
      CHECK(false);
    }
  };
  round_trip(100, 1.8f);
  car.tire_smoke = 0;
  car.smoke_linger = 2.7f;
  round_trip(0, 2.7f);
  CHECK(car.tune.LoadImpulse(22, .033f) == 0);
  CHECK(car.tune.SmokeStrength(true, 0) == 0);
  car.tune = {65, 2, 150, 260, 3, 75};
  CHECK(car.tune.SmokeStrength(true, 0) == .75f);
  CHECK(car.tune.SmokeStrength(false, 0) == 0);
  CHECK(car.tune.SmokeStrength(false, 6) == .75f);
  CHECK(car.tune.SmokeStrength(false, 4) == .375f);
  CHECK(car.tune.LoadImpulse(16, .033f) > 0);
  CHECK(car.tune.LoadImpulse(0, .033f) == 0);
  CHECK(car.tune.SmokeTail(-1) == 0);
  CHECK(car.tune.SmokeTail(0) == 1);
  CHECK(car.tune.SmokeTail(1.25) == .5f);
  CHECK(car.tune.SmokeTail(2.5) == 0);
  car.tune.smoke_tail = 0;
  CHECK(car.tune.SmokeTail(0) == 0);
  car.tune.smoke_tail = 60;
  car.tune.smoke_light = 3;
  CHECK(car.tune.SmokeTail(3) == .5f);
  car.tune.smoke_tail = 120;
  CHECK(car.tune.SmokeTail(6) == .5f);
  CHECK(car.tune.SmokeTail(11.5) > 0);
  CHECK(car.tune.SmokeTail(12) == 0);
  car.tune.smoke_tail = 125;
  CHECK(car.tune.SmokeTail(12) == 0);
  Film tuned;
  std::string problem;
  CHECK(FilmFromText(FilmToText(film), &tuned, &problem));
  if (!tuned.shots.empty() && !tuned.shots.front().items.empty()) {
    const auto& tune = tuned.shots.front().items.front().tune;
    CHECK(tune.smoke_boost == 75 && tune.smoke_light == 3 && tune.smoke_tail == 120);
    CHECK(tune.grip == 65 && tune.flames == 2 && tune.size == 150 && tune.interval == 260 && tune.colour == 3);
  }
  car.tire_smoke = 800;
  car.smoke_linger = -1.0f;
  round_trip(300, 0.5f);
  return test::Finish("tire_smoke_tests");
}
