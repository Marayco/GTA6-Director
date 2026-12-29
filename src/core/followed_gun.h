#pragma once

// The gun of the people a recording follows, whom nobody plays: the other lead, and who else has a weapon. The recorder
// reads the weapon in their hand and whether a shot left it as it does for the person's character (core/gunplay.h). The
// game does not say where they aim: they do while the hand with a firearm is up (core/weapon_moves.h AimReach) or while
// they shoot, and along the way they face. A tick is any type with `seconds`, `weapon`, `aiming` and `shooting`.

#include <cstdint>
#include <vector>

#include "core/gunplay.h"
#include "core/recorded_scene.h"
#include "core/weapon_names.h"

namespace gta6d {

// Whether a weapon of the kind is aimed and fired: none that is thrown or struck with, and no tool.
bool Fires(WeaponGroup kind);
// ... and by somebody whose hand is up, with the weapon at `place` on them (core/gun_place.h): in the right hand. With it on the
// back there is a phone in that hand, or nothing.
bool MayAim(WeaponGroup kind, int place);

// Where the aim of somebody goes who stands at `feet` (y up) and faces `heading` (radians, 0 looks along -z): level from
// their chest. It begins past the weapon in their hands, and ends kFollowedAim metres from them.
inline constexpr float kPastTheWeapon = 1.2f;
inline constexpr float kFollowedAim = 50.0f;
struct AimLine {
  float from[3] = {};
  float to[3] = {};
};
AimLine AimLineOf(const float feet[3], float heading);
// The same of somebody in a vehicle's seat, who shoots to the side as well: level the way their arm is out, from the `chest`
// to the `hand`; the way they face when it is not.
inline constexpr float kArmIsOut = 0.3f;   // metres
AimLine AimLineFromSeat(const float chest[3], const float hand[3], float heading);

// Whether a tick says something the ones before it (`had`) do not: the first one, each with a weapon in the hand or a
// shot, and the one that has another weapon than the last, such as none. `every`: all of them (a lead's).
template <typename Tick>
bool TellsOfAGun(const std::vector<Tick>& had, const Tick& tick, bool every) {
  const bool armed = tick.weapon != 0 && tick.weapon != kUnarmedWeapon;
  return every || had.empty() || armed || tick.shooting || (had.back().weapon != 0 && had.back().weapon != kUnarmedWeapon);
}

// A hand that is up for a moment, as it swings in a run, is no aim: an aim lasts this long (seconds), or has a shot in it.
inline constexpr double kRaisedAtLeast = 0.3;
template <typename Tick>
void DropShortAims(std::vector<Tick>* ticks) {
  for (size_t i = 0; i < ticks->size();) {
    size_t end = i;
    bool shot = false;
    for (; end < ticks->size() && (*ticks)[end].aiming; ++end) {
      if (end > i && (*ticks)[end].seconds - (*ticks)[end - 1].seconds > kAimGap) break;
      shot = shot || (*ticks)[end].shooting;
    }
    if (end == i) {
      ++i;
      continue;
    }
    const bool brief = (*ticks)[end - 1].seconds - (*ticks)[i].seconds < kRaisedAtLeast;
    for (; i < end; ++i) (*ticks)[i].aiming = (*ticks)[i].aiming && (shot || !brief);
  }
}

// Every so many ticks it is looked at what somebody of the street has in the hand, and whether an armed one's is up.
inline constexpr uint64_t kHandLooks = 6;
// Whether that is in this `tick`, for the one with the number `i`. Who is read in every so many ticks alone (`every`: far off in a
// vehicle, or out of sight) is looked at when they are, and each of them as often as the rest, or with each read where those are rarer.
inline bool LooksAtTheHand(uint64_t tick, size_t i, uint64_t every) { return (tick + i) % kHandLooks < every; }

// Which of them are read in a tick, asked of each with a weapon in the hand once it is known whether they shoot. Everybody armed
// is looked at now and then (`looked`: what is in the hand, and whether it is up). Of the first `most` on foot the ticks between
// two looks are kept as well, and of a lead. Nobody aims from a seat, nor with a gun that is not in the hand (`in_the_hand`): they
// take no place, and only the shots count.
class ArmedInATick {
 public:
  explicit ArmedInATick(size_t most) : most_(most) {}
  bool Reads(bool seat, bool lead, bool looked, bool shoots, bool in_the_hand = true) {
    const bool among = !seat && !lead && in_the_hand && ++on_foot_ <= most_;
    return lead || looked || shoots || among;
  }

 private:
  size_t most_ = 0, on_foot_ = 0;
};

// Where the lines of those who aim meet the world is a ray for each: so many in a tick, the longest waited for first. A shot's
// goes before them, but nobody waits much longer than a second for one who keeps shooting. Without a ray an aim keeps whom it
// was on, or the way it goes.
struct AimLineAsked {
  double last = -1;      // the second it was followed last; below 0: never
  bool shoots = false;
};
inline constexpr double kShotsLineFirst = 1.0;
// Of `asked`, whose are followed now; at most `most`, in no order.
std::vector<size_t> LinesToFollow(const std::vector<AimLineAsked>& asked, size_t most);

// Somebody's ticks while the person played them (`played`) and while they went on by themselves (`followed`), in the order
// of time. At a moment both have it is the played one.
template <typename Tick>
std::vector<Tick> JoinedGun(const std::vector<Tick>& played, const std::vector<Tick>& followed) {
  std::vector<Tick> out;
  out.reserve(played.size() + followed.size());
  auto at = followed.begin();
  for (const Tick& tick : played) {
    for (; at != followed.end() && at->seconds < tick.seconds - kSameTick; ++at) out.push_back(*at);
    while (at != followed.end() && at->seconds <= tick.seconds + kSameTick) ++at;
    out.push_back(tick);
  }
  out.insert(out.end(), at, followed.end());
  return out;
}

}  // namespace gta6d
