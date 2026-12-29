#include "core/gunplay.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

#include "core/weapon_moves.h"

namespace gta6d {
namespace {

uint32_t InHand(uint32_t weapon) { return weapon == kUnarmedWeapon ? 0 : weapon; }

int FrameOf(double seconds, int fps) { return std::max(0, static_cast<int>(std::lround(seconds * std::max(1, fps)))); }

int ItemOf(const std::vector<int>& items, int key) {
  return key >= 0 && key < static_cast<int>(items.size()) ? items[static_cast<size_t>(key)] : 0;
}

// Of the aim that goes from `first` to `last`, the first moment at which it had turned to another place (kAimTurns);
// after `last` when it did not.
size_t TurnsAway(const std::vector<const GunSample*>& ticks, size_t first, size_t last, const std::vector<int>& items) {
  const auto points = [&](size_t i) { return (ticks[i]->aiming || ticks[i]->shooting) && ticks[i]->has_at && ticks[i]->has_from; };
  while (first <= last && !points(first)) ++first;
  for (size_t i = first + 1; i <= last; ++i) {
    if (!points(i) || ticks[i]->seconds - ticks[first]->seconds < kAimPieceAtLeast) continue;
    const int target = ItemOf(items, ticks[i]->target);
    if (target != 0 && target == ItemOf(items, ticks[first]->target)) continue;
    float at[3];   // as if they had not moved meanwhile
    for (int k = 0; k < 3; ++k) at[k] = ticks[i]->at[k] - ticks[i]->from[k] + ticks[first]->from[k];
    if (AimTurnBetween(ticks[first]->from, ticks[first]->at, at) > kAimTurns) return i;
  }
  return last + 1;
}

bool Aims(const GunSample& tick) { return tick.aiming || tick.shooting; }

// Of the aim that goes from `first` to `last`, the first moment that is guessed when the ones before it were read, or the
// other way round: the person began or ceased to play them. After `last` when there is none.
size_t OtherwiseKnown(const std::vector<const GunSample*>& ticks, size_t first, size_t last) {
  size_t i = first;
  while (i <= last && (!Aims(*ticks[i]) || ticks[i]->guessed == ticks[first]->guessed)) ++i;
  return i;
}

// Whom a guessed aim from `first` to `last` is at: who was on its line in most of its ticks, those that met nobody
// counted too. 0 for none: then `aim` is at where the line met the world last without somebody in between.
int MostlyOn(const std::vector<const GunSample*>& ticks, size_t first, size_t last, const std::vector<int>& items, GunAim* aim) {
  std::map<int, int> on;
  int all = 0;
  bool free = false;
  for (size_t i = first; i <= last; ++i) {
    if (!Aims(*ticks[i])) continue;
    const int target = ItemOf(items, ticks[i]->target);
    ++all;
    ++on[target];
    if (!ticks[i]->has_at || (free && target != 0)) continue;
    free = target == 0;
    for (int k = 0; k < 3; ++k) aim->at[k] = ticks[i]->at[k];
  }
  for (const auto& [target, times] : on) {
    if (target != 0 && 2 * times > all) return target;
  }
  return 0;
}

}  // namespace

void AimLineEnd(const float from[3], float yaw, float pitch, float end[3]) {
  const float flat = std::cos(pitch);
  end[0] = from[0] - std::sin(yaw) * flat * kAimReach;
  end[1] = from[1] + std::sin(pitch) * kAimReach;
  end[2] = from[2] - std::cos(yaw) * flat * kAimReach;
}

Gunplay GunplayOf(const std::vector<GunSample>& samples, int fps, const std::vector<int>& items) {
  std::vector<const GunSample*> clean;
  for (const GunSample& sample : samples) {
    if (!std::isfinite(sample.seconds) || (!clean.empty() && !(sample.seconds > clean.back()->seconds))) continue;
    clean.push_back(&sample);
  }
  // What is held and aimed at is of those on foot, the shots are of them all.
  const std::vector<const GunSample*> all = clean;
  clean.erase(std::remove_if(clean.begin(), clean.end(), [](const GunSample* sample) { return sample->seat; }), clean.end());
  Gunplay gun;
  bool armed = std::any_of(all.begin(), all.end(), [](const GunSample* sample) { return sample->shooting || sample->reloading; });
  for (const GunSample* sample : clean) armed = armed || InHand(sample->weapon) != 0 || sample->aiming;
  if (!armed) return gun;
  // What was in the hand: from the start, and each time it changed.
  for (const GunSample* sample : clean) {
    const uint32_t weapon = InHand(sample->weapon);
    if (!gun.held.empty() && gun.held.back().weapon == weapon) continue;
    const int frame = gun.held.empty() ? 0 : FrameOf(sample->seconds, fps);
    if (!gun.held.empty() && gun.held.back().frame == frame) {
      gun.held.back().weapon = weapon;   // two changes in one frame: the later one
      if (gun.held.size() >= 2 && gun.held[gun.held.size() - 2].weapon == weapon) gun.held.pop_back();
      continue;
    }
    gun.held.push_back({frame, weapon});
  }
  if (gun.held.size() == 1 && gun.held.front().weapon == 0) gun.held.clear();
  std::vector<uint32_t> had;
  for (const GunSample* sample : clean) {
    const uint32_t weapon = InHand(sample->weapon);
    if (weapon == 0 || std::find(had.begin(), had.end(), weapon) != had.end()) continue;
    had.push_back(weapon);
    if (sample->picked_up) gun.picked_up.push_back(weapon);
  }
  // The shots: where IS_PED_SHOOTING began, and on while it held, kShotEvery apart; an empty hand (a throw) only the once.
  double last_shot = -1e9;
  bool was_shooting = false;
  uint32_t in_seat = 0;       // in the hand last, in a seat, and when
  double in_seat_at = -1e9;
  for (const GunSample* sample : all) {
    if (sample->seat && InHand(sample->weapon) != 0) {
      in_seat = sample->weapon;
      in_seat_at = sample->seconds;
    }
    if (sample->shooting && (!was_shooting || (InHand(sample->weapon) != 0 && sample->seconds - last_shot >= kShotEvery - 1e-9))) {
      const int target = ItemOf(items, sample->target);
      const uint32_t seat_weapon = sample->seat && sample->seconds - in_seat_at <= kThrownWithin ? in_seat : 0;
      if ((target != 0 || sample->has_at) && (!sample->seat || seat_weapon != 0)) {
        GunShot shot;
        shot.frame = FrameOf(sample->seconds, fps);
        shot.target = target;
        for (int i = 0; i < 3; ++i) shot.at[i] = sample->at[i];
        shot.weapon = seat_weapon;
        shot.landed = sample->landed;
        gun.shots.push_back(shot);
      }
      last_shot = sample->seconds;
    }
    was_shooting = sample->shooting;
  }
  // Reload starts: rising edge of IS_PED_RELOADING, spaced at least kReloadEvery apart.
  double last_reload = -1e9;
  bool was_reloading = false;
  for (const GunSample* sample : all) {
    if (sample->reloading && !was_reloading && sample->seconds - last_reload >= kReloadEvery - 1e-9) {
      const int frame = FrameOf(sample->seconds, fps);
      if (gun.reloads.empty() || frame > gun.reloads.back()) gun.reloads.push_back(frame);
      last_reload = sample->seconds;
    }
    was_reloading = sample->reloading;
  }
  // The aims: the moments aiming or shooting, those kAimGap or less apart one aim, at the person it was on the
  // longest (the later one of two as long), or else at where the line last met the world. Guessed ones: MostlyOn.
  size_t i = 0;
  while (i < clean.size()) {
    if (!clean[i]->aiming && !clean[i]->shooting) {
      ++i;
      continue;
    }
    size_t end = i;
    for (size_t j = i + 1; j < clean.size(); ++j) {
      if (clean[j]->aiming || clean[j]->shooting) {
        if (clean[j]->seconds - clean[end]->seconds > kAimGap) break;
        end = j;
      }
    }
    const size_t turned = std::min(TurnsAway(clean, i, end, items), OtherwiseKnown(clean, i, end));
    const bool goes_on = turned <= end;
    if (goes_on) end = turned - 1;
    std::map<int, int> ticks;
    for (size_t j = i; j <= end; ++j) {
      if ((clean[j]->aiming || clean[j]->shooting) && ItemOf(items, clean[j]->target) != 0) ++ticks[ItemOf(items, clean[j]->target)];
    }
    GunAim aim;
    aim.from = FrameOf(clean[i]->seconds, fps);
    aim.until = std::max(aim.from, goes_on ? FrameOf(clean[turned]->seconds, fps) - 1 : FrameOf(clean[end]->seconds, fps));
    int most = 0;
    if (clean[i]->guessed) aim.target = MostlyOn(clean, i, end, items, &aim);
    for (size_t j = i; j <= end && !clean[i]->guessed; ++j) {
      const int target = ItemOf(items, clean[j]->target);
      if (target != 0 && ticks[target] >= most) {
        most = ticks[target];
        aim.target = target;
      }
    }
    for (size_t j = i; j <= end && !clean[i]->guessed; ++j) {
      if (clean[j]->has_at) {
        for (int k = 0; k < 3; ++k) aim.at[k] = clean[j]->at[k];
      }
    }
    if (!gun.aims.empty() && aim.from <= gun.aims.back().until) aim.from = gun.aims.back().until + 1;
    if (aim.until >= aim.from) gun.aims.push_back(aim);
    i = end + 1;
  }
  for (GunShot& shot : gun.shots) shot.weapon = LeftTheHand(gun, shot, fps);
  return gun;
}

uint32_t HeldAt(const Gunplay& gun, double frame, bool* has) {
  if (has) *has = false;
  uint32_t weapon = 0;
  bool any = false;
  for (const GunHeld& held : gun.held) {
    any = any || held.weapon != 0;
  }
  if (!any) return 0;
  if (has) *has = true;
  if (gun.held.empty()) return 0;
  weapon = gun.held.front().weapon;
  for (const GunHeld& held : gun.held) {
    if (held.frame <= frame) weapon = held.weapon;
  }
  return weapon;
}

uint32_t CarriedGunAt(const Gunplay& gun, double frame) {
  uint32_t last = 0;
  std::vector<uint32_t> had;
  for (const GunHeld& held : gun.held) {
    if (held.weapon == 0) continue;
    if (held.frame <= frame) {
      last = held.weapon;
      had.push_back(held.weapon);
      continue;
    }
    const auto among = [&](const std::vector<uint32_t>& all) { return std::find(all.begin(), all.end(), held.weapon) != all.end(); };
    if (among(had) || !among(gun.picked_up)) return held.weapon;
  }
  return last;
}

uint32_t DrawnWithin(const Gunplay& gun, double frame, double lead) {
  uint32_t now = 0;
  for (const GunHeld& held : gun.held) {
    if (held.frame > frame) return now == 0 && held.frame <= frame + lead ? held.weapon : 0;
    now = held.weapon;
  }
  return 0;
}

uint32_t LeftTheHand(const Gunplay& gun, const GunShot& shot, int fps) {
  if (shot.weapon != 0) return shot.weapon;
  uint32_t before = 0, now = 0;
  int since = 0;
  for (const GunHeld& held : gun.held) {
    if (held.frame > shot.frame) break;
    before = now;
    now = held.weapon;
    since = held.frame;
  }
  return now == 0 && shot.frame - since <= kThrownWithin * std::max(1, fps) ? before : 0;
}

uint32_t ShotWith(const Gunplay& gun, const GunShot& shot, int fps) {
  const uint32_t left = LeftTheHand(gun, shot, fps);
  return left != 0 ? left : HeldAt(gun, shot.frame, nullptr);
}

bool ShotBurns(const GunShot& shot, bool heavy, bool thrown) { return thrown || (shot.landed.known() ? shot.landed.blast >= 0 : heavy); }

int GoesOffAt(const GunShot& shot, int fps) {
  return static_cast<int>(std::lround(shot.frame + static_cast<double>(shot.landed.after) * std::max(1, fps)));
}

ShotBy HowToShoot(uint32_t weapon, bool thrown, uint32_t in_hand) {
  constexpr uint32_t launchers[] = {0x9C7767FE, 0x7115D13A, 0x1FEF3CBD, 0x9A605B86};   // of rockets and grenades (data/weapons.txt)
  if (thrown) return ShotBy::kNothing;
  if (weapon == in_hand) return ShotBy::kGun;
  return std::find(std::begin(launchers), std::end(launchers), weapon) == std::end(launchers) ? ShotBy::kBullet : ShotBy::kNothing;
}

void ThrowTo(const float from[3], const float at[3], float to[3]) {
  const float away[3] = {at[0] - from[0], at[1] - from[1], at[2] - from[2]};
  const float far_away = std::sqrt(away[0] * away[0] + away[1] * away[1] + away[2] * away[2]);
  const float part = far_away > kThrowReach ? kThrowReach / far_away : 1.0f;
  for (int i = 0; i < 3; ++i) to[i] = from[i] + away[i] * part;
}

void ThrownAbout(const float* from, const float* whom, const float at[3], float to[3]) {
  if (from && whom) ThrowTo(from, whom, to);
  else std::copy_n(at, 3, to);
}

int AimAt(const Gunplay& gun, double frame) {
  for (size_t i = 0; i < gun.aims.size(); ++i) {
    if (frame >= gun.aims[i].from && frame <= gun.aims[i].until + 1) return static_cast<int>(i);
  }
  return -1;
}

bool AimGoesOn(const Gunplay& gun, int was, int now) {
  if (was < 0 || now != was + 1 || now >= static_cast<int>(gun.aims.size())) return false;
  return gun.aims[static_cast<size_t>(now)].from == gun.aims[static_cast<size_t>(was)].until + 1;
}

int AimRunFrom(const Gunplay& gun, int aim) {
  while (AimGoesOn(gun, aim - 1, aim)) --aim;
  return gun.aims[static_cast<size_t>(aim)].from;
}

int AimComing(const Gunplay& gun, double frame, double lead) {
  for (size_t i = 0; i < gun.aims.size(); ++i) {
    if (gun.aims[i].from > frame && gun.aims[i].from <= frame + lead) return static_cast<int>(i);
  }
  return -1;
}

AimNow AimToPlay(const Gunplay& gun, double frame, int fps, bool runs, const AimNow& was, bool fights) {
  AimNow now;
  now.aim = AimAt(gun, frame);
  if (now.aim < 0 && runs) {
    now.aim = AimComing(gun, frame, kFightLead * fps);
    if (now.aim >= 0) {
      const GunAim& coming = gun.aims[static_cast<size_t>(now.aim)];
      if (!(fights && coming.target > 0) && coming.from > frame + kHoldLead * fps) now.aim = -1;
    }
  }
  if (now.aim < 0) return AimNow{};
  const GunAim& aim = gun.aims[static_cast<size_t>(now.aim)];
  const bool someone = aim.target > 0;
  if (!someone && aim.at[0] == 0 && aim.at[1] == 0 && aim.at[2] == 0) return AimNow{};   // at nothing it knows of
  if (!runs) {
    now.by = AimBy::Hold;
  } else if (was.aim == now.aim && was.by != AimBy::None) {
    now.by = was.by;
  } else {
    now.by = fights && someone && frame <= aim.from + kFightLate * fps ? AimBy::Fight : AimBy::Hold;
  }
  return now;
}

bool ShotAt(const Gunplay& gun, int target, int frame) {
  return std::any_of(gun.shots.begin(), gun.shots.end(),
                     [&](const GunShot& shot) { return shot.target == target && std::abs(shot.frame - frame) <= 2; });
}

bool ShotDead(const Gunplay& gun, int target, int dies_at, int fps) {
  const int within = static_cast<int>(std::lround(kKilledWithin * std::max(1, fps)));
  return std::any_of(gun.shots.begin(), gun.shots.end(), [&](const GunShot& shot) {
    return shot.target == target && shot.frame >= dies_at - within && shot.frame <= dies_at + 2;
  });
}

std::vector<int> ShotsPlayed(const Gunplay& gun, double before, double now, double within) {
  std::vector<int> out;
  if (before < 0 || !(now > before) || now - before > within) return out;
  for (size_t i = 0; i < gun.shots.size(); ++i) {
    const int frame = gun.shots[i].frame;
    if ((frame > before || (frame == 0 && before == 0)) && frame <= now) out.push_back(static_cast<int>(i));
  }
  return out;
}

std::vector<int> ReloadsPlayed(const Gunplay& gun, double before, double now, double within) {
  std::vector<int> out;
  if (before < 0 || !(now > before) || now - before > within) return out;
  for (const int frame : gun.reloads) {
    if ((frame > before || (frame == 0 && before == 0)) && frame <= now) out.push_back(frame);
  }
  return out;
}

std::vector<int> ShotsPlayedRound(const Gunplay& gun, double before, double last, double first, double now, double within) {
  std::vector<int> out = ShotsPlayed(gun, before, last, within);
  if (now < first || now - first > within) return out;
  for (size_t i = 0; i < gun.shots.size(); ++i) {
    const int frame = gun.shots[i].frame, index = static_cast<int>(i);
    // One at the film's first frame goes as the film leaves that (ShotsPlayed), in the next tick when it is there now.
    if (frame < first || frame > now || (frame == 0 && !(now > 0))) continue;
    if (std::find(out.begin(), out.end(), index) == out.end()) out.push_back(index);
  }
  return out;
}

}  // namespace gta6d
