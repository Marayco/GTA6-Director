#include "core/retro_buffer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <utility>

namespace gta6d {

RetroSettings ClampRetroSettings(RetroSettings s) {
  s.duration_s = std::clamp(s.duration_s, kRetroDurationMin, kRetroDurationMax);
  s.memory_mb = std::clamp(s.memory_mb, kRetroMemoryMinMb, kRetroMemoryMaxMb);
  return s;
}

json::Value RetroSettingsValue(const RetroSettings& raw) {
  const RetroSettings s = ClampRetroSettings(raw);
  json::Value obj = json::Value::Object();
  obj.Set("enabled", json::Value::Bool(s.enabled));
  obj.Set("duration_s", json::Value::Number(s.duration_s));
  obj.Set("memory_mb", json::Value::Number(s.memory_mb));
  obj.Set("capture_audio", json::Value::Bool(s.capture_audio));
  return obj;
}

void ReadRetroSettings(const json::Value& value, RetroSettings* s) {
  if (!s || !value.is_object()) return;
  RetroSettings next = *s;
  if (const json::Value* v = value.Find("enabled"); v && v->is_bool()) next.enabled = v->as_bool();
  if (const json::Value* v = value.Find("duration_s"); v && v->is_number()) next.duration_s = v->as_int(next.duration_s);
  if (const json::Value* v = value.Find("memory_mb"); v && v->is_number()) next.memory_mb = v->as_int(next.memory_mb);
  if (const json::Value* v = value.Find("capture_audio"); v && v->is_bool()) next.capture_audio = v->as_bool();
  *s = ClampRetroSettings(next);
}

// --- RetroWindow --------------------------------------------------------------------------------

RetroWindow::RetroWindow(int duration_s, int memory_mb) { SetLimits(duration_s, memory_mb); }

void RetroWindow::SetLimits(int duration_s, int memory_mb) {
  duration_s_ = std::clamp(duration_s, kRetroDurationMin, kRetroDurationMax);
  memory_mb_ = std::clamp(memory_mb, kRetroMemoryMinMb, kRetroMemoryMaxMb);
  EvictToFit(nullptr);
}

size_t RetroWindow::PushClosed(const RetroSegmentMeta& seg, std::vector<RetroSegmentMeta>* evicted) {
  segments_.push_back(seg);
  scene_bytes_ += seg.scene_bytes;
  body_bytes_ += seg.body_bytes;
  audio_bytes_ += seg.audio_bytes;
  return EvictToFit(evicted);
}

size_t RetroWindow::ReconcileTotals(size_t live_scene_bytes, size_t live_body_bytes, size_t live_audio_bytes,
                                    std::vector<RetroSegmentMeta>* evicted) {
  if (segments_.empty()) return 0;
  // Distribute live totals proportionally across segments so eviction estimates stay truthful.
  const size_t n = segments_.size();
  const size_t per_scene = live_scene_bytes / n;
  const size_t per_body = live_body_bytes / n;
  const size_t per_audio = live_audio_bytes / n;
  scene_bytes_ = 0;
  body_bytes_ = 0;
  audio_bytes_ = 0;
  for (size_t i = 0; i < n; ++i) {
    segments_[i].scene_bytes = per_scene + (i + 1 == n ? live_scene_bytes % n : 0);
    segments_[i].body_bytes = per_body + (i + 1 == n ? live_body_bytes % n : 0);
    segments_[i].audio_bytes = per_audio + (i + 1 == n ? live_audio_bytes % n : 0);
    scene_bytes_ += segments_[i].scene_bytes;
    body_bytes_ += segments_[i].body_bytes;
    audio_bytes_ += segments_[i].audio_bytes;
  }
  return EvictToFit(evicted);
}

size_t RetroWindow::EvictToFit(std::vector<RetroSegmentMeta>* evicted) {
  size_t count = 0;
  const size_t budget = memory_limit_bytes();
  // Allow one segment of slack on duration so a query for the last `duration_s` always has full coverage.
  const double max_span = static_cast<double>(duration_s_) + kRetroSegmentSeconds;
  while (segments_.size() > 1) {
    const double span = segments_.back().end_s - segments_.front().start_s;
    const bool over_time = span > max_span && (segments_.back().end_s - segments_[1].start_s) >= static_cast<double>(duration_s_);
    const bool over_mem = TotalBytes() > budget;
    if (!over_time && !over_mem) break;
    const RetroSegmentMeta old = segments_.front();
    segments_.pop_front();
    scene_bytes_ = scene_bytes_ >= old.scene_bytes ? scene_bytes_ - old.scene_bytes : 0;
    body_bytes_ = body_bytes_ >= old.body_bytes ? body_bytes_ - old.body_bytes : 0;
    audio_bytes_ = audio_bytes_ >= old.audio_bytes ? audio_bytes_ - old.audio_bytes : 0;
    if (evicted) evicted->push_back(old);
    ++count;
  }
  return count;
}

void RetroWindow::Clear() {
  segments_.clear();
  scene_bytes_ = 0;
  body_bytes_ = 0;
  audio_bytes_ = 0;
}

// --- AudioRingBuffer ----------------------------------------------------------------------------

void AudioRingBuffer::SetLimits(int duration_s, size_t max_bytes) {
  std::lock_guard<std::mutex> lock(mutex_);
  duration_s_ = std::clamp(duration_s, kRetroDurationMin, kRetroDurationMax);
  max_bytes_ = std::max<size_t>(max_bytes, static_cast<size_t>(kRetroAudioRate) * kRetroAudioChannels * sizeof(int16_t) * 2);
  EvictLocked();
}

void AudioRingBuffer::Clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  closed_.clear();
  current_ = Segment{};
  spare_pcm_.clear();
  closed_bytes_ = 0;
}

void AudioRingBuffer::Push(const int16_t* stereo, size_t frames, double now_s) {
  if (!stereo || frames == 0) return;
  const size_t kSegSamples = static_cast<size_t>(kRetroAudioRate) * kRetroAudioChannels;
  std::lock_guard<std::mutex> lock(mutex_);
  const size_t total_samples = frames * kRetroAudioChannels;
  size_t offset = 0;
  while (offset < total_samples) {
    if (current_.pcm.empty()) {
      current_.start_s = now_s;
      if (spare_pcm_.capacity() >= kSegSamples) {
        current_.pcm.swap(spare_pcm_);
        current_.pcm.clear();
      } else {
        current_.pcm.reserve(kSegSamples);
      }
    }
    const size_t room = current_.pcm.size() < kSegSamples ? (kSegSamples - current_.pcm.size()) : 0;
    const size_t take = std::min(total_samples - offset, room > 0 ? room : kSegSamples);
    current_.pcm.insert(current_.pcm.end(), stereo + offset, stereo + offset + take);
    const double seg_dur = static_cast<double>(current_.pcm.size() / kRetroAudioChannels) / static_cast<double>(kRetroAudioRate);
    current_.end_s = current_.start_s + seg_dur;
    offset += take;
    if (current_.pcm.size() >= kSegSamples) {
      closed_bytes_ += current_.pcm.size() * sizeof(int16_t);
      closed_.push_back(std::move(current_));
      current_ = Segment{};
      EvictLocked();
    }
  }
}

void AudioRingBuffer::EvictLocked() {
  const size_t max_segments = static_cast<size_t>(duration_s_) + 1;
  while (closed_.size() > 1) {
    const size_t total_bytes = closed_bytes_ + current_.pcm.size() * sizeof(int16_t);
    if (closed_.size() <= max_segments && total_bytes <= max_bytes_) break;
    const size_t drop = closed_.front().pcm.size() * sizeof(int16_t);
    if (spare_pcm_.capacity() < closed_.front().pcm.capacity()) {
      spare_pcm_ = std::move(closed_.front().pcm);
      spare_pcm_.clear();
    }
    closed_.pop_front();
    closed_bytes_ = closed_bytes_ >= drop ? closed_bytes_ - drop : 0;
  }
}

std::vector<int16_t> AudioRingBuffer::Snapshot(double max_seconds, double* out_duration_s) const {
  std::lock_guard<std::mutex> lock(mutex_);
  size_t total_samples = current_.pcm.size();
  for (const Segment& seg : closed_) total_samples += seg.pcm.size();
  if (total_samples == 0) {
    if (out_duration_s) *out_duration_s = 0.0;
    return {};
  }
  const size_t max_frames = max_seconds > 0.0
                                ? static_cast<size_t>(std::ceil(max_seconds * static_cast<double>(kRetroAudioRate)))
                                : total_samples / kRetroAudioChannels;
  const size_t wanted_samples = std::min(total_samples, max_frames * kRetroAudioChannels);
  size_t skip = total_samples - wanted_samples;
  std::vector<int16_t> out;
  out.reserve(wanted_samples);
  const auto append_seg = [&](const Segment& seg) {
    if (skip >= seg.pcm.size()) {
      skip -= seg.pcm.size();
      return;
    }
    out.insert(out.end(), seg.pcm.begin() + static_cast<std::ptrdiff_t>(skip), seg.pcm.end());
    skip = 0;
  };
  for (const Segment& seg : closed_) append_seg(seg);
  append_seg(current_);
  if (out_duration_s) {
    *out_duration_s = static_cast<double>(out.size() / kRetroAudioChannels) / static_cast<double>(kRetroAudioRate);
  }
  return out;
}

double AudioRingBuffer::BufferedSeconds() const {
  std::lock_guard<std::mutex> lock(mutex_);
  size_t total_samples = current_.pcm.size();
  for (const Segment& seg : closed_) total_samples += seg.pcm.size();
  return static_cast<double>(total_samples / kRetroAudioChannels) / static_cast<double>(kRetroAudioRate);
}

size_t AudioRingBuffer::TotalBytes() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return closed_bytes_ + current_.pcm.size() * sizeof(int16_t);
}

size_t AudioRingBuffer::SegmentCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return closed_.size() + (current_.pcm.empty() ? 0 : 1);
}

// --- WAV writer ---------------------------------------------------------------------------------

bool WriteWavFile(const std::filesystem::path& path, const std::vector<int16_t>& stereo, uint32_t sample_rate,
                  std::string* error) {
  if (stereo.empty() || sample_rate == 0) {
    if (error) *error = "no audio samples to write";
    return false;
  }
  std::error_code ec;
  if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);

  const uint64_t data_bytes64 = static_cast<uint64_t>(stereo.size()) * sizeof(int16_t);
  if (data_bytes64 > 0xFFFFF000ull) {
    if (error) *error = "WAV exceeds 4 GB limit";
    return false;
  }
  const uint32_t data_bytes = static_cast<uint32_t>(data_bytes64);
  const uint32_t riff_size = 36u + data_bytes;
  const uint16_t channels = kRetroAudioChannels;
  const uint16_t bits_per_sample = 16;
  const uint16_t block_align = static_cast<uint16_t>(channels * (bits_per_sample / 8));
  const uint32_t byte_rate = sample_rate * block_align;

  uint8_t header[44] = {};
  std::memcpy(header + 0, "RIFF", 4);
  std::memcpy(header + 4, &riff_size, 4);
  std::memcpy(header + 8, "WAVE", 4);
  std::memcpy(header + 12, "fmt ", 4);
  const uint32_t fmt_size = 16;
  const uint16_t audio_fmt = 1;  // PCM
  std::memcpy(header + 16, &fmt_size, 4);
  std::memcpy(header + 20, &audio_fmt, 2);
  std::memcpy(header + 22, &channels, 2);
  std::memcpy(header + 24, &sample_rate, 4);
  std::memcpy(header + 28, &byte_rate, 4);
  std::memcpy(header + 32, &block_align, 2);
  std::memcpy(header + 34, &bits_per_sample, 2);
  std::memcpy(header + 36, "data", 4);
  std::memcpy(header + 40, &data_bytes, 4);

  std::filesystem::path tmp = path;
  tmp += L".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
      if (error) *error = "could not open WAV file for writing";
      return false;
    }
    out.write(reinterpret_cast<const char*>(header), sizeof(header));
    out.write(reinterpret_cast<const char*>(stereo.data()), static_cast<std::streamsize>(data_bytes));
    if (!out.good()) {
      if (error) *error = "failed writing WAV audio data";
      out.close();
      std::filesystem::remove(tmp, ec);
      return false;
    }
  }
  std::filesystem::rename(tmp, path, ec);
  if (ec) {
    // Fallback if destination already exists on Windows.
    std::filesystem::remove(path, ec);
    ec.clear();
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
      std::filesystem::remove(tmp, ec);
      if (error) *error = "could not finalize WAV file";
      return false;
    }
  }
  return true;
}

// --- BodyTrack pruning & rebasing ---------------------------------------------------------------

size_t PruneBodyTrackBlocks(BodyTrack* track, double cutoff_rel_s) {
  if (!track || track->blocks.empty() || !(cutoff_rel_s > 0.0)) return 0;
  const uint32_t cutoff_tick = static_cast<uint32_t>(std::min<double>(cutoff_rel_s * kBodyTicks, 4294967295.0));
  size_t drop = 0;
  // Keep at least the last block even if all blocks are older, or keep any block whose end >= cutoff_tick.
  while (drop + 1 < track->blocks.size()) {
    const BodyBlock& blk = track->blocks[drop];
    if (blk.times.empty() || blk.times.back() < cutoff_tick) {
      ++drop;
    } else {
      break;
    }
  }
  if (drop > 0) {
    track->blocks.erase(track->blocks.begin(), track->blocks.begin() + static_cast<std::ptrdiff_t>(drop));
    track->blocks_bytes_ = 0;
    track->blocks_counted_ = 0;
  }
  // Prune held/back/face records that ended strictly before cutoff_rel_s.
  if (!track->held.empty()) {
    track->held.erase(std::remove_if(track->held.begin(), track->held.end(),
                                     [cutoff_rel_s](const HeldSpan& s) { return s.until < cutoff_rel_s; }),
                      track->held.end());
  }
  if (!track->back.empty()) {
    track->back.erase(std::remove_if(track->back.begin(), track->back.end(),
                                     [cutoff_rel_s](const BackGunSpan& s) { return s.until < cutoff_rel_s; }),
                      track->back.end());
  }
  // Prune delta-encoded face timeline only on full keyframe boundaries so remaining deltas stay valid.
  if (!track->face.times.empty() && track->face.times.size() == track->face.is_key.size() &&
      track->face.offsets.size() == track->face.times.size() + 1) {
    size_t last_key_before = 0;
    for (size_t i = 0; i + 1 < track->face.times.size(); ++i) {
      if (track->face.times[i] < cutoff_tick && track->face.is_key[i] != 0) last_key_before = i;
    }
    if (last_key_before > 0) {
      const uint32_t drop_u16 = track->face.offsets[last_key_before];
      track->face.times.erase(track->face.times.begin(),
                              track->face.times.begin() + static_cast<std::ptrdiff_t>(last_key_before));
      track->face.is_key.erase(track->face.is_key.begin(),
                               track->face.is_key.begin() + static_cast<std::ptrdiff_t>(last_key_before));
      track->face.offsets.erase(track->face.offsets.begin(),
                                track->face.offsets.begin() + static_cast<std::ptrdiff_t>(last_key_before));
      for (uint32_t& off : track->face.offsets) off = off >= drop_u16 ? off - drop_u16 : 0u;
      if (drop_u16 <= track->face.data.size()) {
        track->face.data.erase(track->face.data.begin(),
                               track->face.data.begin() + static_cast<std::ptrdiff_t>(drop_u16));
      }
    }
  }
  return drop;
}

void RebaseBodyTrack(BodyTrack* track, double shift_s) {
  if (!track || !(shift_s > 0.0)) return;
  const uint32_t shift_ticks = static_cast<uint32_t>(std::min<double>(shift_s * kBodyTicks, 4294967295.0));
  for (BodyBlock& blk : track->blocks) {
    uint32_t prev = 0;
    bool has_prev = false;
    for (uint32_t& t : blk.times) {
      uint32_t nt = t > shift_ticks ? t - shift_ticks : 0u;
      if (has_prev && nt <= prev) nt = prev + 1u;
      t = nt;
      prev = nt;
      has_prev = true;
    }
  }
  for (HeldSpan& s : track->held) {
    s.from = std::max(0.0, s.from - shift_s);
    s.until = std::max(s.from, s.until - shift_s);
  }
  for (BackGunSpan& s : track->back) {
    s.from = std::max(0.0, s.from - shift_s);
    s.until = std::max(s.from, s.until - shift_s);
  }
  uint32_t prev_face = 0;
  bool has_face = false;
  for (uint32_t& t : track->face.times) {
    uint32_t nt = t > shift_ticks ? t - shift_ticks : 0u;
    if (has_face && nt <= prev_face) nt = prev_face + 1u;
    t = nt;
    prev_face = nt;
    has_face = true;
  }
  track->blocks_bytes_ = 0;
  track->blocks_counted_ = 0;
}

}  // namespace gta6d
