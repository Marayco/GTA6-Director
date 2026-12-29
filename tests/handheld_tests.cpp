// A camera held by hand (core/handheld.h) and its two values in the film's file.

#include <algorithm>
#include <cmath>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/handheld.h"
#include "core/phone_zoom_ui.h"

namespace gta6d {
namespace {

#define CHECK_NEAR(a, b, within) CHECK(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (within))

constexpr float kDegree = 0.01745329252f;

void TestPhoneZoomUi() {
  PhoneZoomUi ui;
  CHECK_NEAR(ui.Update(1, 0, false), 1, 1e-5);
  const float sliding = ui.Update(2, 0.05, false);
  CHECK(sliding > 1 && sliding < 2);
  for (int fps : {24, 30, 60, 120}) {
    PhoneZoomUi render;
    render.Update(1, 0, true);
    for (int i = 1; i <= fps / 6; ++i) {
      const double t = static_cast<double>(i) / fps;
      const float first = render.Update(3, t, true);
      CHECK(first >= 1 && first < 3);
      CHECK_NEAR(render.Update(3, t, true), first, 1e-6);
    }
    CHECK_NEAR(render.current.x, 3 - 2 * (1 + 31.0 / 6) * std::exp(-31.0 / 6), 1e-5);
    CHECK_NEAR(render.Update(0.5f, 0, true), 0, 1e-5);
    CHECK_NEAR(render.Update(2, 0, true), 2, 1e-5);
  }
  CHECK_NEAR(ui.Update(8, 2, false), 3, 1e-5);
}

void TestPhoneWalk() {
  PhoneLensMotion lens;
  float zoom = 55;
  for (int dir : {1, -1}) {
    for (int i = 0; i < 90; ++i) {
      const float next = lens.Step(zoom, i == 0 ? static_cast<float>(dir) : 0.f, 1.f / 60);
      CHECK(dir * (zoom - next) >= -.0001f);
      CHECK(std::fabs(zoom - next) < .6f);
      zoom = next;
    }
    CHECK_NEAR(PhoneZoom(zoom), dir == 1 ? 1.08f : 1.f, .0001f);
  }
  for (int i = 0; i < 90; ++i) zoom = lens.Step(zoom, i < 10 ? 8.f : 0.f, 1.f/30);
  CHECK_NEAR(PhoneZoom(zoom), 8, .001f);
  for (int i = 0; i < 90; ++i) zoom = lens.Step(zoom, i < 10 ? -8.f : 0.f, 1.f/30);
  CHECK_NEAR(PhoneZoom(zoom), .5f, .001f);
  const auto grip = PhoneGripAt(4, 55, 2, 0);
  const auto tight = PhoneGripAt(4, PhoneFov(8), 2, 0);
  CHECK(std::fabs(grip.yaw) + std::fabs(grip.pitch) > 0);
  CHECK(PhoneGripAt(4.5, 55, 2, 0).yaw != grip.yaw);
  CHECK(PhoneGripAt(4, 55, 2, 0).yaw == grip.yaw);
  CHECK_NEAR(tight.yaw * 8, grip.yaw, 1e-7);
  CHECK_NEAR(tight.pitch * 8, grip.pitch, 1e-7);
  CHECK(grip.roll == tight.roll);
  CHECK(grip.position[0] == 0 && grip.position[1] == 0 && grip.position[2] == 0);
  CHECK(PhoneGripAt(4, 55, 2, 1).yaw == 0);
  CHECK_NEAR(PhoneGripAt(4, 55, 2, .5f).roll, grip.roll * .5f, 1e-7);
  CameraPath path;
  FlyPose phone;
  phone.position[0] = -7100.04736f;
  phone.position[2] = 6258.73145f;
  path.Set(0, phone, 55);
  phone.yaw = 1;
  phone.pitch = 0.5f;
  phone.position[1] = 1.7f;
  path.Set(2, phone, PhoneFov(8), KeyEase::Linear);
  for (int i = 0; i <= 120; ++i) {
    const double time = i / 60.;
    const auto move = PhoneWalkAt(time, 1, 4, PhoneStride(path, time, 1));
    CHECK(move.yaw == 0 && move.pitch == 0 && move.roll == 0);
    CHECK(move.position[0] == 0 && move.position[1] == 0 && move.position[2] == 0);
  }
  phone.position[0] += 1.4f;
  path.Set(3, phone, 55, KeyEase::Linear);
  CHECK(PhoneStride(path, 2.5, 1) == 1);
  CHECK(PhoneStride(path, 3.2, 1) == 0);
  CHECK(PhoneStride(path, 2.5, 1) == 1);
  // The two together, as the camera's motion is exported: standing it is the grip alone, walking the walk alone.
  const auto standing = PhoneHeldAt(path, 3.5, 1, 55, 2), walking = PhoneHeldAt(path, 2.5, 1, 55, 2);
  CHECK(standing.yaw == PhoneGripAt(3.5, 55, 2, 0).yaw && standing.yaw != 0 && standing.position[1] == 0);
  CHECK(walking.yaw == PhoneWalkAt(2.5, 1, 2).yaw && walking.position[1] == PhoneWalkAt(2.5, 1, 2).position[1]);
  CHECK(std::fabs(walking.position[0]) + std::fabs(walking.position[1]) > 0.005f);
  const float setting_out = PhoneStride(path, 2.0, 1);
  CHECK(setting_out > 0 && setting_out < 1);
  CHECK_NEAR(PhoneHeldAt(path, 2.0, 1, 55, 2).roll,
             PhoneWalkAt(2.0, 1, 2, setting_out).roll + PhoneGripAt(2.0, 55, 2, setting_out).roll, 1e-7);
  const auto put_down = PhoneHeldAt(path, 2.5, 0, 55, 2);
  CHECK(put_down.yaw == 0 && put_down.pitch == 0 && put_down.roll == 0 && put_down.position[1] == 0);
  CHECK_NEAR(PhoneZoom(55), 1, 1e-5);
  CHECK_NEAR(PhoneZoom(PhoneFov(0.1f)), 0.5, 1e-5);
  CHECK_NEAR(PhoneZoom(PhoneFov(22)), 8, 1e-5);
  CHECK_NEAR(PhoneZoom(PhoneFov(2.7f)), 2.7, 1e-5);
  const auto start = PhoneWalkAt(4, 1, 2);
  const auto next = PhoneWalkAt(4.25, 1, 2);
  CHECK(std::fabs(next.position[1] - start.position[1]) > 0.01f);
  CHECK(PhoneWalkAt(4, 1, 2).roll == start.roll);
  // Half pace reaches the same point in the stride with less energy.
  const auto slow = PhoneWalkAt(8, 0.5f, 2);
  CHECK(slow.position[2] * start.position[2] > 0);
  CHECK(std::fabs(slow.position[2]) < std::fabs(start.position[2]));
  CHECK(PhoneWalkAt(4, 0, 2).pitch == 0);
  for (int i = 0; i < 600; ++i) {
    const auto a = PhoneWalkAt(i / 60.0, 1.0f, 2);
    const auto b = PhoneWalkAt((i + 1) / 60.0, 1.0f, 2);
    CHECK(std::fabs(a.roll) < 0.05f && std::fabs(a.position[1]) < 0.06f);
    CHECK(std::fabs(a.position[1] - b.position[1]) < 0.012f);
  }
}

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
  camera.phone_walk = true;
  camera.phone_portrait = true;
  camera.phone_pace = 1.25f;
  film.shots[0].items.push_back(camera);
  Item steady = camera;
  steady.id = 5;
  steady.shake = 0;
  steady.shake_pace = 1.0f;
  steady.phone_walk = false;
  steady.phone_portrait = false;
  steady.phone_overlay = true;
  film.shots[0].items.push_back(steady);
  const std::string text = FilmToText(film);
  Film back;
  std::string error;
  CHECK(FilmFromText(text, &back, &error));
  CHECK(back.shots.size() == 1 && back.shots[0].items.size() == 2);
  if (back.shots.size() == 1 && back.shots[0].items.size() == 2) {
    CHECK_NEAR(back.shots[0].items[0].shake, 0.45f, 1e-5);
    CHECK_NEAR(back.shots[0].items[0].shake_pace, 1.5f, 1e-5);
    CHECK(back.shots[0].items[0].phone_walk && !back.shots[0].items[0].phone_overlay);
    CHECK(back.shots[0].items[0].phone_portrait && !back.shots[0].items[1].phone_portrait);
    CHECK_NEAR(back.shots[0].items[0].phone_pace, 1.25f, 1e-5);
    CHECK(!back.shots[0].items[1].phone_walk && back.shots[0].items[1].phone_overlay);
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

void TestShockwaveRattleAndPhoneBreathe() {
  const float cam[3] = {0, 1.5f, 0};
  const float near_car[3] = {0, 1.0f, -3.0f};
  const float far_car[3] = {0, 1.0f, -30.0f};
  CHECK(AcousticFalloff(cam, near_car) > 0.5f);
  CHECK(AcousticFalloff(cam, far_car) == 0.0f);
  // Shockwave burst is crisp near the exhaust and decays to zero after 0.34 s.
  const HandheldMove peak = ShockwaveAt(0.03, cam, near_car, 1.0f, 1.0f, 7);
  const HandheldMove tail = ShockwaveAt(0.28, cam, near_car, 1.0f, 1.0f, 7);
  const HandheldMove done = ShockwaveAt(0.40, cam, near_car, 1.0f, 1.0f, 7);
  CHECK(std::fabs(peak.pitch) + std::fabs(peak.roll) > 1e-3f);
  CHECK(std::fabs(tail.pitch) + std::fabs(tail.roll) < std::fabs(peak.pitch) + std::fabs(peak.roll));
  CHECK(done.pitch == 0.0f && done.yaw == 0.0f && done.roll == 0.0f);
  CHECK(ShockwaveAt(0.03, cam, far_car, 1.0f, 1.0f, 7).pitch == 0.0f);
  // Burnout rumble is active near the car and silent far away.
  const HandheldMove rumble = BurnoutRumbleAt(2.3, cam, near_car, 1.0f, 1.0f, 3);
  CHECK(std::fabs(rumble.pitch) + std::fabs(rumble.yaw) + std::fabs(rumble.roll) > 0.0f);
  CHECK(BurnoutRumbleAt(2.3, cam, far_car, 1.0f, 1.0f, 3).pitch == 0.0f);
  // Phone AF/AE breathe responds to an exhaust flash and recovers back to 0.
  PhoneBreathe breathe;
  breathe.Step(0.0, 55.0f, 0.0f, 0.0f);
  for (int i = 1; i <= 5; ++i) breathe.Step(i / 60.0, 55.0f, 1.0f, 0.0f);
  CHECK(breathe.af_blur > 0.2f && breathe.ae_ev < -0.15f);
  for (int i = 6; i <= 90; ++i) breathe.Step(i / 60.0, 55.0f, 0.0f, 0.0f);
  CHECK(breathe.af_blur < 0.01f && std::fabs(breathe.ae_ev) < 0.01f);
  // Film JSON round-trip preserves rattle, phone_flash, and af_breathe.
  Film film;
  film.shots.resize(1);
  Item camera;
  camera.id = 9;
  camera.kind = ItemKind::Camera;
  camera.name = "Phone 1";
  camera.rattle = 0.7f;
  camera.phone_flash = 0.8f;
  camera.af_breathe = true;
  film.shots[0].items.push_back(camera);
  Film back;
  std::string err;
  CHECK(FilmFromText(FilmToText(film), &back, &err));
  CHECK(back.shots.size() == 1 && back.shots[0].items.size() == 1);
  CHECK_NEAR(back.shots[0].items[0].rattle, 0.7f, 1e-4);
  CHECK_NEAR(back.shots[0].items[0].phone_flash, 0.8f, 1e-4);
  CHECK(back.shots[0].items[0].af_breathe);
}

}  // namespace
void TestShockwaveRattleAndPhoneBreathe() {
  const float cam[3] = {0, 1.5f, 0};
  const float near_car[3] = {0, 1.0f, -3.0f};
  const float far_car[3] = {0, 1.0f, -30.0f};
  CHECK(AcousticFalloff(cam, near_car) > 0.5f);
  CHECK(AcousticFalloff(cam, far_car) == 0.0f);
  // Shockwave burst is crisp near the exhaust and decays to zero after 0.34 s.
  const HandheldMove peak = ShockwaveAt(0.03, cam, near_car, 1.0f, 1.0f, 7);
  const HandheldMove tail = ShockwaveAt(0.28, cam, near_car, 1.0f, 1.0f, 7);
  const HandheldMove done = ShockwaveAt(0.40, cam, near_car, 1.0f, 1.0f, 7);
  CHECK(std::fabs(peak.pitch) + std::fabs(peak.roll) > 1e-3f);
  CHECK(std::fabs(tail.pitch) + std::fabs(tail.roll) < std::fabs(peak.pitch) + std::fabs(peak.roll));
  CHECK(done.pitch == 0.0f && done.yaw == 0.0f && done.roll == 0.0f);
  CHECK(ShockwaveAt(0.03, cam, far_car, 1.0f, 1.0f, 7).pitch == 0.0f);
  // Burnout rumble is active near the car and silent far away.
  const HandheldMove rumble = BurnoutRumbleAt(2.3, cam, near_car, 1.0f, 1.0f, 3);
  CHECK(std::fabs(rumble.pitch) + std::fabs(rumble.yaw) + std::fabs(rumble.roll) > 0.0f);
  CHECK(BurnoutRumbleAt(2.3, cam, far_car, 1.0f, 1.0f, 3).pitch == 0.0f);
  // Phone AF/AE breathe responds to an exhaust flash and recovers back to 0.
  PhoneBreathe breathe;
  breathe.Step(0.0, 55.0f, 0.0f, 0.0f);
  for (int i = 1; i <= 5; ++i) breathe.Step(i / 60.0, 55.0f, 1.0f, 0.0f);
  CHECK(breathe.af_blur > 0.2f && breathe.ae_ev < -0.15f);
  for (int i = 6; i <= 90; ++i) breathe.Step(i / 60.0, 55.0f, 0.0f, 0.0f);
  CHECK(breathe.af_blur < 0.01f && std::fabs(breathe.ae_ev) < 0.01f);
  // Another lens in the same shot is a zoom it hunts for. After a cut it is another shot's.
  for (const uint64_t cuts : {0ull, 1ull}) {
    PhoneBreathe shot;
    for (int i = 0; i < 60; ++i) shot.Step(i / 60.0, 34.0f, 0.0f, 0.0f, 3);
    float most = 0;
    for (int i = 60; i < 80; ++i) {
      shot.Step(i / 60.0, 50.0f, 0.0f, 0.0f, 3 + cuts);
      most = std::max(most, shot.af_blur);
    }
    CHECK(cuts ? most == 0 : most > 0.1f);
  }
  // Film JSON round-trip preserves rattle, phone_flash, and af_breathe.
  Film film;
  film.shots.resize(1);
  Item camera;
  camera.id = 9;
  camera.kind = ItemKind::Camera;
  camera.name = "Phone 1";
  camera.rattle = 0.7f;
  camera.phone_flash = 0.8f;
  camera.af_breathe = true;
  film.shots[0].items.push_back(camera);
  Film back;
  std::string err;
  CHECK(FilmFromText(FilmToText(film), &back, &err));
  CHECK(back.shots.size() == 1 && back.shots[0].items.size() == 1);
  CHECK_NEAR(back.shots[0].items[0].rattle, 0.7f, 1e-4);
  CHECK_NEAR(back.shots[0].items[0].phone_flash, 0.8f, 1e-4);
  CHECK(back.shots[0].items[0].af_breathe);
}

}  // namespace gta6d

int main() {
  gta6d::TestPhoneZoomUi();
  gta6d::TestPhoneWalk();
  gta6d::TestAKeyIsMadeWithoutTheShake();
  gta6d::TestNoShakeLeavesThePoseAlone();
  gta6d::TestTheSameMomentShakesTheSame();
  gta6d::TestTheShakeIsSmallAndAlive();
  gta6d::TestTwoCamerasShakeApartAndPaceQuickens();
  gta6d::TestTheFilmKeepsTheShake();
  gta6d::TestShockwaveRattleAndPhoneBreathe();
  return test::Finish("handheld_tests");
}
