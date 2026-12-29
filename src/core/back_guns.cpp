#include "core/back_guns.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace gta6d {
namespace {

// The game may still be bringing it to its place for so long after it was put away (seconds): it is how it hangs then that counts.
constexpr double kComesToRest = 0.4;
// One that will not hang still makes no more than so many of a track's.
constexpr size_t kMostFits = 32;

HeldThing Hung(const BackGun& gun) {
  HeldThing thing;
  thing.model = gun.weapon;
  thing.bone = gun.bone;
  std::copy_n(gun.offset, 3, thing.offset);
  std::copy_n(gun.rotation, 3, thing.rotation);
  return thing;
}

}  // namespace

bool UsableBackGun(const BackGun& gun) { return UsableHold(Hung(gun)); }
bool SameFit(const BackGun& a, const BackGun& b) { return SameHold(Hung(a), Hung(b)); }

void BackGunLog::Add(double seconds, const std::vector<BackGun>& now) {
  if (!any_) first_ = seconds;
  last_ = seconds;
  any_ = true;
  std::vector<BackGunSpan> open;
  for (const BackGun& gun : now) {
    if (!UsableBackGun(gun)) continue;
    const auto was = std::find_if(open_.begin(), open_.end(), [&](const BackGunSpan& one) { return one.gun.weapon == gun.weapon; });
    if (was == open_.end()) {
      open.push_back({gun, seconds, seconds});
      continue;
    }
    BackGunSpan goes_on = *was;
    open_.erase(was);
    goes_on.until = seconds;   // also of one that is there otherwise from now on: nothing was between the two looks
    const bool same = goes_on.gun.shown == gun.shown && SameFit(goes_on.gun, gun);
    if (!same && goes_on.gun.shown == gun.shown && seconds - goes_on.from <= kComesToRest) {
      goes_on.gun = gun;
    } else if (!same && (goes_on.gun.shown != gun.shown || fits_ < kMostFits)) {
      if (goes_on.gun.shown == gun.shown) ++fits_;
      done_.push_back(goes_on);
      goes_on = {gun, seconds, seconds};
    }
    open.push_back(goes_on);
  }
  done_.insert(done_.end(), open_.begin(), open_.end());   // those there are no more
  open_ = std::move(open);
}

std::vector<BackGunSpan> BackGunLog::Spans(double from, double until) const {
  std::vector<BackGunSpan> out = done_;
  out.insert(out.end(), open_.begin(), open_.end());
  for (BackGunSpan& span : out) {
    if (span.from <= first_) span.from = std::min(span.from, from);
    if (span.until >= last_) span.until = std::max(span.until, until);
  }
  out.erase(std::remove_if(out.begin(), out.end(), [](const BackGunSpan& span) { return !(span.until > span.from); }), out.end());
  std::stable_sort(out.begin(), out.end(), [](const BackGunSpan& a, const BackGunSpan& b) { return a.from < b.from; });
  if (out.size() > kMostBackGuns) out.resize(kMostBackGuns);
  return out;
}

std::vector<HeldSpan> WithBackGuns(std::vector<HeldSpan> held, const std::vector<BackGunSpan>& back) {
  for (const BackGunSpan& span : back) {
    if (held.size() >= kMostHeld) break;
    HeldThing thing = Hung(span.gun);
    thing.model |= static_cast<uint64_t>(std::exchange(thing.bone, 0u)) << 32;
    thing.left = span.gun.shown;
    held.push_back({thing, span.from, span.until});
  }
  return held;
}

bool BackGunOf(const HeldSpan& read, BackGunSpan* out) {
  const HeldThing& thing = read.thing;
  if (thing.bone != 0 || thing.weapon != 0) return false;
  BackGunSpan span;
  span.gun.weapon = static_cast<uint32_t>(thing.model);
  span.gun.bone = static_cast<uint32_t>(thing.model >> 32);
  span.gun.shown = thing.left;
  std::copy_n(thing.offset, 3, span.gun.offset);
  std::copy_n(thing.rotation, 3, span.gun.rotation);
  span.from = read.from;
  span.until = read.until;
  if (!UsableBackGun(span.gun) || !std::isfinite(span.from) || !std::isfinite(span.until) || !(span.until > span.from)) return false;
  *out = span;
  return true;
}

}  // namespace gta6d
