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
}  // namespace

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
  const float turn = heading * 0.0174532925f, front[2] = {-std::sin(turn), -std::cos(turn)};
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

std::vector<Front> FrontsOf(const std::vector<FrontDoor>& doors, int fps) {
  std::vector<Front> fronts;
  std::vector<char> used(doors.size(), 0);
  for (size_t i = 0; i < doors.size(); ++i) {
    if (used[i] || std::hypot(doors[i].push[0], doors[i].push[2]) < kBreaksTheFront) continue;
    Front front;
    front.frame = doors[i].frame;
    std::copy_n(doors[i].push, 3, front.push);
    const float turn = doors[i].heading * 0.0174532925f;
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
  // Numbers of its own from 0 to 1, the same each time.
  const auto part = [which](uint32_t salt) {
    uint32_t h = static_cast<uint32_t>(which) * 2654435761u + salt * 40503u + 977u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    h *= 3266489917u;
    h ^= h >> 16;
    return static_cast<float>(h & 0xffffu) / 65535.0f;
  };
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

}  // namespace gta6d
