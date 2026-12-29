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

// The game's numbers of the weapons that fire a rocket or a grenade, which nothing follows as it flies, and of those that are
// thrown and go off without anybody's doing: the sticky bomb does not.
constexpr uint32_t kLaunchers[] = {0x9C7767FE, 0x7115D13A, 0x1FEF3CBD, 0x9A605B86};
constexpr uint32_t kGoOffByThemselves[] = {0x82ACE2D4, 0xC24E18BF, 0x517AB3F0};
constexpr int kStickys = 1;   // ... and its explosion's

// Whether an explosion of this kind may be that of something nobody saw go off.
bool MayBeIts(FilmsOwnBlast::Unseen what, int kind) {
  constexpr int fired[] = {0, 1, 21, 37, 38, 40};
  return what == FilmsOwnBlast::Unseen::kFired ? Among(kind, fired) : ThrownBlast(kind) && kind != kStickys;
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
  // A car, a plane, a boat, a train, a motorcycle, a tanker, a lorry, a helicopter, an electric car.
  constexpr int kinds[] = {5, 6, 11, 17, 35, 39, 45, 56, 61};
  return Among(kind, kinds);
}

bool ThrownBlast(int kind) {
  // Nor a pump's, a jet's, a hydrant's, a bullet's, a canister's of any size, an extinguisher's, a bird's, a petrol can's, paint or a barrel's.
  constexpr int not_thrown[] = {7, 8, 9, 10, 12, 15, 16, 19, 20, 36, 41, 42, 43, 44, 46, 48, 49, 52, 55};
  return kind >= 0 && kind <= kLastBlastKind && !VehiclesBlast(kind) && !Among(kind, not_thrown);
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

size_t BlastList::Look(const std::vector<RunningBlast>& running, double now) {
  if (now != now_) ++look_;
  now_ = now;
  const bool before = std::exchange(anew_, false);
  size_t fresh = 0;
  for (const RunningBlast& one : running) {
    const auto had = std::find_if(had_.begin(), had_.end(), [&](const Had& known) { return SameBlast(known.blast, one); });
    if (had != had_.end()) {
      had->look = look_;
      continue;
    }
    had_.push_back({one, look_});
    const auto asked = std::find_if(asked_.begin(), asked_.end(), [&](const Ask& ask) { return Fits(one, ask.kind, ask.at); });
    const bool ours = asked != asked_.end();
    if (ours) asked_.erase(asked);
    if (before) continue;
    all_.push_back({one, now, ours, false});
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

bool BlastList::Claim(int kind, const float at[3], float within, double from) {
  One* nearest = nullptr;
  std::pair<bool, float> best;
  for (One& one : all_) {
    if (one.ours || one.taken || one.blast.kind != kind || one.since < from) continue;
    const std::pair<bool, float> apart{one.blast.echo, Apart(one.blast.at, at)};
    if (!(apart.second <= (one.blast.echo ? std::min(within, kOursWithin) : within)) || (nearest && !(apart <= best))) continue;
    best = apart;
    nearest = &one;
  }
  if (nearest) nearest->taken = true;
  return nearest != nullptr;
}

void AddThrown(const Gunplay& gun, const std::vector<GunSample>& ticks, int fps, std::vector<FilmsOwnBlast>* films) {
  constexpr float kAnywhere = 1e9f, kLostWithin = 25.0f;   // metres: one lost in the air flies on
  const double rate = std::max(1, fps);
  for (const GunShot& shot : gun.shots) {
    FilmsOwnBlast one;
    if (shot.landed.known() && shot.landed.blast != kNoBlast) {
      one.frame = shot.frame + static_cast<double>(shot.landed.after) * rate;
      std::copy_n(shot.landed.at, 3, one.at);
      one.kind = shot.landed.blast;
      films->push_back(one);
      continue;
    }
    const uint32_t with = ShotWith(gun, shot, fps);
    const bool fired = Among(with, kLaunchers);
    if (!fired && !Among(with, kGoOffByThemselves)) continue;
    one.frame = shot.frame;
    one.unseen = fired ? FilmsOwnBlast::Unseen::kFired : FilmsOwnBlast::Unseen::kThrown;
    one.within = kAnywhere;
    if (!fired && shot.landed.known()) {
      std::copy_n(shot.landed.at, 3, one.at);
      one.within = kLostWithin;
      one.nearest = true;
    } else if (!fired) {
      for (const GunSample& tick : ticks) {
        if (!tick.has_from || std::fabs(tick.seconds * rate - shot.frame) > 1) continue;
        std::copy_n(tick.from, 3, one.at);
        one.within = kThrowReach + kThrowsBlastWithin;
        break;
      }
    }
    films->push_back(one);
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
      if (films[k].unseen != FilmsOwnBlast::Unseen::kNo) continue;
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
  // What nobody saw go off has one of those that are left, in the order it was fired or thrown: played, it goes off by itself.
  std::vector<size_t> unseen;
  for (size_t k = 0; k < films.size(); ++k) {
    if (films[k].unseen != FilmsOwnBlast::Unseen::kNo) unseen.push_back(k);
  }
  std::stable_sort(unseen.begin(), unseen.end(), [&](size_t a, size_t b) { return films[a].frame < films[b].frame; });
  for (const size_t k : unseen) {
    size_t its = blasts.size();
    double best = 0;
    for (size_t i = 0; i < blasts.size(); ++i) {
      const double after = blasts[i].seconds - films[k].frame / rate;
      const float apart = Apart(films[k].at, blasts[i].at);
      if (had[i] || after < -0.5 / rate || after > kFuseBurns || !MayBeIts(films[k].unseen, blasts[i].kind) || !(apart <= films[k].within)) continue;
      const double far_off = films[k].nearest ? apart : after;
      if (its != blasts.size() && far_off >= best) continue;
      its = i;
      best = far_off;
    }
    if (its != blasts.size()) had[its] = true;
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

bool HasBlast(const Shot& shot, const WorldBlast& blast) { return HasWhose(shot, blast.by, blast.ride); }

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
