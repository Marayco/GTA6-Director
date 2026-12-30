#include "core/worn_things.h"

#include <algorithm>

#include "core/body_follow.h"
#include "core/chute.h"
#include "core/film.h"
#include "core/model_key.h"
#include "core/performance.h"

namespace gta6d {
namespace {

bool OfAChute(uint64_t model) {
  static const uint64_t bag = ModelKey(kChuteBagModel), canopy = ModelKey(kChuteCanopyModel);
  return model == bag || model == canopy;
}

// But for whether it can be fastened again (UsableHold).
bool IsAThing(const FastenedThing& one, const ArmedHands& guns, bool told, bool (*listed)(uint32_t weapon)) {
  static const uint64_t canopy = ModelKey(kChuteCanopyModel);
  const HeldThing& thing = one.thing;
  const bool armed = guns.right || guns.left;
  if (thing.model == canopy) return false;
  if (!told) return !thing.body && !armed;
  if (thing.body) return !one.is_weapon;
  if (one.is_weapon && (IsWeaponHandBone(thing.bone) || (one.weapon == 0 ? armed : listed(one.weapon)))) return false;
  return thing.left ? !guns.left : !guns.right;
}

// The second of its track a stretch is at. A fall lies still from its last pose on, with what it has then; one who only holds a
// pose has what they had in it.
double SecondOf(const BodySpan& span, double time, int fps) {
  const double second = span.at + (time - span.from) / fps;
  return span.falls || span.holds ? std::min(second, span.last) : second;
}

}  // namespace

ArmedHands HandsWithAGun(const GunAnswers& has, bool (*listed)(uint32_t weapon)) {
  const uint32_t right = InTheRightHand(has);
  return {right != 0 && listed(right), IsAWeapon(has.left) && listed(has.left)};
}

std::vector<HeldThing> KeptOfALook(const std::vector<FastenedThing>& on_them, const ArmedHands& guns, bool told,
                                   bool (*listed)(uint32_t weapon)) {
  std::vector<HeldThing> out;
  for (const FastenedThing& one : on_them) {
    if (UsableHold(one.thing) && IsAThing(one, guns, told, listed)) out.push_back(one.thing);
  }
  // The same ones from look to look, in whatever order the game has them.
  std::stable_sort(out.begin(), out.end(), [](const HeldThing& a, const HeldThing& b) {
    if (a.body != b.body) return b.body;
    return a.body && (a.model != b.model ? a.model < b.model : a.bone < b.bone);
  });
  if (out.size() > kMostOnSomebody) out.resize(kMostOnSomebody);
  return out;
}

bool HandsTold(const std::vector<FastenedThing>& on_them, const ArmedHands& guns, bool told, bool (*listed)(uint32_t weapon)) {
  return std::none_of(on_them.begin(), on_them.end(), [&](const FastenedThing& one) {
    return !one.thing.body && one.thing.bone == 0 && IsAThing(one, guns, told, listed);
  });
}

bool HasTheThing(const HeldThing& thing, const HandsNow& now) {
  if (thing.weapon != 0) return false;   // an actor is given that
  if (!thing.body && IsWeaponHandBone(thing.bone)) return false;   // weapon objects on wh_r/wh_l never spawn as plain props
  if (thing.body) return !(now.chute && OfAChute(thing.model));
  if (now.dead && !now.falls) return false;
  return thing.left ? !now.taken_left : !now.taken_right;
}

std::vector<ThingNow> HeldInTheFilm(const std::vector<BodySpan>& spans, const BodyTrackFor& track_for, double time, int fps, double ahead) {
  std::vector<ThingNow> out;
  fps = std::max(1, fps);
  for (size_t i = 0; i < spans.size(); ++i) {
    const BodySpan& span = spans[i];
    if (time >= span.until || time < span.from - ahead * fps) continue;
    const BodyTrack* track = track_for(span.use);
    if (!track || track->held.empty()) continue;
    for (const HeldShown& one : HeldAt(track->held, SecondOf(span, time, fps), ahead)) {
      const HeldThing& thing = track->held[static_cast<size_t>(one.index)].thing;
      if (!thing.body) out.push_back({static_cast<int>(i), one.index, &thing, std::max(one.in, (span.from - time) / fps)});
    }
  }
  return out;
}

int DiesInTheFilmAlone(const Item& actor, const std::vector<BodySpan>& spans, double time) {
  const bool falls = std::any_of(spans.begin(), spans.end(), [](const BodySpan& span) { return span.falls; });
  const int dies = falls ? -1 : actor.dies_at;
  const Clip* performed = DeathAt(actor, time);
  return performed && (dies < 0 || performed->start < dies) ? performed->start : dies;
}

std::vector<ThingNow> WornInTheFilm(const std::vector<BodySpan>& spans, const BodyTrackFor& track_for, double time, int fps, double ahead,
                                    int dies) {
  std::vector<ThingNow> out;
  if (spans.empty()) return out;
  fps = std::max(1, fps);
  if (dies >= 0) {
    // Neither what the recording has on them later, nor made ahead for it.
    ahead = std::clamp((dies - time) / fps, 0.0, ahead);
    time = std::min<double>(time, dies);
  }
  const auto add = [&](size_t i, double at, double for_seconds, double in) {
    const BodyTrack* track = track_for(spans[i].use);
    if (!track || track->held.empty()) return;
    for (const HeldShown& one : HeldAt(track->held, SecondOf(spans[i], at, fps), for_seconds)) {
      const HeldThing& thing = track->held[static_cast<size_t>(one.index)].thing;
      if (!thing.body) continue;
      const bool has = std::any_of(out.begin(), out.end(), [&](const ThingNow& other) { return other.thing == &thing; });
      if (!has) out.push_back({static_cast<int>(i), one.index, &thing, std::max(one.in, in)});
    }
  };
  // The stretch it is in, of two the later; else the last one that ended, else the first to come.
  size_t now = spans.size();
  for (size_t i = 0; i < spans.size(); ++i) {
    if (time >= spans[i].from && time < spans[i].until) now = i;
  }
  const bool inside = now < spans.size();
  for (size_t i = 0; i < spans.size() && !inside; ++i) {
    if (time >= spans[i].until && (now == spans.size() || spans[i].until >= spans[now].until)) now = i;
  }
  if (now == spans.size()) {
    now = 0;
    for (size_t i = 1; i < spans.size(); ++i) {
      if (spans[i].from < spans[now].from) now = i;
    }
  }
  add(now, std::clamp(time, spans[now].from, spans[now].until), inside ? std::min(ahead, (spans[now].until - time) / fps) : 0.0, 0.0);
  for (size_t i = 0; i < spans.size(); ++i) {
    const double in = (spans[i].from - time) / fps;
    if (i != now && in > 0 && in <= ahead) add(i, spans[i].from, 0.0, in);
  }
  return out;
}

bool WearsAnything(const Item& actor, const BodyTrackFor& track_for) {
  const auto wears = [&](const BodyUse& use) {
    if (!use.has() || !use.on) return false;
    const BodyTrack* track = track_for(use);
    return track && std::any_of(track->held.begin(), track->held.end(), [](const HeldSpan& span) { return span.thing.body; });
  };
  return wears(actor.seat_body) || std::any_of(actor.walks.begin(), actor.walks.end(), [&](const Walk& walk) { return wears(walk.body); });
}

bool GoneLately::Has(const GameReference& thing, uint64_t model, const GameReference& on) const {
  const bool known = thing != GameReference{};
  return std::any_of(gone_.begin(), gone_.end(),
                     [&](const One& one) { return known ? one.thing == thing : one.model == model && one.on == on; });
}

void GoneLately::Tick() {
  gone_.erase(std::remove_if(gone_.begin(), gone_.end(), [](One& one) { return ++one.ticks > kTicks; }), gone_.end());
}

std::vector<bool> WornShare::Of(const std::vector<std::string>& keys, const std::vector<float>& away) {
  std::vector<int> had(keys.size(), -1);
  for (size_t i = 0; i < keys.size(); ++i) {
    if (const auto place = places_.find(keys[i]); place != places_.end()) had[i] = place->second;
  }
  const std::vector<int> has = PlacesOfTheNearest(away, had, kMostWorn);
  places_.clear();
  std::vector<bool> out(keys.size(), false);
  for (size_t i = 0; i < keys.size(); ++i) {
    if (has[i] < 0) continue;
    out[i] = true;
    places_[keys[i]] = has[i];
  }
  return out;
}

}  // namespace gta6d
