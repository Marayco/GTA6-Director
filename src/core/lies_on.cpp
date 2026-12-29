#include "core/lies_on.h"

#include <algorithm>
#include <cmath>

#include "core/performance_carry.h"
#include "core/recorded_scene.h"
#include "core/ride.h"

namespace gta6d {
namespace {

constexpr float kTakenOff = 0.5f;   // metres a performance leaves them from where they lay
constexpr double kLiesOn = 1e9;     // frames

// How many of `count` looks at somebody (`at`: BodyKey or BodySample) are left without the last ones, if those have them
// elsewhere than the track ends, for no longer than kBodyHolds.
template <typename At>
size_t LooksWhileThere(size_t count, const At& at, const BodyTrack& track) {
  BodyReader reader;
  BodyBone body;
  if (count == 0 || !reader.BodyAt(track, track.last(), &body) || body.place_is != BodyIs::Value) return count;
  size_t left = count;
  while (left > 0 && std::hypot(at(left - 1).place[0] - body.place[0], at(left - 1).place[2] - body.place[2]) > kTakenOff) --left;
  return left > 0 && at(count - 1).seconds - at(left - 1).seconds <= kBodyHolds ? left : count;
}

void AddExit(const WalkExit& exit, WalkRestart* restart) {
  std::vector<WalkExit> all;
  if (restart->frame >= 0) all.push_back(*restart);
  all.insert(all.end(), restart->later.begin(), restart->later.end());
  const auto at = std::lower_bound(all.begin(), all.end(), exit.frame, [](const WalkExit& one, int frame) { return one.frame < frame; });
  if (at != all.end() && at->frame == exit.frame) return;
  all.insert(at, exit);
  static_cast<WalkExit&>(*restart) = all.front();
  restart->later.assign(all.begin() + 1, all.end());
}

}  // namespace

bool LiesAfter(const Item& actor, size_t walk, const BodyTrackFor& track_for) {
  if (actor.dies_at >= 0 || actor.passing || !actor.under.empty() || walk >= actor.walks.size() || actor.walks[walk].take.size() < 2) return false;
  const BodyUse& use = actor.walks[walk].body;
  if (!use.has() || !use.on) return false;
  const BodyTrack* track = track_for(use);
  const double ended = use.meets >= 0 ? use.meets : use.from + TakeSeconds(actor.walks[walk].take);
  return track && track->lies_down && std::fabs(track->last() - ended) <= kBodyHolds;
}

double LiesFrom(const Walk& walk, const BodyTrack& track) {
  const std::vector<BodyKey>& take = walk.take;
  const size_t left = LooksWhileThere(take.size(), [&](size_t i) -> const BodyKey& { return take[i]; }, track);
  return left > 0 ? take[left - 1].seconds : 0.0;
}

void EndWhereTheyLie(std::vector<OtherSample>* way, const BodyTrack& track, double zero) {
  if (way->empty() || !track.lies_down || std::fabs(way->back().body.seconds - zero - track.last()) > kBodyHolds) return;
  way->resize(LooksWhileThere(way->size(), [&](size_t i) -> const BodySample& { return (*way)[i].body; }, track));
}

std::vector<double> LiesAfterWalks(const Item& actor, const BodyTrackFor& track_for, int fps, const GaitTable& gaits, WalkRestart* restart) {
  std::vector<double> lies;
  for (size_t i = 0; i < actor.walks.size(); ++i) {
    if (!LiesAfter(actor, i, track_for)) continue;
    const Walk& walk = actor.walks[i];
    lies.resize(actor.walks.size(), -1);
    lies[i] = LiesFrom(walk, *track_for(walk.body));
    if (lies[i] >= TakeSeconds(walk.take)) continue;
    const WalkBlock block = WalkBlocksOf(actor, fps, gaits, restart)[i];
    const OnPath there = TakeAt(walk.take, block.from, block.from_heading, lies[i]);
    WalkExit exit;
    exit.frame = block.start + block.frames;
    exit.placed = exit.stays = true;
    exit.place = there.position;
    exit.heading = there.heading;
    AddExit(exit, restart);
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
  const double second = walk < plan->lies.size() && plan->lies[walk] >= 0 ? plan->lies[walk] : TakeSeconds(take);
  const WalkPoint place = TakeAt(take, blocks[walk].from, blocks[walk].from_heading, second).position;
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
