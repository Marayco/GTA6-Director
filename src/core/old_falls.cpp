#include "core/old_falls.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "core/body_track.h"
#include "core/leaps.h"

namespace gta6d {
namespace {

constexpr float kStillTurn = 0.0004f;      // of the four numbers of a turn
constexpr float kStillPlace = 0.002f;      // metres
constexpr double kStillFor = 0.15;         // seconds
constexpr float kRootNear = 0.1f;          // metres the first bone is from the middle of one who is limp, at most
constexpr float kRootUp = 0.5f;            // the height of its upright axis, at least
constexpr float kStandsUp = 0.4f;          // metres the body's middle goes up, and the bone within it down, as it ends
constexpr float kHipsStay = 0.25f;         // metres
constexpr float kLeansBy = 25.0f;          // degrees the bone is turned in the world in that tick, at least
constexpr float kCameDown = 0.6f;          // metres of one who is limp at the end
constexpr double kSettles = 0.3;           // seconds
constexpr float kSettlesWithin = 0.35f;    // metres a second
constexpr float kFallsAside = 0.1f;        // metres; nobody on a lift moves aside
constexpr float kPutAway = 30.0f;          // m/s: they are not where they were in the next sample
constexpr float kLeansAfter = 0.7f;        // metres down, or of the way down when that is less, after which they lie
constexpr float kLeastWay = 0.2f;          // metres

double Heading(const BodyBone& body) { return 2.0 * std::atan2(static_cast<double>(body.turn[1]), static_cast<double>(body.turn[3])); }

void AboutUp(double angle, float out[4]) {
  out[0] = out[1] = 0;
  out[2] = static_cast<float>(std::sin(angle * 0.5));
  out[3] = static_cast<float>(std::cos(angle * 0.5));
}
// First b, then a.
void Times(const float a[4], const float b[4], float out[4]) {
  const float x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
  const float y = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
  const float z = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
  const float w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
  out[0] = x;
  out[1] = y;
  out[2] = z;
  out[3] = w;
}
void Back(const float turn[4], float out[4]) {
  for (int i = 0; i < 3; ++i) out[i] = -turn[i];
  out[3] = turn[3];
}
void Turned(const float q[4], const float v[3], float out[3]) {
  const float x = 2 * (q[1] * v[2] - q[2] * v[1]), y = 2 * (q[2] * v[0] - q[0] * v[2]), z = 2 * (q[0] * v[1] - q[1] * v[0]);
  const float at[3] = {v[0] + q[3] * x + q[1] * z - q[2] * y,
                       v[1] + q[3] * y + q[2] * x - q[0] * z,
                       v[2] + q[3] * z + q[0] * y - q[1] * x};
  std::copy(at, at + 3, out);
}
float UprightAxis(const float q[4]) { return 1 - 2 * (q[0] * q[0] + q[1] * q[1]); }

bool Known(const BodyRoot& one) {
  return one.body.turn_is == BodyIs::Value && one.body.place_is == BodyIs::Value && one.root.turn_is == BodyIs::Value && one.root.place_is == BodyIs::Value;
}
float High(const BodyRoot& one) { return one.body.place[1]; }
double Seconds(const BodyRoot& from, const BodyRoot& until) { return (static_cast<double>(until.at) - from.at) / kBodyTicks; }

bool StaysStill(const BodyRoot& a, const BodyRoot& b) {
  if (!Known(a) || !Known(b) || a.few || b.few || Seconds(a, b) > kBodyGap) return false;
  float same = 0;
  for (int i = 0; i < 4; ++i) same += a.root.turn[i] * b.root.turn[i];
  const float sign = same < 0 ? -1.0f : 1.0f;
  for (int i = 0; i < 4; ++i) {
    if (std::fabs(a.root.turn[i] - b.root.turn[i] * sign) >= kStillTurn) return false;
  }
  for (int i = 0; i < 3; ++i) {
    if (std::fabs(a.root.place[i] - b.root.place[i]) >= kStillPlace) return false;
  }
  return true;
}

// The first bone's turn and place in the world.
void InTheWorld(const BodyRoot& one, float turn[4], float place[3]) {
  float faces[4], off[3];
  AboutUp(Heading(one.body), faces);
  Times(faces, one.root.turn, turn);
  Turned(faces, one.root.place, off);
  const float middle[3] = {one.body.place[0], -one.body.place[2], one.body.place[1]};
  for (int i = 0; i < 3; ++i) place[i] = middle[i] + off[i];
}

// Whether the body of `limp` stops being limp with the sample after it: it stands up over its hips, which stay, and the bone
// has the lean from then on.
bool StandsUpOverIt(const BodyRoot& limp, const BodyRoot& after) {
  if (!Known(after) || High(after) - High(limp) <= kStandsUp || after.root.place[2] - limp.root.place[2] >= -kStandsUp) return false;
  float turn[4], other[4], hips[3], there[3], apart = 0;
  InTheWorld(limp, turn, hips);
  InTheWorld(after, other, there);
  for (int i = 0; i < 3; ++i) apart += (hips[i] - there[i]) * (hips[i] - there[i]);
  return std::sqrt(apart) < kHipsStay && DegreesApart(turn, other) > kLeansBy;
}

float Apart(const BodyRoot& a, const BodyRoot& b) {
  float apart = 0;
  for (int i = 0; i < 3; ++i) apart += (a.body.place[i] - b.body.place[i]) * (a.body.place[i] - b.body.place[i]);
  return std::sqrt(apart);
}

// Whether somebody who is limp from `first` to `last` lies there at the end and is not seen to get up. One who keeps still and
// is put elsewhere, as in a cutscene, did not come down there: how far they came and went is counted without such steps.
bool LiesAtTheEnd(const std::vector<BodyRoot>& roots, size_t first, size_t last) {
  if (last + 1 < roots.size()) {
    const BodyRoot& next = roots[last + 1];
    const double gap = Seconds(roots[last], next);
    if (Known(next) && gap <= kBodyGap && Apart(roots[last], next) <= std::max(kStandsUp, kPutAway * static_cast<float>(gap))) return false;
  }
  std::vector<WayPoint> way;
  way.reserve(last - first + 1);
  for (size_t i = first; i <= last; ++i) {
    const float* const at = roots[i].body.place;
    way.push_back({roots[i].at / kBodyTicks, {at[0], at[1], at[2]}, true});
  }
  const std::vector<size_t> leaps = LeapsOf(way, kBodyGap);
  float highest = High(roots[first]), aside = 0;
  float from[2] = {way[0].place[0], way[0].place[2]};
  size_t next = 0;
  for (size_t i = 0; i < way.size(); ++i) {
    const float* const at = way[i].place;
    if (next < leaps.size() && leaps[next] == i) {
      const float* const was = way[i - 1].place;
      highest += at[1] - was[1];
      from[0] += at[0] - was[0];
      from[1] += at[2] - was[2];
      ++next;
    }
    highest = std::max(highest, at[1]);
    aside = std::max(aside, std::hypot(at[0] - from[0], at[2] - from[1]));
  }
  if (highest - High(roots[last]) <= kCameDown || aside <= kFallsAside) return false;
  size_t before = last;
  while (before > first && Seconds(roots[before], roots[last]) < kSettles) --before;
  return std::fabs(High(roots[before]) - High(roots[last])) <= kSettlesWithin * static_cast<float>(Seconds(roots[before], roots[last]));
}

}  // namespace

std::vector<OldFall> OldFallsOf(const std::vector<BodyRoot>& roots) {
  std::vector<OldFall> out;
  for (size_t first = 0, last = 0; first < roots.size(); first = last + 1) {
    last = first;
    while (last + 1 < roots.size() && StaysStill(roots[last], roots[last + 1])) ++last;
    const BodyRoot& limp = roots[first];
    if (last == first || Seconds(limp, roots[last]) < kStillFor || UprightAxis(limp.root.turn) < kRootUp) continue;
    if (std::any_of(limp.root.place, limp.root.place + 3, [](float one) { return std::fabs(one) > kRootNear; })) continue;
    OldFall fall;
    float hips[3];
    fall.known = last + 1 < roots.size() && StandsUpOverIt(roots[last], roots[last + 1]);
    if (!fall.known && !LiesAtTheEnd(roots, first, last)) continue;
    if (fall.known) InTheWorld(roots[last + 1], fall.lies, hips);
    fall.from = limp.at;
    fall.until = roots[last].at;
    fall.faces = static_cast<float>(Heading(roots[last].body));
    std::copy(limp.root.turn, limp.root.turn + 4, fall.still);
    const bool seen_before = first > 0 && Known(roots[first - 1]) && Seconds(roots[first - 1], limp) <= kBodyGap && Apart(roots[first - 1], limp) < kStandsUp;
    InTheWorld(seen_before ? roots[first - 1] : limp, fall.stood, hips);
    // Who was limp before they were seen, and does not come down any more, lies already.
    const float way = std::fabs(High(limp) - High(roots[last]));
    const bool lay = !seen_before && way <= kStandsUp;
    const float leans_after = std::clamp(way, kLeastWay, kLeansAfter);
    const double lasts = Seconds(limp, roots[last]);
    float most = 0;
    for (size_t i = first; i <= last; ++i) {
      most = std::max(most, std::fabs(High(roots[i]) - High(limp)) / leans_after);
      if (way < kLeastWay) most = std::max(most, static_cast<float>(Seconds(limp, roots[i]) / lasts));
      fall.times.push_back(roots[i].at);
      fall.down.push_back(lay ? 1.0f : std::min(1.0f, most));
    }
    out.push_back(std::move(fall));
  }
  return out;
}

const OldFall* OldFallAt(const std::vector<OldFall>& falls, double ticks) {
  const auto after = std::upper_bound(falls.begin(), falls.end(), ticks, [](double at, const OldFall& fall) { return at < fall.from; });
  if (after == falls.begin()) return nullptr;
  const OldFall& fall = *std::prev(after);
  return ticks <= fall.until ? &fall : nullptr;
}

void LeanOver(const OldFall& fall, const float lies[4], double ticks, const BodyBone& body, BodyBone* root) {
  if (fall.times.empty() || body.turn_is != BodyIs::Value || root->turn_is != BodyIs::Value || root->place_is != BodyIs::Value) return;
  const auto after = std::upper_bound(fall.times.begin(), fall.times.end(), ticks, [](double at, uint32_t time) { return at < time; });
  float down = fall.down.back();
  if (after == fall.times.begin()) {
    down = fall.down.front();
  } else if (after != fall.times.end()) {
    const size_t next = static_cast<size_t>(after - fall.times.begin());
    const double part = (ticks - fall.times[next - 1]) / (static_cast<double>(fall.times[next]) - fall.times[next - 1]);
    down = fall.down[next - 1] + (fall.down[next] - fall.down[next - 1]) * static_cast<float>(part);
  }
  float world[4], faces[4], still[4], by[4];
  MixTurns(fall.stood, lies, down, world);
  AboutUp(-Heading(body), faces);
  Times(faces, world, root->turn);
  // The body goes round its middle, and the bone's place with it.
  Back(fall.still, still);
  Times(root->turn, still, by);
  Turned(by, root->place, root->place);
}

bool UpWhereTheyLie(const std::vector<LyingPoint>& points, float up[3]) {
  constexpr size_t kEnough = 8, kWays = 2000;
  constexpr double kRoundStep = 2.39996322972865332;   // the golden angle: the ways are spread evenly over the sphere
  const size_t ends = static_cast<size_t>(std::count_if(points.begin(), points.end(), [](const LyingPoint& point) { return point.end; }));
  if (points.size() < kEnough || ends < kEnough / 2) return false;
  const auto over_the_ground = [&](const float way[3]) {
    float lowest = 1e9f, sum = 0;
    for (const LyingPoint& point : points) {
      const float high = point.place[0] * way[0] + point.place[1] * way[1] + point.place[2] * way[2] - point.thick;
      lowest = std::min(lowest, high);
      if (point.end) sum += high;
    }
    return sum / static_cast<float>(ends) - lowest;
  };
  float least = 1e9f;
  const auto look = [&](const float way[3]) {
    const float now = over_the_ground(way);
    if (!(now < least)) return false;
    least = now;
    std::copy(way, way + 3, up);
    return true;
  };
  for (size_t i = 0; i < kWays; ++i) {
    const double high = 1.0 - (2.0 * static_cast<double>(i) + 1.0) / static_cast<double>(kWays), wide = std::sqrt(1.0 - high * high);
    const double round = kRoundStep * static_cast<double>(i);
    const float way[3] = {static_cast<float>(wide * std::cos(round)), static_cast<float>(wide * std::sin(round)), static_cast<float>(high)};
    look(way);
  }
  // And from the best of them on in smaller and smaller steps.
  for (float step = 0.05f; step > 0.004f; step *= 0.5f) {
    bool better = true;
    for (int turns = 0; better && turns < 20; ++turns) {
      better = false;
      const float from[3] = {up[0], up[1], up[2]};
      for (int axis = 0; axis < 3; ++axis) {
        for (const float by : {-step, step}) {
          float way[3] = {from[0], from[1], from[2]};
          way[axis] += by;
          const float length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
          for (float& one : way) one /= length;
          better = look(way) || better;
        }
      }
    }
  }
  return true;
}

void LiesSo(const OldFall& fall, const float up[3], float lies[4]) {
  // The shortest turn that has `up` point up, then the way they faced.
  float over[4] = {up[1], -up[0], 0, 1 + up[2]};
  const float length = std::sqrt(over[0] * over[0] + over[1] * over[1] + over[3] * over[3]);
  if (length > 1e-3f) {
    for (float& one : over) one /= length;
  } else {
    over[0] = 1;   // on their head
    over[1] = over[3] = 0;
  }
  float faces[4], turn[4];
  AboutUp(fall.faces, faces);
  Times(faces, over, turn);
  Times(turn, fall.still, lies);
}

float UpsApart(const float a[4], const float b[4]) {
  constexpr float kUp[3] = {0, 0, 1};
  float back[4], one[3], other[3];
  Back(a, back);
  Turned(back, kUp, one);
  Back(b, back);
  Turned(back, kUp, other);
  return std::acos(std::clamp(one[0] * other[0] + one[1] * other[1] + one[2] * other[2], -1.0f, 1.0f)) * 57.2957795f;
}

}  // namespace gta6d
