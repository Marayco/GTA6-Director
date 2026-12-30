#include "core/pose_track.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "core/look_track.h"

namespace gta6d {
namespace {

constexpr float kDegrees = 57.29577951f;

const Item* ActorOf(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id && item.kind == ItemKind::Actor) return &item;
  }
  return nullptr;
}

// How a key is come to and left, kept by one that takes its place.
void KeepFeel(const PoseKey& from, PoseKey* to) {
  to->ease = from.ease;
  std::copy(std::begin(from.bends), std::end(from.bends), std::begin(to->bends));
}

float Length(const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
void Minus(const float a[3], const float b[3], float out[3]) {
  for (int i = 0; i < 3; ++i) out[i] = a[i] - b[i];
}
float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void Cross(const float a[3], const float b[3], float out[3]) {
  out[0] = a[1] * b[2] - a[2] * b[1];
  out[1] = a[2] * b[0] - a[0] * b[2];
  out[2] = a[0] * b[1] - a[1] * b[0];
}

bool Commit(Document* doc, const Item& who, std::vector<PoseTrack> pose, const std::string& what, std::string_view gesture) {
  SettlePose(&pose);
  if (pose == who.pose) return false;
  if (Item* edit = doc->EditItem(who.id, who.name + ": " + what, gesture)) edit->pose = std::move(pose);
  if (gesture.empty()) doc->EndGesture();
  return true;
}

std::string LabelOf(std::string_view joint) {
  const int k = PoseJointOf(joint);
  return k >= 0 ? PoseJoints()[static_cast<size_t>(k)].label : std::string(joint);
}

}  // namespace

const std::vector<PoseJointKind>& PoseJoints() {
  // The left side's mirror is the right side's and the other way about; a parent always comes before what hangs on it.
  static const std::vector<PoseJointKind> joints = {
      {"hips", "Hips", -1, 0, {"skel_pelvis"}},
      {"belly", "Belly", 0, 1, {"skel_spine0", "skel_spine1"}},
      {"chest", "Chest", 1, 2, {"skel_spine2", "skel_spine3"}},
      {"neck", "Neck", 2, 3, {"skel_neck1"}},
      {"head", "Head", 3, 4, {"skel_head"}},
      {"l-shoulder", "Left shoulder", 2, 9, {"skel_l_clavicle"}},
      {"l-arm", "Left upper arm", 5, 10, {"skel_l_upperarm"}},
      {"l-forearm", "Left forearm", 6, 11, {"skel_l_forearm"}},
      {"l-hand", "Left hand", 7, 12, {"skel_l_hand"}},
      {"r-shoulder", "Right shoulder", 2, 5, {"skel_r_clavicle"}},
      {"r-arm", "Right upper arm", 9, 6, {"skel_r_upperarm"}},
      {"r-forearm", "Right forearm", 10, 7, {"skel_r_forearm"}},
      {"r-hand", "Right hand", 11, 8, {"skel_r_hand"}},
      {"l-thigh", "Left thigh", 0, 17, {"skel_l_thigh"}},
      {"l-calf", "Left lower leg", 13, 18, {"skel_l_calf"}},
      {"l-foot", "Left foot", 14, 19, {"skel_l_foot"}},
      {"l-toes", "Left toes", 15, 20, {"skel_l_toe0"}},
      {"r-thigh", "Right thigh", 0, 13, {"skel_r_thigh"}},
      {"r-calf", "Right lower leg", 17, 14, {"skel_r_calf"}},
      {"r-foot", "Right foot", 18, 15, {"skel_r_foot"}},
      {"r-toes", "Right toes", 19, 16, {"skel_r_toe0"}},
      {"l-thumb", "Left thumb", 8, 26, {"skel_l_finger00", "skel_l_finger01", "skel_l_finger02"}},
      {"l-index", "Left index finger", 8, 27, {"skel_l_finger10", "skel_l_finger11", "skel_l_finger12"}},
      {"l-middle", "Left middle finger", 8, 28, {"skel_l_finger20", "skel_l_finger21", "skel_l_finger22"}},
      {"l-ring", "Left ring finger", 8, 29, {"skel_l_finger30", "skel_l_finger31", "skel_l_finger32"}},
      {"l-little", "Left little finger", 8, 30, {"skel_l_finger40", "skel_l_finger41", "skel_l_finger42"}},
      {"r-thumb", "Right thumb", 12, 21, {"skel_r_finger00", "skel_r_finger01", "skel_r_finger02"}},
      {"r-index", "Right index finger", 12, 22, {"skel_r_finger10", "skel_r_finger11", "skel_r_finger12"}},
      {"r-middle", "Right middle finger", 12, 23, {"skel_r_finger20", "skel_r_finger21", "skel_r_finger22"}},
      {"r-ring", "Right ring finger", 12, 24, {"skel_r_finger30", "skel_r_finger31", "skel_r_finger32"}},
      {"r-little", "Right little finger", 12, 25, {"skel_r_finger40", "skel_r_finger41", "skel_r_finger42"}},
      {"jaw", "Jaw", 4, 31, {"fb_jaw"}},
  };
  return joints;
}

int PoseJointOf(std::string_view key) {
  const std::vector<PoseJointKind>& joints = PoseJoints();
  for (size_t i = 0; i < joints.size(); ++i) {
    if (key == joints[i].key) return static_cast<int>(i);
  }
  return -1;
}

Quat QuatOfTurn(const float turn[3]) {
  const float degrees = Length(turn);
  if (!(degrees > 1e-5f)) return Quat{};
  const float half = degrees / kDegrees * 0.5f, s = std::sin(half) / degrees;
  return Quat{turn[0] * s, turn[1] * s, turn[2] * s, std::cos(half)};
}

void TurnOfQuat(const Quat& q, float turn[3]) {
  const float sign = q.w < 0 ? -1.0f : 1.0f;
  const float v[3] = {q.x * sign, q.y * sign, q.z * sign};
  const float s = Length(v);
  const float degrees = 2.0f * std::atan2(s, q.w * sign) * kDegrees;
  for (int i = 0; i < 3; ++i) turn[i] = s > 1e-7f ? v[i] / s * degrees : 0.0f;
}

Quat Times(const Quat& a, const Quat& b) {
  return Quat{a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
              a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

Quat Back(const Quat& q) { return Quat{-q.x, -q.y, -q.z, q.w}; }

void Turned(const Quat& q, const float v[3], float out[3]) {
  const float u[3] = {q.x, q.y, q.z};
  float t[3], c[3];
  Cross(u, v, t);
  for (float& one : t) one *= 2.0f;
  Cross(u, t, c);
  const float from[3] = {v[0], v[1], v[2]};
  for (int i = 0; i < 3; ++i) out[i] = from[i] + q.w * t[i] + c[i];
}

Quat Between(const float from[3], const float to[3]) {
  const float a = Length(from), b = Length(to);
  if (a < 1e-6f || b < 1e-6f) return Quat{};
  const float d = Dot(from, to) / (a * b);
  float axis[3];
  Cross(from, to, axis);
  if (d < -0.99999f) {   // straight about: any axis across it will do
    const float other[3] = {std::fabs(from[0]) < 0.8f * a ? 1.0f : 0.0f, std::fabs(from[0]) < 0.8f * a ? 0.0f : 1.0f, 0.0f};
    Cross(from, other, axis);
    const float n = Length(axis);
    return Quat{axis[0] / n, axis[1] / n, axis[2] / n, 0.0f};
  }
  Quat q{axis[0] / (a * b), axis[1] / (a * b), axis[2] / (a * b), 1.0f + d};
  const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  return Quat{q.x / n, q.y / n, q.z / n, q.w / n};
}

Quat FrameOf(const float a[3], const float b[3], const float c[3]) {
  float along[3], beside[3];
  Minus(b, a, along);
  Minus(c, a, beside);
  const float up[3] = {0, 1, 0}, side[3] = {1, 0, 0};
  const Quat first = Between(up, along);
  // Then about that line until the third point lies on the side.
  float now[3], across[3];
  Turned(first, side, now);
  const float n = Length(along);
  if (n < 1e-6f) return first;
  for (float& v : along) v /= n;
  const float d = Dot(beside, along);
  for (int i = 0; i < 3; ++i) across[i] = beside[i] - along[i] * d;
  if (Length(across) < 1e-6f) return first;
  float turn[3];
  Cross(now, across, turn);
  const float degrees = std::atan2(Dot(turn, along), Dot(now, across)) * kDegrees;
  for (int i = 0; i < 3; ++i) turn[i] = along[i] * degrees;
  return Times(QuatOfTurn(turn), first);
}

void NearestTurn(const float near[3], float turn[3]) {
  float degrees = Length(turn);
  float axis[3];
  if (degrees < 1e-4f) {   // no turn, or a whole one: about the axis it was turned about
    const float n = Length(near);
    if (n < 1e-4f) return;
    for (int i = 0; i < 3; ++i) axis[i] = near[i] / n;
    degrees = 0;
  } else {
    for (int i = 0; i < 3; ++i) axis[i] = turn[i] / degrees;
  }
  // The same turn is any number of whole turns more about its axis: the one nearest along that axis.
  const float along = Dot(near, axis);
  const float best = degrees + 360.0f * std::round((along - degrees) / 360.0f);
  for (int i = 0; i < 3; ++i) turn[i] = axis[i] * best;
}

std::vector<LookKey> NumberKeys(const PoseTrack& track, int number) {
  std::vector<LookKey> keys;
  keys.reserve(track.keys.size());
  for (const PoseKey& key : track.keys) {
    keys.push_back(LookKey{key.frame, number < 3 ? key.turn[number] : key.move[number - 3], key.ease, key.bends[number]});
  }
  return keys;
}

namespace {

float PoseChannelValue(const PoseKey& key, int number) {
  return number < 3 ? key.turn[number] : key.move[number - 3];
}

size_t PoseKeyBefore(const std::vector<PoseKey>& keys, double frame) {
  if (keys.size() <= 2) return 0;
  const auto after = std::upper_bound(keys.begin() + 1, keys.end() - 1, frame,
                                      [](double f, const PoseKey& k) { return f < k.frame; });
  return static_cast<size_t>(after - keys.begin()) - 1;
}

double PosePlainSlope(const std::vector<PoseKey>& keys, size_t idx, int number) {
  if (idx == 0) {
    const double dx = keys[1].frame - keys[0].frame;
    return dx > 0 ? (PoseChannelValue(keys[1], number) - PoseChannelValue(keys[0], number)) / dx : 0.0;
  }
  if (idx + 1 >= keys.size()) {
    const double dx = keys[idx].frame - keys[idx - 1].frame;
    return dx > 0 ? (PoseChannelValue(keys[idx], number) - PoseChannelValue(keys[idx - 1], number)) / dx : 0.0;
  }
  const double dx0 = keys[idx].frame - keys[idx - 1].frame;
  const double dx1 = keys[idx + 1].frame - keys[idx].frame;
  if (dx0 <= 0 || dx1 <= 0) return 0.0;
  const double d0 = (PoseChannelValue(keys[idx], number) - PoseChannelValue(keys[idx - 1], number)) / dx0;
  const double d1 = (PoseChannelValue(keys[idx + 1], number) - PoseChannelValue(keys[idx], number)) / dx1;
  if (d0 * d1 <= 0.0) return 0.0;
  const double w0 = 2.0 * dx1 + dx0;
  const double w1 = dx1 + 2.0 * dx0;
  return (w0 + w1) / (w0 / d0 + w1 / d1);
}

bool PoseBent(const PoseKey& a, const PoseKey& b, int number) {
  return a.ease != KeyEase::Hold && (a.bends[number].out_reach > 0 || b.bends[number].in_reach > 0);
}

BendSpan PoseSpanOf(const std::vector<PoseKey>& keys, size_t i, int number) {
  const PoseKey& a = keys[i];
  const PoseKey& b = keys[i + 1];
  BendSpan span;
  span.from = PoseChannelValue(a, number);
  span.to = PoseChannelValue(b, number);
  span.length = b.frame - a.frame;
  const bool straight = a.ease == KeyEase::Linear || b.ease == KeyEase::Linear;
  const double chord = span.length > 0 ? (span.to - span.from) / span.length : 0.0;
  if (a.bends[number].out_reach > 0) {
    span.out_slope = a.bends[number].out_slope;
    span.out_reach = a.bends[number].out_reach;
  } else {
    span.out_slope = straight ? chord : a.ease == KeyEase::Ease || a.ease == KeyEase::EaseOut ? 0.0 : PosePlainSlope(keys, i, number);
  }
  if (b.bends[number].in_reach > 0) {
    span.in_slope = b.bends[number].in_slope;
    span.in_reach = b.bends[number].in_reach;
  } else {
    span.in_slope = straight ? chord : b.ease == KeyEase::Ease || b.ease == KeyEase::EaseIn ? 0.0 : PosePlainSlope(keys, i + 1, number);
  }
  return span;
}

// Gives a key about to be put into a track the handles that keep every number with handles running as it does.
void KeepBends(PoseTrack* track, PoseKey* key) {
  for (int number = 0; number < 6; ++number) {
    std::vector<LookKey> keys = NumberKeys(*track, number);
    if (!BentAt(keys, key->frame) || !InsertLookKey(&keys, key->frame)) continue;
    size_t k = 0;
    for (const LookKey& one : keys) {
      if (one.frame == key->frame) {
        key->bends[number] = one.bend;
      } else {
        track->keys[k++].bends[number] = one.bend;
      }
    }
  }
}

}  // namespace

const PoseTrack* TrackOf(const Item& actor, std::string_view joint) {
  for (const PoseTrack& track : actor.pose) {
    if (track.joint == joint) return &track;
  }
  return nullptr;
}

bool PoseAt(const PoseTrack& track, double frame, float turn[3], float move[3]) {
  for (int i = 0; i < 3; ++i) turn[i] = move[i] = 0.0f;
  if (track.keys.empty()) return false;
  const bool moves = std::any_of(track.keys.begin(), track.keys.end(),
                                 [](const PoseKey& key) { return key.move[0] != 0 || key.move[1] != 0 || key.move[2] != 0; });
  if (track.keys.size() == 1 || frame <= track.keys.front().frame) {
    for (int c = 0; c < 3; ++c) {
      turn[c] = track.keys.front().turn[c];
      if (moves) move[c] = track.keys.front().move[c];
    }
    return true;
  }
  if (frame >= track.keys.back().frame) {
    for (int c = 0; c < 3; ++c) {
      turn[c] = track.keys.back().turn[c];
      if (moves) move[c] = track.keys.back().move[c];
    }
    return true;
  }
  const size_t i = PoseKeyBefore(track.keys, frame);
  const PoseKey& a = track.keys[i];
  const PoseKey& b = track.keys[i + 1];
  const double span = static_cast<double>(b.frame - a.frame);
  if (span <= 0.0 || a.ease == KeyEase::Hold) {
    for (int c = 0; c < 3; ++c) {
      turn[c] = a.turn[c];
      if (moves) move[c] = a.move[c];
    }
    return true;
  }
  const double u = std::clamp((frame - a.frame) / span, 0.0, 1.0);
  const bool linear = a.ease == KeyEase::Linear || b.ease == KeyEase::Linear;
  const double u2 = u * u;
  const double u3 = u2 * u;
  const double h00 = 2.0 * u3 - 3.0 * u2 + 1.0;
  const double h10 = u3 - 2.0 * u2 + u;
  const double h01 = -2.0 * u3 + 3.0 * u2;
  const double h11 = u3 - u2;
  const int channels = moves ? 6 : 3;
  for (int c = 0; c < channels; ++c) {
    float* const dst = c < 3 ? &turn[c] : &move[c - 3];
    if (PoseBent(a, b, c)) {
      *dst = static_cast<float>(BendAt(PoseSpanOf(track.keys, i, c), frame - a.frame));
      continue;
    }
    const double va = PoseChannelValue(a, c);
    const double vb = PoseChannelValue(b, c);
    if (linear) {
      *dst = static_cast<float>(va + (vb - va) * u);
      continue;
    }
    const BendSpan plain = PoseSpanOf(track.keys, i, c);
    const double m0 = plain.out_slope * span;
    const double m1 = plain.in_slope * span;
    *dst = static_cast<float>(h00 * va + h10 * m0 + h01 * vb + h11 * m1);
  }
  return true;
}

void SettlePose(std::vector<PoseTrack>* pose) {
  std::vector<PoseTrack> kept;
  for (PoseTrack& track : *pose) {
    if (track.joint.empty()) continue;
    // Two entries of one joint are one: the later keys win their frames.
    auto same = std::find_if(kept.begin(), kept.end(), [&](const PoseTrack& other) { return other.joint == track.joint; });
    if (same == kept.end()) {
      kept.push_back(PoseTrack{track.joint, {}});
      same = kept.end() - 1;
    }
    same->keys.insert(same->keys.end(), track.keys.begin(), track.keys.end());
  }
  for (PoseTrack& track : kept) {
    for (PoseKey& key : track.keys) {
      key.frame = std::max(0, key.frame);
      for (float& v : key.turn) v = std::isfinite(v) ? std::clamp(v, -kPoseMostTurn, kPoseMostTurn) : 0.0f;
      for (float& v : key.move) v = std::isfinite(v) ? std::clamp(v, -kPoseMostMove, kPoseMostMove) : 0.0f;
      for (KeyBend& bend : key.bends) bend = CleanBend(bend);
    }
    std::stable_sort(track.keys.begin(), track.keys.end(), [](const PoseKey& a, const PoseKey& b) { return a.frame < b.frame; });
    std::vector<PoseKey> keys;
    for (const PoseKey& key : track.keys) {
      if (!keys.empty() && keys.back().frame == key.frame) keys.pop_back();
      keys.push_back(key);
    }
    track.keys = std::move(keys);
  }
  kept.erase(std::remove_if(kept.begin(), kept.end(), [](const PoseTrack& track) { return track.keys.empty(); }), kept.end());
  const auto place = [](const PoseTrack& track) {
    const int k = PoseJointOf(track.joint);
    return k < 0 ? static_cast<int>(PoseJoints().size()) : k;
  };
  std::stable_sort(kept.begin(), kept.end(), [&](const PoseTrack& a, const PoseTrack& b) { return place(a) < place(b); });
  *pose = std::move(kept);
}

bool InsertPoseKey(PoseTrack* track, int frame, bool bent_only) {
  if (track->keys.size() < 2 || frame <= track->keys.front().frame || frame >= track->keys.back().frame) return false;
  const size_t idx = PoseKeyBefore(track->keys, frame);
  if (track->keys[idx].frame == frame) return false;
  bool bent = false;
  for (int number = 0; number < 6; ++number) bent = bent || PoseBent(track->keys[idx], track->keys[idx + 1], number);
  if (bent_only && !bent) return false;
  PoseKey key;
  key.frame = frame;
  if (const KeyEase from = track->keys[idx].ease; from == KeyEase::Hold || from == KeyEase::Linear) key.ease = from;   // what is cut stays straight
  PoseAt(*track, frame, key.turn, key.move);
  if (bent) KeepBends(track, &key);
  track->keys.insert(track->keys.begin() + static_cast<std::ptrdiff_t>(idx) + 1, key);
  return true;
}

void TrimPose(std::vector<PoseTrack>* pose, int first, int end) {
  for (PoseTrack& track : *pose) {
    // A stretch with handles is cut where it runs, so that what is left of it runs as it did.
    for (const int cut : {first, end - 1}) InsertPoseKey(&track, cut, true);
    std::vector<PoseKey> kept;
    if (first > 0 && !track.keys.empty() && track.keys.front().frame < first &&
        std::none_of(track.keys.begin(), track.keys.end(), [&](const PoseKey& key) { return key.frame == first; })) {
      PoseKey begins;
      for (const PoseKey& key : track.keys) {
        if (key.frame <= first) begins.ease = key.ease;
      }
      PoseAt(track, first, begins.turn, begins.move);
      kept.push_back(begins);
    }
    for (PoseKey key : track.keys) {
      if (key.frame < first || (key.frame == first && !kept.empty())) continue;
      // The first key past the end stays: without it the last stretch would run otherwise.
      const bool past = key.frame >= end;
      if (past && !kept.empty() && kept.back().frame >= end - 1 - first) break;
      if (past) {
        PoseKey ends = key;
        ends.frame = end - 1 - first;
        PoseAt(track, end - 1, ends.turn, ends.move);
        kept.push_back(ends);
        break;
      }
      key.frame -= first;
      kept.push_back(key);
    }
    track.keys = std::move(kept);
  }
  SettlePose(pose);
}

void ShiftPose(std::vector<PoseTrack>* pose, int frames) {
  for (PoseTrack& track : *pose) {
    for (PoseKey& key : track.keys) key.frame += frames;
  }
}

void MirrorTurn(int joint, float turn[3], float move[3]) {
  const std::vector<PoseJointKind>& joints = PoseJoints();
  if (joint < 0 || joint >= static_cast<int>(joints.size())) return;
  // Across the body is every joint's own z (measured on a standing person, each against its other side's), and the jaw's x.
  const bool jaw = std::string_view(joints[static_cast<size_t>(joint)].key) == "jaw";
  turn[jaw ? 2 : 0] *= -1;
  turn[1] = -turn[1];
  move[0] = -move[0];
}

void ReachWith(const float a[3], const float b[3], const float c[3], const float target[3], Quat* first, Quat* second) {
  float upper[3], lower[3], reach[3], now[3];
  Minus(b, a, upper);
  Minus(c, b, lower);
  Minus(target, a, reach);
  Minus(c, a, now);
  const float u = Length(upper), l = Length(lower), was = Length(now);
  *first = *second = Quat{};
  if (u < 1e-4f || l < 1e-4f || Length(reach) < 1e-4f) return;
  // How far the hand is from the shoulder: never quite the limb's whole length, so that the elbow keeps its side.
  const float far_ = std::clamp(Length(reach), std::fabs(u - l) + 1e-3f, (u + l) * 0.9995f);
  // The elbow opens or closes about the axis it bends on now.
  float axis[3];
  Cross(upper, lower, axis);
  if (Length(axis) < 1e-4f * u * l) {   // a straight limb: bent towards the target
    Cross(upper, reach, axis);
    if (Length(axis) < 1e-5f) {
      const float any[3] = {std::fabs(upper[0]) < 0.8f * u ? 1.0f : 0.0f, std::fabs(upper[0]) < 0.8f * u ? 0.0f : 1.0f, 0.0f};
      Cross(upper, any, axis);
    }
  }
  const float n = Length(axis);
  for (float& v : axis) v /= n;
  const auto inside = [&](float d) { return std::acos(std::clamp((u * u + l * l - d * d) / (2 * u * l), -1.0f, 1.0f)); };
  const float open = (inside(was) - inside(far_)) * kDegrees;   // more bent: a greater turn from upper to lower
  const float bend[3] = {axis[0] * open, axis[1] * open, axis[2] * open};
  *second = QuatOfTurn(bend);
  float after[3], hand[3];
  Turned(*second, lower, after);
  for (int i = 0; i < 3; ++i) hand[i] = upper[i] + after[i];
  *first = Between(hand, reach);
}

std::vector<JointTurn> PoseNow(const std::vector<PoseTrack>& pose, double frame) {
  std::vector<JointTurn> now;
  for (const PoseTrack& track : pose) {
    JointTurn one;
    one.joint = track.joint;
    if (PoseAt(track, frame, one.turn, one.move)) now.push_back(std::move(one));
  }
  return now;
}

std::vector<int> PoseFrames(const std::vector<PoseTrack>& pose) {
  std::vector<int> frames;
  for (const PoseTrack& track : pose) {
    for (const PoseKey& key : track.keys) frames.push_back(key.frame);
  }
  std::sort(frames.begin(), frames.end());
  frames.erase(std::unique(frames.begin(), frames.end()), frames.end());
  return frames;
}

std::vector<JointTurn> DragJoint(const PosedBody& body, const std::vector<PoseTrack>& pose, double frame, int joint,
                                 const float target[3]) {
  const std::vector<PoseJointKind>& kinds = PoseJoints();
  if (joint < 0 || joint >= static_cast<int>(kinds.size()) || body.joints.size() != kinds.size()) return {};
  const auto place = [&](int j) -> const JointPlace& { return body.joints[static_cast<size_t>(j)]; };
  const auto was = [&](int j) {
    JointTurn now;
    now.joint = kinds[static_cast<size_t>(j)].key;
    for (const PoseTrack& track : pose) {
      if (track.joint == now.joint) PoseAt(track, frame, now.turn, now.move);
    }
    return now;
  };
  // The bone's own turn t stands before its turn in the world w: w = rest * t. Turned by f in the world it is
  // f * w = rest * (t * w^-1 * f * w).
  const auto turned = [&](int j, const Quat& f) {
    JointTurn now = was(j);
    const float near[3] = {now.turn[0], now.turn[1], now.turn[2]};
    const Quat& w = place(j).turn;
    TurnOfQuat(Times(QuatOfTurn(near), Times(Back(w), Times(f, w))), now.turn);
    NearestTurn(near, now.turn);
    return now;
  };
  if (!place(joint).there) return {};
  const int above = kinds[static_cast<size_t>(joint)].parent;
  if (above < 0) {
    JointTurn now = was(joint);
    float by[3], in_root[3];
    Minus(target, place(joint).at, by);
    Turned(Back(body.root), by, in_root);
    for (int i = 0; i < 3; ++i) now.move[i] += in_root[i];
    return {now};
  }
  if (!place(above).there) return {};
  const std::string_view key = kinds[static_cast<size_t>(joint)].key;
  if (key == "l-hand" || key == "r-hand" || key == "l-foot" || key == "r-foot") {
    const int first = kinds[static_cast<size_t>(above)].parent;
    if (!place(first).there) return {};
    Quat upper, lower;
    ReachWith(place(first).at, place(above).at, place(joint).at, target, &upper, &lower);
    return {turned(first, upper), turned(above, lower)};
  }
  float from[3], to[3];
  Minus(place(joint).at, place(above).at, from);
  Minus(target, place(above).at, to);
  if (Length(from) < 1e-3f || Length(to) < 1e-3f) return {};
  float way[3];
  TurnOfQuat(Between(from, to), way);
  // Two bones share the turn of the belly and of the chest: the upper one moves only what is above it, half as much.
  if (kinds[static_cast<size_t>(above)].bones[1]) {
    for (float& v : way) v *= 4.0f / 3.0f;
  }
  return {turned(above, QuatOfTurn(way))};
}

void TurnAt(PosedBody* body, int joint, const Quat& by) {
  const std::vector<PoseJointKind>& kinds = PoseJoints();
  if (joint < 0 || joint >= static_cast<int>(kinds.size()) || body->joints.size() != kinds.size()) return;
  std::vector<bool> along(kinds.size(), false);
  along[static_cast<size_t>(joint)] = true;
  const float at[3] = {body->joints[static_cast<size_t>(joint)].at[0], body->joints[static_cast<size_t>(joint)].at[1],
                       body->joints[static_cast<size_t>(joint)].at[2]};
  for (size_t j = static_cast<size_t>(joint); j < kinds.size(); ++j) {
    if (kinds[j].parent >= 0 && along[static_cast<size_t>(kinds[j].parent)]) along[j] = true;
    if (!along[j]) continue;
    JointPlace& place = body->joints[j];
    float from[3], to[3];
    Minus(place.at, at, from);
    Turned(by, from, to);
    for (int i = 0; i < 3; ++i) place.at[i] = at[i] + to[i];
    place.turn = Times(by, place.turn);
  }
}

void MoveWhole(PosedBody* body, const float about[3], float degrees, const float move[3]) {
  const float turn[3] = {0, degrees, 0};
  const Quat by = QuatOfTurn(turn);
  body->root = Times(by, body->root);
  for (JointPlace& place : body->joints) {
    float from[3], to[3];
    Minus(place.at, about, from);
    Turned(by, from, to);
    for (int i = 0; i < 3; ++i) place.at[i] = about[i] + to[i] + move[i];
    place.turn = Times(by, place.turn);
  }
}

std::vector<JointTurn> TurnsTo(const PosedBody& from, const PosedBody& to, const std::vector<PoseTrack>& pose, double frame) {
  std::vector<JointTurn> turns;
  const std::vector<PoseJointKind>& kinds = PoseJoints();
  if (from.joints.size() != kinds.size() || to.joints.size() != kinds.size()) return turns;
  for (size_t j = 0; j < kinds.size(); ++j) {
    if (!from.joints[j].there || !to.joints[j].there) continue;
    // What it hangs on has turned it by p, so its own turn t is t * w^-1 * p^-1 * w' now (see DragJoint).
    const int above = kinds[j].parent;
    const Quat p = above < 0 ? Times(to.root, Back(from.root))
                             : Times(to.joints[static_cast<size_t>(above)].turn, Back(from.joints[static_cast<size_t>(above)].turn));
    const Quat more = Times(Back(from.joints[j].turn), Times(Back(p), to.joints[j].turn));
    float by[3];
    TurnOfQuat(more, by);
    if (Length(by) < 0.05f) continue;
    JointTurn now;
    now.joint = kinds[j].key;
    for (const PoseTrack& track : pose) {
      if (track.joint == now.joint) PoseAt(track, frame, now.turn, now.move);
    }
    const float near[3] = {now.turn[0], now.turn[1], now.turn[2]};
    TurnOfQuat(Times(QuatOfTurn(near), more), now.turn);
    NearestTurn(near, now.turn);
    turns.push_back(std::move(now));
  }
  return turns;
}

std::vector<PoseTrack> PoseWith(std::vector<PoseTrack> pose, int frame, const std::vector<JointTurn>& turns) {
  const std::vector<int> frames = PoseFrames(pose);
  const bool moves = frames.size() > 1;
  const int at = frames.size() == 1 ? frames.front() : std::max(0, frame);
  for (const JointTurn& turn : turns) {
    auto track = std::find_if(pose.begin(), pose.end(), [&](const PoseTrack& one) { return one.joint == turn.joint; });
    if (track == pose.end()) {
      PoseTrack fresh;
      fresh.joint = turn.joint;
      if (moves) {
        for (int other : frames) {
          PoseKey rest;
          rest.frame = other;
          // Where all that is keyed there holds, it does too: a pose for one clip alone stays one.
          const bool holds = std::none_of(pose.begin(), pose.end(), [&](const PoseTrack& one) {
            return std::any_of(one.keys.begin(), one.keys.end(), [&](const PoseKey& key) { return key.frame == other && key.ease != KeyEase::Hold; });
          });
          if (holds) rest.ease = KeyEase::Hold;
          fresh.keys.push_back(rest);
        }
      }
      pose.push_back(std::move(fresh));
      track = pose.end() - 1;
    }
    PoseKey key;
    key.frame = at;
    for (const PoseKey& one : track->keys) {
      if (one.frame == at) KeepFeel(one, &key);
    }
    std::copy(turn.turn, turn.turn + 3, key.turn);
    std::copy(turn.move, turn.move + 3, key.move);
    track->keys.push_back(key);   // the later of two at a frame stays
  }
  SettlePose(&pose);
  return pose;
}

bool TurnJoints(Document* doc, int actor, int frame, const std::vector<JointTurn>& turns, std::string_view gesture) {
  const Item* who = ActorOf(*doc, actor);
  if (!who || turns.empty()) return false;
  if (std::any_of(turns.begin(), turns.end(), [](const JointTurn& turn) { return turn.joint.empty(); })) return false;
  return Commit(doc, *who, PoseWith(who->pose, frame, turns), turns.size() == 1 ? LabelOf(turns.front().joint) + " turned" : "posed", gesture);
}

bool KeyPose(Document* doc, int actor, int frame) {
  const Item* who = ActorOf(*doc, actor);
  if (!who || who->pose.empty()) return false;
  std::vector<PoseTrack> pose = who->pose;
  for (PoseTrack& track : pose) {
    if (std::any_of(track.keys.begin(), track.keys.end(), [&](const PoseKey& key) { return key.frame == frame; })) continue;
    PoseKey key;
    key.frame = std::max(0, frame);
    for (const PoseKey& one : track.keys) {
      if (one.frame <= frame) key.ease = one.ease;
    }
    PoseAt(track, frame, key.turn, key.move);
    KeepBends(&track, &key);
    track.keys.push_back(key);
  }
  return Commit(doc, *who, std::move(pose), "pose keyed", {});
}

bool MovePoseKeys(Document* doc, int actor, int from, int to, std::string_view gesture) {
  const Item* who = ActorOf(*doc, actor);
  if (!who || from == to || to < 0) return false;
  std::vector<PoseTrack> pose = who->pose;
  for (PoseTrack& track : pose) {
    for (const PoseKey& key : track.keys) {
      if (key.frame == to) return false;   // never over another
    }
    for (PoseKey& key : track.keys) {
      if (key.frame == from) key.frame = to;
    }
  }
  return Commit(doc, *who, std::move(pose), "pose key moved", gesture);
}

bool MirrorPose(Document* doc, int actor, int frame) {
  const Item* who = ActorOf(*doc, actor);
  if (!who || who->pose.empty()) return false;
  std::vector<JointTurn> now = PoseNow(who->pose, frame), other;
  const std::vector<PoseJointKind>& kinds = PoseJoints();
  const auto add = [&](const std::string& joint) -> JointTurn& {
    for (JointTurn& one : other) {
      if (one.joint == joint) return one;
    }
    other.push_back(JointTurn{});
    other.back().joint = joint;
    return other.back();
  };
  for (const JointTurn& one : now) {
    const int joint = PoseJointOf(one.joint);
    if (joint < 0) continue;   // a bone by its own name has no other side known
    add(one.joint);            // as the clip has it, unless the other side brings something
    JointTurn& there = add(kinds[static_cast<size_t>(kinds[static_cast<size_t>(joint)].mirror)].key);
    std::copy(one.turn, one.turn + 3, there.turn);
    std::copy(one.move, one.move + 3, there.move);
    MirrorTurn(joint, there.turn, there.move);
  }
  return TurnJoints(doc, actor, frame, other);
}

bool SetPose(Document* doc, int actor, std::string_view joint, int frame, const float turn[3], const float move[3],
             std::string_view gesture) {
  const Item* who = ActorOf(*doc, actor);
  if (!who || joint.empty()) return false;
  std::vector<PoseTrack> pose = who->pose;
  auto track = std::find_if(pose.begin(), pose.end(), [&](const PoseTrack& one) { return one.joint == joint; });
  if (track == pose.end()) {
    pose.push_back(PoseTrack{std::string(joint), {}});
    track = pose.end() - 1;
  }
  PoseKey key;
  key.frame = frame;
  for (const PoseKey& one : track->keys) {
    if (one.frame == frame) KeepFeel(one, &key);
  }
  for (int i = 0; i < 3; ++i) {
    key.turn[i] = turn[i];
    key.move[i] = move ? move[i] : 0.0f;
  }
  track->keys.push_back(key);
  return Commit(doc, *who, std::move(pose), LabelOf(joint) + " turned", gesture);
}

bool RemovePoseKey(Document* doc, int actor, std::string_view joint, int frame) {
  const Item* who = ActorOf(*doc, actor);
  if (!who) return false;
  std::vector<PoseTrack> pose = who->pose;
  for (PoseTrack& track : pose) {
    if (track.joint != joint) continue;
    track.keys.erase(std::remove_if(track.keys.begin(), track.keys.end(), [&](const PoseKey& key) { return key.frame == frame; }),
                     track.keys.end());
  }
  return Commit(doc, *who, std::move(pose), LabelOf(joint) + " key removed", {});
}

bool RemovePoseKeysAt(Document* doc, int actor, int frame) {
  const Item* who = ActorOf(*doc, actor);
  if (!who) return false;
  std::vector<PoseTrack> pose = who->pose;
  for (PoseTrack& track : pose) {
    track.keys.erase(std::remove_if(track.keys.begin(), track.keys.end(), [&](const PoseKey& key) { return key.frame == frame; }),
                     track.keys.end());
  }
  return Commit(doc, *who, std::move(pose), "pose key removed", {});
}

bool ClearPose(Document* doc, int actor, std::string_view joint) {
  const Item* who = ActorOf(*doc, actor);
  if (!who) return false;
  std::vector<PoseTrack> pose;
  for (const PoseTrack& track : who->pose) {
    if (!joint.empty() && track.joint != joint) pose.push_back(track);
  }
  return Commit(doc, *who, std::move(pose), joint.empty() ? "pose taken off" : LabelOf(joint) + " as the clip has it", {});
}

}  // namespace gta6d
