#include "core/dress_times.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include "core/first_look.h"
#include "core/ride.h"
#include "core/take_marks.h"
#include "core/walk_plan.h"

namespace gta6d {
namespace {

bool HasSet(const Item& actor, int set) { return set >= 0 && static_cast<size_t>(set) <= actor.dress_sets.size(); }

// Further in it than a frame from either end.
bool InARide(const Item& actor, double frame) {
  const std::vector<Ride> rides = RidesOf(actor);
  return std::any_of(rides.begin(), rides.end(), [&](const Ride& ride) { return frame > ride.from + 1 && (ride.until < 0 || frame < ride.until - 1); });
}

// What they have on from the film's start, the first of the list.
bool FromTheStart(const std::vector<DressTime>& times, size_t i) { return i == 0 && times[i].frame == 0 && !times[i].walks; }
// Whether the change keeps its frame while the walks go elsewhere.
bool Stays(const Item& actor, size_t i) {
  return FromTheStart(actor.dress_at, i) || (!actor.dress_at[i].walks && InARide(actor, actor.dress_at[i].frame));
}

// One that was moved to before the film's start comes after what was on from there: it counts from there on.
void InOrder(std::vector<DressTime>* times) {
  if (times->empty()) return;
  std::stable_sort(times->begin() + (FromTheStart(*times, 0) ? 1 : 0), times->end(),
                   [](const DressTime& a, const DressTime& b) { return a.frame < b.frame; });
}

void PutOn(Item* actor, const DressSet& set) {
  actor->outfit = set.outfit;
  actor->outfit_given = set.outfit_given;
  actor->dress = set.dress;
  actor->undress = set.undress;
  actor->dress_parts = set.dress_parts;
}

}  // namespace

int DressSetAt(const Item& actor, double frame) {
  for (size_t i = actor.dress_at.size(); i-- > 0;) {
    if (actor.dress_at[i].frame <= frame && HasSet(actor, actor.dress_at[i].set)) return actor.dress_at[i].set;
  }
  return 0;
}

std::vector<DressTime> DressTimesOf(const Item& actor) {
  std::vector<DressTime> times;
  for (const DressTime& at : actor.dress_at) {
    if (!std::isfinite(at.frame) || !HasSet(actor, at.set)) continue;
    times.push_back(at);
    times.back().frame = std::max(0.0, at.frame);
  }
  std::stable_sort(times.begin(), times.end(), [](const DressTime& a, const DressTime& b) { return a.frame < b.frame; });
  std::vector<DressTime> out;
  for (size_t i = 0; i < times.size(); ++i) {
    if (i + 1 < times.size() && times[i + 1].frame == times[i].frame) continue;   // the last of one frame counts
    if (times[i].set != (out.empty() ? 0 : out.back().set)) out.push_back(times[i]);
  }
  return out;
}

void SettleDress(Item* actor, double end) {
  if (actor->kind != ItemKind::Actor || actor->custom) ForgetDress(actor);
  if (actor->dress_at.empty() && actor->dress_sets.empty()) return;
  std::vector<DressTime> times = DressTimesOf(*actor);
  times.erase(std::remove_if(times.begin(), times.end(), [&](const DressTime& at) { return at.frame >= end; }), times.end());
  std::vector<double> worn(actor->dress_sets.size() + 1, 0.0);
  for (size_t i = 0; i <= times.size(); ++i) {
    const double from = i == 0 ? 0 : times[i - 1].frame, until = i < times.size() ? times[i].frame : end;
    worn[static_cast<size_t>(i == 0 ? 0 : times[i - 1].set)] += until - from;
  }
  // The item's own clothes are always some that are worn.
  const size_t own = worn[0] > 0 ? 0 : static_cast<size_t>(std::max_element(worn.begin(), worn.end()) - worn.begin());
  std::vector<int> number(worn.size(), 0);
  std::vector<DressSet> kept;
  for (size_t set = 1; set < worn.size(); ++set) {
    if (set == own || !(worn[set] > 0)) continue;
    kept.push_back(actor->dress_sets[set - 1]);
    number[set] = static_cast<int>(kept.size());
  }
  if (own > 0) PutOn(actor, actor->dress_sets[own - 1]);
  for (DressTime& at : times) at.set = number[static_cast<size_t>(at.set)];
  actor->dress_sets = std::move(kept);
  actor->dress_at = std::move(times);
  actor->dress_at = DressTimesOf(*actor);   // now that one of them may be the item's own
}

void ForgetDress(Item* actor) {
  actor->dress_sets.clear();
  actor->dress_at.clear();
}

void ShiftDress(Item* actor, int by) {
  std::vector<DressTime> times = actor->dress_at;
  for (size_t i = 0; i < times.size(); ++i) {
    if (Stays(*actor, i)) continue;
    times[i].frame += by;
    times[i].walks = true;
  }
  InOrder(&times);
  actor->dress_at = std::move(times);
}

void CarryDress(Item* actor, const std::vector<Walk>& now, int fps) {
  if (actor->dress_at.empty()) return;
  // Each in whole frames: where the takes begin, then the changes, those beside the beginning of a take on it.
  std::vector<int> frames;
  for (const Walk& walk : actor->walks) {
    if (IsTake(walk)) frames.push_back(walk.start);
  }
  const size_t takes = frames.size();
  for (const DressTime& at : actor->dress_at) {
    int whole = static_cast<int>(std::floor(at.frame));
    for (size_t i = 0; i < takes; ++i) {
      if (std::fabs(at.frame - frames[i]) <= 1) whole = frames[i];
    }
    frames.push_back(whole);
  }
  const std::vector<int> there = CarryFrames(frames, actor->walks, now, fps);
  const auto in_a_take = [&](int frame) {
    return std::any_of(actor->walks.begin(), actor->walks.end(), [&](const Walk& walk) {
      return IsTake(walk) && frame >= walk.start && frame <= walk.start + TakeSeconds(walk.take) * fps + 1;
    });
  };
  std::vector<DressTime> times;
  for (size_t i = 0; i < actor->dress_at.size(); ++i) {
    DressTime at = actor->dress_at[i];
    const int was = frames[takes + i], is = there[takes + i];
    // In a take that is not there any more it stays where it was. In a gap a take lies over now it is no change any more.
    if (is == kFrameGone && !Stays(*actor, i) && !in_a_take(was)) continue;
    if (is != kFrameGone && is != was && !Stays(*actor, i)) {
      at.frame += is - was;
      at.walks = true;
    }
    times.push_back(at);
  }
  InOrder(&times);
  // One that comes after another now has on what it had on, not what that one ends in.
  Item then;
  then.dress_sets = actor->dress_sets;
  then.dress_at = std::move(times);
  std::vector<std::pair<int, int>> begins;   // where a take begins now, and in what
  for (size_t i = 0; i < takes; ++i) {
    if (there[i] != kFrameGone) begins.push_back({there[i], DressSetAt(*actor, frames[i])});
  }
  std::sort(begins.begin(), begins.end());
  for (const auto& [start, set] : begins) {
    if (DressSetAt(then, start) == set) continue;
    then.dress_at.push_back({static_cast<double>(start), set, true});
    InOrder(&then.dress_at);
  }
  actor->dress_at = std::move(then.dress_at);
}

void TrimDress(Item* actor, int first, int end) {
  if (actor->dress_at.empty()) return;
  std::vector<DressTime> kept = {{0, DressSetAt(*actor, first), false}};
  for (DressTime at : DressTimesOf(*actor)) {
    if (at.frame <= first || at.frame >= end) continue;
    at.frame -= first;
    kept.push_back(at);
  }
  actor->dress_at = std::move(kept);
  SettleDress(actor, end - first);
}

void DressToFrameRate(Item* actor, int from_fps, int to_fps) {
  for (DressTime& at : actor->dress_at) at.frame = at.frame * to_fps / from_fps;
}

void OneDressOver(Item* actor, double from, double until, int before, int after) {
  std::vector<DressTime> times, later;
  for (size_t i = 0; i < actor->dress_at.size(); ++i) {
    const DressTime& at = actor->dress_at[i];
    if (at.frame < from || FromTheStart(actor->dress_at, i)) times.push_back(at);
    else if (at.frame > until) later.push_back(at);
  }
  const auto wear = [&](double frame, int set) {
    if ((times.empty() ? 0 : times.back().set) != set) times.push_back({frame, set, true});
  };
  wear(from, before);
  wear(until, after);
  times.insert(times.end(), later.begin(), later.end());
  actor->dress_at = std::move(times);
}

void DressTheTake(Item* actor, const std::vector<Walk>& was, int index, int fps) {
  if (actor->dress_at.empty() || index < 0 || static_cast<size_t>(index) >= actor->walks.size()) return;
  const Walk& take = actor->walks[static_cast<size_t>(index)];
  const double from = take.start, until = from + std::max(1.0, std::ceil(TakeSeconds(take.take) * fps - 1e-9));
  const int before = DressSetAt(*actor, from);
  Item then;   // as it was, for the others that were pushed along
  then.kind = ItemKind::Actor;
  then.walks = was;
  then.rides = actor->rides;
  then.rides_from = actor->rides_from;
  then.rides_until = actor->rides_until;
  then.later_rides = actor->later_rides;
  then.dress_sets = actor->dress_sets;
  then.dress_at = actor->dress_at;
  CarryDress(&then, actor->walks, fps);
  actor->dress_at = std::move(then.dress_at);
  OneDressOver(actor, from, until, before, DressSetAt(*actor, until));
  SettleDress(actor);
}

void EachDress(Item* actor, const std::function<void(Item*)>& change) {
  change(actor);
  for (DressSet& set : actor->dress_sets) {
    Item one;
    one.kind = actor->kind;
    one.id = actor->id;
    one.kit = actor->kit;
    one.custom = actor->custom;
    PutOn(&one, set);
    change(&one);
    set.outfit = one.outfit;
    set.outfit_given = one.outfit_given;
    set.dress = std::move(one.dress);
    set.undress = std::move(one.undress);
    set.dress_parts = std::move(one.dress_parts);
  }
}

void WearChanges(Item* actor, const std::vector<DressSet>& sets, const std::vector<DressTime>& times, int fps, double start) {
  ForgetDress(actor);
  if (actor->custom) return;
  actor->dress_sets = sets;
  for (DressSet& set : actor->dress_sets) {
    if (!LookChosen(*actor) && set.outfit > 0) {
      set.outfit_given = set.outfit;
    } else {
      set.outfit = actor->outfit;
      set.outfit_given = actor->outfit_given;
    }
  }
  for (const DressTime& at : times) actor->dress_at.push_back({at.frame < start ? 0 : at.frame * fps, at.set, false});
  SettleDress(actor);
}

}  // namespace gta6d
