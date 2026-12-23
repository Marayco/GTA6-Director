#include "plugin/clip_ways.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "core/performance_ways.h"
#include "plugin/actors.h"
#include "plugin/bones.h"
#include "plugin/game.h"
#include "plugin/performances.h"
#include "plugin/script_tick.h"

namespace gta6d::clip_ways {
namespace {

constexpr int kFew = 4, kMany = 32;         // moments of a clip looked at: whether it goes anywhere, and its way
constexpr int kMost = 240;                  // a long clip has more: kMomentsASecond of them
constexpr float kMomentsASecond = 8.0f;
constexpr float kMetres = 0.01f;            // a way is kept to this
constexpr float kRadians = 0.01f;
constexpr double kEnd = 0.999;              // the last moment a film tells (core/game_performances.cpp PerformancePhase)
constexpr uint32_t kLoadMs = 6000;

struct Body {
  uint64_t actor = 0;
  size_t index = 0;
  bool busy = false;
  bool told = false;
  ULONGLONG since = 0;        // asked for its dictionary
  int moments = kFew, moment = 0, ticks = 0;
  PerformanceWay way;
  std::string floor;
};

int MomentsOf(const GamePerformance& one) { return std::clamp(static_cast<int>(one.seconds * kMomentsASecond), kMany, kMost); }

bool Differs(const PerformanceWay& way) { return !ThinnedWay(way, kMetres, kRadians).empty(); }

}  // namespace

bool Measure(What what, const std::vector<uint64_t>& actors, size_t first, size_t count, int ticks, uint32_t most_ms, Measured* out,
             std::string* error) {
  const std::vector<GamePerformance>& all = performances::All();
  const size_t end = std::min(all.size(), first + count);
  std::vector<Body> bodies(actors.size());
  for (size_t i = 0; i < bodies.size(); ++i) bodies[i].actor = actors[i];
  const ULONGLONG until = GetTickCount64() + most_ms;
  size_t next = first;
  bool working = true;
  const auto step = [&] {
    working = false;
    const ULONGLONG now = GetTickCount64();
    for (Body& body : bodies) {
      actors::Actor actor;
      if (!actors::Find(body.actor, &actor) || !actor.there) continue;
      if (!body.busy) {
        if (next >= end || now >= until) continue;
        body = Body{};
        body.actor = actor.id;
        body.index = next++;
        body.busy = true;
        body.since = now;
        if (what == What::Floors) body.moments = MomentsOf(all[body.index]);
      }
      working = true;
      const GamePerformance& one = all[body.index];
      if (!performances::Ready(one)) {
        if (now - body.since > kLoadMs) {
          out->missing.push_back(one.dict + "|" + one.clip);
          body.busy = false;
          ++out->looked_at;
        }
        continue;
      }
      const float phase = what == What::Heights ? 0.5f : body.moment == body.moments ? static_cast<float>(kEnd)
                                                      : static_cast<float>(body.moment) / static_cast<float>(body.moments);
      if (!body.told) {
        performances::Play play;
        play.phase = phase;
        play.rate = 0;
        play.blend_in = kClipAtOnce;
        std::copy(actor.mark, actor.mark + 3, play.feet);
        play.feet_below = actor.feet_below;
        play.heading = actor.heading;
        play.goes = true;
        std::string why;
        if (!performances::Start(actor.ped, one, play, &why)) {
          out->missing.push_back(one.dict + "|" + one.clip);
          body.busy = false;
          ++out->looked_at;
          continue;
        }
        body.told = true;
        body.ticks = 0;
        continue;
      }
      if (++body.ticks < ticks) continue;
      float at[3] = {}, heading = 0;
      if (!game::Where(actor.ped, at, &heading)) continue;
      if (what == What::Heights) {
        const long up = std::lround((at[1] - actor.feet_below - actor.mark[1]) * 1000.0f);
        if (std::labs(up) >= 30) out->lines.push_back(one.dict + "|" + one.clip + "|" + std::to_string(up));
        body.busy = false;
        ++out->looked_at;
        continue;
      }
      if (what == What::Floors) {
        float left[3] = {}, right[3] = {};
        if (!bones::Place(actor.ped, "skel_l_foot", left) || !bones::Place(actor.ped, "skel_r_foot", right)) continue;
        if (!body.floor.empty()) body.floor += ";";
        body.floor += std::to_string(std::lround(1000.0f * static_cast<float>(body.moment) / static_cast<float>(body.moments))) + ":" +
                      std::to_string(std::lround((std::min(left[1], right[1]) - actor.mark[1]) * 1000.0f));
        body.told = false;
        if (++body.moment <= body.moments) continue;
        out->lines.push_back(one.dict + "|" + one.clip + "|floor|" + body.floor);
        body.busy = false;
        ++out->looked_at;
        continue;
      }
      const float x = at[0] - actor.mark[0], ahead = -(at[2] - actor.mark[2]);
      const float c = std::cos(actor.heading), s = std::sin(actor.heading);
      WaySpot spot;
      spot.phase = body.moment == body.moments ? 1.0f : phase;
      spot.across = x * c + ahead * s;
      spot.along = -x * s + ahead * c;
      // No clip turns a body half round between two moments looked at.
      const float before = body.way.empty() ? 0.0f : body.way.back().turned;
      spot.turned = before + std::remainder(heading - actor.heading - before, 6.28318531f);
      body.way.push_back(spot);
      body.told = false;
      if (++body.moment <= body.moments) continue;
      if (body.moments == kFew && Differs(body.way)) {
        body.moments = MomentsOf(one);
        body.moment = 0;
        body.way.clear();
        continue;
      }
      const PerformanceWay way = ThinnedWay(body.way, kMetres, kRadians);
      if (!way.empty()) out->lines.push_back(one.dict + "|" + one.clip + "|" + FormatWay(way));
      body.busy = false;
      ++out->looked_at;
    }
  };
  while (working) {
    if (!script_tick::Run(step, 3000, error)) return false;
  }
  out->next = next;
  return true;
}

}  // namespace gta6d::clip_ways
