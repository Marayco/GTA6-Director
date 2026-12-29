#include "core/followed_gun.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "core/gun_place.h"
#include "core/weapon_moves.h"

namespace gta6d {

bool Fires(WeaponGroup kind) {
  return kind != WeaponGroup::Melee && kind != WeaponGroup::Thrown && kind != WeaponGroup::Other;
}

bool MayAim(WeaponGroup kind, int place) { return Fires(kind) && place == kAtTheRightHand; }

AimLine AimLineOf(const float feet[3], float heading) {
  AimLine line;
  const float ahead[3] = {-std::sin(heading), 0, -std::cos(heading)};
  for (int i = 0; i < 3; ++i) {
    const float chest = feet[i] + (i == 1 ? kWeaponChestHeight : 0);
    line.from[i] = chest + ahead[i] * kPastTheWeapon;
    line.to[i] = chest + ahead[i] * kFollowedAim;
  }
  return line;
}

AimLine AimLineFromSeat(const float chest[3], const float hand[3], float heading) {
  AimLine line;
  float ahead[3] = {hand[0] - chest[0], 0, hand[2] - chest[2]};
  const float out = std::hypot(ahead[0], ahead[2]);
  if (out < kArmIsOut) {
    ahead[0] = -std::sin(heading);
    ahead[2] = -std::cos(heading);
  } else {
    ahead[0] /= out;
    ahead[2] /= out;
  }
  for (int i = 0; i < 3; ++i) {
    line.from[i] = chest[i] + ahead[i] * kPastTheWeapon;
    line.to[i] = chest[i] + ahead[i] * kFollowedAim;
  }
  return line;
}

std::vector<size_t> LinesToFollow(const std::vector<AimLineAsked>& asked, size_t most) {
  std::vector<size_t> all(asked.size());
  std::iota(all.begin(), all.end(), size_t{0});
  if (all.size() <= most) return all;
  const auto waits_since = [&](size_t i) { return asked[i].last - (asked[i].shoots ? kShotsLineFirst : 0.0); };
  std::nth_element(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(most), all.end(), [&](size_t a, size_t b) {
    return waits_since(a) != waits_since(b) ? waits_since(a) < waits_since(b) : a < b;
  });
  all.resize(most);
  return all;
}

}  // namespace gta6d
