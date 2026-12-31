#pragma once

// Live facial expression capture & playback hooks for GTA VI build 1.0.2.1.
// Intercepts the engine's facial expression float channels across its Cloth, Pose, and Close-Up
// Face Shape evaluation stages, keyed by ped skeleton pointer so live dialogue and cutscene
// facial expressions stay synchronized during recording and playback.

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/face_frames.h"

namespace gta6d::face_sync {

inline constexpr int kMaxSlots = 32;

// Installs Pose and Close-Up Face Shape hooks (Cloth stage feeds in from body_cloth).
bool HookIn(std::string* why);
// Cleanly removes all face_sync hooks and unbinds all slots before DLL unload/reload.
bool Remove();

// True when at least one capture or playback slot is bound.
bool Active();

// Called from body_cloth's existing cloth-job hook so we never double-hook the cloth job.
void OnClothJob(uintptr_t job);

// --- Slot binding (script thread) ---
// Binds `skeleton` for live facial capture (`drive = false`) or playback (`drive = true`).
// Returns slot index [0..kMaxSlots-1], or -1 if full or invalid.
int Bind(uintptr_t skeleton, bool drive);
void Unbind(int slot);
void UnbindAll(bool drive_only = false);

// Polls the newest captured facial snapshot from a capture slot. Returns true if `serial` advanced.
bool ReadCaptured(int slot, FaceChannelId* ids_out, size_t* id_count_out, uint16_t* vals_out, size_t* val_count_out,
                  uint32_t* serial_io);

// Publishes target facial channel values onto a playback slot (applied on Cloth/Pose/Shape passes).
void WritePlayback(int slot, const FaceChannelId* ids, size_t id_count, const uint16_t* vals, size_t val_count);

struct State {
  bool pose_hooked = false;
  bool shape_hooked = false;
  bool faulted[3] = {};
  int bound_capture = 0;
  int bound_playback = 0;
  uint64_t read[3] = {};     // Cloth, Pose, Shape
  uint64_t written[3] = {};  // Cloth, Pose, Shape
  uint64_t busy = 0;
};
State Get();

}  // namespace gta6d::face_sync
