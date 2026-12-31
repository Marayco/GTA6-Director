#include "check.h"
#include "core/film_io.h"
#include "core/tire_smoke.h"

#include <cmath>
#include <string>
#include <vector>

using namespace gta6d;

int main() {
  {
    // A car with the game's own exhaust flames spits them in the film, in the part's colour; what was set for the car goes before.
    CarTune tune;
    CHECK(tune.WithFlamesOf(0).flames == 0);
    CHECK(tune.WithFlamesOf(0x754630E6).flames == 2 && tune.WithFlamesOf(0x754630E6).colour == 0);
    CHECK(tune.WithFlamesOf(0x8C94AD51).colour == 5 && tune.WithFlamesOf(0xF8CCC62D).colour == kFlameColourCount - 1);
    // Without being told to, a burnout and a slide smoke; a fast car in a bend does not, and none does where it is set to none.
    CHECK(std::fabs(tune.SmokeStrength(true, 0) - .4f) < 1e-4f && tune.SmokeStrength(false, 6, 12) > .3f);
    CHECK(tune.SmokeStrength(false, 3, 35) == 0 && tune.SmokeStrength(false, 0, 35) == 0);
    Film none;
    none.shots.emplace_back();
    Item car;
    car.id = 1;
    car.kind = ItemKind::Vehicle;
    none.shots.front().items.push_back(car);
    for (const int smoke : {0, CarTune::kStockSmoke}) {
      none.shots.front().items.front().tune.smoke_boost = smoke;
      Film read;
      std::string why;
      CHECK(FilmFromText(FilmToText(none), &read, &why) && !read.shots.empty() && read.shots.front().items.size() == 1);
      if (!read.shots.empty() && !read.shots.front().items.empty()) CHECK(read.shots.front().items.front().tune.smoke_boost == smoke);
    }
    tune.flames = 1;
    tune.colour = 3;
    CHECK(tune.WithFlamesOf(0x8C94AD51).flames == 1 && tune.WithFlamesOf(0x8C94AD51).colour == 3);
  }
  const VehicleSize size{4.6f, 1.9f};
  VehiclePose pose;
  pose.position[0] = 3.6f;
  pose.position[2] = -16;
  // Two puffs behind the rear wheels, as they come off the road, and two older ones.
  const std::vector<TireCloud> drift = {{{2.8f, 0.05f, -14.58f}, 0.34f, 0.2f, 0, 1, -0.08f},
                                        {{4.4f, 0.05f, -14.58f}, 0.34f, 0.2f, 0, 2, -0.08f},
                                        {{2.7f, 0.30f, -14.49f}, 1.03f, 0.1f, 0.5f, 3, -0.08f},
                                        {{4.5f, 0.30f, -14.49f}, 1.03f, 0.1f, 0.5f, 4, -0.08f}};
  {
    std::vector<SmokeSprite> sprites;
    CameraView view;
    ProjectTireSmoke(view, pose, size, drift, &sprites);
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
      ProjectTireSmoke(view, pose, size, drift, &sprites);
      CHECK(!sprites.empty() && sprites.front().low[0] < before);
    }
    sprites.clear();
    view.yaw = 3.14159265f;
    ProjectTireSmoke(view, pose, size, drift, &sprites);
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
  car.tune.smoke_boost = 0;   // set to none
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
