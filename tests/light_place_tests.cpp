// The film's own lights that go with someone and shine at someone (core/light_place.h): the place and the direction at a
// moment, turning with an actor or only keeping the distance from him, put and moved, and kept in the film's file.

#include "core/light_place.h"

#include <cmath>
#include <string>

#include "check.h"
#include "core/film_io.h"
#include "core/studio_light.h"

using namespace gta6d;

namespace {

constexpr int kFps = 24;
constexpr float kPi = 3.14159265f;
constexpr int kActor = 2, kCar = 3, kLight = 4;

bool Near(float a, float b, float slack = 1e-3f) { return std::fabs(a - b) <= slack; }
bool NearAngle(float a, float b) { return std::fabs(std::remainder(a - b, 2 * kPi)) <= 1e-3f; }
bool At(const LightAim& aim, float x, float y, float z) {
  return Near(aim.position[0], x) && Near(aim.position[1], y) && Near(aim.position[2], z);
}

// The car drives ahead (toward -z) and turns to its left over a second.
PlanSource Source() {
  PlanSource source;
  source.fps = kFps;
  source.vehicle_at = [](int item, double time, Placement* out) {
    if (item != kCar) return false;
    out->position[0] = 10;
    out->position[1] = 1;
    out->position[2] = -static_cast<float>(time);
    out->heading = static_cast<float>(time) / 24.0f * kPi / 2;
    return true;
  };
  return source;
}

Shot Scene() {
  Shot shot;
  shot.id = 1;
  Item actor;
  actor.id = kActor;
  actor.kind = ItemKind::Actor;
  actor.marked = true;
  actor.position[0] = 5;
  actor.position[2] = 5;
  actor.faced = true;
  Item car;
  car.id = kCar;
  car.kind = ItemKind::Vehicle;
  Item light;
  light.id = kLight;
  light.kind = ItemKind::Light;
  light.light = LightKind::Own;
  light.position[0] = 13;
  light.position[1] = 4;
  light.position[2] = 0;
  shot.items = {actor, car, light};
  return shot;
}

void AnAngleLooksAlong() {
  float out[3];
  DirectionOf(0, 0, out);
  CHECK(Near(out[0], 0) && Near(out[1], 0) && Near(out[2], -1));
  DirectionOf(kPi / 2, 0, out);
  CHECK(Near(out[0], -1) && Near(out[2], 0));
  DirectionOf(1, -kPi / 2, out);
  CHECK(Near(out[1], -1) && Near(out[0], 0) && Near(out[2], 0));
}

void ALightStandsWhereItIsPut() {
  const Shot shot = Scene();
  const LightAim aim = LightAimAt(shot, shot.items[2], 12, Source());
  CHECK(!aim.with && At(aim, 13, 4, 0) && Near(aim.yaw, 0) && Near(aim.pitch, -30 * kPi / 180));
}

void ItGoesWithTheCarAndTurnsWithIt() {
  Shot shot = Scene();
  Item& light = shot.items[2];
  light.light_yaw = 90;
  // At its start the car looks along -z with the light 3 m to its right and 3 m up.
  CHECK(FollowWith(&light, shot, kCar, true, 0, Source()));
  CHECK(Near(light.light_offset[0], 3) && Near(light.light_offset[1], 3) && Near(light.light_offset[2], 0));
  CHECK(!FollowWith(&light, shot, kCar, true, 0, Source()));
  LightAim aim = LightAimAt(shot, light, 0, Source());
  CHECK(aim.with && At(aim, 13, 4, 0) && NearAngle(aim.yaw, kPi / 2));
  // A quarter round to the left its right is toward -z.
  aim = LightAimAt(shot, light, 24, Source());
  CHECK(At(aim, 10, 4, -24 - 3) && NearAngle(aim.yaw, kPi));
  // Between two frames as well, as smooth as the drive.
  const LightAim a = LightAimAt(shot, light, 10, Source()), b = LightAimAt(shot, light, 10.5, Source()), c = LightAimAt(shot, light, 11, Source());
  for (int i = 0; i < 3; ++i) CHECK(Near((a.position[i] + c.position[i]) / 2, b.position[i], 0.01f));

  // Without turning it keeps the same way off, and stays where it was when that is switched.
  CHECK(FollowWith(&light, shot, kCar, false, 24, Source()));
  CHECK(At(LightAimAt(shot, light, 24, Source()), 10, 4, -27) && NearAngle(LightAimAt(shot, light, 24, Source()).yaw, kPi));
  CHECK(At(LightAimAt(shot, light, 0, Source()), 10, 4, -3) && NearAngle(LightAimAt(shot, light, 0, Source()).yaw, kPi));
  // Let go of, it stays where it is then.
  CHECK(FollowWith(&light, shot, 0, true, 12, Source()));
  CHECK(light.light_follow == 0 && At(LightAimAt(shot, light, 0, Source()), 10, 4, -15) && At(LightAimAt(shot, light, 20, Source()), 10, 4, -15));
}

void ItIsMovedBesideTheOneItGoesWith() {
  Shot shot = Scene();
  Item& light = shot.items[2];
  light.light_camera = true;
  CHECK(FollowWith(&light, shot, kCar, true, 0, Source()));
  CHECK(!light.light_camera);
  const SubjectAt car = PlanOf(shot, kCar, Source())(24);
  const float beside[3] = {8, 2, -30};
  PutLight(&light, beside, 0.5f, -0.2f, car);
  const LightAim aim = LightAimAt(shot, light, 24, Source());
  CHECK(At(aim, 8, 2, -30) && NearAngle(aim.yaw, 0.5f) && Near(aim.pitch, -0.2f));
  CHECK(light.position[0] == 8 && light.position[2] == -30);
  // One whose vehicle is no longer there stands where it was last put.
  shot.items.erase(shot.items.begin() + 1);
  CHECK(!FollowWith(&shot.items[1], shot, kCar, false, 0, Source()));
  CHECK(At(LightAimAt(shot, shot.items[1], 24, Source()), 8, 2, -30));
}

void ItShinesAtSomeone() {
  Shot shot = Scene();
  Item& light = shot.items[2];
  light.position[0] = 5;
  light.position[1] = kChestHeight;
  light.position[2] = 9;
  light.light_target = kActor;
  LightAim aim = LightAimAt(shot, light, 0, Source());
  CHECK(NearAngle(aim.yaw, 0) && Near(aim.pitch, 0));
  // Straight over him: straight down, the way round it had.
  light.position[1] = 6;
  light.position[2] = 5;
  light.light_yaw = 40;
  aim = LightAimAt(shot, light, 0, Source());
  CHECK(Near(aim.pitch, -kPi / 2, 0.01f) && NearAngle(aim.yaw, 40 * kPi / 180));
  // At his chest itself there is no way to him.
  light.position[1] = kChestHeight;
  CHECK(Near(LightAimAt(shot, light, 0, Source()).pitch, -30 * kPi / 180));
  // From a driving car at someone standing: along the line between them at every moment.
  light.light_follow = kCar;
  light.light_offset[1] = 2;
  for (double time = 0; time < 40; time += 3.5) {
    aim = LightAimAt(shot, light, time, Source());
    float along[3];
    DirectionOf(aim.yaw, aim.pitch, along);
    const float to[3] = {5 - aim.position[0], kChestHeight - aim.position[1], 5 - aim.position[2]};
    const float length = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    for (int i = 0; i < 3; ++i) CHECK(Near(along[i], to[i] / length));
  }
}

void ItIsKeptInTheFile() {
  Film film = GameFilm();
  film.shots[0].items = Scene().items;
  const std::string plain = FilmToText(film);
  for (const char* name : {"\"follows\"", "\"offset\"", "\"shape\"", "\"cone\"", "\"shines_at\"", "\"turns_with\""}) {
    CHECK(plain.find(name) == std::string::npos);
  }
  Item& light = film.shots[0].items[2];
  light.light_follow = kCar;
  light.light_turns = false;
  light.light_offset[0] = 1.5f;
  light.light_offset[1] = 2.25f;
  light.light_offset[2] = -3;
  light.light_shape = LightShape::Soft;
  light.light_target = kActor;
  light.light_yaw = -120;
  light.light_pitch = 12.5f;
  light.light_cone = 65;
  light.light_edge = 0.25f;
  light.light_width = 2.5f;
  light.light_height = 0.5f;
  light.light_shadows = false;
  Film back;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &back, &error));
  const Item* read = nullptr;
  for (const Item& item : back.shots[0].items) {
    if (item.kind == ItemKind::Light) read = &item;
  }
  CHECK(read != nullptr);
  if (!read) return;
  CHECK(read->light_follow == kCar && !read->light_turns && read->light_offset[0] == 1.5f && read->light_offset[1] == 2.25f && read->light_offset[2] == -3);
  CHECK(read->light_shape == LightShape::Soft && read->light_target == kActor && read->light_yaw == -120 && read->light_pitch == 12.5f);
  CHECK(read->light_cone == 65 && read->light_edge == 0.25f && read->light_width == 2.5f && read->light_height == 0.5f && !read->light_shadows);
  CHECK(FilmToText(back) == FilmToText(film));

  // Numbers no light has, and someone who is not in the shot.
  std::string text = FilmToText(film);
  const auto put = [&](const std::string& name, const std::string& value) {
    const size_t from = text.find("\"" + name + "\": ");
    CHECK(from != std::string::npos);
    if (from == std::string::npos) return;
    const size_t start = from + name.size() + 4;
    text.replace(start, text.find_first_of(",\n}", start) - start, value);
  };
  put("follows", "99");
  put("shines_at", std::to_string(kLight));
  put("cone", "900");
  put("edge", "-2");
  put("pitch", "-400");
  put("yaw", "725");
  put("width", "1e9");
  CHECK(FilmFromText(text, &back, &error));
  for (const Item& item : back.shots[0].items) {
    if (item.kind != ItemKind::Light) continue;
    CHECK(item.light_follow == 0 && item.light_target == 0 && item.light_cone == kConeMost && item.light_edge == 0);
    CHECK(item.light_pitch == -90 && Near(item.light_yaw, 5) && item.light_width == kSheetMost);
  }
}

}  // namespace

int main() {
  AnAngleLooksAlong();
  ALightStandsWhereItIsPut();
  ItGoesWithTheCarAndTurnsWithIt();
  ItIsMovedBesideTheOneItGoesWith();
  ItShinesAtSomeone();
  ItIsKeptInTheFile();
  return test::Finish("light_place_tests");
}
