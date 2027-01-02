#pragma once

// Interactive vegetation capture and playback (core/vegetation_track.h):
// - During recording: selectively reads active articulated plants (body != 0) near moving actors
//   and vehicles, capturing sparse changing branch-bone transforms, separate world position, and
//   separate damage state without scanning dormant plants.
// - During playback, scrubbing, slow motion, and export: matches each recorded plant in Store 4,
//   restores intact vegetation via FIX_OBJECT_FRAGMENT when seeking backwards, reconstructs recorded
//   damage when seeking forwards, and smoothly interpolates branch transforms.
// Script thread only except Get().

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/film.h"
#include "core/vegetation_track.h"

namespace gta6d::vegetation {

void BeginRecording();
void TickRecording(double seconds, const float* passers_xyz, size_t passer_count);
void PruneBefore(double cutoff_s);
std::vector<RecordedVegetation> SnapshotRecording(double from_s);
std::vector<RecordedVegetation> EndRecording();

// Playback / scrubbing / export: called every script tick while a shot is active.
void Keep(const Shot& shot, double frame);
// Restores any touched/damaged plants and releases cached state when leaving Director or switching films.
void GiveBack();

// Diagnostic helpers for the `veg` pipe command.
bool TestBend(uint32_t number, float angle_deg, std::string* info);
bool TestFix(uint32_t number, std::string* info);

struct State {
  bool recording = false;
  size_t rec_tracked = 0;
  size_t rec_active = 0;
  size_t live_applied = 0;
  uint64_t restores = 0;
  uint64_t damages = 0;
  uint64_t poses_written = 0;
};
State Get();

}  // namespace gta6d::vegetation
