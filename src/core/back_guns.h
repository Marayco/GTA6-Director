#pragma once

// The long gun somebody had on them and in no hand in a recording: which weapon, whether the game showed it, and how it hung. The
// recorder looks where the game keeps it (core/back_gun_look.h), a track of recorded movement keeps it with the time it was
// there (BodyTrack::back), and what a film makes of it is core/back_gun_play.h's. Nothing here touches the game.
//
// It is no HeldThing with a `weapon`: that is one held on a seat, and a director before 0.3.0 would put it into the hand.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/held_things.h"

namespace gta6d {

struct BackGun {
  uint32_t weapon = 0;
  bool shown = false;      // the game's code for weapons shows it there: that of the person's own character and who goes with them
  uint32_t bone = 0;       // the id it has in the skeleton
  float offset[3] = {};    // as HeldThing has them
  float rotation[3] = {};
};
bool UsableBackGun(const BackGun& gun);
bool SameFit(const BackGun& a, const BackGun& b);   // on the same bone, the same way, as near as can be seen

// One that was there from `from` to `until`, in seconds of the track.
struct BackGunSpan {
  BackGun gun;
  double from = 0, until = 0;
};
inline constexpr size_t kMostBackGuns = 64;   // of one track

// Makes the spans out of what was on somebody's back at one look after the other.
class BackGunLog {
 public:
  void Add(double seconds, const std::vector<BackGun>& now);
  // In the order they began, no more than kMostBackGuns. What was there at the first look was there from `from` on, and what was
  // at the last one up to `until` (HeldLog::Spans).
  std::vector<BackGunSpan> Spans(double from, double until) const;

 private:
  std::vector<BackGunSpan> done_, open_;
  size_t fits_ = 0;   // times one began because the last hung otherwise
  double first_ = 0, last_ = 0;
  bool any_ = false;
};

// In a file they come behind what the track's hands held, each as a thing without a bone, which no hand ever had: a director
// before 0.3.0 reads it and leaves it out. All of them together are no more than it takes for one track (kMostHeld).
std::vector<HeldSpan> WithBackGuns(std::vector<HeldSpan> held, const std::vector<BackGunSpan>& back);
bool BackGunOf(const HeldSpan& read, BackGunSpan* out);   // false: it is none, or one that makes no sense

}  // namespace gta6d
