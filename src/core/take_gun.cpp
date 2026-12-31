#include "core/take_gun.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

#include "core/actor_copy.h"
#include "core/gun_place.h"
#include "core/weapon_names.h"

namespace gta6d {
namespace {

bool HasWeapon(const Gunplay& gun) {
  bool has = false;
  HeldAt(gun, 0, &has);
  return has;
}

// A weapon somebody has and where on them (core/gun_place.h); 0 for nothing. One that was given is in the right hand.
struct Has {
  uint32_t weapon = 0;
  int place = kAtTheRightHand;
  bool operator==(const Has& other) const { return weapon == other.weapon && place == other.place; }
};
Has Of(const GunHeld& held) { return {held.weapon, held.place}; }
Has HasAt(const Gunplay& gun, int frame) {
  const GunHeld* held = HoldAt(gun, frame);
  return held ? Of(*held) : Has{};
}
Has Given(uint32_t weapon) { return {weapon, kAtTheRightHand}; }

// What they have from `frame` on, which comes after every one in `held`.
void Hold(std::vector<GunHeld>* held, int frame, const Has& has) {
  if (!held->empty() && held->back().frame == frame) held->pop_back();
  if (held->empty() || !(Of(held->back()) == has)) held->push_back({frame, has.weapon, has.place});
}

void AddPickedUp(Gunplay* gun, const std::vector<uint32_t>& more) {
  for (const uint32_t weapon : more) {
    if (std::find(gun->picked_up.begin(), gun->picked_up.end(), weapon) == gun->picked_up.end()) gun->picked_up.push_back(weapon);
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

// Where a take is on the timeline: from its start up to `end`, which is left out. A recording that stops while the person aims
// or fires has that at `end` itself, its last moment (`last`), unless another take begins there. A drawn walk does nothing with
// the gun: one that begins there leaves it to the take.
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
    if (!IsTake(other) || other.start <= at.from || other.start > at.end) continue;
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
  std::vector<int> reloads;
  for (int reload : gun->reloads) {
    if (reload < at.from || reload > (at.last ? at.end : at.end - 1)) {
      reloads.push_back(reload);
      continue;
    }
    out.reloads.push_back(reload - at.from);
  }
  gun->reloads = std::move(reloads);
  return out;
}

// Puts what was aimed at and fired in a take where it is now, in place of what is there. What does not fit is in its last frame.
void PutFire(Gunplay* gun, const Gunplay& taken, Stretch at) {
  const int most = at.last ? at.end : at.end - 1;
  const int frames = at.end - at.from;
  if (at.last && ((!taken.aims.empty() && taken.aims.back().until >= frames) || (!taken.shots.empty() && taken.shots.back().frame >= frames) ||
                  (!taken.reloads.empty() && taken.reloads.back() >= frames))) {
    ++at.end;
  }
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
  for (int reload : taken.reloads) {
    gun->reloads.push_back(std::min(at.from + std::max(0, reload), most));
  }
  std::sort(gun->reloads.begin(), gun->reloads.end());
  gun->reloads.erase(std::unique(gun->reloads.begin(), gun->reloads.end()), gun->reloads.end());
}

// What the gun says they have from the end of a take, or from the film's start, up to the next take. Not `own`: what
// follows from the takes and the weapon the actor was given (HeldOf).
struct Between {
  bool own = false;
  Has has;
};

struct Part {
  size_t walk = 0;   // the take
  Stretch at;
  Gunplay gun;       // counted from its start
  Between after;
};

Has FirstOf(const Gunplay& gun) { return gun.held.empty() ? Has{} : Of(gun.held.front()); }
Has LastOf(const Gunplay& gun) { return gun.held.empty() ? Has{} : Of(gun.held.back()); }

// The weapon an actor was given (Item::weapon), 0 for empty hands; none when nothing was chosen.
std::optional<uint32_t> GivenTo(const std::string& chosen) {
  if (chosen == kUnarmed) return 0;
  uint32_t weapon = 0;
  if (!CityWeapon(chosen, &weapon)) return std::nullopt;
  return weapon == kUnarmedWeapon ? 0 : weapon;
}

// An actor's gun taken apart: what each take has, and what there is outside them.
struct Parted {
  std::optional<uint32_t> given;   // in the hand outside the takes
  std::vector<Part> takes;         // in the order of their starts
  Between first;                   // before the first take, or all along without one
  std::vector<GunHeld> changes;    // within the gaps
  Gunplay rest;                    // the aims and shots of no take
};

// What is in the hand before the first take when the gun says nothing of its own for there: the weapon given, or that take's
// first one, or nothing with a drawn walk before it.
Has BeforeTakes(const Parted& gun, const std::vector<Walk>& walks) {
  if (gun.given) return Given(*gun.given);
  const int start = gun.takes.front().at.from;
  const bool walks_before = std::any_of(walks.begin(), walks.end(), [&](const Walk& walk) { return walk.start < start; });
  return walks_before ? Has{} : FirstOf(gun.takes.front().gun);
}

// What a take leaves them with where the gun says nothing of its own.
Has AfterTake(const Parted& gun, const Has& last) { return gun.given ? Given(*gun.given) : last; }

// `gun` of an actor with `walks`, taken apart. Without the actor its given weapon is what all the gaps have, when that is not what
// the takes leave.
Parted Apart(const Gunplay& gun, const std::vector<Walk>& walks, int fps, const Item* actor) {
  Parted out;
  if (actor) out.given = GivenTo(actor->weapon);
  out.rest.aims = gun.aims;
  out.rest.shots = gun.shots;
  out.rest.reloads = gun.reloads;
  out.rest.picked_up = gun.picked_up;
  out.rest.setups = gun.setups;
  // Kept with a throw before it is parted from what the hand held until then.
  for (GunShot& shot : out.rest.shots) shot.weapon = LeftTheHand(gun, shot, fps);
  const bool had = HasWeapon(gun);
  for (size_t i = 0; i < walks.size(); ++i) {
    if (!IsTake(walks[i])) continue;
    Part part;
    part.walk = i;
    part.at = StretchOf(walks, i, fps);
    // An aim of this take that ends as the next one begins is its last moment too: that one's begin there or later.
    part.at.last = part.at.last || std::any_of(gun.aims.begin(), gun.aims.end(), [&](const GunAim& aim) {
      return aim.from >= part.at.from && aim.from < part.at.end && aim.until == part.at.end;
    });
    part.gun = TakeFire(&out.rest, part.at);
    Hold(&part.gun.held, 0, had ? HasAt(gun, part.at.from) : Given(out.given.value_or(0)));
    for (const GunHeld& held : gun.held) {
      if (had && held.frame > part.at.from && held.frame < part.at.end) Hold(&part.gun.held, held.frame - part.at.from, Of(held));
    }
    out.takes.push_back(std::move(part));
  }
  std::stable_sort(out.takes.begin(), out.takes.end(), [](const Part& a, const Part& b) { return a.at.from < b.at.from; });
  if (!had) return out;

  const auto read = [&](int from, int until) {   // of a gap: what it begins with
    for (const GunHeld& held : gun.held) {
      if (held.frame > from && held.frame < until) out.changes.push_back(held);
    }
    return Between{true, HasAt(gun, from)};
  };
  constexpr int kNever = std::numeric_limits<int>::max();
  const int first = out.takes.empty() ? kNever : out.takes.front().at.from;
  if (first > 0) out.first = read(0, first);
  for (size_t i = 0; i < out.takes.size(); ++i) {
    const int until = i + 1 < out.takes.size() ? out.takes[i + 1].at.from : kNever;
    if (until > out.takes[i].at.end) out.takes[i].after = read(out.takes[i].at.end, until);
  }
  if (out.takes.empty()) return out;
  if (!actor) {
    const Has all = out.takes.back().after.has;
    bool same = all.place == kAtTheRightHand && (!out.first.own || out.first.has == all);
    bool left = !out.first.own || out.first.has == BeforeTakes(out, walks);
    for (const Part& part : out.takes) {
      same = same && (!part.after.own || part.after.has == all);
      left = left && (!part.after.own || part.after.has == LastOf(part.gun));
    }
    if (same && !left) out.given = all.weapon;
  }
  // A gap that has what follows anyway says nothing of its own.
  if (out.first.has == BeforeTakes(out, walks)) out.first.own = false;
  for (Part& part : out.takes) {
    if (part.after.has == AfterTake(out, LastOf(part.gun))) part.after.own = false;
  }
  return out;
}

// What is in the hand all along, of a gun taken apart whose takes are where they are among `walks` now: in a take what it has,
// outside them what the gun says for there, or the weapon given, or without one what the take before left in it.
std::vector<GunHeld> HeldOf(const Parted& gun, const std::vector<Walk>& walks) {
  std::vector<GunHeld> held;
  const auto change = [&](int from, int until) {
    for (const GunHeld& one : gun.changes) {
      if (one.frame > from && (one.frame < until || until < 0)) Hold(&held, one.frame, Of(one));
    }
  };
  if (gun.takes.empty()) {
    if (!gun.first.own) return held;
    Hold(&held, 0, gun.first.has);
    change(0, -1);
  } else if (const int start = gun.takes.front().at.from; start > 0) {
    Hold(&held, 0, gun.first.own ? gun.first.has : BeforeTakes(gun, walks));
    change(0, start);
  }
  for (size_t i = 0; i < gun.takes.size(); ++i) {
    const Part& part = gun.takes[i];
    if (part.at.end <= part.at.from) continue;
    Hold(&held, part.at.from, FirstOf(part.gun));
    for (const GunHeld& one : part.gun.held) {
      if (one.frame > 0 && part.at.from + one.frame < part.at.end) Hold(&held, part.at.from + one.frame, Of(one));
    }
    const int next = i + 1 < gun.takes.size() ? gun.takes[i + 1].at.from : -1;
    if (next >= 0 && next <= part.at.end) continue;
    Hold(&held, part.at.end, part.after.own ? part.after.has : AfterTake(gun, LastOf(part.gun)));
    change(part.at.end, next);
  }
  const bool any = std::any_of(held.begin(), held.end(), [](const GunHeld& one) { return one.weapon != 0; });
  return any ? held : std::vector<GunHeld>{};
}

// Whether `piece` is what is left of the take `whole` once it was cut (core/trim.h CutWalk), and then how many seconds of it are
// gone before the piece.
bool PieceOf(const Walk& whole, const Walk& piece, double* gone) {
  constexpr double kSameEnd = 1e-3;   // seconds
  constexpr float kSamePlace = 0.01f;   // metres
  if (!IsTake(whole) || !IsTake(piece) || whole.name != piece.name) return false;
  const double from = piece.cut - whole.cut, lasts = TakeSeconds(whole.take), left = TakeSeconds(piece.take);
  if (from < -kSameEnd || from + left > lasts + kSameEnd || left > lasts - kSameEnd / 2) return false;
  const auto there = [&](double seconds, const WalkPoint& at) {
    const WalkPoint was = TakeAt(whole.take, whole.take.front().place, whole.take.front().heading, seconds).position;
    return std::fabs(was[0] - at[0]) <= kSamePlace && std::fabs(was[1] - at[1]) <= kSamePlace && std::fabs(was[2] - at[2]) <= kSamePlace;
  };
  *gone = std::max(0.0, from);
  return there(from, piece.take.front().place) && there(from + left, piece.take.back().place);
}

// What a take's gun does from its frame `from` on for `frames`, counted from there. `last`: it goes on to the take's end, and has
// its last moment too.
Gunplay CutFire(const Gunplay& gun, int from, int frames, bool last) {
  Gunplay out;
  const auto has = [&](int frame) { return frame >= from && (last || frame < from + frames); };
  Hold(&out.held, 0, HasAt(gun, from));
  for (const GunHeld& held : gun.held) {
    if (held.frame > from && has(held.frame)) Hold(&out.held, held.frame - from, Of(held));
  }
  for (GunAim aim : gun.aims) {
    aim.from = std::max(aim.from, from) - from;
    aim.until = (last ? aim.until : std::min(aim.until, from + frames - 1)) - from;
    if (aim.from <= aim.until) out.aims.push_back(aim);
  }
  for (GunShot shot : gun.shots) {
    if (!has(shot.frame)) continue;
    shot.frame -= from;
    out.shots.push_back(shot);
  }
  for (const int reload : gun.reloads) {
    if (has(reload)) out.reloads.push_back(reload - from);
  }
  return out;
}

// Puts the takes of a gun taken apart, which were in `was`, where they are among `now`; one that is not there any more goes, and
// of one that was cut each piece has its own part.
// `added` is a walk of `now` that is none of them, -1 for none. Returns whether one of them begins at another frame.
bool Follow(Parted* gun, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps, int added) {
  std::vector<bool> found(now.size(), false);
  if (added >= 0) found[static_cast<size_t>(added)] = true;
  std::vector<Part> there;
  bool moved = false;
  std::vector<Part> cut;
  for (Part& part : gun->takes) {
    size_t to = 0;
    while (to < now.size() && (found[to] || !SameTake(was[part.walk], now[to]))) ++to;
    if (to == now.size()) {
      cut.push_back(std::move(part));
      continue;
    }
    found[to] = true;
    moved = moved || now[to].start != part.at.from;
    part.walk = to;
    part.at = StretchOf(now, to, fps);
    there.push_back(std::move(part));
  }
  for (const Part& whole : cut) {
    const Walk& take = was[whole.walk];
    for (size_t to = 0; to < now.size(); ++to) {
      double gone = 0;
      if (found[to] || !PieceOf(take, now[to], &gone)) continue;
      found[to] = moved = true;
      const bool last = gone + TakeSeconds(now[to].take) > TakeSeconds(take.take) - 1e-3;
      Part& piece = there.emplace_back();
      piece.walk = to;
      piece.at = StretchOf(now, to, fps);
      piece.gun = CutFire(whole.gun, static_cast<int>(std::lround(gone * std::max(1, fps))), TakeFrames(now[to], fps), last);
      if (last) piece.after = whole.after;
    }
  }
  std::stable_sort(there.begin(), there.end(), [](const Part& a, const Part& b) { return a.at.from < b.at.from; });
  gun->takes = std::move(there);
  return moved;
}

// All of a gun taken apart, its takes where they are among `walks` now.
Gunplay Together(const Parted& gun, const std::vector<Walk>& walks) {
  Gunplay out = gun.rest;
  for (const Part& part : gun.takes) PutFire(&out, part.gun, part.at);
  out.held = HeldOf(gun, walks);
  return out;
}

// An actor given nothing has its hands empty for a performance it was to do before its first take.
void FreeHandsForPerformances(Parted* gun, const Item& actor) {
  if (gun->given || gun->takes.empty()) return;
  const int start = gun->takes.front().at.from;
  if (std::any_of(actor.clips.begin(), actor.clips.end(), [&](const Clip& clip) { return clip.start < start; })) gun->first = {true, Has{}};
}

// Whether all `gun` does is hold the weapon the actor was given.
bool OnlyGiven(const Gunplay& gun, std::optional<uint32_t> given) {
  return given && gun.aims.empty() && gun.shots.empty() && gun.reloads.empty() &&
         std::all_of(gun.held.begin(), gun.held.end(), [&](const GunHeld& held) { return Of(held) == Given(*given); });
}

// What an actor holds once it has the weapon `chosen`: outside its takes that one.
std::vector<GunHeld> HeldWhenGiven(const Item& actor, const std::string& chosen, int fps) {
  if (!HasWeapon(actor.gun)) return actor.gun.held;
  const std::optional<uint32_t> given = GivenTo(chosen);
  Parted gun = Apart(actor.gun, actor.walks, fps, &actor);
  gun.given = given;
  const bool fires = !gun.rest.aims.empty() || !gun.rest.shots.empty();
  if (gun.takes.empty() && fires && !given) return actor.gun.held;   // it goes on firing with what it had
  gun.changes.clear();
  gun.first = {gun.takes.empty() && fires, Given(given.value_or(0))};
  for (Part& part : gun.takes) part.after.own = false;
  FreeHandsForPerformances(&gun, actor);
  return HeldOf(gun, actor.walks);
}

}  // namespace

void CarryGun(Gunplay* gun, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps, const Item* actor) {
  if (gun->empty() || std::none_of(was.begin(), was.end(), IsTake)) return;
  const Gunplay before = *gun;
  Parted parts = Apart(before, was, fps, actor);
  const size_t had = parts.takes.size();
  const bool moved = Follow(&parts, was, now, fps, -1);
  const bool gone = parts.takes.size() < had;
  if (!moved && !gone) {
    if (HasWeapon(before)) gun->held = HeldOf(parts, now);   // a walk was drawn or removed before them
    return;
  }
  if (parts.takes.empty()) {
    // Aims and shots of no take keep the weapon they are fired with; without any, the weapon given counts (Item::weapon).
    const std::vector<GunAim>& aims = parts.rest.aims;
    const std::vector<GunShot>& shots = parts.rest.shots;
    parts.first.own = HasWeapon(before) && (!aims.empty() || !shots.empty());
    if (parts.first.own) {
      const int fires = std::min(aims.empty() ? shots.front().frame : aims.front().from, shots.empty() ? aims.front().from : shots.front().frame);
      parts.first.has = HasAt(before, fires);
      parts.changes.erase(std::remove_if(parts.changes.begin(), parts.changes.end(), [&](const GunHeld& held) { return held.frame <= fires; }),
                          parts.changes.end());
    }
  }
  *gun = Together(parts, now);
  if (gone && OnlyGiven(*gun, parts.given)) gun->held.clear();
}

int PlaceTake(Item* actor, Walk take, const Gunplay& gun, int fps, const GaitTable& gaits, const WalkRestart* restart) {
  const std::vector<Walk> was = actor->walks;
  const int index = PlaceWalk(&actor->walks, std::move(take), MarkOf(*actor), MarkHeading(*actor), fps, gaits, restart);
  const bool had = HasWeapon(actor->gun), brings = HasWeapon(gun);
  Parted parts = Apart(actor->gun, was, fps, actor);
  Follow(&parts, was, actor->walks, fps, index);
  Part part;
  part.walk = static_cast<size_t>(index);
  part.at = StretchOf(actor->walks, part.walk, fps);
  part.at.last = false;
  part.gun = gun;
  if (!brings) part.gun.held.clear();
  // After it the hand has what the gun says for there, when it says something of its own.
  const auto next = std::find_if(parts.takes.begin(), parts.takes.end(), [&](const Part& other) { return other.at.from > part.at.from; });
  part.after = next == parts.takes.begin() ? parts.first : std::prev(next)->after;
  for (const GunHeld& held : parts.changes) {
    if (held.frame <= part.at.end && (next == parts.takes.begin() || held.frame > std::prev(next)->at.end)) part.after = {true, Of(held)};
  }
  parts.takes.insert(next, std::move(part));
  if (!had) FreeHandsForPerformances(&parts, *actor);
  actor->gun = Together(parts, actor->walks);
  AddPickedUp(&actor->gun, gun.picked_up);
  for (const GunSetup& has : gun.setups) {
    HasSetup(&actor->gun, has.weapon, has.setup);
    HasTint(&actor->gun, has.weapon, has.tint);
  }
  if (!had && !brings) actor->gun.held.clear();
  return index;
}

void GiveWeapon(Item* actor, const std::string& weapon, int fps) {
  actor->gun.held = HeldWhenGiven(*actor, weapon, fps);
  actor->weapon = weapon;
}

bool WouldGive(const Item& actor, const std::string& weapon, int fps) {
  if (!SameWeapon(actor.weapon, weapon)) return true;
  const std::vector<GunHeld> held = HeldWhenGiven(actor, weapon, fps);
  return !std::equal(held.begin(), held.end(), actor.gun.held.begin(), actor.gun.held.end(),
                     [](const GunHeld& a, const GunHeld& b) { return a.frame == b.frame && Of(a) == Of(b); });
}

int ShiftWithGun(Item* actor, int delta, int fps) {
  if (actor->gun.empty()) return ShiftPerformances(actor, delta, fps);
  Gunplay& gun = actor->gun;
  Parted parts = Apart(gun, actor->walks, fps, actor);
  // What the gun does stops at the film's start as well, and what it says of its own for before the takes keeps a frame there.
  int room = std::numeric_limits<int>::max();
  if (!gun.aims.empty()) room = std::min(room, gun.aims.front().from);
  if (!gun.shots.empty()) room = std::min(room, gun.shots.front().frame);
  if (!gun.reloads.empty()) room = std::min(room, gun.reloads.front());
  if (!parts.changes.empty()) room = std::min(room, parts.changes.front().frame - 1);
  if (parts.first.own && !parts.takes.empty()) room = std::min(room, parts.takes.front().at.from - 1);
  const int moved = ShiftPerformances(actor, std::max(delta, -room), fps);
  if (moved == 0) return 0;
  for (GunAim& aim : gun.aims) {
    aim.from += moved;
    aim.until += moved;
  }
  for (GunShot& shot : gun.shots) shot.frame += moved;
  for (int& reload : gun.reloads) reload += moved;
  for (GunHeld& held : parts.changes) held.frame += moved;
  for (Part& part : parts.takes) {
    part.at.from += moved;
    part.at.end += moved;
  }
  if (HasWeapon(gun)) gun.held = HeldOf(parts, actor->walks);
  return moved;
}

void TrimGun(Item* actor, const std::vector<Walk>& was, int first, int end, int fps) {
  Gunplay& gun = actor->gun;
  if (gun.empty()) return;
  const Gunplay before = gun;
  const Parted parts = Apart(before, was, fps, actor);
  gun = {};
  gun.picked_up = before.picked_up;
  gun.setups = before.setups;
  if (!before.held.empty()) Hold(&gun.held, 0, HasAt(before, first));
  for (const GunHeld& held : before.held) {
    if (held.frame > first && held.frame < end) Hold(&gun.held, held.frame - first, Of(held));
  }
  // A take cut at `end` leaves in the hand what it left there before.
  for (const Part& part : parts.takes) {
    if (!HasWeapon(before) || part.at.from >= end || part.at.end < end || part.at.end <= first) continue;
    for (size_t i = 0; i < actor->walks.size(); ++i) {
      if (!IsTake(actor->walks[i]) || actor->walks[i].start != std::max(part.at.from, first) - first) continue;
      Hold(&gun.held, StretchOf(actor->walks, i, fps).end, part.after.own ? part.after.has : AfterTake(parts, HasAt(before, end - 1)));
    }
  }
  // The last moment of a take that ends at `first` goes with it.
  const bool ended = std::any_of(parts.takes.begin(), parts.takes.end(), [&](const Part& part) { return part.at.last && part.at.end == first; });
  for (GunAim aim : before.aims) {
    if (ended && aim.until == first) continue;
    aim.from = std::max(aim.from, first) - first;
    aim.until = std::min(aim.until, end - 1) - first;
    if (aim.from <= aim.until) gun.aims.push_back(aim);
  }
  for (GunShot shot : before.shots) {
    if (shot.frame < first || shot.frame >= end || (ended && shot.frame == first)) continue;
    shot.weapon = LeftTheHand(before, shot, fps);   // what the hand held just before may be cut away
    shot.frame -= first;
    gun.shots.push_back(shot);
  }
  for (const int frame : before.reloads) {
    if (frame < first || frame >= end || (ended && frame == first)) continue;
    gun.reloads.push_back(frame - first);
  }
  const auto takes = std::count_if(actor->walks.begin(), actor->walks.end(), IsTake);
  if (static_cast<size_t>(takes) < parts.takes.size() && OnlyGiven(gun, parts.given)) gun.held.clear();
}

void GunToFrameRate(Gunplay* gun, const std::vector<Walk>& was, const std::vector<Walk>& now, int from_fps, int to_fps) {
  // A take's block is as long as its seconds take at each rate: its frames stay within it, and what is at its end stays there.
  const auto to = [&](int frame) {
    int out = static_cast<int>(std::lround(static_cast<double>(frame) * to_fps / from_fps));
    for (size_t i = 0; i < was.size(); ++i) {
      if (!IsTake(was[i]) || frame < was[i].start) continue;
      const Stretch old = StretchOf(was, i, from_fps), at = StretchOf(now, i, to_fps);
      if (frame < old.end) return std::clamp(out, at.from, std::max(at.from, at.end - 1));
      out = frame == old.end ? at.end : std::max(out, at.end);
    }
    return out;
  };
  std::vector<GunHeld> held;
  for (const GunHeld& one : gun->held) Hold(&held, to(one.frame), Of(one));
  gun->held = std::move(held);
  for (GunAim& aim : gun->aims) {
    const int end = to(aim.until + 1);   // where the next stretch of a long aim begins
    aim.from = to(aim.from);
    aim.until = std::max(aim.from, end - 1);
  }
  for (GunShot& shot : gun->shots) shot.frame = to(shot.frame);
  for (int& frame : gun->reloads) frame = to(frame);
}

}  // namespace gta6d
