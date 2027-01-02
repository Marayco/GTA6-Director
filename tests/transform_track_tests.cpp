#include "core/transform_track.h"

#include <cmath>
#include <cstdio>
#include <iostream>

#include "core/drive_plan.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/trim.h"
#include "core/walk_plan.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* expr, int line) {
  if (!ok) {
    std::cerr << "FAIL line " << line << ": " << expr << "\n";
    ++g_failures;
  }
}

#define CHECK(x) Check((x), #x, __LINE__)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (eps))

using namespace gta6d;

void SampleLinearAndHoldAndBarrelRoll() {
  std::vector<TransformKey> keys;
  TransformKey k0;
  k0.frame = 0;
  k0.position[0] = 0.0f;
  k0.position[1] = 10.0f;
  k0.position[2] = 0.0f;
  k0.heading = 0.0f;
  k0.pitch = 0.0f;
  k0.roll = 0.0f;
  k0.ease = KeyEase::Linear;

  TransformKey k1;
  k1.frame = 60;
  k1.position[0] = 60.0f;
  k1.position[1] = 40.0f;
  k1.position[2] = -120.0f;
  k1.heading = 180.0f;
  k1.pitch = 30.0f;
  k1.roll = 360.0f;  // full barrel roll, must NOT wrap to 0
  k1.ease = KeyEase::Linear;

  SetTransformKey(&keys, k1);
  SetTransformKey(&keys, k0);
  CHECK(keys.size() == 2 && keys[0].frame == 0 && keys[1].frame == 60);

  TransformSample mid{};
  CHECK(SampleTransformTrack(keys, 30.0, &mid));
  CHECK_NEAR(mid.position[0], 30.0, 1e-4);
  CHECK_NEAR(mid.position[1], 25.0, 1e-4);
  CHECK_NEAR(mid.position[2], -60.0, 1e-4);
  CHECK_NEAR(mid.heading, 90.0, 1e-4);
  CHECK_NEAR(mid.pitch, 15.0, 1e-4);
  CHECK_NEAR(mid.roll, 180.0, 1e-4);

  // Hold mode stays constant until the next key.
  keys[0].ease = KeyEase::Hold;
  CHECK(SampleTransformTrack(keys, 59.0, &mid));
  CHECK_NEAR(mid.position[0], 0.0, 1e-4);
  CHECK_NEAR(mid.roll, 0.0, 1e-4);
  CHECK(SampleTransformTrack(keys, 60.0, &mid));
  CHECK_NEAR(mid.position[0], 60.0, 1e-4);
  CHECK_NEAR(mid.roll, 360.0, 1e-4);
}

void SmoothSplineAndKeyOps() {
  std::vector<TransformKey> keys;
  for (int i = 0; i < 4; ++i) {
    TransformKey k;
    k.frame = i * 30;
    k.position[0] = static_cast<float>(i * 10);
    k.position[1] = static_cast<float>((i == 1 || i == 2) ? 20 : 0);
    k.position[2] = 0.0f;
    k.pitch = static_cast<float>(i * 15);
    k.ease = KeyEase::Smooth;
    SetTransformKey(&keys, k);
  }
  CHECK(PrevTransformKey(keys, 60) == 30);
  CHECK(NextTransformKey(keys, 30) == 60);
  CHECK(PrevTransformKey(keys, 0) == -1);
  CHECK(NextTransformKey(keys, 90) == -1);
  CHECK(MoveTransformKey(&keys, 30, 40));
  CHECK(!MoveTransformKey(&keys, 40, 60));  // occupied
  CHECK(FindTransformKey(keys, 40) != nullptr);
  CHECK(RemoveTransformKey(&keys, 40));
  CHECK(keys.size() == 3);
}

void TrimPreservesCurveBoundary() {
  std::vector<TransformKey> keys;
  TransformKey a, b;
  a.frame = 0;
  a.position[0] = 0.0f;
  a.roll = 0.0f;
  a.ease = KeyEase::Linear;
  b.frame = 100;
  b.position[0] = 100.0f;
  b.roll = 200.0f;
  b.ease = KeyEase::Linear;
  keys = {a, b};
  TrimTransformKeys(&keys, 25, 76);  // [25, 75] -> length 51, frames 0..50
  CHECK(keys.size() == 2);
  CHECK(keys.front().frame == 0 && keys.back().frame == 50);
  CHECK_NEAR(keys.front().position[0], 25.0, 1e-4);
  CHECK_NEAR(keys.front().roll, 50.0, 1e-4);
  CHECK_NEAR(keys.back().position[0], 75.0, 1e-4);
  CHECK_NEAR(keys.back().roll, 150.0, 1e-4);
}

void FilmIoAndDriveBakeRoundTrip() {
  Film film = GameFilm();
  Shot& shot = film.shots.front();
  Item plane;
  plane.id = 10;
  plane.kind = ItemKind::Vehicle;
  plane.name = "Dodo";
  plane.kit = "Vehicles/Planes/dodo/Dodo";
  plane.tilt[0] = 12.0f;
  plane.tilt[1] = -8.0f;

  TransformKey k0, k1;
  k0.frame = 0;
  k0.position[0] = 0; k0.position[1] = 100; k0.position[2] = 0;
  k0.heading = 0; k0.pitch = 10; k0.roll = 0;
  k0.ease = KeyEase::Linear;
  k1.frame = 60;
  k1.position[0] = 0; k1.position[1] = 160; k1.position[2] = -300;
  k1.heading = 90; k1.pitch = 20; k1.roll = 360;
  k1.ease = KeyEase::EaseIn;
  plane.transform_keys = {k0, k1};
  shot.items.push_back(plane);

  std::string json = FilmToText(film);
  Film parsed;
  std::string err;
  CHECK(FilmFromText(json, &parsed, &err));
  const Item* loaded = nullptr;
  for (const Item& it : parsed.shots.front().items) {
    if (it.id == 10) loaded = &it;
  }
  CHECK(loaded != nullptr);
  if (loaded) {
    CHECK_NEAR(loaded->tilt[0], 12.0, 1e-3);
    CHECK_NEAR(loaded->tilt[1], -8.0, 1e-3);
    CHECK(loaded->transform_keys.size() == 2);
    if (loaded->transform_keys.size() == 2) {
      CHECK(loaded->transform_keys[1].frame == 60);
      CHECK_NEAR(loaded->transform_keys[1].roll, 360.0, 1e-3);
      CHECK(loaded->transform_keys[1].ease == KeyEase::EaseIn);
    }
    // BakeDrives turns transform_keys into a keyed 6-DOF DriveTrack even with 0 drives.
    const DriveTracks baked = BakeDrives(parsed.shots.front().items, 60, DriveWorld{});
    const auto track = TrackOf(baked, 10);
    CHECK(track && track->keyed && track->poses.size() == 61);
    if (track && track->poses.size() == 61) {
      const VehiclePose mid = TrackAt(*track, 30.0);
      CHECK(mid.position[1] > 120.0f && mid.position[1] < 160.0f);
      CHECK(mid.bank > 1.5f);  // mid barrel roll > 90 deg in radians
    }
  }
}

}  // namespace

int main() {
  SampleLinearAndHoldAndBarrelRoll();
  SmoothSplineAndKeyOps();
  TrimPreservesCurveBoundary();
  FilmIoAndDriveBakeRoundTrip();
  if (g_failures > 0) {
    std::cerr << g_failures << " transform_track test(s) failed.\n";
    return 1;
  }
  std::cout << "transform_track_tests passed.\n";
  return 0;
}
