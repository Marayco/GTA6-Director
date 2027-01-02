#pragma once

// Retroactive recording settings, ~1-second segment ring buffer accounting, bounded PCM audio ring
// buffer, WAV writer, and BodyTrack window-pruning helpers. Pure core logic: touches no game state.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "core/body_track.h"
#include "core/json.h"

namespace gta6d {

inline constexpr int kRetroDurationMin = 5;
inline constexpr int kRetroDurationMax = 120;
inline constexpr int kRetroDurationDefault = 30;

inline constexpr int kRetroMemoryMinMb = 64;
inline constexpr int kRetroMemoryMaxMb = 1024;
inline constexpr int kRetroMemoryDefaultMb = 256;

inline constexpr double kRetroSegmentSeconds = 1.0;
inline constexpr uint32_t kRetroAudioRate = 48000;
inline constexpr uint16_t kRetroAudioChannels = 2;

struct RetroSettings {
  bool enabled = false;
  int duration_s = kRetroDurationDefault;
  int memory_mb = kRetroMemoryDefaultMb;
  bool capture_audio = true;

  bool operator==(const RetroSettings& other) const {
    return enabled == other.enabled && duration_s == other.duration_s && memory_mb == other.memory_mb &&
           capture_audio == other.capture_audio;
  }
  bool operator!=(const RetroSettings& other) const { return !(*this == other); }
};

RetroSettings ClampRetroSettings(RetroSettings s);
json::Value RetroSettingsValue(const RetroSettings& s);
void ReadRetroSettings(const json::Value& value, RetroSettings* s);

// Metadata for one closed ~1-second segment in the retroactive ring buffer.
struct RetroSegmentMeta {
  uint64_t id = 0;
  double start_s = 0.0;
  double end_s = 0.0;
  size_t scene_bytes = 0;
  size_t body_bytes = 0;
  size_t audio_bytes = 0;

  double duration() const { return end_s > start_s ? end_s - start_s : 0.0; }
  size_t total_bytes() const { return scene_bytes + body_bytes + audio_bytes; }
};

// Bounded ring buffer window planner over ~1-second segments. Enforces both duration_s and memory_mb
// by evicting the oldest closed segments while always preserving at least the newest segment.
class RetroWindow {
 public:
  RetroWindow() = default;
  explicit RetroWindow(int duration_s, int memory_mb);

  void SetLimits(int duration_s, int memory_mb);
  int duration_s() const { return duration_s_; }
  int memory_mb() const { return memory_mb_; }
  size_t memory_limit_bytes() const { return static_cast<size_t>(memory_mb_) * 1024ull * 1024ull; }

  bool ShouldRotate(double segment_start_s, double now_s) const {
    return now_s - segment_start_s >= kRetroSegmentSeconds;
  }

  // Pushes a closed ~1-second segment and evicts oldest segments exceeding duration or memory limits.
  // Returns the number of evicted segments; appends evicted metadata to `evicted` if non-null.
  size_t PushClosed(const RetroSegmentMeta& seg, std::vector<RetroSegmentMeta>* evicted = nullptr);

  // Updates byte accounting of existing segments (e.g. after pruning live recorder buffers) without
  // changing timestamps; returns evicted count if the updated total exceeds memory budget.
  size_t ReconcileTotals(size_t live_scene_bytes, size_t live_body_bytes, size_t live_audio_bytes,
                         std::vector<RetroSegmentMeta>* evicted = nullptr);

  void Clear();

  bool empty() const { return segments_.empty(); }
  size_t SegmentCount() const { return segments_.size(); }
  double CutoffSeconds() const { return segments_.empty() ? 0.0 : segments_.front().start_s; }
  double LatestSeconds() const { return segments_.empty() ? 0.0 : segments_.back().end_s; }
  double BufferedSeconds() const {
    return segments_.empty() ? 0.0 : std::max(0.0, segments_.back().end_s - segments_.front().start_s);
  }
  size_t SceneBytes() const { return scene_bytes_; }
  size_t BodyBytes() const { return body_bytes_; }
  size_t AudioBytes() const { return audio_bytes_; }
  size_t TotalBytes() const { return scene_bytes_ + body_bytes_ + audio_bytes_; }
  const std::deque<RetroSegmentMeta>& segments() const { return segments_; }

 private:
  size_t EvictToFit(std::vector<RetroSegmentMeta>* evicted);

  int duration_s_ = kRetroDurationDefault;
  int memory_mb_ = kRetroMemoryDefaultMb;
  std::deque<RetroSegmentMeta> segments_;
  size_t scene_bytes_ = 0;
  size_t body_bytes_ = 0;
  size_t audio_bytes_ = 0;
};

// Thread-safe ~1-second segmented ring buffer for 48 kHz stereo int16 PCM game audio.
class AudioRingBuffer {
 public:
  AudioRingBuffer() = default;
  void SetLimits(int duration_s, size_t max_bytes);
  void Clear();

  // Appends interleaved stereo int16 frames (`frames` frame pairs = `frames * 2` int16 values).
  void Push(const int16_t* stereo, size_t frames, double now_s);

  // Copies up to the last `max_seconds` of stereo PCM samples. Returns interleaved stereo samples.
  std::vector<int16_t> Snapshot(double max_seconds, double* out_duration_s = nullptr) const;

  double BufferedSeconds() const;
  size_t TotalBytes() const;
  size_t SegmentCount() const;

 private:
  struct Segment {
    double start_s = 0.0;
    double end_s = 0.0;
    std::vector<int16_t> pcm;  // interleaved stereo int16
  };
  void EvictLocked();

  mutable std::mutex mutex_;
  int duration_s_ = kRetroDurationDefault;
  size_t max_bytes_ = 32ull * 1024ull * 1024ull;
  std::deque<Segment> closed_;
  Segment current_;
  std::vector<int16_t> spare_pcm_;
  size_t closed_bytes_ = 0;
};

// Writes interleaved 16-bit stereo PCM to a standard RIFF/WAVE file atomically.
bool WriteWavFile(const std::filesystem::path& path, const std::vector<int16_t>& stereo,
                  uint32_t sample_rate = kRetroAudioRate, std::string* error = nullptr);

// Drops finalized BodyBlocks strictly older than `cutoff_rel_s` (preserving the block spanning
// `cutoff_rel_s`), plus expired held/back/face entries. Returns number of blocks removed.
size_t PruneBodyTrackBlocks(BodyTrack* track, double cutoff_rel_s);

// Rebases a cloned BodyTrack's timestamps by subtracting `shift_s` (clamped to 0) so saved replay
// clips start cleanly near t = 0 regardless of how long background buffering ran.
void RebaseBodyTrack(BodyTrack* track, double shift_s);

}  // namespace gta6d
