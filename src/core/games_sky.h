#pragma once

// What the game had of its own, its hour and its weather, before the director set any of it, and what the clock and the sky go back
// to. There is one record of each, made before the first change and kept until the game has it back: an hour the person tries and
// takes back, a clock that is stopped and runs again, a weather that is chosen and let go, or the queue's next scene change nothing
// in it, for what the clock and the sky have then is the director's. Nothing here touches the game.

#include <cstdint>

#include "core/recorded_sky.h"

namespace gta6d {

// The hour. While the film's keys of the time of day, or its recording, have the clock, it keeps the hour the clock has without them.
class HourBefore {
 public:
  // Each tick, before the clock is set. `by_film`: keys or a recording have the clock; `own`: the film's own hour, below 0 for none;
  // `asked`: the hour the clock was asked to have, below 0 for none; `clock`: what it has. What it is to be set to now, below 0 for
  // nothing: while the film has the clock that is not said here.
  float Step(bool by_film, float own, float asked, float clock);
  // Whether the film has the clock, and the hour it has without that; below 0 while the film has it not.
  bool held() const { return plain_ >= 0; }
  float plain() const { return plain_; }
  // The hour goes back, for the director's camera goes: to what the clock is to be set, below 0 where it stays as the person has it.
  // All is forgotten: the game goes on from there.
  float Off();
  // The person's film is there again, or the queue's next: the clock is about to have `hour`, whatever it has now.
  void ComesBack(float hour) { comes_ = hour; }

 private:
  float plain_ = -1;   // without the film's keys and its recording
  bool persons_ = false;   // ... and that is one of the person's own
  float games_ = -1;   // the game's own; below 0 while the director has not set the clock
  float comes_ = -1;
};

// The weather.
class WeatherBefore {
 public:
  // Before the director tells the first one. `next`: the weather the game's cycle goes to or is in, `kept` the one a script of the
  // game has it kept on, 0 for none. It is not known yet when the sky could not be read.
  void Take(const SkyNow& sky, uint32_t next, uint32_t kept);
  // Before the World page keeps the first of its own: a script may have begun to keep one since.
  void KeptOn(uint32_t kept) { kept_ = kept; }
  void Forget() { *this = WeatherBefore(); }
  bool known() const { return sky_.weather(); }
  const SkyNow& sky() const { return sky_; }
  uint32_t next() const { return next_; }
  uint32_t kept() const { return kept_; }
  // What the sky goes back to: the one the game is kept on now, by whoever, was never touched and counts again.
  SkyNow Back(uint32_t kept_now) const;

 private:
  SkyNow sky_;
  uint32_t next_ = 0, kept_ = 0;
};

// What goes back to the game as the director's camera goes: all of it, and also for a recording of the person's own, which is made in
// the game's hour and weather and not in those the film was recorded in another time. A take for one of the film's actors is played in
// the light of the film. Keys of the time of day are the person's: for a recording the clock stands where they have it.
struct SkyGoesBack {
  bool hour = true, weather = true;
};
inline SkyGoesBack SkyAsTheCameraGoes(bool for_a_recording, bool for_an_actor, bool by_keys) {
  if (!for_a_recording) return {true, true};
  return {!for_an_actor && !by_keys, !for_an_actor};
}

}  // namespace gta6d
