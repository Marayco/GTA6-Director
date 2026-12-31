#include "core/door_pieces.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gta6d {
namespace {

constexpr float kFalls = 9.81f;
constexpr float kSlowest = 5.0f, kFastest = 15.0f;   // metres a second
constexpr float kKeeps = 0.5f;                       // of its pace as it comes down
constexpr float kDrags = 7.0f;                       // metres a second, each second it slides
constexpr float kBreaksTheFront = 6.0f;              // metres a second of what hits it
constexpr float kOutOfSight = 30.0f;                 // metres below
constexpr float kDegree = 3.14159265358979323846f / 180.0f;
constexpr float kPadLength = 0.25f;                  // metres clear of vehicle front/back bumper
constexpr float kPadWidth = 0.22f;                   // metres clear of vehicle sides
constexpr float kPadHeight = 0.20f;                  // metres clear above vehicle roof
constexpr double kSimSeconds = 3.0;
constexpr double kSimRate = 120.0;

float WrapDegrees(float deg) {
  deg = std::remainder(deg, 360.0f);
  return deg;
}

float LerpAngle(float a, float b, float u) {
  const float delta = std::remainder(b - a, 360.0f);
  return a + delta * u;
}

float LerpRadians(float a, float b, float u) {
  constexpr float kTwoPi = 6.28318530717958647692f;
  const float delta = std::remainder(b - a, kTwoPi);
  return a + delta * u;
}

// Interpolates the vehicle's ground position, heading and horizontal velocity at `frame`.
bool VehiclePoseAt(const HitVehicle& hit, double frame, int fps, float pos[3], float* heading, float vel[2]) {
  if (hit.empty()) return false;
  const double rate_fps = std::max(1, fps);
  const double s = (frame - hit.from) / rate_fps * hit.rate;
  const size_t n = hit.samples.size();
  if (n == 1) {
    std::copy_n(hit.samples[0].position, 3, pos);
    *heading = hit.samples[0].heading;
    vel[0] = vel[1] = 0;
    return true;
  }
  const double clamped = std::clamp(s, 0.0, static_cast<double>(n - 1));
  size_t i = static_cast<size_t>(std::floor(clamped));
  if (i + 1 >= n) i = n - 2;
  const float u = static_cast<float>(clamped - static_cast<double>(i));
  const HitVehicle::Sample &a = hit.samples[i], &b = hit.samples[i + 1];
  for (int c = 0; c < 3; ++c) pos[c] = a.position[c] + (b.position[c] - a.position[c]) * u;
  *heading = LerpRadians(a.heading, b.heading, u);
  const double dt = 1.0 / hit.rate;
  vel[0] = static_cast<float>((b.position[0] - a.position[0]) / dt);
  vel[1] = static_cast<float>((b.position[2] - a.position[2]) / dt);
  // Ignore huge cutscene teleports when estimating impact speed; OBB pushout still keeps geometry outside.
  const float spd = std::hypot(vel[0], vel[1]);
  if (spd > 24.0f) {
    vel[0] *= 24.0f / spd;
    vel[1] *= 24.0f / spd;
  }
  return true;
}

float PeakVehicleSpeed(const HitVehicle& hit, double from_frame, int fps, const float way[2]) {
  if (hit.empty()) return 0;
  float best = 0;
  for (int k = 0; k <= 30; ++k) {
    float pos[3] = {}, vel[2] = {}, hdg = 0;
    if (!VehiclePoseAt(hit, from_frame + static_cast<double>(k) * (std::max(1, fps) / 60.0), fps, pos, &hdg, vel)) continue;
    const float along = vel[0] * way[0] + vel[1] * way[1];
    if (along > best && along < 24.0f) best = along;
  }
  return best;
}

// Tests all 8 box corners, the center, and the 12 edge midpoints against the vehicle's padded 3D OBB and pushes `pos` clear.
void PushClearOfVehicle(const PropBox& box, float pos[3], float vel[3], float heading, const float tilt[2],
                        const HitVehicle& hit, double frame, int fps, const float way[2], float prefer_side,
                        bool allow_side_escape) {
  float vpos[3] = {}, vvel[2] = {}, vhdg = 0;
  if (!VehiclePoseAt(hit, frame, fps, vpos, &vhdg, vvel)) return;
  const float vfwd[2] = {-std::sin(vhdg), -std::cos(vhdg)};
  const float vrgt[2] = {std::cos(vhdg), -std::sin(vhdg)};
  const float along_sign = (way[0] * vfwd[0] + way[1] * vfwd[1]) >= 0.0f ? 1.0f : -1.0f;
  const float lead_dir[2] = {vfwd[0] * along_sign, vfwd[1] * along_sign};
  const float hl = hit.size.length * 0.5f + kPadLength;
  const float hw = hit.size.width * 0.5f + kPadWidth;
  const float htop = vpos[1] + hit.height + kPadHeight;

  constexpr int kEdges[12][2] = {
      {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7},
  };

  for (int iter = 0; iter < 4; ++iter) {
    float corners[8][3] = {};
    PropCorners(box, pos, heading, tilt, corners);
    float center[3] = {};
    for (int i = 0; i < 8; ++i) {
      for (int c = 0; c < 3; ++c) center[c] += corners[i][c] * 0.125f;
    }
    const float v_center = (center[0] - vpos[0]) * vrgt[0] + (center[2] - vpos[2]) * vrgt[1];
    const float side_sign = std::fabs(v_center) > 0.12f ? (v_center >= 0.0f ? 1.0f : -1.0f) : prefer_side;

    bool penetrated = false;
    float max_ahead = 0, max_side = 0;
    float min_pen_y = 1e9f;
    const auto check = [&](const float pt[3]) {
      if (pt[1] >= htop) return;
      const float dx = pt[0] - vpos[0], dz = pt[2] - vpos[2];
      const float u = dx * vfwd[0] + dz * vfwd[1];
      const float v = dx * vrgt[0] + dz * vrgt[1];
      if (std::fabs(u) >= hl || std::fabs(v) >= hw) return;
      penetrated = true;
      min_pen_y = std::min(min_pen_y, pt[1]);
      const float need_ahead = std::max(0.0f, hl - u * along_sign);
      const float need_side = std::max(0.0f, hw - v * side_sign);
      max_ahead = std::max(max_ahead, need_ahead);
      max_side = std::max(max_side, need_side);
    };
    for (int i = 0; i < 8; ++i) check(corners[i]);
    check(center);
    for (const auto& edge : kEdges) {
      const float mid[3] = {0.5f * (corners[edge[0]][0] + corners[edge[1]][0]),
                            0.5f * (corners[edge[0]][1] + corners[edge[1]][1]),
                            0.5f * (corners[edge[0]][2] + corners[edge[1]][2])};
      check(mid);
    }
    if (!penetrated) break;

    // Pieces dropping onto the vehicle roof from above (e.g. broken upper transom glass) bounce and deflect off the roof
    // instead of teleporting laterally through the upper hull corner.
    if (min_pen_y >= vpos[1] + hit.height - 0.15f) {
      pos[1] += (htop - min_pen_y) + 0.02f;
      if (vel[1] < 1.2f) vel[1] = std::max(1.2f, -vel[1] * 0.35f);
      const float cur_v = vel[0] * vrgt[0] * side_sign + vel[2] * vrgt[1] * side_sign;
      if (cur_v < 2.2f) {
        vel[0] += vrgt[0] * side_sign * (2.2f - cur_v);
        vel[2] += vrgt[1] * side_sign * (2.2f - cur_v);
      }
      continue;
    }

    const bool use_side = allow_side_escape && (v_center * side_sign > hw * 0.35f) && (max_side <= max_ahead * 1.45f);
    if (use_side) {
      const float shift = max_side + 0.03f;
      pos[0] += vrgt[0] * side_sign * shift;
      pos[2] += vrgt[1] * side_sign * shift;
      const float cur_v = vel[0] * vrgt[0] * side_sign + vel[2] * vrgt[1] * side_sign;
      const float veh_v = vvel[0] * vrgt[0] * side_sign + vvel[1] * vrgt[1] * side_sign;
      const float want_v = std::max(veh_v + 3.0f, 3.0f);
      if (cur_v < want_v) {
        vel[0] += vrgt[0] * side_sign * (want_v - cur_v);
        vel[2] += vrgt[1] * side_sign * (want_v - cur_v);
      }
    } else {
      const float shift = max_ahead + 0.03f;
      pos[0] += lead_dir[0] * shift;
      pos[2] += lead_dir[1] * shift;
      const float cur_v = vel[0] * lead_dir[0] + vel[2] * lead_dir[1];
      const float veh_v = vvel[0] * lead_dir[0] + vvel[1] * lead_dir[1];
      const float want_v = std::max(veh_v + 3.0f, 6.0f);
      if (cur_v < want_v) {
        vel[0] += lead_dir[0] * (want_v - cur_v);
        vel[2] += lead_dir[1] * (want_v - cur_v);
      }
    }
  }
}

float HashPart(int which, uint32_t salt) {
  uint32_t h = static_cast<uint32_t>(which) * 2654435761u + salt * 40503u + 977u;
  h ^= h >> 15;
  h *= 2246822519u;
  h ^= h >> 13;
  h *= 3266489917u;
  h ^= h >> 16;
  return static_cast<float>(h & 0xffffu) / 65535.0f;
}

}  // namespace

HitVehicle SampleHitVehicle(const Shot& shot, int vehicle, double from, int fps, double seconds, double rate) {
  HitVehicle hit;
  if (vehicle == 0 || !(seconds > 0) || !(rate > 0)) return hit;
  const auto found = std::find_if(shot.items.begin(), shot.items.end(), [&](const Item& item) {
    return item.id == vehicle && item.kind == ItemKind::Vehicle && !item.hidden;
  });
  if (found == shot.items.end()) return hit;
  const Item& item = *found;
  hit.size = VehicleSizeOf(item.kit);
  if (!(hit.size.length > 0 && hit.size.width > 0)) return hit;
  hit.from = from;
  hit.rate = rate;
  const double fps_d = std::max(1, fps);
  const int count = static_cast<int>(std::ceil(seconds * rate)) + 1;
  hit.samples.reserve(static_cast<size_t>(count));
  bool any = false;
  HitVehicle::Sample last;
  std::copy_n(item.position, 3, last.position);
  last.heading = item.heading * kDegree;
  for (int i = 0; i < count; ++i) {
    const double frame = from + static_cast<double>(i) / rate * fps_d;
    bool got = false;
    HitVehicle::Sample sample = last;
    for (const Drive& drive : item.drives) {
      if (drive.take.size() < 2) continue;
      const float sec = static_cast<float>((frame - drive.start) / fps_d);
      if (sec < drive.take.front().seconds || sec > drive.take.back().seconds) continue;
      auto after = std::upper_bound(drive.take.begin(), drive.take.end(), sec,
                                    [](float is, const BodyKey& key) { return is < key.seconds; });
      if (after == drive.take.end()) --after;
      if (after == drive.take.begin()) ++after;
      const BodyKey &a = *(after - 1), &b = *after;
      const float span = b.seconds - a.seconds;
      const float u = span > 0 ? std::clamp((sec - a.seconds) / span, 0.0f, 1.0f) : 0.0f;
      for (int c = 0; c < 3; ++c) sample.position[c] = a.place[c] + (b.place[c] - a.place[c]) * u;
      sample.heading = LerpRadians(a.heading, b.heading, u);
      got = true;
      break;
    }
    if (got) {
      any = true;
      last = sample;
    }
    hit.samples.push_back(sample);
  }
  if (!any) hit.samples.clear();
  return hit;
}

DoorLeafNow PiecePath::At(double seconds) const {
  DoorLeafNow now;
  now.wanted = seconds >= -kLeafReady && seconds <= kLeafLies;
  std::copy_n(at, 3, now.position);
  now.heading = heading;
  const double t = seconds - delay;
  if (t < 0 || poses.empty()) {
    now.position[1] -= kOutOfSight;
    return now;
  }
  now.flies = now.wanted;
  const double s = t * rate;
  if (s >= static_cast<double>(poses.size() - 1)) {
    const Pose& last = poses.back();
    std::copy_n(last.position, 3, now.position);
    now.heading = last.heading;
    std::copy_n(last.tilt, 2, now.tilt);
    return now;
  }
  const size_t i = static_cast<size_t>(std::floor(s));
  float u = static_cast<float>(s - static_cast<double>(i));
  const Pose &a = poses[i], &b = poses[i + 1];
  // Never linearly interpolate across a large single-step pushout (e.g. a cutscene vehicle teleport).
  if (std::hypot(b.position[0] - a.position[0], b.position[2] - a.position[2]) > 0.35f) u = 1.0f;
  for (int c = 0; c < 3; ++c) now.position[c] = a.position[c] + (b.position[c] - a.position[c]) * u;
  now.heading = LerpAngle(a.heading, b.heading, u);
  now.tilt[0] = WrapDegrees(LerpAngle(a.tilt[0], b.tilt[0], u));
  now.tilt[1] = WrapDegrees(LerpAngle(a.tilt[1], b.tilt[1], u));
  return now;
}

DoorLeafNow DoorLeafAt(const DoorBreak& door, const float at[3], float heading, int which, double seconds) {
  DoorLeafNow now;
  now.wanted = seconds >= -kLeafReady && seconds <= kLeafLies;
  std::copy_n(at, 3, now.position);
  now.heading = heading;
  if (seconds < 0) {
    now.position[1] -= kOutOfSight;
    return now;
  }
  now.flies = now.wanted;
  const float turn = heading * kDegree, front[2] = {-std::sin(turn), -std::cos(turn)};
  const float hit = std::hypot(door.push[0], door.push[2]);
  // Which way it goes: with what hit it, or the way it faces.
  float way[2] = {front[0], front[1]};
  if (hit > 0.01f) {
    way[0] = door.push[0] / hit;
    way[1] = door.push[2] / hit;
  }
  const int kind = ((which % 3) + 3) % 3;
  const float pace = std::clamp(hit * 1.1f, kSlowest, kFastest) * (1.0f - 0.12f * static_cast<float>(kind));
  const float up = 1.8f + 0.6f * static_cast<float>(kind);
  const float aside = 0.9f * static_cast<float>(kind - 1);
  const float air = 2 * up / kFalls, t = static_cast<float>(seconds), flown = std::min(t, air);
  // Down it slides on until it lies.
  const float left = pace * kKeeps, stops = left / kDrags, slid = std::clamp(t - air, 0.0f, stops);
  const float gone = pace * flown + left * slid - kDrags * slid * slid / 2, share = pace > 0 ? gone / pace : 0;
  now.position[0] += way[0] * gone - way[1] * aside * share;
  now.position[2] += way[1] * gone + way[0] * aside * share;
  now.position[1] += std::max(0.0f, up * flown - kFalls * flown * flown / 2);
  // Its top goes over the way it is hit; the middle one turns over once more before it is down.
  const float over = front[0] * way[0] + front[1] * way[1] < 0 ? 1.0f : -1.0f;
  now.tilt[0] = over * (kind == 1 ? 270.0f : 90.0f) * flown / air;
  if (now.tilt[0] > 180) now.tilt[0] -= 360;
  if (now.tilt[0] < -180) now.tilt[0] += 360;
  now.heading += (kind == 0 ? -70.0f : kind == 1 ? 35.0f : 95.0f) * share;
  return now;
}

PiecePath BuildDoorLeafPath(const DoorBreak& door, const float at[3], float heading, const PropBox& box, int which,
                            const HitVehicle* hit, int fps) {
  PiecePath path;
  std::copy_n(at, 3, path.at);
  path.heading = heading;
  path.rate = kSimRate;
  const int steps = static_cast<int>(std::ceil(kSimSeconds * kSimRate));
  path.poses.reserve(static_cast<size_t>(steps + 1));

  if (!hit || hit->empty()) {
    for (int i = 0; i <= steps; ++i) {
      const DoorLeafNow now = DoorLeafAt(door, at, heading, which, static_cast<double>(i) / kSimRate);
      PiecePath::Pose pose;
      std::copy_n(now.position, 3, pose.position);
      pose.heading = now.heading;
      std::copy_n(now.tilt, 2, pose.tilt);
      path.poses.push_back(pose);
    }
    return path;
  }

  const PropBox leaf_box = UsableBox(box) ? box : PropBox{{-0.55f, -0.10f, 0.0f}, {0.55f, 0.10f, 2.20f}};
  const float turn = heading * kDegree;
  const float front[2] = {-std::sin(turn), -std::cos(turn)};
  const float hit_speed = std::hypot(door.push[0], door.push[2]);
  float way[2] = {front[0], front[1]};
  if (hit_speed > 0.01f) {
    way[0] = door.push[0] / hit_speed;
    way[1] = door.push[2] / hit_speed;
  }
  // Vehicle pose at impact and lateral offset of the leaf's true geometric center.
  float vpos0[3] = {}, vvel0[2] = {}, vhdg0 = 0;
  VehiclePoseAt(*hit, door.frame, fps, vpos0, &vhdg0, vvel0);
  const float vrgt0[2] = {std::cos(vhdg0), -std::sin(vhdg0)};
  float corners0[8][3] = {};
  constexpr float kUpright[2] = {0, 0};
  PropCorners(leaf_box, at, heading, kUpright, corners0);
  float cx = 0, cz = 0;
  for (int i = 0; i < 8; ++i) {
    cx += corners0[i][0] * 0.125f;
    cz += corners0[i][2] * 0.125f;
  }
  const float lat_off = (cx - vpos0[0]) * vrgt0[0] + (cz - vpos0[2]) * vrgt0[1];
  const bool side_leaf = std::fabs(lat_off) > hit->size.width * 0.28f;
  const float side = std::fabs(lat_off) > 0.35f ? (lat_off >= 0.0f ? 1.0f : -1.0f) : ((which % 2) == 0 ? -1.0f : 1.0f);

  const float peak = std::max(hit_speed, PeakVehicleSpeed(*hit, door.frame, fps, way));
  const int kind = ((which % 3) + 3) % 3;
  // Side leaves kick strongly outward past the vehicle flank; center leaves launch cleanly ahead of the bumper.
  const float v_fwd = side_leaf ? std::clamp(peak * 1.32f, 9.0f, 19.0f) * (1.0f + 0.05f * static_cast<float>(kind - 1))
                                : std::clamp(peak * 1.55f, 11.5f, 21.0f) * (1.0f + 0.05f * static_cast<float>(kind - 1));
  const float v_lat = side * (side_leaf ? std::clamp(3.8f + 0.7f * std::fabs(lat_off), 3.8f, 5.8f) : 2.6f);
  const float v_up = (side_leaf ? 1.75f : 2.15f) + 0.30f * static_cast<float>(kind);
  const float air = std::max(0.25f, 2.0f * v_up / kFalls);
  const float over = front[0] * way[0] + front[1] * way[1] < 0 ? 1.0f : -1.0f;
  const float yaw_rate = side * (28.0f + 12.0f * static_cast<float>(kind));   // deg/s while airborne
  const float lean_peak = side * (10.0f + 4.0f * static_cast<float>(kind));

  float pos[3] = {at[0], at[1], at[2]};
  float vel[3] = {way[0] * v_fwd + vrgt0[0] * v_lat, v_up, way[1] * v_fwd + vrgt0[1] * v_lat};
  float hdg = heading;
  float tilt[2] = {0, 0};
  const float floor_y = at[1];
  bool landed = false;

  // At t = 0: immediately clear the hitting vehicle's hull so the leaf never spawns inside it.
  PushClearOfVehicle(leaf_box, pos, vel, hdg, tilt, *hit, door.frame, fps, way, side, true);
  path.poses.push_back({{pos[0], pos[1], pos[2]}, hdg, {tilt[0], tilt[1]}});

  const float dt = static_cast<float>(1.0 / kSimRate);
  const double fps_d = std::max(1, fps);
  for (int step = 1; step <= steps; ++step) {
    const double sec = static_cast<double>(step) / kSimRate;
    const float t = static_cast<float>(sec);
    vel[1] -= kFalls * dt;
    pos[0] += vel[0] * dt;
    pos[1] += vel[1] * dt;
    pos[2] += vel[2] * dt;

    if (pos[1] <= floor_y) {
      pos[1] = floor_y;
      if (!landed) {
        landed = true;
        vel[0] *= 0.62f;
        vel[2] *= 0.62f;
      }
      vel[1] = 0;
      const float spd = std::hypot(vel[0], vel[2]);
      const float next_spd = std::max(0.0f, spd - 8.5f * dt);
      if (spd > 1e-4f) {
        vel[0] *= next_spd / spd;
        vel[2] *= next_spd / spd;
      } else {
        vel[0] = vel[2] = 0;
      }
    }

    const float u_air = std::clamp(t / air, 0.0f, 1.0f);
    tilt[0] = over * 90.0f * u_air;
    tilt[1] = lean_peak * std::sin(u_air * 3.14159265f);
    if (!landed) {
      hdg += yaw_rate * dt;
    } else {
      const float spd = std::hypot(vel[0], vel[2]);
      hdg += yaw_rate * 0.25f * std::min(1.0f, spd / 5.0f) * dt;
    }

    PushClearOfVehicle(leaf_box, pos, vel, hdg, tilt, *hit, door.frame + sec * fps_d, fps, way, side, true);
    path.poses.push_back({{pos[0], pos[1], pos[2]}, hdg, {tilt[0], tilt[1]}});
  }
  return path;
}

std::vector<Front> FrontsOf(const std::vector<FrontDoor>& doors, int fps) {
  std::vector<Front> fronts;
  std::vector<char> used(doors.size(), 0);
  for (size_t i = 0; i < doors.size(); ++i) {
    if (used[i] || std::hypot(doors[i].push[0], doors[i].push[2]) < kBreaksTheFront) continue;
    Front front;
    front.frame = doors[i].frame;
    front.vehicle = doors[i].vehicle;
    std::copy_n(doors[i].push, 3, front.push);
    const float turn = doors[i].heading * kDegree;
    front.along[0] = std::cos(turn);
    front.along[1] = -std::sin(turn);
    int count = 0;
    float sum[3] = {}, low = doors[i].at[1], farthest = 0;
    std::vector<size_t> own;
    for (size_t k = i; k < doors.size(); ++k) {
      const float apart = std::hypot(doors[k].at[0] - doors[i].at[0], doors[k].at[2] - doors[i].at[2]);
      if (used[k] || std::fabs(doors[k].frame - doors[i].frame) > fps || apart > 8 || std::fabs(doors[k].at[1] - doors[i].at[1]) > 1.5f) continue;
      used[k] = 1;
      own.push_back(k);
      front.frame = std::min(front.frame, doors[k].frame);
      if (front.vehicle == 0 && doors[k].vehicle != 0) front.vehicle = doors[k].vehicle;
      low = std::min(low, doors[k].at[1]);
      for (int c = 0; c < 3; ++c) sum[c] += doors[k].at[c];
      ++count;
    }
    for (int c = 0; c < 3; ++c) front.middle[c] = sum[c] / static_cast<float>(count);
    front.middle[1] = low;
    for (const size_t k : own) farthest = std::max(farthest, std::hypot(doors[k].at[0] - front.middle[0], doors[k].at[2] - front.middle[2]));
    front.half = std::clamp(farthest + 1.2f, 1.6f, 4.0f);
    fronts.push_back(front);
  }
  return fronts;
}

DoorLeafNow FrontPieceAt(const Front& front, int which, double seconds) {
  const auto part = [which](uint32_t salt) { return HashPart(which, salt); };
  DoorLeafNow now;
  now.wanted = seconds >= -kLeafReady && seconds <= kLeafLies;
  // Spread evenly along the front, not where chance has them all on one side.
  const float place = (static_cast<float>(which % kFrontPieces) + part(1)) / kFrontPieces * 2 - 1;
  const float height = 0.3f + 2.7f * part(2);
  now.position[0] = front.middle[0] + front.along[0] * place * front.half;
  now.position[1] = front.middle[1];
  now.position[2] = front.middle[2] + front.along[1] * place * front.half;
  now.heading = 360 * part(3);
  const float t = static_cast<float>(seconds) - std::fabs(place) * 0.12f;
  if (t < 0) {
    now.position[1] -= kOutOfSight;
    return now;
  }
  now.flies = now.wanted;
  const float hit = std::max(0.01f, std::hypot(front.push[0], front.push[2]));
  const float way[2] = {front.push[0] / hit, front.push[2] / hit};
  // Near the middle it is thrown hardest.
  const float pace = std::clamp(hit, kSlowest, kFastest) * (0.35f + 0.65f * part(4)) * (1 - 0.45f * std::fabs(place));
  const float up = 0.5f + 2.8f * part(5), aside = 1.6f * place + 1.4f * (part(6) - 0.5f);
  const float air = (up + std::sqrt(up * up + 2 * kFalls * height)) / kFalls, flown = std::min(t, air);
  const float left = pace * 0.4f, stops = left / kDrags, slid = std::clamp(t - air, 0.0f, stops);
  const float gone = pace * flown + left * slid - kDrags * slid * slid / 2;
  now.position[0] += way[0] * gone + front.along[0] * aside * flown;
  now.position[2] += way[1] * gone + front.along[1] * aside * flown;
  now.position[1] += t >= air ? 0.0f : std::max(0.0f, height + up * flown - kFalls * flown * flown / 2);
  // Whole turns, so that it lies flat as it comes down.
  const float turns = 360 * std::ceil(1.0f + 2 * part(7)) * flown / air;
  now.tilt[0] = std::remainder(part(8) < 0.5f ? -turns : turns, 360.0f);
  now.tilt[1] = std::remainder(360 * std::floor(2 * part(9)) * flown / air, 360.0f);
  now.heading += 200 * (part(10) - 0.5f) * flown / air;
  return now;
}

PiecePath BuildFrontPiecePath(const Front& front, const PropBox& box, int which, const HitVehicle* hit, int fps) {
  PiecePath path;
  const auto part = [which](uint32_t salt) { return HashPart(which, salt); };
  const float place = (static_cast<float>(which % kFrontPieces) + part(1)) / kFrontPieces * 2 - 1;
  path.at[0] = front.middle[0] + front.along[0] * place * front.half;
  path.at[1] = front.middle[1];
  path.at[2] = front.middle[2] + front.along[1] * place * front.half;
  path.heading = 360.0f * part(3);
  path.rate = kSimRate;
  const int steps = static_cast<int>(std::ceil(kSimSeconds * kSimRate));
  path.poses.reserve(static_cast<size_t>(steps + 1));

  if (!hit || hit->empty()) {
    path.delay = std::fabs(place) * 0.12;
    for (int i = 0; i <= steps; ++i) {
      const DoorLeafNow now = FrontPieceAt(front, which, path.delay + static_cast<double>(i) / kSimRate);
      PiecePath::Pose pose;
      std::copy_n(now.position, 3, pose.position);
      pose.heading = now.heading;
      std::copy_n(now.tilt, 2, pose.tilt);
      path.poses.push_back(pose);
    }
    return path;
  }

  // Tight burst across the transom and doors right at impact (aligned to simulation steps).
  path.delay = std::round(std::fabs(place) * 0.045 * kSimRate) / kSimRate;
  const PropBox shard_box = UsableBox(box) ? box : PropBox{{-0.40f, -0.40f, -0.05f}, {0.40f, 0.40f, 0.05f}};
  const float hit_speed = std::max(0.01f, std::hypot(front.push[0], front.push[2]));
  const float way[2] = {front.push[0] / hit_speed, front.push[2] / hit_speed};
  const float peak = std::max(hit_speed, PeakVehicleSpeed(*hit, front.frame, fps, way));

  // Spawn both doorway shards (0.5..2.3m) and upper broken transom glass (2.3..3.4m).
  const float height = 0.5f + 2.9f * part(2);
  float pos[3] = {path.at[0], front.middle[1] + height, path.at[2]};
  const float pace = std::clamp(peak, kSlowest, 16.0f) * (1.15f + 0.65f * part(4)) * (1.0f - 0.25f * std::fabs(place));
  const float up = 0.8f + 2.6f * part(5);
  const float aside = 2.8f * place + 1.6f * (part(6) - 0.5f);
  const float side = place >= 0.0f ? 1.0f : -1.0f;
  float vel[3] = {way[0] * pace + front.along[0] * aside, up, way[1] * pace + front.along[1] * aside};
  float hdg = path.heading;
  float tilt[2] = {0, 0};
  const float floor_y = front.middle[1];
  const float air = std::max(0.2f, (up + std::sqrt(up * up + 2.0f * kFalls * height)) / kFalls);
  const float turns_x = 360.0f * std::ceil(1.0f + 2.0f * part(7)) * (part(8) < 0.5f ? -1.0f : 1.0f);
  const float turns_y = 360.0f * std::floor(2.0f * part(9));
  const float yaw_spin = 200.0f * (part(10) - 0.5f);
  bool landed = false;

  const double fps_d = std::max(1, fps);
  const double start_frame = front.frame + path.delay * fps_d;
  PushClearOfVehicle(shard_box, pos, vel, hdg, tilt, *hit, start_frame, fps, way, side, true);
  path.poses.push_back({{pos[0], pos[1], pos[2]}, hdg, {tilt[0], tilt[1]}});

  const float dt = static_cast<float>(1.0 / kSimRate);
  for (int step = 1; step <= steps; ++step) {
    const double sec = static_cast<double>(step) / kSimRate;
    const float t = static_cast<float>(sec);
    vel[1] -= kFalls * dt;
    pos[0] += vel[0] * dt;
    pos[1] += vel[1] * dt;
    pos[2] += vel[2] * dt;

    if (pos[1] <= floor_y) {
      pos[1] = floor_y;
      if (!landed) {
        landed = true;
        vel[0] *= 0.45f;
        vel[2] *= 0.45f;
      }
      vel[1] = 0;
      const float spd = std::hypot(vel[0], vel[2]);
      const float next_spd = std::max(0.0f, spd - 9.0f * dt);
      if (spd > 1e-4f) {
        vel[0] *= next_spd / spd;
        vel[2] *= next_spd / spd;
      } else {
        vel[0] = vel[2] = 0;
      }
    }

    const float u_air = std::clamp(t / air, 0.0f, 1.0f);
    tilt[0] = landed ? 0.0f : WrapDegrees(turns_x * u_air);
    tilt[1] = landed ? 0.0f : WrapDegrees(turns_y * u_air);
    hdg = path.heading + yaw_spin * u_air;

    PushClearOfVehicle(shard_box, pos, vel, hdg, tilt, *hit, start_frame + sec * fps_d, fps, way, side, true);
    path.poses.push_back({{pos[0], pos[1], pos[2]}, hdg, {tilt[0], tilt[1]}});
  }
  return path;
}

}  // namespace gta6d
