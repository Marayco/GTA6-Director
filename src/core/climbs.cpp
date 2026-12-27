#include "core/climbs.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace gta6d {

namespace {

const ClimbClip kClips[] = {
#include "core/climb_clips.inc"
};

constexpr double kSameMoment = 1e-4;
constexpr double kSpeedOver = 0.5;   // seconds before a climb its approach speed is read over

// The first of `names` the dictionary (after the prefix) has; -1 for none.
int FirstOf(std::string_view dict, std::initializer_list<std::string_view> names) {
  for (const std::string_view name : names) {
    const int found = FindClimbClip(std::string(kClimbDictPrefix) + std::string(dict), name);
    if (found >= 0) return found;
  }
  return -1;
}

}  // namespace

const std::vector<ClimbClip>& ClimbClips() {
  static const std::vector<ClimbClip> clips(std::begin(kClips), std::end(kClips));
  return clips;
}

std::string ClimbDictName(const ClimbClip& clip) { return std::string(kClimbDictPrefix) + clip.dict; }

int FindClimbClip(std::string_view dict, std::string_view clip) {
  const std::string_view prefix(kClimbDictPrefix);
  if (dict.substr(0, prefix.size()) != prefix) return -1;
  dict.remove_prefix(prefix.size());
  const std::vector<ClimbClip>& clips = ClimbClips();
  for (size_t i = 0; i < clips.size(); ++i) {
    if (dict == clips[i].dict && clip == clips[i].clip) return static_cast<int>(i);
  }
  return -1;
}

int PickClimbClip(float rise, float speed, bool over) {
  if (!(rise >= kClimbLowest)) return -1;
  const char* gait = speed < 0.5f ? "idle" : speed < 3.0f ? "walk" : "run";
  const bool idle = speed < 0.5f;
  if (over) {
    // Over a wall: the game's own vault, by its height (only the standing one is the same at any height).
    if (idle) return FirstOf("climb_over@wall@normal@stand@safety_a@enter@idle@245", {"enter_fwd_0"});
    const std::string dict = std::string("climb_over@wall@normal@stand@safety_a@enter@") + gait +
                             (rise < 1.6f ? "@125_200@125" : rise < 2.2f ? "@125_200@200" : "@245");
    return FirstOf(dict, {"enter_fwd_rf_0", "enter_fwd_lf_0"});
  }
  if (rise < kClimbHighFrom) {
    return FirstOf(std::string("climb_up@wall@normal@stand@low_a@enter@") + gait + "@100", {"enter_fwd_rf_0", "enter_fwd_0"});
  }
  // The nearest of the high clips' heights (the standing climb has no 3.25 m one).
  const float heights[] = {1.5f, 2.0f, 2.6f, 3.25f};
  const char* names[] = {"150", "200", "260", "325"};
  const int count = idle ? 3 : 4;
  int best = 0;
  for (int i = 1; i < count; ++i) {
    if (std::fabs(heights[i] - rise) < std::fabs(heights[best] - rise)) best = i;
  }
  return FirstOf(std::string("climb_up@wall@normal@stand@high_a@enter@") + gait + "@" + names[best],
                 {"enter_fwd_rf_0", "enter_fwd_lf_0", "enter_fwd_0"});
}

std::vector<WalkClimb> ClimbsOfBody(const std::vector<BodySample>& samples) {
  std::vector<const BodySample*> clean;
  for (const BodySample& s : samples) {
    if (clean.empty() || s.seconds > clean.back()->seconds) clean.push_back(&s);
  }
  std::vector<WalkClimb> climbs;
  if (clean.size() < 2) return climbs;
  const double first = clean.front()->seconds;
  const std::vector<ClimbClip>& table = ClimbClips();
  for (size_t i = 1; i < clean.size(); ++i) {
    if (!clean[i]->climbing || clean[i - 1]->climbing) continue;
    size_t end = i;
    while (end + 1 < clean.size() && clean[end]->climbing) ++end;
    float highest = clean[i]->place[1];
    for (size_t k = i; k <= end; ++k) highest = std::max(highest, clean[k]->place[1]);
    // How fast the person came to it, along the ground over the half second before.
    size_t back = i - 1;
    while (back > 0 && clean[i]->seconds - clean[back]->seconds < kSpeedOver) --back;
    const double took = clean[i]->seconds - clean[back]->seconds;
    const float along = std::hypot(clean[i]->place[0] - clean[back]->place[0], clean[i]->place[2] - clean[back]->place[2]);
    const float speed = took > 0 ? static_cast<float>(along / took) : 0.0f;
    const bool over = clean[end]->place[1] - clean[i]->place[1] < kClimbOverWithin;
    const int clip = PickClimbClip(highest - clean[i]->place[1], speed, over);
    if (clip >= 0) {
      WalkClimb climb;
      climb.from = static_cast<float>(clean[i]->seconds - first);
      climb.until = static_cast<float>(clean[end]->seconds - first);
      climb.dict = ClimbDictName(table[static_cast<size_t>(clip)]);
      climb.clip = table[static_cast<size_t>(clip)].clip;
      if (climb.until > climb.from) climbs.push_back(std::move(climb));
    }
    i = end;
  }
  return climbs;
}

int ClimbAt(const std::vector<WalkClimb>& climbs, double seconds) {
  for (size_t i = 0; i < climbs.size(); ++i) {
    if (seconds >= climbs[i].from && seconds < climbs[i].until) return static_cast<int>(i);
  }
  return -1;
}

bool ClimbPutElsewhere(double was, double now) {
  constexpr double kFarOn = 0.5;   // seconds
  return now < was - kSameMoment || now > was + kFarOn;
}

std::vector<WalkClimb> CutClimbs(const std::vector<WalkClimb>& climbs, double from, double to) {
  std::vector<WalkClimb> cut;
  for (const WalkClimb& climb : climbs) {
    if (climb.from < from - kSameMoment || climb.from >= to) continue;
    WalkClimb moved = climb;
    moved.from = static_cast<float>(std::max(0.0, climb.from - from));
    moved.until = static_cast<float>(std::min<double>(climb.until, to) - from);
    if (moved.until > moved.from) cut.push_back(std::move(moved));
  }
  return cut;
}

}  // namespace gta6d
