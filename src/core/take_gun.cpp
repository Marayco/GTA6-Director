#include "core/take_gun.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/weapon_names.h"

namespace gta6d {
namespace {

bool HasWeapon(const Gunplay& gun) {
  bool has = false;
  HeldAt(gun, 0, &has);
  return has;
}

// `weapon` in the hand from `frame` on, which comes after every one in `held`.
void Hold(std::vector<GunHeld>* held, int frame, uint32_t weapon) {
  if (!held->empty() && held->back().frame == frame) held->pop_back();
  if (held->empty() || held->back().weapon != weapon) held->push_back({frame, weapon});
}

// The aims and shots of a gun but those from `from` to `end`, which is left out.
void EraseFire(Gunplay* gun, int from, int end) {
  std::vector<GunAim> aims;
  for (const GunAim& aim : gun->aims) {
    GunAim before = aim, after = aim;
    before.until = std::min(aim.until, from - 1);
    after.from = std::max(aim.from, end);
    if (before.from <= before.until) aims.push_back(before);
    if (after.from <= after.until) aims.push_back(after);
  }
  gun->aims = std::move(aims);
  gun->shots.erase(std::remove_if(gun->shots.begin(), gun->shots.end(), [&](const GunShot& shot) { return shot.frame >= from && shot.frame < end; }),
                   gun->shots.end());
}

// What a gun did from `from` to `end`, its frames counted from there.
Gunplay CutOut(const Gunplay& gun, int from, int end) {
  Gunplay out;
  if (HasWeapon(gun)) Hold(&out.held, 0, HeldAt(gun, from, nullptr));
  for (const GunHeld& held : gun.held) {
    if (held.frame > from && held.frame < end) Hold(&out.held, held.frame - from, held.weapon);
  }
  for (GunAim aim : gun.aims) {
    aim.from = std::max(aim.from, from) - from;
    aim.until = std::min(aim.until, end - 1) - from;
    if (aim.from <= aim.until) out.aims.push_back(aim);
  }
  for (GunShot shot : gun.shots) {
    if (shot.frame < from || shot.frame >= end) continue;
    shot.frame -= from;
    out.shots.push_back(shot);
  }
  return out;
}

// Takes that out of the gun: the hand keeps what was in it before. What comes later finds the weapon it had.
void Erase(Gunplay* gun, int from, int end) {
  const Gunplay was = *gun;
  EraseFire(gun, from, end);
  gun->held.clear();
  for (const GunHeld& held : was.held) {
    if (held.frame < from) Hold(&gun->held, held.frame, held.weapon);
  }
  const bool later = (!was.held.empty() && was.held.back().frame >= end) || (!gun->aims.empty() && gun->aims.back().until >= end) ||
                     (!gun->shots.empty() && gun->shots.back().frame >= end);
  if (later && HasWeapon(was)) Hold(&gun->held, end, HeldAt(was, end, nullptr));
  for (const GunHeld& held : was.held) {
    if (held.frame > end) Hold(&gun->held, held.frame, held.weapon);
  }
}

// The frames a take is on the timeline, as WalkBlocks counts them.
int TakeFrames(const Walk& take, int fps) {
  return std::max(1, static_cast<int>(std::ceil(TakeSeconds(take.take) * std::max(1, fps) - 1e-9)));
}

// Whether two walks are the same take, wherever on the timeline each begins.
bool SameTake(const Walk& a, const Walk& b) {
  return IsTake(a) && IsTake(b) && a.name == b.name && a.take.size() == b.take.size() && a.take.front().place == b.take.front().place &&
         a.take.back().place == b.take.back().place && a.take.back().seconds == b.take.back().seconds;
}

}  // namespace

void PlaceGun(Gunplay* gun, const Gunplay& taken, int start, int frames) {
  start = std::max(0, start);
  const int end = start + std::max(1, frames);
  const Gunplay was = *gun;
  EraseFire(gun, start, end);
  for (GunAim aim : taken.aims) {
    aim.from = std::min(start + std::max(0, aim.from), end - 1);
    aim.until = std::min(start + aim.until, end - 1);
    if (aim.from <= aim.until) gun->aims.push_back(aim);
  }
  std::stable_sort(gun->aims.begin(), gun->aims.end(), [](const GunAim& a, const GunAim& b) { return a.from < b.from; });
  for (GunShot shot : taken.shots) {
    shot.frame = std::min(start + std::max(0, shot.frame), end - 1);   // one in the last moment of it too
    gun->shots.push_back(shot);
  }
  std::stable_sort(gun->shots.begin(), gun->shots.end(), [](const GunShot& a, const GunShot& b) { return a.frame < b.frame; });

  const bool had = HasWeapon(was), brings = HasWeapon(taken);
  if (!had && !brings) return;
  gun->held.clear();
  // Before it: as it was.
  if (start > 0 && !was.held.empty()) Hold(&gun->held, 0, HeldAt(was, 0, nullptr));
  for (const GunHeld& held : was.held) {
    if (held.frame > 0 && held.frame < start) Hold(&gun->held, held.frame, held.weapon);
  }
  // In it: what the take held, or nothing.
  Hold(&gun->held, start, brings ? HeldAt(taken, 0, nullptr) : 0);
  for (const GunHeld& held : taken.held) {
    if (brings && held.frame > 0 && start + held.frame < end) Hold(&gun->held, start + held.frame, held.weapon);
  }
  // After it: as it was again.
  if (!had) return;
  Hold(&gun->held, end, HeldAt(was, end, nullptr));
  for (const GunHeld& held : was.held) {
    if (held.frame > end) Hold(&gun->held, held.frame, held.weapon);
  }
}

void CarryGun(Gunplay* gun, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps) {
  if (gun->empty()) return;
  struct Moved {
    int from = 0;
    int frames = 0;
    int to = -1;   // -1: the take is not there any more
    Gunplay gun;
  };
  std::vector<Moved> moved;
  std::vector<bool> found(now.size(), false);
  for (const Walk& walk : was) {
    if (!IsTake(walk)) continue;
    Moved one;
    one.from = walk.start;
    one.frames = TakeFrames(walk, fps);
    for (size_t i = 0; i < now.size() && one.to < 0; ++i) {
      if (found[i] || !SameTake(walk, now[i])) continue;
      found[i] = true;
      one.to = now[i].start;
    }
    if (one.to == one.from) continue;
    one.gun = CutOut(*gun, one.from, one.from + one.frames);
    moved.push_back(std::move(one));
  }
  if (moved.empty()) return;
  for (const Moved& one : moved) Erase(gun, one.from, one.from + one.frames);
  for (const Moved& one : moved) {
    if (one.to >= 0) PlaceGun(gun, one.gun, one.to, one.frames);
  }
  if (!HasWeapon(*gun)) gun->held.clear();
}

int PlaceTake(Item* actor, Walk take, const Gunplay& gun, int fps, const GaitTable& gaits, const WalkRestart* restart) {
  const std::vector<Walk> was = actor->walks;
  const int index = PlaceWalk(&actor->walks, std::move(take), MarkOf(*actor), MarkHeading(*actor), fps, gaits, restart);
  CarryGun(&actor->gun, was, actor->walks, fps);
  const Walk& placed = actor->walks[static_cast<size_t>(index)];
  if (HasWeapon(gun) && !HasWeapon(actor->gun)) {
    // What it holds outside the take, which its gun says from now on.
    uint32_t given = 0;
    const bool armed = CityWeapon(actor->weapon, &given) && given != kUnarmedWeapon;
    const bool acts_before = index > 0 || std::any_of(actor->clips.begin(), actor->clips.end(), [&](const Clip& clip) { return clip.start < placed.start; });
    actor->gun.held.clear();
    if (armed || acts_before) actor->gun.held.push_back({0, armed ? given : 0});
  }
  PlaceGun(&actor->gun, gun, placed.start, TakeFrames(placed, fps));
  return index;
}

}  // namespace gta6d
