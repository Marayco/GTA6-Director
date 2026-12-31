#include "core/dress_times.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <utility>

#include "core/first_look.h"
#include "core/ride.h"
#include "core/take_marks.h"
#include "core/walk_plan.h"

namespace gta6d {
namespace {

constexpr double kBeforeAll = std::numeric_limits<double>::lowest();   // from the film's start, however far the rest is moved
constexpr double kOfTheRide = 2;   // frames before a ride

// The frames of a take or of a ride; `until` is left out.
struct Span {
  double from = 0, until = 0;
  bool Has(double frame) const { return frame >= from && frame < until; }
  // No more than so many frames before it, or in the first after it.
  bool Before(double frame, double frames) const { return frame >= from - frames && frame < from; }
  bool JustAfter(double frame) const { return frame >= until && frame < until + 1; }
};
const Span* SpanAt(const std::vector<Span>& spans, double frame) {
  const auto at = std::find_if(spans.begin(), spans.end(), [&](const Span& span) { return span.Has(frame); });
  return at == spans.end() ? nullptr : &*at;
}

std::vector<Span> RideSpans(const Item& actor) {
  std::vector<Span> spans;
  for (const Ride& ride : RidesOf(actor)) {
    spans.push_back({static_cast<double>(ride.from), ride.until < 0 ? std::numeric_limits<double>::infinity() : static_cast<double>(ride.until)});
  }
  return spans;
}
// Of the takes among `walks`, in their order, each up to where another one begins in it.
std::vector<Span> TakeSpans(const std::vector<Walk>& walks, int fps) {
  std::vector<Span> spans;
  for (const Walk& walk : walks) {
    if (!IsTake(walk)) continue;
    Span take{static_cast<double>(walk.start), walk.start + std::max(1.0, std::ceil(TakeSeconds(walk.take) * fps - 1e-9))};
    for (const Walk& other : walks) {
      if (IsTake(other) && other.start > walk.start) take.until = std::min(take.until, static_cast<double>(other.start));
    }
    spans.push_back(take);
  }
  return spans;
}

// `times` as they count, of an actor with so many further sets.
std::vector<DressTime> InOrder(const std::vector<DressTime>& times, size_t sets) {
  std::vector<DressTime> all, out;
  for (const DressTime& at : times) {
    if (std::isfinite(at.frame) && at.set >= 0 && static_cast<size_t>(at.set) <= sets) all.push_back({std::max(0.0, at.frame), at.set});
  }
  std::stable_sort(all.begin(), all.end(), [](const DressTime& a, const DressTime& b) { return a.frame < b.frame; });
  for (size_t i = 0; i < all.size(); ++i) {
    if (i + 1 < all.size() && all[i + 1].frame == all[i].frame) continue;   // the last of one frame counts
    if (all[i].set != (out.empty() ? 0 : out.back().set)) out.push_back(all[i]);
  }
  return out;
}
int SetIn(const std::vector<DressTime>& times, double frame) {
  int set = 0;
  for (const DressTime& at : times) {
    if (at.frame <= frame) set = at.set;
  }
  return set;
}

// The changes `times` with what each belongs to. A take and a ride say what they begin in, so that nothing before them does.
std::vector<DressTied> Tied(const std::vector<DressTime>& times, const std::vector<Span>& takes, const std::vector<Span>& rides) {
  std::vector<DressTied> out;
  if (!times.empty() && times.front().frame == 0) out.push_back({kBeforeAll, times.front().set, DressTie::Start});
  for (const Span& take : takes) out.push_back({take.from, SetIn(times, take.from), DressTie::Take});
  for (const Span& ride : rides) out.push_back({ride.from, SetIn(times, ride.from), DressTie::Ride});
  for (const DressTime& at : times) {
    const auto before = [&](const std::vector<Span>& spans, double frames) {
      return std::any_of(spans.begin(), spans.end(), [&](const Span& span) { return span.Before(at.frame, frames); });
    };
    const bool in_a_take = SpanAt(takes, at.frame) != nullptr;
    DressTie to = DressTie::Between;
    if (before(rides, kOfTheRide)) to = DressTie::Ride;
    else if (!in_a_take && before(takes, 1)) to = DressTie::BeforeTake;   // also from the ride's last frame
    else if (SpanAt(rides, at.frame)) to = DressTie::Ride;
    else if (in_a_take) to = DressTie::Take;
    else if (std::any_of(takes.begin(), takes.end(), [&](const Span& take) { return take.JustAfter(at.frame); })) to = DressTie::AfterTake;
    else if (at.frame == 0) continue;   // DressTie::Start
    out.push_back({at.frame, at.set, to});
  }
  return out;
}

// What of them is seen with the takes and the rides where they are.
std::vector<DressTime> Seen(std::vector<DressTied> tied, const std::vector<Span>& takes, const std::vector<Span>& rides, size_t sets) {
  const auto in_order = [&] {
    std::stable_sort(tied.begin(), tied.end(), [](const DressTied& a, const DressTied& b) {
      return a.frame != b.frame ? a.frame < b.frame : a.to < b.to;
    });
  };
  in_order();
  // Out of a ride in the middle of a take.
  std::vector<DressTied> out_of_it;
  for (const Span& ride : rides) {
    const Span* take = SpanAt(takes, ride.until);
    if (!take || SpanAt(rides, ride.until)) continue;
    DressTied at{ride.until, 0, DressTie::Take};
    for (const DressTied& one : tied) {
      if (one.to == DressTie::Take && one.frame >= take->from && one.frame <= ride.until) at.set = one.set;
    }
    out_of_it.push_back(at);
  }
  tied.insert(tied.end(), out_of_it.begin(), out_of_it.end());
  in_order();
  std::vector<DressTime> seen;
  for (const DressTied& at : tied) {
    const Span* ride = SpanAt(rides, at.frame);
    bool hidden = ride != nullptr;
    if (at.to == DressTie::Start || at.to == DressTie::Ride) hidden = false;
    else if (at.to == DressTie::BeforeTake) hidden = SpanAt(takes, at.frame) || (ride && at.frame < ride->until - 1);
    else if (at.to != DressTie::Take) hidden = ride || SpanAt(takes, at.frame);
    if (!hidden) seen.push_back({at.frame, at.set});
  }
  return InOrder(seen, sets);
}

// What the actor's changes belong to: as it was found before, unless something else has changed the clothes, the walks or the rides.
std::vector<DressTied> TiedOf(const Item& actor, const std::vector<Span>& takes, const std::vector<Span>& rides) {
  const std::vector<DressTime> times = DressTimesOf(actor);
  const std::vector<DressTied>& tied = actor.dress_tied;
  const auto begin = [&](const std::vector<Span>& spans, DressTie to) {
    return std::all_of(spans.begin(), spans.end(), [&](const Span& span) {
      return std::any_of(tied.begin(), tied.end(), [&](const DressTied& at) { return at.to == to && at.frame == span.from; });
    });
  };
  const auto there = [&](const DressTied& at) {
    if (at.to == DressTie::Take) return SpanAt(takes, at.frame) != nullptr;
    return at.to != DressTie::Ride ||
           std::any_of(rides.begin(), rides.end(), [&](const Span& ride) { return ride.Has(at.frame) || ride.Before(at.frame, kOfTheRide); });
  };
  if (!tied.empty() && begin(takes, DressTie::Take) && begin(rides, DressTie::Ride) && std::all_of(tied.begin(), tied.end(), there)) {
    const std::vector<DressTime> seen = Seen(tied, takes, rides, actor.dress_sets.size());
    const auto same = [](const DressTime& a, const DressTime& b) { return a.frame == b.frame && a.set == b.set; };
    if (std::equal(seen.begin(), seen.end(), times.begin(), times.end(), same)) return tied;
  }
  return Tied(times, takes, rides);
}

// The same with the actor's walks, which are `was`, as they are `now`.
std::vector<DressTied> Carried(const Item& actor, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps) {
  const std::vector<Span> takes = TakeSpans(was, fps), new_takes = TakeSpans(now, fps);
  std::vector<int> starts;
  for (const Span& take : takes) starts.push_back(static_cast<int>(take.from));
  const std::vector<int> there = CarryFrames(starts, was, now, fps);
  std::vector<DressTied> out;
  for (DressTied at : TiedOf(actor, takes, RideSpans(actor))) {
    const auto its = std::find_if(takes.begin(), takes.end(), [&](const Span& take) {
      if (at.to == DressTie::BeforeTake) return take.Before(at.frame, 1);
      if (at.to == DressTie::AfterTake) return take.JustAfter(at.frame);
      return at.to == DressTie::Take && take.Has(at.frame);
    });
    if (its != takes.end()) {
      const int start = there[static_cast<size_t>(its - takes.begin())];
      const auto is = std::find_if(new_takes.begin(), new_takes.end(), [&](const Span& take) { return take.from == start; });
      if (is == new_takes.end()) at.to = DressTie::Between;   // of a take that is not there any more it stays where it was
      else at.frame += at.to == DressTie::AfterTake ? is->until - its->until : is->from - its->from;
      if (at.to == DressTie::Take && at.frame >= is->until) continue;
    }
    out.push_back(at);
  }
  // A take that was not there has what they had on in its frames.
  const std::vector<DressTime> times = DressTimesOf(actor);
  for (const Span& take : new_takes) {
    if (std::find(there.begin(), there.end(), static_cast<int>(take.from)) != there.end()) continue;
    out.push_back({take.from, SetIn(times, take.from), DressTie::Take});
    for (const DressTime& at : times) {
      if (take.Has(at.frame)) out.push_back({at.frame, at.set, DressTie::Take});
    }
  }
  return out;
}

void PutOn(Item* actor, std::vector<DressTied> tied, const std::vector<Span>& takes) {
  actor->dress_at = Seen(tied, takes, RideSpans(*actor), actor->dress_sets.size());
  actor->dress_tied = std::move(tied);
}
void PutOn(Item* actor, const DressSet& set) {
  actor->outfit = set.outfit;
  actor->outfit_given = set.outfit_given;
  actor->dress = set.dress;
  actor->undress = set.undress;
  actor->dress_parts = set.dress_parts;
}

constexpr double kEver = std::numeric_limits<double>::infinity();
constexpr int kFurtherBodies = 1 << 30;   // their numbers begin here
constexpr double kAtTheRide = 1;          // frames from a ride's beginning or end

// The frame of a change as the bodies have it.
double WholeInARide(double frame, const std::vector<Span>& rides) {
  double best = kAtTheRide, at = frame;
  for (const Span& ride : rides) {
    for (const double edge : {ride.from, ride.until}) {
      const double off = std::fabs(edge - frame);
      if (off < best || (off == best && at == frame)) {
        best = off;
        at = edge;
      }
    }
  }
  return at == frame && SpanAt(rides, frame) ? std::round(frame) : at;
}

bool HasIt(const std::vector<DressStretch>& seen, double frame) {
  return std::any_of(seen.begin(), seen.end(), [&](const DressStretch& one) { return one.Has(frame); });
}

// What the body for the set goes by that is seen in those stretches.
Item PartOfIt(const Item& actor, int set, int number, const std::vector<DressStretch>& seen) {
  Item item = actor;
  item.id = number;
  if (set > 0) PutOn(&item, actor.dress_sets[static_cast<size_t>(set - 1)]);
  ForgetDress(&item);
  std::vector<Ride> rides;
  for (const Ride& ride : RidesOf(actor)) {
    for (const DressStretch& one : seen) {
      const double from = std::max<double>(ride.from, std::ceil(one.from));
      const double until = std::min(ride.until < 0 ? kEver : ride.until, std::ceil(one.until));
      if (from >= until) continue;
      rides.push_back(ride);
      rides.back().from = static_cast<int>(from);
      rides.back().until = until == kEver ? -1 : static_cast<int>(until);
    }
  }
  item.rides = 0;
  item.later_rides = std::move(rides);
  SettleRides(&item);
  item.seat_body = actor.seat_body;   // its seconds count from the film's first ride
  item.seat_body_at = actor.seat_body_at;
  const auto drop = [](auto* list, auto&& goes) { list->erase(std::remove_if(list->begin(), list->end(), goes), list->end()); };
  drop(&item.gun.shots, [&](const GunShot& shot) { return !HasIt(seen, shot.frame); });
  drop(&item.gun.reloads, [&](int frame) { return !HasIt(seen, frame); });
  drop(&item.gun.aims, [&](const GunAim& aim) {
    return std::none_of(seen.begin(), seen.end(), [&](const DressStretch& one) { return aim.from < one.until && aim.until >= one.from; });
  });
  if (item.dies_at >= 0 && !HasIt(seen, item.dies_at)) {
    item.dies_at = -1;
    item.killed_by = 0;
  }
  return item;
}

// One set all along, also where nothing is seen of another.
bool NeverChanges(const Item& actor) { return actor.dress_at.empty() && actor.dress_tied.empty(); }
// Whether an actor may be played by several bodies.
bool MayChange(const Item& actor) { return actor.kind == ItemKind::Actor && !actor.custom && actor.perch == 0 && !actor.dress_at.empty(); }
// Whether an item has a number the further bodies would have.
bool TakenNumbers(const Shot& shot) {
  return std::any_of(shot.items.begin(), shot.items.end(), [](const Item& item) { return item.id >= kFurtherBodies; });
}

}  // namespace

int DressSetAt(const Item& actor, double frame) {
  for (size_t i = actor.dress_at.size(); i-- > 0;) {
    const DressTime& at = actor.dress_at[i];
    if (at.frame <= frame && at.set >= 0 && static_cast<size_t>(at.set) <= actor.dress_sets.size()) return at.set;
  }
  return 0;
}

std::vector<DressTime> DressTimesOf(const Item& actor) { return InOrder(actor.dress_at, actor.dress_sets.size()); }

void SettleDress(Item* actor, double length, double end) {
  if (actor->kind != ItemKind::Actor || actor->custom) ForgetDress(actor);
  if (NeverChanges(*actor) && actor->dress_sets.empty()) return;
  std::vector<DressTime> times = DressTimesOf(*actor);
  times.erase(std::remove_if(times.begin(), times.end(), [&](const DressTime& at) { return at.frame >= end; }), times.end());
  length = std::max(length, 1.0);
  const size_t sets = actor->dress_sets.size() + 1;
  std::vector<bool> on(sets, false);
  std::vector<double> worn(sets, 0.0);
  on[0] = times.empty() || times.front().frame > 0;
  for (size_t i = 0; i <= times.size(); ++i) {
    const size_t set = static_cast<size_t>(i == 0 ? 0 : times[i - 1].set);
    const double from = i == 0 ? 0 : times[i - 1].frame, until = i < times.size() ? std::min(times[i].frame, length) : length;
    on[set] = on[set] || i > 0;
    worn[set] += std::max(0.0, until - from);
  }
  // The item's own clothes are always some that are worn.
  const size_t own = on[0] ? 0 : static_cast<size_t>(std::max_element(worn.begin(), worn.end()) - worn.begin());
  std::vector<int> number(sets, 0);
  std::vector<DressSet> kept;
  for (size_t set = 1; set < sets; ++set) {
    if (set == own || !on[set]) continue;
    kept.push_back(actor->dress_sets[set - 1]);
    number[set] = static_cast<int>(kept.size());
  }
  if (own > 0) PutOn(actor, actor->dress_sets[own - 1]);
  for (DressTime& at : times) at.set = number[static_cast<size_t>(at.set)];
  actor->dress_sets = std::move(kept);
  actor->dress_at = InOrder(times, actor->dress_sets.size());   // now that one of them may be the item's own
  actor->dress_tied.clear();
}

void ForgetDress(Item* actor) {
  actor->dress_sets.clear();
  actor->dress_at.clear();
  actor->dress_tied.clear();
}

void JoinSameDress(Item* actor) {
  const auto alike = [](const auto& a, const auto& b) { return a.size() == b.size() && std::is_permutation(a.begin(), a.end(), b.begin()); };
  std::vector<DressSet> sets = {ClothesOf(*actor)};
  sets.insert(sets.end(), actor->dress_sets.begin(), actor->dress_sets.end());
  for (DressTime& at : actor->dress_at) {
    if (at.set <= 0 || static_cast<size_t>(at.set) >= sets.size()) continue;
    const DressSet& set = sets[static_cast<size_t>(at.set)];
    const auto first = std::find_if(sets.begin(), sets.end(), [&](const DressSet& one) {
      return one.outfit == set.outfit && one.outfit_given == set.outfit_given && alike(one.dress, set.dress) && alike(one.undress, set.undress) &&
             alike(one.dress_parts, set.dress_parts);
    });
    at.set = static_cast<int>(first - sets.begin());
  }
}

void ShiftDress(Item* actor, int by, int fps) {
  if (NeverChanges(*actor)) return;
  std::vector<Span> takes = TakeSpans(actor->walks, fps);
  std::vector<DressTied> tied = TiedOf(*actor, takes, RideSpans(*actor));
  for (DressTied& at : tied) at.frame += at.to == DressTie::Start || at.to == DressTie::Ride ? 0 : by;
  for (Span& take : takes) {
    take.from += by;
    take.until += by;
  }
  PutOn(actor, std::move(tied), takes);
}

void CarryDress(Item* actor, const std::vector<Walk>& now, int fps) {
  if (!NeverChanges(*actor)) PutOn(actor, Carried(*actor, actor->walks, now, fps), TakeSpans(now, fps));
}

void DressLaterFrom(Item* actor, int from, int by) {
  if (NeverChanges(*actor)) return;
  const std::vector<DressTime> times = DressTimesOf(*actor);
  std::vector<DressTime> now;
  for (const DressTime& at : times) {
    if (at.frame == 0 || at.frame < std::min(from - kOfTheRide, static_cast<double>(from + by))) now.push_back(at);
  }
  // Not in the film's first frame, as with all else that goes along (CarryRider): moved back, the ride still finds what they had on before it.
  const double least = from > 0 ? 1 : 0;
  now.push_back({std::max<double>(least, from + by), SetIn(times, from)});
  for (const DressTime& at : times) {
    if (at.frame > from) now.push_back({std::max<double>(least, at.frame + by), at.set});
  }
  actor->dress_at = InOrder(now, actor->dress_sets.size());
  actor->dress_tied.clear();
}

void TrimDress(Item* actor, int first, int end) {
  if (NeverChanges(*actor)) return;
  std::vector<DressTime> kept = {{0, DressSetAt(*actor, first)}};
  for (DressTime at : DressTimesOf(*actor)) {
    if (at.frame <= first || at.frame >= end) continue;
    at.frame -= first;
    kept.push_back(at);
  }
  actor->dress_at = std::move(kept);
  SettleDress(actor, end - first, end - first);
}

void DressToFrameRate(Item* actor, int from_fps, int to_fps) {
  for (DressTime& at : actor->dress_at) at.frame = at.frame * to_fps / from_fps;
  actor->dress_tied.clear();
}

void DressTheTake(Item* actor, const std::vector<Walk>& was, int index, int fps, double length) {
  if (NeverChanges(*actor) || index < 0 || static_cast<size_t>(index) >= actor->walks.size()) return;
  const std::vector<Span> takes = TakeSpans(actor->walks, fps), rides = RideSpans(*actor);
  const double from = actor->walks[static_cast<size_t>(index)].start;
  std::vector<Span> others;
  Span taken{from, from};
  for (const Span& take : takes) {
    length = std::max(length, take.until);
    if (take.from == from) taken = take;
    else others.push_back(take);
  }
  std::vector<DressTied> tied = Carried(*actor, was, actor->walks, fps);
  tied.erase(std::remove_if(tied.begin(), tied.end(), [&](const DressTied& at) { return at.to == DressTie::Take && taken.Has(at.frame); }), tied.end());
  const int after = SetIn(Seen(tied, others, rides, actor->dress_sets.size()), taken.until);
  tied.push_back({taken.from, DressSetAt(*actor, from), DressTie::Take});
  tied.push_back({taken.until, after, DressTie::AfterTake});
  PutOn(actor, std::move(tied), takes);
  SettleDress(actor, length);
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

std::vector<DressStretch> DressStretchesOf(const Item& actor) {
  const std::vector<Span> rides = RideSpans(actor);
  std::vector<DressTime> times = DressTimesOf(actor);
  times.erase(std::remove_if(times.begin(), times.end(), [&](const DressTime& at) { return actor.dies_at >= 0 && at.frame > 0 && at.frame >= actor.dies_at; }),
              times.end());
  for (DressTime& at : times) at.frame = WholeInARide(at.frame, rides);
  std::vector<DressStretch> out = {{kBeforeAll, kEver, 0}};
  for (const DressTime& at : InOrder(times, actor.dress_sets.size())) {
    if (at.frame <= 0) {
      out.back().set = at.set;
      continue;
    }
    out.back().until = at.frame;
    out.push_back({at.frame, kEver, at.set});
  }
  return out;
}

bool CastPart::Has(double frame) const { return HasIt(seen, frame); }
bool CastPart::Near(double frame, double frames) const {
  return std::any_of(seen.begin(), seen.end(), [&](const DressStretch& one) { return frame >= one.from - frames && frame <= one.until + frames; });
}

bool CastPart::BeginsAt(int frame) const {
  return std::any_of(seen.begin(), seen.end(), [&](const DressStretch& one) { return one.from == frame; });
}

std::vector<CastPart> CastPartsOf(const Item& actor, const std::vector<int>& numbers, const std::vector<bool>& there) {
  if (!MayChange(actor)) return {};
  const std::vector<DressStretch> stretches = DressStretchesOf(actor);
  if (stretches.size() == 1 && stretches[0].set == 0) return {};
  const auto numbered = [&](int set) { return set > 0 && static_cast<size_t>(set) <= numbers.size() ? numbers[static_cast<size_t>(set - 1)] : 0; };
  std::vector<CastPart> parts(1);
  parts[0].item.id = actor.id;
  for (const DressStretch& one : stretches) {
    if (numbered(one.set) == 0 || std::any_of(parts.begin() + 1, parts.end(), [&](const CastPart& part) { return part.set == one.set; })) continue;
    parts.emplace_back();
    parts.back().set = one.set;
    parts.back().item.id = numbered(one.set);
  }
  if (parts.size() == 1) return {};
  std::sort(parts.begin() + 1, parts.end(), [](const CastPart& a, const CastPart& b) { return a.set < b.set; });
  const CastPart* last = nullptr;
  for (const DressStretch& one : stretches) {
    const size_t nth = static_cast<size_t>(one.set);
    const bool has = numbered(one.set) != 0 && nth <= there.size() && there[nth - 1];
    CastPart& part = has ? *std::find_if(parts.begin(), parts.end(), [&](const CastPart& a) { return a.set == one.set; }) : parts[0];
    // Seen on through a change without a body of its own.
    if (last == &part) part.seen.back().until = one.until;
    else part.seen.push_back(one);
    last = &part;
  }
  for (CastPart& part : parts) {
    part.base = actor.id;
    part.item = PartOfIt(actor, part.set, part.item.id, part.seen);
  }
  return parts;
}

std::vector<CastPart> CastPartsOf(const Shot& shot, const std::set<int>& gets, const std::function<bool(int)>& there) {
  std::vector<CastPart> parts;
  if (TakenNumbers(shot)) return parts;
  for (const Item& item : shot.items) {
    if (item.dress_at.empty()) continue;
    std::vector<int> numbers;
    std::vector<bool> is;
    for (int set = 1; set <= std::min(kFurtherOfOne, static_cast<int>(item.dress_sets.size())); ++set) {
      const int number = BodyNumber(item.id, set);
      numbers.push_back(gets.count(number) != 0 ? number : 0);
      is.push_back(numbers.back() != 0 && there(numbers.back()));
    }
    std::vector<CastPart> its = CastPartsOf(item, numbers, is);
    std::move(its.begin(), its.end(), std::back_inserter(parts));
  }
  return parts;
}

std::set<int> FurtherBodiesFor(const Shot& shot, double frame, double soon, int most, const std::set<int>& has) {
  struct Wish {
    int number = 0;
    double until = kEver;   // frames to when it is on next; 0: it is on
    double worn = 0;        // in all, frames
  };
  std::vector<Wish> wishes;
  if (TakenNumbers(shot)) return {};
  for (const Item& item : shot.items) {
    if (!MayChange(item)) continue;
    const size_t first = wishes.size();
    for (const DressStretch& one : DressStretchesOf(item)) {
      const int number = BodyNumber(item.id, one.set);
      if (number == 0 || one.from >= shot.length) continue;   // the first body's, one too many, or past the film's end
      auto wish = std::find_if(wishes.begin() + static_cast<std::ptrdiff_t>(first), wishes.end(), [&](const Wish& a) { return a.number == number; });
      if (wish == wishes.end()) wish = wishes.insert(wishes.end(), Wish{number});
      if (one.until > frame) wish->until = std::min(wish->until, std::max(0.0, one.from - frame));
      wish->worn += std::max(0.0, std::min<double>(one.until, shot.length) - std::max(0.0, one.from));
    }
  }
  std::stable_sort(wishes.begin(), wishes.end(), [&](const Wish& a, const Wish& b) {
    const bool near_a = a.until <= soon, near_b = b.until <= soon;
    if (near_a != near_b) return near_a;
    if (near_a) return a.until < b.until;
    const bool has_a = has.count(a.number) != 0, has_b = has.count(b.number) != 0;
    return has_a != has_b ? has_a : a.worn > b.worn;
  });
  std::set<int> gets;
  for (size_t i = 0; i < wishes.size() && static_cast<int>(i) < most; ++i) gets.insert(wishes[i].number);
  return gets;
}

int BodyNumber(int item, int set) {
  return item > 0 && item < kFurtherBodies >> 3 && set > 0 && set <= kFurtherOfOne ? kFurtherBodies | (item << 3) | set : 0;
}
static_assert(kFurtherOfOne < 1 << 3);

bool OtherBodies(const std::map<int, int>& was, const std::map<int, int>& now) {
  const auto others = [](const std::map<int, int>& these, const std::map<int, int>& those) {
    return std::any_of(these.begin(), these.end(), [&](const auto& one) {
      const auto same = those.find(one.first);
      return one.second != (same != those.end() ? same->second : one.first);
    });
  };
  return others(was, now) || others(now, was);
}

DressSet ClothesOf(const Item& item) { return {item.outfit, item.outfit_given, item.dress, item.undress, item.dress_parts}; }
bool SameClothes(const DressSet& a, const DressSet& b) {
  return a.outfit == b.outfit && a.outfit_given == b.outfit_given && a.dress == b.dress && a.undress == b.undress && a.dress_parts == b.dress_parts;
}

void WearChanges(Item* actor, const std::vector<DressSet>& sets, const std::vector<DressTime>& times, int fps, double start,
                 double seconds) {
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
  for (const DressTime& at : times) actor->dress_at.push_back({at.frame < start ? 0 : at.frame * fps, at.set});
  SettleDress(actor, seconds * fps);
}

}  // namespace gta6d
