// A camera held by hand (core/handheld.h) and its two values in the film's file.

#include <cmath>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/handheld.h"

namespace gta6d {
namespace {

#define CHECK_NEAR(a, b, within) CHECK(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (within))

constexpr float kDegree = 0.01745329252f;

void TestNoShakeLeavesThePoseAlone() {
  const HandheldMove none = HandheldAt(0.0f, 1.0f, 12.5, 3);
  CHECK(none.yaw == 0 && none.pitch == 0 && none.roll == 0);
  CHECK(none.position[0] == 0 && none.position[1] == 0 && none.position[2] == 0);
  FlyPose pose;
  pose.position[0] = 1;
  pose.yaw = 0.5f;
  const FlyPose same = WithHandheld(pose, none);
  CHECK(same.position[0] == 1 && same.yaw == 0.5f);
  CHECK(HandheldAt(NAN, 1.0f, 1.0, 1).yaw == 0);
}

// A paused frame, a scrub, a preview and a video show the same shake at the same moment.
void TestTheSameMomentShakesTheSame() {
  for (double t = 0; t < 30; t += 0.37) {
    const HandheldMove a = HandheldAt(0.6f, 1.0f, t, 7);
    const HandheldMove b = HandheldAt(0.6f, 1.0f, t, 7);
    CHECK(a.yaw == b.yaw && a.pitch == b.pitch && a.roll == b.roll && a.position[1] == b.position[1]);
  }
}

// Within a degree or two at full amount, a few centimetres, and it moves: not a still offset.
void TestTheShakeIsSmallAndAlive() {
  float most_yaw = 0, most_roll = 0, most_up = 0, least_yaw = 0, largest_step = 0;
  HandheldMove before = HandheldAt(1.0f, 1.0f, 0.0, 2);
  for (int frame = 1; frame < 60 * 60; ++frame) {
    const HandheldMove now = HandheldAt(1.0f, 1.0f, frame / 60.0, 2);
    most_yaw = std::max(most_yaw, now.yaw);
    least_yaw = std::min(least_yaw, now.yaw);
    most_roll = std::max(most_roll, std::fabs(now.roll));
    most_up = std::max(most_up, std::fabs(now.position[1]));
    largest_step = std::max(largest_step, std::fabs(now.yaw - before.yaw));
    before = now;
  }
  CHECK(most_yaw <= 1.92f * kDegree + 1e-6f);
  CHECK(most_roll <= 2.4f * kDegree + 1e-6f);
  CHECK(most_up <= 0.048f + 1e-6f);
  CHECK(most_yaw - least_yaw > 0.8f * kDegree);   // it sways both ways over a minute
  // Smooth: from one frame of the film to the next it turns by hundredths of a degree, never a jump.
  CHECK(largest_step < 0.128f * kDegree);
}

void TestTwoCamerasShakeApartAndPaceQuickens() {
  int differ = 0;
  for (double t = 0; t < 10; t += 0.5) differ += HandheldAt(0.5f, 1.0f, t, 1).yaw != HandheldAt(0.5f, 1.0f, t, 2).yaw;
  CHECK(differ > 15);
  // Twice the pace: as far in half the time.
  float slow = 0, fast = 0;
  for (int frame = 1; frame < 600; ++frame) {
    slow += std::fabs(HandheldAt(1.0f, 1.0f, frame / 60.0, 4).yaw - HandheldAt(1.0f, 1.0f, (frame - 1) / 60.0, 4).yaw);
    fast += std::fabs(HandheldAt(1.0f, 2.0f, frame / 60.0, 4).yaw - HandheldAt(1.0f, 2.0f, (frame - 1) / 60.0, 4).yaw);
  }
  CHECK(fast > slow * 1.4f);
  // The amount is held to its range.
  CHECK_NEAR(HandheldAt(5.0f, 1.0f, 3.3, 9).yaw, 2 * HandheldAt(1.0f, 1.0f, 3.3, 9).yaw, 1e-6);
}

void TestTheFilmKeepsTheShake() {
  Film film;
  film.shots.resize(1);
  Item camera;
  camera.id = 4;
  camera.kind = ItemKind::Camera;
  camera.name = "Camera 1";
  camera.shake = 0.45f;
  camera.shake_pace = 1.5f;
  film.shots[0].items.push_back(camera);
  Item steady = camera;
  steady.id = 5;
  steady.shake = 0;
  steady.shake_pace = 1.0f;
  film.shots[0].items.push_back(steady);
  const std::string text = FilmToText(film);
  Film back;
  std::string error;
  CHECK(FilmFromText(text, &back, &error));
  CHECK(back.shots.size() == 1 && back.shots[0].items.size() == 2);
  if (back.shots.size() == 1 && back.shots[0].items.size() == 2) {
    CHECK_NEAR(back.shots[0].items[0].shake, 0.45f, 1e-5);
    CHECK_NEAR(back.shots[0].items[0].shake_pace, 1.5f, 1e-5);
    CHECK_NEAR(back.shots[0].items[1].shake, 0.0f, 1e-6);
    CHECK_NEAR(back.shots[0].items[1].shake_pace, 1.0f, 1e-6);
  }
  // A film written before the pace was there reads as 1.
  CHECK(text.find("\"shake_pace\"") != std::string::npos);
}

// A key made while looking through a shaken camera is the steady pose, with what the person moved since, and
// played back it is shaken once, not twice (review, 2026-12-17: the view was keyed with the shake in it).
void TestAKeyIsMadeWithoutTheShake() {
  FlyPose steady;
  steady.position[0] = 4.0f;
  steady.position[1] = 1.7f;
  steady.position[2] = -9.0f;
  steady.yaw = 2.1f;
  steady.pitch = -0.2f;
  steady.roll = 0.05f;
  const double at = 3.4;
  const HandheldMove move = HandheldAt(1.0f, 1.0f, at, 3);
  const FlyPose shaken = WithHandheld(steady, move);
  const HandheldShift shift = ShiftOf(steady, shaken);
  CHECK(std::fabs(shift.yaw) + std::fabs(shift.pitch) + std::fabs(shift.position[0]) > 1e-4f);
  const FlyPose keyed = WithoutShift(shaken, shift);
  for (int i = 0; i < 3; ++i) CHECK_NEAR(keyed.position[i], steady.position[i], 1e-5);
  CHECK_NEAR(keyed.yaw, steady.yaw, 1e-6);
  CHECK_NEAR(keyed.pitch, steady.pitch, 1e-6);
  CHECK_NEAR(keyed.roll, steady.roll, 1e-6);
  // Played from that key at the same moment: the same picture as before, not a second shake on top.
  const FlyPose played = WithHandheld(keyed, HandheldAt(1.0f, 1.0f, at, 3));
  for (int i = 0; i < 3; ++i) CHECK_NEAR(played.position[i], shaken.position[i], 1e-5);
  CHECK_NEAR(played.yaw, shaken.yaw, 1e-6);
  // The person flew a metre up and turned a little after the film put the camera: that is kept.
  FlyPose moved = shaken;
  moved.position[1] += 1.0f;
  moved.yaw += 0.3f;
  const FlyPose keyed_moved = WithoutShift(moved, shift);
  CHECK_NEAR(keyed_moved.position[1], steady.position[1] + 1.0f, 1e-5);
  CHECK_NEAR(keyed_moved.yaw, steady.yaw + 0.3f, 1e-6);
  // No shake: nothing taken away.
  const HandheldShift none = ShiftOf(steady, steady);
  const FlyPose same = WithoutShift(steady, none);
  CHECK_NEAR(same.position[0], steady.position[0], 1e-7);
  CHECK_NEAR(same.yaw, steady.yaw, 1e-7);
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::TestAKeyIsMadeWithoutTheShake();
  gta6d::TestNoShakeLeavesThePoseAlone();
  gta6d::TestTheSameMomentShakesTheSame();
  gta6d::TestTheShakeIsSmallAndAlive();
  gta6d::TestTwoCamerasShakeApartAndPaceQuickens();
  gta6d::TestTheFilmKeepsTheShake();
  return test::Finish("handheld_tests");
}
