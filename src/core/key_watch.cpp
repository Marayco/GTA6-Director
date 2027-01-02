#include "core/key_watch.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <string>
#include <utility>

#include "core/key_flash.h"
#include "core/overlays.h"
#include "core/pose_track.h"
#include "core/walk_plan.h"

namespace gta6d {
namespace {

constexpr uint64_t kSeed = 1469598103934665603ull;

uint64_t Mixed(uint64_t held, uint64_t more) { return (held ^ more) * 1099511628211ull; }

uint64_t Mixed(uint64_t held, float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  return Mixed(held, static_cast<uint64_t>(bits));
}

uint64_t HeldBy(const CameraView& view) {
  uint64_t held = kSeed;
  for (const float value : {view.position[0], view.position[1], view.position[2], view.yaw, view.pitch, view.roll, view.fov}) {
    held = Mixed(held, value);
  }
  return held;
}

size_t Fewer(size_t count) { return std::min(count, KeyWatch::kMostHeld); }

void AddValueKeys(std::vector<WatchedKeys>* all, int list, const std::vector<LookKey>& keys) {
  WatchedKeys watched;
  watched.list = list;
  watched.frames.reserve(keys.size());
  watched.held.reserve(Fewer(keys.size()));
  for (const LookKey& key : keys) {
    watched.frames.push_back(key.frame);
    if (watched.held.size() < KeyWatch::kMostHeld) watched.held.push_back(Mixed(kSeed, key.value));
  }
  all->push_back(std::move(watched));
}

void AddFaceKeys(std::vector<WatchedKeys>* all, const Item& item) {
  WatchedKeys watched;
  watched.list = FaceKeyList(item.id);
  for (const FaceKey& key : item.faces) {
    watched.frames.push_back(key.frame);
    if (watched.held.size() >= KeyWatch::kMostHeld) continue;
    uint64_t held = Mixed(kSeed, static_cast<uint64_t>(std::hash<std::string>{}(key.face)));
    held = Mixed(held, static_cast<uint64_t>(static_cast<uint32_t>(key.in)));
    watched.held.push_back(Mixed(Mixed(held, key.pace), key.amount));
  }
  all->push_back(std::move(watched));
}

void AddPoseKeys(std::vector<WatchedKeys>* all, const Item& item) {
  WatchedKeys watched;
  watched.list = PoseKeyList(item.id);
  watched.frames = PoseFrames(item.pose);
  watched.held.assign(Fewer(watched.frames.size()), kSeed);
  for (const PoseTrack& track : item.pose) {
    const uint64_t joint = static_cast<uint64_t>(std::hash<std::string>{}(track.joint));
    for (const PoseKey& key : track.keys) {
      const auto at = std::lower_bound(watched.frames.begin(), watched.frames.end(), key.frame);
      const size_t index = static_cast<size_t>(at - watched.frames.begin());
      if (index >= watched.held.size()) continue;
      // A joint that is not turned says nothing: one turned at a frame for the first time gets such a key at all the others.
      if (std::all_of(key.turn, key.turn + 3, [](float v) { return v == 0.0f; }) &&
          std::all_of(key.move, key.move + 3, [](float v) { return v == 0.0f; })) {
        continue;
      }
      uint64_t held = Mixed(watched.held[index], joint);
      for (int i = 0; i < 3; ++i) held = Mixed(Mixed(held, key.turn[i]), key.move[i]);
      watched.held[index] = held;
    }
  }
  all->push_back(std::move(watched));
}

// The gait keys of all the walks an actor has, at their frames of the film.
void AddGaitKeys(std::vector<WatchedKeys>* all, const Item& item) {
  std::vector<std::pair<int, uint64_t>> keys;
  for (const Walk& walk : item.walks) {
    if (IsTake(walk)) continue;
    for (const GaitKey& key : walk.gait_keys) keys.emplace_back(walk.start + key.at, static_cast<uint64_t>(key.gait));
  }
  std::sort(keys.begin(), keys.end());
  WatchedKeys watched;
  watched.list = GaitKeyList(item.id);
  for (const auto& [frame, gait] : keys) {
    if (!watched.frames.empty() && watched.frames.back() == frame) continue;
    watched.frames.push_back(frame);
    if (watched.held.size() < KeyWatch::kMostHeld) watched.held.push_back(Mixed(kSeed, gait));
  }
  all->push_back(std::move(watched));
}

void AddSpeedKeys(std::vector<WatchedKeys>* all, const std::vector<SpeedKey>& keys) {
  WatchedKeys watched;
  watched.list = SpeedKeyList();
  for (const SpeedKey& key : keys) {
    watched.frames.push_back(key.frame);
    if (watched.held.size() < KeyWatch::kMostHeld) watched.held.push_back(Mixed(kSeed, key.speed));
  }
  all->push_back(std::move(watched));
}

void AddTransformKeys(std::vector<WatchedKeys>* all, const Item& item) {
  WatchedKeys watched;
  watched.list = TransformKeyList(item.id);
  watched.frames.reserve(item.transform_keys.size());
  watched.held.reserve(Fewer(item.transform_keys.size()));
  for (const TransformKey& key : item.transform_keys) {
    watched.frames.push_back(key.frame);
    if (watched.held.size() >= KeyWatch::kMostHeld) continue;
    uint64_t held = kSeed;
    for (float v : {key.position[0], key.position[1], key.position[2], key.heading, key.pitch, key.roll}) {
      held = Mixed(held, v);
    }
    watched.held.push_back(held);
  }
  all->push_back(std::move(watched));
}

}  // namespace

std::vector<WatchedKeys> KeysToWatch(const Shot& shot) {
  std::vector<WatchedKeys> all;
  AddSpeedKeys(&all, shot.speed_keys);
  for (int i = 0; i < kLookChannelCount; ++i) {
    const LookChannel channel = static_cast<LookChannel>(i);
    AddValueKeys(&all, LookKeyList(channel), LookKeysOf(shot, channel));
  }
  for (const Item& item : shot.items) {
    if (item.kind == ItemKind::Camera) {
      if (item.phone_seed != 0 || IsPlayerView(item)) continue;
      WatchedKeys watched;
      watched.list = TrackKeyList(item.id);
      watched.frames = item.keys;
      const size_t count = Fewer(std::min(item.keys.size(), item.views.size()));
      watched.held.reserve(count);
      for (size_t i = 0; i < count; ++i) watched.held.push_back(HeldBy(item.views[i]));
      all.push_back(std::move(watched));
    } else if (item.kind == ItemKind::Light) {
      WatchedKeys watched;
      watched.list = TrackKeyList(item.id);
      watched.frames = item.keys;
      for (size_t i = 0; i < Fewer(item.keys.size()); ++i) {
        watched.held.push_back(i >= item.switches.size() || item.switches[i] != 0 ? 1u : 0u);
      }
      all.push_back(std::move(watched));
      for (int i = 0; i < kLightValueCount; ++i) {
        const LightValue value = static_cast<LightValue>(i);
        AddValueKeys(&all, LightKeyList(item.id, value), LightKeysOf(item, value));
      }
    } else if (item.kind == ItemKind::Actor) {
      AddFaceKeys(&all, item);
      AddPoseKeys(&all, item);
      AddGaitKeys(&all, item);
    } else if (item.kind == ItemKind::Vehicle || item.kind == ItemKind::Prop) {
      AddTransformKeys(&all, item);
    }
  }
  for (const Overlay& overlay : shot.overlays) AddValueKeys(&all, OverlayKeyList(overlay.id), overlay.amount_keys);
  return all;
}

void KeyWatch::Follow(const Document& doc, float dt, bool tell) {
  if (dt > 0) {
    for (Set& one : set_) {
      one.seconds += dt;
      one.still += dt;
    }
    for (WatchedKeys& list : lists_) list.settled += dt;
  }
  // One that is still being changed is kept, so that it does not flash again while that goes on.
  set_.erase(std::remove_if(set_.begin(), set_.end(),
                            [&](const Set& one) { return one.seconds >= kKeyRowFlashSeconds && one.step != doc.last_step() &&
                                     one.still >= kOneChangeSeconds;
                            }),
             set_.end());
  const bool same = doc.serial() == serial_ && doc.shot_index() == shot_;
  if (!tell) set_.clear();
  if (same && doc.revision() == revision_) return;
  // An edit leaves nothing to redo: with something there, what changed the film was an undo.
  const bool edited = same && doc.revision() > newest_ && !doc.CanRedo();
  std::vector<WatchedKeys> now = KeysToWatch(doc.shot());
  if (edited && tell && dt < kKeyFlashSeconds) {
    Compare(&now, doc.last_step());
  } else {
    set_.clear();
  }
  lists_ = std::move(now);
  newest_ = same ? std::max(newest_, doc.revision()) : doc.revision();
  serial_ = doc.serial();
  shot_ = doc.shot_index();
  revision_ = doc.revision();
}

void KeyWatch::Compare(std::vector<WatchedKeys>* now, uint64_t step) {
  std::vector<int> fresh;
  for (size_t i = 0; i < now->size(); ++i) {
    WatchedKeys& list = (*now)[i];
    // Where it was, unless something was added or removed before it.
    const WatchedKeys* before = i < lists_.size() && lists_[i].list == list.list ? &lists_[i] : nullptr;
    if (!before) {
      const auto found = std::find_if(lists_.begin(), lists_.end(), [&](const WatchedKeys& one) { return one.list == list.list; });
      if (found != lists_.end()) before = &*found;
    }
    if (!before) {
      list.since = step;
      continue;
    }
    list.since = before->since;
    list.quiet = before->quiet;
    list.settled = before->settled;
    if (list.frames == before->frames && list.held == before->held) continue;
    fresh.clear();
    bool gone = false;
    size_t old = 0;
    for (size_t k = 0; k < list.frames.size(); ++k) {
      for (; old < before->frames.size() && before->frames[old] < list.frames[k]; ++old) gone = true;
      if (old < before->frames.size() && before->frames[old] == list.frames[k]) {
        if (k < list.held.size() && old < before->held.size() && list.held[k] != before->held[old]) fresh.push_back(list.frames[k]);
        ++old;
      } else {
        fresh.push_back(list.frames[k]);
      }
    }
    if (gone || old < before->frames.size()) {   // removed, or moved in time
      set_.erase(std::remove_if(set_.begin(), set_.end(),
                                [&](const Set& one) {
                                  return one.list == list.list &&
                                         std::find(list.frames.begin(), list.frames.end(), one.frame) == list.frames.end();
                                }),
                 set_.end());
      list.quiet = step;
      list.settled = 0;
      continue;
    }
    if (list.quiet == step || list.settled < kOneChangeSeconds) {   // the same move, at a frame where only the value changed
      list.settled = 0;
      continue;
    }
    if (list.since == step || fresh.size() > kMostAtOnce) continue;
    for (const int frame : fresh) {
      const auto at = std::find_if(set_.begin(), set_.end(), [&](const Set& one) { return one.list == list.list && one.frame == frame; });
      if (at == set_.end()) {
        set_.push_back({list.list, frame, step, 0.0f, 0.0f});
        continue;
      }
      if (at->step != step && at->still >= kOneChangeSeconds) at->seconds = 0;
      at->step = step;
      at->still = 0;
    }
  }
  if (set_.size() > kMostAtOnce) set_.erase(set_.begin(), set_.end() - static_cast<std::ptrdiff_t>(kMostAtOnce));
}

float KeyWatch::Since(int list, int frame) const {
  for (const Set& one : set_) {
    if (one.list == list && one.frame == frame) return one.seconds < kKeyRowFlashSeconds ? one.seconds : -1.0f;
  }
  return -1.0f;
}

}  // namespace gta6d
