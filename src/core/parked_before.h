#pragma once

// How a parked car was before anything happened to it.
//
// One is followed only once it is hit, moved, blown up or aimed at (core/police_car.h), and what a recorder reads of it from then on
// is how it is then: of how it was before that says nothing. Its recording begins with what was seen of it while it was watched, and
// where nobody asked, with what is so of a car that stands there with nobody in it: whole and shut, its engine off.
// Nothing here knows the game.

#include <algorithm>
#include <optional>
#include <vector>

#include "core/door_track.h"
#include "core/vehicle_damage.h"

namespace gta6d {

struct ParkedBefore {
  double first_seen = 0;   // on the recorder's clock
  double seen = 0;         // the last look it was in its place at
  double until = 0;        // the last moment it was so (StoodThere)
  bool engine = false;
  bool siren = false;
  bool radio = false;
  DoorsOpen doors;
  RecordedDamage damage;   // with its tyres then; no tyres: the game did not say how damaged it was
  std::optional<DamageLook> unnoted;   // it was damaged like this, and there was no room for a note of it (DamageLog::Stood)
  std::optional<uint16_t> windows;   // those that were up and whole (WindowLog); none: not asked
  bool damaged() const { return damage.condition != 0 || unnoted; }
};

// How it was when it was first seen. `note`: as NoteOf asks for it.
template <class Note>
void NoteBefore(const DamageLook& look, const TyresBurst& tyres, Note&& note, ParkedBefore* before) {
  const DamageNote noted = NoteOf(before->first_seen, look, tyres, note);
  before->damage = {{{before->first_seen, tyres}}, noted.condition, noted.found, {}};
  before->unnoted.reset();
  if (noted.condition == 0 && (Worse(look, {}) || tyres.flat != 0)) before->unnoted = look;
}

// Whether one that is followed with the traffic, nobody at its wheel, is a parked car something pushed off its place, so that what was seen of
// it before counts: it went off at `gone` from where it had stood (core/street_watch.h WentOff; below 0: it did not). One whose engine ran as
// it stood waited at a light, and drives on: the game may put somebody at its wheel again.
inline bool WasPushedOff(const ParkedBefore& before, double gone) { return !before.engine && gone >= 0 && before.first_seen < gone; }

inline constexpr double kParkedStep = 0.5;         // seconds: no gap that ends a track (core/recorded_scene.h kOtherMostGap)
inline constexpr double kParkedJustBefore = 0.05;  // seconds before it is followed

// The moments its recording has it standing there: from when it was first seen, one at least, to the last look before `now`, from when
// on it is followed. Were it there until just before that, one that was thrown some metres between the two would leap. None when it is
// first seen now. `hit`: something came to it; else the person only aimed at it, and it is now as it was. Ends what is known of it.
inline std::vector<double> StoodThere(ParkedBefore* before, double now, bool hit) {
  std::vector<double> at;
  const double seen = std::clamp(before->seen, now - kParkedStep, now - kParkedJustBefore);
  const double last = std::max(before->first_seen, seen);
  for (double seconds = before->first_seen; seconds < last; seconds += kParkedStep) at.push_back(seconds);
  if (last < now && (at.empty() || last - at.back() > kParkedJustBefore)) at.push_back(last);
  before->until = at.empty() ? before->first_seen : at.back();
  if (before->damage.tyres.empty()) {   // the game never said how it was
    if (hit) before->damage.tyres.push_back({before->first_seen, {}});   // whole
    else before->unnoted = DamageLook{1, 1, true};                       // as it is found now, whatever that is
  }
  return at;
}

// What is known of its windows, where the log of what breaks goes on.
inline WindowLog WindowsBefore(const ParkedBefore& before) {
  WindowLog log;
  if (before.windows) log.Stood(*before.windows);
  else if (!before.damage.found.glass && !before.unnoted) log.Stood(kEveryWindow);   // whole: whichever is not up now broke since
  return log;
}

// Its doors up to then, where the log of what is seen of them goes on.
inline DoorLog DoorsBefore(const ParkedBefore& before) {
  DoorLog log;
  log.Add(before.first_seen, before.doors);
  log.Add(before.until, before.doors);
  return log;
}

}  // namespace gta6d
