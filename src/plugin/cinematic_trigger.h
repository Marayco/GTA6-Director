#pragma once

// On-demand Story / Side Cinematic Trigger: puts the user directly into a Director project file
// for any base-game story cutscene ("Cinematics/<Mission - Beat>.gta6film").
//
// Unlike Missions / Checkpoints (which hand control to the player to play the mission), opening a
// Cinematic either:
//  1. Reopens the already-captured Director project file immediately if it exists on disk, OR
//  2. Launches the mission checkpoint in the background, captures the cutscene automatically the
//     moment it begins, stops when the cutscene ends, saves the Director project under
//     Films/Cinematics/<Name>.gta6film, and leaves the user inside that project ready to direct,
//     scrub, relight, re-camera, and export.
//
// Optional `parity_path` also runs plugin/parity.h during the live capture so cutscenes can be
// systematically compared live vs Director playback for parity testing.

#include <cstdint>
#include <string>

#include "core/missions.h"

namespace gta6d::cinematic_trigger {

enum class Phase {
  Idle,
  OpeningSaved,
  Launching,
  WaitingForCutscene,
  Recording,
  Saving,
  Ready,
  Failed,
};

struct State {
  Phase phase = Phase::Idle;
  std::string phase_name;
  std::string cinematic_id;
  std::string mission_id;
  std::string name;
  std::string scene_name;
  std::string saved_path;
  std::string parity_path;
  std::string detail;
  int checkpoint_index = 0;
  bool cutscene_active = false;
  bool busy = false;
  double elapsed_s = 0;
  double recorded_s = 0;
};

// Registers the lightweight script-tick cutscene observer (call before script_tick::Install).
void Init();

// Cleanly cancels any active capture and stops the worker thread (call before free_camera::Shutdown).
bool Shutdown();

// Opens a cinematic project file. When `!rerecord` and `scene_name` already exists in Films,
// opens it immediately; otherwise triggers the mission checkpoint, captures the cutscene, saves
// it to `scene_name`, and enters Director with the saved project open.
// `max_record_s`: safety cap on capture duration (0 -> default 180 s).
bool Open(const MissionEntry& mission, int checkpoint_index, const std::string& scene_name, bool keep_outfits,
          bool rerecord, const std::string& parity_path, double max_record_s, std::string* error);

// Cancels an in-progress cinematic trigger / capture (or finishes early if already recording).
bool Cancel(std::string* error = nullptr);

// Snapshot of current state (safe from any thread).
State Get();

}  // namespace gta6d::cinematic_trigger
