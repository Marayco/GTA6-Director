#include <cmath>
#include <string>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recorded_wind.h"

using namespace gta6d;

namespace {

WindNow MakeWind(float t, float speed, float angle_rad, float gust_x, float fx) {
  WindNow w;
  w.valid = true;
  w.time = 1000.0f + t;
  w.speed = speed;
  w.strength = speed / 12.0f;
  w.base_dir[0] = std::cos(angle_rad);
  w.base_dir[1] = std::sin(angle_rad);
  w.base_dir[2] = 0.0f;
  w.base_vel[0] = w.base_dir[0] * speed;
  w.base_vel[1] = w.base_dir[1] * speed;
  w.gust_vel[0] = gust_x;
  w.gust_vel[1] = -gust_x * 0.5f;
  w.smooth_vel[0] = w.base_vel[0] + w.gust_vel[0];
  w.smooth_vel[1] = w.base_vel[1] + w.gust_vel[1];
  w.field_pos[0] = fx;
  w.field_pos[1] = 42.0f + t * 2.0f;
  w.field_pos[2] = 10.0f;
  w.gust_wave[0] = std::max(0.0f, 5.0f - t);
  w.gust_wave[1] = 1.2f;
  w.gust_wave[2] = 0.0f;
  w.gust_wave[3] = 0.5f;
  return w;
}

void TestWrapLerpAcrossPeriodicSeam() {
  // Wrapping across +12600 -> -12600 or 12595 -> 5 (mod 12600):
  const float mid = WrapLerp(12595.0f, 5.0f, 0.5f, kWindFieldWrap);
  // 12595 + 5 = 12600 -> wraps to 0!
  CHECK(std::fabs(mid) < 0.01f || std::fabs(mid - kWindFieldWrap) < 0.01f);

  const float back = WrapLerp(5.0f, 12595.0f, 0.25f, kWindFieldWrap);
  CHECK(std::fabs(back - 2.5f) < 0.01f);

  // Normal non-wrapping range
  CHECK(std::fabs(WrapLerp(100.0f, 200.0f, 0.5f, kWindFieldWrap) - 150.0f) < 0.01f);
}

void TestWindLogThinningAndPruneAndStartLater() {
  WindLog log;
  for (int i = 0; i <= 100; ++i) {
    const double t = i * 0.05;  // 0..5 s at 20 Hz
    log.Look(t, MakeWind(static_cast<float>(t), 2.0f + static_cast<float>(t) * 0.5f, 0.5f, static_cast<float>(std::sin(t)), static_cast<float>(t * 10.0)));
  }
  CHECK(log.seen());
  RecordedWind kept = log.Kept();
  CHECK(kept.samples.size() >= 10 && kept.samples.size() <= 55);
  CHECK(kept.samples.front().seconds == 0.0);
  CHECK(std::fabs(kept.samples.back().seconds - 5.0) < 1e-4);

  // Prune before 3.0 s
  log.PruneBefore(3.0);
  RecordedWind pruned = log.Kept();
  CHECK(!pruned.samples.empty());
  CHECK(pruned.samples.front().seconds <= 3.0 + 1e-4);
  CHECK(pruned.samples.back().seconds >= 4.95);

  // StartLater(2.0) rebases to 0..3.0 s with interpolated baseline at t=0.
  StartLater(&kept, 2.0);
  CHECK(!kept.samples.empty());
  CHECK(std::fabs(kept.samples.front().seconds) < 1e-6);
  CHECK(std::fabs(kept.samples.front().wind.speed - 3.0f) < 0.1f);
  CHECK(std::fabs(kept.samples.back().seconds - 3.0) < 1e-4);
}

void TestWindAtInterpolationSlowMoAndTrim() {
  Shot shot;
  RecordedWind rec;
  rec.samples.push_back({0.0, MakeWind(0.0f, 2.0f, 0.0f, 0.0f, 12590.0f)});
  rec.samples.push_back({1.0, MakeWind(1.0f, 6.0f, 1.5707963f, 2.0f, 10.0f)});
  shot.winds.push_back(WindOfTake(rec, 60, 0));

  // Halfway frame (frame 30 = 0.5 s) + fractional slow-mo frame (frame 15.5)
  const WindNow mid = WindAt(shot, 30.0);
  CHECK(mid.valid);
  CHECK(std::fabs(mid.speed - 4.0f) < 0.01f);
  CHECK(std::fabs(mid.gust_vel[0] - 1.0f) < 0.01f);
  // Direction stays unit-normalized at ~45 deg!
  const float dlen = std::sqrt(mid.base_dir[0] * mid.base_dir[0] + mid.base_dir[1] * mid.base_dir[1]);
  CHECK(std::fabs(dlen - 1.0f) < 1e-4f);
  CHECK(std::fabs(mid.base_dir[0] - 0.7071f) < 0.01f);
  // Field pos wraps cleanly across 12600 (12590 -> 10 => halfway is 0)!
  CHECK(std::fabs(mid.field_pos[0]) < 0.05f || std::fabs(mid.field_pos[0] - kWindFieldWrap) < 0.05f);

  const WindNow q = WindAt(shot, 15.0);
  CHECK(std::fabs(q.speed - 3.0f) < 0.01f);

  // Trim to [15, 45) -> frame 0 should match speed=3.0
  TrimWinds(&shot, 15, 45);
  CHECK(!shot.winds.empty());
  const WindNow trimmed0 = WindAt(shot, 0.0);
  CHECK(trimmed0.valid && std::fabs(trimmed0.speed - 3.0f) < 0.05f);
}

void TestFilmJsonRoundTripAndBackwardCompatibility() {
  Film film = GameFilm();
  RecordedWind rec;
  rec.samples.push_back({0.0, MakeWind(0.0f, 3.5f, 0.2f, 0.4f, -1500.0f)});
  rec.samples.push_back({2.0, MakeWind(2.0f, 7.5f, 0.6f, 1.2f, -1480.0f)});
  film.shots[0].winds.push_back(WindOfTake(rec, film.fps, 0));

  const std::string json = FilmToText(film);
  CHECK(json.find("\"world_winds\"") != std::string::npos);

  Film read;
  std::string err;
  CHECK(FilmFromText(json, &read, &err));
  CHECK(SameFilm(film, read));
  CHECK(read.shots[0].winds.size() == 1);
  const WindNow w = WindAt(read.shots[0], 60.0);
  CHECK(w.valid && std::fabs(w.speed - 5.5f) < 0.05f);

  // Legacy film without world_winds loads cleanly with empty winds.
  Film legacy = GameFilm();
  const std::string legacy_json = FilmToText(legacy);
  CHECK(legacy_json.find("\"world_winds\"") == std::string::npos);
  Film legacy_read;
  CHECK(FilmFromText(legacy_json, &legacy_read, &err));
  CHECK(legacy_read.shots[0].winds.empty());
  CHECK(!WindAt(legacy_read.shots[0], 0.0).valid);
}

}  // namespace

int main() {
  TestWrapLerpAcrossPeriodicSeam();
  TestWindLogThinningAndPruneAndStartLater();
  TestWindAtInterpolationSlowMoAndTrim();
  TestFilmJsonRoundTripAndBackwardCompatibility();
  return test::Finish("recorded_wind_tests");
}
