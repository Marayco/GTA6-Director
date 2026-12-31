#include "core/world_blasts.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

#include "core/take_marks.h"

namespace gta6d {
namespace {

float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

template <typename Number, size_t kCount>
bool Among(Number one, const Number (&all)[kCount]) {
  return std::find(std::begin(all), std::end(all), one) != std::end(all);
}

constexpr float kAVehicleIsLong = 6.0f;   // metres from where a vehicle is blown up to where its explosion is

bool Fits(const RunningBlast& blast, int kind, const float at[3]) {
  if (kind == BlastList::kAnyVehicles) return (blast.vehicle || VehiclesBlast(blast.kind)) && Apart(blast.at, at) <= kAVehicleIsLong;
  return blast.kind == kind && Apart(blast.at, at) <= kOursWithin;
}

std::vector<int> FramesOf(const std::vector<WorldBlast>& blasts) {
  std::vector<int> frames;
  for (const WorldBlast& one : blasts) frames.push_back(one.frame);
  return frames;
}
// Of the walks of `by`: what is of a ride goes with its drive.
bool OnFoot(const WorldBlast& one, int by) { return one.by == by && one.ride == 0; }
std::vector<WorldBlast> TakeOut(std::vector<WorldBlast>* blasts, int by) {
  std::vector<WorldBlast> theirs;
  const auto rest = std::stable_partition(blasts->begin(), blasts->end(), [&](const WorldBlast& one) { return !OnFoot(one, by); });
  theirs.assign(rest, blasts->end());
  blasts->erase(rest, blasts->end());
  return theirs;
}
// Each at the frame it is at now, but those that went with their take.
void PutBack(std::vector<WorldBlast>* blasts, const std::vector<WorldBlast>& theirs, const std::vector<int>& frames) {
  for (size_t i = 0; i < theirs.size(); ++i) {
    if (frames[i] != kFrameGone) blasts->emplace_back(theirs[i]).frame = frames[i];
  }
  SortBlasts(blasts);
}

bool SameOne(const WorldBlast& a, const WorldBlast& b) {
  return a.frame == b.frame && a.kind == b.kind && std::equal(a.at, a.at + 3, b.at);
}

bool HasAny(const Document& doc, int by) {
  const std::vector<WorldBlast>& blasts = doc.shot().blasts;
  return by != 0 && std::any_of(blasts.begin(), blasts.end(), [&](const WorldBlast& one) { return OnFoot(one, by); });
}
void Keep(Document* doc, std::vector<WorldBlast> now, const char* label, const char* gesture) {
  const std::vector<WorldBlast>& had = doc->shot().blasts;
  if (std::equal(now.begin(), now.end(), had.begin(), had.end(), SameOne)) return;
  if (Shot* shot = doc->EditShot(label, gesture)) shot->blasts = std::move(now);
}

}  // namespace

bool VehiclesBlast(int kind) {
  // A car, a plane, a boat, a train, a motorcycle, a tanker, a lorry, a helicopter, what one that is hit gives (five of them in a recording
  // of 2026-12-30, each of a vehicle, 0.12 to 0.15 s after a grenade launcher's), an electric car.
  constexpr int kinds[] = {5, 6, 11, 17, 35, 39, 45, 56, 57, 61};
  return Among(kind, kinds);
}

bool ThrownBlast(int kind) {
  // Nor a pump's, a jet's, a hydrant's, a bullet's, a canister's of any size, an extinguisher's, a bird's, a petrol can's, paint or a barrel's.
  constexpr int not_thrown[] = {7, 8, 9, 10, 12, 15, 16, 19, 20, 36, 41, 42, 43, 44, 46, 48, 49, 52, 55};
  return kind >= 0 && kind <= kLastBlastKind && !VehiclesBlast(kind) && !Among(kind, not_thrown);
}

bool SomebodysBlast(int kind) {
  constexpr int kinds[] = {0, 13, 21, 37, 38, 40};
  return Among(kind, kinds);
}

bool KeptBlast(const RunningBlast& blast) {
  constexpr int left_out[] = {12, 16, 19, 20, 46, 48, 49};
  return blast.kind >= 0 && blast.kind <= kLastBlastKind && !blast.echo && !Among(blast.kind, left_out) && blast.size > 0 &&
         std::isfinite(blast.size) && std::isfinite(blast.at[0]) && std::isfinite(blast.at[1]) && std::isfinite(blast.at[2]);
}

void BlastList::Anew() {
  anew_ = true;
  all_.clear();
}

const char* WhyNotKept(const RunningBlast& blast) {
  if (KeptBlast(blast)) return "";
  if (!std::isfinite(blast.size) || !(blast.size > 0)) return "it has no size";
  if (!std::isfinite(blast.at[0]) || !std::isfinite(blast.at[1]) || !std::isfinite(blast.at[2])) return "it has no place";
  return blast.echo ? "unseen" : "of a kind the film has none of";
}

size_t BlastList::Look(const std::vector<RunningBlast>& running, double now, const std::function<bool(const RunningBlast&)>& fit) {
  if (now != now_) ++look_;
  now_ = now;
  const bool before = std::exchange(anew_, false);
  size_t fresh = 0;
  for (const RunningBlast& one : running) {
    const auto had = std::find_if(had_.begin(), had_.end(), [&](const Had& known) { return SameBlast(known.blast, one); });
    if (had != had_.end()) {
      had->look = look_;
      if (!had->unfit || !fit(one)) continue;
      // It was looked at before it had begun, or beside another that hid it, and is as it should be by now: it is among the new ones
      // once more, from when it was first seen.
      had->unfit = false;
      const auto known = std::find_if(all_.begin(), all_.end(), [&](const One& other) { return SameBlast(other.blast, one); });
      if (known == all_.end() || known->taken || known->ours) continue;
      One again = *known;
      again.blast = one;
      again.again = true;
      all_.erase(known);
      all_.push_back(again);
      ++fresh;
      continue;
    }
    had_.push_back({one, look_, !before && fit && !fit(one)});
    const auto asked = std::find_if(asked_.begin(), asked_.end(), [&](const Ask& ask) { return Fits(one, ask.kind, ask.at); });
    const bool ours = asked != asked_.end();
    if (ours) asked_.erase(asked);
    if (before) continue;
    all_.push_back({one, now, ours, false, false});
    ++fresh;
  }
  had_.erase(std::remove_if(had_.begin(), had_.end(), [&](const Had& known) { return look_ - known.look > kMissed; }), had_.end());
  asked_.erase(std::remove_if(asked_.begin(), asked_.end(), [&](const Ask& ask) { return look_ - ask.look >= kComesWithin; }), asked_.end());
  if (all_.size() > kMost) all_.erase(all_.begin(), all_.end() - static_cast<std::ptrdiff_t>(kMost));
  return std::min(fresh, all_.size());
}

void BlastList::Asked(int kind, const float at[3]) {
  Ask& ask = asked_.emplace_back();
  ask.kind = kind;
  std::copy_n(at, 3, ask.at);
  ask.look = look_;
}

std::vector<const BlastList::One*> BlastList::OfThrows(const std::vector<OpenThrow>& throws, double now) {
  std::vector<const One*> out(throws.size(), nullptr);
  const auto takes = [&](One* one, size_t to) {
    one->taken = true;
    out[to] = one;
  };
  struct Pair {
    float apart = 0;
    One* one = nullptr;
    size_t to = 0;
  };
  std::vector<Pair> pairs;
  for (One& one : all_) {
    if (one.taken || one.ours) continue;
    if (one.blast.object != 0) {
      const auto itself = std::find_if(throws.begin(), throws.end(), [&](const OpenThrow& thrown) { return thrown.object == one.blast.object; });
      const size_t to = static_cast<size_t>(itself - throws.begin());
      if (itself != throws.end() && !out[to]) {
        takes(&one, to);
        continue;
      }
    }
    if (!ThrownBlast(one.blast.kind) || now - one.since > kBlastIsWaitedFor) continue;
    for (size_t to = 0; to < throws.size(); ++to) {
      if (one.blast.object != 0 && throws[to].object != 0) continue;   // both are known, and it is of another
      const float apart = throws[to].at ? Apart(throws[to].at, one.blast.at) : kThrowsBlastWithin + 1;
      if (apart <= kThrowsBlastWithin) pairs.push_back({apart, &one, to});
    }
  }
  std::stable_sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.apart < b.apart; });
  std::vector<const One*> waits;
  for (const Pair& pair : pairs) {
    if (pair.one->taken || out[pair.to] || std::find(waits.begin(), waits.end(), pair.one) != waits.end()) continue;
    const OpenThrow& thrown = throws[pair.to];
    if (thrown.gone || (thrown.lies && now - pair.one->since >= kLiesOn)) takes(pair.one, pair.to);
    else waits.push_back(pair.one);
  }
  return out;
}

bool BlastList::Claim(int kind, const float at[3], float within) {
  One* nearest = nullptr;
  std::pair<bool, float> best;
  for (One& one : all_) {
    if (one.ours || one.taken || one.blast.kind != kind) continue;
    const std::pair<bool, float> apart{one.blast.echo, Apart(one.blast.at, at)};
    if (!(apart.second <= (one.blast.echo ? std::min(within, kOursWithin) : within)) || (nearest && !(apart <= best))) continue;
    best = apart;
    nearest = &one;
  }
  if (nearest) nearest->taken = true;
  return nearest != nullptr;
}

bool BlastList::WentOffByItself(const WorldBlast& one) { return !SomebodysBlast(one.kind) && Claim(one.kind, one.at, kChainWithin); }

void AddThrown(const Gunplay& gun, int fps, std::vector<FilmsOwnBlast>* films) {
  for (const GunShot& shot : gun.shots) {
    if (!shot.landed.known() || shot.landed.blast == kNoBlast) continue;
    FilmsOwnBlast& one = films->emplace_back();
    one.frame = GoesOffAt(shot, fps);
    std::copy_n(shot.landed.at, 3, one.at);
    one.kind = shot.landed.blast;
  }
}

std::vector<WorldBlast> BlastsNobodyThrew(const std::vector<RecordedBlast>& blasts, const std::vector<FilmsOwnBlast>& films, int fps, int by) {
  constexpr double kThrowsLate = 0.35, kWrecksBefore = 1.0, kWrecksAfter = 0.2;   // seconds: a wreck is looked for with every third tick
  constexpr float kWrecksWithin = 8.0f;                                          // metres
  const double rate = std::max(1, fps);
  std::vector<WorldBlast> out;
  std::vector<bool> had(blasts.size(), false), done(films.size(), false);
  std::vector<std::tuple<double, float, size_t, size_t>> pairs;
  for (size_t i = 0; i < blasts.size(); ++i) {
    const RecordedBlast& blast = blasts[i];
    for (size_t k = 0; k < films.size(); ++k) {
      const double late = films[k].frame / rate - blast.seconds;   // the film's after the recorded one
      const float apart = Apart(films[k].at, blast.at);
      const bool wreck = films[k].kind == kNoBlast;
      const bool fits = wreck ? (blast.vehicle || VehiclesBlast(blast.kind)) && late <= kWrecksBefore && late >= -kWrecksAfter && apart <= kWrecksWithin
                              : films[k].kind == blast.kind && std::fabs(late) <= kThrowsLate && apart <= kThrowsBlastWithin;
      if (fits) pairs.push_back({std::fabs(late), apart, i, k});
    }
  }
  std::sort(pairs.begin(), pairs.end());
  for (const auto& [late, apart, i, k] : pairs) {
    if (!had[i] && !done[k]) had[i] = done[k] = true;
  }
  for (size_t i = 0; i < blasts.size(); ++i) {
    const double frame = std::round(blasts[i].seconds * rate);
    if (had[i] || !(frame >= 0)) continue;
    WorldBlast& one = out.emplace_back();
    one.frame = static_cast<int>(frame);
    one.kind = blasts[i].kind;
    std::copy_n(blasts[i].at, 3, one.at);
    one.size = std::clamp(blasts[i].size, kLeastBlastSize, kMostBlastSize);
    one.by = by;
  }
  SortBlasts(&out);
  return out;
}

int PlaceBlast(std::vector<WorldBlast>* blasts, WorldBlast one, int was) {
  for (const float at : one.at) {
    if (!(std::fabs(at) < 1e6f)) return -1;
  }
  const bool moves = was >= 0 && was < static_cast<int>(blasts->size());
  if (!moves && std::count_if(blasts->begin(), blasts->end(), PlacedBlast) >= kMostPlacedBlasts) return -1;
  one.frame = std::max(0, one.frame);
  one.kind = std::clamp(one.kind, 0, kLastBlastKind);
  one.size = std::isfinite(one.size) ? std::clamp(one.size, kLeastBlastSize, kMostBlastSize) : 1.0f;
  one.by = one.ride = 0;
  if (moves) blasts->erase(blasts->begin() + was);
  const auto behind = std::upper_bound(blasts->begin(), blasts->end(), one, [](const WorldBlast& a, const WorldBlast& b) { return a.frame < b.frame; });
  return static_cast<int>(blasts->insert(behind, one) - blasts->begin());
}

bool HasBlast(const Shot& shot, const WorldBlast& blast) { return HasWhose(shot, blast.by, blast.ride); }

Landed LaunchedFlight(const float from[3], const float at[3]) {
  constexpr float kFast = 38.0f, kFalls = 9.81f;   // metres a second
  constexpr int kSteps = 24;
  constexpr float kTumbles = 14.0f, kLies = 1.5707963f;   // radians a second, and flat
  Landed way;
  way.after = static_cast<float>(kSmokeAfterTheShot) + 6.0f;
  const float along[3] = {at[0] - from[0], at[1] - from[1], at[2] - from[2]};
  const float air = std::clamp(std::hypot(along[0], along[2]) / kFast, 0.15f, 3.0f), facing = std::atan2(-along[0], -along[2]);
  for (int i = 0; i <= kSteps; ++i) {
    const float share = static_cast<float>(i) / kSteps, t = air * share;
    FlightKey& key = way.flight.emplace_back();
    key.after = t;
    for (int k = 0; k < 3; ++k) key.at[k] = from[k] + along[k] * share;
    key.at[1] += kFalls * t * (air - t) / 2;
    key.turn[0] = i == kSteps ? kLies : std::remainder(kTumbles * t, 6.2831853f);
    key.turn[2] = facing;
  }
  return way;
}

namespace {
// The smoke of the shots whose own nobody saw go off (kSmokeLauncher).
void AddLaunchedSmoke(const Shot& shot, int fps, std::vector<WorldBlast>* out) {
  constexpr int kSmoke = 13;
  constexpr double kAsLate = 0.35;   // seconds
  std::vector<bool> had(out->size(), false);
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Actor || item.hidden) continue;
    for (const GunShot& fired : item.gun.shots) {
      if (fired.landed.known() || ShotWith(item.gun, fired, fps) != kSmokeLauncher) continue;
      const double due = fired.frame + kSmokeAfterTheShot * fps;
      size_t its = had.size();
      for (size_t i = 0; i < had.size(); ++i) {
        const double late = std::fabs((*out)[i].frame - due);
        if (!had[i] && (*out)[i].kind == kSmoke && late <= kAsLate * fps && (its == had.size() || late < std::fabs((*out)[its].frame - due))) its = i;
      }
      if (its < had.size()) {
        had[its] = true;
        continue;
      }
      WorldBlast& one = out->emplace_back();
      one.frame = static_cast<int>(std::lround(due));
      one.kind = kSmoke;
      std::copy_n(fired.at, 3, one.at);
      one.by = item.id;
    }
  }
}
}  // namespace

std::vector<WorldBlast> AllBlasts(const Shot& shot, int fps) {
  std::vector<WorldBlast> out = shot.blasts;
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Actor || item.hidden) continue;
    for (const GunShot& thrown : item.gun.shots) {
      if (!thrown.landed.known() || thrown.landed.blast == kNoBlast) continue;
      WorldBlast& one = out.emplace_back();
      one.frame = GoesOffAt(thrown, fps);
      one.kind = thrown.landed.blast;
      std::copy_n(thrown.landed.at, 3, one.at);
      one.by = item.id;
    }
  }
  AddLaunchedSmoke(shot, std::max(1, fps), &out);
  return out;
}

void SortBlasts(std::vector<WorldBlast>* blasts) {
  std::stable_sort(blasts->begin(), blasts->end(), [](const WorldBlast& a, const WorldBlast& b) { return a.frame < b.frame; });
}

void CarryBlasts(std::vector<WorldBlast>* blasts, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps) {
  if (by == 0) return;
  const std::vector<WorldBlast> theirs = TakeOut(blasts, by);
  if (!theirs.empty()) PutBack(blasts, theirs, CarryFrames(FramesOf(theirs), was, now, fps));
}

void CarryBlasts(Document* doc, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, const char* label, const char* gesture) {
  if (!HasAny(*doc, by)) return;
  std::vector<WorldBlast> blasts = doc->shot().blasts;
  CarryBlasts(&blasts, by, was, now, std::max(1, doc->film().fps));
  Keep(doc, std::move(blasts), label, gesture);
}

void PlaceBlasts(std::vector<WorldBlast>* blasts, const Item& before, const Walk& take, const std::vector<WorldBlast>& taken, int fps,
                 const GaitTable& gaits, const WalkRestart* restart) {
  std::vector<WorldBlast> theirs = TakeOut(blasts, before.id);
  if (theirs.empty() && taken.empty()) return;
  const std::vector<int> frames = PlaceFrames(before, FramesOf(theirs), take, FramesOf(taken), fps, gaits, restart);
  theirs.insert(theirs.end(), taken.begin(), taken.end());
  for (WorldBlast& one : theirs) one.by = before.id;
  PutBack(blasts, theirs, frames);
}

int RoomToShift(const std::vector<WorldBlast>& blasts, int by, int frames) {
  for (const WorldBlast& one : blasts) {
    if (by != 0 && OnFoot(one, by)) frames = std::max(frames, -one.frame);
  }
  return frames;
}

void ShiftBlasts(std::vector<WorldBlast>* blasts, int by, int frames) {
  for (WorldBlast& one : *blasts) {
    if (by != 0 && OnFoot(one, by)) one.frame = std::max(0, one.frame + frames);
  }
  SortBlasts(blasts);
}

void ShiftBlasts(Document* doc, int by, int frames, const char* label, const char* gesture) {
  if (!HasAny(*doc, by)) return;
  std::vector<WorldBlast> blasts = doc->shot().blasts;
  ShiftBlasts(&blasts, by, frames);
  Keep(doc, std::move(blasts), label, gesture);
}

void CarryRideBlasts(std::vector<WorldBlast>* blasts, int vehicle, const std::vector<Drive>& was, const std::vector<Drive>& now) {
  const DriveMoved moved = RecordedDriveMoved(was, now);
  if (vehicle == 0) return;
  if (moved.gone) {
    blasts->erase(std::remove_if(blasts->begin(), blasts->end(), [&](const WorldBlast& one) { return one.ride == vehicle; }), blasts->end());
    return;
  }
  for (WorldBlast& one : *blasts) {
    if (one.ride == vehicle) one.frame = std::max(0, one.frame + moved.by);
  }
  SortBlasts(blasts);
}

void CarryRideBlasts(Document* doc, int vehicle, const std::vector<Drive>& was, const std::vector<Drive>& now, const char* label, const char* gesture) {
  std::vector<WorldBlast> blasts = doc->shot().blasts;
  CarryRideBlasts(&blasts, vehicle, was, now);
  Keep(doc, std::move(blasts), label, gesture);
}

void TrimBlasts(std::vector<WorldBlast>* blasts, int first, int end) {
  std::vector<WorldBlast> kept;
  for (WorldBlast one : *blasts) {
    if (one.frame < first || one.frame >= end) continue;
    one.frame -= first;
    kept.push_back(one);
  }
  *blasts = std::move(kept);
}

bool LeavesACloud(int kind) { return kind == 13 || kind == 14; }   // the smoke grenade's and the launcher's, and the gas grenade's

std::vector<size_t> CloudsStanding(const std::vector<WorldBlast>& blasts, double frame, int fps, const std::vector<BlastList::One>& running) {
  std::vector<size_t> out;
  for (size_t i = 0; i < blasts.size(); ++i) {
    const WorldBlast& one = blasts[i];
    if (!LeavesACloud(one.kind) || one.frame >= std::floor(frame) || one.frame <= frame - kCloudLasts * std::max(1, fps)) continue;
    const auto is_it = [&](const BlastList::One& now) {
      return now.blast.kind == one.kind && std::hypot(now.blast.at[0] - one.at[0], now.blast.at[1] - one.at[1], now.blast.at[2] - one.at[2]) <= kSameCloud;
    };
    if (std::none_of(running.begin(), running.end(), is_it)) out.push_back(i);
  }
  std::stable_sort(out.begin(), out.end(), [&](size_t a, size_t b) { return blasts[a].frame < blasts[b].frame; });
  return out;
}

std::vector<size_t> CloudsAhead(const std::vector<WorldBlast>& blasts, double frame, int fps, const std::vector<RunningBlast>& running) {
  std::vector<size_t> out;
  for (size_t i = 0; i < running.size(); ++i) {
    if (!LeavesACloud(running[i].kind)) continue;
    bool films = false, stands = false;
    for (const WorldBlast& one : blasts) {
      if (one.kind != running[i].kind || Apart(one.at, running[i].at) > kSameCloud) continue;
      films = true;
      stands = stands || (one.frame <= frame && one.frame > frame - kCloudLasts * std::max(1, fps));
    }
    if (films && !stands) out.push_back(i);
  }
  return out;
}

void WorldBlastClock::PutAt(double now) {
  at_ = now;
  from_ = static_cast<int>(std::floor(now));
  off_.clear();
  elsewhere_ = true;
}

void WorldBlastClock::Stands(double now) {
  if (now != at_) PutAt(now);
}

void WorldBlastClock::RanOn(double now) {
  constexpr double kOneStep = 20;   // frames
  if (now - at_ > kOneStep || now < at_) PutAt(now);
  else at_ = now;
}

void WorldBlastClock::Pass(const std::vector<WorldBlast>& blasts, double until, std::vector<size_t>* out) {
  for (size_t i = 0; i < blasts.size(); ++i) {
    const WorldBlast& one = blasts[i];
    if (one.frame > until || one.frame < from_ || std::any_of(off_.begin(), off_.end(), [&](const WorldBlast& went) { return SameOne(went, one); })) continue;
    out->push_back(i);
    off_.push_back(one);
  }
}

std::vector<size_t> WorldBlastClock::Runs(const std::vector<WorldBlast>& blasts, const Step& step) {
  std::vector<size_t> out;
  if (step.begins_again >= 0) {
    PutAt(step.now - step.begins_again <= step.within && step.now >= step.begins_again ? step.begins_again : step.now);
  } else if (at_ < 0 || step.now - at_ > step.within || at_ - step.now >= 1) {
    PutAt(step.now);
  }
  if (step.now < at_) return out;   // back by less than a frame: what it passed is not passed again
  at_ = step.now;
  Pass(blasts, step.begins_again >= 0 ? step.now : std::max(step.now, step.ends), &out);
  from_ = static_cast<int>(std::floor(step.now));
  off_.erase(std::remove_if(off_.begin(), off_.end(), [&](const WorldBlast& one) { return one.frame < from_; }), off_.end());
  return out;
}

void WorldBlastClock::Forget() { *this = WorldBlastClock{}; }

bool WorldBlastClock::WentElsewhere() { return std::exchange(elsewhere_, false); }

}  // namespace gta6d
