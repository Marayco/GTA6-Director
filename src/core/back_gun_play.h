#pragma once

// The long gun on an actor's back in a film, as the recording had it (core/back_guns.h). The game's own on an actor is not shown and
// does not stay there, so the film has one of its own, made as a thing by itself (core/weapon_thing.h) and fastened as it hung.

#include <cstddef>
#include <set>
#include <vector>

#include "core/back_guns.h"
#include "core/body_play.h"
#include "core/gunplay.h"

namespace gta6d {

// Not seen on an actor yet: until it was, no film asks for one, and an actor's back is empty.
inline constexpr bool kBackGunPlays = false;

struct BackGunNow {
  const BackGun* gun = nullptr;   // the track's own; null for none
  double in = 0;                  // seconds until it is there, 0 or less when it is
  bool drawn = false;             // it has left the back in the recording, and is there until the hand has it
};
// The one an actor has at `time`, or the first it will have within `ahead` seconds: that is made before it is seen. Only what the
// game showed. It does not come and go with the takes: between two and after the last it is what it was at the end of the one
// before, and before the first what it was at the beginning. (`time` in the film's frames.)
// One that is drawn is at no place for up to 0.35 s, `gun` has it in the hand only after that, and the game takes a moment more to
// bring it: it stays on the back meanwhile, as it hung last, kDrawnTakes at most. `gun`: the actor's own; null for the dead.
inline constexpr double kDrawnTakes = 1.0;   // seconds
BackGunNow BackGunAt(const std::vector<BodySpan>& spans, const BodyTrackFor& track_for, double time, int fps, double ahead, const Gunplay* gun = nullptr);
// Whether any of an actor's takes has one that was shown: most have not, and nothing more is asked for them.
bool HasABackGun(const Item& actor, const BodyTrackFor& track_for);

// So many actors have one at the same time. Who had one at the tick before keeps it.
inline constexpr size_t kMostBackGunsAtOnce = 12;
class BackGunRoom {
 public:
  bool For(int actor);   // once a tick for each that has one coming
  void EndTick();

 private:
  std::set<int> had_, now_;
};

}  // namespace gta6d
