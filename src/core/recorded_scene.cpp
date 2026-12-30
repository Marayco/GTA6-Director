#include "core/recorded_scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <iterator>
#include <unordered_map>
#include <unordered_set>

#include "core/away.h"
#include "core/brief_visits.h"
#include "core/drive_plan.h"
#include "core/film_io.h"
#include "core/followed_places.h"
#include "core/leads.h"
#include "core/leaps.h"
#include "core/ride.h"
#include "core/story.h"

namespace gta6d {
namespace {

float Apart(const WalkPoint& a, const WalkPoint& b) {
  return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

// How near the track came to the person, metres, each of its ticks held against where the person was just then (`path`: InTime). One
// that drives far ahead of them on the same road goes over every place they come to later, and never was near.
float Nearest(const std::vector<BodySample>& part, const std::vector<BodySample>& path) {
  if (path.empty() || part.empty()) return 0;
  float nearest = 1e9f;
  const auto later = [](double seconds, const BodySample& sample) { return seconds < sample.seconds; };
  auto then = std::upper_bound(path.begin(), path.end(), part.front().seconds, later);
  if (then != path.begin()) --then;
  for (const BodySample& sample : part) {
    while (then + 1 != path.end() && (then + 1)->seconds <= sample.seconds) ++then;
    nearest = std::min(nearest, Apart(sample.place, then->place));
  }
  return nearest;
}

// The way the person went in the order of time, its seconds from the recording's start.
std::vector<BodySample> InTime(std::vector<BodySample> path) {
  std::stable_sort(path.begin(), path.end(), [](const BodySample& a, const BodySample& b) { return a.seconds < b.seconds; });
  const double began = path.empty() ? 0 : path.front().seconds;
  for (BodySample& sample : path) sample.seconds -= began;
  return path;
}

// How much of the picture somebody could be, a value for each second they are there: all of it beside the person, half at
// `half_at` metres from where the person is then.
struct Around {
  int from = 0;
  std::vector<float> seconds;
  std::vector<float> crowd;   // how much of the others who are there counts against them in that second, 0 to 1
  bool close = false;         // a vehicle that came within kCameClose
};
// Beside the person a crowd is what there is to see: the fifth in a room was worth less than somebody alone in the street 50 m
// off, at another time, and a bank had half its people in the film.
float CrowdCounts(float away) {
  return kCrowdCounts + (1.0f - kCrowdCounts) * std::clamp((away - kCrowdIsNear) / (kCrowdIsFar - kCrowdIsNear), 0.0f, 1.0f);
}
void AddTo(Around* around, const std::vector<BodySample>& part, const std::vector<BodySample>& path, float half_at, bool on_foot = false) {
  size_t at = 0;
  for (const BodySample& sample : part) {
    const int second = static_cast<int>(std::floor(std::max(0.0, sample.seconds)));
    if (around->seconds.empty()) around->from = second;
    const int index = second - around->from;
    if (index < 0 || index < static_cast<int>(around->seconds.size())) continue;   // one look a second
    float share = 1, crowd = 1;
    if (!path.empty()) {
      while (at + 1 < path.size() && path[at + 1].seconds <= sample.seconds) ++at;
      const float metres = Apart(sample.place, path[at].place), away = metres / half_at;
      share = 1.0f / (1.0f + away * away);
      if (on_foot) crowd = CrowdCounts(metres);
    }
    around->seconds.resize(static_cast<size_t>(index), 0.0f);
    around->seconds.push_back(share);
    around->crowd.resize(static_cast<size_t>(index), 1.0f);
    around->crowd.push_back(crowd);
  }
}

void AreThere(const Around& one, std::vector<float>* there) {
  const size_t from = static_cast<size_t>(one.from);
  if (there->size() < from + one.seconds.size()) there->resize(from + one.seconds.size(), 0.0f);
  for (size_t s = 0; s < one.seconds.size(); ++s) (*there)[from + s] += one.seconds[s] > 0 ? 1.0f : 0.0f;
}

// Picks at most `room` of `from`, the one that adds most first: beside one other a second of it is worth half, beside two a
// third (Around::crowd: less is taken from who is near). `beside`: how many others are there in each second already, and then with
// these. `brief`: by what a second of theirs is worth, however few they are (core/brief_visits.h). `at_once`: none in whose time so many
// are there in some second already, but for Around::close; 0: any.
std::vector<size_t> MostAround(const std::vector<Around>& all, std::vector<size_t> from, int room, std::vector<float>* beside = nullptr, bool brief = false,
                               int at_once = 0) {
  std::vector<size_t> picked;
  std::vector<float> nobody;
  std::vector<float>& there = beside ? *beside : nobody;
  while (!from.empty() && static_cast<int>(picked.size()) < room) {
    size_t best = 0;
    float most = -1;
    for (size_t i = 0; i < from.size(); ++i) {
      const Around& one = all[from[i]];
      float worth = 0;
      for (size_t s = 0; s < one.seconds.size(); ++s) {
        const size_t second = static_cast<size_t>(one.from) + s;
        worth += one.seconds[s] / (1.0f + one.crowd[s] * (second < there.size() ? there[second] : 0.0f));
      }
      if (brief) worth = WorthOfABriefOne(worth, SecondsThere(one.seconds));
      if (worth > most) {
        most = worth;
        best = i;
      }
    }
    const Around& one = all[from[best]];
    bool fits = true;
    for (size_t s = static_cast<size_t>(one.from); at_once > 0 && s < std::min(there.size(), static_cast<size_t>(one.from) + one.seconds.size()); ++s) {
      fits = fits && (one.close || there[s] < static_cast<float>(at_once));
    }
    if (fits) {
      AreThere(one, &there);
      picked.push_back(from[best]);
    }
    from.erase(from.begin() + static_cast<std::ptrdiff_t>(best));
  }
  return picked;
}
constexpr float kVehicleHalfAt = 60.0f;
constexpr float kPersonHalfAt = 25.0f;

// The same of people on foot, with some of the places for those who were near for a short time.
std::vector<size_t> MostOnFoot(const std::vector<Around>& all, const std::vector<size_t>& from, int room, std::vector<float>* beside) {
  std::vector<size_t> picked = MostAround(all, from, room - PlacesOfTheBrief(room, static_cast<int>(from.size())), beside);
  double usual = 0;
  for (const size_t i : picked) usual += static_cast<double>(SecondsThere(all[i].seconds)) / static_cast<double>(picked.size());
  constexpr float kNear = 1.0f / (1.0f + kCrowdIsFar * kCrowdIsFar / (kPersonHalfAt * kPersonHalfAt));
  for (const bool brief : {true, false}) {   // what those leave goes to anybody
    std::vector<size_t> some;
    for (const size_t i : from) {
      const std::vector<float>& there = all[i].seconds;
      if (std::find(picked.begin(), picked.end(), i) != picked.end()) continue;
      if (!brief || (ThereBriefly(SecondsThere(there), usual) && *std::max_element(there.begin(), there.end()) >= kNear)) some.push_back(i);
    }
    for (const size_t i : MostAround(all, some, room - static_cast<int>(picked.size()), beside, brief)) picked.push_back(i);
  }
  return picked;
}

// Says of somebody who does not come into the film where they were nearest, if that was `within` so many metres: how far they were
// from the person at the same moment, not from anywhere the person ever was.
void Tell(std::vector<LeftOut>* told, const OtherTrack& track, const std::vector<BodySample>& path, LeftOutFor why, float within = kToldWithin) {
  constexpr double kEvery = 0.2;   // seconds
  if (path.empty() || track.samples.empty()) return;
  LeftOut one;
  one.away = within;
  bool near_by = false;
  size_t at = 0;
  double looked = -1e9;
  for (const OtherSample& sample : track.samples) {
    if (sample.body.seconds - looked < kEvery) continue;
    looked = sample.body.seconds;
    while (at + 1 < path.size() && path[at + 1].seconds <= looked) ++at;
    const float away = Apart(sample.body.place, path[at].place);
    if (!(away < one.away)) continue;
    near_by = true;
    one.away = away;
    one.at = looked;
    one.place = sample.body.place;
  }
  if (!near_by) return;
  one.kit = track.kit;
  one.key = track.key;
  one.why = why;
  one.from = track.samples.front().body.seconds;
  one.until = track.samples.back().body.seconds;
  told->push_back(std::move(one));
}

// Whether the game put somebody or something elsewhere between two samples, and they did not move there.
bool PutElsewhere(const BodySample& was, const BodySample& now, bool on_foot) {
  const float gap = static_cast<float>(now.seconds - was.seconds), far_off = Apart(was.place, now.place);
  if (!on_foot) return far_off > kVehicleFastest * gap;
  return far_off > std::max({kPersonFastest * gap, std::min(kVehicleFastest * gap, kThrownAtMost), kHasNotMoved});
}

const Item* ItemOf(const Shot& shot, int id) {
  for (const Item& item : shot.items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

}  // namespace

std::map<int, std::string> FirstAtTheWheel(const std::vector<OtherTrack>& tracks) {
  std::map<int, std::string> names;
  int last = -1;   // whose driver was looked up last: they stay in it for many samples
  for (const OtherTrack& track : tracks) {
    if (track.vehicle) continue;
    for (const OtherSample& sample : track.samples) {
      if (sample.seat != 0 || sample.car < 0 || sample.car == last) continue;
      last = sample.car;
      names.try_emplace(last, track.name);
    }
  }
  return names;
}

std::vector<BodySample> PlayablePart(const OtherTrack& track, double with) {
  std::vector<BodySample> best, piece;
  bool found = false;   // `best` has `with` in it
  const auto done = [&] {
    const double length = piece.size() < 2 ? 0.0 : piece.back().seconds - piece.front().seconds;
    const double had = best.size() < 2 ? 0.0 : best.back().seconds - best.front().seconds;
    const bool has = with >= 0 && length >= kOtherLeastSeconds && piece.front().seconds <= with && piece.back().seconds >= with;
    if (has || (length > had && !found)) best = piece;
    found = found || has;
    piece.clear();
  };
  for (const OtherSample& sample : track.samples) {
    if (!track.vehicle && sample.seated) {
      done();
      continue;
    }
    if (!piece.empty()) {
      const BodySample& last = piece.back();
      const double gap = sample.body.seconds - last.seconds;
      if (!(gap > 0)) continue;   // not after the one before: left out
      if (gap > kOtherMostGap && track.stood && Apart(last.place, sample.body.place) <= kThrownAtMost) {
        BodySample stands = last;   // it gave its place to others for a while, and is hit again when it comes back
        stands.seconds = sample.body.seconds - kPutThereWithin;
        stands.burnout = stands.horn = false;
        stands.wheels = {};
        stands.rotor = -1;
        piece.push_back(stands);
      } else if (gap > kOtherMostGap || PutElsewhere(last, sample.body, !track.vehicle)) {
        done();
      }
    }
    piece.push_back(sample.body);
  }
  done();
  if (best.size() < 2 || best.back().seconds - best.front().seconds < kOtherLeastSeconds) best.clear();
  return best;
}

namespace {

constexpr int kOnFoot = -1;
constexpr int kInNoVehicleOfTheFilm = -2;

struct Tick {
  const BodySample* body = nullptr;
  int car = kOnFoot;
  int seat = 0;
};

// The track's ticks in the order of time, each with where they were: a seated one of an unknown vehicle is in the one
// they were in the tick before, one of an unknown seat on the one they had in that vehicle. Who was never seen on a seat
// of it (they only tried to get in) was on foot.
std::vector<Tick> TicksOf(const OtherTrack& track, const std::vector<int>& cars) {
  std::vector<Tick> ticks;
  std::vector<int> from;   // the vehicle as it was seen
  for (const OtherSample& sample : track.samples) {
    if (!ticks.empty() && !(sample.body.seconds > ticks.back().body->seconds)) continue;   // not after the one before
    Tick tick;
    tick.body = &sample.body;
    tick.seat = sample.seated ? sample.seat : 0;
    int car = sample.seated ? sample.car : kOnFoot;
    if (sample.seated && car < 0) car = !from.empty() && from.back() != kOnFoot ? from.back() : kInNoVehicleOfTheFilm;
    from.push_back(car);
    tick.car = car >= 0 && std::find(cars.begin(), cars.end(), car) == cars.end() ? kInNoVehicleOfTheFilm : car;
    ticks.push_back(tick);
  }
  for (size_t i = 0; i < ticks.size();) {
    size_t end = i;
    int known = -1;
    for (; end < ticks.size() && ticks[end].car == ticks[i].car; ++end) {
      if (known < 0) known = ticks[end].seat;
    }
    if (ticks[i].car >= 0) {
      for (size_t k = i; k < end; ++k) {
        if (known < 0) ticks[k].car = kOnFoot;
        else if (ticks[k].seat >= 0) known = ticks[k].seat;
        ticks[k].seat = std::max(0, known);
      }
    }
    i = end;
  }
  return ticks;
}

double Lasts(const std::vector<Tick>& ticks) { return ticks.size() < 2 ? 0.0 : ticks.back().body->seconds - ticks.front().body->seconds; }

// Leaves out the ticks on foot of who was in a vehicle and was out of it for less than kTakenWithin, then never seen again or
// only in that vehicle again. They never got out: the game takes its people out of a vehicle nobody looks at, and away in the
// next tick. The second of the first of those ticks when they were not seen again, else below 0.
double WithoutTakenOut(std::vector<Tick>* ticks) {
  std::vector<Tick> kept;
  double taken = -1;
  for (size_t i = 0; i < ticks->size();) {
    size_t end = i;
    while (end < ticks->size() && (*ticks)[end].car == (*ticks)[i].car) ++end;
    const Tick& first = (*ticks)[i];
    const int before = i > 0 ? (*ticks)[i - 1].car : kOnFoot;
    const bool over = end == ticks->size();
    const bool out = first.car == kOnFoot && before >= 0 && (over || (*ticks)[end].car == before) &&
                     (*ticks)[end - 1].body->seconds - first.body->seconds < kTakenWithin;
    if (!out) kept.insert(kept.end(), ticks->begin() + static_cast<std::ptrdiff_t>(i), ticks->begin() + static_cast<std::ptrdiff_t>(end));
    taken = out && over ? first.body->seconds : -1;
    i = end;
  }
  *ticks = std::move(kept);
  return taken;
}

// Whether they were at the wheel of a vehicle; one tick is none (PartsOf).
bool AtAWheel(const std::vector<Tick>& ticks) {
  return std::count_if(ticks.begin(), ticks.end(), [](const Tick& tick) { return tick.car >= 0 && tick.seat == 0; }) >= 2;
}

// The stretches without a vehicle the film has not and, but for one who is there for `all` of it, without a jump, or a gap in
// which they were not in one vehicle all along. Those are `least` seconds long, or, with somebody at a wheel, shorter: the
// vehicle is in the film.
std::vector<std::vector<Tick>> VisitsOf(const std::vector<Tick>& ticks, bool all, double least) {
  std::vector<std::vector<Tick>> visits;
  std::vector<Tick> piece;
  // One the game puts elsewhere twice within a second, as the cuts of a scene do, is there all the time: a short piece stays
  // when it is between two jumps and what comes before and after it stays.
  std::vector<std::vector<Tick>> between;   // since the last one that stays
  bool stays = false;                       // there is one, and only jumps since
  const auto done = [&](bool jumps = false) {
    if (piece.size() >= 2 && (all || Lasts(piece) >= least || AtAWheel(piece))) {
      if (stays) visits.insert(visits.end(), between.begin(), between.end());
      between.clear();
      visits.push_back(piece);
      stays = true;
    } else if (piece.size() >= 2) {
      between.push_back(piece);
    }
    if (!jumps) {
      between.clear();
      stays = false;
    }
    piece.clear();
  };
  for (const Tick& tick : ticks) {
    if (tick.car == kInNoVehicleOfTheFilm) {
      done();
      continue;
    }
    if (!piece.empty() && !all) {
      const Tick& last = piece.back();
      const bool stayed = tick.car >= 0 && tick.car == last.car;
      if (!stayed && tick.body->seconds - last.body->seconds > kOtherMostGap) done();
      else if (!stayed && PutElsewhere(*last.body, *tick.body, tick.car == kOnFoot && last.car == kOnFoot)) done(true);
    }
    piece.push_back(tick);
  }
  done();
  return visits;
}

}  // namespace

std::vector<BodySample> WalkedOver(const std::vector<BodySample>& samples, bool vehicle) {
  std::vector<BodySample> out;
  out.reserve(samples.size());
  // Who was put elsewhere from one sample to the next did not go there either.
  std::vector<bool> leapt(samples.size(), false);
  if (!vehicle) {
    std::vector<WayPoint> way;
    way.reserve(samples.size());
    for (const BodySample& sample : samples) way.push_back({sample.seconds, {sample.place[0], sample.place[1], sample.place[2]}, true});
    for (const size_t at : LeapsOf(way, kOtherMostGap)) leapt[at] = true;
  }
  for (size_t i = 0; i < samples.size(); ++i) {
    const BodySample& sample = samples[i];
    if (!out.empty()) {
      const BodySample& last = out.back();
      const double gap = sample.seconds - last.seconds;
      const bool long_gone = gap > kLongGone;
      const float fastest = vehicle ? (long_gone ? 0.0f : kVehicleFastest) : long_gone ? kWalksOnAt : kPersonFastest;
      if (leapt[i] || (gap > kOtherMostGap && Apart(sample.place, last.place) > std::max(fastest * static_cast<float>(gap), kHasNotMoved))) {
        BodySample stands = last;
        stands.seconds = sample.seconds - (leapt[i] ? std::min(kLeaptWithin, gap * 0.5) : kPutThereWithin);
        // A jump that goes on over a cut is no other one after it. The heading is another by its last bit: a second look at
        // somebody the game had only not moved yet, as it does with those far off, may be left out of a walk, and not this one,
        // which says when they went.
        if (leapt[i]) stands.heading = std::nextafter(stands.heading, 10.0f);
        else stands.jumping = stands.climbing = false;
        stands.burnout = stands.horn = false;
        stands.wheels = {};
        stands.rotor = -1;
        out.push_back(stands);
      }
    }
    out.push_back(sample);
  }
  return out;
}

std::vector<BodySample> WithEngine(const std::vector<BodySample>& samples, const std::vector<EngineRead>& reads) {
  std::vector<BodySample> out;
  out.reserve(samples.size() + reads.size());
  size_t next = 0;
  for (size_t i = 0; i < samples.size(); ++i) {
    while (next < reads.size() && reads[next].seconds <= samples[i].seconds) ++next;
    out.push_back(samples[i]);
    const bool last = i + 1 == samples.size();
    for (; next < reads.size() && (last || reads[next].seconds < samples[i + 1].seconds); ++next) {
      const EngineRead& read = reads[next];
      if (read.on == out.back().engine) continue;
      if (last) {
        if (!read.on && read.seconds - samples[i].seconds <= kEngineStopsWithin) {
          out.back().engine = false;
          if (out.size() > 1) out[out.size() - 2].engine = false;
        }
        return out;
      }
      BodySample stands = out.back();
      stands.seconds = read.seconds;
      stands.engine = read.on;
      stands.radio = stands.radio && read.on;
      stands.horn = stands.horn && read.seconds - samples[i].seconds <= kOtherMostGap;
      stands.jumping = stands.climbing = stands.burnout = false;
      stands.wheels = {};
      stands.rotor = -1;
      out.push_back(stands);
    }
  }
  return out;
}

// How long one who was seen for a single tick before they died is there alive, seconds; and how long before that tick a shot
// at them may have been the one that killed them.
static constexpr double kDiesAfter = 0.05;
static constexpr double kShotBefore = 0.5;

// Whether somebody who fell at `samples[fell]` lived on after it, up to `samples[end]` (kStillFires, kGoesOn).
static bool LivedOn(const std::vector<OtherSample>& samples, const std::vector<GunSample>& gun, size_t fell, size_t end) {
  const double from = samples[fell].body.seconds, until = samples[end].body.seconds;
  if (std::any_of(gun.begin(), gun.end(), [&](const GunSample& shot) { return shot.shooting && shot.seconds > from + kStillFires && shot.seconds <= until; })) return true;
  const BodySample* lay = nullptr;
  for (size_t i = fell; i <= end; ++i) {
    const BodySample& body = samples[i].body;
    if (body.seconds < from + kFallTakes) continue;
    if (!lay) lay = &body;
    if (std::hypot(body.place[0] - lay->place[0], body.place[2] - lay->place[2]) > kGoesOn) return true;
  }
  return false;
}

double DownSince(const std::vector<OtherSample>& samples, const std::vector<GunSample>& gun) {
  size_t first = samples.size();
  while (first > 0 && samples[first - 1].down) --first;
  if (first == samples.size() || samples.back().body.seconds - samples[first].body.seconds < kDownAtLeast) return -1;
  if (LivedOn(samples, gun, first, samples.size() - 1)) return -1;
  return samples[first].body.seconds;
}

double FellAt(const std::vector<OtherSample>& samples, const std::vector<GunSample>& gun, double dead) {
  size_t end = samples.size();
  while (end > 0 && samples[end - 1].body.seconds > dead + kSameTick) --end;
  size_t fell = end;
  while (fell > 0 && samples[fell - 1].down) --fell;
  return fell == end || LivedOn(samples, gun, fell, end - 1) ? dead : std::min(dead, samples[fell].body.seconds);
}

namespace {

// One visit's ticks as parts.
std::vector<PersonPart> PartsOf(const std::vector<Tick>& ticks) {
  std::vector<PersonPart> parts;
  const auto one_tick_only = [](const PersonPart& part) { return part.car >= 0 && part.samples.size() < 2; };
  for (const Tick& tick : ticks) {
    const bool goes_on = !parts.empty() && parts.back().car == tick.car && (tick.car < 0 || parts.back().seat == tick.seat);
    if (!goes_on) {
      // One tick in a vehicle, or on another of its seats, is none.
      if (!parts.empty() && one_tick_only(parts.back())) {
        const BodySample alone = parts.back().samples.front();
        parts.pop_back();
        if (!parts.empty()) parts.back().samples.push_back(alone);
      }
      // On foot for a moment between two ticks on the same seat: they never got out.
      const size_t n = parts.size();
      if (n >= 2 && tick.car >= 0 && parts[n - 1].car < 0 && parts[n - 2].car == tick.car && parts[n - 2].seat == tick.seat &&
          tick.body->seconds - parts[n - 2].samples.back().seconds <= kOutOfItAtLeast) {
        parts.pop_back();
      }
    }
    if (parts.empty() || parts.back().car != tick.car || (tick.car >= 0 && parts.back().seat != tick.seat)) {
      PersonPart part;
      part.car = tick.car;
      part.seat = tick.seat;
      parts.push_back(part);
    }
    parts.back().samples.push_back(*tick.body);
  }
  if (!parts.empty() && one_tick_only(parts.back())) parts.pop_back();
  return parts;
}

}  // namespace

PersonWay WayOf(const OtherTrack& track, const std::vector<int>& cars) {
  PersonWay way;
  const bool all = track.with || track.fought || track.died >= 0;
  std::vector<Tick> ticks = TicksOf(track, cars);
  const double taken = track.died < 0 ? WithoutTakenOut(&ticks) : -1;   // who died on the way out lies there
  std::deque<BodySample> waits;   // where they stand meanwhile, each tick of it
  if (track.with) {
    for (size_t i = 0; i < ticks.size(); ++i) {
      Tick& tick = ticks[i];
      if (tick.car != kInNoVehicleOfTheFilm) continue;
      BodySample stands = i > 0 ? *ticks[i - 1].body : *tick.body;
      stands.seconds = tick.body->seconds;
      stands.jumping = stands.climbing = false;
      waits.push_back(stands);
      tick.body = &waits.back();
      tick.car = kOnFoot;
      tick.seat = 0;
      way.lost = true;
    }
  }
  for (const std::vector<Tick>& visit : VisitsOf(ticks, all, track.story >= kOfTheStory ? kStoryLeastSeconds : kOtherLeastSeconds)) {
    std::vector<PersonPart> parts = PartsOf(visit);
    if (!parts.empty() && !way.parts.empty()) parts.front().after_gone = true;
    way.parts.insert(way.parts.end(), std::make_move_iterator(parts.begin()), std::make_move_iterator(parts.end()));
  }
  if (way.parts.empty() || !(way.seconds() > 0)) return {};
  way.taken = way.parts.back().car >= 0 ? taken : -1;
  for (PersonPart& part : way.parts) {
    if (part.car < 0) part.samples = WalkedOver(part.samples);
  }
  return way;
}

std::string LeftOutText(const LeftOut& one) {
  const char* why = "over the most a film has";
  switch (one.why) {
    case LeftOutFor::kTooShort: why = "seen for too short a time"; break;
    case LeftOutFor::kLayDead: why = "lay there dead when first seen"; break;
    case LeftOutFor::kVehicle: why = "in a vehicle that is not in it"; break;
    case LeftOutFor::kMost: break;
    case LeftOutFor::kMostFighters: why = "fought, died or is of the story, but the film is full"; break;
    case LeftOutFor::kMostAnimals: why = "over the most animals a film has"; break;
    case LeftOutFor::kSeat: why = "somebody else had their seat all the time"; break;
    case LeftOutFor::kInTheFilm: why = "in the film"; break;
  }
  char text[256];
  std::snprintf(text, sizeof text, "%.80s, %.1f m off at %.1f s, at %.1f %.1f %.1f, seen from %.1f s to %.1f s: %s", one.kit.c_str(),
                one.away, one.at, one.place[0], one.place[1], one.place[2], one.from, one.until, why);
  return text;
}

std::vector<KeptOther> KeptOthers(const std::vector<OtherTrack>& tracks, const std::vector<BodySample>& path,
                                  const std::vector<GunSample>& gun, const std::vector<int>& own_cars, const KeptRoom& room, KeptCount* count,
                                  const std::vector<RanInto>& hits) {
  KeptCount counted;
  // The second it was run into; below 0: it was not.
  std::unordered_map<int, double> hit_by_key;
  hit_by_key.reserve(hits.size());
  for (const RanInto& one : hits) hit_by_key.try_emplace(one.key, one.at);
  const auto hit_at = [&](const OtherTrack& track) {
    if (!track.vehicle || track.key < 0) return -1.0;
    const auto hit = hit_by_key.find(track.key);
    return hit == hit_by_key.end() ? -1.0 : hit->second;
  };
  const std::vector<BodySample> went = InTime(path);
  std::vector<KeptOther> all;   // the vehicles, then the people
  // In the order of `all`: 3 goes with the person, 2 fought or dead, 1 a vehicle shot at, run into or of the police, or an animal shot at or dead.
  std::vector<int> first;
  const auto in_order = [&] {
    std::vector<size_t> order(all.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
      if (first[a] != first[b]) return first[a] > first[b];
      return all[a].nearest < all[b].nearest;
    });
    std::vector<KeptOther> sorted;
    std::vector<int> firsts;
    for (const size_t i : order) {
      sorted.push_back(std::move(all[i]));
      firsts.push_back(first[i]);
    }
    all = std::move(sorted);
    first = std::move(firsts);
  };

  const auto tell = [&](const OtherTrack& track, LeftOutFor why) {
    if (track.story > kOfTheStreet) Tell(&counted.story, track, went, why, 1e9f);
    else if (why != LeftOutFor::kInTheFilm) Tell(&counted.left_out, track, went, why);
  };

  // Those the person fought, those who died, and the characters of the story.
  std::unordered_set<int> gun_shot_targets, gun_aim_targets;
  for (const GunSample& sample : gun) {
    if (sample.target < 0) continue;
    if (sample.shooting) {
      gun_shot_targets.insert(sample.target);
      gun_aim_targets.insert(sample.target);
    } else if (sample.aiming) {
      gun_aim_targets.insert(sample.target);
    }
  }
  const auto aimed_at = [&](const OtherTrack& track) {
    if (track.key < 0) return false;
    return track.vehicle ? gun_shot_targets.count(track.key) != 0 : gun_aim_targets.count(track.key) != 0;
  };
  std::vector<bool> fought(tracks.size(), false);
  for (size_t i = 0; i < tracks.size(); ++i) {
    fought[i] = !tracks[i].vehicle && (tracks[i].story >= kOfTheStory || tracks[i].fought || tracks[i].died >= 0 || aimed_at(tracks[i]));
  }

  // Pre-index all shots by target key (sorted by timestamp) for O(log S) lived() and O(1) shot-at queries.
  std::unordered_map<int, std::vector<double>> shots_at_target;
  const auto index_shots = [&](const std::vector<GunSample>& samples) {
    for (const GunSample& sample : samples) {
      if (!sample.shooting || sample.target < 0) continue;
      auto& times = shots_at_target[sample.target];
      if (std::isfinite(sample.seconds)) times.push_back(sample.seconds);
    }
  };
  index_shots(gun);
  for (const OtherTrack& other : tracks) index_shots(other.gun);
  for (auto& entry : shots_at_target) std::sort(entry.second.begin(), entry.second.end());

  // First seen in the tick they went down in: they lived until then when the game called them dead later, or when they were
  // shot just then and did not lie there yet.
  const auto lived = [&](const OtherTrack& track) {
    const double at = track.samples.front().body.seconds;
    if (track.died > at + kSameTick) return true;
    if (track.lay || (!track.fought && !aimed_at(track))) return false;
    if (track.key < 0) return false;
    const auto found = shots_at_target.find(track.key);
    if (found == shots_at_target.end()) return false;
    const std::vector<double>& times = found->second;
    const auto it = std::lower_bound(times.begin(), times.end(), at - kShotBefore);
    return it != times.end() && *it <= at + kDiesAfter;
  };

  // How many of KeptRoom::most are taken: a vehicle with the driver nobody saw.
  int taken = 0;
  const auto places_of = [](const OtherTrack& vehicle) { return vehicle.driver_kit.empty() ? 1 : 2; };
  // Of those the person fought and those who died as many as a film has room for.
  std::vector<bool> no_room(tracks.size(), false);
  {
    const std::unordered_set<int> own_cars_set(own_cars.begin(), own_cars.end());
    std::unordered_map<int, const OtherTrack*> vehicle_by_key;
    vehicle_by_key.reserve(tracks.size());
    for (const OtherTrack& track : tracks) {
      if (track.vehicle && track.key >= 0) vehicle_by_key.try_emplace(track.key, &track);
    }
    const auto car_of = [&](int key) -> const OtherTrack* {
      if (key < 0 || own_cars_set.count(key) != 0) return nullptr;
      const auto found = vehicle_by_key.find(key);
      if (found == vehicle_by_key.end()) return nullptr;
      const OtherTrack* car = found->second;
      return car->kit.empty() || car->samples.size() < 2 ? nullptr : car;
    };
    std::unordered_set<const OtherTrack*> cars;   // that are kept
    // The vehicles somebody was in that are not kept yet.
    const auto more_cars = [&](const OtherTrack& track) {
      std::vector<const OtherTrack*> more;
      int last = -1;
      for (const OtherSample& sample : track.samples) {
        if (!sample.seated || sample.car == last) continue;
        last = sample.car;
        const OtherTrack* car = car_of(last);
        if (car && cars.count(car) == 0 && std::find(more.begin(), more.end(), car) == more.end()) more.push_back(car);
      }
      return more;
    };
    const auto keep = [&](const std::vector<const OtherTrack*>& more, int places) {
      taken += places;
      cars.insert(more.begin(), more.end());
    };
    const auto places_of_all = [&](const std::vector<const OtherTrack*>& more) {
      int places = 0;
      for (const OtherTrack* car : more) places += places_of(*car);
      return places;
    };
    struct Fighter {
      size_t track;
      bool only_aimed_at;
      float nearest;
    };
    std::vector<Fighter> fighters;
    for (size_t i = 0; i < tracks.size(); ++i) {
      const OtherTrack& track = tracks[i];
      if (track.kit.empty() || track.samples.empty()) continue;
      if (track.with) {
        std::vector<const OtherTrack*> more;
        if (!track.vehicle) more = more_cars(track);
        else if (cars.count(&track) == 0) more.push_back(&track);
        keep(more, places_of_all(more) + (track.vehicle ? 0 : 1));
      } else if (fought[i] && !track.animal) {
        std::vector<BodySample> samples;
        samples.reserve(track.samples.size());
        for (const OtherSample& sample : track.samples) samples.push_back(sample.body);
        fighters.push_back({i, true, track.story >= kOfTheStory ? -1.0f : Nearest(samples, went)});
      }
    }
    for (Fighter& one : fighters) {
      const OtherTrack& track = tracks[one.track];
      one.only_aimed_at = track.story < kOfTheStory && track.died < 0 && shots_at_target.count(track.key) == 0 &&
                          std::none_of(track.gun.begin(), track.gun.end(), [](const GunSample& sample) { return sample.shooting; });
    }
    std::stable_sort(fighters.begin(), fighters.end(), [](const Fighter& a, const Fighter& b) {
      return a.only_aimed_at != b.only_aimed_at ? b.only_aimed_at : a.nearest < b.nearest;
    });
    for (const Fighter& one : fighters) {
      const OtherTrack& track = tracks[one.track];
      const std::vector<const OtherTrack*> more = more_cars(track);
      const bool lay_dead = track.died >= 0 && FellAt(track.samples, track.gun, track.died) <= track.samples.front().body.seconds && !lived(track);
      const int needs = places_of_all(more) + (lay_dead ? 0 : 1);   // who lay there dead does not come into the film
      if (taken + needs > room.most) {
        no_room[one.track] = true;
        fought[one.track] = false;
        continue;
      }
      keep(more, needs);
    }
  }

  const int kept_anyway = taken;

  // The vehicles: those of the ones who go with the person, of the ones they fought, then the nearest.
  std::unordered_set<int> theirs, foes;
  for (size_t i = 0; i < tracks.size(); ++i) {
    const OtherTrack& track = tracks[i];
    if (track.vehicle || (!track.with && !fought[i])) continue;
    std::unordered_set<int>& cars_of = track.with ? theirs : foes;
    int last_car = -1;
    for (const OtherSample& sample : track.samples) {
      if (sample.seated && sample.car >= 0 && sample.car != last_car) {
        cars_of.insert(sample.car);
        last_car = sample.car;
      }
    }
  }
  for (const OtherTrack& track : tracks) {
    if (!track.vehicle || track.kit.empty()) continue;
    const bool with = track.with || (track.key >= 0 && theirs.count(track.key) != 0);
    const bool foe = track.key >= 0 && foes.count(track.key) != 0;
    KeptOther kept;
    kept.track = &track;
    kept.with = with;
    if (with || foe) {
      std::vector<BodySample> samples;
      for (const OtherSample& sample : track.samples) {
        if (samples.empty() || sample.body.seconds > samples.back().seconds) samples.push_back(sample.body);
      }
      if (samples.size() >= 2) kept.part = WalkedOver(samples, true);
    } else {
      kept.part = PlayablePart(track, hit_at(track));
    }
    if (kept.part.empty()) {
      ++counted.short_vehicles;
      continue;
    }
    kept.nearest = Nearest(kept.part, went);
    first.push_back(with ? 3 : foe ? 2 : track.police || track.story >= kOfTheStory || track.wreck || track.blown >= 0 || aimed_at(track) || hit_at(track) >= 0 ? 1 : 0);
    all.push_back(std::move(kept));
  }
  in_order();
  const auto only = [&](const std::vector<bool>& stays) {
    std::vector<KeptOther> some;
    std::vector<int> firsts;
    for (size_t i = 0; i < all.size(); ++i) {
      if (!stays[i]) continue;
      some.push_back(std::move(all[i]));
      firsts.push_back(first[i]);
    }
    all = std::move(some);
    first = std::move(firsts);
  };
  {
    std::vector<bool> stays(all.size(), false);
    std::vector<Around> around(all.size());
    std::vector<size_t> others, far_off;   // the second: those that never came near
    std::vector<float> there;              // how many in each second
    int left = room.vehicles;
    const auto fits = [&](size_t i) { return taken + places_of(*all[i].track) <= room.most; };
    for (size_t i = 0; i < all.size(); ++i) {
      AddTo(&around[i], all[i].part, went, kVehicleHalfAt);
      around[i].close = all[i].nearest <= kCameClose;
      if (first[i] >= 2 || (first[i] == 1 && left > 0 && fits(i))) {
        if (first[i] < 2) taken += places_of(*all[i].track);
        AreThere(around[i], &there);
        stays[i] = true;
        --left;
        continue;
      }
      (all[i].nearest <= kCameNear ? others : far_off).push_back(i);
    }
    // The recorder has vehicles from 250 m on. One that was there for long, far down the street, is no more to the picture than one that
    // came by: it has a place that is left.
    std::vector<size_t> chosen = MostAround(around, others, left, &there, false, room.at_once);
    for (const size_t i : MostAround(around, far_off, left - static_cast<int>(chosen.size()), &there, false, room.at_once)) chosen.push_back(i);
    for (const size_t i : chosen) {
      if (!fits(i)) continue;
      taken += places_of(*all[i].track);
      stays[i] = true;
    }
    counted.more_vehicles = static_cast<int>(std::count(stays.begin(), stays.end(), false));
    for (size_t i = 0; i < all.size(); ++i) {
      if (hit_at(*all[i].track) >= 0) ++(stays[i] ? counted.hit_vehicles : counted.more_hit);
    }
    only(stays);
  }
  std::vector<int> cars = own_cars;
  for (const KeptOther& kept : all) {
    if (kept.track->key >= 0) cars.push_back(kept.track->key);
  }
  const std::unordered_set<int> cars_set(cars.begin(), cars.end());

  // The people.
  for (size_t i = 0; i < tracks.size(); ++i) {
    const OtherTrack& track = tracks[i];
    if (track.vehicle || track.kit.empty()) continue;
    if (no_room[i]) {
      ++counted.more_people;
      ++counted.more_fighters;
      tell(track, LeftOutFor::kMostFighters);
      continue;
    }
    KeptOther kept;
    kept.track = &track;
    kept.with = track.with;
    if (fought[i]) {
      OtherTrack whole = track;
      whole.fought = track.fought || track.died >= 0 || aimed_at(track);   // one of the story alone is there while they were seen
      if (track.died >= 0) {
        // What they did until they fell: after that they lie there.
        const double fell = FellAt(track.samples, track.gun, track.died);
        whole.samples.erase(std::remove_if(whole.samples.begin(), whole.samples.end(),
                                           [&](const OtherSample& sample) { return sample.body.seconds > fell; }),
                            whole.samples.end());
        if (whole.samples.size() == 1 && lived(track)) {
          whole.samples.push_back(whole.samples.front());
          whole.samples.back().body.seconds += kDiesAfter;
        }
      }
      kept.way = WayOf(whole, cars);
    } else {
      kept.way = WayOf(track, cars);
    }
    if (kept.way.parts.empty()) {
      const bool rode = std::any_of(track.samples.begin(), track.samples.end(), [&](const OtherSample& sample) {
        return sample.seated && sample.car >= 0 && cars_set.count(sample.car) == 0;
      });
      ++(track.animal ? counted.short_animals : rode ? counted.lost_people : counted.short_people);
      const bool lay_dead = track.died >= 0 && !track.samples.empty() &&
                            FellAt(track.samples, track.gun, track.died) <= track.samples.front().body.seconds && !lived(track);
      tell(track, lay_dead ? LeftOutFor::kLayDead : rode ? LeftOutFor::kVehicle : LeftOutFor::kTooShort);
      continue;
    }
    kept.nearest = 1e9f;
    for (const PersonPart& part : kept.way.parts) kept.nearest = std::min(kept.nearest, Nearest(part.samples, went));
    first.push_back(track.with ? 3 : !fought[i] ? 0 : track.animal ? 1 : 2);
    all.push_back(std::move(kept));
  }
  in_order();
  // Who has the wheel of a vehicle comes before those beside and behind them.
  const auto rides = [](const KeptOther& kept, bool wheel) {
    return std::any_of(kept.way.parts.begin(), kept.way.parts.end(), [&](const PersonPart& part) { return part.car >= 0 && (!wheel || part.seat == 0); });
  };
  // A driver nobody saw comes with a vehicle (OtherTrack::driver_kit) and is one of the riders too.
  std::unordered_set<int> seen_drivers;
  for (const KeptOther& kept : all) {
    for (const PersonPart& part : kept.way.parts) {
      if (part.car >= 0 && part.seat == 0) seen_drivers.insert(part.car);
    }
  }
  int riders = 0;
  for (const KeptOther& vehicle : all) {   // in_order has the people among them by now
    const OtherTrack& track = *vehicle.track;
    if (track.driver_kit.empty()) continue;
    riders += seen_drivers.count(track.key) != 0 ? 0 : 1;
  }
  std::vector<bool> stays(all.size(), false);
  std::vector<Around> around(all.size());
  std::vector<size_t> drivers, passengers, walkers, animals;
  int fighters = 0;   // in vehicles because they were fought
  for (size_t i = 0; i < all.size(); ++i) {
    const KeptOther& kept = all[i];
    const bool in_a_car = rides(kept, false);
    if (kept.track->vehicle || first[i] >= 2) {
      stays[i] = true;
      // On foot they take none of the bystanders' places.
      if (!kept.track->vehicle && in_a_car) ++(kept.with ? riders : fighters);
      continue;
    }
    const float half_at = in_a_car ? kVehicleHalfAt : kPersonHalfAt;
    for (const PersonPart& part : kept.way.parts) AddTo(&around[i], part.samples, went, half_at, !in_a_car);
    (kept.track->animal ? animals : !in_a_car ? walkers : rides(kept, true) ? drivers : passengers).push_back(i);
  }
  // Those of a mission before the street's.
  const auto most_around = [&](const std::vector<size_t>& from, int places, bool on_foot = false) {
    const auto most_of = [&](const std::vector<size_t>& some, int room_for, std::vector<float>* there) {
      return on_foot ? MostOnFoot(around, some, room_for, there) : MostAround(around, some, room_for, there);
    };
    std::vector<size_t> missions, streets;
    for (const size_t i : from) (all[i].track->story > kOfTheStreet ? missions : streets).push_back(i);
    std::vector<float> beside;
    std::vector<size_t> picked = most_of(missions, PlacesOfAMission(places, static_cast<int>(streets.size())), &beside);
    for (const size_t i : most_of(streets, places - static_cast<int>(picked.size()), &beside)) picked.push_back(i);
    return picked;
  };
  for (const std::vector<size_t>* some : {&drivers, &passengers}) {
    if (some == &passengers) riders += fighters;   // the drivers are chosen without them
    for (const size_t i : most_around(*some, std::min(room.riders - riders, room.most - taken))) {
      stays[i] = true;
      ++riders;
      ++taken;
    }
  }
  for (const size_t i : most_around(walkers, std::min({room.people, room.most - taken, room.street - (taken - kept_anyway)}), true)) {
    stays[i] = true;
    ++taken;
  }
  // The animals have a number of their own, one that was shot or died before the others, the nearest first.
  int beasts = std::min(room.animals, room.most - taken);
  const auto others = std::stable_partition(animals.begin(), animals.end(), [&](size_t i) { return first[i] > 0; });
  for (auto i = animals.begin(); i != others && beasts > 0; ++i, --beasts) stays[*i] = true;
  for (const size_t i : MostAround(around, std::vector<size_t>(others, animals.end()), beasts)) stays[i] = true;
  std::vector<KeptOther> out;
  for (size_t i = 0; i < all.size(); ++i) {
    if (stays[i]) {
      out.push_back(std::move(all[i]));
      continue;
    }
    const OtherTrack& track = *all[i].track;
    ++(track.animal ? counted.more_animals : counted.more_people);
    tell(track, track.animal ? LeftOutFor::kMostAnimals : LeftOutFor::kMost);
  }
  for (const KeptOther& kept : out) {
    ++(kept.track->vehicle ? counted.vehicles : kept.track->animal ? counted.animals : counted.people);
    if (!kept.track->vehicle) tell(*kept.track, LeftOutFor::kInTheFilm);
  }
  std::stable_sort(counted.story.begin(), counted.story.end(), [](const LeftOut& a, const LeftOut& b) {
    const int one = StoryOfModel(a.kit), other = StoryOfModel(b.kit);
    return one != other ? one > other : a.from < b.from;
  });
  std::stable_sort(counted.left_out.begin(), counted.left_out.end(), [](const LeftOut& a, const LeftOut& b) { return a.away < b.away; });
  if (count) *count = counted;
  return out;
}

namespace {

constexpr double kFellWithin = 3.0;    // seconds before it was last seen
constexpr float kFellAtMost = 2.0f;    // metres
constexpr float kAnotherLevel = 3.0f;  // metres: over it on a bridge, or under it
constexpr double kLookedAtEvery = 0.1; // seconds

bool StoodWithin(const std::vector<BodySample>& part, double from, const WalkPoint& at) {
  return std::all_of(part.begin(), part.end(), [&](const BodySample& sample) { return sample.seconds < from || Apart(sample.place, at) < kHasNotMoved; });
}

// Whether the way comes nearer to `at` than `within` in that time.
bool ComesThrough(const std::vector<BodySample>& way, const WalkPoint& at, double from, double until, float within) {
  const BodySample* last = nullptr;
  const float within_pad = within + 1e-4f;
  const float within_sq = within_pad * within_pad;
  for (const BodySample& sample : way) {
    if (last && sample.seconds - last->seconds < kLookedAtEvery && &sample != &way.back()) continue;
    const BodySample& was = last ? *last : sample;
    last = &sample;
    if (sample.seconds <= from) continue;
    if (was.seconds >= until) break;
    const float x = sample.place[0] - was.place[0], z = sample.place[2] - was.place[2], long_by = x * x + z * z;
    const float to_x = at[0] - was.place[0], to_z = at[2] - was.place[2];
    const float share = long_by > 0 ? std::clamp((to_x * x + to_z * z) / long_by, 0.0f, 1.0f) : 0.0f;
    const float over = was.place[1] + (sample.place[1] - was.place[1]) * share - at[1];
    if (!(std::fabs(over) < kAnotherLevel)) continue;
    const float dx = to_x - x * share, dz = to_z - z * share;
    if (dx * dx + dz * dz < within_sq && std::hypot(dx, dz) < within) return true;
  }
  return false;
}

struct WayBox {
  const std::vector<BodySample>* samples = nullptr;
  double t_first = 0, t_last = 0;
  float min_x = 0, max_x = 0, min_y = 0, max_y = 0, min_z = 0, max_z = 0;
  bool valid = false;
};

WayBox BoxOfWay(const std::vector<BodySample>& way) {
  WayBox box;
  box.samples = &way;
  if (way.empty()) return box;
  double t0 = way.front().seconds, t1 = t0;
  float x0 = way.front().place[0], x1 = x0;
  float y0 = way.front().place[1], y1 = y0;
  float z0 = way.front().place[2], z1 = z0;
  for (const BodySample& s : way) {
    if (!std::isfinite(s.seconds) || !std::isfinite(s.place[0]) || !std::isfinite(s.place[1]) || !std::isfinite(s.place[2])) {
      return box;
    }
    if (s.seconds < t0) t0 = s.seconds;
    if (s.seconds > t1) t1 = s.seconds;
    if (s.place[0] < x0) x0 = s.place[0];
    if (s.place[0] > x1) x1 = s.place[0];
    if (s.place[1] < y0) y0 = s.place[1];
    if (s.place[1] > y1) y1 = s.place[1];
    if (s.place[2] < z0) z0 = s.place[2];
    if (s.place[2] > z1) z1 = s.place[2];
  }
  box.t_first = t0;
  box.t_last = t1;
  box.min_x = x0;
  box.max_x = x1;
  box.min_y = y0;
  box.max_y = y1;
  box.min_z = z0;
  box.max_z = z1;
  box.valid = true;
  return box;
}

bool WayBoxComesThrough(const WayBox& box, const WalkPoint& at, double from, double until, float within) {
  if (!box.samples || box.samples->empty()) return false;
  if (box.valid) {
    if (box.t_last <= from || box.t_first >= until) return false;
    if (at[0] < box.min_x - within || at[0] > box.max_x + within ||
        at[2] < box.min_z - within || at[2] > box.max_z + within ||
        at[1] < box.min_y - kAnotherLevel || at[1] > box.max_y + kAnotherLevel) {
      return false;
    }
  }
  return ComesThrough(*box.samples, at, from, until, within);
}

}  // namespace

void StandOn(std::vector<KeptOther>* kept, const std::vector<BodySample>& way, double seconds, const std::vector<Wipe>& wipes) {
  const std::vector<BodySample> path = InTime(way);   // it has the ticks on foot first, then those in each vehicle
  const WayBox path_box = BoxOfWay(path);
  struct OtherWay {
    size_t owner = 0;
    WayBox box;
    float within = 0;
  };
  std::vector<OtherWay> other_ways;
  other_ways.reserve(kept->size());
  for (size_t j = 0; j < kept->size(); ++j) {
    const KeptOther& other = (*kept)[j];
    if (other.track->vehicle) {
      if (!other.part.empty()) other_ways.push_back({j, BoxOfWay(other.part), kThroughACar});
    } else {
      for (const PersonPart& part : other.way.parts) {
        if (part.car < 0 && !part.samples.empty()) other_ways.push_back({j, BoxOfWay(part.samples), kThroughOnFoot});
      }
    }
  }
  struct Longer {
    size_t which;
    bool before, after;
    double since, ends;   // no farther than another try, or a scene that was cleared
  };
  std::vector<Longer> longer;   // told by what was seen of them all
  for (size_t i = 0; i < kept->size(); ++i) {
    const KeptOther& one = (*kept)[i];
    const OtherTrack& track = *one.track;
    if (!track.vehicle || one.with || track.item != 0 || track.wreck || track.blown >= 0 || one.part.size() < 2) continue;
    const BodySample& first = one.part.front();
    const BodySample& last = one.part.back();
    const auto free = [&](const WalkPoint& at, double from, double until) {
      if (WayBoxComesThrough(path_box, at, from, until, kThroughACar)) return false;
      for (const OtherWay& ow : other_ways) {
        if (ow.owner != i && WayBoxComesThrough(ow.box, at, from, until, ow.within)) return false;
      }
      return true;
    };
    const bool fell = std::any_of(one.part.begin(), one.part.end(), [&](const BodySample& sample) {
      return sample.seconds >= last.seconds - kFellWithin && sample.place[1] > last.place[1] + kFellAtMost;
    });
    // Its part is the longest piece alone: in another it may have been seen on its way.
    const auto elsewhere = [&](const WalkPoint& at, double from, double until) {
      return std::any_of(track.samples.begin(), track.samples.end(), [&](const OtherSample& sample) {
        return sample.body.seconds >= from && sample.body.seconds <= until && Apart(sample.body.place, at) >= kHasNotMoved;
      });
    };
    // One that somebody got into has its own way of having stood there (OtherTrack::stood).
    const double since = NewSince(wipes, first.seconds), cleared = ClearedAt(wipes, track.samples.back().body.seconds);
    const double ends = cleared < 0 ? seconds : std::min(seconds, cleared);
    const bool before = first.seconds > since + kSameTick && !track.stood && !track.came && !elsewhere(first.place, since, first.seconds) &&
                        StoodWithin(one.part, first.seconds, first.place) && free(first.place, since, first.seconds);
    const bool after = ends > last.seconds + kSameTick && last.seconds - first.seconds >= kStoodAtLast && !fell && !elsewhere(last.place, last.seconds, ends) &&
                       StoodWithin(one.part, last.seconds - kStoodAtLast, last.place) && free(last.place, last.seconds, ends);
    if (before || after) longer.push_back({i, before, after, since, ends});
  }
  const auto standing = [](BodySample sample, double at) {
    sample.seconds = at;
    sample.burnout = sample.horn = false;
    sample.wheels = {};
    sample.rotor = -1;
    return sample;
  };
  for (const Longer& one : longer) {
    std::vector<BodySample>& part = (*kept)[one.which].part;
    if (one.after) part.push_back(standing(part.back(), one.ends));
    if (one.before) part.insert(part.begin(), standing(part.front(), one.since));
  }
}

RecordingBudget PresetBudget(RecordingSize preset) {
  switch (preset) {
    case RecordingSize::Light:
      return {RecordingSize::Light, 30, 30, 18, 180};
    case RecordingSize::High:
      return {RecordingSize::High, 100, 80, 32, 450};
    case RecordingSize::Standard:
    case RecordingSize::Custom:
    default:
      return {RecordingSize::Standard, kMostKeptVehicles, kMostKeptPeople, 18, kMostInAFilm};
  }
}

RecordingSize MatchBudgetPreset(const RecordingBudget& budget) {
  for (RecordingSize preset : {RecordingSize::Light, RecordingSize::Standard, RecordingSize::High}) {
    const RecordingBudget p = PresetBudget(preset);
    if (budget.vehicles == p.vehicles && budget.people == p.people && budget.bodies == p.bodies && budget.most == p.most) {
      return preset;
    }
  }
  return RecordingSize::Custom;
}

RecordingBudget ClampBudget(RecordingBudget budget) {
  budget.vehicles = std::clamp(budget.vehicles, RecordingBudget::kVehiclesLeast, RecordingBudget::kVehiclesMost);
  budget.people = std::clamp(budget.people, RecordingBudget::kPeopleLeast, RecordingBudget::kPeopleMost);
  budget.bodies = std::clamp(budget.bodies, RecordingBudget::kBodiesLeast, RecordingBudget::kBodiesMost);
  const int floor = std::max(RecordingBudget::kMostLeast, budget.vehicles + budget.people + 16);
  budget.most = std::clamp(budget.most, std::min(floor, RecordingBudget::kMostMost), RecordingBudget::kMostMost);
  if (budget.preset != RecordingSize::Custom) budget.preset = MatchBudgetPreset(budget);
  return budget;
}

KeptRoom RoomBeside(int passing) {
  return RoomBeside(passing, PresetBudget(RecordingSize::Standard));
}

KeptRoom RoomBeside(int passing, const RecordingBudget& raw) {
  const RecordingBudget budget = ClampBudget(raw);
  const RecordingBudget standard = PresetBudget(RecordingSize::Standard);
  if (budget.vehicles == standard.vehicles && budget.people == standard.people && budget.most == standard.most) {
    const int most = std::max(0, kMostInAFilm - passing);
    if (passing + kMostKeptVehicles + kMostKeptPeople + kMostKeptRiders <= kSeenInTheCity) {
      return {kMostKeptVehicles, kMostKeptPeople, kMostKeptRiders, most, kMostKeptAnimals};
    }
    if (passing >= kMostPassingInAFilm) return {0, 0, 0, most, 0};
    const int left = kMostPassingInAFilm - passing;
    const int street = std::min({kMostKeptVehicles + kMostFurtherPeople + kMostKeptRiders, std::max(kLeastFurtherStreet, left - kLeastFurtherStreet), left});
    const int more = std::max(0, street - kMostFurtherVehicles - kMostFurtherPeople - kMostFurtherRiders);   // for its traffic
    const int cars = more * kMostKeptVehicles / (kMostKeptVehicles + kMostKeptRiders);
    // The last of them is of each kind less.
    const auto of = [&](int all) { return all * std::min(street, kLeastFurtherStreet) / kLeastFurtherStreet; };
    return {of(kMostFurtherVehicles) + cars, kMostFurtherPeople, of(kMostFurtherRiders) + more - cars, most, kMostFurtherAnimals, street};
  }
  const int most = std::max(0, budget.most - passing);
  const int passing_cap = std::max(0, budget.most - 8);
  const int riders = budget.vehicles * 3 / 2;
  const int at_once = std::clamp(budget.vehicles * 2 / 3, 20, budget.vehicles);
  if (passing >= passing_cap) return {0, 0, 0, most, 0, 0, at_once};
  const int left = passing_cap - passing;
  if (passing + budget.vehicles + budget.people + riders <= budget.vehicles + budget.people + riders + 14 &&
      budget.vehicles + budget.people + riders <= left + 14) {
    return {budget.vehicles, budget.people, riders, most, kMostKeptAnimals, most, at_once};
  }
  const int street = std::min(budget.vehicles + budget.people + riders, left);
  const int total_weight = std::max(1, budget.vehicles + budget.people + riders);
  const int cars = std::min(budget.vehicles, street * budget.vehicles / total_weight);
  const int people = std::min(budget.people, street * budget.people / total_weight);
  const int kept_riders = std::min(riders, std::max(0, street - cars - people));
  return {cars, people, kept_riders, most, kMostFurtherAnimals, street, at_once};
}

bool IsNowhere(const Item& item) {
  return item.kind == ItemKind::Actor && item.passing && !item.custom && item.walks.empty() && item.clips.empty() && RidesOf(item).empty();
}

int DroveUntil(const Item& vehicle, int from, int until, int fps) {
  constexpr double kRollsOnFor = 0.25;   // seconds: slower than kTakeStands over so long it stands
  int drove = from;
  for (const Drive& drive : vehicle.drives) {
    if (drive.take.empty()) continue;
    const double left = static_cast<double>(from - drive.start) / fps, lasts = TakeSeconds(drive.take);
    const double ends = until < 0 ? lasts : std::min(lasts, static_cast<double>(until - drive.start) / fps);
    const BodyKey& first = drive.take.front();
    const auto place = [&](double second) { return TakeAt(drive.take, first.place, first.heading, second).position; };
    const auto rolls = [&](double second) { return Apart(place(second), place(second + kRollsOnFor)) > kTakeStands * kRollsOnFor; };
    // As it was last seen, when that was just then.
    const bool rolled = left < lasts + kRollsOnFor && rolls(std::min(left, lasts - kRollsOnFor));
    if (until < 0 && rolled) return -1;
    if (!(ends > left)) continue;
    std::vector<double> way = {left};
    for (const BodyKey& key : drive.take) {
      if (key.seconds > left && key.seconds < ends) way.push_back(key.seconds);
    }
    way.push_back(ends);
    const WalkPoint was = place(left), last = place(ends);
    const auto away = [&](double second) { return Apart(place(second), was) > kHasNotMoved; };
    if (!rolled && std::none_of(way.begin(), way.end(), away)) continue;
    if (until < 0) return -1;
    // From the last of it that is not where it ended, on to where it stands.
    size_t stands = way.size() - 1;
    while (stands > 0 && Apart(place(way[stands]), last) <= kHasNotMoved) --stands;
    for (++stands; stands + 1 < way.size() && rolls(way[stands]);) ++stands;
    drove = std::max(drove, std::min(until, drive.start + static_cast<int>(std::lround(way[stands] * fps))));
  }
  return drove;
}

void MendRides(Shot* shot, int fps) {
  const auto street = [](const Item& item) { return item.kind == ItemKind::Actor && item.passing && item.dies_at < 0; };
  for (Item& item : shot->items) {
    const std::vector<Ride> rides = RidesOf(item);
    if (!street(item) || !item.walks.empty() || rides.size() != 1 || rides[0].from != 0 || rides[0].until <= 0) continue;
    const Ride sat = rides[0];
    const Item* vehicle = ItemOf(*shot, sat.vehicle);
    if (!vehicle || DroveUntil(*vehicle, 0, sat.until, fps) > 0) continue;
    const bool got_in = std::any_of(shot->items.begin(), shot->items.end(), [&](const Item& other) {
      if (&other == &item || !street(other) || other.kit != item.kit) return false;
      if (other.walks.empty() || other.walks.front().start >= sat.until) return false;
      const std::vector<Ride> theirs = RidesOf(other);
      return std::any_of(theirs.begin(), theirs.end(), [&](const Ride& ride) {
        return ride.vehicle == sat.vehicle && ride.seat == sat.seat && ride.from == sat.until;
      });
    });
    if (!got_in) continue;
    item.rides = 0;
    item.later_rides.clear();
    SettleRides(&item);
  }
  for (Item& item : shot->items) {
    const std::vector<Ride> rides = RidesOf(item);
    if (!street(item) || rides.empty() || rides.back().until < 0) continue;
    const Ride last = rides.back();
    constexpr int kAsTheyGotOut = 2;   // frames
    const auto after = [&](const Walk& walk) { return walk.start >= last.until - kAsTheyGotOut; };
    if (std::any_of(item.walks.begin(), item.walks.end(), after)) continue;
    const Item* vehicle = ItemOf(*shot, last.vehicle);
    if (!vehicle) continue;
    int next = -1;         // the frame somebody else has the seat from, or who is no passer-by, or walked up to its wheel, is in it from
    bool beside = false;   // who is no passer-by was in it by then
    for (const Item& other : shot->items) {
      if (&other == &item || other.kind != ItemKind::Actor) continue;
      for (const Ride& ride : RidesOf(other)) {
        if (ride.vehicle != last.vehicle || (ride.until >= 0 && ride.until <= last.until)) continue;
        beside = beside || (!other.passing && ride.from <= last.until);
        const bool walked_up = ride.seat == 0 && !other.walks.empty() && other.walks.front().start < ride.from;
        if ((!other.passing || ride.seat == last.seat || walked_up) && (next < 0 || ride.from < next)) next = ride.from;
      }
    }
    if (beside || (next >= 0 && next <= last.until)) continue;
    (item.later_rides.empty() ? item.rides_until : item.later_rides.back().until) = DroveUntil(*vehicle, last.until, next, fps);
  }
}

double NeededIn(const Shot& shot, const Item& item, double frame, int fps, const GaitTable& gaits) {
  if ((!item.passing && item.away.empty()) || InScene(shot, item, frame, fps, gaits)) return -1;
  int from = 0;
  if (item.kind == ItemKind::Vehicle && !item.drives.empty()) from = item.drives.front().start;
  for (const Away& gone : AwayOf(shot.items, item)) {   // gone for good, it was in it before
    if (frame >= gone.from && frame < gone.until) from = gone.until < kMostFilmFrames ? gone.until : gone.from - 1;
  }
  if (item.kind == ItemKind::Actor) {
    // The next time they come into it, for one who was there before too, else the first.
    int first = -1, next = -1;
    const auto comes = [&](int at) {
      if (first < 0 || at < first) first = at;
      if (at >= frame && (next < 0 || at < next)) next = at;
    };
    for (const Ride& ride : RidesOf(item)) {
      const Item* vehicle = ItemOf(shot, ride.vehicle);
      comes(std::max(ride.from, vehicle && vehicle->passing && !vehicle->drives.empty() ? vehicle->drives.front().start : 0));
    }
    for (const Walk& walk : item.walks) comes(walk.start);
    for (const Clip& clip : item.clips) comes(clip.start);
    from = std::max(0, next >= 0 ? next : first);
  }
  return from >= frame ? from - frame : 1e9 + from;
}

bool InWorkspace(const Shot& shot, const Item& item, double first, double last, int fps, const GaitTable& gaits) {
  if (first < 0.0 || last <= first) return true;
  if (!item.passing && item.away.empty()) return true;
  if (InScene(shot, item, first, fps, gaits) || InScene(shot, item, last, fps, gaits)) return true;
  return NeededIn(shot, item, first, fps, gaits) <= last - first;
}

bool OfTheStreet(const Shot& shot, const Item& item) {
  if (item.kind != ItemKind::Actor || !item.passing || IsLeadModel(ModelKey(item.kit))) return false;
  const std::vector<Ride> rides = RidesOf(item);
  return std::none_of(rides.begin(), rides.end(), [&](const Ride& ride) {
    const Item* vehicle = ItemOf(shot, ride.vehicle);
    return vehicle && !vehicle->passing;
  });
}

bool OnlySatInARecording(const Shot& shot, const Item& item, std::string* take) {
  take->clear();
  if (item.kind != ItemKind::Actor || item.rides == 0 || item.seat_body.has()) return false;
  if (std::any_of(item.walks.begin(), item.walks.end(), IsTake)) return false;
  for (const Ride& ride : RidesOf(item)) {
    const Item* vehicle = ItemOf(shot, ride.vehicle);
    if (!vehicle || !take->empty()) continue;
    for (const Drive& drive : vehicle->drives) {
      if (take->empty() && !drive.take.empty()) *take = drive.name;
    }
  }
  return item.passing || (item.stands_in && !take->empty());
}

bool InScene(const Shot& shot, const Item& item, double frame, int fps, const GaitTable& gaits) {
  Riding riding;
  if (item.kind == ItemKind::Actor && RidesAt(shot, item, static_cast<int>(std::floor(frame)), &riding)) {
    const Item* vehicle = ItemOf(shot, riding.vehicle);
    if (vehicle && vehicle->kind == ItemKind::Vehicle) return InScene(shot, *vehicle, frame, fps, gaits);
  }
  if (item.kind == ItemKind::Vehicle && NotThere(shot.items, item, frame)) return false;
  if (!item.passing) return true;
  if (item.kind == ItemKind::Vehicle) {
    for (const DriveBlock& block : DriveTimes(item, fps)) {
      if (frame >= block.start && frame <= block.start + block.frames) return true;
    }
    return false;
  }
  if (item.kind == ItemKind::Actor) {
    for (const Clip& clip : item.clips) {
      if (frame >= clip.start && frame <= clip.start + clip.length) return true;
    }
    const std::vector<WalkBlock> blocks = WalkTimesOf(item, fps, gaits);
    // Gone for a while, between two of their takes. One of those that was put there later has them back, up to its very end: one that
    // was cut short of a frame has them no more at that.
    const auto gone = [&](const Away& one) { return frame >= one.from && frame < one.until; };
    const auto plays = [&](const WalkBlock& block) { return frame >= block.start && frame <= block.start + block.seconds * fps + 0.01; };
    if (std::any_of(item.away.begin(), item.away.end(), gone) && std::none_of(blocks.begin(), blocks.end(), plays)) return false;
    const std::vector<Ride> rides = RidesOf(item);
    if (!rides.empty()) {
      // On foot before, between or after the rides: there from the first of it all to the last.
      // A last ride without an end counts from its beginning on: they may stand and wait for the seat before it.
      double begins = rides.front().from, ends = rides.back().until < 0 ? rides.back().from : rides.back().until;
      if (const Item* vehicle = ItemOf(shot, rides.front().vehicle); vehicle && vehicle->passing) {
        const std::vector<DriveBlock> drives = DriveTimes(*vehicle, fps);
        if (!drives.empty()) begins = std::max(begins, static_cast<double>(drives.front().start));
      }
      if (!blocks.empty()) {
        begins = std::min(begins, static_cast<double>(blocks.front().start));
        ends = std::max(ends, static_cast<double>(blocks.back().start + blocks.back().frames));
      }
      // Seen on foot at two places with a while between and no ride in it, they were gone then, as one who never rides is.
      for (size_t i = 1; i < blocks.size(); ++i) {
        const int left = blocks[i - 1].start + blocks[i - 1].frames, back = blocks[i].start;
        if (frame <= left || frame >= back || back - left <= kOtherMostGap * fps || !item.walks[i].apart) continue;
        const auto between = [&](const Ride& ride) { return ride.from < back && (ride.until < 0 || ride.until > left); };
        if (std::none_of(rides.begin(), rides.end(), between)) return false;
      }
      // Out of the last seat and not on foot after it they are gone, and somebody else may have the seat in that very frame.
      const bool over = item.dies_at < 0 && rides.back().until >= 0 && ends <= rides.back().until && frame >= ends;
      return frame >= begins && !over && (item.dies_at >= 0 || frame <= ends);
    }
    if (item.dies_at >= 0 && !blocks.empty()) return frame >= blocks.front().start;   // and lies where it fell
    for (size_t i = 0; i < blocks.size(); ++i) {
      if (frame < blocks[i].start) continue;
      if (frame <= blocks[i].start + blocks[i].frames) return true;
      if (i + 1 < blocks.size() && frame < blocks[i + 1].start && IsTake(item.walks[i]) && IsTake(item.walks[i + 1]) &&
          GoesRightOn(blocks[i], blocks[i + 1], fps)) {
        return true;
      }
    }
    return false;
  }
  return true;
}

}  // namespace gta6d
