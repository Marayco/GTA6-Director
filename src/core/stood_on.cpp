#include "core/stood_on.h"

#include <algorithm>
#include <cmath>

#include "core/body_play.h"
#include "core/story.h"

namespace gta6d {
namespace {

constexpr float kAnotherFloor = 2.2f;    // metres
constexpr double kReachEvery = 0.5;      // seconds
constexpr double kSeenThen = 1.0;        // seconds: somebody was seen as they were

float Apart(const WalkPoint& a, const WalkPoint& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
bool OnThePlace(const WalkPoint& one, const WalkPoint& place, float within) {
  const float x = one[0] - place[0], z = one[2] - place[2];
  return x * x + z * z < within * within && std::fabs(one[1] - place[1]) < kAnotherFloor;
}

std::vector<BodySample> InTime(std::vector<BodySample> way) {
  std::stable_sort(way.begin(), way.end(), [](const BodySample& a, const BodySample& b) { return a.seconds < b.seconds; });
  return way;
}
// Where a way is at a second; null for one without a place.
const BodySample* At(const std::vector<BodySample>& way, double second) {
  if (way.empty()) return nullptr;
  const auto next = std::partition_point(way.begin(), way.end(), [&](const BodySample& sample) { return sample.seconds <= second; });
  return next == way.begin() ? &way.front() : &*std::prev(next);
}

// What went on around one place, by the seconds between `from` and `until`: the first of them at which it was over (`onward`), or
// the last one, looking back from `until`.
class Place {
 public:
  Place(const std::vector<OtherTrack>& tracks, const std::vector<BodySample>& way, const std::vector<BodySample>& picture)
      : tracks_(tracks), way_(way), picture_(picture) {}

  // `who` was drawn out: they stand there in that time too.
  void Takes(const OtherTrack& who, const WalkPoint& place, double from, double until) { drawn_.push_back({&who, place, from, until}); }

  // How far off the person was, or the picture.
  float Away(const WalkPoint& place, double second) const {
    float away = 1e9f;
    for (const std::vector<BodySample>* one : {&way_, &picture_}) {
      if (const BodySample* at = At(*one, second)) away = std::min(away, Apart(at->place, place));
    }
    return away;
  }

  // The second up to which `who` can have stood there from `from` on, or since when up to `until`.
  double Free(const OtherTrack& who, const WalkPoint& place, double from, double until, bool onward) const {
    // The person was there without a break.
    double ends = onward ? until : from;
    const auto nearer = [&](double second) { ends = onward ? std::min(ends, second - kGoneBefore) : std::max(ends, second + kGoneBefore); };
    for (double step = 0; from + step <= until; step += kReachEvery) {
      const double second = onward ? from + step : until - step;
      if (Away(place, second) <= kPlaceInReach) continue;
      nearer(second);
      break;
    }
    Way(place, from, until, onward, nearer);
    for (const OtherTrack& track : tracks_) {
      if (&track != &who) Other(who, track, place, from, until, onward, nearer);
    }
    for (const Drawn& one : drawn_) {
      if (one.who == &who || one.until <= from || one.from >= until || !OnThePlace(one.place, place, kOnTheirPlace)) continue;
      if (!StoodTogether(who, place, *one.who, one.place)) nearer(onward ? one.from : one.until);
    }
    // A character of the story is there but once: the game made them anew for a cut, and by then they were not here any more.
    for (const OtherTrack& track : tracks_) {
      if (who.story < kOfTheStory || &track == &who || track.kit != who.kit) continue;
      for (const OtherSample& sample : track.samples) {
        if (sample.body.seconds > from && sample.body.seconds < until) nearer(sample.body.seconds);
      }
    }
    // Seen later, on their way or on a seat of a vehicle that is not in the film, they were not there.
    for (const OtherSample& sample : who.samples) {
      const double second = sample.body.seconds;
      if (second > from && second < until && (sample.seated || Apart(sample.body.place, place) >= kHasNotMoved)) nearer(second);
    }
    return ends;
  }

 private:
  struct Drawn {
    const OtherTrack* who;
    WalkPoint place;
    double from, until;
  };
  // Whether two were seen standing at those places at one time, or one right after the other: neither is in the other's.
  static bool StoodTogether(const OtherTrack& one, const WalkPoint& at, const OtherTrack& other, const WalkPoint& there) {
    const double within = Apart(at, there) < kSideBySide ? kSameTick : kSeenThen;
    const auto stood = [](const OtherSample& sample, const WalkPoint& place) {
      return !sample.seated && Apart(sample.body.place, place) < kHasNotMoved;
    };
    size_t first = 0;
    for (const OtherSample& sample : one.samples) {
      if (!stood(sample, at)) continue;
      while (first < other.samples.size() && other.samples[first].body.seconds < sample.body.seconds - within) ++first;
      for (size_t i = first; i < other.samples.size() && other.samples[i].body.seconds <= sample.body.seconds + within; ++i) {
        if (stood(other.samples[i], there)) return true;
      }
    }
    return false;
  }
  // The person walks or drives through it.
  template <typename Nearer>
  void Way(const WalkPoint& place, double from, double until, bool onward, const Nearer& nearer) const {
    auto sample = std::partition_point(way_.begin(), way_.end(), [&](const BodySample& one) { return one.seconds <= from; });
    const WalkPoint* const was = Rest(sample, way_.end(), from, until, onward);
    for (; sample != way_.end() && sample->seconds < until; ++sample) {
      const BodySample& last = sample == way_.begin() ? *sample : *std::prev(sample);
      const bool rides = Apart(sample->place, last.place) > kRidesFrom * std::max(1e-3, sample->seconds - last.seconds);
      if (!OnThePlace(sample->place, place, rides ? kThroughACar : kOnTheirPlace)) continue;
      if (was && Apart(sample->place, *was) < kHasNotMoved) continue;
      nearer(sample->seconds);
      if (onward) return;
    }
  }
  template <typename Nearer>
  void Other(const OtherTrack& who, const OtherTrack& track, const WalkPoint& place, double from, double until, bool onward,
             const Nearer& nearer) const {
    auto sample = std::partition_point(track.samples.begin(), track.samples.end(),
                                       [&](const OtherSample& one) { return one.body.seconds <= from; });
    const float within = track.vehicle ? kThroughACar : kOnTheirPlace;
    const WalkPoint* was = Rest(sample, track.samples.end(), from, until, onward);
    if (was && !track.vehicle && Apart(*was, place) < kSideBySide && !StoodTogether(who, place, track, *was)) was = nullptr;
    for (; sample != track.samples.end() && sample->body.seconds < until; ++sample) {
      if (sample->seated || !OnThePlace(sample->body.place, place, within)) continue;
      if (was && Apart(sample->body.place, *was) < kHasNotMoved) continue;
      nearer(sample->body.seconds);
      if (onward) return;
    }
  }
  static const WalkPoint& PlaceOf(const BodySample& sample) { return sample.place; }
  static const WalkPoint& PlaceOf(const OtherSample& sample) { return sample.body.place; }
  static double SecondOf(const BodySample& sample) { return sample.seconds; }
  static double SecondOf(const OtherSample& sample) { return sample.body.seconds; }
  // Where they were while both were seen: who stood beside them then, or a car that was parked there, is in nobody's place.
  template <typename Samples>
  static const WalkPoint* Rest(Samples first, Samples end, double from, double until, bool onward) {
    if (first == end || !(SecondOf(*first) < until)) return nullptr;
    if (onward) return SecondOf(*first) - from <= kSeenThen ? &PlaceOf(*first) : nullptr;
    const auto last = std::prev(std::partition_point(first, end, [&](const auto& one) { return SecondOf(one) < until; }));
    return until - SecondOf(*last) <= kSeenThen ? &PlaceOf(*last) : nullptr;
  }

  const std::vector<OtherTrack>& tracks_;
  const std::vector<BodySample>& way_;
  const std::vector<BodySample>& picture_;
  std::vector<Drawn> drawn_;
};

BodySample Standing(BodySample sample, double at) {
  sample.seconds = at;
  sample.jumping = sample.climbing = false;
  return sample;
}

// Whether they stood at the end of a part, or at its beginning, for so long.
bool Stood(const std::vector<BodySample>& part, bool at_the_end, double seconds) {
  if (part.back().seconds - part.front().seconds < seconds - kSameTick) return false;
  const BodySample& rests = at_the_end ? part.back() : part.front();
  return std::all_of(part.begin(), part.end(), [&](const BodySample& sample) {
    return std::fabs(sample.seconds - rests.seconds) > seconds || Apart(sample.place, rests.place) < kHasNotMoved;
  });
}

// How many bodies are as they were recorded in each second. What somebody is drawn out by is counted without the second of theirs it
// begins at or ends in: they are up in that already.
class Upright {
 public:
  // The person's own, and `others`.
  Upright(double seconds, const std::vector<int>& others) : up_(static_cast<size_t>(In(std::ceil(seconds))) + 1, 1), moves_(up_.size(), 0) {
    for (size_t i = 0; i < std::min(up_.size(), others.size()); ++i) up_[i] += others[i];
  }
  static int In(double second) { return static_cast<int>(std::max(0.0, second)); }
  // Somebody was followed there with their movement, or for a part of it.
  void Moves(int from, int until) {
    for (int second = from; second <= Last(until); ++second) ++moves_[static_cast<size_t>(second)];
  }
  // Whether who stands there from one second to another has a body's place for half of it at least, beside who moves. They have it then.
  bool Holds(int from, int until) {
    int room = 0;
    for (int second = from; second <= Last(until); ++second) room += Up(static_cast<size_t>(second)) < kMostUpPlayed ? 1 : 0;
    if (2 * room < Last(until) - from + 1) return false;
    for (int second = from; second <= Last(until); ++second) ++up_[static_cast<size_t>(second)];
    return true;
  }

 private:
  int Last(int until) const { return std::min(until, static_cast<int>(up_.size()) - 1); }
  int Up(size_t second) const { return up_[second] + std::min(moves_[second], kMostMoveAtOnce); }
  std::vector<int> up_, moves_;
};

}  // namespace

void PeopleStandOn(std::vector<KeptOther>* kept, const std::vector<OtherTrack>& tracks, const std::vector<BodySample>& way,
                   const std::vector<BodySample>& picture, double seconds, const std::vector<int>& others_up, const std::vector<Wipe>& wipes) {
  const std::vector<BodySample> went = InTime(way), seen_from = InTime(picture);
  Place places(tracks, went, seen_from);
  Upright up(seconds, others_up);
  std::vector<KeptOther*> stood;
  for (KeptOther& one : *kept) {
    if (one.track->vehicle || one.track->animal || one.way.parts.empty()) continue;
    for (const PersonPart& part : one.way.parts) {
      if (one.track->movement >= 0) up.Moves(Upright::In(part.from()), Upright::In(part.samples.back().seconds));
    }
    if (!one.with && one.track->died < 0 && one.track->until < 0) stood.push_back(&one);
  }
  std::stable_sort(stood.begin(), stood.end(), [](const KeptOther* a, const KeptOther* b) { return a->nearest < b->nearest; });
  for (KeptOther* one : stood) {
    const OtherTrack& track = *one->track;
    std::vector<PersonPart>& parts = one->way.parts;
    const bool moved = track.movement >= 0;
    // Let go and found again on the same spot: they stood there meanwhile.
    for (size_t i = 1; i < parts.size(); ++i) {
      if (!parts[i].after_gone || parts[i].car >= 0 || parts[i - 1].car >= 0) continue;
      const BodySample& last = parts[i - 1].samples.back();
      const BodySample& next = parts[i].samples.front();
      if (Apart(last.place, next.place) >= kHasNotMoved) continue;
      if (!Stood(parts[i - 1].samples, true, kStoodAtLast) || !Stood(parts[i].samples, false, kStoodAtLast)) continue;
      if (places.Free(track, last.place, last.seconds, next.seconds, true) < next.seconds) continue;
      places.Takes(track, last.place, last.seconds, next.seconds);
      parts[i].after_gone = false;   // drawn out to the next as any part is (core/recording.cpp)
      if (moved && up.Holds(Upright::In(last.seconds) + 1, Upright::In(next.seconds) - 1)) parts[i - 1].seen_until = last.seconds;
    }
    if (PersonPart& part = parts.back(); part.car < 0 && Stood(part.samples, true, kStoodFor)) {
      const BodySample last = part.samples.back();
      const double cleared = ClearedAt(wipes, track.samples.back().body.seconds), ends = cleared < 0 ? seconds : std::min(seconds, cleared);
      if (last.seconds + kStandsOnAtLeast < ends && !(track.taken && places.Away(last.place, last.seconds) < kGoneBeside)) {
        double until = places.Free(track, last.place, last.seconds, ends, true);
        const int since = Upright::In(last.seconds) + 1;
        if (until >= last.seconds + kStandsOnAtLeast) {
          places.Takes(track, last.place, last.seconds, until);
          part.samples.push_back(Standing(last, until));
          if (moved && up.Holds(since, Upright::In(until))) part.seen_until = last.seconds;
        }
      }
    }
    if (PersonPart& part = parts.front(); part.car < 0 && Stood(part.samples, false, kStoodFor)) {
      const BodySample first = part.samples.front();
      // Found beside the person they had no place among those followed, or they came just then.
      const bool beside = places.Away(first.place, first.seconds) < kGoneBeside;
      if (first.seconds > kStandsOnAtLeast && (!beside || track.known >= 0)) {
        double from = places.Free(track, first.place, NewSince(wipes, first.seconds), first.seconds, false);
        if (beside) from = std::max(from, track.known);
        const int seen = Upright::In(first.seconds) - 1;
        if (from <= first.seconds - kStandsOnAtLeast) {
          places.Takes(track, first.place, from, first.seconds);
          part.samples.insert(part.samples.begin(), Standing(first, from));
          if (moved && up.Holds(Upright::In(from), seen)) part.seen_from = first.seconds;
        }
      }
    }
  }
}

std::vector<int> UpInTheFilm(const Shot& shot, const std::vector<int>& but, double seconds, int fps) {
  std::vector<int> up(static_cast<size_t>(Upright::In(std::ceil(seconds))) + 1, 0);
  const GaitTable gaits = MeasuredGaits();
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Actor || !HasRealMovement(item) || std::find(but.begin(), but.end(), item.id) != but.end()) continue;
    const auto is_up = [&](double frame) { return (item.dies_at < 0 || frame < item.dies_at) && InScene(shot, item, frame, fps, gaits); };
    for (size_t second = 0; second < up.size(); ++second) {
      const double frame = static_cast<double>(second) * fps;
      up[second] += is_up(frame) || is_up(frame + 0.5 * fps) ? 1 : 0;
    }
  }
  return up;
}

}  // namespace gta6d
