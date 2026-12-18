#include "core/weapon_moves.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gta6d {

const std::vector<WeaponMoveInfo>& WeaponMoves() {
  static const std::vector<WeaponMoveInfo> moves = {
      {WeaponMove::Aim, "Aim", 4.0f, "Up at the shoulder on what the actor aims at (Aim at on the Actor page), or straight ahead"},
      {WeaponMove::LowReady, "Low Ready", 4.0f, "In both hands, pointed at the ground a couple of steps ahead"},
      {WeaponMove::Skyward, "Aim at the Sky", 4.0f, "Up at the shoulder, pointed steeply up ahead"},
  };
  return moves;
}

std::string WeaponMovePath(WeaponMove move) {
  const WeaponMoveInfo* info = WeaponMoveInfoOf(move);
  return info ? std::string(kWeaponFolder) + info->title : std::string();
}

WeaponMove WeaponMoveOf(const std::string& label) {
  const size_t folder = std::strlen(kWeaponFolder);
  if (label.compare(0, folder, kWeaponFolder) != 0) return WeaponMove::None;
  for (const WeaponMoveInfo& info : WeaponMoves()) {
    if (label.compare(folder, std::string::npos, info.title) == 0) return info.move;
  }
  return WeaponMove::None;
}

bool IsWeaponMovePath(const std::string& label) { return WeaponMoveOf(label) != WeaponMove::None; }

const WeaponMoveInfo* WeaponMoveInfoOf(WeaponMove move) {
  for (const WeaponMoveInfo& info : WeaponMoves()) {
    if (info.move == move) return &info;
  }
  return nullptr;
}

int WeaponMoveAt(const std::vector<Clip>& clips, int frame) {
  for (size_t i = 0; i < clips.size(); ++i) {
    const Clip& clip = clips[i];
    if (frame >= clip.start && frame < clip.start + std::max(1, clip.length) && IsWeaponMovePath(clip.label)) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

bool AimsAPoint(WeaponMove move) { return move == WeaponMove::Aim || move == WeaponMove::LowReady || move == WeaponMove::Skyward; }

void WeaponMovePoint(WeaponMove move, const float feet[3], float heading, const float* toward, float out[3]) {
  // Along the ground toward what it faces; with nothing to face, along its heading.
  float dx = -std::sin(heading), dz = -std::cos(heading);
  if (toward) {
    const float x = toward[0] - feet[0], z = toward[2] - feet[2];
    const float flat = std::sqrt(x * x + z * z);
    if (flat > 0.05f) {
      dx = x / flat;
      dz = z / flat;
    }
  }
  const float chest = feet[1] + kWeaponChestHeight;
  switch (move) {
    case WeaponMove::Aim:
      if (toward) {
        std::memcpy(out, toward, sizeof(float) * 3);
      } else {
        out[0] = feet[0] + dx * 10.0f;
        out[1] = chest;
        out[2] = feet[2] + dz * 10.0f;
      }
      return;
    case WeaponMove::LowReady:
      out[0] = feet[0] + dx * 2.2f;
      out[1] = feet[1] + 0.1f;
      out[2] = feet[2] + dz * 2.2f;
      return;
    case WeaponMove::Skyward:
      out[0] = feet[0] + dx * 4.0f;
      out[1] = chest + 9.0f;
      out[2] = feet[2] + dz * 4.0f;
      return;
    default:
      out[0] = feet[0] + dx * 10.0f;
      out[1] = chest;
      out[2] = feet[2] + dz * 10.0f;
      return;
  }
}

float AimTurnBetween(const float feet[3], const float a[3], const float b[3]) {
  const float chest[3] = {feet[0], feet[1] + kWeaponChestHeight, feet[2]};
  float u[3], v[3];
  for (int i = 0; i < 3; ++i) {
    u[i] = a[i] - chest[i];
    v[i] = b[i] - chest[i];
  }
  const float lu = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
  const float lv = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (lu < 1e-4f || lv < 1e-4f) return 0.0f;
  float c = (u[0] * v[0] + u[1] * v[1] + u[2] * v[2]) / (lu * lv);
  c = std::fmax(-1.0f, std::fmin(1.0f, c));
  return std::acos(c);
}

}  // namespace gta6d
