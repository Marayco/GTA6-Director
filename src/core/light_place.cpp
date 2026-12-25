#include "core/light_place.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

constexpr float kDegrees = 57.2957795f;
constexpr float kNearestAim = 0.05f;   // metres: nearer than this to what it shines at, a light keeps its own direction

float Wrapped(float radians) { return static_cast<float>(std::remainder(static_cast<double>(radians), 6.28318530717958648)); }

// From someone's own terms (to the right, up, ahead) to the world's: one at heading h looks along (-sin h, 0, -cos h).
void FromTerms(const float terms[3], float heading, float out[3]) {
  const float s = std::sin(heading), c = std::cos(heading);
  out[0] = terms[0] * c - terms[2] * s;
  out[1] = terms[1];
  out[2] = -terms[0] * s - terms[2] * c;
}
void InTerms(const float world[3], float heading, float out[3]) {
  const float s = std::sin(heading), c = std::cos(heading);
  out[0] = world[0] * c - world[2] * s;
  out[1] = world[1];
  out[2] = -world[0] * s - world[2] * c;
}

SubjectAt Subject(const Shot& shot, int id, double time, const PlanSource& source) {
  if (id == 0) return {};
  const SubjectPlan plan = PlanOf(shot, id, source);
  return plan ? plan(time) : SubjectAt{};
}

}  // namespace

void DirectionOf(float yaw, float pitch, float out[3]) {
  out[0] = -std::sin(yaw) * std::cos(pitch);
  out[1] = std::sin(pitch);
  out[2] = -std::cos(yaw) * std::cos(pitch);
}

LightAim LightAimAt(const Shot& shot, const Item& light, double time, const PlanSource& source) {
  LightAim out;
  for (int i = 0; i < 3; ++i) out.position[i] = light.position[i];
  out.yaw = light.light_yaw / kDegrees;
  out.pitch = light.light_pitch / kDegrees;
  if (const SubjectAt at = Subject(shot, light.light_follow, time, source); at.known) {
    out.with = true;
    float away[3];
    if (light.light_turns) {
      FromTerms(light.light_offset, at.place.heading, away);
      out.yaw = Wrapped(out.yaw + at.place.heading);
    } else {
      for (int i = 0; i < 3; ++i) away[i] = light.light_offset[i];
    }
    for (int i = 0; i < 3; ++i) out.position[i] = at.place.position[i] + away[i];
  }
  if (const SubjectAt at = Subject(shot, light.light_target, time, source); at.known) {
    const float to[3] = {at.place.position[0] - out.position[0], at.place.position[1] + kChestHeight - out.position[1],
                         at.place.position[2] - out.position[2]};
    const float length = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    if (length > kNearestAim) {
      // Straight under or over it there is no way round to tell: the one it had stays.
      if (std::sqrt(to[0] * to[0] + to[2] * to[2]) > 1e-3f * length) out.yaw = std::atan2(-to[0], -to[2]);
      out.pitch = std::asin(std::clamp(to[1] / length, -1.0f, 1.0f));
    }
  }
  return out;
}

void PutLight(Item* light, const float position[3], float yaw, float pitch, const SubjectAt& at) {
  const bool with = light->light_follow != 0 && at.known;
  MoveLight(light, position, at);
  light->light_yaw = Wrapped(with && light->light_turns ? yaw - at.place.heading : yaw) * kDegrees;
  light->light_pitch = std::clamp(pitch * kDegrees, -90.0f, 90.0f);
}

void MoveLight(Item* light, const float position[3], const SubjectAt& at) {
  for (int i = 0; i < 3; ++i) light->position[i] = position[i];   // where it is without the one it goes with
  if (light->light_follow == 0 || !at.known) return;
  float away[3];
  for (int i = 0; i < 3; ++i) away[i] = position[i] - at.place.position[i];
  if (light->light_turns) {
    InTerms(away, at.place.heading, light->light_offset);
  } else {
    for (int i = 0; i < 3; ++i) light->light_offset[i] = away[i];
  }
}

bool FollowWith(Item* light, const Shot& shot, int subject, bool turns, double time, const PlanSource& source) {
  if (light->light_follow == subject && (subject == 0 || light->light_turns == turns)) return false;
  Item own = *light;
  own.light_target = 0;   // its own direction is kept, whatever it shines at meanwhile
  const LightAim now = LightAimAt(shot, own, time, source);
  const SubjectAt at = Subject(shot, subject, time, source);
  if (subject != 0 && !at.known) return false;
  light->light_follow = subject;
  if (subject != 0) light->light_turns = turns;
  light->light_camera = light->light_camera && subject == 0;
  PutLight(light, now.position, now.yaw, now.pitch, at);
  return true;
}

}  // namespace gta6d
