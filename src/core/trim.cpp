#include "core/trim.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "core/away.h"
#include "core/camera_path.h"
#include "core/camera_track.h"
#include "core/climbs.h"
#include "core/day_time.h"
#include "core/dress_times.h"
#include "core/drive_plan.h"
#include "core/face_track.h"
#include "core/lies_on.h"
#include "core/place_state.h"
#include "core/pose_track.h"
#include "core/own_light.h"
#include "core/recorded_sky.h"
#include "core/recorded_wind.h"
#include "core/vegetation_track.h"
#include "core/wheel_fx.h"
#include "core/ride.h"
#include "core/take_fall.h"
#include "core/take_gun.h"
#include "core/scene_clock.h"
#include "core/thing_ways.h"
#include "core/transform_track.h"
#include "core/world_blasts.h"
#include "core/world_effects.h"
#include "core/world_doors.h"
#include "core/wreck_lead.h"
#include "core/wreck_motion.h"
#include "core/world_things.h"

namespace gta6d {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSameMoment = 1e-6;   // seconds
constexpr double kSameRow = 1e-4;      // seconds: as the bake has it (core/drive_plan.cpp)

double Wrapped(double angle) {
  while (angle > kPi) angle -= 2.0 * kPi;
  while (angle < -kPi) angle += 2.0 * kPi;
  return angle;
}

// The moment a vehicle's take stands as at at `seconds`: in a step it cuts over (`cuts`, core/drive_plan.h TakeCuts) that of the
// row before, up to the new one.
double HeldAt(const std::vector<BodyKey>& take, double seconds, const std::vector<size_t>& cuts) {
  const auto to = std::partition_point(cuts.begin(), cuts.end(), [&](size_t row) { return take[row].seconds - kSameRow < seconds; });
  if (to != cuts.end() && *to > 0 && seconds > take[*to - 1].seconds) return take[*to - 1].seconds;
  if (to != cuts.begin() && seconds < take[*(to - 1)].seconds) return take[*(to - 1)].seconds;
  return seconds;
}

// A take's key at `seconds`, between the keys around it (headings the short way), as TakeAt has it there: the rest of a cut
// take is placed by its first.
BodyKey KeyAt(const std::vector<BodyKey>& take, double seconds) {
  if (take.empty()) return BodyKey{};
  if (seconds <= take.front().seconds) return take.front();
  if (seconds >= take.back().seconds) return take.back();
  size_t k = 0;
  if (take.size() > 2) {
    const auto after = std::upper_bound(take.begin() + 1, take.end() - 1, seconds,
                                        [](double s, const BodyKey& key) { return s < key.seconds; });
    k = static_cast<size_t>(after - take.begin()) - 1;
  }
  const BodyKey& a = take[k];
  const BodyKey& b = take[k + 1];
  const double span = static_cast<double>(b.seconds) - a.seconds;
  const double f = ShareOfWay(a, b, span > 0 ? std::clamp((seconds - a.seconds) / span, 0.0, 1.0) : 1.0);
  BodyKey key;
  key.seconds = static_cast<float>(seconds);
  for (int i = 0; i < 3; ++i) key.place[i] = static_cast<float>(a.place[i] + (static_cast<double>(b.place[i]) - a.place[i]) * f);
  key.heading = static_cast<float>(Wrapped(a.heading + Wrapped(static_cast<double>(b.heading) - a.heading) * f));
  key.pitch = static_cast<float>(Wrapped(a.pitch + Wrapped(static_cast<double>(b.pitch) - a.pitch) * f));
  key.roll = static_cast<float>(Wrapped(a.roll + Wrapped(static_cast<double>(b.roll) - a.roll) * f));
  return key;
}

// The part of a take from `from` to `to` seconds into it, its first key at `from` made the take's second 0. Cut in the middle of
// a step in which it was put elsewhere (ShareOfWay, `cuts`), it goes at the moment it went before, at the new row.
std::vector<BodyKey> CutTake(const std::vector<BodyKey>& take, double from, double to, const std::vector<size_t>& cuts = {}) {
  std::vector<BodyKey> cut;
  if (take.empty()) return cut;
  const double end = TakeSeconds(take);
  from = std::clamp(from, 0.0, end);
  to = std::clamp(to, from, end);
  const auto key_at = [&](double seconds) {
    BodyKey key = KeyAt(take, HeldAt(take, seconds, cuts));
    key.seconds = static_cast<float>(seconds);
    return key;
  };
  cut.push_back(key_at(from));
  for (const BodyKey& key : take) {
    if (key.seconds > from + kSameMoment && key.seconds < to - kSameMoment) cut.push_back(key);
  }
  if (to > from + kSameMoment) cut.push_back(key_at(to));
  for (BodyKey& key : cut) key.seconds = static_cast<float>(key.seconds - from);
  return cut;
}

std::vector<float> CutJumps(const std::vector<float>& jumps, double from, double to) {
  std::vector<float> cut;
  for (float jump : jumps) {
    if (jump >= from - kSameMoment && jump < to) cut.push_back(static_cast<float>(std::max(0.0, jump - from)));
  }
  return cut;
}

float Distance(const WalkPoint& a, const WalkPoint& b) { return std::hypot(a[0] - b[0], a[2] - b[2]); }

// A drawn path (no take) gone part of the way by `at`: the points it has passed are left out, so it goes on from
// there to the next.
std::vector<WalkPoint> PointsAhead(const std::vector<WalkPoint>& points, const WalkPoint& at) {
  // points[first] is passed once `at` is nearer the point after it than points[first] is.
  size_t first = 0;
  while (first + 1 < points.size() && Distance(at, points[first + 1]) < Distance(points[first], points[first + 1])) ++first;
  return std::vector<WalkPoint>(points.begin() + static_cast<std::ptrdiff_t>(first), points.end());
}

}  // namespace

void CutWalk(Walk* walk, double from, double to) {
  if (from > 0) walk->under = UnderAt(*walk, from);
  walk->jumps = CutJumps(walk->jumps, from, to);
  walk->climbs = CutClimbs(walk->climbs, from, to);
  walk->chute = CutChute(walk->chute, from, to);
  if (walk->body.has()) walk->body.from += static_cast<float>(from);
  walk->cut += from;
  walk->take = CutTake(walk->take, from, to);
}

void TrimValueKeys(std::vector<LookKey>* keys, int first, int end, bool optical) {
  if (keys->empty()) return;
  const bool cut_before = keys->front().frame < first;
  const bool cut_after = keys->back().frame >= end;
  // A stretch with handles is cut where it runs, so that what is left of it runs as it did.
  for (const int cut : {first, end - 1}) {
    if (BentAt(*keys, cut)) InsertLookKey(keys, cut, optical);
  }
  float at_first = 0, at_last = 0;
  if (optical) {
    SampleFocusCurve(*keys, first, true, &at_first);
    SampleFocusCurve(*keys, end - 1, true, &at_last);
  } else {
    SampleLookCurve(*keys, first, &at_first);
    SampleLookCurve(*keys, end - 1, &at_last);
  }
  KeyEase ease_first = KeyEase::Smooth;
  for (const LookKey& key : *keys) {
    if (key.frame < first) ease_first = key.ease;
  }
  std::vector<LookKey> kept;
  for (const LookKey& key : *keys) {
    if (key.frame < first || key.frame >= end) continue;
    LookKey moved = key;
    moved.frame -= first;
    kept.push_back(moved);
  }
  if (cut_before && (kept.empty() || kept.front().frame != 0)) kept.insert(kept.begin(), LookKey{0, at_first, ease_first});
  if (cut_after && (kept.empty() || kept.back().frame != end - 1 - first)) kept.push_back(LookKey{end - 1 - first, at_last, KeyEase::Smooth});
  *keys = kept;
}

namespace {

// A light's colour keys: as values, but what lies between two colours is mixed channel by channel.
void TrimColourKeys(Item* item, int first, int end) {
  std::vector<LookKey>& keys = item->light_colour_keys;
  if (keys.empty()) return;
  const bool cut_before = keys.front().frame < first;
  const bool cut_after = keys.back().frame >= end;
  const float at_first = static_cast<float>(LightColourAt(*item, first));
  const float at_last = static_cast<float>(LightColourAt(*item, end - 1));
  std::vector<LookKey> kept;
  for (const LookKey& key : keys) {
    if (key.frame < first || key.frame >= end) continue;
    LookKey moved = key;
    moved.frame -= first;
    kept.push_back(moved);
  }
  if (cut_before && (kept.empty() || kept.front().frame != 0)) kept.insert(kept.begin(), LookKey{0, at_first, KeyEase::Smooth});
  if (cut_after && (kept.empty() || kept.back().frame != end - 1 - first)) kept.push_back(LookKey{end - 1 - first, at_last, KeyEase::Smooth});
  keys = kept;
}

void TrimSpeedKeys(std::vector<SpeedKey>* keys, int first, int end) {
  if (keys->empty()) return;
  const bool cut_before = keys->front().frame < first;
  const bool cut_after = keys->back().frame >= end;
  for (const int cut : {first, end - 1}) {
    if (BentAt(*keys, cut)) InsertSpeedKey(keys, cut);
  }
  const float at_first = SampleSpeedRamp(*keys, first);
  const float at_last = SampleSpeedRamp(*keys, end - 1);
  std::vector<SpeedKey> kept;
  for (const SpeedKey& key : *keys) {
    if (key.frame < first || key.frame >= end) continue;
    SpeedKey moved = key;
    moved.frame -= first;
    kept.push_back(moved);
  }
  if (cut_before && (kept.empty() || kept.front().frame != 0)) kept.insert(kept.begin(), SpeedKey{0, at_first, KeyEase::Smooth});
  if (cut_after && (kept.empty() || kept.back().frame != end - 1 - first)) kept.push_back(SpeedKey{end - 1 - first, at_last, KeyEase::Smooth});
  *keys = kept;
}

// A camera's keys and their views; a Player view's moments.
void TrimCamera(Item* camera, int first, int end, int fps) {
  // Where a value with handles is cut, the camera has a key: what is left of it runs as it did.
  if (camera->rig == CameraRig::Own && !IsPlayerView(*camera)) {
    for (const int cut : {first, end - 1}) {
      if (BentCameraAt(*camera, cut)) InsertCameraKey(camera, cut, fps);
    }
  }
  const CameraPath path = PathOf(*camera, fps);
  const float rate = static_cast<float>(std::max(1, fps));
  const auto view_at = [&](int frame, KeyEase ease, CameraView* view) {
    FlyPose pose;
    float fov = 0;
    if (!path.OnCurve(static_cast<float>(frame) / rate, &pose, &fov)) return false;
    *view = ViewOf(pose, fov);
    view->ease = ease;
    return true;
  };
  if (IsPlayerView(*camera)) {
    std::vector<PlayedView> kept;
    const auto keep_at = [&](int frame) {
      CameraView view;
      if (!view_at(frame, KeyEase::Linear, &view)) return;
      PlayedView seen;
      for (int i = 0; i < 3; ++i) seen.position[i] = view.position[i];
      seen.yaw = view.yaw;
      seen.pitch = view.pitch;
      seen.roll = view.roll;
      seen.fov = view.fov;
      seen.frame = frame - first;
      kept.push_back(seen);
    };
    if (camera->played.front().frame < first) keep_at(first);
    for (const PlayedView& seen : camera->played) {
      if (seen.frame < first || seen.frame > end - 1) continue;
      PlayedView moved = seen;
      moved.frame -= first;
      if (!kept.empty() && moved.frame <= kept.back().frame) continue;
      kept.push_back(moved);
    }
    // It goes on past the cut: what is left goes on to the last frame.
    if (camera->played.back().frame > end - 1 && !kept.empty() && kept.back().frame < end - 1 - first) keep_at(end - 1);
    camera->played = kept;
    return;
  }
  const size_t count = std::min(camera->keys.size(), camera->views.size());
  if (count == 0) {
    std::vector<int> keys;
    for (int key : camera->keys) {
      if (key >= first && key < end) keys.push_back(key - first);
    }
    camera->keys = keys;
    camera->views.clear();
    return;
  }
  // A camera that watches or follows an actor keeps its keys' framings (anchored to where he stood): a key made at a
  // cut would be in its own space, so only its keys inside are kept.
  const bool own = camera->rig == CameraRig::Own;
  const bool cut_before = camera->keys.front() < first;
  const bool cut_after = camera->keys[count - 1] >= end;
  KeyEase ease_before = KeyEase::Smooth;
  for (size_t i = 0; i < count; ++i) {
    if (camera->keys[i] < first) ease_before = camera->views[i].ease;
  }
  CameraView at_first, at_last;
  const bool has_first = own && cut_before && view_at(first, ease_before, &at_first);
  const bool has_last = own && cut_after && view_at(end - 1, KeyEase::Smooth, &at_last);
  std::vector<int> keys;
  std::vector<CameraView> views;
  for (size_t i = 0; i < count; ++i) {
    if (camera->keys[i] < first || camera->keys[i] >= end) continue;
    keys.push_back(camera->keys[i] - first);
    views.push_back(camera->views[i]);
  }
  if (has_first && (keys.empty() || keys.front() != 0)) {
    keys.insert(keys.begin(), 0);
    views.insert(views.begin(), at_first);
  }
  if (has_last && (keys.empty() || keys.back() != end - 1 - first)) {
    keys.push_back(end - 1 - first);
    views.push_back(at_last);
  }
  camera->keys = keys;
  camera->views = views;
}

// A light's switches at its keys: the state it was left in before `first` is a key at 0.
void TrimLight(Item* light, int first, int end) {
  const size_t count = std::min(light->keys.size(), light->switches.size());
  std::vector<int> keys;
  std::vector<uint8_t> switches;
  int before = -1;
  for (size_t i = 0; i < count; ++i) {
    if (light->keys[i] < first) before = light->switches[i];
    if (light->keys[i] < first || light->keys[i] >= end) continue;
    keys.push_back(light->keys[i] - first);
    switches.push_back(light->switches[i]);
  }
  if (before >= 0 && (keys.empty() || keys.front() != 0)) {
    keys.insert(keys.begin(), 0);
    switches.insert(switches.begin(), static_cast<uint8_t>(before));
  }
  light->keys = keys;
  light->switches = switches;
  TrimValueKeys(&light->light_bright_keys, first, end);
  TrimValueKeys(&light->light_reach_keys, first, end);
  TrimColourKeys(light, first, end);
}

constexpr float kLiesThere = 0.1f;   // seconds of a take that is only a place

// One who died before the cut is dead from frame 0 on: when that was in the recording is kept with the movement.
void SayWhenTheyDied(const Item& item, const Walk& walk, const WalkBlock& block, int first, double rate, Walk* cut) {
  if (item.dies_at < 0 || item.dies_at > first || cut->body.died >= 0 || (item.dies_at == 0 && walk.body.meets >= 0)) return;
  cut->body.died = std::max(0.0f, walk.body.from + static_cast<float>((item.dies_at - block.start) / rate));
}

// The take somebody who fell is left with when it was over before the cut: where it ended, and the recorded movement from
// the cut on (core/body_play.h BodySpan::falls). A passer-by would be gone without one.
// One who is hurt and lives lies there by the way their feet came down (core/take_fall.h), unless something took them
// elsewhere since: `stands` is where they are at the cut.
bool LiesOn(const Item& item, const Walk& walk, const WalkBlock& block, const WalkPoint& stands) {
  if (!IsTake(walk) || walk.take.size() < 2) return false;
  if (item.dies_at < 0) {
    constexpr float kStillThere = 0.5f;   // metres
    const WalkPoint ended = TakeAt(walk.take, block.from, block.from_heading, TakeSeconds(walk.take)).position;
    if (item.passing || Distance(stands, ended) > kStillThere || !FallAt(FallsOf(walk), TakeSeconds(walk.take))) return false;
  } else if (!item.passing && !walk.body.has()) {
    return false;
  }
  for (const Ride& ride : RidesOf(item)) {
    if (ride.until < 0 || ride.until > block.start + block.frames) return false;
  }
  return true;
}
void LieThere(const Item& item, const Walk& walk, const WalkBlock& block, int first, double rate, Walk* cut) {
  const double lasts = TakeSeconds(walk.take);
  *cut = walk;
  cut->take = CutTake(walk.take, lasts, lasts);
  cut->take.push_back(cut->take.front());
  cut->take.back().seconds = kLiesThere;
  cut->jumps.clear();
  cut->climbs.clear();
  cut->apart = false;   // it begins where he lies, which is the mark now
  cut->chute.clear();
  cut->under = UnderAt(walk, lasts);
  if (cut->body.has()) {
    if (cut->body.meets < 0) cut->body.meets = walk.body.from + static_cast<float>(lasts);
    cut->body.from += static_cast<float>((first - block.start) / rate);
    SayWhenTheyDied(item, walk, block, first, rate, cut);
  }
  cut->start = 0;
}
// The same for one who lives and by their recorded movement lies there up to the frame `until` (core/lies_on.h): however they
// came down, and whatever they do after that. It is told apart from the mark, which is where a performance may have left them.
void LieThereUntil(const Item& item, const Walk& walk, const WalkBlock& block, int first, double until, double rate, Walk* cut) {
  constexpr double kJustBefore = 0.001;   // seconds
  LieThere(item, walk, block, first, rate, cut);
  cut->take.back().seconds = std::min(kLiesThere, static_cast<float>((until - first) / rate - kJustBefore));
  const OnPath lies = TakeAt(walk.take, block.from, block.from_heading, TakeSeconds(walk.take));
  SetApart(cut, MarkOf(item), MarkHeading(item), lies.position, lies.heading);
}

// The take of somebody who is there between two takes all along (GoesRightOn), in a film cut to begin between them: where the
// first of them ended, up to the frame `until`, at which the next one begins.
Walk StandsBetween(const Walk& walk, int first, int until, double rate) {
  constexpr double kJustBefore = 0.001;   // seconds
  const double lasts = TakeSeconds(walk.take);
  Walk cut = walk;
  cut.start = 0;
  cut.take = CutTake(walk.take, lasts, lasts);
  cut.take.push_back(cut.take.front());
  cut.take.back().seconds = static_cast<float>((until - first) / rate - kJustBefore);
  cut.jumps.clear();
  cut.climbs.clear();
  cut.chute = CutChute(walk.chute, lasts, lasts);
  cut.apart = false;   // it begins at the mark now
  cut.under = UnderAt(walk, lasts);
  if (cut.body.has()) cut.body.from += static_cast<float>(lasts);
  return cut;
}

// An actor's walks; his mark becomes where the film has him at `first`.
void TrimWalks(Item* item, int first, int end, int fps, const GaitTable& gaits, const WalkRestart* restart, const ActorPlan* plan) {
  if (item->walks.empty()) return;
  // What a take has of somebody elsewhere after they lay there for good is none of theirs (core/lies_on.h LiesFrom).
  for (size_t i = 0; plan && i < plan->lies.size() && i < item->walks.size(); ++i) {
    std::vector<BodyKey>& take = item->walks[i].take;
    if (plan->lies[i] >= 0 && plan->lies[i] < TakeSeconds(take)) take = CutTake(take, 0, plan->lies[i]);
  }
  const double rate = static_cast<double>(std::max(1, fps));
  const std::vector<WalkBlock> blocks = WalkBlocksOf(*item, fps, gaits, restart);
  const Stand stand = StandOf(*item, first, fps, gaits, restart);
  std::vector<Walk> kept;
  for (size_t i = 0; i < item->walks.size() && i < blocks.size(); ++i) {
    const Walk& walk = item->walks[i];
    const WalkBlock& block = blocks[i];
    const int block_end = block.start + block.frames;
    const auto lies_on = [&] {
      const bool lies = plan && i < plan->lies.size() && plan->lies[i] >= 0;
      const double until = lies ? LyingAfter(*item, blocks, i, fps, plan).until : 0.0;
      if (until > first) {
        // A performance the film is cut in the middle of has them first, from where it has got to.
        const Carried* has = CarriedAt(*plan, first);
        const int begins = has ? std::max(first, static_cast<int>(std::ceil(has->until))) : first;
        if (begins < std::min<double>(until, end)) {
          LieThereUntil(*item, walk, block, begins, until, rate, &kept.emplace_back());
          kept.back().start = begins - first;
        }
        return true;
      }
      if (i + 1 < item->walks.size() || !LiesOn(*item, walk, block, stand.position)) return false;
      LieThere(*item, walk, block, first, rate, &kept.emplace_back());
      return true;
    };
    if (block_end <= first && !lies_on() && i + 1 < item->walks.size() && i + 1 < blocks.size() && blocks[i + 1].start > first && IsTake(walk) &&
        IsTake(item->walks[i + 1]) && walk.body.meets < 0 && GoesRightOn(block, blocks[i + 1], fps)) {
      kept.push_back(StandsBetween(walk, first, std::min(blocks[i + 1].start, end), rate));
    }
    if (block_end <= first || block.start >= end) continue;
    Walk cut = walk;
    if (IsTake(walk)) {
      const double from = std::max(0.0, (first - block.start) / rate);
      const double to = (end - block.start) / rate;
      CutWalk(&cut, from, to);
      if (cut.body.has()) SayWhenTheyDied(*item, walk, block, first, rate, &cut);
      if (cut.take.size() < 2) {   // the cut is on its last frame
        lies_on();
        continue;
      }
    } else if (block.start < first) {
      cut.points = PointsAhead(walk.points, stand.position);
      // Its gait keys are frames after its start: the one it goes by at the cut is how it sets off.
      const int gone = first - block.start;
      std::vector<GaitKey> keys;
      for (const GaitKey& key : walk.gait_keys) {
        if (key.at <= gone) {
          cut.gait = key.gait;
        } else {
          GaitKey moved = key;
          moved.at -= gone;
          keys.push_back(moved);
        }
      }
      cut.gait_keys = keys;
      if (cut.points.empty()) continue;
    }
    // Cut into, it goes on from the mark; else it begins where it did, though the ride before it may be cut away.
    if (walk.apart && first > 0) {
      cut.apart = block.start >= first;
      if (cut.apart) SetApart(&cut, MarkOf(*item), MarkHeading(*item), block.from, block.from_heading);
    }
    cut.start = std::max(block.start, first) - first;
    kept.push_back(cut);
  }
  item->walks = kept;
  if (first > 0) {
    MoveMarkAlone(item, stand.position, static_cast<float>(stand.heading * 180.0 / kPi));
    item->marked = true;
  }
}

// Whether a wreck lies still where its rows end. They end with the recording, and that may be just after its blast, or while it is
// yet in the air: at the top of its way it is slow for a moment, so two are looked at.
bool CameToRest(const Drive& drive) {
  const std::vector<BodyKey>& take = drive.take;
  double until = TakeSeconds(take);
  if (drive.blown > 0 && until - drive.blown < kWreckRowsAtLeast) return false;
  for (const double lasts : {0.1, 0.15}) {
    const double from = std::max(0.0, until - lasts), seconds = until - from;
    if (seconds <= kSameMoment) break;
    const BodyKey a = KeyAt(take, from), b = KeyAt(take, until);
    const float was[3] = {a.pitch, a.roll, a.heading}, is[3] = {b.pitch, b.roll, b.heading};
    Motion motion;
    TurnBetween(was, is, motion.spin);
    for (int i = 0; i < 3; ++i) {
      motion.velocity[i] = static_cast<float>((b.place[i] - a.place[i]) / seconds);
      motion.spin[i] = static_cast<float>(motion.spin[i] / seconds);
    }
    if (!WreckLies(motion)) return false;
    until = from;
  }
  return true;
}

// The damage a drive cut so that it begins `from` seconds into it and lasts `length` from there begins with, and the later notes of it.
void DamagedFrom(const Drive& drive, double from, double length, Drive* cut) {
  const DamageNote begins = NotedAt({0, drive.condition, drive.found}, drive.later_damage, from);
  cut->condition = begins.condition;
  cut->found = begins.found;
  cut->later_damage = CutNotes(drive.later_damage, from, length);
}

// The take a vehicle is left with when all its drives were over before the cut: where it ended, with the tyres, the doors,
// the damage and the engine it was left with. `last`: no drive came after the take. `went_up`: it is a wreck by the cut. False
// when it is left whole, shut and quiet with its engine on, as a vehicle without a drive stands.
bool StandsOn(const Drive& drive, const DriveBlock& block, bool last, bool went_up, int first, double rate, Drive* cut) {
  if (drive.take.size() < 2) return false;
  const float lasts = static_cast<float>(TakeSeconds(drive.take));
  cut->start = 0;
  cut->name = drive.name;
  cut->take = CutTake(drive.take, lasts, lasts);
  cut->take.push_back(cut->take.front());
  cut->take.back().seconds = kLiesThere;
  cut->tyres = CutTyres(drive.tyres, lasts, 0);
  cut->windows = CutWindows(drive.windows, lasts, 0);
  if (last) cut->doors = CutDoors(drive.doors, static_cast<float>((first - block.start) / rate));
  DamagedFrom(drive, lasts, 0, cut);
  // What was so at its end was so until the next drive, also a drawn one, and a radio only with the engine on (BakeDrives).
  const auto stays = [&](const std::vector<float>& at) { return last && !at.empty() && at.back() >= lasts - 0.01f; };
  if (stays(drive.engine_off)) cut->engine_off = {0, kLiesThere};
  else if (stays(drive.radio_on)) cut->radio_on = {0, kLiesThere};
  if (stays(drive.siren_on)) cut->siren_on = {0, kLiesThere};
  if (const float speed = RotorAt(drive.rotors, lasts); speed >= 0) cut->rotors = {{0, speed}, {kLiesThere, speed}};
  if (last && went_up && WentUp(drive)) cut->blown = drive.blown >= 0 && CameToRest(drive) ? 0 : kNotSeenToLie;
  return WentUp(*cut) || cut->condition != 0 || !cut->doors.empty() || !cut->siren_on.empty() || !cut->radio_on.empty() || !cut->engine_off.empty() ||
         !cut->windows.empty() || (!cut->tyres.empty() && cut->tyres.front().tyres != TyresBurst{});
}

// A vehicle's drives; its mark becomes where the film has it at `first`.
void TrimDrives(Item* item, int first, int end, int fps) {
  if (item->drives.empty()) return;
  const double rate = static_cast<double>(std::max(1, fps));
  const std::vector<DriveBlock> blocks = DriveBlocks(*item, fps);
  const int blast = FirstExplodeFrame(item->cues);
  const bool went_up = blast >= 0 && blast < first;
  // Where it is at `first`: on the drive it is on then, or where the last drive before it left it.
  WalkPoint place = MarkOf(*item);
  float facing = MarkHeading(*item);
  for (size_t i = 0; i < item->drives.size() && i < blocks.size(); ++i) {
    const DriveBlock& block = blocks[i];
    if (block.start >= first) break;
    const Drive& drive = item->drives[i];
    if (block.start + block.frames <= first) {
      place = block.to;
      facing = block.to_heading;
    } else if (!drive.take.empty()) {
      const double held = HeldAt(drive.take, (first - block.start) / rate, TakeCuts(drive.take));
      const OnPath on = TakeAt(drive.take, block.from, block.from_heading, held);
      place = on.position;
      facing = on.heading;
    } else {
      // A drawn drive gone part of the way: about where its share of the time puts it along its points.
      const double share = std::clamp(static_cast<double>(first - block.start) / std::max(1, block.frames), 0.0, 1.0);
      const OnPath on = AlongPath(block.from, drive.points, block.metres * share);
      place = on.position;
      facing = on.heading;
    }
  }
  std::vector<Drive> kept;
  for (size_t i = 0; i < item->drives.size() && i < blocks.size(); ++i) {
    const Drive& drive = item->drives[i];
    const DriveBlock& block = blocks[i];
    const int block_end = block.start + block.frames;
    if (block_end <= first || block.start >= end) continue;
    Drive cut = drive;
    if (!drive.take.empty()) {
      const double from = std::max(0.0, (first - block.start) / rate);
      cut.take = CutTake(drive.take, from, (end - block.start) / rate, TakeCuts(drive.take));
      if (cut.take.size() < 2) continue;
      cut.tyres = CutTyres(drive.tyres, static_cast<float>(from), cut.take.back().seconds);
      cut.windows = CutWindows(drive.windows, static_cast<float>(from), cut.take.back().seconds);
      DamagedFrom(drive, from, cut.take.back().seconds, &cut);
      cut.wheels.clear();
      for (auto w : drive.wheels) {
        w.time -= static_cast<float>(from);
        if (w.time >= 0 && w.time <= cut.take.back().seconds) cut.wheels.push_back(w);
      }
      cut.doors = CutDoors(drive.doors, static_cast<float>(from));
      const float ends = cut.take.back().seconds, before = static_cast<float>(from);
      cut.rotors.clear();
      if (const float speed = RotorAt(drive.rotors, before); speed >= 0) cut.rotors.push_back({0, speed});
      for (const RotorKey& key : drive.rotors) {
        if (key.time > before && key.time < before + ends) cut.rotors.push_back({key.time - before, key.speed});
      }
      if (const float speed = RotorAt(drive.rotors, before + ends); speed >= 0) cut.rotors.push_back({ends, speed});
      cut.burnouts.clear();
      for (size_t j = 1; j < drive.burnouts.size(); j += 2) {
        const float start = std::max(0.f, static_cast<float>(drive.burnouts[j - 1] - from));
        const float stop = std::min(cut.take.back().seconds, static_cast<float>(drive.burnouts[j] - from));
        if (stop > start) { cut.burnouts.push_back(start); cut.burnouts.push_back(stop); }
      }
      const auto trim_spans = [&](const std::vector<float>& src, std::vector<float>* dst) {
        dst->clear();
        for (size_t j = 1; j < src.size(); j += 2) {
          const float start = std::max(0.f, static_cast<float>(src[j - 1] - from));
          const float stop = std::min(cut.take.back().seconds, static_cast<float>(src[j] - from));
          if (stop > start) { dst->push_back(start); dst->push_back(stop); }
        }
      };
      trim_spans(drive.engine_off, &cut.engine_off);
      trim_spans(drive.siren_on, &cut.siren_on);
      trim_spans(drive.radio_on, &cut.radio_on);
      trim_spans(drive.horn_on, &cut.horn_on);
      if (drive.blown > 0) {
        const float at = drive.blown - before;
        // It goes up at its explosion, which may be a frame off what the recording says. That counts where the person has it
        // elsewhere, or took it away.
        const bool over = IsItsOwnBlast(blast, block.start + static_cast<double>(drive.blown) * rate) ? went_up : at <= -0.5 / rate;
        if (at > ends) cut.blown = -1;
        else if (!over) cut.blown = std::max(kGoesUpAtOnce, at);
        else cut.blown = went_up ? 0.0f : -1.0f;
      }
    } else if (block.start < first) {
      cut.points = PointsAhead(drive.points, place);
      cut.rolling_start = true;   // it is under way at the cut
      if (cut.points.empty()) continue;
    }
    cut.start = std::max(block.start, first) - first;
    kept.push_back(cut);
  }
  if (!item->passing && (kept.empty() || kept.front().start > 0)) {
    size_t before = 0;   // the drives over before the cut
    while (before < item->drives.size() && before < blocks.size() && blocks[before].start + blocks[before].frames <= first) ++before;
    size_t take = before;
    while (take > 0 && item->drives[take - 1].take.empty()) --take;
    Drive stands;
    if (take > 0 && StandsOn(item->drives[take - 1], blocks[take - 1], take == before, went_up, first, rate, &stands)) {
      if (!kept.empty()) stands.take.back().seconds = std::min(kLiesThere, static_cast<float>(kept.front().start / rate));
      kept.insert(kept.begin(), std::move(stands));
    }
  }
  item->drives = kept;
  if (first > 0) {
    for (int i = 0; i < 3; ++i) item->position[i] = place[i];
    item->heading = static_cast<float>(facing * 180.0 / kPi);
  }
}

// The rides of an actor: those over before `first` go, the rest move to the trimmed clock.
void TrimRides(Item* item, int first, int end, int fps) {
  if (item->rides == 0) return;
  if (item->seat_body.has()) {
    // What was played before the cut is behind it.
    if (first > item->seat_body_at) item->seat_body.from += static_cast<float>(static_cast<double>(first - item->seat_body_at) / std::max(1, fps));
    item->seat_body_at = std::max(0, item->seat_body_at - first);
  }
  std::vector<Ride> all;
  all.push_back(Ride{item->rides, item->seat, item->rides_from, item->rides_until});
  all.insert(all.end(), item->later_rides.begin(), item->later_rides.end());
  std::vector<Ride> kept;
  for (Ride ride : all) {
    if (ride.until >= 0 && ride.until <= first) continue;
    if (ride.from >= end) continue;
    ride.from = std::max(0, ride.from - first);
    if (ride.until >= 0) ride.until -= first;
    kept.push_back(ride);
  }
  item->later_rides.clear();
  if (kept.empty()) {
    item->rides = 0;
    item->seat = 0;
    item->rides_from = 0;
    item->rides_until = -1;
    item->seat_body = {};
    item->seat_body_at = 0;
    return;
  }
  item->rides = kept.front().vehicle;
  item->seat = kept.front().seat;
  item->rides_from = kept.front().from;
  item->rides_until = kept.front().until;
  item->later_rides.assign(kept.begin() + 1, kept.end());
}

}  // namespace

void TrimClips(std::vector<Clip>* clips, int first, int end, int fps) {
  std::vector<Clip> kept;
  for (Clip clip : *clips) {
    const int from = std::max(clip.start, first);
    const int to = std::min(clip.start + clip.length, end);
    if (to <= from) continue;
    // What is cut off where its cue begins: a reversed clip's is at its end.
    const int gone = clip.reverse ? clip.start + clip.length - to : from - clip.start;
    if (gone > 0 && !clip.hold) {
      clip.in += static_cast<int>(std::lround(gone * ClipSpeed(clip.speed) * 60.0 / std::max(1, fps)));
    }
    clip.start = from - first;
    clip.length = to - from;
    kept.push_back(clip);
  }
  *clips = kept;
}

namespace {

void TrimFrames(std::vector<int>* frames, int first, int end) {
  std::vector<int> kept;
  for (int frame : *frames) {
    if (frame >= first && frame < end) kept.push_back(frame - first);
  }
  *frames = kept;
}

}  // namespace

bool CanTrimShot(const Shot& shot, int first, int last) {
  return first >= 0 && last > first && last < shot.length && !(first == 0 && last == shot.length - 1);
}

// Somebody who goes on lying where their last take ended, for a death that comes later, does so for that death alone, and a
// passer-by is in the scene only for it (core/recorded_scene.h InScene): it is kept, past the end as well.
static bool WaitsForDeath(const Item& item, int end, int fps, const GaitTable& gaits, const WalkRestart* restart) {
  if (item.walks.empty() || !IsTake(item.walks.back())) return false;
  const std::vector<WalkBlock> blocks = WalkBlocksOf(item, fps, gaits, restart);
  return blocks.size() == item.walks.size() && blocks.back().start + blocks.back().frames < end;
}

static void TrimItemForRange(Item& item, int first, int end, int fps, const GaitTable& gaits, const WalkRestart* restart, const ActorPlan* plan) {
  std::vector<Walk> walks;
  bool waits = false;
  switch (item.kind) {
    case ItemKind::Camera:
      TrimCamera(&item, first, end, fps);
      break;
    case ItemKind::Light:
      TrimLight(&item, first, end);
      break;
    case ItemKind::Actor:
      if (!item.gun.empty()) walks = item.walks;
      waits = item.dies_at >= end && WaitsForDeath(item, end, fps, gaits, restart);
      TrimWalks(&item, first, end, fps, gaits, restart, plan);
      TrimRides(&item, first, end, fps);
      TrimAway(&item, first, end);
      TrimDress(&item, first, end);
      if (!item.gun.empty()) TrimGun(&item, walks, first, end, fps);
      TrimFaces(&item.faces, first, end, fps);
      TrimPose(&item.pose, first, end);
      if (item.dies_at >= 0) item.dies_at = item.dies_at >= end && !waits ? -1 : std::max(0, item.dies_at - first);
      TrimFrames(&item.keys, first, end);
      break;
    case ItemKind::Vehicle: {
      TrimDrives(&item, first, end, fps);
      TrimAway(&item, first, end);
      std::vector<VehicleCue> cues;
      for (VehicleCue cue : item.cues) {
        if (cue.frame >= end) continue;
        cue.frame = std::max(0, cue.frame - first);
        if (!cues.empty() && cues.back() == cue) continue;
        cues.push_back(cue);
      }
      item.cues = cues;
      if (item.spin_out >= 0) item.spin_out = item.spin_out >= end ? -1 : std::max(0, item.spin_out - first);
      if (item.burnout_start >= 0) {
        // What is left of a burnout set by hand.
        const double rate = std::max(1, fps);
        const int from = std::max(item.burnout_start, first);
        const double until = std::min(item.burnout_start + item.burnout_seconds * rate, static_cast<double>(end));
        item.burnout_start = until > from ? from - first : -1;
        if (until > from) item.burnout_seconds = static_cast<float>((until - from) / rate);
      }
      TrimFrames(&item.keys, first, end);
      TrimTransformKeys(&item.transform_keys, first, end);
      break;
    }
    case ItemKind::World:
    case ItemKind::Prop:
      TrimFrames(&item.keys, first, end);
      TrimTransformKeys(&item.transform_keys, first, end);
      break;
  }
  TrimClips(&item.clips, first, end, fps);
}

bool TrimShot(Shot* shot, int first, int last, int fps, const GaitTable& gaits, const PlanFor& plan_for) {
  if (!shot || !CanTrimShot(*shot, first, last)) return false;
  const int end = last + 1;
  const int action_first = static_cast<int>(shot->SceneAt(first));
  const int action_end = static_cast<int>(shot->SceneAt(last)) + 1;
  std::map<int, std::shared_ptr<const ActorPlan>> plans;
  for (const Item& item : shot->items) {
    if (plan_for && item.kind == ItemKind::Actor) plans[item.id] = plan_for(item);
  }
  for (Item& item : shot->items) {   // as it is before the cut takes a drive or a ride that has it there
    if (item.kind == ItemKind::Vehicle) item.away = AwayOf(shot->items, item);
  }
  for (Item& item : shot->items) {
    const auto planned = plans.find(item.id);
    const ActorPlan* plan = planned == plans.end() ? nullptr : planned->second.get();
    if (item.kind == ItemKind::Camera || !plan) {
      TrimItemForRange(item, item.kind == ItemKind::Camera ? first : action_first, item.kind == ItemKind::Camera ? end : action_end, fps,
                       gaits, nullptr, nullptr);
      continue;
    }
    // Taken somewhere by a performance or a vehicle before the cut: from there on, not from the mark they once had.
    const bool rides = RidesAt(*shot, item, action_first);
    const auto left = [&](const WalkExit& exit) { return exit.frame >= 0 && exit.frame <= action_first && exit.placed; };
    const bool taken = action_first > 0 && !rides &&
                       (CarriedAt(*plan, action_first) || left(plan->restart) ||
                        std::any_of(plan->restart.later.begin(), plan->restart.later.end(), left));
    const Stand body = taken ? BodyAt(item, *plan, action_first, fps, gaits) : Stand{};
    TrimItemForRange(item, action_first, action_end, fps, gaits, &plan->restart, plan);
    if (taken) {
      MoveMarkAlone(&item, body.position, static_cast<float>(body.heading * 180.0 / kPi));
    }
  }
  TrimBlasts(&shot->blasts, action_first, action_end);
  TrimEffects(&shot->effects, action_first, action_end);
  TrimThings(shot, action_first, action_end);
  TrimThingWays(&shot->thing_ways, action_first, action_end, fps);
  ShiftTheScenesClock(&shot->scene_clock, static_cast<double>(action_first) / fps, static_cast<double>(action_end) / fps);
  TrimDoors(shot, action_first, action_end);
  TrimSkies(shot, action_first, action_end);
  TrimWinds(shot, action_first, action_end);
  TrimVegetation(shot, action_first, action_end);
  TrimWheelFxAndStains(shot, action_first, action_end);
  TrimPlaces(shot, action_first, action_end, fps);
  auto markers = std::move(shot->markers);
  shot->markers.clear();
  for (const auto& [frame, name] : markers)
    if (frame >= first && frame < end) shot->markers[frame - first] = name;
  auto holds = std::move(shot->freezes);
  shot->freezes.clear();
  for (const auto& [start, stop] : holds) shot->HoldSpan(start - first, std::min(stop, end) - first);
  shot->capture_in = shot->capture_out = -1;
  // A passer-by is in the scene only while one of its walks or drives plays (or the vehicle it rides is): one with
  // nothing left in the stretch goes, and so does one riding only a vehicle that went.
  std::set<int> gone;
  for (bool changed = true; changed;) {
    changed = false;
    std::set<int> present;
    for (const Item& item : shot->items) {
      if (gone.count(item.id) == 0) present.insert(item.id);
    }
    for (const Item& item : shot->items) {
      if (!item.passing || gone.count(item.id) != 0) continue;
      const bool moves = !item.walks.empty() || !item.drives.empty() || !item.clips.empty();
      const bool rides = item.rides != 0 && present.count(item.rides) != 0;
      if (!moves && !rides) {
        gone.insert(item.id);
        changed = true;
      }
    }
  }
  shot->items.erase(std::remove_if(shot->items.begin(), shot->items.end(),
                                   [&](const Item& item) { return gone.count(item.id) != 0; }),
                    shot->items.end());
  if (!gone.empty()) NobodyNamedWhoIsGone(shot);
  for (const int item : gone) TakeEveryoneOff(shot, item);
  for (int i = 0; i < kLookChannelCount; ++i) {
    const auto channel = static_cast<LookChannel>(i);
    if (channel == LookChannel::Hour) continue;
    TrimValueKeys(&LookKeysOf(*shot, channel), first, end, channel == LookChannel::DofFocus && shot->optical_pull);
  }
  // The hours cut as they run on past midnight, so that a night cut in two is still a night (core/day_time.h).
  std::vector<LookKey> hours = HoursUnwound(shot->hour_keys);
  TrimValueKeys(&hours, first, end);
  WindHours(&hours);
  shot->hour_keys = std::move(hours);
  TrimSpeedKeys(&shot->speed_keys, first, end);
  TrimOverlays(shot, first, end);
  shot->length = end - first;
  return true;
}

}  // namespace gta6d
