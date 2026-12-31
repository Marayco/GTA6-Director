#include "core/back_gun_play.h"

#include <algorithm>
#include <utility>

#include "core/gun_place.h"

namespace gta6d {
namespace {

constexpr double kLastLook = 0.05;   // seconds it is still there after the last look that had it (HeldAt)

double SecondOf(const BodySpan& span, double time, int fps) {
  if (span.holds) return span.at;
  const double second = span.at + (time - span.from) / fps;
  return span.falls ? std::min(second, span.last) : second;
}

// Whether `gun` has `weapon` in the right hand soon after the frame `left` it was last on the back, and has not let go of it by `time`.
bool Draws(const Gunplay& gun, uint32_t weapon, double left, double time, int fps) {
  constexpr double kComesWithin = 0.5;   // seconds
  for (size_t i = 0; i < gun.held.size(); ++i) {
    const GunHeld& one = gun.held[i];
    if (one.weapon != weapon || one.place != kAtTheRightHand || one.frame > left + kComesWithin * fps) continue;
    if (i + 1 == gun.held.size() || gun.held[i + 1].frame > std::max(left, time)) return true;
  }
  return false;
}

// What hangs on the back while the list is at its entry `at`; 0 for nothing.
uint32_t ListedAt(const Gunplay& gun, size_t at, bool (*is_long)(uint32_t weapon)) {
  const auto hangs = [&](const GunHeld& one) { return one.place == kOnTheBack && is_long(one.weapon); };
  const GunHeld& now = gun.held[at];
  if (now.weapon == 0) return 0;   // the recorder says so only when nothing hangs there either
  if (hangs(now)) return now.weapon;
  for (size_t i = at; i-- > 0;) {
    const GunHeld& before = gun.held[i];
    if (before.weapon == 0) return 0;
    if (before.weapon == now.weapon || !is_long(before.weapon)) continue;
    const bool again = std::any_of(gun.held.begin() + static_cast<std::ptrdiff_t>(at) + 1, gun.held.end(),
                                   [&](const GunHeld& later) { return later.weapon == before.weapon; });
    return again ? before.weapon : 0;
  }
  return 0;
}

}  // namespace

ListedBackGun BackGunOfTheList(const Gunplay& gun, double time, int fps, double ahead, bool (*is_long)(uint32_t weapon)) {
  ListedBackGun out;
  if (gun.held.empty()) return out;
  fps = std::max(1, fps);
  out.gun.shown = true;
  out.gun.bone = kBackGunBone;
  size_t at = 0;
  while (at + 1 < gun.held.size() && gun.held[at + 1].frame <= time) ++at;
  out.gun.weapon = ListedAt(gun, at, is_long);
  if (out.gun.weapon != 0) return out;
  const GunHeld& now = gun.held[at];
  if (at > 0 && now.place == kAtTheRightHand && now.weapon != 0 && time <= now.frame + kDrawnTakes * fps && ListedAt(gun, at - 1, is_long) == now.weapon) {
    out.gun.weapon = now.weapon;
    out.drawn = true;
    return out;
  }
  for (size_t i = at + 1; i < gun.held.size() && gun.held[i].frame <= time + ahead * fps; ++i) {
    out.gun.weapon = ListedAt(gun, i, is_long);
    if (out.gun.weapon == 0) continue;
    out.in = (gun.held[i].frame - time) / fps;
    return out;
  }
  return out;
}

BackGunNow BackGunAt(const std::vector<BodySpan>& spans, const BodyTrackFor& track_for, double time, int fps, double ahead, const Gunplay* gun) {
  BackGunNow out;
  if (spans.empty()) return out;
  fps = std::max(1, fps);
  // Of a stretch from its frame `at` on, `later` seconds from now: what is there then, in `in` seconds, or comes within `lasts` of it.
  const auto look = [&](const BodySpan& span, double at, double in, double later, double lasts) {
    const BodyTrack* track = track_for(span.use);
    if (!track) return;
    const double second = SecondOf(span, at, fps);
    for (const BackGunSpan& one : track->back) {
      const double comes = std::max(0.0, one.from - second);
      if (!one.gun.shown || second > one.until + kLastLook || comes > (span.holds ? 0.0 : std::max(0.0, lasts))) continue;
      const double until_it = comes > 0 ? later + comes : in;
      if (!out.gun || until_it < out.in) out = {&one.gun, until_it};
    }
  };
  // The stretch it is in, or the last one that began before; else the first to come.
  const BodySpan* now = nullptr;
  for (const BodySpan& span : spans) {
    if (span.from <= time && (!now || span.from >= now->from)) now = &span;
  }
  if (!now) now = &*std::min_element(spans.begin(), spans.end(), [](const BodySpan& a, const BodySpan& b) { return a.from < b.from; });
  const double begins = std::max(0.0, (now->from - time) / fps), ends = std::max(0.0, (now->until - time) / fps);
  look(*now, std::clamp(time, now->from, now->until), 0, begins, std::min(ahead, ends) - begins);
  for (const BodySpan& span : spans) {
    const double in = (span.from - time) / fps;
    if (&span != now && in > 0 && in <= ahead) look(span, span.from, in, in, std::min(ahead, (span.until - time) / fps) - in);
  }
  if (!gun || (out.gun && out.in <= 0)) return out;
  for (const BodySpan& span : spans) {
    const BodyTrack* track = span.holds || span.from > time ? nullptr : track_for(span.use);
    if (!track) continue;
    for (const BackGunSpan& one : track->back) {
      const double left = span.from + (one.until - span.at) * fps, second = span.at + (time - span.from) / fps;
      if (!one.gun.shown || left < span.from || left > span.until || time < left || time > left + kDrawnTakes * fps) continue;
      const bool put_back = std::any_of(track->back.begin(), track->back.end(), [&](const BackGunSpan& other) {
        return other.gun.weapon == one.gun.weapon && other.from > one.from && other.from <= second;
      });
      if (!put_back && Draws(*gun, one.gun.weapon, left, time, fps)) out = {&one.gun, 0, true};
    }
  }
  return out;
}

namespace {

bool HasOne(const Item& actor, const BodyTrackFor& track_for, bool hidden_too) {
  const auto has = [&](const BodyUse& use) {
    if (!use.has() || !use.on) return false;
    const BodyTrack* track = track_for(use);
    return track && std::any_of(track->back.begin(), track->back.end(), [&](const BackGunSpan& one) { return hidden_too || one.gun.shown; });
  };
  return has(actor.seat_body) || std::any_of(actor.walks.begin(), actor.walks.end(), [&](const Walk& walk) { return has(walk.body); });
}

}  // namespace

bool HasABackGun(const Item& actor, const BodyTrackFor& track_for) { return HasOne(actor, track_for, false); }
bool KnowsBackGuns(const Item& actor, const BodyTrackFor& track_for) { return HasOne(actor, track_for, true); }

bool BackGunRoom::For(int actor) {
  if (had_.count(actor) == 0) {
    std::set<int> all = had_;
    all.insert(now_.begin(), now_.end());
    if (all.count(actor) == 0 && all.size() >= kMostBackGunsAtOnce) return false;
  }
  now_.insert(actor);
  return true;
}

void BackGunRoom::EndTick() { had_ = std::exchange(now_, {}); }

}  // namespace gta6d
