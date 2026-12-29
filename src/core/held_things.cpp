#include "core/held_things.h"

#include <algorithm>
#include <cmath>

#include "core/turn_quat.h"

namespace gta6d {
namespace {

constexpr float kSamePlace = 0.02f;     // metres: a look at a moving hand is off by some millimetres
constexpr float kSameTurn = 0.2f;       // radians
constexpr float kNearTheBone = 1.5f;    // metres: nothing held in a hand, or worn, has its middle farther from the bone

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
  std::vector<size_t> worn;
  for (size_t i = 0; i < spans->size(); ++i) {
    if ((*spans)[i].thing.body) worn.push_back(i);
  }
  const size_t hands = spans->size() - worn.size();
  const size_t room = hands < kMostHeld ? std::min(kMostWornHeld, kMostHeld - hands) : 0;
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

void HeldLog::Close(const Open& one) {
  if (one.span.until - one.span.from < kHeldLeast) return;
  done_.push_back(one.span);
  if (done_.size() >= 2 * kMostHeld) CutToRoom(&done_);
}

void HeldLog::Add(double seconds, const std::vector<HeldThing>& now) {
  // A break without a look in it ends nothing: who sits stays there meanwhile (SeenStretches), and what they hold with them.
  const double may_break = any_ ? std::max(kHeldBreak, 2.5 * (seconds - last_)) : kHeldBreak;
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
  std::vector<Open> open;
  for (size_t i = 0; i < open_.size(); ++i) {
    const bool elsewhere = std::any_of(begun.begin(), begun.end(), [&](const Open& one) { return one.span.thing.model == open_[i].span.thing.model && one.span.thing.weapon == open_[i].span.thing.weapon; });
    if (seen[i] || (!elsewhere && seconds - open_[i].span.until <= may_break)) open.push_back(open_[i]);
    else Close(open_[i]);
  }
  open.insert(open.end(), begun.begin(), begun.end());
  open_ = std::move(open);
}

std::vector<HeldSpan> HeldLog::Spans(double from, double until) const {
  std::vector<HeldSpan> out = done_;
  for (const Open& one : open_) {
    if (one.span.until - one.span.from >= kHeldLeast) out.push_back(one.span);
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
  constexpr double kLastLook = 0.05;   // seconds it is still there after the last look that had it
  std::vector<HeldShown> out;
  for (size_t i = 0; i < spans.size(); ++i) {
    if (seconds > spans[i].until + kLastLook || seconds + ahead < spans[i].from) continue;
    out.push_back({static_cast<int>(i), seconds >= spans[i].from, spans[i].from - seconds});
  }
  return out;
}

}  // namespace gta6d
