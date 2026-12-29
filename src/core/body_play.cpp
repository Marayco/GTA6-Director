#include "core/body_play.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "core/face_track.h"
#include "core/feet_height.h"
#include "core/performance.h"
#include "core/performance_carry.h"
#include "core/ride.h"

namespace gta6d {
namespace {

constexpr double kPi = 3.14159265358979323846;

float Smooth(double part) {
  const double t = std::clamp(part, 0.0, 1.0);
  return static_cast<float>(t * t * (3 - 2 * t));
}

// How much a stretch [from, until) of frames still has at a time beside it: 1 within, none kBodyBlend away.
float Reach(double from, double until, double time, int fps) {
  const double beside = time < from ? from - time : time > until ? time - until : 0.0;
  return 1.0f - Smooth(beside / fps / kBodyBlend);
}

constexpr float kGotUp = 0.5f;   // metres

// Whether a take leaves the place it is at from the one of its seconds to the other.
bool GoesOff(const std::vector<BodyKey>& take, double from, double until) {
  const auto at = [&](double second) { return TakeAt(take, take.front().place, take.front().heading, second).position; };
  const WalkPoint was = at(from);
  const auto off = [&](const WalkPoint& place) { return std::hypot(place[0] - was[0], place[2] - was[2]) > kGotUp; };
  return off(at(until)) || std::any_of(take.begin(), take.end(), [&](const BodyKey& key) { return key.seconds > from && key.seconds < until && off(key.place); });
}

// The stretches a take plays. Who sits or lies at the same place after a while out of sight is taken for not having moved
// (SeenStretches); the recorder still followed where they were, and who went off meanwhile and came back is walked there.
std::vector<BodyStretch> SeenOf(const BodyTrack& track, const BodyUse& use, const std::vector<BodyKey>* take) {
  std::vector<BodyStretch> out = track.seen;
  // Cut after a death the take is a place alone.
  if (!take || take->size() < 2 || use.meets >= 0) return out;
  const double from = use.from, until = from + take->back().seconds;
  for (size_t i = 1; i < track.blocks.size(); ++i) {
    const double left = track.blocks[i - 1].times.back() / kBodyTicks, back = track.blocks[i].times.front() / kBodyTicks;
    if (back - left <= kBodyGap || back <= from || left >= until) continue;
    const auto over = std::find_if(out.begin(), out.end(), [&](const BodyStretch& one) { return one.from < left && one.until > back; });
    if (over == out.end() || !GoesOff(*take, std::max(left, from) - from, std::min(back, until) - from)) continue;
    const BodyStretch after{back, over->until};
    over->until = left;
    out.insert(over + 1, after);
  }
  return out;
}

constexpr double kLeapNear = 0.1;   // seconds

// Where the track has the body put elsewhere at a second a take begins at, or next to it: the recorder and the capture look
// at a body in the same ticks, but not both in each. Null: nowhere.
const BodyLeap* LeapAt(const BodyTrack& track, double second) {
  const BodyLeap* nearest = nullptr;
  double least = kLeapNear;
  for (const BodyLeap& leap : track.leaps) {
    const double before = leap.before / kBodyTicks, after = leap.after / kBodyTicks;
    if (before > second + kLeapNear) break;
    const double beside = second < before ? before - second : second > after ? second - after : 0.0;
    if (beside > least) continue;
    least = beside;
    nearest = &leap;
  }
  return nearest;
}

// Whether a take still has them where they were before it at one of its seconds: it goes on over the leap.
bool StillBefore(const BodyTrack& track, const BodyLeap& leap, const std::vector<BodyKey>& take, double second) {
  BodyReader reader;
  BodyBone was, is;
  if (!reader.BodyAt(track, leap.before / kBodyTicks, &was) || !reader.BodyAt(track, leap.after / kBodyTicks, &is)) return false;
  const WalkPoint at = TakeAt(take, take.front().place, take.front().heading, second).position;
  const auto apart = [&](const BodyBone& body) {
    return std::hypot(at[0] - body.place[0], at[1] + track.feet_below - body.place[1], at[2] - body.place[2]);
  };
  return was.place_is == BodyIs::Value && is.place_is == BodyIs::Value && apart(was) < apart(is);
}

// The last second of a track up to `second` at which the body was seen, else the first after it; below 0: at none.
double SeenBy(const BodyTrack& track, double second) {
  const uint32_t tick = static_cast<uint32_t>(std::max(0.0, second) * kBodyTicks + 0.5);
  const auto begun = [&](const BodyBlock& block) { return block.times.front() <= tick; };
  const auto next = std::partition_point(track.blocks.begin(), track.blocks.end(), begun);
  if (next == track.blocks.begin()) return track.blocks.empty() ? -1.0 : track.first();
  const std::vector<uint32_t>& times = std::prev(next)->times;
  return *std::prev(std::upper_bound(times.begin(), times.end(), tick)) / kBodyTicks;
}
// The first second of a track from `second` on at which it was; below 0: at none.
double SeenSince(const BodyTrack& track, double second) {
  const uint32_t tick = static_cast<uint32_t>(std::max(0.0, second) * kBodyTicks + 0.5);
  const auto over = [&](const BodyBlock& block) { return block.times.back() < tick; };
  const auto at = std::partition_point(track.blocks.begin(), track.blocks.end(), over);
  return at == track.blocks.end() ? -1.0 : *std::lower_bound(at->times.begin(), at->times.end(), tick) / kBodyTicks;
}

// A pose is that of a look at somebody when it was seen so near to it, and they had not turned away from it.
constexpr double kPoseOfTheLook = 1.0;   // seconds
constexpr double kTurnedAway = 0.17;     // radians

// Whether the track's pose at the second `pose` is the one of somebody whom the take has where the recorder's look at `look` found
// them. Who was followed without their movement for a while has none, nor has one who was somewhere else, or on a seat.
bool PoseOfTheLook(const BodyTrack& track, double pose, double look, const std::vector<BodyKey>& take, double from) {
  if (pose < 0 || std::fabs(pose - look) > kPoseOfTheLook) return false;
  const auto at = [&](double second) { return TakeAt(take, take.front().place, take.front().heading, std::max(0.0, second - from)); };
  const OnPath posed = at(pose), looked = at(look);
  if (std::fabs(std::remainder(static_cast<double>(posed.heading) - looked.heading, 2.0 * kPi)) > kTurnedAway) return false;
  const auto apart = [&](const float place[3]) { return std::hypot(posed.position[0] - place[0], posed.position[2] - place[2]); };
  BodyReader reader;
  BodyBone body;
  if (apart(looked.position.data()) > kGotUp || !reader.BodyAt(track, pose, &body) || body.place_is != BodyIs::Value) return false;
  return apart(body.place) < 2 * kGotUp;
}

// A take that goes on where somebody stood while nobody saw them: up to the first look at them (BodyUse::held_until) they have the
// pose of that, and from the last one on (BodyUse::held_from) the pose of the last. The idle of the game is another, and they would
// jump into it. `spans` has the take's own stretches from `first` on. Between the two looks nothing is held: where the recorder
// followed them without their movement, they may have turned.
void HoldThePose(std::vector<BodySpan>* spans, size_t first, const BodyUse& use, int walk, double start, double frames, int fps,
                 const BodyTrack& track, const std::vector<BodyKey>& take) {
  const size_t seen = spans->size();
  const double ends = start + frames;
  const auto frame_of = [&](double second) { return start + (second - use.from) * fps; };
  const auto hold = [&](double pose, double look, double from, double until) {
    if (!(until - from > 1e-6) || !PoseOfTheLook(track, pose, look, take, use.from)) return;
    BodySpan span;
    span.from = from;
    span.until = until;
    span.walk = walk;
    span.use = use;
    span.at = span.last = pose;
    span.holds = true;
    spans->push_back(std::move(span));
  };
  if (use.held_until >= 0) {
    const double pose = SeenSince(track, use.held_until);
    double until = std::min(ends, frame_of(pose));
    for (size_t i = first; i < seen; ++i) {
      if ((*spans)[i].until > frame_of(use.held_until)) until = std::min(until, (*spans)[i].from);
    }
    hold(pose, use.held_until, start, until);
  }
  if (use.held_from >= 0) {
    const double pose = SeenBy(track, use.held_from);
    double from = std::max(start, frame_of(pose));
    for (size_t i = first; i < seen; ++i) {
      if ((*spans)[i].from < frame_of(use.held_from)) from = std::max(from, (*spans)[i].until);
    }
    hold(pose, use.held_from, from, ends);
  }
  const auto sooner = [](const BodySpan& a, const BodySpan& b) { return a.from < b.from; };
  std::stable_sort(spans->begin() + static_cast<std::ptrdiff_t>(first), spans->end(), sooner);
}

// The stretches of one use: from the track's second `use.from` at the frame `start`, for `frames`. `take`: the walk's; null in
// a seat.
void AddSpans(std::vector<BodySpan>* out, const BodyUse& use, int walk, double start, double frames, int fps, const BodyTrackFor& track_for,
              const std::vector<BodyKey>* take = nullptr) {
  if (!use.has() || !use.on || !(frames > 0)) return;
  const BodyTrack* track = track_for(use);
  if (!track) return;
  const double from = use.from, until = use.from + frames / fps;
  const size_t first = out->size();
  for (const BodyStretch& seen : SeenOf(*track, use, take)) {
    double begins = std::max(from, seen.from), ends = std::min(until, seen.until);
    if (begins - from <= kBodyHolds) begins = from;
    if (until - ends <= kBodyHolds) ends = until;
    if (ends - begins < std::min(kBodyShortest, until - from) - 1e-9 || !(ends > begins)) continue;
    BodySpan span;
    span.from = start + (begins - from) * fps;
    span.until = start + (ends - from) * fps;
    span.walk = walk;
    span.use = use;
    span.at = begins;
    const BodyLeap* leap = take && use.meets < 0 ? LeapAt(*track, begins) : nullptr;
    if (leap && !StillBefore(*track, *leap, *take, begins - from)) span.reads_from = std::max(begins, leap->after / kBodyTicks);
    out->push_back(std::move(span));
  }
  if ((use.held_until >= 0 || use.held_from >= 0) && take && !take->empty()) {
    HoldThePose(out, first, use, walk, start, frames, fps, *track, *take);
  }
}

// The last span of a take goes on to the next one, when that goes right on with the same body.
void ReachTheNext(std::vector<BodySpan>* spans, const Item& actor, const std::vector<WalkBlock>& blocks, size_t walk, int fps,
                  const BodyTrackFor& track_for) {
  if (walk + 1 >= std::min(actor.walks.size(), blocks.size()) || spans->empty() || spans->back().walk != static_cast<int>(walk)) return;
  const Walk& next = actor.walks[walk + 1];
  const BodyUse& use = next.body;
  BodySpan& span = spans->back();
  if (!IsTake(next) || !use.on || use.file != span.use.file || use.track != span.use.track || use.meets >= 0 || span.use.meets >= 0) return;
  if (span.until < blocks[walk].start + blocks[walk].seconds * fps - 1e-6 || !GoesRightOn(blocks[walk], blocks[walk + 1], fps)) return;
  span.until = std::max(span.until, static_cast<double>(blocks[walk + 1].start));
  const BodyTrack* track = track_for(use);
  const BodyLeap* leap = track ? LeapAt(*track, use.from) : nullptr;
  // Up to its end this take has them where they were before that, also in a film cut to begin with the last frame of it, when
  // the capture had seen them at the other place by then.
  const std::vector<BodyKey>& take = actor.walks[walk].take;
  if (leap && StillBefore(*track, *leap, take, TakeSeconds(take))) span.reads_until = leap->before / kBodyTicks;
}

// An angle the short way, in radians.
double Wrapped(double angle) {
  while (angle > kPi) angle -= 2.0 * kPi;
  while (angle < -kPi) angle += 2.0 * kPi;
  return angle;
}

// A heading as BodyWriter::Add is given it: a turn about the axis that points up.
double HeadingOf(const BodyBone& body) { return 2.0 * std::atan2(static_cast<double>(body.turn[1]), static_cast<double>(body.turn[3])); }

bool HasPlace(const BodyBone& body) { return body.place_is == BodyIs::Value && body.turn_is == BodyIs::Value; }

// The first moment from a second on that has the body's place, and its second; below 0: none for kBodyHolds. The last pose in
// a seat has none, and a take may begin with it.
double FirstPlace(const BodyTrack& track, BodyReader* reader, double from, BodyBone* body) {
  const auto placed = [&](double at) { return reader->BodyAt(track, at, body) && HasPlace(*body); };
  if (placed(from)) return from;
  for (const BodyBlock& block : track.blocks) {
    if (block.times.back() / kBodyTicks <= from) continue;
    for (const uint32_t time : block.times) {
      const double at = time / kBodyTicks;
      if (at <= from) continue;
      if (at > from + kBodyHolds) return -1;
      if (placed(at)) return at;
    }
  }
  return -1;
}

// The track's times from a second on up to another.
template <typename Each>
void EachTime(const BodyTrack& track, double from, double until, const Each& each) {
  const auto first = std::partition_point(track.blocks.begin(), track.blocks.end(), [&](const BodyBlock& block) { return block.times.back() / kBodyTicks < from; });
  for (auto block = first; block != track.blocks.end(); ++block) {
    for (const uint32_t time : block->times) {
      const double at = time / kBodyTicks;
      if (at > until) return;
      if (at >= from) each(at);
    }
  }
}
bool SeenWithin(const BodyTrack& track, double from, double until) {
  bool seen = false;
  EachTime(track, from, until, [&](double) { seen = true; });
  return seen;
}

// The same of a take that goes on for `lasts` seconds from there, by a sample that was made: what is between two of them is
// mixed, and a take may begin between the last sample at one place and the first at another. The very sample they were put
// there with is passed over: the recorder may have seen them there a tick later. So is one that has the new pose at the old
// place (BodyLeap::pose_first).
double FirstSample(const BodyTrack& track, BodyReader* reader, double from, double lasts, BodyBone* body) {
  const auto put_there = [&](double at) {
    return std::any_of(track.leaps.begin(), track.leaps.end(),
                       [&](const BodyLeap& leap) { return leap.before / kBodyTicks < at && at <= leap.after / kBodyTicks; });
  };
  double found = -1;
  EachTime(track, from, from + std::min(kBodyHolds, lasts), [&](double at) {
    if (found < 0 && !put_there(at) && reader->BodyAt(track, at, body) && HasPlace(*body)) found = at;
  });
  if (found < 0) return FirstPlace(track, reader, from, body);
  reader->BodyAt(track, found, body);
  return found;
}

// Whether the body was seen about a second at which a take ended or somebody died.
bool SeenAt(const BodyTrack& track, double second) { return SeenWithin(track, second - kBodyHolds, second + kBodyGap); }

constexpr double kFallAtLeast = 0.5;     // seconds a track goes on past a death with the fall in it
constexpr double kHeldOn = 1e9;          // frames

// The last take's span goes on through the fall of the actor: from the take's end on, or from their death on when the
// recording lost sight of them between.
void AddTheFall(std::vector<BodySpan>* spans, const Item& actor, size_t walk, const WalkBlock& block, int fps, const BodyTrackFor& track_for) {
  const BodyUse& use = actor.walks[walk].body;
  if (!use.has() || !use.on) return;
  const double ends = block.start + TakeSeconds(actor.walks[walk].take) * fps;
  // One the film has die within the take did not die in the recording.
  if (actor.dies_at < ends - kBodyHolds * fps) return;
  for (const Ride& ride : RidesOf(actor)) {
    if (ride.until < 0 || ride.until > ends) return;   // in a seat then
  }
  const BodyTrack* track = track_for(use);
  if (!track || track->empty()) return;
  const auto second = [&](double frame) { return use.from + (frame - block.start) / fps; };
  // The track's seconds at which the take was over and they died, in a film cut after that too.
  const double ended = use.meets >= 0 ? use.meets : second(ends);
  const double died = use.died >= 0 ? use.died : use.meets >= 0 && actor.dies_at == 0 ? use.meets : second(actor.dies_at);
  const bool seen = SeenAt(*track, ended);
  double from = ends;
  if (use.meets >= 0) {
    // Cut after they fell: the take is only the place, and all of it is the fall's.
    from = seen ? block.start : std::max(block.start, actor.dies_at);
    spans->erase(std::remove_if(spans->begin(), spans->end(), [&](const BodySpan& span) { return span.walk == static_cast<int>(walk); }), spans->end());
  } else if (!seen) {
    from = actor.dies_at;
  }
  if (!seen && !SeenAt(*track, died)) return;
  // Hurt, they may lie still long before they die: they are held as they lay.
  const bool lay = track->ends == BodyEnd::Lies && track->last() >= ended - kBodyHolds;
  if (!lay && !HasTheFall(*track, died)) return;
  // The span that reaches the take's end is the walk's last, and goes on.
  if (spans->empty() || spans->back().walk != static_cast<int>(walk) || std::fabs(spans->back().until - from) > 1e-6) {
    BodySpan span;
    span.from = from;
    span.walk = static_cast<int>(walk);
    span.use = use;
    span.at = second(from);
    spans->push_back(std::move(span));
  }
  spans->back().until = kHeldOn;
  spans->back().falls = true;
  spans->back().last = track->last();
}

// Up to which frame somebody who lies where their take ended, at `ends`, stays there: until they walk or ride again, or a
// performance takes them off. `ends` itself for one who has a seat then.
double LiesThereUntil(const Item& actor, const std::vector<WalkBlock>& blocks, size_t walk, double ends, const ActorPlan* plan) {
  double until = walk + 1 < std::min(actor.walks.size(), blocks.size()) ? static_cast<double>(blocks[walk + 1].start) : kHeldOn;
  for (const Ride& ride : RidesOf(actor)) {
    if (ride.from > ends) until = std::min(until, static_cast<double>(ride.from));
    else if (ride.until < 0 || ride.until > ends) return ends;
  }
  if (!plan) return until;
  const std::vector<BodyKey>& take = actor.walks[walk].take;
  const WalkPoint lies = TakeAt(take, blocks[walk].from, blocks[walk].from_heading, TakeSeconds(take)).position;
  for (const Carried& carry : plan->carries) {
    if (carry.from < ends) continue;
    WalkPoint to = carry.place;
    float heading = carry.heading;
    CarryBy(GoneSince(carry, carry.into_until), to.data(), &heading);
    if (std::hypot(to[0] - lies[0], to[2] - lies[2]) > kGotUp) until = std::min(until, carry.from);
  }
  return until;
}

// Somebody who lives and lay on the ground as their take and their recording ended lies there on.
void LieOn(std::vector<BodySpan>* spans, const Item& actor, const std::vector<WalkBlock>& blocks, size_t walk, int fps,
           const BodyTrackFor& track_for, const ActorPlan* plan) {
  const BodyUse& use = actor.walks[walk].body;
  if (actor.passing || !actor.under.empty() || !use.has() || !use.on) return;
  const BodyTrack* track = track_for(use);
  const double lasts = TakeSeconds(actor.walks[walk].take);
  if (!track || std::fabs(track->last() - (use.meets >= 0 ? use.meets : use.from + lasts)) > kBodyHolds || !LiesAtTheEnd(*track)) return;
  // Cut after it was over the take is only the place, and they lie there from its first frame on.
  const double ends = blocks[walk].start + (use.meets >= 0 ? 0.0 : lasts * fps);
  BodySpan span;
  span.from = ends;
  span.until = LiesThereUntil(actor, blocks, walk, ends, plan);
  if (!(span.until > span.from)) return;
  span.walk = static_cast<int>(walk);
  span.use = use;
  span.at = span.last = track->last();
  span.holds = span.lies = true;
  spans->push_back(std::move(span));
}

}  // namespace

bool SeenAllAlong(const BodyTrack& track, double from, double until) {
  return std::any_of(track.seen.begin(), track.seen.end(), [&](const BodyStretch& seen) { return seen.from <= from + kBodyHolds && seen.until >= until - kBodyHolds; });
}

bool HasRealMovement(const Item& actor) {
  const auto plays = [](const BodyUse& use) { return use.has() && use.on; };
  return plays(actor.seat_body) || std::any_of(actor.walks.begin(), actor.walks.end(), [&](const Walk& walk) { return plays(walk.body); });
}

std::vector<BodySpan> BodySpansOf(const Item& actor, const std::vector<WalkBlock>& blocks, int fps, const BodyTrackFor& track_for,
                                  const ActorPlan* plan) {
  std::vector<BodySpan> spans;
  if (actor.kind != ItemKind::Actor || !track_for) return spans;
  fps = std::max(1, fps);
  for (size_t i = 0; i < actor.walks.size() && i < blocks.size(); ++i) {
    const Walk& walk = actor.walks[i];
    // One who lives and lay as their take ended, in a film cut after that, has it for the place alone.
    if (IsTake(walk) && (actor.dies_at >= 0 || walk.body.meets < 0)) {
      AddSpans(&spans, walk.body, static_cast<int>(i), blocks[i].start, TakeSeconds(walk.take) * fps, fps, track_for, &walk.take);
      ReachTheNext(&spans, actor, blocks, i, fps, track_for);
    }
    if (IsTake(walk) && actor.dies_at < 0) LieOn(&spans, actor, blocks, i, fps, track_for, plan);
    if (IsTake(walk) && actor.dies_at >= 0 && i + 1 == std::min(actor.walks.size(), blocks.size())) AddTheFall(&spans, actor, i, blocks[i], fps, track_for);
  }
  if (actor.seat_body.has() && actor.seat_body.on) {
    const BodyTrack* track = track_for(actor.seat_body);
    const double ends = track ? actor.seat_body_at + (track->last() - actor.seat_body.from) * fps : 0;
    for (const Ride& ride : RidesOf(actor)) {
      const double from = std::max(ride.from, actor.seat_body_at);
      BodyUse use = actor.seat_body;
      use.from += static_cast<float>((from - actor.seat_body_at) / fps);
      AddSpans(&spans, use, -1, from, (ride.until >= 0 ? std::min<double>(ride.until, ends) : ends) - from, fps, track_for);
    }
  }
  std::stable_sort(spans.begin(), spans.end(), [](const BodySpan& a, const BodySpan& b) { return a.from < b.from; });
  return spans;
}

bool HasTheFall(const BodyTrack& track, double death) {
  // One who lay already may have been lost sight of as they died.
  if (track.ends == BodyEnd::Lies && track.last() >= death - kBodyHolds) return true;
  if (track.last() < death + kFallAtLeast) return false;
  // The recording may have stopped before they came to rest: what there is of their fall is theirs all the same.
  return track.ends != BodyEnd::Moves || (track.to_the_end && CameDownSince(track, death));
}

double KeptFallSecond(int dies_at, double time, int fps, double last) {
  return dies_at <= 0 ? last : std::clamp((time - dies_at) / std::max(1, fps), 0.0, last);
}

BodyMoment RealBodyAt(const Item& actor, const std::vector<BodySpan>& spans, double time, int fps) {
  BodyMoment now;
  fps = std::max(1, fps);
  if (DeathAt(actor, time)) return now;
  if (actor.dies_at >= 0 && time >= actor.dies_at) {
    for (size_t i = 0; i < spans.size(); ++i) {
      if (!spans[i].falls || time < spans[i].from) continue;
      now.span = static_cast<int>(i);
      now.inside = now.fallen = true;
      now.seconds = std::min(spans[i].at + (time - spans[i].from) / fps, spans[i].last);
      now.body = now.upper = now.face = 1;
    }
    return now;
  }
  // Within what is the span's own of the track.
  const auto kept_to = [](const BodySpan& span, double second) { return std::max(span.reads_from, std::min(second, span.reads_until)); };
  float most = 0;
  for (size_t i = 0; i < spans.size(); ++i) {
    const BodySpan& span = spans[i];
    const bool inside = time >= span.from && time < span.until;
    // In a seat only while it is sat in: before it and after it he is on his feet.
    const float reach = inside ? 1.0f : span.walk < 0 ? 0.0f : Reach(span.from, span.until, time, fps);
    if (!(reach > most) && !(inside && !now.inside)) continue;
    most = reach;
    now.span = static_cast<int>(i);
    now.inside = inside;
    now.seconds = kept_to(span, span.at + (std::clamp(time, span.from, span.until) - span.from) / fps);
    if (span.falls || span.holds) now.seconds = std::min(now.seconds, span.last);
  }
  if (now.span < 0) return now;
  float whole = 0, upper = 0;
  for (const Clip& clip : actor.clips) {
    const float has = Reach(clip.start, clip.start + clip.length, time, fps);
    if (clip.upper_body) upper = std::max(upper, has);
    else whole = std::max(whole, has);
  }
  now.body = most * (1.0f - whole);
  now.upper = now.body * (1.0f - upper);
  now.face = FaceAt(actor.faces, time) ? 0.0f : now.body;
  if (!now.any()) now = BodyMoment{};
  return now;
}

double RideReach(const Item& actor, int fps) { return actor.seat_body.has() ? std::max(2.0, kBodyHolds * fps) : 2.0; }

bool RealUpTo(const std::vector<BodySpan>& spans, double frame, double within) {
  return std::any_of(spans.begin(), spans.end(), [&](const BodySpan& span) { return span.walk >= 0 && !span.lies && span.from < frame - 1 && std::fabs(span.until - frame) <= within; });
}

bool RealFrom(const std::vector<BodySpan>& spans, double frame, double within) {
  return std::any_of(spans.begin(), spans.end(), [&](const BodySpan& span) { return span.walk >= 0 && span.until > frame + 1 && std::fabs(span.from - frame) <= within; });
}

namespace {

// How much higher than it was the take has somebody at a second of it whose feet had not been measured then, as at the start
// of a recording (core/feet_height.h): the track, which is put together at its end, has the measured ones. 0 for all others.
double TooHighBy(const BodyTrack& track, const Walk& walk, double second, const BodyBone& body) {
  const OnPath took = TakeAt(walk.take, walk.take.front().place, walk.take.front().heading, second);
  const double over = took.position[1] - (body.place[1] - static_cast<double>(track.feet_below));
  if (std::hypot(took.position[0] - body.place[0], took.position[2] - body.place[2]) > 2.0f * kTakeMetres) return 0;
  if (std::fabs(Wrapped(took.heading - HeadingOf(body))) > 2.0 * kTakeRadians) return 0;
  const auto by = [&](float standard) { return std::fabs(over - (track.feet_below - standard)) <= kTakeMetres; };
  return by(kPersonMiddleOverFeet) || by(kAnimalMiddleOverFeet) ? over : 0;
}

// The take's place where the span begins, as the film has it and as it was recorded.
BodyMeeting MeetingOf(const BodyTrack& track, BodyReader* reader, const Walk& walk, const WalkBlock& block, const BodySpan& span) {
  BodyMeeting out;
  BodyBone first;
  const BodyUse& use = walk.body;
  const double starts = use.meets >= 0 ? use.meets : use.from;
  double begins = span.at;
  if (use.meets >= 0 && SeenAt(track, use.meets)) begins = use.meets;
  else if (use.meets >= 0 && use.died >= 0) begins = use.died;   // lost sight of as the take ended
  begins = std::min(std::max({begins, track.first(), span.reads_from}), span.reads_until);
  // Of one who lies after a cut of the film the take is the place of that very moment, and they may still be falling.
  const double meet = use.meets >= 0 ? FirstPlace(track, reader, begins, &first)
                                     : FirstSample(track, reader, begins, starts + TakeSeconds(walk.take) - begins, &first);
  if (meet < 0) return out;
  OnPath film = TakeAt(walk.take, block.from, block.from_heading, meet - starts);
  film.position[1] -= static_cast<float>(TooHighBy(track, walk, meet - starts, first));
  out.found = true;
  out.film = film.position;
  out.turn = Wrapped(film.heading - HeadingOf(first));
  // The track has the body's middle, a take where its feet are.
  const double was[3] = {first.place[0], first.place[1] - static_cast<double>(track.feet_below), first.place[2]};
  double apart = 0;
  for (size_t i = 0; i < 3; ++i) {
    out.first[i] = first.place[i];
    out.was[i] = was[i];
    apart += (film.position[i] - was[i]) * (film.position[i] - was[i]);
  }
  // A take's keys follow the recording to a centimetre and half a degree. One that is played where it was recorded is put
  // exactly there.
  out.there = std::sqrt(apart) <= 2.0 * kTakeMetres && std::fabs(out.turn) <= 2.0 * kTakeRadians;
  if (out.there) out.turn = 0;
  out.cos_turn = std::cos(out.turn);
  out.sin_turn = std::sin(out.turn);
  return out;
}

bool PlaceFrom(const BodyMeeting& meeting, const BodyBone& body, WalkPoint* place, float* heading) {
  if (!meeting.found) return false;
  double by[3];
  for (size_t i = 0; i < 3; ++i) by[i] = static_cast<double>(body.place[i]) - meeting.first[i];
  // With y up a turn by h takes (x, z) to (x cos h + z sin h, z cos h - x sin h).
  const double c = meeting.cos_turn, s = meeting.sin_turn;
  const double at[3] = {by[0] * c + by[2] * s, by[1], by[2] * c - by[0] * s};
  for (size_t i = 0; i < 3; ++i) (*place)[i] = static_cast<float>((meeting.there ? meeting.was[i] : static_cast<double>(meeting.film[i])) + at[i]);
  *heading = static_cast<float>(Wrapped(HeadingOf(body) + meeting.turn));
  return true;
}

}  // namespace

bool BodyPlace(const BodyTrack& track, BodyReader* reader, const Walk& walk, const WalkBlock& block, const BodySpan& span, const BodyBone& body,
               WalkPoint* place, float* heading) {
  return HasPlace(body) && PlaceFrom(MeetingOf(track, reader, walk, block, span), body, place, heading);
}

bool KeptBodyPlace::Of(const Document& doc, const BodyTrack& track, BodyReader* reader, const Walk& walk, const WalkBlock& block,
                       const BodySpan& span, const BodyBone& body, WalkPoint* place, float* heading) {
  if (!HasPlace(body)) return false;
  // A take is only ever replaced as a whole: where it lies in memory and the document's count say whether it is the same.
  const bool same = made_ > 0 && serial_ == doc.serial() && revision_ == doc.revision() && shot_ == doc.shot_index() && played_ == span.use &&
                    use_ == walk.body && at_ == span.at && from_ == block.from && from_heading_ == block.from_heading &&
                    take_ == walk.take.data() && keys_ == walk.take.size();
  if (!same) {
    meeting_ = MeetingOf(track, reader, walk, block, span);
    serial_ = doc.serial();
    revision_ = doc.revision();
    shot_ = doc.shot_index();
    played_ = span.use;
    use_ = walk.body;
    at_ = span.at;
    from_ = block.from;
    from_heading_ = block.from_heading;
    take_ = walk.take.data();
    keys_ = walk.take.size();
    ++made_;
  }
  return PlaceFrom(meeting_, body, place, heading);
}

bool PlayRealMovement(Document* doc, int actor, const std::string& file, bool on) {
  const Item* item = nullptr;
  for (const Item& one : doc->shot().items) {
    if (one.id == actor && one.kind == ItemKind::Actor) item = &one;
  }
  if (!item || file.empty()) return false;
  const auto changes = [&](const BodyUse& use) { return use.file == file && use.on != on; };
  if (!changes(item->seat_body) && std::none_of(item->walks.begin(), item->walks.end(), [&](const Walk& walk) { return changes(walk.body); })) return false;
  Item* edit = doc->EditItem(actor, on ? "Real movement" : "Walk again");
  if (!edit) return false;
  if (edit->seat_body.file == file) edit->seat_body.on = on;
  for (Walk& walk : edit->walks) {
    if (walk.body.file == file) walk.body.on = on;
  }
  return true;
}

std::vector<std::string> MovementFilesOf(const Film& film) {
  std::vector<std::string> files;
  const auto add = [&](const BodyUse& use) {
    if (use.has() && std::find(files.begin(), files.end(), use.file) == files.end()) files.push_back(use.file);
  };
  for (const Shot& shot : film.shots) {
    for (const Item& item : shot.items) {
      add(item.seat_body);
      for (const Walk& walk : item.walks) add(walk.body);
    }
  }
  return files;
}

void FootSlide::Add(double seconds, const WalkPoint& body, float heading, const float left[3], const float right[3]) {
  if (!last_.empty() && (seconds <= last_.back().seconds || seconds - last_.back().seconds > 0.2)) last_.clear();
  One now;
  now.seconds = seconds;
  now.body = body;
  now.heading = heading;
  for (int i = 0; i < 3; ++i) {
    now.feet[0][i] = left[i];
    now.feet[1][i] = right[i];
  }
  last_.push_back(now);
  if (last_.size() < 4) return;
  if (last_.size() > 4) last_.erase(last_.begin());
  // From the second of the four to the third, for each has one before it and one after it.
  const One& a = last_[1];
  const One& b = last_[2];
  const double step = b.seconds - a.seconds;
  if (std::hypot(b.body[0] - a.body[0], b.body[2] - a.body[2]) < 0.8 * step) return;   // standing says nothing
  for (int shift = -1; shift <= 1; ++shift) {
    double slowest = 1e9;
    for (int foot = 0; foot < 2; ++foot) {
      double at[2][3];
      for (int k = 0; k < 2; ++k) {
        const One& of_body = last_[static_cast<size_t>(1 + k)];
        const float* f = last_[static_cast<size_t>(1 + k + shift)].feet[foot];
        const double c = std::cos(of_body.heading), s = std::sin(of_body.heading);
        at[k][0] = of_body.body[0] + f[0] * c + f[2] * s;
        at[k][1] = of_body.body[1] + f[1];
        at[k][2] = of_body.body[2] + f[2] * c - f[0] * s;
      }
      slowest = std::min(slowest, std::hypot(at[1][0] - at[0][0], at[1][1] - at[0][1], at[1][2] - at[0][2]));
    }
    slid_[shift + 1] += slowest;
  }
  walked_ += step;
  ++steps_;
}

float FootSlide::Speed(int shift) const {
  if (shift < -1 || shift > 1 || walked_ < 1.0) return -1;
  return static_cast<float>(slid_[shift + 1] / walked_);
}

}  // namespace gta6d
