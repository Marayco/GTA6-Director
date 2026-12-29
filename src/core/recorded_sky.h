#pragma once

// The hour and the weather a film was recorded in. The game's day goes on by some sixteen seconds a second, and its weather goes
// from one kind to the next, so a scene of the morning stood in whatever light the game had when the film was shown. A recording
// keeps the hour it began at, how fast the clock went, where it jumped, and which two kinds of weather the sky was between and how
// far; not each frame of it. The film shows that wherever the person set nothing of their own: an hour or a weather of the World
// page or keys of the time of day count before it. Nothing here touches the game.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/film.h"
#include "core/walk_plan.h"

namespace gta6d {

// The sky at one moment: as the game has it at one look, or as a film shows it.
struct SkyNow {
  float hour = -1;             // of the clock, 0 to 24; below 0: not known, or not the film's to say
  uint32_t from = 0, to = 0;   // the weathers' hashes; 0: not known
  float blend = 0;             // how far it is from the one to the other, 0..1
  float rain = -1;             // how much it rains, 0..1; below 0: not known
  bool weather() const { return from != 0 && to != 0; }
  bool any() const { return hour >= 0 || weather(); }
};

// Of a recording, seconds from its start. Between two it goes straight; `at_once`: it was as the one before until this moment.
struct RecordedSky {
  struct Hour {
    double seconds = 0;
    double hour = 0;           // counted on past midnight until the clock jumps
    bool at_once = false;
  };
  struct Weather {
    double seconds = 0;
    uint32_t from = 0, to = 0;
    float blend = 0, rain = -1;
    bool at_once = false;
  };
  std::vector<Hour> hours;
  std::vector<Weather> weather;
  bool empty() const { return hours.empty() && weather.empty(); }
};

// What a recorder sees of it.
class SkyLog {
 public:
  static constexpr double kEvery = 1.0;        // seconds: the clock goes straight between
  static constexpr size_t kMost = 36000;
  static constexpr double kGoesBack = 10.0 / 3600;   // hours: less than this back is none (a film's clock was set, ClockByTake)
  static constexpr double kJumps = 2.0 / 60;         // more than this at once, beyond
  static constexpr double kRunsAtMost = 1.0 / 60;    // ... what a clock that runs makes in a second, is a jump
  // Each tick, `seconds` since the recording began. What could not be read is passed over.
  void Look(double seconds, const SkyNow& now);
  RecordedSky Kept() const;
  bool seen() const { return !hours_.empty() || !weather_.empty(); }
  int jumps() const { return jumps_; }
  // The real milliseconds a minute of the game's day took, but for the jumps; 0 while the clock has not gone on.
  double MinuteMs() const { return ran_hours_ > 0 ? ran_seconds_ * 1000 / (ran_hours_ * 60) : 0; }
  // As it was at the first look and at the last.
  const SkyNow& first() const { return first_; }
  const SkyNow& last() const { return last_; }
  void Clear() { *this = SkyLog(); }

 private:
  void LookAtTheClock(double seconds, float hour);
  void LookAtTheWeather(double seconds, const SkyNow& now);
  std::vector<RecordedSky::Hour> hours_;
  std::vector<RecordedSky::Weather> weather_;
  RecordedSky::Hour last_hour_;
  RecordedSky::Weather last_weather_;
  SkyNow first_, last_;
  int jumps_ = 0;
  double ran_seconds_ = 0, ran_hours_ = 0;
};

// The same on a clock that begins `seconds` later.
void StartLater(RecordedSky* sky, double seconds);

// The sky of a recording in the film, frame 0 at the recording's start, in as few keys as say it. `by`: the actor whose take it
// is. Without a key of the hour or of the weather when nothing was seen of it.
WorldSky SkyOfTake(const RecordedSky& sky, int fps, int by);

// Whose it is: 0 for nobody's, or for that of an actor who is not in the shot any more.
int SkyBy(const Shot& shot, const WorldSky& sky);
// Whether the shot has it. The light of a recording was over the street too and all who are left in it: it stays when who played the
// person is taken out. That of a take on an actor's track goes with the actor. Hidden, the actor is there yet.
bool HasSky(const Shot& shot, const WorldSky& sky);
// Whether the two have a frame of the scene in common: a recording that is made anew counts before one that has nobody any more.
bool SkiesMeet(const WorldSky& a, const WorldSky& b);
// Whether it has one with an hour, or with a weather.
bool HasRecordedHour(const Shot& shot);
bool HasRecordedWeather(const Shot& shot);

// As it was recorded, at a frame. Of several takes the one that is under way there: of two at once the one that began first has it
// until it is over, and of two that began together the one that was in the film first, so that a take put beside another never
// changes the light in the midst of it. Where none is, it is as the last one left it, and before the first as that began.
SkyNow SkyAt(const Shot& shot, double frame);
// Of that, what the film shows: not the hour where the film has one of its own or keys of it, nor the weather where a kind of it
// was chosen for the film. The game's own weather chosen again is as it was recorded.
SkyNow SkyToShow(const Shot& shot, const FilmWorld& world, double frame);

// The sky of a take on an actor's track (WorldSky::take) goes along with it, as the world's doors do (core/world_doors.h). That of a
// whole recording does not: moved in time or on foot no more, its lead moves no light under everybody who stays where they are.
void CarrySkies(std::vector<WorldSky>* skies, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps);
void PlaceSkies(std::vector<WorldSky>* skies, const Item& before, const Walk& take, const WorldSky& taken, int fps, const GaitTable& gaits,
                const WalkRestart* restart = nullptr);
void ShiftSkies(std::vector<WorldSky>* skies, int by, int frames);
void CarrySkies(Document* doc, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, const char* label, const char* gesture);
void ShiftSkies(Document* doc, int by, int frames, const char* label, const char* gesture);
void TrimSkies(Shot* shot, int first, int end);

// When the game's clock is set to the hour of a film's recording. It is not stopped for it: it goes as fast as it did then, and is
// set where it is somewhere else, after a jump of the playhead or once it has drifted.
struct ClockByTake {
  static constexpr int kApart = 4;       // seconds of the game's day: the sun has moved by a sixtieth of a degree
  static constexpr int kFar = 60;        // ... from here on a picture waits for the sky (ClockOnKeys::Step::sky_comes)
  struct Step {
    bool set = false;
    bool sky_comes = false;
  };
  static Step To(float hour, float clock);
};

// When the game is told the weather of a film's recording. Left alone it lets the one go over into the other within a minute.
class WeatherByTake {
 public:
  static constexpr float kApart = 0.005f;
  static constexpr double kAgain = 0.5;   // seconds
  void Forget() { told_ = false; }
  bool Tell(const SkyNow& sky, double seconds);

 private:
  bool told_ = false;
  SkyNow last_;
  double at_ = 0;
};

// How much of the sky is another: 0 the same weather, 1 nothing of it. The end of one change is the beginning of the next.
float WeatherApart(const SkyNow& a, const SkyNow& b);

// When a world that stands has to run a moment for the light of the film's recorded sky (HourSettle does it for keys of the time
// of day, which are the person's own and may race through a day). The hours of a recording go on as the light does: only one that is
// far from where the picture's exposure last was needs it, or another weather, and never the minutes a scrub goes through.
class SkySettle {
 public:
  static constexpr float kFarHours = 1.5f;
  static constexpr float kFarWeather = 0.5f;
  static bool Far(const SkyNow& a, const SkyNow& b);
  // The light is that of the hour, or of the weather, the game had until the film has its own.
  void HourWas(float hour) { light_.hour = hour; }
  void WeatherWas(const SkyNow& sky) {
    const float hour = light_.hour;
    light_ = sky;
    light_.hour = hour;
  }
  // Each tick, as HourSettle::Step. True when the world is to run a moment for it.
  bool Step(const SkyNow& sky, bool runs, bool waits);

 private:
  SkyNow light_;
};

// How wet the streets are told to be, 0..1: `page` as the World page has it, or, `as_recorded` and with nothing chosen there, as much
// as it rained.
inline float WetnessToShow(float page, const SkyNow& taken, bool as_recorded) {
  return as_recorded && page <= 0 && taken.weather() && taken.rain > 0 ? taken.rain : page;
}

// How wet the World page has the streets when a film is opened: `now` stays where the film says nothing (`own` below 0), but not
// what was chosen for another film over a weather that was recorded.
inline float WetnessForAFilm(float now, float own, bool recorded) { return own >= 0 ? own : recorded ? 0.0f : now; }

// What a weather that was kept (forced) before the director's own gets back: the game is to be kept on it again only while nobody
// but the director changed it since. 0: let it go.
inline uint32_t KeptAgain(uint32_t kept_before, uint32_t directors, uint32_t kept_now) {
  return kept_now == directors ? kept_before : 0;
}

// "am_rain", or "0x1234ABCD" for one the director has no name for. For the log.
std::string WeatherName(uint32_t hash);
// "18:05, am_clear to am_clouds (0.35), rain 0.00".
std::string SkyText(const SkyNow& sky);

}  // namespace gta6d
