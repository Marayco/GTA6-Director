#include "plugin/kept_falls.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "plugin/body_rig.h"
#include "plugin/bones.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/log.h"

namespace gta6d::kept_falls {
namespace {

constexpr double kApart = 1.0 / 30.0;       // seconds between two samples
constexpr double kAtLeast = 1.0;            // seconds
constexpr double kStillFor = 0.5;
constexpr float kStillWithin = 0.02f;       // metres
constexpr double kLongest = 8.0;            // seconds: who still moves then does not come to rest
constexpr float kHipsOverGround = 0.25f;    // metres, of one who lies, at most
constexpr float kLooksUp = 0.3f;
constexpr float kLooksDown = 30.0f;
constexpr float kSamePlace = 0.05f;
constexpr int kHips = 5;                    // bones::CameraPoint

struct Sample {
  double seconds = 0;
  float place[3] = {};
  float heading = 0;
  std::vector<BodyBone> bones;
};
struct Kept {
  Of of;
  Fall fall;
  bool to_take_over = false;
  // While the game has it fall.
  natives::Entity ped;
  body_rig::Rig rig;
  std::vector<Sample> samples;
  double begun = 0;            // the world's seconds
  float hips[3] = {};          // where they last were still, and since when
  double still_since = 0;
};
std::map<int, Kept> g_kept;    // by item

bool Same(const Of& a, const Of& b) {
  return a.film == b.film && a.item == b.item && a.dies_at == b.dies_at &&
         std::hypot(a.at[0] - b.at[0], a.at[1] - b.at[1], a.at[2] - b.at[2]) < kSamePlace;
}

// How far it lies over the ground beyond how one lies on it: held up by a vehicle that will not be there at another moment.
float HangsBy(const natives::Entity& ped, const float hips[3]) {
  const float from[3] = {hips[0], hips[1] + kLooksUp, hips[2]};
  const float to[3] = {hips[0], hips[1] - kLooksDown, hips[2]};
  float hit[3] = {};
  if (!game::Probe(from, to, hit, ped, game::kProbeFixed)) return 0;
  return std::max(0.0f, hips[1] - hit[1] - kHipsOverGround);
}

void Keep(Kept* kept, float hangs) {
  auto file = std::make_shared<BodyFile>();
  file->tracks.emplace_back();
  BodyWriter writer(&file->tracks.front());
  const double last = kept->samples.back().seconds;
  for (const Sample& sample : kept->samples) {
    const double part = last > 0 ? sample.seconds / last : 1.0;
    BodyBone body;
    std::copy(sample.place, sample.place + 3, body.place);
    body.place[1] -= hangs * static_cast<float>(part * part * (3 - 2 * part));
    body.turn[1] = std::sin(sample.heading * 0.5f);
    body.turn[3] = std::cos(sample.heading * 0.5f);
    body.place_is = body.turn_is = BodyIs::Value;
    writer.Add(sample.seconds, kept->rig.layout, body, sample.bones.data(), sample.bones.size());
  }
  writer.Finish();
  kept->samples.clear();
  kept->samples.shrink_to_fit();
  kept->ped = {};
  if (file->tracks.front().empty()) return;
  kept->fall.last = file->tracks.front().last();
  kept->fall.file = std::move(file);
  kept->to_take_over = true;
  log::Line("guns: the fall of actor %d is kept: %.2f s, %zu samples%s", kept->of.item, kept->fall.last, writer.samples(),
            hangs > 0 ? ", brought down onto the ground" : "");
}

}  // namespace

void Begin(const Of& of, const natives::Entity& ped) {
  for (auto one = g_kept.begin(); one != g_kept.end();) one = one->second.of.film != of.film ? g_kept.erase(one) : std::next(one);
  Kept& kept = g_kept[of.item];
  if (kept.fall.file && Same(kept.of, of)) return;
  kept = Kept{};
  kept.of = of;
  std::string why;
  if (!body_rig::Read(ped, &kept.rig, &why)) {
    log::Line("guns: the fall of actor %d is not kept: %s", of.item, why.c_str());
    return;
  }
  kept.ped = ped;
  kept.begun = game_clock::Total().world;
}

bool Follow(int item, const natives::Entity& ped) {
  const auto found = g_kept.find(item);
  if (found == g_kept.end() || !found->second.ped.valid()) return false;
  Kept& kept = found->second;
  const double now = game_clock::Total().world - kept.begun;
  if (!kept.samples.empty() && now - kept.samples.back().seconds < kApart) return true;
  Sample sample;
  sample.seconds = now;
  float hips[3] = {};
  if (!(kept.ped == ped) || !body_rig::Still(kept.rig) || !game::Where(ped, sample.place, &sample.heading) || !body_rig::Posed(kept.rig, &sample.bones) ||
      !bones::CameraPoint(ped, kHips, hips)) {
    kept.ped = {};
    kept.samples.clear();
    return false;
  }
  if (kept.samples.empty()) sample.seconds = 0;
  if (kept.samples.empty() || std::hypot(hips[0] - kept.hips[0], hips[1] - kept.hips[1], hips[2] - kept.hips[2]) > kStillWithin) {
    std::copy(hips, hips + 3, kept.hips);
    kept.still_since = now;
  }
  kept.samples.push_back(std::move(sample));
  if (now >= kAtLeast && now - kept.still_since >= kStillFor) {
    Keep(&kept, HangsBy(ped, hips));
    return false;
  }
  if (now < kLongest) return true;
  log::Line("guns: the fall of actor %d is not kept: it did not come to rest", item);
  kept.ped = {};
  kept.samples.clear();
  return false;
}

const Fall* Find(const Of& of) {
  const auto found = g_kept.find(of.item);
  return found != g_kept.end() && found->second.fall.file && Same(found->second.of, of) ? &found->second.fall : nullptr;
}

bool TakesOver(int item) {
  const auto found = g_kept.find(item);
  return found != g_kept.end() && std::exchange(found->second.to_take_over, false);
}

}  // namespace gta6d::kept_falls
