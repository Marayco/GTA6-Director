#include "core/lies_on.h"

#include <algorithm>
#include <cmath>

#include "core/performance_carry.h"
#include "core/ride.h"

namespace gta6d {
namespace {

constexpr float kTakenOff = 0.5f;   // metres a performance leaves them from where they lay
constexpr double kLiesOn = 1e9;     // frames

}  // namespace

bool LiesAfter(const Item& actor, size_t walk, const BodyTrackFor& track_for) {
  if (actor.dies_at >= 0 || actor.passing || !actor.under.empty() || walk >= actor.walks.size() || actor.walks[walk].take.size() < 2) return false;
  const BodyUse& use = actor.walks[walk].body;
  if (!use.has() || !use.on) return false;
  const BodyTrack* track = track_for(use);
  const double ended = use.meets >= 0 ? use.meets : use.from + TakeSeconds(actor.walks[walk].take);
  return track && track->lies_down && std::fabs(track->last() - ended) <= kBodyHolds;
}

std::vector<double> LiesAfterWalks(const Item& actor, const BodyTrackFor& track_for) {
  std::vector<double> lies;
  for (size_t i = 0; i < actor.walks.size(); ++i) {
    if (!LiesAfter(actor, i, track_for)) continue;
    lies.resize(actor.walks.size(), -1);
    lies[i] = TakeSeconds(actor.walks[i].take);
  }
  return lies;
}

LyingTime LyingAfter(const Item& actor, const std::vector<WalkBlock>& blocks, size_t walk, int fps, const ActorPlan* plan) {
  const std::vector<BodyKey>& take = actor.walks[walk].take;
  LyingTime lies;
  // Cut after it was over the take is only the place, and they lie there from its first frame on.
  lies.from = blocks[walk].start + (actor.walks[walk].body.meets >= 0 ? 0.0 : TakeSeconds(take) * fps);
  lies.until = walk + 1 < std::min(actor.walks.size(), blocks.size()) ? static_cast<double>(blocks[walk + 1].start) : kLiesOn;
  for (const Ride& ride : RidesOf(actor)) {
    if (ride.from > lies.from) lies.until = std::min(lies.until, static_cast<double>(ride.from));
    else if (ride.until < 0 || ride.until > lies.from) return {lies.from, lies.from};
  }
  if (!plan || plan->carries.empty()) return lies;
  const WalkPoint place = TakeAt(take, blocks[walk].from, blocks[walk].from_heading, TakeSeconds(take)).position;
  for (const Carried& carry : plan->carries) {
    if (carry.from < lies.from) continue;
    WalkPoint to = carry.place;
    float heading = carry.heading;
    CarryBy(GoneSince(carry, carry.into_until), to.data(), &heading);
    if (std::hypot(to[0] - place[0], to[2] - place[2]) > kTakenOff) lies.until = std::min(lies.until, carry.from);
  }
  return lies;
}

}  // namespace gta6d
