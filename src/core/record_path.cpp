#include "core/record_path.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/away.h"
#include "core/dress_times.h"
#include "core/place_state.h"
#include "core/recorded_sky.h"
#include "core/ride.h"
#include "core/take_gun.h"
#include "core/trim.h"
#include "core/world_blasts.h"
#include "core/world_doors.h"
#include "core/world_things.h"

namespace gta6d {
namespace {

constexpr double kLeastWay = 0.3;       // metres of a drawn walk worth setting off for
constexpr double kLeastTake = 0.1;      // seconds of a take
constexpr double kLeastRest = 0.5;      // seconds of what is left of a take behind a path
constexpr double kGoesOnWithin = 1.0;   // metres from where a path ends to where the take it was put into goes on
constexpr double kJustBefore = 0.001;   // seconds: rounded up to whole frames a cut take is no longer than its room
constexpr double kReached = 0.01;       // metres
constexpr double kSpare = 0.005;        // seconds: a stand is come to in steps of 1/240 s, so a walk a hair shorter may take one more

double Ground(const WalkPoint& a, const WalkPoint& b) { return std::hypot(static_cast<double>(a[0]) - b[0], static_cast<double>(a[2]) - b[2]); }
double Apart(const WalkPoint& a, const WalkPoint& b) { return std::hypot(Ground(a, b), static_cast<double>(a[1]) - b[1]); }
int FramesIn(double seconds, int fps) { return std::max(1, static_cast<int>(std::ceil(seconds * fps - 1e-9))); }   // as WalkBlocks has it

WalkRestart Restart(const Item& actor, const WalkRestart* restart) { return restart ? *restart : RestartOf(actor); }

// How far along its rounded path a drawn walk from `from` passes each of its points.
std::vector<double> PassedAt(const Walk& walk, const WalkPoint& from) {
  std::vector<double> passed;
  for (size_t i = 0; i < walk.points.size(); ++i) {
    const bool last = i + 1 == walk.points.size();
    const std::vector<WalkPoint> up_to(walk.points.begin(), walk.points.begin() + static_cast<std::ptrdiff_t>(last ? i + 1 : i + 2));
    const double metres = PathLength(from, RoundedPath(from, up_to, walk.curve));
    passed.push_back(last ? metres : metres - Ground(walk.points[i], walk.points[i + 1]));
  }
  return passed;
}

// Cuts a drawn walk that sets off from `from` short, so that it is over within `frames`. False when that is no walk.
bool ShortenTo(Walk* walk, const WalkPoint& from, int frames, int fps, const GaitTable& gaits) {
  // First, for how long it takes to a stand goes by the gait it has last.
  std::vector<GaitKey>& keys = walk->gait_keys;
  keys.erase(std::remove_if(keys.begin(), keys.end(), [&](const GaitKey& key) { return key.at >= frames; }), keys.end());
  const std::vector<WalkPoint> path = RoundedPath(from, walk->points, walk->curve);
  const std::vector<double> passed = PassedAt(*walk, from);
  const auto up_to = [&](double metres) {
    Walk cut = *walk;
    cut.points.clear();
    for (size_t i = 0; i < passed.size() && passed[i] < metres - kReached; ++i) cut.points.push_back(walk->points[i]);
    cut.points.push_back(AlongPath(from, path, metres).position);
    return cut;
  };
  const auto fits = [&](const Walk& cut) {
    return FramesIn(WalkSecondsOf(cut, PathLength(from, RoundedPath(from, cut.points, cut.curve)), gaits, fps) + kSpare, fps) <= frames;
  };
  double most = PathLength(from, path), least = 0;
  if (!fits(*walk)) {
    for (int i = 0; i < 24; ++i) {
      const double middle = (least + most) / 2;
      (fits(up_to(middle)) ? least : most) = middle;
    }
    if (least < kLeastWay) return false;
    *walk = up_to(least);
  }
  return true;
}

// What a drawn walk still has ahead of it at `frame`, set off anew then, in the gait it has there.
bool RestOfWalk(const Walk& walk, const WalkBlock& block, int frame, int fps, const GaitTable& gaits, Walk* rest) {
  const int gone = frame - block.start;
  const double metres = DistanceAtOf(walk, static_cast<double>(gone) / fps, block.metres, gaits, fps);
  const std::vector<double> passed = PassedAt(walk, block.from);
  *rest = walk;
  rest->start = frame;
  rest->points.clear();
  for (size_t i = 0; i < passed.size(); ++i) {
    if (passed[i] > metres + kReached) rest->points.push_back(walk.points[i]);
  }
  rest->gait_keys.clear();
  for (GaitKey key : walk.gait_keys) {
    key.at -= gone;
    if (key.at <= 0) rest->gait = key.gait;
    else rest->gait_keys.push_back(key);
  }
  return !rest->points.empty();
}

// How it was with a walk before something ahead of it was changed; not `known` for one that was changed itself.
struct WasAt {
  bool known = false;
  WalkPoint place{};
  float heading = 0;
  int end = 0;
};
WasAt AsItWas(const WalkBlock& block) { return {true, block.from, block.from_heading, block.start + block.frames}; }

// Something before them has the actor stand elsewhere now: the takes stay where they were, `had` by their places in `walks`, and a
// drawn walk that is longer for it is over by when the next one begins, or it would push all that follows along in time.
void StayThere(const Item& actor, std::vector<Walk>* walks, std::vector<WasAt> had, int fps, const GaitTable& gaits, const WalkRestart& restart) {
  constexpr double kMoved = 1e-3;   // metres, radians
  const WalkPoint mark = MarkOf(actor);
  const float heading = MarkHeading(actor);
  std::vector<WalkBlock> blocks = WalkBlocks(*walks, mark, heading, fps, gaits, &restart);
  for (size_t i = 0; i < walks->size();) {
    Walk& walk = (*walks)[i];
    const WalkBlock& block = blocks[i];
    if (!had[i].known) {
      ++i;
      continue;
    }
    if (IsTake(walk)) {
      const bool there = Apart(block.from, had[i].place) <= kMoved && std::fabs(std::remainder(block.from_heading - had[i].heading, 6.283185307)) <= kMoved;
      if (!walk.apart && !there) SetApart(&walk, mark, heading, had[i].place, had[i].heading);
      ++i;
      if (walk.apart && !there) blocks = WalkBlocks(*walks, mark, heading, fps, gaits, &restart);   // those after it set off from where it ends
      continue;
    }
    const int end = block.start + block.frames, next = i + 1 < walks->size() ? (*walks)[i + 1].start : end;
    if (end <= next || end <= had[i].end) {
      ++i;
      continue;
    }
    if (next > block.start && ShortenTo(&walk, block.from, next - block.start, fps, gaits)) {
      ++i;
    } else {
      walks->erase(walks->begin() + static_cast<std::ptrdiff_t>(i));
      had.erase(had.begin() + static_cast<std::ptrdiff_t>(i));
    }
    blocks = WalkBlocks(*walks, mark, heading, fps, gaits, &restart);
  }
}

// An actor's performances without what they have from `from` up to `until`.
void ClipsAround(std::vector<Clip>* clips, int from, int until, int fps) {
  int end = until;
  for (const Clip& clip : *clips) end = std::max(end, clip.start + clip.length);
  std::vector<Clip> out;
  for (const Clip& clip : *clips) {
    std::vector<Clip> before = {clip}, after = {clip};
    if (clip.start + clip.length <= from || clip.start >= until) {
      out.push_back(clip);
      continue;
    }
    TrimClips(&before, 0, from, fps);
    for (Clip& one : before) {
      one.to_end = one.ease_out = false;
      out.push_back(one);
    }
    TrimClips(&after, until, end, fps);
    for (Clip& one : after) {
      one.start += until;
      if (clip.start < until) one.ease_in = false;
      out.push_back(one);
    }
  }
  *clips = std::move(out);
}

}  // namespace

std::string WhyNoPath(const Shot& shot, const Item& actor, int frame) {
  if (actor.dies_at >= 0 && actor.dies_at <= frame) return actor.name + " is dead by then: move the playhead to before that.";
  for (const Ride& ride : RidesOf(actor)) {
    const bool there = std::any_of(shot.items.begin(), shot.items.end(), [&](const Item& item) { return item.id == ride.vehicle; });
    if (there && frame > 0 && frame >= ride.from && (ride.until < 0 || frame < ride.until)) {
      return actor.name + " sits in a vehicle there: move the playhead to where " + actor.name + " is on foot, or to the start to record a drive.";
    }
  }
  return {};
}

bool PathBegins(const Item& actor, int frame, int fps, const GaitTable& gaits, const WalkRestart* restart, OnPath* at) {
  fps = std::max(1, fps);
  const WalkRestart own = Restart(actor, restart);
  const std::vector<WalkBlock> blocks = WalkBlocksOf(actor, fps, gaits, &own);
  for (size_t i = 0; i < blocks.size(); ++i) {
    if (IsTake(actor.walks[i]) || blocks[i].start >= frame || blocks[i].start + blocks[i].frames <= frame) continue;
    Walk head = actor.walks[i];
    at->position = blocks[i].from;
    at->heading = blocks[i].from_heading;
    if (ShortenTo(&head, blocks[i].from, frame - blocks[i].start, fps, gaits)) {
      const WalkBlock alone = WalkBlocks({head}, blocks[i].from, blocks[i].from_heading, fps, gaits).front();
      at->position = alone.to;
      at->heading = alone.to_heading;
    }
    return true;
  }
  return false;
}

void SetAtItsPlace(Walk* take, const Item& actor) {
  if (IsTake(*take)) SetApart(take, MarkOf(actor), MarkHeading(actor), take->take.front().place, take->take.front().heading);
}

void ClearForPath(Item* actor, const Walk& path, int fps, const GaitTable& gaits, const WalkRestart* restart) {
  if (!IsTake(path)) return;
  fps = std::max(1, fps);
  const int from = path.start, until = from + FramesIn(TakeSeconds(path.take), fps);
  const double rate = fps;
  const WalkRestart own = Restart(*actor, restart);
  const std::vector<WalkBlock> blocks = WalkBlocksOf(*actor, fps, gaits, &own);
  const WalkPoint ends = path.take.back().place;
  std::vector<Walk> before, after;
  std::vector<WasAt> had_before, had_after;
  for (size_t i = 0; i < blocks.size(); ++i) {
    const Walk& walk = actor->walks[i];
    const WalkBlock& block = blocks[i];
    const int end = block.start + block.frames;
    if (end <= from) {
      before.push_back(walk);
      had_before.push_back({});
      continue;
    }
    if (block.start >= until) {
      after.push_back(walk);
      had_after.push_back(AsItWas(block));
      continue;
    }
    if (!IsTake(walk)) {
      if (Walk head = walk; block.start < from && ShortenTo(&head, block.from, from - block.start, fps, gaits)) {
        before.push_back(std::move(head));
        had_before.push_back({});
      }
      if (Walk rest; end > until && RestOfWalk(walk, block, until, fps, gaits, &rest)) {
        const int room = i + 1 < blocks.size() ? blocks[i + 1].start - until : 0;
        if (i + 1 < blocks.size() && (room <= 0 || !ShortenTo(&rest, ends, room, fps, gaits))) continue;
        after.push_back(std::move(rest));
        had_after.push_back({});
      }
      continue;
    }
    if ((from - block.start) / rate < kLeastTake) continue;
    Walk head = walk;
    CutWalk(&head, 0, (from - block.start) / rate - kJustBefore);
    before.push_back(std::move(head));
    had_before.push_back({});
    const double goes_on = (until - block.start) / rate;
    if (block.seconds - goes_on < kLeastRest) continue;
    const OnPath there = TakeAt(walk.take, block.from, block.from_heading, goes_on);
    if (Apart(there.position, ends) > kGoesOnWithin) continue;
    Walk rest = walk;
    CutWalk(&rest, goes_on, block.seconds);
    rest.start = until;
    SetApart(&rest, MarkOf(*actor), MarkHeading(*actor), there.position, there.heading);
    after.push_back(std::move(rest));
    had_after.push_back({});
  }
  // With the path in its place, as it will be: the takes after it are to stay where they were.
  std::vector<Walk> walks = before;
  std::vector<WasAt> had = had_before;
  walks.push_back(path);
  had.push_back({});
  walks.insert(walks.end(), after.begin(), after.end());
  had.insert(had.end(), had_after.begin(), had_after.end());
  StayThere(*actor, &walks, std::move(had), fps, gaits, own);
  walks.erase(walks.begin() + static_cast<std::ptrdiff_t>(before.size()));
  actor->walks = std::move(walks);
  ClipsAround(&actor->clips, from, until, fps);
}

void ClearForPath(Document* doc, int actor, const Walk& path, const GaitTable& gaits, const WalkRestart* restart, const char* label,
                  const char* gesture) {
  const std::vector<Item>& items = doc->shot().items;
  const auto who = std::find_if(items.begin(), items.end(), [&](const Item& item) { return item.id == actor && item.kind == ItemKind::Actor; });
  if (who == items.end() || !IsTake(path) || (who->walks.empty() && who->clips.empty())) return;
  const int fps = std::max(1, doc->film().fps);
  Item cleared = *who;
  ClearForPath(&cleared, path, fps, gaits, restart);
  const std::vector<Walk> was = who->walks;
  CarryBlasts(doc, actor, was, cleared.walks, label, gesture);
  CarryThings(doc, actor, was, cleared.walks, label, gesture);
  CarryDoors(doc, actor, was, cleared.walks, label, gesture);
  CarrySkies(doc, actor, was, cleared.walks, label, gesture);
  CarryPlaces(doc, actor, was, cleared.walks, label, gesture);
  if (Item* edit = doc->EditItem(actor, label, gesture)) {
    CarryGun(&edit->gun, was, cleared.walks, fps, edit);
    CarryAway(edit, cleared.walks, fps);
    CarryDress(edit, cleared.walks, fps);
    edit->walks = std::move(cleared.walks);
    edit->clips = std::move(cleared.clips);
  }
}

std::vector<Walk> TrimmedTake(const Item& actor, int index, int first, int end, int fps, const GaitTable& gaits, const WalkRestart* restart) {
  fps = std::max(1, fps);
  const WalkRestart own = Restart(actor, restart);
  const std::vector<WalkBlock> blocks = WalkBlocksOf(actor, fps, gaits, &own);
  if (index < 0 || static_cast<size_t>(index) >= blocks.size() || !IsTake(actor.walks[static_cast<size_t>(index)])) return {};
  const WalkBlock& block = blocks[static_cast<size_t>(index)];
  const int least = std::max(2, static_cast<int>(std::ceil(kLeastTake * fps))), is = block.start + block.frames;
  first = std::clamp(first, block.start, std::max(block.start, is - least));
  end = std::clamp(end, std::min(is, first + least), is);
  if (first == block.start && end == is) return {};
  std::vector<Walk> walks = actor.walks;
  std::vector<WasAt> had(walks.size());
  for (size_t i = static_cast<size_t>(index) + 1; i < walks.size(); ++i) had[i] = AsItWas(blocks[i]);
  Walk& take = walks[static_cast<size_t>(index)];
  const double from = static_cast<double>(first - block.start) / fps;
  const OnPath there = TakeAt(take.take, block.from, block.from_heading, from);
  CutWalk(&take, from, end == is ? block.seconds : static_cast<double>(end - block.start) / fps - kJustBefore);
  take.start = first;
  if (first > block.start) SetApart(&take, MarkOf(actor), MarkHeading(actor), there.position, there.heading);
  StayThere(actor, &walks, std::move(had), fps, gaits, own);
  return walks;
}

}  // namespace gta6d
