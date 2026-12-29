#include "core/performance_carry.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

#include "core/act_clips.h"
#include "core/lies_on.h"
#include "core/performance.h"
#include "core/ride.h"

namespace gta6d {
namespace {

// The film's frames in which something else than a clip has an actor's legs: a ride in one of the film's vehicles, or an act
// for two on the other's row.
struct Span {
  double from = 0, until = 0;
};

std::vector<Span> SpansOf(const std::vector<Item>& items, const Item& actor, double end) {
  std::vector<Span> spans;
  for (const Ride& ride : RidesOf(actor)) {
    const bool there = std::any_of(items.begin(), items.end(),
                                   [&](const Item& item) { return item.id == ride.vehicle && item.kind == ItemKind::Vehicle; });
    if (there) spans.push_back(Span{static_cast<double>(ride.from), ride.until < 0 ? end : ride.until});
  }
  for (const Item& other : items) {
    if (other.kind != ItemKind::Actor || other.id == actor.id) continue;
    for (const Clip& clip : other.clips) {
      std::string act;
      int partner = 0;
      if (!ParseActClip(clip.label, &act, &partner) || partner != actor.id) continue;
      spans.push_back(Span{static_cast<double>(clip.start), static_cast<double>(clip.start) + clip.length});
    }
  }
  return spans;
}

// The first stretch in `from` to `end` that is none of the walks and none of the spans; empty when there is none.
Span FreeStretch(const std::vector<WalkBlock>& blocks, const std::vector<Span>& spans, double from, double end) {
  for (bool moved = true; moved && from < end;) {
    moved = false;
    if (const int walk = WalkAt(blocks, from); walk >= 0) {
      from = static_cast<double>(blocks[static_cast<size_t>(walk)].start) + blocks[static_cast<size_t>(walk)].frames;
      moved = true;
    }
    for (const Span& span : spans) {
      if (from < span.from || from >= span.until) continue;
      from = span.until;
      moved = true;
    }
  }
  if (from >= end) return Span{end, end};
  for (const WalkBlock& block : blocks) {
    if (block.start >= from) end = std::min(end, static_cast<double>(block.start));
  }
  for (const Span& span : spans) {
    if (span.from >= from && span.until > span.from) end = std::min(end, span.from);
  }
  return Span{from, end};
}

bool OnAVehicle(const std::vector<Item>& items, const Item& actor) {
  return actor.perch > 0 && std::any_of(items.begin(), items.end(), [&](const Item& item) {
           return item.id == actor.perch && item.kind == ItemKind::Vehicle;
         });
}

// What an actor's walk blocks are worked out from, as one number (never 0). A take's keys are not gone through one by one:
// they are only ever replaced as a whole or cut.
uint64_t MadeOf(const Item& actor, int fps) {
  uint64_t sum = 14695981039346656037ull;
  const auto add = [&](const auto& value) {
    static_assert(std::is_arithmetic_v<std::remove_cv_t<std::remove_reference_t<decltype(value)>>>);
    uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(value));
    sum = (sum ^ bits) * 1099511628211ull;
    sum ^= sum >> 32;
  };
  const auto add_point = [&](const WalkPoint& point) {
    for (const float along : point) add(along);
  };
  add(fps);
  add_point(MarkOf(actor));
  add(actor.heading);
  for (const Walk& walk : actor.walks) {
    add(walk.start);
    add(static_cast<int>(walk.gait));
    add(walk.curve);
    add(walk.pace);
    add(walk.gait_keys.size());
    for (const GaitKey& key : walk.gait_keys) {
      add(key.at);
      add(static_cast<int>(key.gait));
    }
    add(walk.points.size());
    for (const WalkPoint& point : walk.points) add_point(point);
    add(walk.take.size());
    if (walk.take.empty()) continue;
    if (walk.apart) {
      add_point(walk.apart_place);
      add(walk.apart_heading);
    }
    add(reinterpret_cast<uintptr_t>(walk.take.data()));
    for (const BodyKey* key : {&walk.take.front(), &walk.take.back()}) {
      add(key->seconds);
      add_point(key->place);
      add(key->heading);
    }
  }
  return sum | 1;
}

void KeepBlocks(ActorPlan* plan, const Item& actor, int fps, const GaitTable& gaits) {
  if (actor.kind != ItemKind::Actor || actor.walks.empty()) return;
  plan->blocks = WalkBlocksOf(actor, fps, gaits, &plan->restart);
  plan->made_of = MadeOf(actor, fps);
}

bool StillOf(const Item& actor, const ActorPlan& plan, int fps) { return plan.made_of != 0 && plan.made_of == MadeOf(actor, fps); }

ActorPlan WithoutBlocks(const std::vector<Item>& items, const Item& actor, const WalkRestart& rides, int fps, const GaitTable& gaits,
                        const PerformanceFor& performance_for, const GroundAfter& ground);

}  // namespace

double PerformanceInto(const Clip& clip, double frame, int fps, float seconds, bool loops) {
  if (!(seconds > 0)) return 0;
  const double into = ClipMoment(clip, frame, fps) / 60.0 / static_cast<double>(seconds);
  return loops ? std::max(0.0, into) : std::clamp(into, 0.0, 1.0);
}

WaySpot GoneSince(const Carried& carry, double into) {
  if (!carry.one) return WaySpot{};
  return Then(Back(GoneBy(carry.one->way, carry.into)), GoneBy(carry.one->way, into));
}

void StartOfRound(const Carried& carry, int round, float place[3], float* heading) {
  for (size_t i = 0; i < 3; ++i) place[i] = carry.place[i];
  *heading = carry.heading;
  if (!carry.one) return;
  WaySpot start = Back(GoneBy(carry.one->way, carry.into));
  for (int i = 0; i < round; ++i) start = Then(start, RoundOf(carry.one->way));
  CarryBy(start, place, heading);
}

ActorPlan PlanActor(const std::vector<Item>& items, const Item& actor, const WalkRestart& rides, int fps, const GaitTable& gaits,
                    const PerformanceFor& performance_for, const GroundAfter& ground, const BodyTrackFor& track_for) {
  WalkRestart from = rides;
  std::vector<double> lies;
  if (track_for) lies = LiesAfterWalks(actor, track_for, fps, gaits, &from);
  ActorPlan plan = WithoutBlocks(items, actor, from, fps, gaits, performance_for, ground);
  KeepBlocks(&plan, actor, fps, gaits);
  plan.lies = std::move(lies);
  return plan;
}

std::vector<WalkBlock> BlocksByPlan(const Item& actor, const ActorPlan& plan, int fps, const GaitTable& gaits) {
  return StillOf(actor, plan, fps) ? plan.blocks : WalkBlocksOf(actor, fps, gaits, &plan.restart);
}

Stand StandByPlan(const Item& actor, const ActorPlan& plan, double frame, int fps, const GaitTable& gaits) {
  if (!StillOf(actor, plan, fps)) return StandOf(actor, frame, fps, gaits, &plan.restart);
  return StandAmong(plan.blocks, actor.walks, MarkOf(actor), MarkHeading(actor), frame, fps, gaits, &plan.restart);
}

ActorPlan PlanOfACopy(const ActorPlan& plan, const Item& actor, const Item& copy, int fps) {
  ActorPlan its = plan;
  its.made_of = StillOf(actor, plan, fps) ? MadeOf(copy, fps) : 0;
  return its;
}

namespace {

ActorPlan WithoutBlocks(const std::vector<Item>& items, const Item& actor, const WalkRestart& rides, int fps, const GaitTable& gaits,
                        const PerformanceFor& performance_for, const GroundAfter& ground) {
  ActorPlan plan;
  plan.restart = rides;
  plan.ground = ground;
  if (actor.kind != ItemKind::Actor || actor.clips.empty() || !performance_for || OnAVehicle(items, actor)) return plan;
  std::vector<std::pair<int, const GamePerformance*>> clips;
  for (size_t i = 0; i < actor.clips.size(); ++i) {
    const Clip& clip = actor.clips[i];
    const GamePerformance* one = clip.upper_body || clip.length <= 0 ? nullptr : performance_for(actor, clip);
    if (one && !one->way.empty() && one->seconds > 0) clips.emplace_back(static_cast<int>(i), one);
  }
  if (clips.empty()) return plan;
  std::stable_sort(clips.begin(), clips.end(), [&](const auto& a, const auto& b) {
    return actor.clips[static_cast<size_t>(a.first)].start < actor.clips[static_cast<size_t>(b.first)].start;
  });

  std::vector<WalkExit> exits;
  if (rides.frame >= 0) {
    exits.push_back(rides);
    exits.insert(exits.end(), rides.later.begin(), rides.later.end());
  }
  const auto with = [&](const WalkExit& one_more) {
    std::vector<WalkExit> all = exits;
    const auto at = std::lower_bound(all.begin(), all.end(), one_more.frame, [](const WalkExit& a, int frame) { return a.frame < frame; });
    if (at != all.end() && at->frame == one_more.frame) *at = one_more;
    else all.insert(at, one_more);
    return all;
  };
  const auto restart_of = [](const std::vector<WalkExit>& all) {
    WalkRestart restart;
    if (all.empty()) return restart;
    static_cast<WalkExit&>(restart) = all.front();
    restart.later.assign(all.begin() + 1, all.end());
    return restart;
  };

  for (const auto& [index, one] : clips) {
    const Clip& clip = actor.clips[static_cast<size_t>(index)];
    const bool loops = RepeatPerformance(*one, clip, fps);
    double from = clip.start;
    double end = static_cast<double>(clip.start) + clip.length;
    if (actor.dies_at >= 0) end = std::min(end, static_cast<double>(actor.dies_at));
    const std::vector<Span> spans = SpansOf(items, actor, end);
    // Each stretch it has the body for: a walk or a ride in the middle of it takes the actor elsewhere, and it goes on there.
    while (from < end) {
      const WalkRestart before = restart_of(exits);
      const Span free = FreeStretch(WalkBlocksOf(actor, fps, gaits, &before), spans, from, end);
      if (free.until <= free.from) break;
      WalkExit exit;
      exit.frame = static_cast<int>(std::ceil(free.until - 1e-9));
      exit.stays = true;
      // Where the actor stands as it begins; the walk after it no longer says so (WalkExit), it will set off from the exit.
      const WalkRestart now = restart_of(with(exit));
      const Stand stand = StandOf(actor, free.from, fps, gaits, &now);
      Carried carry;
      carry.clip = index;
      carry.one = one;
      carry.loops = loops;
      carry.from = free.from;
      carry.until = free.until;
      carry.into = PerformanceInto(clip, free.from, fps, one->seconds, loops);
      carry.into_until = PerformanceInto(clip, free.until, fps, one->seconds, loops);
      carry.place = stand.position;
      carry.heading = stand.heading;
      exit.placed = true;
      exit.place = carry.place;
      exit.heading = carry.heading;
      CarryBy(GoneSince(carry, carry.into_until), exit.place.data(), &exit.heading);
      exit.heading = std::remainder(exit.heading, 6.28318531f);
      if (float height = 0; ground && ground(carry, carry.into_until, &height)) exit.place[1] = height;
      exits = with(exit);
      plan.carries.push_back(carry);
      from = free.until;
    }
  }
  plan.restart = restart_of(exits);
  return plan;
}

}  // namespace

const Carried* CarriedAt(const ActorPlan& plan, double frame) {
  for (const Carried& carry : plan.carries) {
    if (frame >= carry.from && frame < carry.until) return &carry;
  }
  return nullptr;
}

Stand BodyAt(const Item& actor, const ActorPlan& plan, double frame, int fps, const GaitTable& gaits) {
  const Carried* carry = CarriedAt(plan, frame);
  if (!carry || carry->clip >= static_cast<int>(actor.clips.size())) return StandByPlan(actor, plan, frame, fps, gaits);
  const double into = PerformanceInto(actor.clips[static_cast<size_t>(carry->clip)], frame, fps, carry->one->seconds, carry->loops);
  Stand body;
  body.position = carry->place;
  body.heading = carry->heading;
  CarryBy(GoneSince(*carry, into), body.position.data(), &body.heading);
  if (float height = 0; plan.ground && plan.ground(*carry, into, &height)) body.position[1] = height;
  return body;
}

namespace {

float Eased(double u) {
  const float t = static_cast<float>(std::clamp(u, 0.0, 1.0));
  return t * t * (3.0f - 2.0f * t);
}

// The heading a camera takes the actor for `into` a carry's performance: by how far the performance is, not by the body.
float SteadyHeading(const Carried& carry, double into) {
  const PerformanceWay& way = carry.one->way;
  const float turns = std::remainder(RoundOf(way).turned, 6.28318531f);
  const double whole = carry.loops ? std::floor(into) : 0.0;
  return carry.heading + GoneBy(way, 0).turned - GoneBy(way, carry.into).turned + turns * (static_cast<float>(whole) + Eased(into - whole));
}

float Apart(float a, float b) { return std::remainder(a - b, 6.28318531f); }

}  // namespace

Stand SteadyAt(const Item& actor, const ActorPlan& plan, double frame, int fps, const GaitTable& gaits) {
  Stand steady = BodyAt(actor, plan, frame, fps, gaits);
  const double reach = kSteadySeconds * std::max(1, fps);
  const bool near_one = std::any_of(plan.carries.begin(), plan.carries.end(), [&](const Carried& carry) {
    return frame > carry.from - reach && frame < carry.until + reach;
  });
  if (!near_one) return steady;
  constexpr int kEachSide = 3;
  constexpr double kSameStretch = 2.0;   // metres: further off is a cut (out of a car), not a step
  double sum[3] = {}, weights = 0;
  for (int i = -kEachSide; i <= kEachSide; ++i) {
    WalkPoint at = i == 0 ? steady.position : BodyAt(actor, plan, frame + reach * i / kEachSide, fps, gaits).position;
    if (std::hypot(at[0] - steady.position[0], at[2] - steady.position[2]) > kSameStretch) at = steady.position;
    const double weight = kEachSide + 1 - std::abs(i);
    for (size_t k = 0; k < 3; ++k) sum[k] += weight * static_cast<double>(at[k]);
    weights += weight;
  }
  for (size_t k = 0; k < 3; ++k) steady.position[k] = static_cast<float>(sum[k] / weights);
  const Carried* in = CarriedAt(plan, frame);
  if (in) {
    const double into = PerformanceInto(actor.clips[static_cast<size_t>(in->clip)], frame, fps, in->one->seconds, in->loops);
    steady.heading = SteadyHeading(*in, into);
  }
  // Over to and from it in the stand (or the next clip) beside it.
  for (const Carried& carry : plan.carries) {
    if (&carry == in) continue;
    if (!in && frame < carry.from && frame > carry.from - reach) {
      steady.heading += Apart(SteadyHeading(carry, carry.into), carry.heading) * Eased(1.0 - (carry.from - frame) / reach);
    }
    if (frame >= carry.until && frame < carry.until + reach && (!in || in->from < carry.until + 1e-6)) {
      const float ends = in ? SteadyHeading(*in, in->into) : BodyAt(actor, plan, carry.until, fps, gaits).heading;
      steady.heading += Apart(SteadyHeading(carry, carry.into_until), ends) * Eased(1.0 - (frame - carry.until) / reach);
    }
  }
  return steady;
}

std::shared_ptr<const ActorPlan> ActorPlans::Get(const Document& doc, const Item& actor, const void* tracks, uint64_t world,
                                                 const std::function<ActorPlan(const Item&)>& make) {
  const std::vector<Item>& items = doc.shot().items;
  const bool own = std::any_of(items.begin(), items.end(), [&](const Item& item) { return &item == &actor; });
  if (!own) return std::make_shared<const ActorPlan>(make(actor));
  std::lock_guard<std::mutex> lock(mutex_);
  if (doc.serial() != serial_ || doc.revision() != revision_ || doc.shot_index() != shot_ || world != world_) {
    plans_.clear();
    serial_ = doc.serial();
    revision_ = doc.revision();
    shot_ = doc.shot_index();
    world_ = world;
  }
  Kept& kept = plans_[actor.id];
  if (!kept.plan || kept.tracks != tracks) {
    kept.plan = std::make_shared<const ActorPlan>(make(actor));
    kept.tracks = tracks;
    ++made_;
  }
  return kept.plan;
}

uint64_t ActorPlans::made() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return made_;
}

}  // namespace gta6d
