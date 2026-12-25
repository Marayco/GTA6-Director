#include "plugin/poser.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>

#include <kinhook/core/memory.hpp>
#include <kinhook/core/types.hpp>
#include <kinhook/hooks/hook_engine.hpp>

#include "plugin/body_capture.h"
#include "plugin/body_player.h"
#include "plugin/bones.h"
#include "plugin/game_image.h"
#include "plugin/log.h"

namespace gta6d::poser {
namespace {

constexpr uint32_t kBuild = 1794606036u;   // Xbox Series 1.0.2.1
constexpr uint32_t kPoseRva = 0x04DA5740, kRebuildRva = 0x04DA4DB0;
const uint8_t kPoseStarts[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x28, 0x01, 0x00, 0x00};
const uint8_t kRebuildStarts[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x81, 0xD4, 0x01, 0x00, 0x00, 0x85, 0xC0, 0x7E, 0x4A};
constexpr size_t kSlotBytes = 48;
constexpr uint64_t kGivesBackMs = 500;

using PoseFn = uintptr_t (*)(uintptr_t skeleton, uintptr_t a, uintptr_t b, uintptr_t c);
using RebuildFn = void (*)(uintptr_t skeleton);

// One bone as it is turned. A slot the game does not write again still holds what was written here last: `last` tells, and
// `base` is what the game had there.
struct Entry {
  int bone = -1;
  int slot = -1;
  float turn[4] = {0, 0, 0, 1};
  float move[3] = {};
  bool seen = false;
  float base[7] = {};
  float last[7] = {};
};
struct Body {
  uintptr_t skeleton = 0;
  natives::Entity ped;
  int32_t bones = 0;   // the skeleton's: another model's has others
  std::vector<Entry> entries;
  std::map<std::string, int> numbers;   // a bone's number by its name; -1: this skeleton has none
  bool asked = false;                   // in this tick
  uint64_t let_go = 0;                  // GetTickCount64 when it was no longer asked for
};

SRWLOCK g_lock = SRWLOCK_INIT;          // the bodies: shared on the game's threads, alone to change them
std::vector<std::unique_ptr<Body>> g_bodies;
std::atomic<int> g_count{0};

SRWLOCK g_watch_lock = SRWLOCK_INIT;
std::atomic<uintptr_t> g_watch_skeleton{0};
std::vector<int> g_watch_bones;
std::vector<float> g_watch_seen;
std::ofstream g_record;                 // the script thread's

kinhook::hooks::InlineHook g_hook;
uintptr_t g_target = 0, g_rebuild = 0;
std::atomic<bool> g_gone{true};
std::atomic<int> g_inside{0};
std::atomic<bool> g_faulted{false};
int g_checked = 0;                      // 1 the routines are where 1.0.2.1 has them, -1 not

void Mul(const float a[4], const float b[4], float out[4]) {
  const Quat q = Times(Quat{a[0], a[1], a[2], a[3]}, Quat{b[0], b[1], b[2], b[3]});
  const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  out[0] = q.x / n;
  out[1] = q.y / n;
  out[2] = q.z / n;
  out[3] = q.w / n;
}

// Turns the bones and builds the skeleton again. 1 done, 0 nothing to do, -1 a fault.
int Turn(uintptr_t skeleton, Entry* entries, size_t count, uintptr_t rebuild) {
  __try {
    const uintptr_t buffer = *reinterpret_cast<uintptr_t*>(skeleton);
    const int slots = *reinterpret_cast<int32_t*>(skeleton + 0x1D8);
    const int bones = *reinterpret_cast<int32_t*>(skeleton + 0x1D4);
    if (!buffer || slots <= 0 || slots > 4096) return 0;
    const int16_t* table = reinterpret_cast<const int16_t*>(buffer + static_cast<size_t>(2 * slots + 1) * kSlotBytes);
    bool wrote = false;
    for (size_t i = 0; i < count; ++i) {
      Entry& e = entries[i];
      const int slot = e.bone >= 0 && e.bone < bones ? table[e.bone] : -1;
      if (slot < 0 || slot >= slots) continue;   // not posed at this distance
      if (slot != e.slot) {
        e.slot = slot;
        e.seen = false;
      }
      float* at = reinterpret_cast<float*>(buffer + static_cast<size_t>(slot) * kSlotBytes);
      if (!e.seen || std::memcmp(at, e.last, 4 * sizeof(float)) != 0) std::memcpy(e.base, at, 4 * sizeof(float));
      if (!e.seen || std::memcmp(at + 4, e.last + 4, 3 * sizeof(float)) != 0) std::memcpy(e.base + 4, at + 4, 3 * sizeof(float));
      float next[7];
      Mul(e.base, e.turn, next);
      for (int k = 0; k < 3; ++k) next[4 + k] = e.base[4 + k] + e.move[k];
      bool good = true;
      for (float v : next) good = good && std::isfinite(v);
      if (!good) continue;
      std::memcpy(at, next, sizeof next);
      std::memcpy(e.last, next, sizeof next);
      e.seen = true;
      wrote = true;
    }
    if (wrote) reinterpret_cast<RebuildFn>(rebuild)(skeleton);
    return wrote ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

// Where bones are within the body now.
bool Look(uintptr_t skeleton, const int* numbers, size_t count, float* out) {
  __try {
    const uintptr_t buffer = *reinterpret_cast<uintptr_t*>(skeleton);
    const int slots = *reinterpret_cast<int32_t*>(skeleton + 0x1D8);
    const int bones = *reinterpret_cast<int32_t*>(skeleton + 0x1D4);
    const int16_t* table = reinterpret_cast<const int16_t*>(buffer + static_cast<size_t>(2 * slots + 1) * kSlotBytes);
    for (size_t i = 0; i < count; ++i) {
      const int slot = numbers[i] >= 0 && numbers[i] < bones ? table[numbers[i]] : -1;
      if (slot < 0 || slot >= slots) continue;
      const float* at = reinterpret_cast<const float*>(buffer + static_cast<size_t>(slots + 1 + slot) * kSlotBytes);
      std::memcpy(out + i * 7, at + 4, 3 * sizeof(float));
      std::memcpy(out + i * 7 + 3, at, 4 * sizeof(float));
    }
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

void AfterThePose(uintptr_t skeleton) {
  if (g_faulted.load(std::memory_order_relaxed)) return;
  if (g_count.load(std::memory_order_acquire) > 0) {
    AcquireSRWLockShared(&g_lock);
    for (const std::unique_ptr<Body>& body : g_bodies) {
      if (body->skeleton != skeleton) continue;
      if (Turn(skeleton, body->entries.data(), body->entries.size(), g_rebuild) < 0) g_faulted = true;
      break;
    }
    ReleaseSRWLockShared(&g_lock);
  }
  if (g_watch_skeleton.load(std::memory_order_acquire) == skeleton) {
    AcquireSRWLockExclusive(&g_watch_lock);
    if (g_watch_skeleton.load() == skeleton) {
      g_watch_seen.resize(g_watch_bones.size() * 7);
      if (!Look(skeleton, g_watch_bones.data(), g_watch_bones.size(), g_watch_seen.data())) g_faulted = true;
    }
    ReleaseSRWLockExclusive(&g_watch_lock);
  }
}

uintptr_t OnPose(uintptr_t skeleton, uintptr_t a, uintptr_t b, uintptr_t c) {
  g_inside.fetch_add(1, std::memory_order_acq_rel);
  const auto admitted = g_hook.Rundown().TryEnter();
  uintptr_t result = 0;
  if (!admitted) {
    // The hook is on its way out: the routine's own first bytes are back in a moment.
    for (int i = 0; i < 2000 && !g_gone.load(std::memory_order_acquire); ++i) Sleep(1);
    result = reinterpret_cast<PoseFn>(g_target)(skeleton, a, b, c);
  } else {
    // What it is about to be posed by: a frame of numbers, and where each bone's are in it (core/body_channels.h).
    body_capture::AtThePose(skeleton, reinterpret_cast<const float*>(a), reinterpret_cast<const BoneChannels*>(b));
    body_player::AtThePose(skeleton, reinterpret_cast<float*>(a), reinterpret_cast<const BoneChannels*>(b));
    result = g_hook.Original<PoseFn>()(skeleton, a, b, c);
    AfterThePose(skeleton);
  }
  g_inside.fetch_sub(1, std::memory_order_acq_rel);
  return result;
}

bool Starts(uintptr_t at, const uint8_t* bytes, size_t count) {
  uint8_t now[24] = {};
  return kinhook::memory::ReadSafe(at, now, count) && std::memcmp(now, bytes, count) == 0;
}

bool Ready(std::string* why) {
  if (g_faulted.load()) {
    *why = "posing reached memory it could not read, and is off until the game starts again";
    return false;
  }
  if (g_hook.installed()) return true;
  const game_image::Image& image = game_image::Get();
  if (g_checked == 0) {
    g_target = image.base + kPoseRva;
    g_rebuild = image.base + kRebuildRva;
    g_checked = image.base && image.timestamp == kBuild && Starts(g_target, kPoseStarts, sizeof kPoseStarts) &&
                        Starts(g_rebuild, kRebuildStarts, sizeof kRebuildStarts) ? 1 : -1;
    if (g_checked < 0) log::Line("poser: the game's skeleton routines are not where 1.0.2.1 has them");
  }
  if (g_checked < 0) {
    *why = "actors can be posed on game build 1.0.2.1 only, with no other mod on its skeletons";
    return false;
  }
  kinhook::hooks::InlineHookConfig config;
  config.name = "the game's skeleton pose";
  config.target = g_target;
  config.detour = reinterpret_cast<uintptr_t>(&OnPose);
  g_gone = false;
  if (const kinhook::Status status = g_hook.Install(config); !status) {
    g_gone = true;
    g_checked = -1;
    *why = "the game's skeleton routine could not be hooked";
    log::Line("poser: %s", why->c_str());
    return false;
  }
  log::Line("poser: the game's skeletons go through the plugin");
  return true;
}

Body* BodyOf(uintptr_t skeleton) {
  for (const std::unique_ptr<Body>& body : g_bodies) {
    if (body->skeleton == skeleton) return body.get();
  }
  return nullptr;
}

}  // namespace

bool Put(const natives::Entity& ped, const std::vector<Bone>& bones, bool* changed, std::string* why) {
  *changed = false;
  if (!Ready(why)) return false;
  uintptr_t skeleton = 0;
  if (!bones::SkeletonOf(ped, &skeleton, why)) return false;
  Body* body = BodyOf(skeleton);
  std::unique_ptr<Body> made;
  if (!body) {
    made = std::make_unique<Body>();
    made->skeleton = skeleton;
    body = made.get();
  }
  int32_t count = 0;
  kinhook::memory::ReadSafe(skeleton + 0x1D4, &count, sizeof count);
  if (body->ped != ped || body->bones != count) {   // another body where the last one was
    body->numbers.clear();
    AcquireSRWLockExclusive(&g_lock);
    body->entries.clear();
    ReleaseSRWLockExclusive(&g_lock);
    body->ped = ped;
    body->bones = count;
  }
  // Only this thread changes the bodies, so it reads them without the lock.
  std::vector<Entry> next;
  for (const Bone& bone : bones) {
    auto number = body->numbers.find(bone.name);
    if (number == body->numbers.end()) {
      std::string none;
      number = body->numbers.emplace(bone.name, bones::IndexOf(ped, bone.name, &none)).first;
      if (number->second < 0) log::Line("poser: %s", none.c_str());
    }
    if (number->second < 0) continue;
    Entry entry;
    entry.bone = number->second;
    entry.turn[0] = bone.turn.x;
    entry.turn[1] = bone.turn.y;
    entry.turn[2] = bone.turn.z;
    entry.turn[3] = bone.turn.w;
    std::memcpy(entry.move, bone.move, sizeof entry.move);
    next.push_back(entry);
  }
  AcquireSRWLockExclusive(&g_lock);
  for (Entry& entry : next) {
    const auto was = std::find_if(body->entries.begin(), body->entries.end(), [&](const Entry& e) { return e.bone == entry.bone; });
    if (was == body->entries.end()) {
      *changed = true;
      continue;
    }
    *changed = *changed || std::memcmp(was->turn, entry.turn, sizeof entry.turn) != 0 || std::memcmp(was->move, entry.move, sizeof entry.move) != 0;
    entry.slot = was->slot;
    entry.seen = was->seen;
    std::memcpy(entry.base, was->base, sizeof entry.base);
    std::memcpy(entry.last, was->last, sizeof entry.last);
  }
  // One no longer turned stays, as the game has it: a slot the game does not write again would keep the last turn.
  for (const Entry& was : body->entries) {
    if (std::any_of(next.begin(), next.end(), [&](const Entry& e) { return e.bone == was.bone; })) continue;
    Entry rest = was;
    const float still[4] = {0, 0, 0, 1};
    *changed = *changed || std::memcmp(rest.turn, still, sizeof still) != 0 || rest.move[0] != 0 || rest.move[1] != 0 ||
               rest.move[2] != 0;
    std::memcpy(rest.turn, still, sizeof still);
    std::memset(rest.move, 0, sizeof rest.move);
    next.push_back(rest);
  }
  body->entries = std::move(next);
  body->asked = true;
  body->let_go = 0;
  if (made) g_bodies.push_back(std::move(made));
  g_count.store(static_cast<int>(g_bodies.size()), std::memory_order_release);
  ReleaseSRWLockExclusive(&g_lock);
  return true;
}

void Step(float) {
  if (g_bodies.empty()) return;
  std::vector<uintptr_t> gone;   // only the script thread changes the bodies: read without the lock
  for (const std::unique_ptr<Body>& body : g_bodies) {
    uintptr_t now = 0;
    std::string why;
    if (!bones::SkeletonOf(body->ped, &now, &why) || now != body->skeleton) gone.push_back(body->skeleton);
  }
  if (gone.empty()) return;
  AcquireSRWLockExclusive(&g_lock);
  g_bodies.erase(std::remove_if(g_bodies.begin(), g_bodies.end(),
                                [&](const std::unique_ptr<Body>& body) { return std::find(gone.begin(), gone.end(), body->skeleton) != gone.end(); }),
                 g_bodies.end());
  g_count.store(static_cast<int>(g_bodies.size()), std::memory_order_release);
  ReleaseSRWLockExclusive(&g_lock);
}

bool Tick(double frame) {
  if (g_record.is_open()) {
    std::vector<float> seen;
    AcquireSRWLockExclusive(&g_watch_lock);
    seen = g_watch_seen;
    ReleaseSRWLockExclusive(&g_watch_lock);
    if (!seen.empty()) {
      char number[32];
      std::snprintf(number, sizeof number, "%.4f", frame);
      std::string line = number;
      for (float v : seen) {
        std::snprintf(number, sizeof number, ",%.6f", v);
        line += number;
      }
      g_record << line << '\n';
    }
  }
  if (g_bodies.empty()) return false;
  bool let_go = false;
  const uint64_t now = GetTickCount64();
  AcquireSRWLockExclusive(&g_lock);
  for (const std::unique_ptr<Body>& body : g_bodies) {
    if (!body->asked && body->let_go == 0) {
      body->let_go = now;
      let_go = true;
      for (Entry& e : body->entries) {
        e.turn[0] = e.turn[1] = e.turn[2] = 0;
        e.turn[3] = 1;
        std::memset(e.move, 0, sizeof e.move);
      }
    }
    body->asked = false;
  }
  g_bodies.erase(std::remove_if(g_bodies.begin(), g_bodies.end(),
                                [&](const std::unique_ptr<Body>& body) { return body->let_go && now - body->let_go > kGivesBackMs; }),
                 g_bodies.end());
  g_count.store(static_cast<int>(g_bodies.size()), std::memory_order_release);
  ReleaseSRWLockExclusive(&g_lock);
  return let_go;
}

bool Any() { return !g_bodies.empty(); }

bool HookIn(std::string* why) {
  if (Ready(why)) return true;
  if (g_checked < 0) *why = "it needs game build 1.0.2.1, with no other mod on its skeletons";
  return false;
}

bool Stand(const natives::Entity& ped, PosedBody* body) {
  uintptr_t skeleton = 0;
  std::string why;
  if (!bones::SkeletonOf(ped, &skeleton, &why)) return false;
  const std::vector<PoseJointKind>& kinds = PoseJoints();
  std::vector<int> numbers;
  for (const PoseJointKind& kind : kinds) numbers.push_back(bones::IndexOf(ped, kind.bones[0], &why));
  numbers.push_back(bones::IndexOf(ped, "skel_root", &why));   // what the hips hang on
  std::vector<float> within(numbers.size() * 7, 0.0f);
  if (!Look(skeleton, numbers.data(), numbers.size(), within.data())) return false;
  body->joints.assign(kinds.size(), JointPlace{});
  for (size_t j = 0; j < kinds.size(); ++j) {
    JointPlace& place = body->joints[j];
    const float* turn = &within[j * 7 + 3];
    const bool posed = turn[0] != 0 || turn[1] != 0 || turn[2] != 0 || turn[3] != 0;
    place.there = posed && bones::PlaceIn(skeleton, numbers[j], place.at);
    place.turn = Quat{turn[0], turn[1], turn[2], turn[3]};
  }
  // How the body stands in the world: from three joints that never lie in a line, once within the body and once in it.
  const size_t a = static_cast<size_t>(PoseJointOf("hips")), b = static_cast<size_t>(PoseJointOf("head")), c = static_cast<size_t>(PoseJointOf("l-arm"));
  if (!body->joints[a].there || !body->joints[b].there || !body->joints[c].there) return false;
  const Quat inside = FrameOf(&within[a * 7], &within[b * 7], &within[c * 7]);
  const Quat outside = FrameOf(body->joints[a].at, body->joints[b].at, body->joints[c].at);
  const Quat stands = Times(outside, Back(inside));
  for (JointPlace& place : body->joints) place.turn = Times(stands, place.turn);
  const float* root = &within[kinds.size() * 7 + 3];
  body->root = root[0] != 0 || root[1] != 0 || root[2] != 0 || root[3] != 0 ? Times(stands, Quat{root[0], root[1], root[2], root[3]}) : stands;
  return true;
}

bool Describe(const natives::Entity& ped, std::string* out, std::string* why) {
  uintptr_t skeleton = 0;
  if (!bones::SkeletonOf(ped, &skeleton, why)) return false;
  uintptr_t buffer = 0, data = 0, first = 0, more = 0;
  int32_t slots = 0, count = 0, own = 0;
  using kinhook::memory::ReadSafe;
  if (!ReadSafe(skeleton, &buffer, 8) || !ReadSafe(skeleton + 0x1D8, &slots, 4) || !ReadSafe(skeleton + 0x1D4, &count, 4) ||
      !ReadSafe(skeleton + 0x1D0, &own, 4) || slots <= 0 || slots > 4096 || count <= 0 || count > 8192) {
    *why = "the skeleton is not readable";
    return false;
  }
  ReadSafe(skeleton + 0x18, &data, 8);
  if (data) ReadSafe(data + 0x40, &first, 8);
  ReadSafe(skeleton + 0x198, &more, 8);
  char line[320];
  std::snprintf(line, sizeof line, "# %d bones, %d of the rig, %d slots\n", count, own, slots);
  *out = line;
  for (int bone = 0; bone < count; ++bone) {
    int16_t slot = -1, parent = -1;
    ReadSafe(buffer + static_cast<size_t>(2 * slots + 1) * kSlotBytes + static_cast<size_t>(bone) * 2, &slot, 2);
    if (bone < own && first) ReadSafe(first + static_cast<size_t>(bone) * 2, &parent, 2);
    if (bone >= own && more) ReadSafe(more + static_cast<size_t>(bone - own) * 2, &parent, 2);
    float in_parent[7] = {}, in_body[7] = {};
    if (slot >= 0 && slot < slots) {
      ReadSafe(buffer + static_cast<size_t>(slot) * kSlotBytes, in_parent, sizeof in_parent);
      ReadSafe(buffer + static_cast<size_t>(slots + 1 + slot) * kSlotBytes, in_body, sizeof in_body);
    }
    std::snprintf(line, sizeof line, "%d,%d,%d,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f\n", bone, parent, slot,
                  in_parent[0], in_parent[1], in_parent[2], in_parent[3], in_parent[4], in_parent[5], in_parent[6], in_body[0],
                  in_body[1], in_body[2], in_body[3], in_body[4], in_body[5], in_body[6]);
    *out += line;
  }
  return true;
}

bool Record(const natives::Entity& ped, const std::string& file, const std::vector<std::string>& names, std::string* why) {
  g_record.close();
  g_record.clear();
  AcquireSRWLockExclusive(&g_watch_lock);
  g_watch_skeleton = 0;
  g_watch_bones.clear();
  g_watch_seen.clear();
  ReleaseSRWLockExclusive(&g_watch_lock);
  if (names.empty()) return true;
  uintptr_t skeleton = 0;
  if (!Ready(why) || !bones::SkeletonOf(ped, &skeleton, why)) return false;
  std::vector<int> numbers;
  for (const std::string& name : names) {
    const int number = !name.empty() && name[0] == '#' ? std::atoi(name.c_str() + 1) : bones::IndexOf(ped, name, why);
    if (number < 0) return false;
    numbers.push_back(number);
  }
  g_record.open(std::filesystem::u8path(file), std::ios::binary | std::ios::trunc);
  if (!g_record) {
    *why = "the file could not be written";
    return false;
  }
  AcquireSRWLockExclusive(&g_watch_lock);
  g_watch_bones = std::move(numbers);
  g_watch_skeleton = skeleton;
  ReleaseSRWLockExclusive(&g_watch_lock);
  return true;
}

bool Remove() {
  g_watch_skeleton = 0;
  g_record.close();
  AcquireSRWLockExclusive(&g_lock);
  g_bodies.clear();
  g_count = 0;
  ReleaseSRWLockExclusive(&g_lock);
  if (!g_hook.installed()) return true;
  // Another mod that hooked it after us calls on into ours: taking it out would take theirs out with it.
  if (!g_hook.VerifyIntegrity()) {
    log::Line("poser: the game's skeleton routine was changed again by someone else: leaving the hook in");
    return false;
  }
  if (const kinhook::Status status = g_hook.Remove(2000); !status) {
    if (g_hook.installed()) g_hook.Rundown().Reset();   // still in: calls go through it as before
    log::Line("poser: the game's skeleton routine could not be given back cleanly");
    return false;
  }
  g_gone.store(true, std::memory_order_release);
  const uint64_t deadline = GetTickCount64() + 2000;
  while (g_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
  const bool clean = g_inside.load(std::memory_order_acquire) == 0;
  if (clean) Sleep(50);
  return clean;
}

}  // namespace gta6d::poser
