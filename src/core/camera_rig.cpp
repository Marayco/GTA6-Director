#include "core/camera_rig.h"
#include "core/performance.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "core/camera_path.h"
#include "core/camera_track.h"
#include "core/ride.h"

namespace gta6d {
namespace {

constexpr float kTwoPi = 6.28318530718f;

// The same turn, between -pi and pi.
float Wrapped(float radians) { return static_cast<float>(std::remainder(static_cast<double>(radians), kTwoPi)); }

float Pitched(float radians) { return std::clamp(radians, -kRigPitchLimit, kRigPitchLimit); }

// `v` turned about the up axis by a heading: a soldier at heading h looks along (-sin h, 0, -cos h),
// which is (0, 0, -1) turned so.
void Turned(const float v[3], float heading, float out[3]) {
  const float c = std::cos(heading), s = std::sin(heading);
  out[0] = v[0] * c + v[2] * s;
  out[1] = v[1];
  out[2] = -v[0] * s + v[2] * c;
}

// The aim from `from` at `to`; false when they are too near for one.
bool AimAt(const float from[3], const float to[3], float* yaw, float* pitch) {
  const float dx = to[0] - from[0], dy = to[1] - from[1], dz = to[2] - from[2];
  const float length = std::sqrt(dx * dx + dy * dy + dz * dz);
  if (!(length >= kNearestWatch)) return false;
  *yaw = std::atan2(-dx, -dz);
  *pitch = std::asin(std::clamp(dy / length, -1.0f, 1.0f));
  return true;
}

void ChestOf(const Placement& place, float out[3]) {
  out[0] = place.position[0];
  out[1] = place.position[1] + kChestHeight;
  out[2] = place.position[2];
}

// Where the subject is for a key: where it was set, or where the film has him at its time.
bool KeyPlace(const CameraView& view, int frame, const SubjectPlan& subject, Placement* out) {
  if (view.anchored) {
    for (int i = 0; i < 3; ++i) out->position[i] = view.anchor[i];
    out->heading = view.anchor_heading;
    return true;
  }
  if (!subject) return false;
  const SubjectAt at = subject(frame);
  if (!at.known) return false;
  *out = at.place;
  return true;
}

// A key in the rig's terms. Watch: where it is, and how far its aim is off his chest. Follow: where
// it is from him and how it looks against his facing, in his terms. Eyes: how it looks against his
// facing. Pitch (but for Watch), roll and lens as they are.
FlyPose InRigTerms(CameraRig rig, const CameraView& view, const Placement& at) {
  FlyPose pose = PoseOf(view);
  switch (rig) {
    case CameraRig::Watch: {
      float chest[3], yaw = 0, pitch = 0;
      ChestOf(at, chest);
      if (AimAt(view.position, chest, &yaw, &pitch)) {
        pose.yaw = Wrapped(view.yaw - yaw);
        pose.pitch = view.pitch - pitch;
      } else {
        pose.yaw = 0;
        pose.pitch = 0;
      }
      break;
    }
    case CameraRig::Follow: {
      const float away[3] = {view.position[0] - at.position[0], view.position[1] - at.position[1],
                             view.position[2] - at.position[2]};
      Turned(away, -at.heading, pose.position);
      pose.yaw = Wrapped(view.yaw - at.heading);
      break;
    }
    case CameraRig::Track: {
      for (int i = 0; i < 3; ++i) pose.position[i] = view.position[i] - at.position[i];
      break;
    }
    case CameraRig::Orbit: {
      float chest[3];
      ChestOf(at, chest);
      const float dx = view.position[0] - chest[0];
      const float dy = view.position[1] - chest[1];
      const float dz = view.position[2] - chest[2];
      pose.position[0] = std::max(0.5f, std::hypot(dx, dz));
      pose.position[1] = dy;
      pose.position[2] = std::atan2(dx, dz);
      pose.yaw = 0;
      pose.pitch = 0;
      break;
    }
    case CameraRig::Eyes:
      pose.yaw = Wrapped(view.yaw - at.heading);
      break;
    case CameraRig::Own:
      break;
  }
  return pose;
}

const Item* ItemIn(const Shot& shot, int id) {
  if (id == 0) return nullptr;
  for (const Item& item : shot.items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

// Someone in a seat of a vehicle that is at `at`: half a metre to their side of its middle, each row 0.9 m further back, and
// sitting, so that their chest and eyes are lower than of one who stands there.
SubjectAt InSeat(SubjectAt at, int seat) {
  constexpr float kAside = 0.4f, kRow = 0.9f, kSits = 0.3f;
  const float side = seat % 2 == 0 ? -kAside : kAside;
  const float back = kRow * static_cast<float>(std::max(0, seat) / 2);
  const float c = std::cos(at.place.heading), s = std::sin(at.place.heading);
  at.place.position[0] += side * c + back * s;
  at.place.position[1] -= kSits;
  at.place.position[2] += -side * s + back * c;
  return at;
}

double SceneAtFreezes(const std::vector<std::pair<int, int>>& freezes, double frame) {
  double scene = frame;
  for (const auto& [start, end] : freezes) {
    if (frame <= start) break;
    scene -= std::min(frame, static_cast<double>(end)) - start;
  }
  return scene;
}

// Lightweight snapshot of a vehicle's positioning fields (avoids copying drives, parts, cues, etc. every frame).
struct PlannedVehicleData {
  int id = 0;
  float position[3] = {0, 0, 0};
  float heading_rad = 0;
  bool marked = false;
  bool faced = false;
};

PlannedVehicleData VehicleDataOf(const Item& vehicle) {
  PlannedVehicleData data;
  data.id = vehicle.id;
  for (int i = 0; i < 3; ++i) data.position[i] = vehicle.position[i];
  data.heading_rad = MarkHeading(vehicle);
  data.marked = vehicle.marked;
  data.faced = vehicle.faced;
  return data;
}

SubjectAt PlannedVehicle(const PlannedVehicleData& vehicle, double time, const PlanSource& source) {
  SubjectAt out;
  Placement place;
  if (source.vehicle_at && source.vehicle_at(vehicle.id, time, &place)) {
    out.known = true;
    out.planned = true;
    out.place = place;
    return out;
  }
  if (vehicle.marked) {
    out.known = true;
    out.planned = vehicle.faced;
    for (int i = 0; i < 3; ++i) place.position[i] = vehicle.position[i];
    if (vehicle.faced) {
      place.heading = vehicle.heading_rad;
    } else {
      float heading = 0;
      place.heading = source.facing && source.facing(vehicle.id, &heading) ? heading : 0.0f;
    }
    out.place = place;
    return out;
  }
  if (source.unmarked && source.unmarked(vehicle.id, &place)) {
    out.known = true;
    out.planned = false;
    out.place = place;
  }
  return out;
}

// Lightweight snapshot of an actor's positioning fields (omits gun, dress, faces, pose, played, drives, etc.).
struct PlannedActorData {
  int id = 0;
  float position[3] = {0, 0, 0};
  float heading_rad = 0;
  bool marked = false;
  bool faced = false;
  std::vector<Clip> clips;
  std::vector<Walk> walks;
  std::vector<WalkBlock> plan_blocks;   // populated when plan has restart without carries
  bool has_plan_blocks = false;
  std::unique_ptr<Item> carry_item;     // only populated when plan has carrying clips (for SteadyAt)
  std::shared_ptr<const ActorPlan> plan;
};

Walk TrimWalkForPlan(const Walk& walk) {
  Walk slim;
  slim.start = walk.start;
  slim.gait = walk.gait;
  slim.gait_keys = walk.gait_keys;
  slim.points = walk.points;
  slim.curve = walk.curve;
  slim.pace = walk.pace;
  slim.take = walk.take;
  slim.apart = walk.apart;
  slim.apart_place = walk.apart_place;
  slim.apart_heading = walk.apart_heading;
  return slim;
}

const Clip* DeathAtLists(const std::vector<Clip>& clips, const std::vector<Walk>& walks, double frame) {
  const Clip* last = nullptr;
  for (const Clip& clip : clips) {
    if (clip.moment < 0 && clip.start <= frame && (!last || last->start <= clip.start)) last = &clip;
  }
  if (!last || !DeathClip(*last) || last->reverse || last->hold) return nullptr;
  for (const Walk& walk : walks) {
    if (walk.start > last->start && walk.start <= frame) return nullptr;
  }
  return last;
}

SubjectAt PlannedActor(const PlannedActorData& actor, double time, const PlanSource& source) {
  SubjectAt out;
  const int fps = std::max(1, source.fps);
  if (!actor.marked) {
    Placement there;
    if (!source.unmarked || !source.unmarked(actor.id, &there)) return out;
    out.known = true;
    out.planned = false;
    out.place = there;
    return out;
  }
  out.known = true;
  out.planned = true;
  Placement place;
  for (int i = 0; i < 3; ++i) place.position[i] = actor.position[i];
  if (actor.faced) {
    place.heading = actor.heading_rad;
  } else {
    float heading = 0;
    place.heading = source.facing && source.facing(actor.id, &heading) ? heading : 0.0f;
    out.planned = false;
  }
  const std::vector<Clip>& clips = actor.carry_item ? actor.carry_item->clips : actor.clips;
  const std::vector<Walk>& walks = actor.carry_item ? actor.carry_item->walks : actor.walks;
  const Clip* death = DeathAtLists(clips, walks, time);
  const double stand_time = death ? death->start : time;
  const std::shared_ptr<const ActorPlan>& plan = actor.plan ? actor.plan : source.plan;
  if (actor.carry_item && plan && actor.faced) {
    const Stand stand = SteadyAt(*actor.carry_item, *plan, stand_time, fps, source.gaits);
    for (size_t i = 0; i < 3; ++i) place.position[i] = stand.position[i];
    place.heading = stand.heading;
  } else if (actor.has_plan_blocks && plan && actor.faced) {
    const WalkPoint mark{actor.position[0], actor.position[1], actor.position[2]};
    const Stand stand = StandAmong(actor.plan_blocks, walks, mark, place.heading, stand_time, fps, source.gaits, &plan->restart);
    for (size_t i = 0; i < 3; ++i) place.position[i] = stand.position[i];
    place.heading = stand.heading;
  } else if (!walks.empty()) {
    const WalkPoint mark{actor.position[0], actor.position[1], actor.position[2]};
    const Stand stand = StandAt(walks, mark, place.heading, stand_time, fps, source.gaits);
    for (int i = 0; i < 3; ++i) place.position[i] = stand.position[i];
    place.heading = stand.heading;
  }
  if (death && source.blast) source.blast(*death, time, place.position);
  if (death && source.travel_of && death->label.find("Explosion") != std::string::npos) {
    place.position[1] += FallHeight(source.travel_of(death->label), *death, time, fps);
  }
  if (source.travel_of && !clips.empty()) {
    place = Moved(place, TravelAlong(clips, time, fps, source.travel_of));
  }
  if (source.carried && source.carried(actor.id, &place)) out.planned = false;
  out.place = place;
  return out;
}

}  // namespace

const char* CameraRigName(CameraRig rig) {
  switch (rig) {
    case CameraRig::Watch: return "watch";
    case CameraRig::Follow: return "follow";
    case CameraRig::Eyes: return "eyes";
    case CameraRig::Track: return "track";
    case CameraRig::Orbit: return "orbit";
    case CameraRig::Own: break;
  }
  return "own";
}

bool CameraRigFromName(const std::string& name, CameraRig* rig) {
  for (CameraRig each : {CameraRig::Own, CameraRig::Watch, CameraRig::Follow, CameraRig::Eyes, CameraRig::Track, CameraRig::Orbit}) {
    if (name == CameraRigName(each)) {
      if (rig) *rig = each;
      return true;
    }
  }
  if (name == "free") {
    if (rig) *rig = CameraRig::Own;
    return true;
  }
  if (name == "look") {
    if (rig) *rig = CameraRig::Watch;
    return true;
  }
  if (name == "attach") {
    if (rig) *rig = CameraRig::Follow;
    return true;
  }
  if (name == "pov") {
    if (rig) *rig = CameraRig::Eyes;
    return true;
  }
  return false;
}

bool RigsSubject(const Item& camera) {
  return camera.kind == ItemKind::Camera && camera.rig != CameraRig::Own && camera.subject != 0;
}

SubjectAt PlannedSubject(const Item& actor, double time, const PlanSource& source) {
  SubjectAt out;
  if (actor.kind == ItemKind::Vehicle) {
    Placement place;
    if (source.vehicle_at && source.vehicle_at(actor.id, time, &place)) {
      out.known = true;
      out.planned = true;
      out.place = place;
      return out;
    }
    if (actor.marked) {
      out.known = true;
      out.planned = actor.faced;
      for (int i = 0; i < 3; ++i) place.position[i] = actor.position[i];
      if (actor.faced) {
        place.heading = MarkHeading(actor);
      } else {
        float heading = 0;
        place.heading = source.facing && source.facing(actor.id, &heading) ? heading : 0.0f;
      }
      out.place = place;
      return out;
    }
    if (source.unmarked && source.unmarked(actor.id, &place)) {
      out.known = true;
      out.planned = false;
      out.place = place;
    }
    return out;
  }
  if (actor.kind != ItemKind::Actor) return out;
  const int fps = std::max(1, source.fps);
  if (!actor.marked) {
    // Nothing of the film places him: wherever the host says he is.
    Placement there;
    if (!source.unmarked || !source.unmarked(actor.id, &there)) return out;
    out.known = true;
    out.planned = false;
    out.place = there;
    return out;
  }
  out.known = true;
  out.planned = true;
  Placement place;
  for (int i = 0; i < 3; ++i) place.position[i] = actor.position[i];
  if (actor.faced) {
    place.heading = MarkHeading(actor);
  } else {
    float heading = 0;
    place.heading = source.facing && source.facing(actor.id, &heading) ? heading : 0.0f;
    out.planned = false;
  }
  const Clip* death = DeathAt(actor, time);
  const std::shared_ptr<const ActorPlan> plan = source.plan ? source.plan : source.plan_for ? source.plan_for(actor) : nullptr;
  if (plan && actor.faced && (plan->restart.frame >= 0 || !plan->carries.empty())) {
    const Stand stand = SteadyAt(actor, *plan, death ? death->start : time, fps, source.gaits);
    for (size_t i = 0; i < 3; ++i) place.position[i] = stand.position[i];
    place.heading = stand.heading;
  } else if (!actor.walks.empty()) {
    const Stand stand = StandAt(actor.walks, MarkOf(actor), place.heading, death ? death->start : time, fps, source.gaits);
    for (int i = 0; i < 3; ++i) place.position[i] = stand.position[i];
    place.heading = stand.heading;
  }
  if (death && source.blast) source.blast(*death, time, place.position);
  if (death && source.travel_of && death->label.find("Explosion") != std::string::npos)
    place.position[1] += FallHeight(source.travel_of(death->label), *death, time, fps);
  if (source.travel_of && !actor.clips.empty()) {
    place = Moved(place, TravelAlong(actor.clips, time, fps, source.travel_of));
  }
  if (source.carried && source.carried(actor.id, &place)) out.planned = false;
  out.place = place;
  return out;
}

SubjectPlan PlanOf(const Shot& shot, int subject, const PlanSource& source) {
  const Item* item = ItemIn(shot, subject);
  if (!item || (item->kind != ItemKind::Actor && item->kind != ItemKind::Vehicle)) return {};
  std::vector<std::pair<int, int>> freezes(shot.freezes.begin(), shot.freezes.end());
  PlanSource own = source;
  if (item->kind == ItemKind::Vehicle) {
    const PlannedVehicleData vehicle = VehicleDataOf(*item);
    return [vehicle, source = std::move(own), freezes = std::move(freezes)](double time) {
      return PlannedVehicle(vehicle, SceneAtFreezes(freezes, time), source);
    };
  }
  const int fps = std::max(1, own.fps);
  if (!own.plan && own.plan_for) own.plan = own.plan_for(*item);
  std::vector<std::pair<Ride, PlannedVehicleData>> seats;
  for (const Ride& ride : RidesOf(*item)) {
    const Item* vehicle = ItemIn(shot, ride.vehicle);
    if (vehicle && vehicle->kind == ItemKind::Vehicle) seats.emplace_back(ride, VehicleDataOf(*vehicle));
  }
  auto actor = std::make_shared<PlannedActorData>();
  actor->id = item->id;
  for (int i = 0; i < 3; ++i) actor->position[i] = item->position[i];
  actor->heading_rad = MarkHeading(*item);
  actor->marked = item->marked;
  actor->faced = item->faced;
  if (item->marked) {
    std::vector<Walk> trimmed_walks;
    trimmed_walks.reserve(item->walks.size());
    for (const Walk& walk : item->walks) trimmed_walks.push_back(TrimWalkForPlan(walk));
    const bool use_steady = own.plan && item->faced && (own.plan->restart.frame >= 0 || !own.plan->carries.empty());
    if (use_steady && !own.plan->carries.empty()) {
      actor->carry_item = std::make_unique<Item>();
      actor->carry_item->id = item->id;
      actor->carry_item->kind = ItemKind::Actor;
      actor->carry_item->marked = item->marked;
      actor->carry_item->faced = item->faced;
      for (int i = 0; i < 3; ++i) actor->carry_item->position[i] = item->position[i];
      actor->carry_item->heading = item->heading;
      actor->carry_item->clips = item->clips;
      actor->carry_item->walks = std::move(trimmed_walks);
      actor->plan = std::make_shared<const ActorPlan>(PlanOfACopy(*own.plan, *item, *actor->carry_item, fps));
    } else {
      actor->clips = item->clips;
      actor->walks = std::move(trimmed_walks);
      if (use_steady) {
        actor->plan = own.plan;
        actor->plan_blocks = BlocksByPlan(*item, *own.plan, fps, own.gaits);
        actor->has_plan_blocks = true;
      }
    }
  }
  own.plan.reset();
  own.plan_for = {};
  return [actor = std::move(actor), source = std::move(own), freezes = std::move(freezes),
          seats = std::move(seats)](double time) {
    const double at = SceneAtFreezes(freezes, time);
    for (const auto& [ride, vehicle] : seats) {
      if (at < ride.from || (ride.until >= 0 && at >= ride.until)) continue;
      SubjectAt seated = PlannedVehicle(vehicle, at, source);
      if (seated.known) return InSeat(seated, ride.seat);
    }
    return PlannedActor(*actor, at, source);
  };
}

const Item* RigSubject(const Shot& shot, const Item& camera) {
  if (!RigsSubject(camera)) return nullptr;
  const Item* item = ItemIn(shot, camera.subject);
  return item && (item->kind == ItemKind::Actor || item->kind == ItemKind::Vehicle) ? item : nullptr;
}

bool CameraViewAt(const Item& camera, double time, int fps, const SubjectPlan& subject, CameraView* out) {
  if (camera.kind != ItemKind::Camera) return false;
  const int rate = std::max(1, fps);
  const float seconds = static_cast<float>(time / rate);
  const CameraPath own = PathOf(camera, fps);
  FlyPose own_pose;
  float own_fov = 55.0f;
  const bool has_own = own.Sample(seconds, &own_pose, &own_fov);
  const auto own_view = [&]() {
    if (!has_own) return false;
    if (out) *out = ViewOf(own_pose, own_fov);
    return true;
  };

  SubjectAt at;
  if (IsPlayerView(camera) || !RigsSubject(camera) || !subject || !(at = subject(time)).known) return own_view();

  // The keys in the rig's terms, flown as a path of their own.
  CameraPath path;
  const size_t count = std::min(camera.keys.size(), camera.views.size());
  float prev_theta = 0.0f;
  for (size_t i = 0; i < count; ++i) {
    Placement key_at;
    if (!KeyPlace(camera.views[i], camera.keys[i], subject, &key_at)) return own_view();
    const float key_time = static_cast<float>(camera.keys[i]) / static_cast<float>(rate);
    FlyPose terms = InRigTerms(camera.rig, camera.views[i], key_at);
    if (camera.rig == CameraRig::Orbit) {
      if (i > 0) terms.position[2] = prev_theta + Wrapped(terms.position[2] - prev_theta);
      prev_theta = terms.position[2];
    }
    path.Set(key_time, terms, camera.views[i].fov, camera.views[i].ease);
    BendKey(camera.views[i], camera.rig, key_time, fps, &path);
  }
  FlyPose rig;
  float fov = 55.0f;
  if (!path.Sample(seconds, &rig, &fov)) {
    if (camera.rig == CameraRig::Eyes) {
      rig = FlyPose();   // straight ahead of him, level
      rig.yaw = 0;
      rig.pitch = 0;
      rig.roll = 0;
    } else if (camera.has_rig_view) {
      Placement base_at;
      if (!KeyPlace(camera.rig_view, static_cast<int>(std::lround(camera.rig_frame)), subject, &base_at)) {
        base_at = at.place;
      }
      rig = InRigTerms(camera.rig, camera.rig_view, base_at);
      if (camera.rig == CameraRig::Watch) {
        rig.yaw = 0;
        rig.pitch = 0;
      }
      fov = camera.rig_view.fov;
    } else {
      return false;
    }
  }

  CameraView view;
  view.fov = fov;
  view.roll = rig.roll;
  const Placement& place = at.place;
  switch (camera.rig) {
    case CameraRig::Watch: {
      for (int i = 0; i < 3; ++i) view.position[i] = rig.position[i];
      float chest[3], yaw = 0, pitch = 0;
      ChestOf(place, chest);
      if (AimAt(view.position, chest, &yaw, &pitch)) {
        view.yaw = yaw + rig.yaw;
        view.pitch = Pitched(pitch + rig.pitch);
      } else {
        view.yaw = has_own ? own_pose.yaw : rig.yaw;
        view.pitch = has_own ? own_pose.pitch : rig.pitch;
      }
      break;
    }
    case CameraRig::Follow: {
      float from[3];
      Turned(rig.position, place.heading, from);
      for (int i = 0; i < 3; ++i) view.position[i] = place.position[i] + from[i];
      view.yaw = place.heading + rig.yaw;
      view.pitch = Pitched(rig.pitch);
      break;
    }
    case CameraRig::Track: {
      for (int i = 0; i < 3; ++i) view.position[i] = place.position[i] + rig.position[i];
      view.yaw = rig.yaw;
      view.pitch = Pitched(rig.pitch);
      break;
    }
    case CameraRig::Orbit: {
      float chest[3];
      ChestOf(place, chest);
      const float radius = std::max(0.5f, rig.position[0]);
      const float height = rig.position[1];
      const float ref_seconds = camera.keys.empty() ? static_cast<float>(camera.rig_frame / rate)
                                                    : static_cast<float>(camera.keys.front()) / static_cast<float>(rate);
      const float omega = camera.orbit_speed * (kTwoPi / 360.0f);
      const float theta = rig.position[2] + omega * (seconds - ref_seconds);
      view.position[0] = chest[0] + radius * std::sin(theta);
      view.position[1] = chest[1] + height;
      view.position[2] = chest[2] + radius * std::cos(theta);
      float yaw = 0, pitch = 0;
      if (AimAt(view.position, chest, &yaw, &pitch)) {
        view.yaw = yaw;
        view.pitch = Pitched(pitch);
      } else {
        view.yaw = has_own ? own_pose.yaw : 0.0f;
        view.pitch = has_own ? own_pose.pitch : 0.0f;
      }
      break;
    }
    case CameraRig::Eyes: {
      view.position[0] = place.position[0] - std::sin(place.heading) * kEyeAhead;
      view.position[1] = place.position[1] + kEyeHeight;
      view.position[2] = place.position[2] - std::cos(place.heading) * kEyeAhead;
      view.yaw = place.heading + rig.yaw;
      view.pitch = Pitched(rig.pitch);
      break;
    }
    case CameraRig::Own:
      return own_view();
  }
  // The turn nearest the one its own path has: at a key, the key's own numbers.
  if (has_own) view.yaw = own_pose.yaw + Wrapped(view.yaw - own_pose.yaw);
  if (out) *out = view;
  return true;
}

CameraView AnchoredView(const Item& camera, const CameraView& seen, double time, const SubjectPlan& subject) {
  CameraView view = seen;
  view.anchored = false;
  if (camera.kind != ItemKind::Camera || camera.subject == 0 || !subject) return view;
  const SubjectAt at = subject(time);
  if (!at.known) return view;
  view.anchored = true;
  for (int i = 0; i < 3; ++i) view.anchor[i] = at.place.position[i];
  view.anchor_heading = at.place.heading;
  return view;
}

CameraView PrepareRigView(CameraRig rig, const CameraView& seen, double time, const SubjectPlan& subject) {
  CameraView view = seen;
  view.anchored = false;
  if (rig == CameraRig::Own || !subject) return view;
  const SubjectAt at = subject(time);
  if (!at.known) return view;
  float chest[3];
  ChestOf(at.place, chest);
  if (rig == CameraRig::Orbit) {
    const float dx = view.position[0] - chest[0];
    const float dz = view.position[2] - chest[2];
    const float r = std::hypot(dx, dz);
    if (r < 1.5f) {
      const float dir_x = r > 1e-3f ? dx / r : std::sin(at.place.heading);
      const float dir_z = r > 1e-3f ? dz / r : std::cos(at.place.heading);
      view.position[0] = chest[0] + dir_x * 6.0f;
      view.position[1] = chest[1] + 1.5f;
      view.position[2] = chest[2] + dir_z * 6.0f;
    }
  }
  if (rig == CameraRig::Watch || rig == CameraRig::Orbit) {
    float aim_yaw = 0, aim_pitch = 0;
    if (AimAt(view.position, chest, &aim_yaw, &aim_pitch)) {
      view.yaw = aim_yaw;
      view.pitch = Pitched(aim_pitch);
    }
  }
  view.anchored = true;
  for (int i = 0; i < 3; ++i) view.anchor[i] = at.place.position[i];
  view.anchor_heading = at.place.heading;
  return view;
}

bool SetCameraRig(Document* doc, int camera_id, CameraRig rig, int subject, const PlanSource& source,
                  const CameraView* current_view, double current_time) {
  if (!doc) return false;
  const Shot& shot = doc->shot();
  const Item* camera = ItemIn(shot, camera_id);
  if (!camera || camera->kind != ItemKind::Camera) return false;
  const Item* actor = ItemIn(shot, subject);
  if (subject != 0 && (!actor || (actor->kind != ItemKind::Actor && actor->kind != ItemKind::Vehicle))) return false;
  if (rig != CameraRig::Own && subject == 0) return false;
  const bool need_rig_view = rig != CameraRig::Own && rig != CameraRig::Eyes && subject != 0 && current_view != nullptr &&
                             camera->keys.empty();
  if (camera->rig == rig && camera->subject == subject && !(need_rig_view && !camera->has_rig_view)) return false;
  // Another actor: each key is marked with where the film has him at it, so it keeps the framing it
  // has now.
  const bool anew = subject != 0 && subject != camera->subject;
  std::vector<CameraView> views = camera->views;
  SubjectPlan plan;
  if (anew || need_rig_view) plan = PlanOf(shot, subject, source);
  if (anew) {
    Item marked;
    marked.kind = ItemKind::Camera;
    marked.subject = subject;
    const size_t count = std::min(camera->keys.size(), views.size());
    for (size_t i = 0; i < count; ++i) views[i] = AnchoredView(marked, views[i], camera->keys[i], plan);
  }
  const std::string name = actor ? actor->name : std::string();
  const std::string label = rig == CameraRig::Watch    ? "Look at " + name
                            : rig == CameraRig::Follow ? "Attach to " + name
                            : rig == CameraRig::Track  ? "Follow " + name
                            : rig == CameraRig::Orbit  ? "Orbit " + name
                            : rig == CameraRig::Eyes   ? "POV of " + name
                                                       : std::string("Free camera");
  Item* edit = doc->EditItem(camera_id, label);
  if (!edit) return false;
  edit->rig = rig;
  edit->subject = subject;
  if (anew) edit->views = views;
  if (need_rig_view) {
    edit->rig_view = PrepareRigView(rig, *current_view, current_time, plan);
    edit->has_rig_view = true;
    edit->rig_frame = current_time;
  } else if (rig == CameraRig::Own && subject == 0) {
    edit->has_rig_view = false;
  }
  return true;
}

std::string RigCaption(CameraRig rig, const std::string& actor) {
  switch (rig) {
    case CameraRig::Watch: return "watches " + actor;
    case CameraRig::Follow: return "rides " + actor;
    case CameraRig::Track: return "follows " + actor;
    case CameraRig::Orbit: return "orbits " + actor;
    case CameraRig::Eyes: return "eyes of " + actor;
    case CameraRig::Own: break;
  }
  return {};
}

}  // namespace gta6d
