#include "core/scene_clock.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "core/drive_plan.h"
#include "core/film.h"
#include "core/view_cuts.h"

namespace gta6d {
namespace {

constexpr double kSameTick = 0.0012;      // seconds between two stamps of one tick
constexpr double kRoundedBy = 0.009;      // half a frame at 60, and a little
constexpr double kLongestRow = 0.2;       // seconds between two rows: between those farther apart it stood, or was not seen
constexpr double kSlowest = 3.0;          // metres a second: a step is 16 mm then
constexpr double kFastest = 120.0;
constexpr size_t kFewestRows = 10;
constexpr int kEachSide = 8;              // rows a speed is fitted over
constexpr int kRounds = 8, kFreeRounds = 3;
constexpr double kNearAStep = 0.35;       // of one
constexpr double kOffSteps = 0.14, kOffStepsOfFew = 0.10;   // rms, of a step; by chance it is 0.29
constexpr size_t kFew = 30, kPiece = 24;
constexpr double kLeast = 0.0001;         // seconds between two ticks
constexpr double kMostMoved = 0.06;

// How fast it goes at each row: a parabola through the rows around.
std::vector<double> SpeedsOf(const std::vector<double>& way, const std::vector<double>& at) {
  const int n = static_cast<int>(at.size());
  std::vector<double> speeds(at.size());
  for (int k = 0; k < n; ++k) {
    const int from = std::max(0, k - kEachSide), until = std::min(n, k + kEachSide + 1);
    double m[5] = {}, r[3] = {};
    for (int i = from; i < until; ++i) {
      const double x = at[i] - at[k], y = way[i] - way[k], w = std::exp(-((i - k) / 4.0) * ((i - k) / 4.0));
      double p = w;
      for (int j = 0; j < 5; ++j, p *= x) m[j] += p;
      r[0] += w * y, r[1] += w * y * x, r[2] += w * y * x * x;
    }
    const double det = m[0] * (m[2] * m[4] - m[3] * m[3]) - m[1] * (m[1] * m[4] - m[3] * m[2]) + m[2] * (m[1] * m[3] - m[2] * m[2]);
    const double line = m[0] * m[2] - m[1] * m[1];
    double speed = 0;
    if (std::fabs(det) > 1e-18) {
      speed = (m[0] * (r[1] * m[4] - m[3] * r[2]) - r[0] * (m[1] * m[4] - m[3] * m[2]) + m[2] * (m[1] * r[2] - r[1] * m[2])) / det;
    } else if (std::fabs(line) > 1e-18) {
      speed = (m[0] * r[1] - m[1] * r[0]) / line;
    }
    speeds[k] = std::max(speed, 0.5);
  }
  return speeds;
}

// at = a + b * x for all of them, as near as can be: takes that way out of `at`, so that it goes on as `x` does.
void LayOver(const std::vector<double>& x, std::vector<double>* at) {
  const double n = static_cast<double>(x.size());
  double mx = 0, my = 0, xx = 0, xy = 0;
  for (size_t i = 0; i < x.size(); ++i) mx += x[i] / n, my += (*at)[i] / n;
  for (size_t i = 0; i < x.size(); ++i) xx += (x[i] - mx) * (x[i] - mx), xy += (x[i] - mx) * ((*at)[i] - my);
  const double b = xx > 0 && xy > 0 ? xy / xx : 1.0;
  for (double& one : *at) one = mx + (one - my) / b;
}

// How many steps of the scene's clock lie between each two of these rows. Empty when it did not go by that.
std::vector<int> StepsOf(const std::vector<double>& at, const std::vector<double>& gone) {
  std::vector<double> way(at.size()), is = at, length(gone.size());
  for (size_t i = 0; i < gone.size(); ++i) way[i + 1] = way[i] + gone[i];
  for (int round = 0; round < kRounds; ++round) {
    const std::vector<double> speeds = SpeedsOf(way, is);
    double now = 0;
    is[0] = 0;
    for (size_t i = 0; i < gone.size(); ++i) {
      double steps = 2 * gone[i] / (speeds[i] + speeds[i + 1]) / kSceneStep;
      if (round >= kFreeRounds && std::fabs(steps - std::round(steps)) < kNearAStep) steps = std::round(steps);
      is[i + 1] = now += steps * kSceneStep;
    }
    LayOver(at, &is);
  }
  const std::vector<double> speeds = SpeedsOf(way, is);
  for (size_t i = 0; i < gone.size(); ++i) length[i] = 2 * gone[i] / (speeds[i] + speeds[i + 1]);
  // The frame timer and the scene's clock are not quite the same: a step may be a little longer or shorter by the one.
  double best = 1, step = kSceneStep;
  for (int i = -30; i <= 30; ++i) {
    const double one = kSceneStep * (1 + 0.001 * i);
    double off = 0;
    for (const double seconds : length) off += (seconds / one - std::round(seconds / one)) * (seconds / one - std::round(seconds / one));
    off = std::sqrt(off / static_cast<double>(length.size()));
    if (off < best) best = off, step = one;
  }
  if (best > (gone.size() < kFew ? kOffStepsOfFew : kOffSteps)) return {};
  std::vector<int> steps(gone.size());
  for (size_t i = 0; i < gone.size(); ++i) steps[i] = static_cast<int>(std::lround(length[i] / step));
  return steps;
}

size_t TickOf(const std::vector<double>& ticks, double second) {
  const auto after = std::lower_bound(ticks.begin(), ticks.end(), second);
  if (after == ticks.end()) return ticks.size() - 1;
  if (after == ticks.begin()) return 0;
  return static_cast<size_t>(after - ticks.begin()) - (second - *std::prev(after) < *after - second ? 1 : 0);
}

double Between(const std::vector<ClockTick>& clock, double at, double (*from)(const ClockTick&), double (*to)(const ClockTick&)) {
  const auto after = std::upper_bound(clock.begin(), clock.end(), at, [&](double t, const ClockTick& one) { return t < from(one); });
  if (after == clock.begin() || after == clock.end()) return at;
  const ClockTick &a = *std::prev(after), &b = *after;
  if (a.moves == 0 && b.moves == 0) return at;
  const double wide = from(b) - from(a);
  return wide > 0 ? to(a) + (to(b) - to(a)) * (at - from(a)) / wide : to(a);
}

}  // namespace

std::vector<ClockTick> SceneClockOf(const std::vector<double>& ticks, const std::vector<ClockWay>& ways) {
  if (ticks.size() < kFewestRows) return {};
  // What each vehicle says of the ticks between two of its rows.
  std::vector<std::map<int, int>> said(ticks.size());                          // between a tick and the next: steps, by how many
  std::map<std::pair<size_t, size_t>, std::map<int, int>> over;                // over several of them
  for (const ClockWay& way : ways) {
    const size_t n = std::min(way.seconds.size(), way.places.size());
    size_t from = 0;
    std::vector<double> at, gone;
    const auto close = [&](size_t until) {
      if (gone.size() >= kFewestRows) {
        double all = 0;
        for (const double metres : gone) all += metres;
        if (all / (at.back() - at.front()) > kSlowest) {
          const auto says = [&](size_t first, const std::vector<int>& steps) {
            for (size_t i = 0; i < steps.size(); ++i) {
              const size_t a = TickOf(ticks, way.seconds[from + first + i]), b = TickOf(ticks, way.seconds[from + first + i + 1]);
              if (b == a + 1) ++said[a][steps[i]];
              else if (b > a) ++over[{a, b}][steps[i]];
            }
            return !steps.empty();
          };
          // One that drives on after the scene, or came to it, is looked at piece by piece.
          if (!says(0, StepsOf(at, gone)) && gone.size() > kPiece) {
            for (size_t i = 0;; i = std::min(i + kPiece / 4, gone.size() - kPiece)) {
              const auto a = static_cast<ptrdiff_t>(i), b = static_cast<ptrdiff_t>(i + kPiece);
              says(i, StepsOf({at.begin() + a, at.begin() + b + 1}, {gone.begin() + a, gone.begin() + b}));
              if (i + kPiece >= gone.size()) break;
            }
          }
        }
      }
      from = until;
      at.clear();
      gone.clear();
    };
    for (size_t i = 0; i < n; ++i) {
      if (!at.empty()) {
        const double lasts = way.seconds[i] - at.back();
        const auto &a = way.places[i - 1], &b = way.places[i];
        const double metres = std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
        if (!(lasts > 0) || lasts > kLongestRow || metres > kFastest * (lasts + kSceneStep * 4) || std::binary_search(way.cuts.begin(), way.cuts.end(), i)) {
          close(i);
        } else {
          gone.push_back(metres);
        }
      }
      if (std::fabs(ticks[TickOf(ticks, way.seconds[i])] - way.seconds[i]) > kSameTick) {   // no row of these ticks
        close(i + 1);
        continue;
      }
      at.push_back(way.seconds[i]);
    }
    close(n);
  }
  const auto most = [](const std::map<int, int>& votes) {
    int steps = -1, by = 0;
    for (const auto& [one, count] : votes) {
      if (count > by) steps = one, by = count;
    }
    return steps;
  };
  std::vector<double> length(ticks.size(), -1);   // seconds from a tick to the next in the scene, below 0: not known
  for (size_t i = 0; i + 1 < ticks.size(); ++i) {
    if (const int steps = most(said[i]); steps >= 0) length[i] = steps * kSceneStep;
  }
  for (const auto& [ends, votes] : over) {
    double left = most(votes) * kSceneStep, open = 0;
    for (size_t i = ends.first; i < ends.second; ++i) {
      if (length[i] >= 0) left -= length[i];
      else open += ticks[i + 1] - ticks[i];
    }
    if (!(open > 0) || left < 0) continue;
    for (size_t i = ends.first; i < ends.second; ++i) {
      if (length[i] < 0) length[i] = left * (ticks[i + 1] - ticks[i]) / open;
    }
  }
  std::vector<double> moves(ticks.size(), 0);
  std::vector<bool> moved(ticks.size(), false);
  for (size_t a = 0; a + 1 < ticks.size();) {
    if (length[a] < 0) {
      ++a;
      continue;
    }
    size_t b = a;
    while (b + 1 < ticks.size() && length[b] >= 0) ++b;
    if (b - a >= kFewestRows) {
      const std::vector<double> stamped(ticks.begin() + static_cast<ptrdiff_t>(a), ticks.begin() + static_cast<ptrdiff_t>(b) + 1);
      std::vector<double> is(stamped.size());
      for (size_t i = 1; i < is.size(); ++i) is[i] = is[i - 1] + length[a + i - 1];
      LayOver(stamped, &is);
      for (size_t i = 0; i < is.size(); ++i) {
        moves[a + i] = std::clamp(is[i] - stamped[i], -kMostMoved, kMostMoved);
        moved[a + i] = true;
      }
    }
    a = b;
  }
  for (size_t i = 1; i < ticks.size(); ++i) {   // none before the one before it
    if (moved[i] || moved[i - 1]) moves[i] = std::max(moves[i], ticks[i - 1] + moves[i - 1] + kLeast - ticks[i]);
  }
  std::vector<ClockTick> clock;
  for (size_t i = 0; i < ticks.size(); ++i) {
    if (moves[i] != 0 || moved[i] || (i > 0 && moved[i - 1]) || (i + 1 < ticks.size() && moved[i + 1])) clock.push_back({ticks[i], moves[i]});
  }
  return clock;
}

double WhenItWas(const std::vector<ClockTick>& clock, double stamped) {
  return Between(clock, stamped, [](const ClockTick& one) { return one.stamped; }, [](const ClockTick& one) { return one.is(); });
}
bool InAScene(const std::vector<ClockTick>& clock, double is) {
  constexpr double kNextTick = 0.25;   // seconds: ticks farther apart are of two stretches
  const auto after = std::lower_bound(clock.begin(), clock.end(), is, [](const ClockTick& one, double second) { return one.is() < second; });
  if (after == clock.end() || after == clock.begin()) return after != clock.end() && after->is() == is;
  return after->is() - std::prev(after)->is() < kNextTick;
}

double StampedThen(const std::vector<ClockTick>& clock, double is) {
  return Between(clock, is, [](const ClockTick& one) { return one.is(); }, [](const ClockTick& one) { return one.stamped; });
}

void ShiftTheScenesClock(std::vector<ClockTick>* clock, double first, double end) {
  std::vector<ClockTick> kept;
  for (size_t i = 0; i < clock->size(); ++i) {   // with one beyond each end, so that it holds right up to them
    const bool before = i + 1 < clock->size() && (*clock)[i + 1].is() <= first, after = i > 0 && (*clock)[i - 1].is() >= end;
    if (!before && !after && (i + 1 < clock->size() || (*clock)[i].is() > first)) kept.push_back({(*clock)[i].stamped - first, (*clock)[i].moves});
  }
  *clock = kept.size() > 1 ? std::move(kept) : std::vector<ClockTick>{};
}

double LaterThanTheTicks(const std::vector<double>& ticks, const std::vector<double>& seconds) {
  if (ticks.empty() || seconds.size() < 4) return 0;
  std::vector<double> later;
  for (const double second : seconds) later.push_back(second - ticks[TickOf(ticks, second)]);
  const auto middle = later.begin() + static_cast<ptrdiff_t>(later.size() / 2);
  std::nth_element(later.begin(), middle, later.end());
  const double by = *middle;
  if (std::fabs(by) > kRoundedBy) return 0;
  const auto fit = std::count_if(later.begin(), later.end(), [&](double one) { return std::fabs(one - by) < kSameTick; });
  return static_cast<size_t>(fit) * 5 >= later.size() * 4 ? by : 0;
}

bool MendTheScenesClock(Shot* shot, int fps) {
  if (!shot->scene_clock.empty() || fps <= 0) return false;
  std::vector<double> ticks;
  for (const Item& item : shot->items) {
    if (item.kind != ItemKind::Camera || item.played.size() < 2 || item.phone_seed) continue;
    for (const PlayedView& view : item.played) ticks.push_back(view.frame / fps);
  }
  if (ticks.empty()) return false;   // a recording has the player's view
  const auto in_order = [&] {
    std::sort(ticks.begin(), ticks.end());
    ticks.erase(std::unique(ticks.begin(), ticks.end(), [](double a, double b) { return b - a < kSameTick; }), ticks.end());
  };
  in_order();
  struct Rows {
    std::vector<BodyKey>* take;
    double start = 0, later = 0;
    bool vehicle = false;
  };
  std::vector<Rows> all;
  const std::vector<double> views = ticks;
  const auto add = [&](std::vector<BodyKey>* take, int start, bool vehicle) {
    if (take->size() < 2) return;
    Rows rows{take, static_cast<double>(start) / fps, 0, vehicle};
    std::vector<double> seconds;
    for (const BodyKey& key : *take) seconds.push_back(rows.start + key.seconds);
    rows.later = LaterThanTheTicks(views, seconds);
    for (const double second : seconds) ticks.push_back(second - rows.later);
    all.push_back(rows);
  };
  for (Item& item : shot->items) {
    if (item.kind == ItemKind::Vehicle) {
      for (Drive& drive : item.drives) add(&drive.take, drive.start, true);
    } else if (item.kind == ItemKind::Actor) {
      for (Walk& walk : item.walks) add(&walk.take, walk.start, false);
    }
  }
  in_order();
  std::vector<ClockWay> ways;
  for (const Rows& rows : all) {
    if (!rows.vehicle) continue;
    ClockWay& way = ways.emplace_back();
    for (const BodyKey& key : *rows.take) {
      way.seconds.push_back(rows.start + key.seconds - rows.later);
      way.places.push_back({key.place[0], key.place[1], key.place[2]});
    }
    way.cuts = TakeCuts(*rows.take);
  }
  const std::vector<ClockTick> clock = SceneClockOf(ticks, ways);
  if (clock.empty()) return false;
  for (const Rows& rows : all) {
    float last = -1;
    for (BodyKey& key : *rows.take) {
      if (last >= 0) {   // the first stays where the take begins
        const double is = WhenItWas(clock, rows.start + key.seconds - rows.later) - rows.start;
        key.seconds = std::max(static_cast<float>(is), std::nextafter(last, 1e9f));
      }
      last = key.seconds;
    }
  }
  for (Item& item : shot->items) {
    if (item.kind != ItemKind::Camera || item.played.size() < 2 || item.phone_seed) continue;
    std::vector<PlayedView> played(item.played.begin(), item.played.end());
    for (PlayedView& view : played) view.frame = WhenItWas(clock, view.frame / fps) * fps;
    item.played = std::move(played);
  }
  for (ThingWay& way : shot->thing_ways) {
    for (size_t i = 1; i < way.keys.size(); ++i) {
      const double start = static_cast<double>(way.frame) / fps;
      way.keys[i].t = std::max(static_cast<float>(WhenItWas(clock, start + way.keys[i].t) - start), way.keys[i - 1].t);
    }
  }
  shot->scene_clock = clock;
  return true;
}

}  // namespace gta6d
