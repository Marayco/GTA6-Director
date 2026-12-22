#include "core/weapon_moves.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gta6d {

const std::vector<WeaponMoveInfo>& WeaponMoves() {
  static const std::vector<WeaponMoveInfo> moves = {
      {WeaponMove::Aim, "Aim", 4.0f, "Up at the shoulder on what the actor aims at (Aim at on the Actor page), or straight ahead"},
      {WeaponMove::LowReady, "Low Ready", 4.0f, "Relaxed carry, muzzle down, with no aiming task"},
      {WeaponMove::Skyward, "Aim at the Sky", 4.0f, "One arm overhead, facing the camera"},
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

bool AimsAPoint(WeaponMove move) { return move == WeaponMove::Aim; }

void WeaponMovePoint(WeaponMove move, const float feet[3], float heading, const float* toward, float out[3]) {
  if (AimsAPoint(move) && toward) {
    std::memcpy(out, toward, sizeof(float) * 3);
    return;
  }
  out[0] = feet[0] - std::sin(heading) * 10.0f;
  out[1] = feet[1] + kWeaponChestHeight;
  out[2] = feet[2] - std::cos(heading) * 10.0f;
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

AimReach AimReachOf(const float face[3], const float chest[3], const float pelvis[3], const float hand[3], const float point[3]) {
  AimReach out;
  const float tall = face[1] - pelvis[1];
  if (tall > 0.1f) out.rise = (hand[1] - pelvis[1]) / tall;
  const float to[3] = {point[0] - chest[0], point[1] - chest[1], point[2] - chest[2]};
  const float far_off = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
  if (far_off > 0.01f) {
    out.reach = ((hand[0] - chest[0]) * to[0] + (hand[1] - chest[1]) * to[1] + (hand[2] - chest[2]) * to[2]) / far_off;
  }
  return out;
}

}  // namespace gta6d
