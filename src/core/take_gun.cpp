#include "core/take_gun.h"

#include <algorithm>
#include <cmath>
#include <optional>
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

// The frames a take is on the timeline, as WalkBlocks counts them.
int TakeFrames(const Walk& take, int fps) {
  return std::max(1, static_cast<int>(std::ceil(TakeSeconds(take.take) * std::max(1, fps) - 1e-9)));
}

// Whether two walks are the same take, wherever on the timeline each begins.
bool SameTake(const Walk& a, const Walk& b) {
  return IsTake(a) && IsTake(b) && a.name == b.name && a.take.size() == b.take.size() && a.take.front().place == b.take.front().place &&
         a.take.back().place == b.take.back().place && a.take.back().seconds == b.take.back().seconds;
}

// Where a take is on the timeline: from its start up to `end`, which is left out. A recording that stops while the person aims
// or fires has that at `end` itself, its last moment (`last`), unless another walk begins there.
struct Stretch {
  int from = 0;
  int end = 0;
  bool last = true;
};
Stretch StretchOf(const std::vector<Walk>& walks, size_t index, int fps) {
  Stretch at;
  at.from = walks[index].start;
  at.end = at.from + TakeFrames(walks[index], fps);
  for (const Walk& other : walks) {
    if (other.start <= at.from || other.start > at.end) continue;
    at.end = other.start;
    at.last = false;
  }
  return at;
}

// Moves the aims and shots of a stretch out of `gun`, their frames counted from its start then. An aim that goes on after it is
// parted at its end.
Gunplay TakeFire(Gunplay* gun, const Stretch& at) {
  Gunplay out;
  std::vector<GunAim> aims;
  for (const GunAim& aim : gun->aims) {
    const int until = at.last && aim.until == at.end ? at.end : at.end - 1;
    GunAim before = aim, in = aim, after = aim;
    before.until = std::min(aim.until, at.from - 1);
    in.from = std::max(aim.from, at.from) - at.from;
    in.until = std::min(aim.until, until) - at.from;
    after.from = std::max(aim.from, until + 1);
    if (before.from <= before.until) aims.push_back(before);
    if (in.from <= in.until) out.aims.push_back(in);
    if (after.from <= after.until) aims.push_back(after);
  }
  gun->aims = std::move(aims);
  std::vector<GunShot> shots;
  for (GunShot shot : gun->shots) {
    if (shot.frame < at.from || shot.frame > (at.last ? at.end : at.end - 1)) {
      shots.push_back(shot);
      continue;
    }
    shot.frame -= at.from;
    out.shots.push_back(shot);
  }
  gun->shots = std::move(shots);
  return out;
}

// Puts what was aimed at and fired in a take where it is now, in place of what is there. What does not fit is in its last frame.
void PutFire(Gunplay* gun, const Gunplay& taken, Stretch at) {
  const int most = at.last ? at.end : at.end - 1;
  const int frames = at.end - at.from;
  if (at.last && ((!taken.aims.empty() && taken.aims.back().until >= frames) || (!taken.shots.empty() && taken.shots.back().frame >= frames))) ++at.end;
  at.last = false;
  TakeFire(gun, at);
  int free_from = at.from;
  for (GunAim aim : taken.aims) {
    aim.from = std::max(free_from, std::min(at.from + aim.from, most));
    aim.until = std::min(at.from + aim.until, most);
    if (aim.from > aim.until) continue;
    gun->aims.push_back(aim);
    free_from = aim.until + 1;
  }
  std::stable_sort(gun->aims.begin(), gun->aims.end(), [](const GunAim& a, const GunAim& b) { return a.from < b.from; });
  for (GunShot shot : taken.shots) {
    shot.frame = std::min(at.from + std::max(0, shot.frame), most);
    gun->shots.push_back(shot);
  }
  std::stable_sort(gun->shots.begin(), gun->shots.end(), [](const GunShot& a, const GunShot& b) { return a.frame < b.frame; });
}

// What is in the hand from the end of a take, or from the film's start, up to the next take. Not `own`: what follows from the
// takes and the weapon the actor was given (Rebuild).
struct Between {
  bool own = false;
  uint32_t weapon = 0;
};

struct Part {
  int to = -1;   // the walk it is now; -1: the take is not there any more
  Stretch at;    // where it was, and then where it is
  Gunplay gun;   // counted from its start
  Between after;
};

uint32_t FirstOf(const Gunplay& gun) { return gun.held.empty() ? 0 : gun.held.front().weapon; }
uint32_t LastOf(const Gunplay& gun) { return gun.held.empty() ? 0 : gun.held.back().weapon; }

// The weapon an actor was given (Item::weapon), 0 for empty hands; none when nothing was chosen.
std::optional<uint32_t> GivenTo(const Item& actor) {
  if (actor.weapon == kUnarmed) return 0;
  uint32_t weapon = 0;
  if (!CityWeapon(actor.weapon, &weapon)) return std::nullopt;
  return weapon == kUnarmedWeapon ? 0 : weapon;
}

// Whether an actor does something before `frame`, a walk or a performance.
bool ActsBefore(const std::vector<Walk>& walks, const Item* actor, int frame) {
  return std::any_of(walks.begin(), walks.end(), [&](const Walk& walk) { return walk.start < frame; }) ||
         (actor && std::any_of(actor->clips.begin(), actor->clips.end(), [&](const Clip& clip) { return clip.start < frame; }));
}

// The gun of an actor whose walks were `was` and are `now`, made anew from two things kept apart: what each take has, which goes
// where the take is, and what is in the hand outside them. That is the weapon the actor was given, or without one what the take
// before left in it (before the first: that one's first weapon, or nothing when the actor does something before). So a gap
// between two takes that closes and opens again has the same in it as before. Where the gun says something else for a gap, as a
// recording or an edit does, that stays: at the take's end, and at its frame within the gap. `added` is the walk of `now` that
// `brought` was recorded in, -1 for none; with `anew` nothing the gun says outside the takes stays.
void Rebuild(Gunplay* gun, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps, const Item* actor, int added,
             const Gunplay* brought, bool anew) {
  const Gunplay before = *gun;
  const bool had = HasWeapon(before), brings = brought && HasWeapon(*brought);
  std::optional<uint32_t> given = actor ? GivenTo(*actor) : std::nullopt;

  // What each take has.
  std::vector<Part> parts;
  std::vector<bool> found(now.size(), false);
  if (added >= 0) found[static_cast<size_t>(added)] = true;
  for (size_t i = 0; i < was.size(); ++i) {
    if (!IsTake(was[i])) continue;
    Part part;
    part.at = StretchOf(was, i, fps);
    for (size_t j = 0; j < now.size() && part.to < 0; ++j) {
      if (found[j] || !SameTake(was[i], now[j])) continue;
      found[j] = true;
      part.to = static_cast<int>(j);
    }
    part.gun = TakeFire(gun, part.at);
    Hold(&part.gun.held, 0, had ? HeldAt(before, part.at.from, nullptr) : given.value_or(0));
    for (const GunHeld& held : before.held) {
      if (had && held.frame > part.at.from && held.frame < part.at.end) Hold(&part.gun.held, held.frame - part.at.from, held.weapon);
    }
    parts.push_back(std::move(part));
  }
  const auto in_order = [&parts] {
    std::stable_sort(parts.begin(), parts.end(), [](const Part& a, const Part& b) { return a.at.from < b.at.from; });
  };
  in_order();

  // What is in the hand outside them.
  Between first;
  std::vector<GunHeld> changes;   // within the gaps
  if (had && !anew) {
    const auto read = [&](int from, int until) {   // of a gap: what it begins with
      uint32_t weapon = HeldAt(before, from, nullptr);
      for (const GunHeld& held : before.held) {
        if (held.frame <= from || held.frame >= until) continue;
        if (from > 0 && held.frame == from + 1) {
          weapon = held.weapon;   // a take's end in a film whose frame rate was changed may be a frame off
        } else {
          changes.push_back(held);
        }
      }
      return weapon;
    };
    const int never = std::max(before.held.back().frame, parts.empty() ? 0 : parts.back().at.end) + 1;
    const int first_from = parts.empty() ? never : parts.front().at.from;
    if (first_from > 0) first = {true, read(0, first_from)};
    for (size_t i = 0; i < parts.size(); ++i) {
      const int until = i + 1 < parts.size() ? parts[i + 1].at.from : never;
      if (until > parts[i].at.end) parts[i].after = {true, read(parts[i].at.end, until)};
    }
    // Without the actor, its given weapon is what all gaps have, when that is not what the takes leave.
    if (!actor && !parts.empty() && parts.back().after.own) {
      const uint32_t all = parts.back().after.weapon;
      bool same = !first.own || first.weapon == all;
      bool left = !first.own || first.weapon == FirstOf(parts.front().gun);
      for (const Part& part : parts) {
        same = same && (!part.after.own || part.after.weapon == all);
        left = left && (!part.after.own || part.after.weapon == LastOf(part.gun));
      }
      if (same && !left) given = all;
    }
    // One that has what follows anyway says nothing of its own.
    if (!parts.empty()) {
      const uint32_t follows = given ? *given : ActsBefore(was, actor, first_from) ? 0 : FirstOf(parts.front().gun);
      if (first.weapon == follows) first.own = false;
      for (Part& part : parts) {
        if (part.after.weapon == given.value_or(LastOf(part.gun))) part.after.own = false;
      }
    }
  }

  // Where the takes are now.
  parts.erase(std::remove_if(parts.begin(), parts.end(), [](const Part& part) { return part.to < 0; }), parts.end());
  for (Part& part : parts) part.at = StretchOf(now, static_cast<size_t>(part.to), fps);
  in_order();
  if (added >= 0) {
    Part part;
    part.to = added;
    part.at = StretchOf(now, static_cast<size_t>(added), fps);
    part.at.last = false;
    if (brought) part.gun = *brought;
    if (!brings) part.gun.held.clear();
    // After it the hand has what the gun says for there, when it says something of its own.
    const auto next = std::find_if(parts.begin(), parts.end(), [&](const Part& other) { return other.at.from > part.at.from; });
    part.after = next == parts.begin() ? first : std::prev(next)->after;
    for (const GunHeld& held : changes) {
      if (held.frame <= part.at.end && (next == parts.begin() || held.frame > std::prev(next)->at.end)) part.after = {true, held.weapon};
    }
    parts.insert(next, std::move(part));
  }
  for (const Part& part : parts) PutFire(gun, part.gun, part.at);

  // What is in the hand all along.
  gun->held.clear();
  if (!had && !brings) return;
  if (parts.empty()) {
    if (gun->aims.empty() && gun->shots.empty()) return;   // the weapon it was given counts (Item::weapon)
    const int fires = std::min(gun->aims.empty() ? gun->shots.front().frame : gun->aims.front().from,
                               gun->shots.empty() ? gun->aims.front().from : gun->shots.front().frame);
    Hold(&gun->held, 0, anew && given ? *given : HeldAt(before, fires, nullptr));
    for (const GunHeld& held : changes) {
      if (held.frame > fires) Hold(&gun->held, held.frame, held.weapon);
    }
  } else {
    const auto change = [&](int from, int until) {
      for (const GunHeld& held : changes) {
        if (held.frame > from && (held.frame < until || until < 0)) Hold(&gun->held, held.frame, held.weapon);
      }
    };
    const int start = parts.front().at.from;
    if (start > 0) {
      const bool acts = ActsBefore(now, actor, start);
      const uint32_t follows = given ? *given : acts ? 0 : FirstOf(parts.front().gun);
      Hold(&gun->held, 0, first.own ? first.weapon : follows);
      change(0, start);
    }
    for (size_t i = 0; i < parts.size(); ++i) {
      const Part& part = parts[i];
      if (part.at.end <= part.at.from) continue;
      Hold(&gun->held, part.at.from, FirstOf(part.gun));
      for (const GunHeld& held : part.gun.held) {
        if (held.frame > 0 && part.at.from + held.frame < part.at.end) Hold(&gun->held, part.at.from + held.frame, held.weapon);
      }
      const int next = i + 1 < parts.size() ? parts[i + 1].at.from : -1;
      if (next >= 0 && next <= part.at.end) continue;
      Hold(&gun->held, part.at.end, part.after.own ? part.after.weapon : given.value_or(LastOf(part.gun)));
      change(part.at.end, next);
    }
  }
  if (!HasWeapon(*gun)) gun->held.clear();
}

}  // namespace

void CarryGun(Gunplay* gun, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps, const Item* actor) {
  if (gun->empty()) return;
  // Nothing to do when each take is where it was.
  std::vector<bool> found(now.size(), false);
  const bool moved = std::any_of(was.begin(), was.end(), [&](const Walk& walk) {
    if (!IsTake(walk)) return false;
    for (size_t i = 0; i < now.size(); ++i) {
      if (found[i] || !SameTake(walk, now[i])) continue;
      found[i] = true;
      return walk.start != now[i].start;
    }
    return true;
  });
  if (moved) Rebuild(gun, was, now, fps, actor, -1, nullptr, false);
}

int PlaceTake(Item* actor, Walk take, const Gunplay& gun, int fps, const GaitTable& gaits, const WalkRestart* restart) {
  const std::vector<Walk> was = actor->walks;
  const int index = PlaceWalk(&actor->walks, std::move(take), MarkOf(*actor), MarkHeading(*actor), fps, gaits, restart);
  Rebuild(&actor->gun, was, actor->walks, fps, actor, index, &gun, false);
  return index;
}

void GiveWeapon(Item* actor, const std::string& weapon, int fps) {
  actor->weapon = weapon;
  if (HasWeapon(actor->gun)) Rebuild(&actor->gun, actor->walks, actor->walks, fps, actor, -1, nullptr, true);
}

}  // namespace gta6d
