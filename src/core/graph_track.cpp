#include "core/graph_track.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "core/camera_track.h"
#include "core/day_time.h"
#include "core/fly_camera.h"
#include "core/own_light.h"
#include "core/pose_track.h"

namespace gta6d {
namespace {

constexpr double kDegrees = 57.29577951308232;
constexpr double kNearlyHalfRound = 179.5;   // degrees from the key beside it, past which a turn would go the other way

const Item* ItemOf(const Shot& shot, int id) {
  for (const Item& item : shot.items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}
bool Asked(const std::vector<int>& frames, int frame) { return std::find(frames.begin(), frames.end(), frame) != frames.end(); }

bool Turns(const GraphTrack& track) {
  if (track.kind != GraphKind::Camera) return false;
  const ViewValue value = static_cast<ViewValue>(track.value);
  return value == ViewValue::Yaw || value == ViewValue::Roll;
}
// What one of the film's own numbers is in the graph's.
double Scale(const GraphTrack& track) {
  if (track.kind != GraphKind::Camera) return 1.0;
  const ViewValue value = static_cast<ViewValue>(track.value);
  return value == ViewValue::Yaw || value == ViewValue::Pitch || value == ViewValue::Roll ? kDegrees : 1.0;
}
KeyBend Scaled(KeyBend bend, double by) {
  bend.in_slope = static_cast<float>(bend.in_slope * by);
  bend.out_slope = static_cast<float>(bend.out_slope * by);
  return bend;
}

float* NumberOf(CameraView* view, int value) {
  switch (static_cast<ViewValue>(value)) {
    case ViewValue::X: return &view->position[0];
    case ViewValue::Y: return &view->position[1];
    case ViewValue::Z: return &view->position[2];
    case ViewValue::Yaw: return &view->yaw;
    case ViewValue::Pitch: return &view->pitch;
    case ViewValue::Roll: return &view->roll;
    case ViewValue::Fov: return &view->fov;
  }
  return &view->fov;
}
const float* NumberOf(const CameraView* view, int value) { return NumberOf(const_cast<CameraView*>(view), value); }

const std::vector<LookKey>* LookKeysIn(const Shot& shot, const GraphTrack& track) {
  if (track.kind == GraphKind::Look) return &LookKeysOf(shot, static_cast<LookChannel>(track.value));
  if (track.kind == GraphKind::Light) {
    const Item* item = ItemOf(shot, track.item);
    if (item && item->kind == ItemKind::Light) return &LightKeysOf(*item, static_cast<LightValue>(track.value));
  }
  if (track.kind == GraphKind::Overlay) {
    if (const Overlay* overlay = OverlayOf(shot, track.item)) return &overlay->amount_keys;
  }
  return nullptr;
}
const PoseTrack* JointIn(const Shot& shot, const GraphTrack& track) {
  const Item* item = track.kind == GraphKind::Pose ? ItemOf(shot, track.item) : nullptr;
  return item ? TrackOf(*item, track.joint) : nullptr;
}
bool Optical(const Shot& shot, const GraphTrack& track) {
  return track.kind == GraphKind::Look && track.value == static_cast<int>(LookChannel::DofFocus) && shot.optical_pull;
}

// The time of day, whose keys are drawn as it runs on past midnight (core/day_time.h).
bool IsHour(const GraphTrack& track) { return track.kind == GraphKind::Look && track.value == static_cast<int>(LookChannel::Hour); }
constexpr double kNearlyADay = 23.98;   // hours from a key to the next, past which it would be on the day before

// The shot to change, once there is something to change: its look, speed and overlays are its own, the rest is on an item.
Shot* Edited(Document* doc, const GraphTrack& track, const char* label, std::string_view gesture) {
  if (track.kind == GraphKind::Overlay) return doc->EditShot(label, gesture);
  if (track.item != 0 && !doc->EditItem(track.item, label, gesture)) return nullptr;
  if (track.item != 0) return const_cast<Shot*>(&doc->shot());
  return doc->EditShot(label, gesture);
}

template <typename Key>
int MoveKeysOf(const std::vector<Key>& keys, const std::vector<int>& frames, int delta, int length) {
  int first = -1, last = -1;
  for (const Key& key : keys) {
    if (!Asked(frames, key.frame)) continue;
    if (first < 0) first = key.frame;
    last = key.frame;
  }
  if (first < 0) return 0;
  delta = std::max(-first, std::min(delta, std::max(0, length - 1 - last)));
  for (const Key& stays : keys) {
    if (Asked(frames, stays.frame)) continue;
    for (const Key& goes : keys) {
      if (Asked(frames, goes.frame) && goes.frame + delta == stays.frame) return 0;
    }
  }
  return delta;
}
template <typename Key>
void Shift(std::vector<Key>* keys, const std::vector<int>& frames, int delta) {
  for (Key& key : *keys) {
    if (Asked(frames, key.frame)) key.frame += delta;
  }
  std::sort(keys->begin(), keys->end(), [](const Key& a, const Key& b) { return a.frame < b.frame; });
}
template <typename Key>
int Take(std::vector<Key>* keys, const std::vector<int>& frames) {
  const size_t before = keys->size();
  keys->erase(std::remove_if(keys->begin(), keys->end(), [&](const Key& key) { return Asked(frames, key.frame); }), keys->end());
  return static_cast<int>(before - keys->size());
}

// `change` on each of the track's lists of keys, whichever kind it is of; the camera's has its own way everywhere.
template <typename Change>
auto OnKeys(Shot* shot, const GraphTrack& track, Change&& change) {
  if (track.kind == GraphKind::Speed) return change(&shot->speed_keys);
  if (track.kind == GraphKind::Pose) {
    std::vector<PoseKey> none;
    PoseTrack* joint = const_cast<PoseTrack*>(JointIn(*shot, track));
    return change(joint ? &joint->keys : &none);
  }
  std::vector<LookKey> none;
  std::vector<LookKey>* keys = const_cast<std::vector<LookKey>*>(LookKeysIn(*shot, track));
  return change(keys ? keys : &none);
}

KeyBend* BendOf(LookKey* key, int) { return &key->bend; }
KeyBend* BendOf(SpeedKey* key, int) { return &key->bend; }
KeyBend* BendOf(PoseKey* key, int value) { return &key->bends[value]; }
void Put(LookKey* key, int, float value) { key->value = value; }
void Put(SpeedKey* key, int, float value) { key->speed = value; }
void Put(PoseKey* key, int number, float value) { (number < 3 ? key->turn[number] : key->move[number - 3]) = value; }

}  // namespace

std::vector<GraphTrack> GraphTracks(const Shot& shot, int camera) {
  std::vector<GraphTrack> tracks;
  if (const Item* item = ItemOf(shot, camera); item && item->kind == ItemKind::Camera && !IsPlayerView(*item) && !item->views.empty()) {
    for (const ViewValue value : {ViewValue::Pitch, ViewValue::Yaw, ViewValue::Roll, ViewValue::Fov, ViewValue::X, ViewValue::Y, ViewValue::Z}) {
      if (FliesValue(item->rig, value)) tracks.push_back({GraphKind::Camera, camera, static_cast<int>(value), {}});
    }
  }
  for (int i = 0; i < kLookChannelCount; ++i) {
    if (!LookKeysOf(shot, static_cast<LookChannel>(i)).empty()) tracks.push_back({GraphKind::Look, 0, i, {}});
  }
  if (!shot.speed_keys.empty()) tracks.push_back({GraphKind::Speed, 0, 0, {}});
  for (const Overlay& overlay : shot.overlays) {
    if (!overlay.amount_keys.empty()) tracks.push_back({GraphKind::Overlay, overlay.id, 0, {}});
  }
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Actor) continue;
    for (const PoseTrack& joint : item.pose) {
      for (int number = 0; number < 6; ++number) {
        // The moves only of a joint that is moved anywhere: nearly always none but the hips.
        if (number >= 3 && std::none_of(joint.keys.begin(), joint.keys.end(), [&](const PoseKey& key) { return key.move[number - 3] != 0; })) continue;
        tracks.push_back({GraphKind::Pose, item.id, number, joint.joint});
      }
    }
  }
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Light) continue;
    for (const LightValue value : {LightValue::Bright, LightValue::Reach}) {
      if (!LightKeysOf(item, value).empty()) tracks.push_back({GraphKind::Light, item.id, static_cast<int>(value), {}});
    }
  }
  return tracks;
}

GraphLimits LimitsOf(const GraphTrack& track) {
  constexpr double kFar = 1e6;
  switch (track.kind) {
    case GraphKind::Camera:
      switch (static_cast<ViewValue>(track.value)) {
        case ViewValue::X:
        case ViewValue::Y:
        case ViewValue::Z: return {-kFar, kFar, 0.5, "%.2f m"};
        case ViewValue::Yaw:
        case ViewValue::Roll: return {-kFar, kFar, 4.0, "%.1f\xC2\xB0"};
        case ViewValue::Pitch: return {-88.9, 88.9, 4.0, "%.1f\xC2\xB0"};
        case ViewValue::Fov: return {kLongestLens, kWidestLens, 4.0, "%.1f\xC2\xB0"};
      }
      break;
    case GraphKind::Look: {
      const LookChannel channel = static_cast<LookChannel>(track.value);
      if (channel == LookChannel::Hour) return {0.0, kFar, 1.0, "%.1f h"};
      GraphLimits limits;
      limits.least = ClampLookValue(channel, -1e9f);
      limits.most = ClampLookValue(channel, 1e9f);
      const double range = limits.most - limits.least;
      limits.narrowest = channel == LookChannel::DofFocus ? 1.0 : range * 0.05;
      limits.format = channel == LookChannel::DofFocus ? "%.2f m" : range >= 50.0 ? "%.0f" : "%.2f";
      return limits;
    }
    case GraphKind::Speed: return {kMinRampSpeed, kMaxRampSpeed, 0.2, "%.2f\xC3\x97"};
    case GraphKind::Light:
      if (static_cast<LightValue>(track.value) == LightValue::Reach) return {kLightReachLeast, kLightReachMost, 1.0, "%.1f m"};
      return {0.0, 1.0, 0.1, "%.2f"};
    case GraphKind::Pose:
      if (track.value >= 3) return {-kPoseMostMove, kPoseMostMove, 0.05, "%.2f m"};
      return {-kPoseMostTurn, kPoseMostTurn, 4.0, "%.0f\xC2\xB0"};
    case GraphKind::Overlay: return {0.0, 100.0, 5.0, "%.0f"};
  }
  return {};
}

const char* GraphValueName(const GraphTrack& track) {
  constexpr const char* kView[kViewValueCount] = {"Position X", "Height", "Position Z", "Pan", "Tilt", "Roll", "Field of view"};
  constexpr const char* kPose[6] = {"Turn X", "Turn Y", "Turn Z", "Move X", "Move Y", "Move Z"};
  switch (track.kind) {
    case GraphKind::Camera: return kView[std::clamp(track.value, 0, kViewValueCount - 1)];
    case GraphKind::Look: return LookChannelName(static_cast<LookChannel>(track.value));
    case GraphKind::Speed: return "Speed ramp";
    case GraphKind::Light: return LightValueTitle(static_cast<LightValue>(track.value));
    case GraphKind::Pose: return kPose[std::clamp(track.value, 0, 5)];
    case GraphKind::Overlay: return "Amount";
  }
  return "";
}

std::vector<GraphKey> GraphKeys(const Shot& shot, const GraphTrack& track, int fps) {
  std::vector<GraphKey> out;
  if (track.kind == GraphKind::Camera) {
    const Item* item = ItemOf(shot, track.item);
    if (!item || item->kind != ItemKind::Camera || IsPlayerView(*item)) return out;
    const float rate = static_cast<float>(std::max(1, fps));
    const CameraPath path = PathOf(*item, fps);
    const size_t count = std::min(item->keys.size(), item->views.size());
    if (path.size() != count) return out;
    const double scale = Scale(track);
    for (size_t i = 0; i < count; ++i) {
      GraphKey key;
      key.frame = item->keys[i];
      key.value = *NumberOf(&item->views[i], track.value) * scale;
      // The short way round from the key before, as the camera turns.
      if (Turns(track) && i > 0) key.value = out.back().value + std::remainder(key.value - out.back().value, 360.0);
      key.ease = item->views[i].ease;
      key.bent = item->views[i].bends[track.value].bent();
      key.own = Scaled(item->views[i].bends[track.value], scale);
      key.handles = Scaled(path.HandlesAt(i, static_cast<ViewValue>(track.value)), scale / rate);
      out.push_back(key);
    }
    return out;
  }
  if (track.kind == GraphKind::Speed) {
    for (size_t i = 0; i < shot.speed_keys.size(); ++i) {
      const SpeedKey& key = shot.speed_keys[i];
      out.push_back({key.frame, key.speed, key.ease, key.bend.bent(), key.bend, SpeedHandles(shot.speed_keys, i)});
    }
    return out;
  }
  std::vector<LookKey> keys;
  if (const PoseTrack* joint = JointIn(shot, track)) keys = NumberKeys(*joint, track.value);
  if (const std::vector<LookKey>* look = LookKeysIn(shot, track)) keys = IsHour(track) ? HoursUnwound(*look) : *look;
  for (size_t i = 0; i < keys.size(); ++i) {
    out.push_back({keys[i].frame, keys[i].value, keys[i].ease, keys[i].bend.bent(), keys[i].bend, LookHandles(keys, i, Optical(shot, track))});
  }
  return out;
}

std::function<double(double)> GraphCurve(const Shot& shot, const GraphTrack& track, int fps) {
  const GraphLimits limits = LimitsOf(track);
  if (track.kind == GraphKind::Camera) {
    const Item* item = ItemOf(shot, track.item);
    if (!item) return [](double) { return 0.0; };
    const float rate = static_cast<float>(std::max(1, fps));
    const double scale = Scale(track);
    const bool turns = Turns(track);
    const ViewValue value = static_cast<ViewValue>(track.value);
    // Its turns are drawn unwound, as its keys are.
    std::vector<GraphKey> keys = turns ? GraphKeys(shot, track, fps) : std::vector<GraphKey>();
    return [path = PathOf(*item, fps), keys = std::move(keys), rate, scale, turns, value](double frame) {
      FlyPose pose;
      float fov = 0;
      if (!path.Sample(static_cast<float>(frame) / rate, &pose, &fov)) return 0.0;
      CameraView view = ViewOf(pose, fov);
      double at = *NumberOf(&view, static_cast<int>(value)) * scale;
      if (turns && !keys.empty()) {
        // A stretch starts at its first key's own angle: what lies between is told from the key before, unwound.
        const auto after = std::upper_bound(keys.begin() + 1, keys.end(), frame,
                                            [](double f, const GraphKey& k) { return f < k.frame; });
        const size_t i = static_cast<size_t>(after - keys.begin()) - 1;
        const FlyPose& own_pose = path.keys()[i].pose;
        const double own = (value == ViewValue::Yaw ? own_pose.yaw : own_pose.roll) * scale;
        at += keys[i].value - own;
      }
      return at;
    };
  }
  if (track.kind == GraphKind::Speed) {
    return [keys = shot.speed_keys](double frame) { return static_cast<double>(SampleSpeedRamp(keys, frame)); };
  }
  std::vector<LookKey> keys;
  if (const PoseTrack* joint = JointIn(shot, track)) keys = NumberKeys(*joint, track.value);
  if (const std::vector<LookKey>* look = LookKeysIn(shot, track)) keys = IsHour(track) ? HoursUnwound(*look) : *look;
  return [keys = std::move(keys), optical = Optical(shot, track), limits](double frame) {
    float value = 0;
    SampleFocusCurve(keys, frame, optical, &value);
    return std::clamp(static_cast<double>(value), limits.least, limits.most);
  };
}

bool SetGraphValues(Document* doc, const GraphTrack& track, const std::vector<GraphValueAt>& values, std::string_view gesture) {
  const GraphLimits limits = LimitsOf(track);
  std::vector<GraphKey> keys = GraphKeys(doc->shot(), track, doc->film().fps);
  const std::vector<GraphKey> before = keys;
  // Turns are unwound from the first key on, and that may have gone round since the values asked for were read: all of them
  // by as many whole turns, so that what is dragged together stays together.
  double round = 0;
  bool found = !Turns(track);
  for (const GraphValueAt& set : values) {
    for (const GraphKey& key : keys) {
      if (found || key.frame != set.frame || !std::isfinite(set.value)) continue;
      round = 360.0 * std::round((key.value - set.value) / 360.0);
      found = true;
    }
  }
  for (const GraphValueAt& set : values) {
    for (GraphKey& key : keys) {
      if (key.frame != set.frame || !std::isfinite(set.value)) continue;
      // Dragged in time alone it keeps its value, past the limits too: the lens of an older film.
      if (set.value + round != key.value) key.value = std::clamp(set.value + round, limits.least, limits.most);
    }
  }
  std::vector<size_t> changed;
  for (size_t i = 0; i < keys.size(); ++i) {
    // Half a turn from the key beside it is as far as a turn goes: past it the camera would take the other way round.
    if (Turns(track) && keys[i].value != before[i].value) {
      if (i > 0) keys[i].value = std::clamp(keys[i].value, keys[i - 1].value - kNearlyHalfRound, keys[i - 1].value + kNearlyHalfRound);
      if (i + 1 < keys.size()) keys[i].value = std::clamp(keys[i].value, keys[i + 1].value - kNearlyHalfRound, keys[i + 1].value + kNearlyHalfRound);
    }
    // Time goes forward from key to key: none is dragged past the one before or after it.
    if (IsHour(track) && keys[i].value != before[i].value) {
      const double least = i > 0 ? keys[i - 1].value : 0.0;
      double most = i > 0 ? least + kNearlyADay : 23.999;
      if (i + 1 < keys.size()) most = std::min(most, keys[i + 1].value);
      const double from_next = i + 1 < keys.size() ? keys[i + 1].value - kNearlyADay : least;
      keys[i].value = std::clamp(keys[i].value, std::min(most, std::max(least, from_next)), most);
    }
    if (static_cast<float>(keys[i].value) != static_cast<float>(before[i].value)) changed.push_back(i);
  }
  if (changed.empty()) return false;
  Shot* shot = Edited(doc, track, "Change key", gesture);
  if (!shot) return false;
  if (track.kind == GraphKind::Camera) {
    Item* item = const_cast<Item*>(ItemOf(*shot, track.item));
    for (const size_t i : changed) {
      double value = keys[i].value;
      if (Turns(track)) value = std::remainder(value, 360.0);
      *NumberOf(&item->views[i], track.value) = static_cast<float>(value / Scale(track));
    }
    return true;
  }
  if (IsHour(track)) {
    std::vector<LookKey> hours = HoursUnwound(shot->hour_keys);
    for (const size_t i : changed) hours[i].value = static_cast<float>(keys[i].value);
    WindHours(&hours);
    shot->hour_keys = std::move(hours);
    return true;
  }
  OnKeys(shot, track, [&](auto* list) {
    for (const size_t i : changed) {
      if (i < list->size()) Put(&(*list)[i], track.value, static_cast<float>(keys[i].value));
    }
    return 0;
  });
  return true;
}

bool SetCameraKeys(Document* doc, int camera, ViewValue value, const std::vector<int>& frames, double number,
                   std::string_view gesture) {
  const Item* item = ItemOf(doc->shot(), camera);
  if (!item || item->kind != ItemKind::Camera || IsPlayerView(*item) || !std::isfinite(number)) return false;
  const GraphTrack track{GraphKind::Camera, camera, static_cast<int>(value), {}};
  const GraphLimits limits = LimitsOf(track);
  const float own = static_cast<float>(std::clamp(number, limits.least, limits.most) / Scale(track));
  std::vector<size_t> changed;
  for (size_t i = 0; i < std::min(item->keys.size(), item->views.size()); ++i) {
    if (Asked(frames, item->keys[i]) && *NumberOf(&item->views[i], track.value) != own) changed.push_back(i);
  }
  if (changed.empty()) return false;
  Item* edit = doc->EditItem(camera, "Change key", gesture);
  if (!edit) return false;
  for (const size_t i : changed) *NumberOf(&edit->views[i], track.value) = own;
  return true;
}

bool SetGraphBend(Document* doc, const GraphTrack& track, int frame, const KeyBend& bend, std::string_view gesture) {
  const KeyBend clean = CleanBend(Scaled(bend, 1.0 / Scale(track)));
  const std::vector<GraphKey> keys = GraphKeys(doc->shot(), track, doc->film().fps);
  const auto at = std::find_if(keys.begin(), keys.end(), [&](const GraphKey& key) { return key.frame == frame; });
  if (at == keys.end()) return false;
  const size_t i = static_cast<size_t>(at - keys.begin());
  Shot* shot = Edited(doc, track, "Bend curve", gesture);
  if (!shot) return false;
  if (track.kind == GraphKind::Camera) {
    const_cast<Item*>(ItemOf(*shot, track.item))->views[i].bends[track.value] = clean;
    return true;
  }
  OnKeys(shot, track, [&](auto* list) {
    if (i < list->size()) *BendOf(&(*list)[i], track.value) = clean;
    return 0;
  });
  return true;
}

bool SetGraphEase(Document* doc, const GraphTrack& track, const std::vector<int>& frames, KeyEase ease) {
  std::vector<size_t> changed;
  const std::vector<GraphKey> keys = GraphKeys(doc->shot(), track, doc->film().fps);
  for (size_t i = 0; i < keys.size(); ++i) {
    if (Asked(frames, keys[i].frame) && (keys[i].ease != ease || keys[i].bent)) changed.push_back(i);
  }
  if (changed.empty()) return false;
  Shot* shot = Edited(doc, track, changed.size() == 1 ? "Ease key" : "Ease keys", {});
  if (!shot) return false;
  if (track.kind == GraphKind::Camera) {
    Item* item = const_cast<Item*>(ItemOf(*shot, track.item));
    for (const size_t i : changed) {
      item->views[i].ease = ease;
      item->views[i].bends[track.value] = KeyBend{};
    }
    return true;
  }
  OnKeys(shot, track, [&](auto* list) {
    for (const size_t i : changed) {
      if (i >= list->size()) continue;
      (*list)[i].ease = ease;
      *BendOf(&(*list)[i], track.value) = KeyBend{};
    }
    return 0;
  });
  return true;
}

int MoveGraphKeys(Document* doc, const GraphTrack& track, const std::vector<int>& frames, int delta, std::string_view gesture) {
  if (delta == 0) return 0;
  if (track.kind == GraphKind::Camera) return doc->MoveKeys(track.item, frames, delta, gesture);
  // Read only: how far they can go together.
  delta = OnKeys(const_cast<Shot*>(&doc->shot()), track, [&](auto* keys) { return MoveKeysOf(*keys, frames, delta, doc->shot().length); });
  if (delta == 0) return 0;
  Shot* shot = Edited(doc, track, frames.size() == 1 ? "Move key" : "Move keys", gesture);
  if (!shot) return 0;
  OnKeys(shot, track, [&](auto* keys) {
    Shift(keys, frames, delta);
    return 0;
  });
  return delta;
}

int RemoveGraphKeys(Document* doc, const GraphTrack& track, const std::vector<int>& frames) {
  if (track.kind == GraphKind::Camera) return doc->RemoveKeys(track.item, frames);
  const std::vector<GraphKey> keys = GraphKeys(doc->shot(), track, doc->film().fps);
  if (std::none_of(keys.begin(), keys.end(), [&](const GraphKey& key) { return Asked(frames, key.frame); })) return 0;
  Shot* shot = Edited(doc, track, frames.size() == 1 ? "Remove key" : "Remove keys", {});
  if (!shot) return 0;
  if (track.kind == GraphKind::Overlay) {
    return static_cast<int>(std::count_if(frames.begin(), frames.end(), [&](int frame) { return RemoveOverlayKey(OverlayOf(shot, track.item), frame); }));
  }
  const int taken = OnKeys(shot, track, [&](auto* list) { return Take(list, frames); });
  if (track.kind == GraphKind::Pose) SettlePose(&const_cast<Item*>(ItemOf(*shot, track.item))->pose);   // a joint without keys goes
  return taken;
}

bool AddGraphKey(Document* doc, const GraphTrack& track, int frame) {
  const std::vector<GraphKey> keys = GraphKeys(doc->shot(), track, doc->film().fps);
  if (keys.size() < 2 || frame <= keys.front().frame || frame >= keys.back().frame ||
      std::any_of(keys.begin(), keys.end(), [&](const GraphKey& key) { return key.frame == frame; })) {
    return false;
  }
  // A camera that works with a person flies in terms of them: a key made from its own path would stand somewhere else.
  if (const Item* item = ItemOf(doc->shot(), track.item); track.kind == GraphKind::Camera && item && item->rig != CameraRig::Own) return false;
  const bool optical = Optical(doc->shot(), track);
  Shot* shot = Edited(doc, track, "Add key", {});
  if (!shot) return false;
  switch (track.kind) {
    case GraphKind::Camera: return InsertCameraKey(const_cast<Item*>(ItemOf(*shot, track.item)), frame, doc->film().fps);
    case GraphKind::Speed: return InsertSpeedKey(&shot->speed_keys, frame);
    case GraphKind::Pose: return InsertPoseKey(const_cast<PoseTrack*>(JointIn(*shot, track)), frame);
    default: break;
  }
  if (IsHour(track)) return InsertHourKey(&shot->hour_keys, frame);
  std::vector<LookKey>* list = const_cast<std::vector<LookKey>*>(LookKeysIn(*shot, track));
  if (!InsertLookKey(list, frame, optical)) return false;
  const GraphLimits limits = LimitsOf(track);   // a handle can take the curve past what the value can be
  for (LookKey& key : *list) {
    if (key.frame == frame) key.value = static_cast<float>(std::clamp<double>(key.value, limits.least, limits.most));
  }
  return true;
}

}  // namespace gta6d
