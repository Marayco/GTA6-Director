#include "core/take_fall.h"

#include <algorithm>
#include <cmath>

#include "core/walk_plan.h"

namespace gta6d {
namespace {

constexpr double kEvery = 0.1;            // seconds between two looks at a take
constexpr size_t kSteadyFor = 3;          // looks
constexpr float kSteadyWithin = 0.08f;    // metres
constexpr double kFallsWithin = 1.2;      // seconds
constexpr double kStoodWithin = 2.5;      // seconds before they lie
constexpr float kFallsNear = 3.0f;        // metres along the ground
constexpr float kFirstDown = 0.1f;        // metres
constexpr size_t kRisesWithin = 30;       // looks
constexpr size_t kGoesFor = 10;           // looks
constexpr float kGoesAway = 1.8f;         // metres in that time: nobody crawls so fast
constexpr double kNeverUp = 1e9;

// The feet every kEvery seconds of a take, and at its end.
std::vector<BodyKey> LooksAt(const std::vector<BodyKey>& take) {
  std::vector<BodyKey> looks;
  const double lasts = TakeSeconds(take);
  size_t k = 0;
  for (size_t i = 0;; ++i) {
    const double at = std::min(lasts, static_cast<double>(i) * kEvery);
    while (k + 2 < take.size() && take[k + 1].seconds <= at) ++k;
    const BodyKey& a = take[k];
    const BodyKey& b = take[std::min(k + 1, take.size() - 1)];
    const double span = static_cast<double>(b.seconds) - a.seconds;
    const float part = span > 0 ? static_cast<float>(std::clamp((at - a.seconds) / span, 0.0, 1.0)) : 0.0f;
    BodyKey look;
    look.seconds = static_cast<float>(at);
    for (size_t j = 0; j < 3; ++j) look.place[j] = a.place[j] + (b.place[j] - a.place[j]) * part;
    looks.push_back(look);
    if (at >= lasts) return looks;
  }
}

struct Seen {
  TakeFall fall;
  float stood = 0;       // the feet's height before
  double stood_at = 0;
};
std::vector<Seen> SeenIn(const Walk& walk) {
  std::vector<Seen> out;
  if (walk.take.size() < 2) return out;
  const std::vector<BodyKey> looks = LooksAt(walk.take);
  const auto high = [&](size_t i) { return looks[i].place[1]; };
  // Whether the height stays from one look to another.
  const auto steady = [&](size_t from, size_t to) {
    const auto [low, top] = std::minmax_element(looks.begin() + static_cast<std::ptrdiff_t>(from), looks.begin() + static_cast<std::ptrdiff_t>(to) + 1,
                                                [](const BodyKey& a, const BodyKey& b) { return a.place[1] < b.place[1]; });
    return top->place[1] - low->place[1] <= kSteadyWithin;
  };
  const auto apart = [&](size_t a, size_t b) { return std::hypot(looks[a].place[0] - looks[b].place[0], looks[a].place[2] - looks[b].place[2]); };
  // Whether they are on their way from there on.
  const auto goes = [&](size_t i) { return i + kGoesFor < looks.size() && apart(i, i + kGoesFor) > kGoesAway; };
  size_t stood = 0, landed = 0;
  float height = high(0) + std::max(0.0f, walk.under);
  bool down = false;
  // Of a take that begins with somebody who lies, and gets up at once.
  const bool rises = high(std::min(kSteadyFor, looks.size() - 1)) >= high(0);
  for (size_t i = 0; i < looks.size(); ++i) {
    if (down) {
      const size_t first = std::max(landed, i > kRisesWithin ? i - kRisesWithin : 0);
      float low = high(i);
      for (size_t j = first; j < i; ++j) low = std::min(low, high(j));
      if (high(i) - low < out.back().fall.under - kLiesUnder && !goes(i)) continue;
      out.back().fall.until = looks[i].seconds;
      down = false;
      stood = i;
      height = high(i);
      continue;
    }
    const float drop = height - high(i);
    const bool near = apart(i, stood) <= kFallsNear && !goes(i);
    if (drop >= kFellAtLeast && drop <= kFellAtMost && near && looks[i].seconds - looks[stood].seconds <= kStoodWithin &&
        (steady(i, std::min(i + kSteadyFor, looks.size() - 1)) || (i == 0 && rises))) {
      size_t begun = i, low = i;
      while (begun > stood && height - high(begun) > kFirstDown) --begun;
      while (low > stood && height - high(low - 1) >= kLiesUnder) --low;
      if (looks[i].seconds - looks[begun].seconds <= kFallsWithin + 1e-6) {
        Seen seen;
        seen.fall.from = looks[low].seconds;
        seen.fall.lands = looks[i].seconds;
        seen.fall.until = kNeverUp;
        seen.fall.under = 0;
        for (size_t j = i; j <= std::min(i + kSteadyFor, looks.size() - 1); ++j) seen.fall.under = std::max(seen.fall.under, height - high(j));
        seen.stood = height;
        seen.stood_at = looks[stood].seconds;
        out.push_back(seen);
        down = true;
        landed = i;
        continue;
      }
    }
    if (i >= kSteadyFor && steady(i - kSteadyFor, i)) {
      stood = i;
      height = high(i);
    }
  }
  return out;
}

}  // namespace

std::vector<TakeFall> FallsOf(const Walk& walk) {
  std::vector<TakeFall> falls;
  for (const Seen& seen : SeenIn(walk)) falls.push_back(seen.fall);
  return falls;
}

const TakeFall* FallAt(const std::vector<TakeFall>& falls, double seconds) {
  for (const TakeFall& fall : falls) {
    if (seconds >= fall.from && seconds < fall.until) return &fall;
  }
  return nullptr;
}

float UnderAt(const Walk& walk, double seconds) {
  for (const Seen& seen : SeenIn(walk)) {
    if (seconds <= seen.stood_at || seconds >= seen.fall.until) continue;
    if (seconds >= seen.fall.lands + kSteadyFor * kEvery) return seen.fall.under;
    const OnPath feet = TakeAt(walk.take, walk.take.front().place, walk.take.front().heading, seconds);
    return std::max(0.0f, seen.stood - feet.position[1]);
  }
  return 0;
}

double LiesWhere(const TakeFall& fall, double seconds) {
  return fall.lands + std::floor(std::max(0.0, seconds - fall.lands) / kLiesStep) * kLiesStep;
}

}  // namespace gta6d
