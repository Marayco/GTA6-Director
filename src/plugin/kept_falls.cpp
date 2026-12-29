#include "plugin/kept_falls.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/beside_vehicle.h"
#include "core/body_lean.h"
#include "core/fall_rest.h"
#include "plugin/body_rig.h"
#include "plugin/bones.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/log.h"
#include "plugin/vehicles.h"

namespace gta6d::kept_falls {
namespace {

constexpr double kApart = 1.0 / 30.0;       // seconds between two samples
constexpr double kLongest = 8.0;            // seconds: who still moves or stands then does not come to rest
constexpr float kHipsOverGround = 0.25f;    // metres, of one who lies, at most
constexpr float kLooksUp = 0.3f;
constexpr float kLooksDown = 30.0f;
constexpr float kSamePlace = 0.05f;
constexpr float kHangs = 0.05f;             // metres, at least, of one who is held up
constexpr float kRoomBeside = 0.35f;        // metres between a vehicle and the bones of one put beside it
constexpr float kVehicleTall = 4.0f, kUnderVehicle = 0.5f;
constexpr float kSameLevel = 0.6f;          // metres the ground beside it may be higher or lower
constexpr float kOverTheKerb = 0.5f;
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
  LeanCount leans;
  double begun = 0;            // the world's seconds
  FallRest rest;
};
std::map<int, Kept> g_kept;    // by item

bool Same(const Of& a, const Of& b) {
  return a.film == b.film && a.item == b.item && a.kit == b.kit && a.dies_at == b.dies_at &&
         std::hypot(a.at[0] - b.at[0], a.at[1] - b.at[1], a.at[2] - b.at[2]) < kSamePlace;
}

bool GroundBelow(const natives::Entity& ped, float x, float from, float z, float* height) {
  const float over[3] = {x, from, z}, under[3] = {x, from - kLooksDown, z};
  float hit[3] = {};
  if (!game::Probe(over, under, hit, ped, game::kProbeFixed)) return false;
  *height = hit[1];
  return true;
}

// Where its last place is to be for it to lie on the ground, from where the game had it come to rest: `by`, metres. Held up
// by something that may not be there at another moment, it is brought down; what held it up being a vehicle, or some of it
// being over one, it goes beside that. False: it is left as it rests, for want of a free place there.
bool OntoTheGround(const natives::Entity& ped, const float hips[3], float by[3]) {
  float ground = 0;
  if (!GroundBelow(ped, hips[0], hips[1] + kLooksUp, hips[2], &ground)) return true;
  const float hangs = hips[1] - ground - kHipsOverGround;
  if (hangs < kHangs) return true;
  std::vector<FlatPoint> body = {{hips[0], hips[2]}};
  for (const char* name : {"skel_head", "skel_spine3", "skel_l_hand", "skel_r_hand", "skel_l_foot", "skel_r_foot"}) {
    if (float at[3] = {}; bones::Place(ped, name, at)) body.push_back({at[0], at[2]});
  }
  std::vector<VehicleBox> boxes;
  bool known = true;
  for (const vehicles::Vehicle& vehicle : vehicles::List()) {
    const float low = vehicle.position[1] - vehicle.floor;
    if (!vehicle.there || hips[1] < low - kUnderVehicle || hips[1] > low + kVehicleTall) continue;
    VehicleBox box;
    box.x = vehicle.position[0];
    box.z = vehicle.position[2];
    float place[3] = {}, heading = vehicle.heading;
    if (game::Where(vehicle.entity, place, &heading)) box.x = place[0], box.z = place[2];
    box.heading = heading;
    box.half_width = vehicle.width / 2;
    box.half_length = vehicle.length / 2;
    if (vehicle.width <= 0 || vehicle.length <= 0) {
      known = known && std::hypot(box.x - hips[0], box.z - hips[2]) > kVehicleTall;
      continue;
    }
    boxes.push_back(box);
  }
  const auto on = std::find_if(boxes.begin(), boxes.end(), [&](const VehicleBox& box) { return OverBox(box, body); });
  if (on == boxes.end()) {
    // One the film does not have, or whose size nobody knows.
    const float over[3] = {hips[0], hips[1] + kLooksUp, hips[2]}, under[3] = {hips[0], ground, hips[2]};
    float hit[3] = {};
    if (!known || game::Probe(over, under, hit, ped, game::kProbeStanding & ~game::kProbeFixed)) return false;
    by[1] = -hangs;
    return true;
  }
  const VehicleBox box = *on;
  boxes.erase(on);
  for (const FlatPoint& way : WaysBeside(box, boxes, body, kRoomBeside)) {
    const float x = hips[0] + way[0], z = hips[2] + way[1];
    float beside = 0;
    if (!GroundBelow(ped, x, ground + kSameLevel + kLooksUp, z, &beside) || std::fabs(beside - ground) > kSameLevel) continue;
    // Nothing that stands there is between.
    const float from[3] = {hips[0], ground + kOverTheKerb, hips[2]}, to[3] = {x, beside + kOverTheKerb, z};
    float hit[3] = {};
    if (game::Probe(from, to, hit, ped, game::kProbeFixed)) continue;
    by[0] = way[0];
    by[1] = beside + kHipsOverGround - hips[1];
    by[2] = way[1];
    return true;
  }
  return false;
}

void Keep(Kept* kept, const float by[3], bool rests_there) {
  auto file = std::make_shared<BodyFile>();
  file->tracks.emplace_back();
  BodyWriter writer(&file->tracks.front());
  // The game had them stand on for a while before they fell: that is no part of it.
  const auto falls = std::find_if(kept->samples.begin(), kept->samples.end() - 1, [&](const Sample& one) { return one.seconds >= kept->rest.began(); });
  kept->samples.erase(kept->samples.begin(), falls);
  const double from = kept->samples.front().seconds;
  for (Sample& sample : kept->samples) sample.seconds -= from;
  const double last = kept->samples.back().seconds;
  for (const Sample& sample : kept->samples) {
    const double part = last > 0 ? sample.seconds / last : 1.0;
    BodyBone body;
    std::copy(sample.place, sample.place + 3, body.place);
    for (int i = 0; i < 3; ++i) body.place[i] += by[i] * static_cast<float>(part * part * (3 - 2 * part));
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
  const std::string leans = kept->leans.Text();
  log::Line("guns: the fall of actor %d is kept: %.2f s, %zu samples%s%s%s", kept->of.item, kept->fall.last, writer.samples(),
            !rests_there                 ? ", left as it rests: there is no free place beside what holds it up"
            : by[0] != 0 || by[2] != 0 ? ", put beside the vehicle it lay on"
            : by[1] != 0               ? ", brought down onto the ground"
                                       : "",
            leans.empty() ? "" : "; ", leans.c_str());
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
  float hips[3] = {}, head[3] = {};
  if (!(kept.ped == ped) || !body_rig::Still(kept.rig) || !game::Where(ped, sample.place, &sample.heading) || !body_rig::Posed(kept.rig, &sample.bones) ||
      !bones::CameraPoint(ped, kHips, hips) || !bones::Place(ped, "skel_head", head)) {
    kept.ped = {};
    kept.samples.clear();
    return false;
  }
  // What the falling ped leans is its body's: the film puts it upright.
  if (float turn[3] = {}; game::Turn(ped, turn)) {
    LeanCheck check;
    const bool folds = body_rig::FoldLean(kept.rig, sample.place, sample.heading, turn, game::Limp(ped), &sample.bones, &check);
    kept.leans.Add(folds, check);
  }
  if (kept.samples.empty()) sample.seconds = 0;
  const bool rests = kept.rest.Add(sample.seconds, hips, head);
  kept.samples.push_back(std::move(sample));
  if (rests) {
    float by[3] = {};
    const bool rests_there = OntoTheGround(ped, hips, by);
    Keep(&kept, by, rests_there);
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
