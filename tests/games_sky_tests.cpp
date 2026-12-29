// What the game had of its own before the director set its clock and its weather, and what they go back to: one record, whatever the
// person tries meanwhile, and what of it a recording is made in.

#include <cmath>

#include "check.h"
#include "core/games_sky.h"
#include "core/model_key.h"

using namespace gta6d;

namespace {

bool Near(float a, float b) { return std::fabs(a - b) < 0.02f; }

// The game's clock and the director's ticks, in the order KeepSky has them (plugin/director.cpp).
struct Clock {
  float hour = 12;
  HourBefore before;
  float asked = -1, own = -1;   // g_hour_wish, g_hour_of_film

  // `own_now`: the film's own hour; `recorded`: that of its recording, shown where the film has none of its own; `keyed`: its keys'.
  void Tick(float own_now, float recorded, float keyed = -1) {
    if (own_now != own) {
      own = own_now;
      if (own >= 0) asked = own;
    }
    const bool by_film = keyed >= 0 || (recorded >= 0 && own < 0);
    asked = before.Step(by_film, own, asked, hour);
    if (asked >= 0) hour = asked;
    asked = -1;
    if (by_film) hour = keyed >= 0 ? keyed : recorded;
    hour += 1e-5f;
  }
  void Ticks(float own_now, float recorded, float keyed = -1) {
    for (int i = 0; i < 50; ++i) Tick(own_now, recorded, keyed);
  }
  void Off() {
    if (const float back = before.Off(); back >= 0) hour = back;
  }
  float Plain() const { return asked >= 0 ? asked : before.held() ? before.plain() : hour; }
};

// The game has noon and the film was recorded at three. Whatever hour the person tries and takes back, the game has noon again when
// the camera goes. Fails if what the clock has when the recording takes it anew counts as the game's.
void TriedAndTakenBack() {
  Clock game;
  game.Ticks(-1, 3);
  CHECK(Near(game.hour, 3) && game.before.held() && Near(game.before.plain(), 12));
  game.Ticks(20, 3);
  CHECK(Near(game.hour, 20) && !game.before.held());
  game.Ticks(-1, 3);   // undone, or reset
  CHECK(Near(game.hour, 3) && Near(game.before.plain(), 12));
  // The clock stopped, which gives the film the hour it stands at, and let run again.
  game.Ticks(game.hour, 3);
  game.Ticks(-1, 3);
  game.Off();
  CHECK(Near(game.hour, 12) && !game.before.held());
  // The film opened with an hour of the person's own over its recording: reset, the same.
  Clock opened;
  opened.Ticks(20, 3);
  opened.Ticks(-1, 3);
  opened.Off();
  CHECK(Near(opened.hour, 12));
  // Keys of the time of day over an hour of its own, and both reset in one.
  Clock keyed;
  keyed.Ticks(20, 3);
  keyed.Ticks(20, 3, 6);
  CHECK(Near(keyed.hour, 6) && Near(keyed.before.plain(), 20));
  keyed.Ticks(-1, 3);
  CHECK(Near(keyed.hour, 3) && Near(keyed.before.plain(), 12));
  keyed.Off();
  CHECK(Near(keyed.hour, 12));
}

// What the person set stays with the game when the camera goes, as ever; and the next time what the game has then is its own.
void TheirOwnStays() {
  Clock game;
  game.Ticks(20, 3);
  game.Off();
  CHECK(Near(game.hour, 20));
  game.hour = 22;   // played on
  game.Ticks(20, 3);
  game.Ticks(-1, 3);
  game.Off();
  CHECK(Near(game.hour, 22));
  // An old film: an hour of its own, then keys, which go with the camera and leave that hour.
  Clock old;
  old.Ticks(20, -1);
  old.Ticks(20, -1, 6);
  old.Off();
  CHECK(Near(old.hour, 20));
  Clock keys;
  keys.Ticks(-1, -1, 6);
  keys.Ticks(-1, -1);   // taken away again
  CHECK(Near(keys.hour, 12) && !keys.before.held());
}

// A film without a recording after one with it: the game has its own again and goes on, and the next record is of what it has then.
void GivenBackOnce() {
  Clock game;
  game.Ticks(-1, 3);
  game.Ticks(-1, -1);
  CHECK(Near(game.hour, 12) && !game.before.held());
  game.hour = 14;
  game.Ticks(-1, 5);
  game.Off();
  CHECK(Near(game.hour, 14));
}

// The queue: each scene begins with what the person has (SessionBack), while the clock still has the hour of the scene before. The
// camera going in the middle of it, or the end of it, leaves the game's own. Fails if that hour is taken for the game's.
void TheQueue() {
  const auto session = [](Clock* game, const HourBefore& before, float hour) {
    game->before = before;
    game->before.ComesBack(hour);
    game->asked = hour;
  };
  for (const bool shown : {false, true}) {   // the person's own film shows a recording, or none
    for (const bool own_scene : {false, true}) {
      Clock game;
      game.Ticks(-1, shown ? 3.0f : -1.0f);
      const HourBefore before = game.before;
      const float hour = game.Plain();
      CHECK(Near(hour, 12));
      session(&game, before, hour);
      game.Ticks(-1, 5);
      session(&game, before, hour);
      if (own_scene) game.Ticks(22, -1);   // a scene with an hour of its own, and one more with a recording
      if (own_scene) session(&game, before, hour);
      game.Ticks(-1, 7);
      Clock closed = game;
      closed.Off();
      CHECK(Near(closed.hour, 12));
      session(&game, before, hour);
      game.Ticks(-1, shown ? 3.0f : -1.0f);
      CHECK(Near(game.hour, shown ? 3.0f : 12.0f));
      game.Off();
      CHECK(Near(game.hour, 12));
    }
  }
}

const uint32_t kClear = Joaat("am_clear"), kClouds = Joaat("am_clouds"), kRain = Joaat("am_rain"), kFog = Joaat("am_fog");
const uint32_t kStorm = Joaat("am_storm");

SkyNow Between(uint32_t from, uint32_t to, float blend) {
  SkyNow sky;
  sky.from = from;
  sky.to = to;
  sky.blend = blend;
  return sky;
}

// The game's sky, and the director's ticks as KeepSky and KeepTakesSky have them.
struct Weather {
  SkyNow sky = Between(kClear, kClouds, 0.3f);
  uint32_t kept = 0;
  WeatherBefore before;
  uint32_t page = 0;
  bool takes = false;

  void TakesOver() {
    if (!takes) return;
    takes = false;
    sky = before.Back(kept);
    if (page == 0) before.Forget();
  }
  void Tick(uint32_t page_now, const SkyNow& taken) {
    if (page_now != page) {
      if (page_now != 0) {
        if (page == 0) {
          before.Take(sky, sky.to, kept);
          before.KeptOn(kept);
        }
        kept = page_now;
        sky = Between(page_now, page_now, 0);
      } else {
        kept = KeptAgain(before.kept(), page, kept);   // one of the cycle's stays until that moves on
        if (kept != 0) sky = Between(kept, kept, 0);
        if (!taken.weather() && !takes) before.Forget();
      }
      page = page_now;
    }
    if (!taken.weather()) return TakesOver();
    if (!takes) {
      before.Take(sky, sky.to, kept);
      takes = before.known();
    }
    if (takes) sky = taken;
  }
};
bool Same(const SkyNow& a, const SkyNow& b) { return a.from == b.from && a.to == b.to && a.blend == b.blend; }

// A kind of the World page is chosen over a recorded weather and let go again: the game has back what it had before both. Fails if
// what the sky has when the recorded one is told anew counts as the game's.
void AWeatherTried() {
  const SkyNow rain = Between(kRain, kStorm, 0.5f), games = Between(kClear, kClouds, 0.3f);
  Weather game;
  game.Tick(0, rain);
  CHECK(Same(game.sky, rain) && game.before.known() && game.before.next() == kClouds);
  game.Tick(kFog, {});
  CHECK(game.kept == kFog && game.before.known() && game.before.next() == kClouds && !game.takes);
  game.Tick(kStorm, {});
  game.Tick(0, rain);
  CHECK(Same(game.sky, rain) && Same(game.before.sky(), games));
  game.TakesOver();
  CHECK(Same(game.sky, games) && !game.before.known());
  // The page's first, and the recorded one once it is let go.
  Weather page;
  page.Tick(kFog, {});
  page.Tick(0, rain);
  page.TakesOver();
  CHECK(Same(page.sky, games));
  // A film with neither after it: given back, and what comes then is the game's own.
  Weather other;
  other.Tick(0, rain);
  other.Tick(0, {});
  CHECK(Same(other.sky, games) && !other.before.known());
  other.sky = Between(kFog, kFog, 0);
  other.Tick(0, rain);
  other.TakesOver();
  CHECK(other.sky.to == kFog);
}

// One that a script of the game keeps is kept again after the page's, and the sky goes back to it after a recording's.
void AScriptsWeather() {
  const SkyNow rain = Between(kRain, kRain, 0);
  Weather game;
  game.kept = kStorm;
  game.sky = Between(kStorm, kStorm, 0);
  game.Tick(0, rain);
  game.Tick(kFog, {});
  game.Tick(0, rain);
  CHECK(game.kept == kStorm && Same(game.sky, rain));
  game.TakesOver();
  CHECK(game.sky.from == kStorm && game.sky.to == kStorm && game.sky.blend == 0);
  // It began to keep one while the recorded weather was shown.
  Weather later;
  later.Tick(0, rain);
  later.kept = kStorm;
  later.Tick(kFog, {});
  later.Tick(0, rain);
  CHECK(later.kept == kStorm);
  // A sky that cannot be read is not taken, and there is nothing to give back.
  WeatherBefore none;
  none.Take({}, kRain, 0);
  CHECK(!none.known() && none.next() == kRain && !none.Back(0).weather());
}

// The person's own recording is made in the game's hour and weather, one for an actor of the film in the film's. Fails if every
// recording begins in the sky of the film that is open.
void WhatItIsRecordedIn() {
  const auto is = [](const SkyGoesBack& back, bool hour, bool weather) { return back.hour == hour && back.weather == weather; };
  CHECK(is(SkyAsTheCameraGoes(true, false, false), true, true));
  CHECK(is(SkyAsTheCameraGoes(true, true, false), false, false));
  CHECK(is(SkyAsTheCameraGoes(true, false, true), false, true));   // the keys are the person's: their clock stands
  CHECK(is(SkyAsTheCameraGoes(false, false, false), true, true) && is(SkyAsTheCameraGoes(false, false, true), true, true));
  // Noon, the film of a night open; recorded meanwhile, a mission sets the clock to eight: at the end the game has eight, not noon.
  Clock game;
  game.Ticks(-1, 3);
  if (SkyAsTheCameraGoes(true, false, false).hour) game.Off();
  CHECK(Near(game.hour, 12));
  game.hour = 8;
  game.Ticks(-1, 3);
  game.Off();
  CHECK(Near(game.hour, 8));
}

}  // namespace

int main() {
  TriedAndTakenBack();
  TheirOwnStays();
  GivenBackOnce();
  TheQueue();
  AWeatherTried();
  AScriptsWeather();
  WhatItIsRecordedIn();
  return test::Finish("games_sky_tests");
}
