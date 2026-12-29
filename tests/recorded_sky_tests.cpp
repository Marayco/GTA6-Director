// The hour and the weather of a recording in the film: what the recorder keeps of them, how the film has them at a frame, whose
// counts, that those of a recording stay with its street and those of an actor's take go along with that, and when the game is told.

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/day_time.h"
#include "core/film_io.h"
#include "core/model_key.h"
#include "core/recorded_sky.h"
#include "core/recording.h"
#include "core/take_gun.h"
#include "core/trim.h"

using namespace gta6d;

namespace {

constexpr int kFps = 60;
constexpr double kRate = 16.27;             // seconds of the game's day in one of ours, as the clock of the game went
constexpr float kFewSeconds = 5.0f / 3600;  // of the game's day, in hours
const uint32_t kClear = Joaat("am_clear"), kRain = Joaat("am_rain"), kFog = Joaat("am_fog");
constexpr uint32_t kNoName = 0x9A3F11C7u;   // one of the cycle's that no list of the director has

bool Near(float a, float b, float within) { return std::fabs(a - b) <= within; }
// The clock says whole seconds.
float Clock(double hour) { return static_cast<float>(std::floor(std::fmod(hour, 24.0) * 3600 + 1e-6) / 3600); }

SkyNow Seen(double hour, uint32_t from = kClear, uint32_t to = kClear, float blend = 0, float rain = 0) {
  SkyNow sky;
  sky.hour = hour < 0 ? -1.0f : Clock(hour);
  sky.from = from;
  sky.to = to;
  sky.blend = blend;
  sky.rain = rain;
  return sky;
}
WorldSky Sky(int by, std::vector<SkyHour> hours, std::vector<SkyWeather> weather = {}) {
  WorldSky sky;
  sky.by = by;
  sky.hours = std::move(hours);
  sky.weather = std::move(weather);
  return sky;
}
WorldSky OfATake(WorldSky sky) {
  sky.take = true;
  return sky;
}
Item Actor(int id) {
  Item actor;
  actor.id = id;
  actor.kind = ItemKind::Actor;
  actor.marked = true;
  return actor;
}
const Item& ItemIn(const Document& doc, int id) {
  const std::vector<Item>& items = doc.shot().items;
  return *std::find_if(items.begin(), items.end(), [&](const Item& item) { return item.id == id; });
}
Shot WithSkies(std::vector<WorldSky> skies) {
  Shot shot;
  shot.length = 100000;
  for (int id = 1; id <= 5; ++id) shot.items.push_back(Actor(id));
  shot.skies = std::move(skies);
  return shot;
}
// A recording of so many seconds, looked at each tick.
template <typename Hour>
SkyLog LogOf(double seconds, double tick, Hour hour) {
  SkyLog log;
  for (double t = 0.004; t < seconds; t += tick) log.Look(t, Seen(hour(t)));
  return log;
}

// The clock goes on in the film as it did, from a recording's first frame to its last, whatever the game's pace, and a few keys say
// it. Fails if the hour of the beginning is all that is kept.
void TheClockGoesOn() {
  for (const double tick : {1 / 120.0, 1 / 47.0, 1 / 30.0}) {
    const auto hour = [](double t) { return 11.5 + kRate * t / 3600; };
    const SkyLog log = LogOf(600, tick, hour);
    CHECK(log.jumps() == 0 && std::fabs(log.MinuteMs() - 60000 / kRate) < 5);
    CHECK(Near(log.first().hour, 11.5f, kFewSeconds) && Near(log.last().hour, static_cast<float>(hour(600)), kFewSeconds));
    const Shot shot = WithSkies({SkyOfTake(log.Kept(), kFps, 1)});
    CHECK(shot.skies[0].by == 1 && shot.skies[0].hours.size() == 2 && shot.skies[0].weather.size() == 2);
    float off = 0;
    for (int frame = 0; frame < 600 * kFps; ++frame) {
      off = std::max(off, std::fabs(SkyAt(shot, frame).hour - static_cast<float>(hour(frame / 60.0))));
    }
    CHECK(off < kFewSeconds);
    CHECK(SkyAt(shot, 100000).hour == SkyAt(shot, 600 * kFps).hour);   // over, it is as the recording left it
  }
}

// Past midnight it goes on, and does not run back through the day. A clock that stands, or goes slower with the light, is kept so.
void ThroughTheNight() {
  const SkyLog night = LogOf(500, 1 / 60.0, [](double t) { return 23.5 + kRate * t / 3600; });
  const Shot shot = WithSkies({SkyOfTake(night.Kept(), kFps, 1)});
  CHECK(night.jumps() == 0 && shot.skies[0].hours.size() == 2);
  CHECK(Near(SkyAt(shot, 60 * kFps).hour, 23.77f, 0.01f) && Near(SkyAt(shot, 400 * kFps).hour, 1.308f, 0.01f));

  const auto slower = [](double t) {
    const double ran = t < 100 ? t : t < 250 ? 100 : 100 + 0.7 * (t - 250);
    return 6 + kRate * ran / 3600;
  };
  const Shot stood = WithSkies({SkyOfTake(LogOf(400, 1 / 60.0, slower).Kept(), kFps, 1)});
  CHECK(stood.skies[0].hours.size() <= 5);
  float off = 0;
  for (int frame = 0; frame < 399 * kFps; ++frame) {
    off = std::max(off, std::fabs(SkyAt(stood, frame).hour - static_cast<float>(slower(frame / 60.0))));
  }
  CHECK(off < 1.5f * kFewSeconds);
}

// A mission sets the clock: until that frame it is what it was, and from it on what it is, forward or back. Fails if it glides.
void ItJumps() {
  for (const auto& [before, after] : {std::pair{14.0, 8.25}, {8.0, 11.0}, {7.0, 23.0}, {22.0, 2.0}, {14.0, 14.1}, {14.0, 13.99}}) {
    const double at = 100.003;
    const auto hour = [&, from = before, to = after](double t) { return t < at ? from + kRate * t / 3600 : to + kRate * (t - at) / 3600; };
    const SkyLog log = LogOf(200, 1 / 60.0, hour);
    CHECK(log.jumps() == 1);
    const Shot shot = WithSkies({SkyOfTake(log.Kept(), kFps, 1)});
    CHECK(shot.skies[0].hours.size() == 4);
    float off = 0;
    for (int frame = 0; frame < 199 * kFps; ++frame) {
      if (frame == 6001 || frame == 6002) continue;   // the tick that saw it first
      off = std::max(off, HoursApart(SkyAt(shot, frame).hour, ClockHour(hour(frame / 60.0))));
    }
    CHECK(off < kFewSeconds);
    CHECK(Near(SkyAt(shot, 6000.5).hour, ClockHour(hour(100)), kFewSeconds));
  }
  // A tick that took long is none, nor a clock the film itself set back by a few seconds (ClockByTake).
  SkyLog log;
  log.Look(0, Seen(10));
  log.Look(4, Seen(10 + 4 * kRate / 3600));
  log.Look(4.02, Seen(10 + (4 * kRate - 5) / 3600));
  CHECK(log.jumps() == 0 && log.Kept().hours.size() == 3 && log.Kept().hours.back().hour >= log.Kept().hours[1].hour);
}

// The two weathers the sky was between, and how far, at every frame; the next change goes on from the last; one that is set is there
// at once. Fails if only the weather that comes is kept (GET_NEXT_WEATHER_TYPE).
void TheWeatherGoesOver() {
  const auto sky = [](double t) {
    if (t < 40) return Seen(9, kClear, kNoName, static_cast<float>(t / 40));
    if (t < 120) return Seen(9, kNoName, kRain, static_cast<float>((t - 40) / 100), static_cast<float>((t - 40) / 100));
    return Seen(9, kFog, kFog, 0, 0);
  };
  SkyLog log;
  for (double t = 0; t < 200; t += 1 / 60.0) log.Look(t, sky(t));
  const Shot shot = WithSkies({SkyOfTake(log.Kept(), kFps, 1)});
  CHECK(shot.skies[0].weather.size() <= 8);
  float off = 0, rain = 0;
  for (int frame = 0; frame < 199 * kFps; ++frame) {
    if (frame >= 40 * kFps - 1 && frame <= 40 * kFps + 1) continue;
    if (frame >= 120 * kFps - 1 && frame <= 120 * kFps + 1) continue;
    const SkyNow is = SkyAt(shot, frame), was = sky(frame / 60.0);
    CHECK(is.weather());
    off = std::max(off, WeatherApart(is, was));
    rain = std::max(rain, std::fabs(is.rain - was.rain));
  }
  CHECK(off < 0.03f && rain < 0.06f);
  CHECK(SkyAt(shot, 20 * kFps).from == kClear && SkyAt(shot, 20 * kFps).to == kNoName && Near(SkyAt(shot, 20 * kFps).blend, 0.5f, 0.03f));
  CHECK(WeatherApart(SkyAt(shot, 40 * kFps - 2), SkyAt(shot, 40 * kFps + 2)) < 0.03f);
  CHECK(WeatherApart(SkyAt(shot, 120 * kFps - 2), SkyAt(shot, 120 * kFps + 2)) == 1);
  // The same two set anew.
  SkyLog again;
  for (int i = 0; i < 1200; ++i) again.Look(i / 60.0, Seen(9, kClear, kRain, i < 600 ? 0.9f : 0.1f));
  const Shot set = WithSkies({SkyOfTake(again.Kept(), kFps, 1)});
  CHECK(Near(SkyAt(set, 599).blend, 0.9f, 1e-4f) && Near(SkyAt(set, 600).blend, 0.1f, 1e-4f));
}

// What the game does not say is passed over: the film then has only the rest, or nothing.
void NotSeen() {
  SkyLog log;
  log.Look(0, {});
  log.Look(NAN, Seen(9));
  SkyNow odd = Seen(9, 0, kRain, 0.5f);
  odd.hour = 24;
  log.Look(1, odd);
  odd.from = kRain;
  odd.blend = NAN;
  log.Look(2, odd);
  CHECK(!log.seen() && log.Kept().empty() && log.MinuteMs() == 0);
  CHECK(!SkyAt(WithSkies({SkyOfTake(log.Kept(), kFps, 1)}), 0).any());
  log.Look(3, Seen(9, 0, 0));
  log.Look(4, Seen(-1, kRain, kRain));
  const Shot shot = WithSkies({SkyOfTake(log.Kept(), kFps, 1)});
  CHECK(log.seen() && Near(SkyAt(shot, 0).hour, 9, kFewSeconds) && SkyAt(shot, 0).from == kRain);
  CHECK(Near(log.first().hour, 9, kFewSeconds) && log.first().weather());
  log.Clear();
  CHECK(!log.seen() && log.jumps() == 0);
}

// A film without any is not touched. What the person set in the film counts before what was recorded: the hour, the keys of it, a
// kind of weather. The game's own weather chosen again is that of the recording.
void ThePersonWins() {
  Shot shot = WithSkies({Sky(1, {{0, 3}, {600, 3.5f}}, {{0, kRain, kRain, 0, 1}})});
  FilmWorld world;
  CHECK(!SkyToShow(WithSkies({}), world, 100).any() && !HasRecordedHour(WithSkies({})) && !HasRecordedWeather(WithSkies({})));
  CHECK(Near(SkyToShow(shot, world, 300).hour, 3.25f, 1e-4f) && SkyToShow(shot, world, 300).weather());
  world.hour = 20;
  CHECK(SkyToShow(shot, world, 300).hour < 0 && SkyToShow(shot, world, 300).to == kRain);
  world.hour = 0;
  CHECK(SkyToShow(shot, world, 300).hour < 0);
  world = {};
  world.weather = "am_clear";
  CHECK(!SkyToShow(shot, world, 300).weather() && SkyToShow(shot, world, 300).hour > 3);
  world.weather = "own";
  world.wetness = 0.5f;
  world.people = 0;
  CHECK(SkyToShow(shot, world, 300).weather() && SkyToShow(shot, world, 300).hour > 3);
  LookKey key;
  key.value = 12;
  shot.hour_keys = {key};
  CHECK(SkyToShow(shot, {}, 300).hour < 0 && SkyToShow(shot, {}, 300).weather());
}

// Of several recordings the one under the playhead has the sky; of two at once the one that began first, to its end; and between
// them what is left. The take of an actor who is taken out goes with that one.
void SeveralTakes() {
  Shot shot = WithSkies({OfATake(Sky(2, {{1000, 20}, {2000, 21}})), Sky(1, {{100, 6}, {400, 7}}), Sky(3, {{1500, 12}, {3000, 13}}),
                         OfATake(Sky(9, {{0, 1}, {9000, 2}}))});   // there is no ninth actor
  const auto hour = [&](double frame) { return SkyAt(shot, frame).hour; };
  CHECK(Near(hour(0), 6, 1e-4f) && Near(hour(250), 6.5f, 1e-4f) && Near(hour(700), 7, 1e-4f));
  CHECK(Near(hour(1200), 20.2f, 1e-4f) && Near(hour(1500), 20.5f, 1e-4f) && Near(hour(2000), 21, 1e-4f));
  CHECK(Near(hour(2001), 12.334f, 1e-3f) && Near(hour(9000), 13, 1e-4f));
  shot.items.erase(shot.items.begin() + 1);   // the second actor goes
  CHECK(Near(hour(1200), 7, 1e-4f) && Near(hour(1500), 12, 1e-4f));
  // Two that begin together: the one that was in the film first.
  const Shot both = WithSkies({Sky(4, {{0, 5}, {100, 5}}), Sky(5, {{0, 15}, {200, 15}})});
  CHECK(SkyAt(both, 50).hour == 5 && SkyAt(both, 150).hour == 15);
}

Recording OnFoot(double seconds) {
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i <= static_cast<int>(seconds * 5); ++i) {
    BodySample sample;
    sample.seconds = i / 5.0;
    sample.place = {static_cast<float>(i) * 0.05f, 0, 0};
    recording.body.push_back(sample);
  }
  return recording;
}

// A recording from 3:20 to 4:40 through the film and its file: 4:00 in its middle, and the weather by the game's own hash. Fails
// where the film has no place for them.
void ThroughTheFile() {
  Recording recording = OnFoot(320);
  recording.sky = LogOf(320.01, 1 / 60.0, [](double t) { return 3.33 + (4.67 - 3.33) * t / 320; }).Kept();
  recording.sky.weather = {{0, kNoName, kRain, 0.25f, 0.5f, false}};
  Document doc(GameFilm());
  const std::string before = FilmToText(doc.film());
  CHECK(before.find("world_skies") == std::string::npos);
  const int actor = AddRecordedWalk(&doc, 0, "cs_lucia", "Lucia", "", recording, MeasuredGaits()).item;
  CHECK(actor > 0 && doc.shot().skies.size() == 1 && doc.shot().skies[0].by == actor);
  const std::string text = FilmToText(doc.film());
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error) && FilmToText(read) == text);
  const int fps = read.fps;
  const SkyNow middle = SkyToShow(read.shots[0], read.world, 160.0 * fps);
  CHECK(Near(middle.hour, 4.0f, 0.005f) && middle.from == kNoName && middle.to == kRain && middle.blend == 0.25f && middle.rain == 0.5f);
  CHECK(Near(SkyAt(read.shots[0], 0).hour, 3.33f, 0.002f) && Near(SkyAt(read.shots[0], 320.0 * fps).hour, 4.67f, 0.002f));
  // Made again with another sky it has that alone; made again without one, none; and undone it is all as it was.
  Recording again = OnFoot(320);
  again.sky.hours = {{0, 12, false}, {320, 13, false}};
  CHECK(AddRecordedWalk(&doc, actor, "cs_lucia", "Lucia", "", again, MeasuredGaits()).item == actor);
  CHECK(doc.shot().skies.size() == 1 && SkyAt(doc.shot(), 0).hour == 12 && !SkyAt(doc.shot(), 0).weather());
  CHECK(AddRecordedWalk(&doc, actor, "cs_lucia", "Lucia", "", OnFoot(320), MeasuredGaits()).item == actor && doc.shot().skies.empty());
  CHECK(doc.Undo() && doc.Undo() && FilmToText(doc.film()) == text && doc.Undo() && FilmToText(doc.film()) == before);
  // At the wheel, with an actor and with none: that one is made anew too.
  Recording drive = OnFoot(320);
  std::swap(drive.car, drive.body);
  drive.sky = recording.sky;
  Document wheel(GameFilm());
  RecordedDriver lead;
  lead.kit = "cs_lucia";
  const Recorded made = AddRecordedDrive(&wheel, 0, "Game/Car", "Car", "", drive, MeasuredGaits(), &lead);
  CHECK(made.driver > 0 && wheel.shot().skies.size() == 1 && wheel.shot().skies[0].by == made.driver);
  Document empty(GameFilm());
  const int car = AddRecordedDrive(&empty, 0, "Game/Car", "Car", "", drive, MeasuredGaits()).item;
  drive.sky = again.sky;
  AddRecordedDrive(&empty, car, "Game/Car", "Car", "", drive, MeasuredGaits());
  CHECK(empty.shot().skies.size() == 1 && empty.shot().skies[0].by == 0 && SkyAt(empty.shot(), 0).hour == 12);
}

// What cannot be is not read: not a list that is broken, and not the sky of a take of an actor who is not there.
void BrokenInTheFile() {
  std::string error;
  const auto with = [&](const std::string& entry) {
    std::string made = FilmToText(GameFilm());
    const size_t at = made.find("\"items\"");
    CHECK(at != std::string::npos);
    made.insert(at, "\"world_skies\": [" + entry + "], ");
    Film out;
    CHECK(FilmFromText(made, &out, &error));
    size_t keys = 0;
    for (const WorldSky& sky : out.shots[0].skies) keys += sky.hours.size() * 10 + sky.weather.size();
    return keys;
  };
  CHECK(with(R"({"hours": [0, 23.5, 100, 25, 100, 8, 200, 9], "weather": [0, 4000000000, 7, 0.5, 0]})") == 41);
  CHECK(with(R"({"hours": [0, 23.5, 100, 25, 100, 8, 100, 9], "weather": [0, 4000000000, 7, 0.5, -1]})") == 1);
  CHECK(with(R"({"hours": [100, 23.5, 0, 25]})") == 0);
  CHECK(with(R"({"hours": [0, -1]})") == 0);
  CHECK(with(R"({"hours": [0, 23.5, 7]})") == 0);
  CHECK(with(R"({"hours": [0.5, 23.5]})") == 0);
  CHECK(with(R"({"hours": [0, "noon"]})") == 0);
  CHECK(with(R"({"hours": [0, 1e9], "weather": [0, 0, 7, 0.5, 0]})") == 0);
  CHECK(with(R"({"weather": [0, 5, 7, 1.5, 0]})") == 0);
  CHECK(with(R"({"weather": [0, 5, 7, 0.5]})") == 0);
  CHECK(with(R"({"by": 777, "hours": [0, 9]})") == 10);   // nobody's: the street of that recording may be there yet
  CHECK(with(R"({"by": 777, "take": true, "hours": [0, 9]})") == 0);
  CHECK(with(R"([0, 9])") == 0);
}

Walk TakeOf(int start, float seconds, const char* name) {
  Walk take;
  take.start = start;
  take.name = name;
  for (int i = 0; i <= 10; ++i) {
    BodyKey key;
    key.seconds = seconds * static_cast<float>(i) / 10.0f;
    key.place = {static_cast<float>(i), 0, static_cast<float>(start)};
    take.take.push_back(key);
  }
  return take;
}

// The sky of a take on an actor's track goes along with it, and away with it, and a take that is put beside it brings its own. Of one
// that went on after its walk was over only what the walk has moves with it. Fails if only the few keys of it go along: the hours in
// between then are those of neither.
void GoesWithItsTake() {
  Item ann = Actor(2);
  ann.walks = {TakeOf(600, 60, "Take 1")};
  Shot shot = WithSkies({OfATake(Sky(2, {{600, 10}, {4200, 11}}, {{600, kClear, kRain, 0, 0}, {4200, kClear, kRain, 1, 1}})),
                         Sky(0, {{9000, 23}})});
  shot.items[1] = ann;
  Shot moved = shot;
  std::vector<Walk> now = ann.walks;
  now[0].start = 900;
  CarrySkies(&moved.skies, 2, ann.walks, now, kFps);
  CHECK(moved.skies.size() == 2 && moved.skies[0].hours.size() == 2 && moved.skies[0].take);
  CHECK(moved.skies[0].hours.front().frame == 900 && moved.skies[0].hours.back().frame == 4500);
  CHECK(Near(SkyAt(moved, 900 + 1800).hour, 10.5f, 1e-3f) && Near(SkyAt(moved, 900 + 1800).blend, 0.5f, 1e-3f));
  Shot gone = shot;
  CarrySkies(&gone.skies, 2, ann.walks, {}, kFps);
  CHECK(gone.skies.size() == 1 && SkyAt(gone, 600).hour == 23);
  Shot other = shot;
  CarrySkies(&other.skies, 4, ann.walks, {}, kFps);
  CHECK(other.skies.size() == 2 && other.skies[0].hours.size() == 2);

  Shot placed = shot;
  const Walk take = TakeOf(1800, 20, "Take 2");
  PlaceSkies(&placed.skies, ann, take, Sky(7, {{0, 18}, {1200, 18.5f}}, {{0, kFog, kFog, 0, 0}}), kFps, MeasuredGaits());
  PlaceTake(&placed.items[1], take, {}, kFps, MeasuredGaits());
  const std::vector<Walk>& walks = placed.items[1].walks;
  CHECK(walks.size() == 2 && placed.skies.size() == 3);
  for (const Walk& walk : walks) {
    const SkyNow sky = SkyAt(placed, walk.start + 600);
    if (walk.name == "Take 2") CHECK(Near(sky.hour, 18.25f, 0.01f) && sky.to == kFog);
    else CHECK(Near(sky.hour, 10 + 600 / 3600.0f, 0.01f) && sky.to == kRain);
  }
  for (const WorldSky& sky : placed.skies) CHECK((sky.by == 2 && sky.take) || (sky.by == 0 && !sky.take));

  Shot longer = WithSkies({OfATake(Sky(2, {{0, 10}, {6000, 12}}, {{0, kRain, kRain, 0, 0}}))});
  const std::vector<Walk> before = {TakeOf(0, 10, "Take 1")};
  std::vector<Walk> after = before;
  after[0].start = 300;
  CarrySkies(&longer.skies, 2, before, after, kFps);
  CHECK(Near(SkyAt(longer, 300).hour, 10, 0.005f) && Near(SkyAt(longer, 800).hour, 10 + 500 / 3000.0f, 0.005f));
  for (const int frame : {1000, 2000, 5000, 6000}) CHECK(Near(SkyAt(longer, frame).hour, 10 + static_cast<float>(frame) / 3000, 0.005f));
  CHECK(SkyAt(longer, 0).to == kRain && SkyAt(longer, 5000).to == kRain);
  // Moved again and again it is what it was.
  std::vector<Walk> there = ann.walks;
  Shot dragged = shot;
  for (int i = 1; i <= 300; ++i) {
    std::vector<Walk> next = there;
    next[0].start = 600 + i % 37 * 11;
    CarrySkies(&dragged.skies, 2, there, next, kFps);
    there = next;
  }
  const int start = there[0].start;
  CHECK(dragged.skies[0].hours.size() == 2);
  CHECK(Near(SkyAt(dragged, start).hour, 10, 1e-4f) && Near(SkyAt(dragged, start + 3600).hour, 11, 1e-4f));
}

// A recording's lead is moved in time, walks no more, or goes: the street and all who are left in it stay in the light they were
// recorded in, at every frame, in the film and in its file. Undone it is the lead's again. A recording made over it counts alone.
// Fails if the sky goes with the lead, as the explosions and the doors of a take do.
void TheLeadGoes() {
  Recording first = OnFoot(320);
  first.sky = LogOf(320.01, 1 / 60.0, [](double t) { return 3.33 + (4.67 - 3.33) * t / 320; }).Kept();
  first.sky.weather = {{0, kClear, kRain, 0.25f, 0.5f, false}, {320, kClear, kRain, 0.75f, 0.5f, false}};
  Document doc(GameFilm());
  const std::string before = FilmToText(doc.film());
  const int lead = AddRecordedWalk(&doc, 0, "cs_lucia", "Lucia", "", first, MeasuredGaits()).item;
  const Shot was = doc.shot();
  CHECK(was.skies.size() == 1 && was.skies[0].by == lead && !was.skies[0].take);
  if (was.skies.empty()) return;
  const auto same = [&](const Shot& shot) {
    bool all = true;
    for (int frame = 0; frame <= 19000; frame += 100) {
      const SkyNow is = SkyAt(shot, frame), then = SkyAt(was, frame);
      all = all && is.hour == then.hour && is.from == then.from && is.to == then.to && is.blend == then.blend;
    }
    return all && SkyAt(shot, 0).any();
  };
  // Moved by a second and a half, by the menu and by the walk's bar; and without the walk.
  const std::vector<Walk> stood = ItemIn(doc, lead).walks;
  std::vector<Walk> walks = stood;
  ShiftSkies(&doc, lead, 90, "Move performances in time", "");
  walks[0].start = 90;
  CarrySkies(&doc, lead, stood, walks, "Move walk", "");
  CarrySkies(&doc, lead, stood, {}, "Remove walk", "");
  CHECK(same(doc.shot()) && doc.shot().skies.size() == 1);
  // A take put on its track is in the light of the recording as long as that lasts, and takes none of it away.
  std::vector<WorldSky> skies = was.skies;
  PlaceSkies(&skies, ItemIn(doc, lead), TakeOf(1800, 20, "Take 2"), Sky(0, {{0, 18}, {1200, 18.5f}}), kFps, MeasuredGaits());
  Shot with_a_take = was;
  with_a_take.skies = skies;
  CHECK(skies.size() == 2 && skies[1].take && skies[1].by == lead && same(with_a_take));

  CHECK(doc.RemoveItem(lead, "Remove actor") && same(doc.shot()) && HasRecordedHour(doc.shot()) && HasRecordedWeather(doc.shot()));
  CHECK(SkyBy(doc.shot(), doc.shot().skies[0]) == 0);
  Film read;
  std::string error;
  const std::string text = FilmToText(doc.film());
  CHECK(FilmFromText(text, &read, &error) && same(read.shots[0]) && read.shots[0].skies[0].by == 0 && FilmToText(read) == text);
  Shot cut = doc.shot();
  TrimSkies(&cut, 600, 1200);
  CHECK(cut.skies.size() == 1 && SkyAt(cut, 0).hour == SkyAt(was, 600).hour);
  // Another recording over it, a shorter one at noon: the noon counts, and nothing is left of the night. Undone it is there again.
  Recording second = OnFoot(10);
  second.sky.hours = {{0, 12, false}, {10, 12.05, false}};
  const int other = AddRecordedWalk(&doc, 0, "cs_jason", "Jason", "", second, MeasuredGaits()).item;
  CHECK(other != lead && doc.shot().skies.size() == 1 && doc.shot().skies[0].by == other);
  CHECK(Near(SkyAt(doc.shot(), 300).hour, 12.025f, 1e-3f) && SkyAt(doc.shot(), 9000).hour > 12 && !SkyAt(doc.shot(), 0).weather());
  CHECK(doc.Undo() && same(doc.shot()) && SkyBy(doc.shot(), doc.shot().skies[0]) == 0);
  CHECK(doc.Undo() && same(doc.shot()) && SkyBy(doc.shot(), doc.shot().skies[0]) == lead);
  CHECK(doc.Undo() && FilmToText(doc.film()) == before);   // the recording taken back as a whole takes its sky along
  // Nobody's that begins after the new one is over stays, and so does that of another who is there yet.
  Document late(GameFilm());
  const int ann = late.AddItem(ItemKind::Actor, "Ann");
  late.EditShot("Sky")->skies = {Sky(0, {{9000, 23}, {9600, 23.5f}}), Sky(77, {{100, 1}, {200, 2}}), Sky(ann, {{100, 5}, {700, 6}})};
  AddRecordedWalk(&late, 0, "cs_jason", "Jason", "", second, MeasuredGaits());
  CHECK(late.shot().skies.size() == 3 && late.shot().skies[0].by == 0 && late.shot().skies[1].by == ann);
  CHECK(SkyAt(late.shot(), 9300).hour > 23);
}

// A take's sky is in the file as that, and goes with its actor there too.
void ATakeInTheFile() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  doc.EditShot("Sky")->skies = {OfATake(Sky(ann, {{600, 9}, {1200, 10}}))};
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error));
  CHECK(read.shots[0].skies.size() == 1 && read.shots[0].skies[0].take && read.shots[0].skies[0].by == ann);
  CHECK(doc.RemoveItem(ann, "Remove actor") && !HasRecordedHour(doc.shot()) && !SkyAt(doc.shot(), 700).any());
  CHECK(FilmToText(doc.film()).find("world_skies") == std::string::npos);
}

// Moved over the film's start it begins there at the hour it had by then.
void Shifted() {
  Shot shot = WithSkies({OfATake(Sky(2, {{600, 10}, {4200, 11}})), Sky(3, {{600, 5}, {4200, 6}})});
  ShiftSkies(&shot.skies, 2, 300);
  CHECK(Near(SkyAt(shot, 700).hour, 5 + 100 / 3600.0f, 1e-3f));
  ShiftSkies(&shot.skies, 2, -2700);
  CHECK(shot.skies[0].hours.front().frame == 0 && Near(SkyAt(shot, 0).hour, 10.5f, 1e-3f) && Near(SkyAt(shot, 1800).hour, 11, 1e-3f));
  CHECK(shot.skies[1].hours.front().frame == 600);
  ShiftSkies(&shot.skies, 3, 300);
  CHECK(shot.skies[1].hours.front().frame == 600 && shot.skies[1].hours.back().frame == 4200);   // of a recording
}

// A film that is cut has at every frame that is left the sky it had.
void Trimmed() {
  Shot whole = WithSkies({Sky(1, {{0, 14}, {300, 14.2f}, {300, 8}, {500, 8.5f}},
                              {{0, kClear, kRain, 0, 0}, {250, kClear, kRain, 1, 1}, {251, kRain, kFog, 0, 1}, {500, kRain, kFog, 0.5f, 0}}),
                          Sky(2, {{700, 20}, {900, 21}}), Sky(3, {{100, 2}, {800, 3}}, {{100, kFog, kFog, 0, 0}})});
  whole.length = 1000;
  for (const auto& [first, last] : {std::pair{0, 999}, {150, 649}, {300, 301}, {299, 300}, {520, 950}, {710, 890}, {950, 999}, {0, 50}, {299, 299}}) {
    Shot cut = whole;
    TrimSkies(&cut, first, last + 1);
    for (int frame = first; frame <= last; ++frame) {
      const SkyNow was = SkyAt(whole, frame), is = SkyAt(cut, frame - first);
      const bool same = Near(was.hour, is.hour, 1e-3f) && was.from == is.from && was.to == is.to && Near(was.blend, is.blend, 1e-3f);
      if (!same) CHECK(same);
    }
    CHECK(!cut.skies.empty());
    for (const WorldSky& sky : cut.skies) CHECK(sky.hours.front().frame >= 0 && sky.hours.back().frame <= last - first);
  }
  Shot shot = whole;
  CHECK(TrimShot(&shot, 150, 649, kFps, MeasuredGaits()) && Near(SkyAt(shot, 0).hour, 14.1f, 1e-3f));
}

// A scrub over three minutes of a film that stands does not have the world run for its light, where keys of the time of day would.
// Another time of the day, or another weather, does once, when the playhead is let go. Fails with the rule of the keys.
void ScrubbedOver() {
  const Shot shot = WithSkies({SkyOfTake(LogOf(900, 1 / 30.0, [](double t) { return 11.5 + kRate * t / 3600; }).Kept(), kFps, 1)});
  SkySettle light;
  HourSettle keys;
  light.HourWas(SkyAt(shot, 0).hour);
  light.WeatherWas(SkyAt(shot, 0));
  keys.Step(SkyAt(shot, 0).hour, true, false, HourSettle::kFar);
  int asked = 0, keys_asked = 0;
  for (int second = 0; second <= 180; second += 3) {   // let go every so often
    const SkyNow sky = SkyAt(shot, second * kFps);
    asked += light.Step(sky, false, false) ? 1 : 0;
    keys_asked += keys.Step(sky.hour, false, false, HourSettle::kFar) ? 1 : 0;
  }
  CHECK(asked == 0 && keys_asked >= 3);
  // Opened at noon while the game had night: once. Dragged there it waits for the end of it.
  light.HourWas(1);
  const SkyNow noon = Seen(12);
  CHECK(!light.Step(noon, false, true) && light.Step(noon, false, false) && !light.Step(noon, false, false));
  const SkyNow rain = Seen(12, kClear, kRain, 0.9f);
  CHECK(!light.Step(Seen(12, kClear, kRain, 0.3f), false, false) && light.Step(rain, false, false) && !light.Step(rain, false, false));
  // A world that runs has its light along with it.
  CHECK(!light.Step(Seen(20), true, false) && !light.Step(Seen(20.5), false, false));
  // An hour of the person's own, and the recorded one again after it: from the light that was.
  SkyNow own = rain;
  own.hour = -1;
  light.Step(own, true, false);
  light.HourWas(20);
  CHECK(light.Step(rain, false, false));
  // From one picture of a video to the next only another time of day is far.
  CHECK(!SkySettle::Far(SkyAt(shot, 100), SkyAt(shot, 101)) && SkySettle::Far(Seen(14), Seen(8)) && !SkySettle::Far(Seen(23.9), Seen(0.2)));
}

// The game's clock runs beside the film's, a little faster or slower: it is set now and then, never off by more than some seconds,
// and no picture waits for that. Fails if it is set in every tick, or never.
void TheClockIsSet() {
  const Shot shot = WithSkies({SkyOfTake(LogOf(600, 1 / 60.0, [](double t) { return 23.2 + kRate * t / 3600; }).Kept(), kFps, 1)});
  for (const double pace : {1.0, 0.8, 1.15}) {
    double clock = 5;
    int set = 0, waits = 0;
    float off = 0;
    for (int frame = 0; frame < 599 * kFps; ++frame) {
      const float hour = SkyAt(shot, frame).hour, now = Clock(clock);
      const ClockByTake::Step step = ClockByTake::To(hour, now);
      if (step.set) clock = ClockSecond(hour) / 3600.0;
      if (frame > 0) {
        set += step.set ? 1 : 0;
        waits += step.sky_comes ? 1 : 0;
        off = std::max(off, HoursApart(hour, Clock(clock)));
      } else {
        CHECK(step.set && step.sky_comes);
      }
      clock += pace * kRate / 3600 / kFps;
    }
    CHECK(waits == 0 && off < 6.0f / 3600 && set <= (pace == 1.0 ? 2 : 600));
  }
  CHECK(!ClockByTake::To(0, 23.9995f).set && ClockByTake::To(0, 23.9f).set);
}

// Told no more the game lets a weather go over into the next within a minute: told again and again it stays as it was recorded.
void TheWeatherIsTold() {
  WeatherByTake tells;
  const SkyNow sky = Seen(9, kClear, kRain, 0.2f);
  double since = 0;
  float blend = 0, off = 0;
  int told = 0;
  for (int tick = 0; tick < 60 * kFps; ++tick) {
    if (tells.Tell(sky, tick / 60.0)) {
      since = 0;
      blend = sky.blend;
      ++told;
    }
    since += 1 / 60.0;
    blend = std::max(blend, static_cast<float>(since / 60));
    off = std::max(off, std::fabs(blend - sky.blend));
  }
  CHECK(off < 0.01f && told > 60 && told < 200);
  CHECK(tells.Tell(Seen(9, kClear, kRain, 0.21f), 60.0) && !tells.Tell(Seen(9, kClear, kRain, 0.211f), 60.1));
  CHECK(tells.Tell(Seen(9, kRain, kFog, 0.211f), 60.2));
  tells.Forget();
  CHECK(tells.Tell(Seen(9, kRain, kFog, 0.211f), 60.2) && !tells.Tell(Seen(9, 0, 0), 99));
}

// The person's own hour undone brings that of the recording back. A film without one goes back to the hour the game had.
void TheHourUndone() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  doc.EditShot("Sky")->skies = {Sky(ann, {{0, 3}, {600, 4}})};
  doc.SetHour(18.25f, 3.5f, "world-hour");
  doc.EndGesture();
  CHECK(doc.film().world.hour == 18.25f && SkyToShow(doc.shot(), doc.film().world, 300).hour < 0);
  CHECK(doc.Undo() && doc.film().world.hour < 0 && Near(SkyToShow(doc.shot(), doc.film().world, 300).hour, 3.5f, 1e-4f));
  Document old(GameFilm());
  old.SetHour(18.25f, 9.5f, "world-hour");
  old.EndGesture();
  CHECK(old.Undo() && old.film().world.hour == 9.5f);
}

// Reset on the World page gives the recording's hour back in a step of its own: undone the person's is there again. Fails if it is
// noted in the film as the page's switches are, in every step there is.
void TheHourReset() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  doc.EditShot("Sky")->skies = {Sky(ann, {{0, 3}, {600, 4}})};
  CHECK(!doc.ClearHour("Reset time of day"));   // it has none
  doc.SetHour(20, 3.5f, "world-hour");
  doc.EndGesture();
  // The section's reset: its keys and the hour in one step, and then the switches.
  LookKey key;
  key.value = 12;
  doc.EditShot("Key time of day")->hour_keys = {key};
  CHECK(doc.ClearLook({LookChannel::Hour}, false, "Reset Sky", "look-reset") && doc.ClearHour("Reset time of day", "look-reset"));
  FilmWorld world = doc.film().world;
  world.clock_runs = 1;
  doc.SetWorld(world);
  doc.EndGesture();
  CHECK(doc.film().world.hour < 0 && Near(SkyToShow(doc.shot(), doc.film().world, 300).hour, 3.5f, 1e-4f));
  CHECK(doc.Undo() && doc.film().world.hour == 20 && doc.shot().hour_keys.size() == 1);
  CHECK(doc.Undo() && doc.film().world.hour == 20 && doc.shot().hour_keys.empty() && SkyToShow(doc.shot(), doc.film().world, 300).hour < 0);
  CHECK(doc.Undo() && doc.film().world.hour < 0 && Near(SkyToShow(doc.shot(), doc.film().world, 300).hour, 3.5f, 1e-4f));
  // A film without a recording has no other hour to go back to: it stays in its own.
  Document old(GameFilm());
  old.SetHour(18.25f, 9.5f, "world-hour");
  CHECK(!old.ClearHour("Reset time of day") && old.film().world.hour == 18.25f);
}

// A weather that a script of the game keeps comes back as kept, unless somebody changed what the director had put there meanwhile.
void KeptWeather() {
  CHECK(KeptAgain(kRain, kFog, kFog) == kRain && KeptAgain(kRain, kFog, 0) == 0);
  CHECK(KeptAgain(kRain, kFog, kClear) == 0 && KeptAgain(0, kFog, kFog) == 0);
  SkyNow wet = Seen(9, kRain, kRain, 0, 0.75f);
  CHECK(WetnessToShow(0, wet, false) == 0 && WetnessToShow(0, wet, true) == 0.75f);
  CHECK(WetnessToShow(0.2f, wet, true) == 0.2f && WetnessToShow(0, {}, true) == 0);
  // Wet streets chosen for the film before: one that was recorded has its own weather's, one that says nothing leaves them.
  CHECK(WetnessForAFilm(1, -1, true) == 0 && WetnessForAFilm(1, 0.5f, true) == 0.5f && WetnessForAFilm(1, -1, false) == 1);
  CHECK(WetnessForAFilm(1, 0, false) == 0);
}

void InTheLog() {
  CHECK(SkyText(Seen(18.1, kClear, kNoName, 0.25f, 0)) == "18:06, am_clear to 0x9A3F11C7 (0.25), rain 0.00");
  CHECK(SkyText(Seen(3, kRain, kRain, 0, 1)) == "03:00, am_rain (0.00), rain 1.00" && SkyText({}) == "no hour, weather not known");
}

}  // namespace

int main() {
  TheClockGoesOn();
  ThroughTheNight();
  ItJumps();
  TheWeatherGoesOver();
  NotSeen();
  ThePersonWins();
  SeveralTakes();
  ThroughTheFile();
  BrokenInTheFile();
  GoesWithItsTake();
  TheLeadGoes();
  ATakeInTheFile();
  Shifted();
  Trimmed();
  ScrubbedOver();
  TheClockIsSet();
  TheWeatherIsTold();
  TheHourUndone();
  TheHourReset();
  KeptWeather();
  InTheLog();
  return test::Finish("recorded_sky_tests");
}
