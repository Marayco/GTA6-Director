#include "core/body_channels.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gta6d {
namespace {

constexpr uint32_t kNoNumber = 0xFFFFFFFFu;

uint32_t BitsOf(float value) {
  uint32_t bits;
  std::memcpy(&bits, &value, 4);
  return bits;
}

// The numbers of one value, the rest's where the game left them out. False when it left all of them out.
bool Resolve(const float* raw, const float* rest, int numbers, float* out) {
  bool any = false;
  for (int i = 0; i < numbers; ++i) {
    const bool none = BitsOf(raw[i]) == kNoNumber;
    out[i] = none ? rest[i] : raw[i];
    any = any || !none;
  }
  return any;
}

bool IsAsRest(const float* value, const float* rest) {
  return std::fabs(value[0] - rest[0]) < 1e-5f && std::fabs(value[1] - rest[1]) < 1e-5f && std::fabs(value[2] - rest[2]) < 1e-5f;
}

// Writes one value of a bone. `numbers` 4 for a turn, 3 for the others, whose fourth is none of the pose's.
void WriteOne(float* frame, size_t frame_floats, uint16_t channel, const float* rest, BodyIs is, const float* value, int numbers, float weight,
              WrittenChannels* told) {
  if (is == BodyIs::Live) return;
  if (channel & kSharedChannel) {
    told->shared += is == BodyIs::Value ? 1 : 0;
    return;
  }
  if (frame_floats != 0 && static_cast<size_t>(channel) + 4 > frame_floats) {
    ++told->outside;
    return;
  }
  float* at = frame + channel;
  const bool at_rest = BitsOf(at[0]) == kNoNumber;
  if (is == BodyIs::Rest && (weight >= 1.0f || at_rest)) {
    const uint32_t none[4] = {kNoNumber, kNoNumber, kNoNumber, kNoNumber};
    std::memcpy(at, none, sizeof none);
    ++told->written;
    return;
  }
  const float* to = is == BodyIs::Rest ? rest : value;
  float next[4];
  if (weight >= 1.0f) {
    std::memcpy(next, to, sizeof(float) * static_cast<size_t>(numbers));
  } else {
    float now[4];
    Resolve(at, rest, numbers, now);
    if (numbers == 4) {
      MixTurns(now, to, weight, next);
    } else {
      for (int i = 0; i < numbers; ++i) next[i] = now[i] + (to[i] - now[i]) * weight;
    }
  }
  for (int i = 0; i < numbers; ++i) {
    if (!std::isfinite(next[i])) return;
  }
  std::memcpy(at, next, sizeof(float) * static_cast<size_t>(numbers));
  if (numbers == 3 && (at_rest || BitsOf(at[3]) == kNoNumber)) at[3] = 1.0f;
  ++told->written;
}

struct Stood {
  float turn[4];
  float place[3];
};

void Multiply(const float a[4], const float b[4], float out[4]) {
  out[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
  out[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
  out[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
  out[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
}

void Rotate(const float q[4], const float v[3], float out[3]) {
  const float t[3] = {2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]), 2 * (q[0] * v[1] - q[1] * v[0])};
  out[0] = v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1];
  out[1] = v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2];
  out[2] = v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0];
}

// The bones within the body, each after the one it hangs on.
void Stand(const BodyBone* pose, const RestBone* rest, const int16_t* parents, size_t count, std::vector<Stood>* out) {
  out->resize(count);
  for (size_t i = 0; i < count; ++i) {
    const float* turn = pose[i].turn_is == BodyIs::Value ? pose[i].turn : rest[i].turn;
    const float* place = pose[i].place_is == BodyIs::Value ? pose[i].place : rest[i].place;
    Stood& stood = (*out)[i];
    const int parent = parents[i];
    if (parent < 0 || static_cast<size_t>(parent) >= i) {
      std::memcpy(stood.turn, turn, sizeof stood.turn);
      std::memcpy(stood.place, place, sizeof stood.place);
      continue;
    }
    const Stood& on = (*out)[static_cast<size_t>(parent)];
    Multiply(on.turn, turn, stood.turn);
    float moved[3];
    Rotate(on.turn, place, moved);
    for (int k = 0; k < 3; ++k) stood.place[k] = on.place[k] + moved[k];
  }
}

}  // namespace

void ReadChannels(const float* frame, const BoneChannels* channels, size_t count, RawBone* out) {
  for (size_t i = 0; i < count; ++i) {
    std::memcpy(out[i].turn, frame + (channels[i].turn & ~kSharedChannel & 0xFFFF), sizeof out[i].turn);
    std::memcpy(out[i].place, frame + (channels[i].place & ~kSharedChannel & 0xFFFF), sizeof out[i].place);
    std::memcpy(out[i].size, frame + (channels[i].size & ~kSharedChannel & 0xFFFF), sizeof out[i].size);
  }
}

BodyBone Meaning(const RawBone& raw, const RestBone& rest) {
  BodyBone bone;
  float value[4];
  if (Resolve(raw.turn, rest.turn, 4, value)) {
    bone.turn_is = BodyIs::Value;
    std::memcpy(bone.turn, value, sizeof bone.turn);
  }
  if (Resolve(raw.place, rest.place, 3, value) && !IsAsRest(value, rest.place)) {
    bone.place_is = BodyIs::Value;
    std::memcpy(bone.place, value, sizeof bone.place);
  }
  if (Resolve(raw.size, rest.size, 3, value) && !IsAsRest(value, rest.size)) {
    bone.size_is = BodyIs::Value;
    std::memcpy(bone.size, value, sizeof bone.size);
  }
  return bone;
}

void WriteChannels(float* frame, size_t frame_floats, const BoneChannels* channels, const RestBone* rest, const BodyBone* pose,
                   const uint8_t* parts, size_t count, const BodyShares& shares, WrittenChannels* told) {
  for (size_t i = 0; i < count; ++i) {
    const float weight = shares.of[parts && parts[i] < kBodyParts ? parts[i] : kBodyLower];
    if (!(weight > 0)) continue;
    WriteOne(frame, frame_floats, channels[i].turn, rest[i].turn, pose[i].turn_is, pose[i].turn, 4, weight, told);
    WriteOne(frame, frame_floats, channels[i].place, rest[i].place, pose[i].place_is, pose[i].place, 3, weight, told);
    WriteOne(frame, frame_floats, channels[i].size, rest[i].size, pose[i].size_is, pose[i].size, 3, weight, told);
  }
}

uint64_t SumOfTurns(const float* frame, const BoneChannels* channels, size_t count) {
  uint64_t sum = 1469598103934665603ull;
  for (size_t i = 0; i < count; ++i) {
    if (channels[i].turn & kSharedChannel) continue;
    uint64_t halves[2];
    std::memcpy(halves, frame + channels[i].turn, sizeof halves);
    for (const uint64_t half : halves) sum = (sum ^ half) * 1099511628211ull;
  }
  return sum;
}

std::vector<uint8_t> HandsOf(const int16_t* parents, size_t count, int right, int right_holds, int left, int left_holds) {
  std::vector<uint8_t> hands(count, 0);
  for (size_t i = 0; i < count; ++i) {
    const int bone = static_cast<int>(i), parent = parents[i];
    if (parent >= 0 && parent < bone) {
      hands[i] = hands[static_cast<size_t>(parent)];
      if (parent == right) hands[i] = kRightHand;
      if (parent == left) hands[i] = kLeftHand;
    }
    if (bone == right_holds) hands[i] = kRightHand;
    if (bone == left_holds) hands[i] = kLeftHand;
  }
  return hands;
}

std::vector<uint8_t> PartsOf(const int16_t* parents, size_t count, int spine, int head) {
  std::vector<uint8_t> parts(count, kBodyLower);
  for (size_t i = 0; i < count; ++i) {
    const int parent = parents[i];
    if (parent >= 0 && static_cast<size_t>(parent) < i) {
      parts[i] = parts[static_cast<size_t>(parent)];
      if (parent == head) parts[i] = kBodyFace;
    }
    if (static_cast<int>(i) == spine) parts[i] = kBodyUpper;
  }
  return parts;
}

bool BoneWithin(const BodyBone* pose, const RestBone* rest, const int16_t* parents, size_t count, int bone, float out[3]) {
  if (bone < 0 || static_cast<size_t>(bone) >= count) return false;
  const auto place = [&](int i) { return pose[i].place_is == BodyIs::Value ? pose[i].place : rest[i].place; };
  std::memcpy(out, place(bone), 3 * sizeof(float));
  for (int at = bone, on = parents[bone]; on >= 0 && on < at; at = on, on = parents[on]) {
    float moved[3];
    Rotate(pose[on].turn_is == BodyIs::Value ? pose[on].turn : rest[on].turn, out, moved);
    for (int k = 0; k < 3; ++k) out[k] = place(on)[k] + moved[k];
  }
  return true;
}

bool RestTurn(const RestBone* rest, const int16_t* parents, size_t count, int bone, float out[4]) {
  if (bone < 0 || static_cast<size_t>(bone) >= count) return false;
  std::memcpy(out, rest[bone].turn, 4 * sizeof(float));
  for (int at = bone, on = parents[bone]; on >= 0 && on < at; at = on, on = parents[on]) {
    float turned[4];
    Multiply(rest[on].turn, out, turned);
    std::memcpy(out, turned, sizeof turned);
  }
  return true;
}

std::vector<int> MatchGroups(const BodyLayout& recorded, const BodyLayout& now) {
  std::vector<int> begins;
  int at = 0;
  for (const BodyGroup& group : recorded.groups) {
    begins.push_back(at);
    at += group.bones;
  }
  std::vector<int> out(now.groups.size(), -1);
  std::vector<bool> used(recorded.groups.size(), false);
  for (size_t i = 0; i < now.groups.size(); ++i) {
    for (size_t k = 0; k < recorded.groups.size() && out[i] < 0; ++k) {
      if (used[k] || !(recorded.groups[k] == now.groups[i])) continue;
      used[k] = true;
      out[i] = begins[k];
    }
  }
  if (!out.empty() && !used.empty() && out[0] < 0 && !used[0] && recorded.groups[0].bones == now.groups[0].bones) out[0] = 0;
  return out;
}

PoseApart Compare(const BodyBone* a, const BodyBone* b, const RestBone* rest, const int16_t* parents, size_t count, const uint8_t* skip) {
  PoseApart apart;
  std::vector<Stood> one, other;
  Stand(a, rest, parents, count, &one);
  Stand(b, rest, parents, count, &other);
  for (size_t i = 0; i < count; ++i) {
    if ((skip && skip[i]) || a[i].turn_is == BodyIs::Live || b[i].turn_is == BodyIs::Live) continue;
    ++apart.compared;
    const float degrees = DegreesApart(a[i].turn_is == BodyIs::Value ? a[i].turn : rest[i].turn, b[i].turn_is == BodyIs::Value ? b[i].turn : rest[i].turn);
    apart.degrees_in_all += degrees;
    if (degrees > apart.degrees) {
      apart.degrees = degrees;
      apart.turned = static_cast<int>(i);
    }
    float way = 0;
    for (int k = 0; k < 3; ++k) way += (one[i].place[k] - other[i].place[k]) * (one[i].place[k] - other[i].place[k]);
    way = std::sqrt(way) * 100.0f;
    if (way > apart.centimetres) {
      apart.centimetres = way;
      apart.moved = static_cast<int>(i);
    }
  }
  return apart;
}

}  // namespace gta6d
