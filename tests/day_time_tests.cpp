// The time of day over a film (core/day_time.h): keys of the clock's hour that go forward from one to the next, over
// midnight as well, put in, dragged in the graph, cut with the film, taken back, and when the world must run a moment
// for the exposure.

#include "core/day_time.h"

#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/graph_track.h"
#include "core/trim.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

bool Near(double a, double b, double slack = 1e-3) { return std::fabs(a - b) <= slack; }

LookKey Key(int frame, float hour, KeyEase ease = KeyEase::Linear) { return LookKey{frame, hour, ease}; }

bool Same(const std::vector<LookKey>& a, const std::vector<LookKey>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i].frame != b[i].frame || a[i].ease != b[i].ease || !Near(a[i].value, b[i].value, 1e-5)) return false;
  }
  return true;
}

float HourAt(const std::vector<LookKey>& keys, double frame) {
  float hour = -1;
  return SampleHour(keys, frame, &hour) ? hour : -1;
}

void AClockHasItsHours() {
  CHECK(ClockHour(0) == 0 && ClockHour(24) == 0 && Near(ClockHour(25.5), 1.5) && Near(ClockHour(-1), 23));
  CHECK(ClockHour(23.99999999) < 24.0f);
  CHECK(HourText(18.0833) == "18:05" && HourText(0) == "00:00" && HourText(24) == "00:00" && HourText(23.9999) == "00:00");
  CHECK(Near(HoursApart(23.5f, 0.25f), 0.75) && Near(HoursApart(6, 18), 12) && HoursApart(9, 9) == 0);
  for (const DayMoment& moment : kDayMoments) CHECK(std::string(moment.tip).rfind(HourText(moment.hour), 0) == 0);
}

void TimeGoesForward() {
  // A sunset into the night, on over midnight to the morning: never back through the day.
  const std::vector<LookKey> night = {Key(0, 18), Key(100, 22), Key(200, 5)};
  CHECK(Near(HourAt(night, 50), 20) && Near(HourAt(night, 100), 22));
  CHECK(Near(HourAt(night, 150), 1.5) && Near(HourAt(night, 200), 5) && Near(HourAt(night, 900), 5));
  double before = 18;
  for (int frame = 1; frame <= 200; ++frame) {
    const double step = std::fmod(HourAt(night, frame) - before + 24.0, 24.0);
    CHECK(step < 0.2);
    before = HourAt(night, frame);
  }
  // Two midnights: the hours keep counting.
  const std::vector<LookKey> days = {Key(0, 20), Key(10, 4), Key(20, 20), Key(30, 4)};
  const std::vector<LookKey> counted = HoursUnwound(days);
  CHECK(counted[1].value == 28 && counted[2].value == 44 && counted[3].value == 52);
  CHECK(Near(HourAt(days, 25), 0));
  // From midnight to midnight is a whole day, and the same hour twice stands still.
  CHECK(Near(HourAt({Key(0, 0), Key(24, 24)}, 6), 6) && Near(HourAt({Key(0, 9), Key(24, 9)}, 12), 9));
  float none = 7;
  CHECK(!SampleHour({}, 3, &none) && none == 7);
}

// A key at the hour of the one before stands still, also where counting past midnight rounds the hours.
void TheSameHourStandsStill() {
  for (int minutes = 0; minutes < 24 * 60; ++minutes) {
    const float hour = static_cast<float>(minutes) / 60.0f;
    const std::vector<LookKey> keys = {Key(0, 23), Key(10, 5), Key(20, 4.9f), Key(30, hour), Key(40, hour), Key(50, hour)};
    const std::vector<LookKey> counted = HoursUnwound(keys);
    CHECK(counted[4].value == counted[3].value && counted[5].value == counted[3].value);
  }
  std::vector<LookKey> keys = {Key(0, 23), Key(100, 5.1f), Key(200, 5.1f)};
  CHECK(InsertHourKey(&keys, 150) && Near(HourAt(keys, 125), 5.1) && Near(HourAt(keys, 175), 5.1));
}

void HoursComeBackOnTheClock() {
  std::vector<LookKey> keys = {Key(0, 18), Key(10, 24), Key(20, 6), Key(30, 6), Key(40, 1)};
  std::vector<LookKey> there = HoursUnwound(keys);
  WindHours(&there);
  CHECK(Same(there, keys));
  // Midnight as the first key is the day's beginning.
  there = {Key(0, 24), Key(10, 48)};
  WindHours(&there);
  CHECK(there[0].value == 0 && there[1].value == 24);
}

void AKeyIsPutWhereTheTimeIs() {
  std::vector<LookKey> keys = {Key(0, 22), Key(100, 4)};
  CHECK(InsertHourKey(&keys, 50) && keys.size() == 3 && Near(keys[1].value, 1));
  CHECK(Near(HourAt(keys, 25), 23.5) && Near(HourAt(keys, 75), 2.5));
  std::vector<LookKey> none;
  CHECK(!InsertHourKey(&none, 5) && !InsertHourKey(nullptr, 5));
}

Document WithHours(std::vector<LookKey> keys) {
  Film film = GameFilm();
  film.shots[0].length = 241;
  film.shots[0].hour_keys = std::move(keys);
  return Document(film);
}

void TheGraphRunsOnPastMidnight() {
  Document doc = WithHours({Key(0, 18), Key(100, 22), Key(200, 5)});
  const GraphTrack track{GraphKind::Look, 0, static_cast<int>(LookChannel::Hour), {}};
  std::vector<GraphKey> keys = GraphKeys(doc.shot(), track, doc.film().fps);
  CHECK(keys.size() == 3 && keys[2].value == 29);
  CHECK(Near(GraphCurve(doc.shot(), track, doc.film().fps)(150), 25.5));
  // Dragged: the last past another midnight stops short of a day, one in the middle stops at its neighbours.
  keys[1].value = 25;
  CHECK(SetGraphValues(&doc, track, {{100, keys[1].value}}, "drag"));
  CHECK(Near(doc.shot().hour_keys[1].value, 1) && Near(HourAt(doc.shot().hour_keys, 100), 1) && Near(HourAt(doc.shot().hour_keys, 200), 5));
  keys[1].value = 40;
  CHECK(SetGraphValues(&doc, track, {{100, keys[1].value}}, "drag") && Near(doc.shot().hour_keys[1].value, 5));
  keys[1].value = 3;
  CHECK(SetGraphValues(&doc, track, {{100, keys[1].value}}, "drag") && Near(doc.shot().hour_keys[1].value, 18));
  keys = GraphKeys(doc.shot(), track, doc.film().fps);
  keys[2].value = 80;
  CHECK(SetGraphValues(&doc, track, {{200, keys[2].value}}, "drag two"));
  keys = GraphKeys(doc.shot(), track, doc.film().fps);
  CHECK(keys[2].value > 41 && keys[2].value < 42);
  keys[0].value = -3;
  CHECK(SetGraphValues(&doc, track, {{0, keys[0].value}}, "drag three") && doc.shot().hour_keys[0].value == 0);
  while (doc.CanUndo()) doc.Undo();
  CHECK(Same(doc.shot().hour_keys, {Key(0, 18), Key(100, 22), Key(200, 5)}));
  CHECK(AddGraphKey(&doc, track, 150) && doc.shot().hour_keys.size() == 4 && Near(doc.shot().hour_keys[2].value, 1.5));
}

void ANightCutInTwoIsStillANight() {
  Shot shot;
  shot.length = 400;
  shot.hour_keys = {Key(0, 20), Key(300, 8)};
  CHECK(TrimShot(&shot, 50, 250, 24, MeasuredGaits()));
  CHECK(shot.hour_keys.size() == 2);
  CHECK(Near(shot.hour_keys[0].value, 22) && Near(shot.hour_keys[1].value, 6));
  CHECK(Near(HourAt(shot.hour_keys, 100), 2));
}

void TheHourHasItsUndo() {
  Document doc(GameFilm());
  FilmWorld rain;
  rain.weather = "own";
  doc.SetWorld(rain);
  // The film had set no hour: undo goes back to the one it was in the game.
  doc.SetHour(18.25f, 9.5f, "world-hour");
  doc.SetHour(19.0f, 18.25f, "world-hour");
  doc.EndGesture();
  CHECK(doc.film().world.hour == 19.0f && doc.UndoLabel() == "Time of day");
  doc.SetHour(23.0f, 19.0f);
  CHECK(doc.Undo() && doc.film().world.hour == 19.0f);
  // Weather changed meanwhile has no undo, and stays through the hour's.
  FilmWorld snow = doc.film().world;
  snow.weather = "am_clear";
  CHECK(doc.SetWorld(snow));
  CHECK(doc.Undo() && doc.film().world.hour == 9.5f && doc.film().world.weather == "am_clear");
  CHECK(!doc.CanUndo());
  CHECK(doc.Redo() && doc.film().world.hour == 19.0f && doc.Redo() && doc.film().world.hour == 23.0f);
  CHECK(doc.film().world.weather == "am_clear");
  doc.SetHour(23.0f, 4.0f);
  CHECK(!doc.CanRedo() && doc.Undo() && doc.film().world.hour == 19.0f);
  doc.SetHour(std::nanf(""), 4.0f);
  CHECK(doc.film().world.hour == 12.0f);
}

void KeysAreKeptInTheFile() {
  const Document doc = WithHours({Key(0, 18, KeyEase::Smooth), Key(100, 24)});
  const std::string text = FilmToText(doc.film());
  Film back;
  CHECK(FilmFromText(text, &back, nullptr) && Same(back.shots[0].hour_keys, doc.shot().hour_keys));
  CHECK(FilmToText(GameFilm()).find("\"hour\"") == std::string::npos);
}

void TheWorldRunsWhenTheLightIsFarOff() {
  HourSettle settle;
  CHECK(settle.Step(12, false, false, HourSettle::kFar));     // the first hour of a standing world
  CHECK(!settle.Step(12.1f, false, false, HourSettle::kFar));
  // Dragging over the day waits, and settles once at where it ends.
  CHECK(!settle.Step(15, false, true, HourSettle::kFar) && !settle.Step(20, false, true, HourSettle::kFar));
  CHECK(settle.Step(20, false, false, HourSettle::kFar) && !settle.Step(20, false, false, HourSettle::kFar));
  // A time-lapse drifting away counts from where it last settled; one that runs needs nothing.
  float hour = 20;
  int runs = 0;
  for (int i = 0; i < 100; ++i) runs += settle.Step(hour += 0.01f, false, false, HourSettle::kFar) ? 1 : 0;
  CHECK(runs == 3 || runs == 4);
  CHECK(!settle.Step(3, true, false, HourSettle::kFar) && !settle.Step(3.1f, false, false, HourSettle::kFar));
  settle.Forget();
  CHECK(settle.Step(3.1f, false, false, HourSettle::kFar));
}

}  // namespace

int main() {
  AClockHasItsHours();
  TimeGoesForward();
  TheSameHourStandsStill();
  HoursComeBackOnTheClock();
  AKeyIsPutWhereTheTimeIs();
  TheGraphRunsOnPastMidnight();
  ANightCutInTwoIsStillANight();
  TheHourHasItsUndo();
  KeysAreKeptInTheFile();
  TheWorldRunsWhenTheLightIsFarOff();
  return test::Finish("day_time_tests");
}
