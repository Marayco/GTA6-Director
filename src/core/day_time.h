#pragma once

// The time of day over a film (LookChannel::Hour): keys of the clock's hour on the timeline. Time only goes forward from key
// to key, as the sun does: a key with an earlier hour than the one before is on the next day, so 22:00 to 5:00 is a night
// and not a day run backward, and 0:00 to 24:00 a whole day. The keys keep the hour of the clock (0 to 24); what lies
// between them is worked out on hours counted on past midnight (HoursUnwound).

#include <string>
#include <vector>

#include "core/look_track.h"

namespace gta6d {

// An hour of the clock, 0 up to but not 24: 25.5 is half past one.
float ClockHour(double hour);
// "18:05".
std::string HourText(double hour);
// The second of the day the game's clock is set to for an hour, 0 to 86399: it counts whole ones.
int ClockSecond(double hour);
// How far two hours of the clock are apart, the short way round: 23:30 and 0:15 are three quarters of an hour.
float HoursApart(float a, float b);
// A video plays the film more than once, for its sound and then picture by picture, and a clock that runs goes on with each of
// them: at 15 of its seconds a second two minutes of film are half an hour, and the pictures had a later light than the sound
// and the editor. The hour the clock goes back to for one more time from the beginning, and once the last is over: `began`, the
// one the first of them began at (below 0 for none), where it is another `now`. Below 0 where nothing is to be set.
float HourBackForAPass(float began, float now, bool clock_runs);

// The keys with hours that never go back: each as many days on as it takes to be no earlier than the one before.
std::vector<LookKey> HoursUnwound(const std::vector<LookKey>& keys);
// Those back on the clock. A midnight that ends a stretch stays 24.
void WindHours(std::vector<LookKey>* keys);

// The clock's hour at `frame`. False when there are no keys.
bool SampleHour(const std::vector<LookKey>& keys, double frame, float* hour);
// A key put where the time is at `frame`, between two others (InsertLookKey).
bool InsertHourKey(std::vector<LookKey>* keys, int frame);

// The light of a day by name, at about the hours the game's sun has them.
struct DayMoment {
  const char* name;
  float hour;
  const char* tip;
};
inline constexpr DayMoment kDayMoments[] = {
    {"Sunrise", 7.0f, "07:00, the sun on the horizon in the east"},
    {"Golden hour", 17.25f, "17:15, low warm sunlight and long shadows"},
    {"Sunset", 18.25f, "18:15, the sun on the horizon in the west"},
    {"Blue hour", 18.9f, "18:54, the sun is down, the sky still has light"},
    {"Night", 23.0f, "23:00, dark, the city's lights on"},
};
inline constexpr int kDayMomentCount = static_cast<int>(sizeof(kDayMoments) / sizeof(kDayMoments[0]));

// The game's clock at the hour of the film's keys: when it is to be set, and when a picture has to wait for the sky to be
// that of a new hour. Once a tick while there are keys.
class ClockOnKeys {
 public:
  struct Step {
    bool set = false;         // the clock says another second than the keys
    bool sky_comes = false;   // and it is one it was not set to before
  };
  void Forget() { set_to_ = -1; }
  Step To(float hour, float clock) {
    const int second = ClockSecond(hour);
    Step step;
    step.set = second != ClockSecond(clock);
    step.sky_comes = step.set && second != set_to_;
    set_to_ = second;
    return step;
  }

 private:
  int set_to_ = -1;
};

// When the world has to run a moment for the picture's exposure, which follows the hour only in the world's own time: not
// for a picture's worth of a time-lapse, but once the hour is somewhere else than where the exposure last was.
class HourSettle {
 public:
  static constexpr float kFar = 0.25f;         // hours: less than this a standing picture is left as it is
  static constexpr float kFarInAVideo = 0.5f;  // from one picture of a video to the next: more is a cut in the time of day
  void Forget() { known_ = false; }
  // Each time the hour is set. `runs`: the world's time runs, and the exposure with it. `waits`: not now (the playhead is
  // being dragged). True when the world is to run a moment for this hour; it counts as settled then.
  bool Step(float hour, bool runs, bool waits, float apart) {
    if (runs) {
      known_ = true;
      settled_ = hour;
      return false;
    }
    if (waits || (known_ && HoursApart(hour, settled_) <= apart)) return false;
    known_ = true;
    settled_ = hour;
    return true;
  }

 private:
  bool known_ = false;
  float settled_ = 0;
};

}  // namespace gta6d
