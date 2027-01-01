#pragma once

// Retroactive background replay buffer: continuously captures scene data, body movement, and
// process-loopback game audio into a bounded ~1-second segmented RAM ring buffer during live
// gameplay, and serializes/writes saved clips asynchronously on demand without stalling gameplay.

#include <cstddef>
#include <cstdint>
#include <string>

namespace gta6d::retro_record {

struct State {
  bool enabled = false;
  bool active = false;
  int duration_s = 30;
  int memory_mb = 256;
  bool capture_audio = true;
  bool audio_running = false;
  double buffered_s = 0.0;
  size_t segments = 0;
  size_t scene_bytes = 0;
  size_t body_bytes = 0;
  size_t audio_bytes = 0;
  size_t total_bytes = 0;
  bool saving = false;
  uint64_t saves_completed = 0;
  std::string last_saved_path;
  std::string last_wav_path;
  std::string last_error;
  double last_snapshot_ms = 0.0;
  double last_save_ms = 0.0;
};

// Registers script-tick observer and launches the async save worker thread.
void Init();
// Stops background buffering and joins the async save worker thread.
bool Shutdown();

// Called before Director enters freecam or manual record mode so background capture yields cleanly.
void PauseForDirector();

// Queues an asynchronous save of the current rolling buffer to `Films/Replays/<name>.gta6film`
// (plus `.g6move` and `.wav` when available). Empty `name` generates a timestamped clip name.
// Returns immediately after snapshotting RAM so gameplay stays responsive.
bool SaveAsync(const std::string& name, std::string* queued_name, std::string* error);

State Get();

}  // namespace gta6d::retro_record
