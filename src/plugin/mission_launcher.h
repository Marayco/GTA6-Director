#pragma once

// In-game story & side mission and checkpoint launcher for GTA VI build 1.0.2.1.
//
// Supports three cooperating, 100% removable, zero-bytecode-patch launch paths:
//  1. Direct Checkpoint Launch: streams the target mission script program, redirects the
//     freeroam hub activity relaunch (0x8A6A62BF -> target) via the launch-by-hash pointer slot,
//     splices the chosen 0x6894 checkpoint record into the 0x2AF7 GC launch envelope, and guards
//     the launched thread against hub teardown with removable native hooks.
//  2. Story Flow Jump Fallback: when no freeroam donor activity is active (e.g. fresh Chapter 1 /
//     Prologue save) or a chapter-gated interior is needed, backs up the player's save folder
//     automatically, invokes FlowController::StopFlow + Jump on story000's flow graph with the
//     0x2AF7 checkpoint splicer armed, and either launches directly or moves the player to the
//     mission trigger once the flow settles.
//  3. Live Checkpoint Switch / Quit: when the target mission is already running, re-arms the
//     0x2AF7 checkpoint splicer and submits the native pause-menu Retry Checkpoint (or Quit) event.
//
// When `keep_outfits` is enabled, snapshots the active protagonist's outfit (look + MetaPed pieces)
// before launch and restores it once the mission/checkpoint initializes.

#include <cstdint>
#include <string>
#include <vector>

#include "core/missions.h"

namespace gta6d::mission_launcher {

enum class Phase {
  Idle,
  Streaming,
  Redirecting,
  FlowJumping,
  ApproachingTrigger,
  RetryingCheckpoint,
  Running,
  Failed,
};

struct State {
  bool hook_installed = false;
  bool veto_installed = false;
  bool donor_ready = false;
  bool mission_flag = false;
  Phase phase = Phase::Idle;
  std::string phase_name;
  std::string mission_id;
  std::string mission_name;
  uint32_t target_script = 0;
  uint32_t target_checkpoint = 0;
  uint32_t active_script = 0;
  uint32_t active_tid = 0;
  uint32_t live_checkpoint = 0;
  uint32_t service_id = 0;
  uint32_t hub_donor = 0;
  std::string live_scene;
  bool keep_outfits = false;
  bool outfit_restored = false;
  std::string backup_dir;
  std::string detail;
};

// Registers the per-frame script-tick step (call before script_tick::Install).
void Init();
// Cleanly restores all hooks, pins, and streaming references before DLL unload.
bool Shutdown();

// Starts a mission at `checkpoint_index` (0-based into entry.checkpoints; or raw `checkpoint_hash_override`
// when non-zero). Thread-safe: schedules launch work onto the script tick and returns immediately.
bool Start(const MissionEntry& entry, int checkpoint_index, bool keep_outfits, std::string* error,
           uint32_t checkpoint_hash_override = 0, bool force_flow_jump = false);

// Jumps an already-running mission to a specific checkpoint hash via Retry Checkpoint + 0x2AF7 splice.
bool JumpCheckpoint(uint32_t checkpoint_hash, std::string* error);

// Cleanly stops / quits the active launched mission and disarms any pending launch.
bool Stop(std::string* error);

// Queues an in-game autosave (native 0x25B9A814D864F969) on the script tick.
bool AutoSave(std::string* error);

// Terminates introcredits (0xF024C932) if running on the script tick.
bool SkipIntro(std::string* error);

// Reads active story flow node IDs on the script tick (read-only).
bool FlowActiveNodes(std::vector<uint32_t>* out, std::string* error);

// Snapshot of live mission and launcher telemetry (safe from any thread).
State Get();

}  // namespace gta6d::mission_launcher
