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

// Whose guns are shown (`prop weapon backs off|recorded|all`): nobody's, those a recording has, or besides them those the two leads must
// have had in a recording from before one was found (BackGunOfTheList). Not seen on an actor yet.
enum class BackGunsPlay { Off, Recorded, All };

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
// ... or has one at all, shown or not: then the recorder knew what hung there, and nothing is made up.
bool KnowsBackGuns(const Item& actor, const BodyTrackFor& track_for);

// Up to 0.3.1 the recorder never found one (core/object_number.h), and a film from then has only the list of what they had
// (Gunplay::held), one weapon at a time. The one that hung on them at `time` by that list, else the first within `ahead` seconds:
// - one the list has on the back;
// - while the hand has another, the long gun they had last before it, if they have it again later: it was put on the back meanwhile;
// - one that comes into the hand from there stays for kDrawnTakes, as in BackGunAt.
// `is_long`: whether a weapon is one that hangs there. The game hides those of everybody but the person's character and who goes with
// them, so this is for the two leads alone. How it hung was read each time: on this bone, 0.00 m off it (five weapons on two bodies).
inline constexpr uint32_t kBackGunBone = 0xCD32E889;
struct ListedBackGun {
  BackGun gun;      // `weapon` 0 for none
  double in = 0;    // as in BackGunNow
  bool drawn = false;
};
ListedBackGun BackGunOfTheList(const Gunplay& gun, double time, int fps, double ahead, bool (*is_long)(uint32_t weapon));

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
