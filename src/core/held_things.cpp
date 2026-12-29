#include "core/held_things.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "core/turn_quat.h"

namespace gta6d {
namespace {

constexpr float kSamePlace = 0.02f;     // metres: a look at a moving hand is off by some millimetres
constexpr float kSameTurn = 0.2f;       // radians
constexpr float kNearTheBone = 1.5f;    // metres: nothing held in a hand, or worn, has its middle farther from the bone
constexpr double kGripLeast = 0.25;     // seconds: what sits in another way more often than that, on the average, swings

// How near the way a thing sits now is to the one before: 2 on the same bone, 1 in the same hand, 0 elsewhere on them; -1: it is
// another thing. A weapon on a seat is only ever held in one way.
int NearTheSame(const HeldThing& was, const HeldThing& is) {
  if (was.model != is.model || was.weapon != 0 || is.weapon != 0) return -1;
  return was.left != is.left || was.body != is.body ? 0 : was.bone != is.bone ? 1 : 2;
}

// Where a span ends that is shown up to the second `from` and not at it any more, to the last digit: a picture may fall on it.
double RightBefore(double from) { return std::nextafter(from, -HUGE_VAL) - kHeldLastLook; }
bool GoesOver(const HeldSpan& one, const HeldSpan& into) {
  return NearTheSame(one.thing, into.thing) > 0 && std::fabs(into.from - one.until - kHeldLastLook) < 1e-9;
}

// The spans of a thing that was on somebody all along: `ways` it sat one after the other, each from the first look that saw it so
// up to the last. Brief ones in a row are left out where it swings (kGripLeast), and one too short to be seen. Whatever is left out
// gives its time to the next one, or at the end to the one before.
std::vector<HeldSpan> SpansOf(const std::vector<HeldSpan>& ways) {
  std::vector<HeldSpan> out;
  const double until = ways.back().until;
  double from = ways.front().from;
  if (until - from < kHeldLeast) return out;
  const auto brief = [&](size_t i) { return ways[i].until - ways[i].from < kHeldLeast; };
  for (size_t i = 0; i < ways.size();) {
    size_t to = i;
    while (to < ways.size() && brief(to)) ++to;
    if (to > i + 1 && (to < ways.size() ? ways[to].from : until) - ways[i].from < kGripLeast * static_cast<double>(to - i - 1)) {
      i = to;
      continue;
    }
    for (to = std::max(to, i + 1); i < to; ++i) {
      HeldSpan way = ways[i];
      way.from = from;
      if (!out.empty() && RightBefore(from) > out.back().from) {
        out.back().until = RightBefore(from);
      } else if (!out.empty()) {
        way.from = out.back().from;   // the one before it was too short to be seen
        out.pop_back();
      }
      out.push_back(way);
      if (i + 1 < ways.size()) from = ways[i + 1].from;
    }
  }
  if (out.size() > 1 && until <= out.back().from) out.pop_back();
  if (!out.empty()) out.back().until = until;
  return out;
}

// Makes fewer ways of those a thing sat in one after the other in the same hand, the shortest first, until no more than `room`
// spans are left of what was in the hands, or on the body, or no thing has two.
void JoinToRoom(std::vector<HeldSpan>* spans, bool body, size_t room) {
  size_t left = static_cast<size_t>(std::count_if(spans->begin(), spans->end(), [&](const HeldSpan& span) { return span.thing.body == body; }));
  if (left <= room) return;
  const size_t none = spans->size();
  std::vector<size_t> next(none, none);
  std::vector<bool> has_one(none, false), goes(none, false);
  for (size_t i = 0; i < none; ++i) {
    for (size_t j = 0; j < none && (*spans)[i].thing.body == body; ++j) {
      if (has_one[j] || !GoesOver((*spans)[i], (*spans)[j])) continue;
      next[i] = j;
      has_one[j] = true;
      break;
    }
  }
  const auto lasts = [&](size_t i) { return (*spans)[i].until - (*spans)[i].from; };
  for (; left > room; --left) {
    size_t at = none;
    double shortest = 0;
    for (size_t i = 0; i < none; ++i) {
      if (goes[i] || next[i] == none) continue;
      const double shorter = std::min(lasts(i), lasts(next[i]));
      if (at != none && shorter >= shortest) continue;
      at = i;
      shortest = shorter;
    }
    if (at == none) break;
    const size_t into = next[at];
    if (lasts(into) > lasts(at)) (*spans)[at].thing = (*spans)[into].thing;
    (*spans)[at].until = (*spans)[into].until;
    next[at] = next[into];
    goes[into] = true;
  }
  size_t to = 0;
  for (size_t i = 0; i < none; ++i) {
    if (!goes[i]) (*spans)[to++] = (*spans)[i];
  }
  spans->resize(to);
}

}  // namespace

bool SameHold(const HeldThing& a, const HeldThing& b) {
  if (a.weapon != b.weapon) return false;
  if (a.weapon != 0) return true;
  if (a.model != b.model || a.bone != b.bone || a.left != b.left || a.body != b.body) return false;
  for (int i = 0; i < 3; ++i) {
    if (!(std::fabs(a.offset[i] - b.offset[i]) <= kSamePlace)) return false;
  }
  // As one turn: the three numbers of the same turn can be far apart.
  const TurnQuat one = TurnQuatOf(a.rotation), other = TurnQuatOf(b.rotation);
  const double both = std::fabs(one.x * other.x + one.y * other.y + one.z * other.z + one.w * other.w);
  return both >= std::cos(kSameTurn * 0.5);
}

bool UsableHold(const HeldThing& thing) {
  if (thing.weapon == 0 && (thing.model == 0 || thing.bone == 0)) return false;
  for (int i = 0; i < 3; ++i) {
    if (!(std::fabs(thing.offset[i]) <= kNearTheBone) || !(std::fabs(thing.rotation[i]) <= 7.0f)) return false;
  }
  return true;
}

void CutToRoom(std::vector<HeldSpan>* spans) {
  JoinToRoom(spans, false, kMostHeld);
  const size_t hands = static_cast<size_t>(std::count_if(spans->begin(), spans->end(), [](const HeldSpan& span) { return !span.thing.body; }));
  const size_t room = hands < kMostHeld ? std::min(kMostWornHeld, kMostHeld - hands) : 0;
  JoinToRoom(spans, true, room);
  std::vector<size_t> worn;
  for (size_t i = 0; i < spans->size(); ++i) {
    if ((*spans)[i].thing.body) worn.push_back(i);
  }
  if (worn.size() > room) {
    const auto lasts = [&](size_t i) { return (*spans)[i].until - (*spans)[i].from; };
    std::stable_sort(worn.begin(), worn.end(), [&](size_t a, size_t b) { return lasts(a) > lasts(b); });
    std::vector<bool> goes(spans->size(), false);
    for (size_t k = room; k < worn.size(); ++k) goes[worn[k]] = true;
    size_t to = 0;
    for (size_t i = 0; i < spans->size(); ++i) {
      if (!goes[i]) (*spans)[to++] = (*spans)[i];
    }
    spans->resize(to);
  }
  if (spans->size() > kMostHeld) spans->resize(kMostHeld);
}

std::vector<HeldSpan> HeldLog::Made(const Open& one) {
  std::vector<HeldSpan> ways = one.before;
  ways.push_back(one.span);
  return SpansOf(ways);
}

void HeldLog::Close(const Open& one) {
  const std::vector<HeldSpan> made = Made(one);
  done_.insert(done_.end(), made.begin(), made.end());
  if (done_.size() >= 2 * kMostHeld) CutToRoom(&done_);
}

void HeldLog::Add(double seconds, const std::vector<HeldThing>& now) {
  // A break without a look in it ends nothing: who sits stays there meanwhile (SeenStretches), and what they hold with them.
  const double may_break = any_ ? std::max(kHeldBreak, 2.5 * (seconds - last_)) : kHeldBreak, look_before = last_;
  if (!any_) first_ = seconds;
  last_ = seconds;
  any_ = true;
  std::vector<bool> seen(open_.size(), false);
  std::vector<Open> begun;
  for (const HeldThing& thing : now) {
    if (!UsableHold(thing)) continue;
    size_t at = 0;
    while (at < open_.size() && (seen[at] || !SameHold(open_[at].span.thing, thing))) ++at;
    if (at == open_.size()) {
      begun.push_back({{thing, seconds, seconds}, 1});
      continue;
    }
    seen[at] = true;
    Open& one = open_[at];
    one.span.until = seconds;
    HeldThing& mean = one.span.thing;
    const float part = 1.0f / static_cast<float>(++one.looks);
    const TurnQuat was = TurnQuatOf(mean.rotation), is = TurnQuatOf(thing.rotation);
    const double rest = 1.0 - part, more = was.x * is.x + was.y * is.y + was.z * is.z + was.w * is.w < 0 ? -part : part;
    TurnQuat turn{was.x * rest + is.x * more, was.y * rest + is.y * more, was.z * rest + is.z * more, was.w * rest + is.w * more};
    const double size = std::sqrt(turn.x * turn.x + turn.y * turn.y + turn.z * turn.z + turn.w * turn.w);
    TurnOfQuat({turn.x / size, turn.y / size, turn.z / size, turn.w / size}, mean.rotation);
    for (int i = 0; i < 3; ++i) mean.offset[i] += (thing.offset[i] - mean.offset[i]) * part;
  }
  // What the look before still had, and this one has in another way: each thing goes on as the nearest one there is.
  std::vector<bool> goes_on(open_.size(), false);
  for (int as_near = 2; as_near >= 0; --as_near) {
    for (Open& one : begun) {
      for (size_t i = 0; i < open_.size() && one.before.empty(); ++i) {
        Open& was = open_[i];
        if (seen[i] || goes_on[i] || was.span.until < look_before || NearTheSame(was.span.thing, one.span.thing) != as_near) continue;
        one.before = std::move(was.before);
        one.before.push_back(was.span);
        goes_on[i] = true;
      }
    }
  }
  std::vector<Open> open;
  for (size_t i = 0; i < open_.size(); ++i) {
    if (goes_on[i]) continue;
    const bool elsewhere = std::any_of(begun.begin(), begun.end(), [&](const Open& one) { return one.span.thing.model == open_[i].span.thing.model && one.span.thing.weapon == open_[i].span.thing.weapon; });
    if (seen[i] || (!elsewhere && seconds - open_[i].span.until <= may_break)) open.push_back(std::move(open_[i]));
    else Close(open_[i]);
  }
  open.insert(open.end(), std::make_move_iterator(begun.begin()), std::make_move_iterator(begun.end()));
  open_ = std::move(open);
}

std::vector<HeldSpan> HeldLog::Spans(double from, double until) const {
  std::vector<HeldSpan> out = done_;
  for (const Open& one : open_) {
    const std::vector<HeldSpan> made = Made(one);
    out.insert(out.end(), made.begin(), made.end());
  }
  for (HeldSpan& span : out) {
    if (span.from <= first_) span.from = std::min(span.from, from);
    if (span.until >= last_) span.until = std::max(span.until, until);
  }
  std::stable_sort(out.begin(), out.end(), [](const HeldSpan& a, const HeldSpan& b) { return a.from < b.from; });
  CutToRoom(&out);
  return out;
}

std::vector<HeldShown> HeldAt(const std::vector<HeldSpan>& spans, double seconds, double ahead) {
  std::vector<HeldShown> out;
  for (size_t i = 0; i < spans.size(); ++i) {
    if (seconds > spans[i].until + kHeldLastLook || seconds + ahead < spans[i].from) continue;
    out.push_back({static_cast<int>(i), seconds >= spans[i].from, spans[i].from - seconds});
  }
  return out;
}

}  // namespace gta6d
