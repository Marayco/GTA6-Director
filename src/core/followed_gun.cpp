#include "core/followed_gun.h"

#include <cmath>

#include "core/weapon_moves.h"

namespace gta6d {

bool Fires(WeaponGroup kind) {
  return kind != WeaponGroup::Melee && kind != WeaponGroup::Thrown && kind != WeaponGroup::Other;
}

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

}  // namespace gta6d
