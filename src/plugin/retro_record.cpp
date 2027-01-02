#include "plugin/retro_record.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/file_names.h"
#include "core/retro_buffer.h"
#include "core/settings_io.h"
#include "plugin/body_capture.h"
#include "plugin/cinematic_trigger.h"
#include "plugin/director.h"
#include "plugin/free_camera.h"
#include "plugin/game_audio.h"
#include "plugin/game_clock.h"
#include "plugin/keys.h"
#include "plugin/log.h"
#include "plugin/record.h"
#include "plugin/script_tick.h"

namespace gta6d::retro_record {
namespace {

struct SaveJob {
  std::string scene_name;  // e.g. "Replays/Replay 2027-01-01 07-15-02"
  record::Played played;
  std::vector<int16_t> stereo_pcm;
  double snapshot_ms = 0.0;
};

std::mutex g_mutex;
std::atomic<bool> g_active{false};
bool g_paused_for_director = false;
double g_started_at = 0.0;
double g_seg_start = 0.0;
uint64_t g_next_seg_id = 1;
size_t g_last_scene_bytes = 0;
size_t g_last_body_bytes = 0;
RetroSettings g_settings{};
RetroWindow g_window;
AudioRingBuffer g_audio_ring;
GameAudioStream g_audio_stream;

// Async saver worker thread.
std::mutex g_save_mutex;
std::condition_variable g_save_cv;
std::deque<SaveJob> g_save_queue;
bool g_save_closing = false;
bool g_saving = false;
uint64_t g_saves_completed = 0;
std::string g_last_saved_path;
std::string g_last_wav_path;
std::string g_last_error;
double g_last_snapshot_ms = 0.0;
double g_last_save_ms = 0.0;
std::thread g_save_thread;
std::atomic<bool> g_initialized{false};

std::string DefaultClipName() {
  SYSTEMTIME st{};
  GetLocalTime(&st);
  char buf[96];
  std::snprintf(buf, sizeof(buf), "Replays/Replay %04u-%02u-%02u %02u-%02u-%02u",
                st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  return buf;
}

std::string NormalizeClipName(const std::string& raw) {
  if (raw.empty()) return DefaultClipName();
  // If user already included a project slash, keep it; otherwise put under Replays/.
  if (raw.find('/') != std::string::npos || raw.find('\\') != std::string::npos) return raw;
  const std::string safe = SafeFileName(raw);
  return safe.empty() ? DefaultClipName() : ("Replays/" + safe);
}

void StopCaptureLocked() {
  if (!g_active) return;
  g_active = false;
  g_audio_stream.Stop();
  g_audio_ring.Clear();
  g_window.Clear();
  g_last_scene_bytes = 0;
  g_last_body_bytes = 0;
  // Discard active rolling recording only if manual record mode hasn't taken ownership.
  if (!free_camera::Recording()) (void)record::End();
  log::Line("retro: background replay buffer stopped");
}

void StartCaptureLocked(const RetroSettings& s, double now) {
  if (g_active) return;
  g_settings = ClampRetroSettings(s);
  g_window.SetLimits(g_settings.duration_s, g_settings.memory_mb);
  g_window.Clear();
  const size_t audio_budget = std::min<size_t>(static_cast<size_t>(g_settings.memory_mb) * 1024ull * 1024ull / 4,
                                               64ull * 1024ull * 1024ull);
  g_audio_ring.SetLimits(g_settings.duration_s, audio_budget);
  g_audio_ring.Clear();
  g_started_at = now;
  g_seg_start = now;
  g_next_seg_id = 1;
  g_last_scene_bytes = 0;
  g_last_body_bytes = 0;

  record::Begin();
  g_active = true;

  if (g_settings.capture_audio) {
    std::string audio_err;
    if (!g_audio_stream.Start(
            GetCurrentProcessId(),
            [](const int16_t* pcm, size_t frames) {
              g_audio_ring.Push(pcm, frames, game_clock::FrameSeconds());
            },
            &audio_err)) {
      log::Line("retro: audio ring unavailable (%s); continuing with scene & body capture", audio_err.c_str());
    }
  }
  log::Line("retro: background replay buffer started (%d s, %d MB, audio=%s)", g_settings.duration_s,
            g_settings.memory_mb, g_settings.capture_audio ? "on" : "off");
}

void SaveWorker() {
  for (;;) {
    SaveJob job;
    {
      std::unique_lock<std::mutex> lock(g_save_mutex);
      g_save_cv.wait(lock, [] { return g_save_closing || !g_save_queue.empty(); });
      if (g_save_closing && g_save_queue.empty()) return;
      job = std::move(g_save_queue.front());
      g_save_queue.pop_front();
      g_saving = true;
    }

    const auto t0 = std::chrono::steady_clock::now();
    std::string saved_path, wav_path, error;
    const bool ok = director::SaveStandaloneTake(job.played, job.scene_name, job.stereo_pcm, &saved_path, &wav_path, &error);
    const double save_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

    {
      std::lock_guard<std::mutex> lock(g_save_mutex);
      g_saving = false;
      g_last_snapshot_ms = job.snapshot_ms;
      g_last_save_ms = save_ms;
      if (ok) {
        ++g_saves_completed;
        g_last_saved_path = saved_path;
        g_last_wav_path = wav_path;
        g_last_error.clear();
      } else {
        g_last_error = error;
      }
    }

    if (ok) {
      log::Line("retro: saved '%s' (%.1f s, audio=%.1f s, snapshot %.1f ms, async write %.0f ms) -> %s%s",
                job.scene_name.c_str(), job.played.seconds,
                static_cast<double>(job.stereo_pcm.size() / kRetroAudioChannels) / static_cast<double>(kRetroAudioRate),
                job.snapshot_ms, save_ms, saved_path.c_str(),
                wav_path.empty() ? "" : (" + " + wav_path).c_str());
      char note[160];
      std::snprintf(note, sizeof(note), "Saved replay clip (%.1f s) to %s.", job.played.seconds, job.scene_name.c_str());
      director::Tell(note, 1);
    } else {
      log::Line("retro: save '%s' failed after %.0f ms: %s", job.scene_name.c_str(), save_ms, error.c_str());
      director::Tell("Could not save replay clip: " + error + ".", 2);
    }
  }
}

void Step(float) {
  static uint64_t s_keys_rev = ~0ull;
  static RetroSettings s_want{};
  const uint64_t rev = keys::Revision();
  if (rev != s_keys_rev) {
    s_keys_rev = rev;
    s_want = ClampRetroSettings(keys::Get().retro_recording);
  }
  const RetroSettings want = s_want;
  if (!want.enabled && !g_active.load(std::memory_order_relaxed)) {
    return;
  }
  const bool director_busy = free_camera::Get().on || free_camera::Recording() || cinematic_trigger::Get().busy;

  std::lock_guard<std::mutex> lock(g_mutex);
  if (!want.enabled || director_busy) {
    if (g_active) StopCaptureLocked();
    g_settings = want;
    g_paused_for_director = want.enabled && director_busy;
    return;
  }

  g_paused_for_director = false;
  const double now = game_clock::FrameSeconds();
  if (!g_active) {
    // Do not hijack a manually started recording if record::Get().on is already true.
    if (record::Get().on) return;
    StartCaptureLocked(want, now);
    return;
  }

  // Apply live settings updates (duration / memory / audio toggle) seamlessly.
  if (want.duration_s != g_settings.duration_s || want.memory_mb != g_settings.memory_mb) {
    g_settings.duration_s = want.duration_s;
    g_settings.memory_mb = want.memory_mb;
    g_window.SetLimits(want.duration_s, want.memory_mb);
    const size_t audio_budget = std::min<size_t>(static_cast<size_t>(want.memory_mb) * 1024ull * 1024ull / 4,
                                                 64ull * 1024ull * 1024ull);
    g_audio_ring.SetLimits(want.duration_s, audio_budget);
  }
  if (want.capture_audio != g_settings.capture_audio) {
    g_settings.capture_audio = want.capture_audio;
    if (want.capture_audio) {
      std::string err;
      g_audio_stream.Start(
          GetCurrentProcessId(),
          [](const int16_t* pcm, size_t frames) {
            g_audio_ring.Push(pcm, frames, game_clock::FrameSeconds());
          },
          &err);
    } else {
      g_audio_stream.Stop();
      g_audio_ring.Clear();
    }
  }

  // Rotate ~1-second segment and enforce bounded duration + RAM budget.
  if (g_window.ShouldRotate(g_seg_start, now)) {
    const size_t cur_body = body_capture::Get().bytes;
    const size_t cur_audio = g_audio_ring.TotalBytes();
    RetroSegmentMeta seg;
    seg.id = g_next_seg_id++;
    seg.start_s = g_seg_start;
    seg.end_s = now;
    seg.scene_bytes = 16384;  // refined below by live PruneBefore estimate
    seg.body_bytes = cur_body > g_last_body_bytes ? (cur_body - g_last_body_bytes) : 0;
    seg.audio_bytes = g_settings.capture_audio ? static_cast<size_t>(kRetroAudioRate) * kRetroAudioChannels * sizeof(int16_t) : 0;
    g_seg_start = now;

    std::vector<RetroSegmentMeta> evicted;
    g_window.PushClosed(seg, &evicted);

    const double cutoff = g_window.CutoffSeconds();
    size_t live_scene = record::PruneBefore(evicted.empty() ? 0.0 : cutoff);
    size_t live_body = cur_body;
    if (!evicted.empty()) body_capture::PruneBefore(cutoff, &live_body);

    // Reconcile actual live RAM usage against budget; if still over memory_mb, evict more segments and prune again.
    std::vector<RetroSegmentMeta> extra;
    if (g_window.ReconcileTotals(live_scene, live_body, cur_audio, &extra) > 0) {
      const double tighter = g_window.CutoffSeconds();
      live_scene = record::PruneBefore(tighter);
      body_capture::PruneBefore(tighter, &live_body);
      g_window.ReconcileTotals(live_scene, live_body, g_audio_ring.TotalBytes(), nullptr);
    }
    g_last_scene_bytes = live_scene;
    g_last_body_bytes = live_body;
  }
}

}  // namespace

void Init() {
  if (g_initialized.exchange(true)) return;
  {
    std::lock_guard<std::mutex> lock(g_save_mutex);
    g_save_closing = false;
  }
  g_save_thread = std::thread(SaveWorker);
  script_tick::AddFrame(&Step, "retro_record");
}

bool Shutdown() {
  if (!g_initialized.exchange(false)) return true;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    StopCaptureLocked();
  }
  {
    std::lock_guard<std::mutex> lock(g_save_mutex);
    g_save_closing = true;
  }
  g_save_cv.notify_all();
  if (g_save_thread.joinable()) g_save_thread.join();
  return true;
}

void PauseForDirector() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_active) StopCaptureLocked();
  g_paused_for_director = true;
}

bool SaveAsync(const std::string& name, std::string* queued_name, std::string* error) {
  const auto t0 = std::chrono::steady_clock::now();
  SaveJob job;
  job.scene_name = NormalizeClipName(name);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_active) {
      if (error) {
        *error = g_settings.enabled
                     ? "background replay buffer is paused (only active during live gameplay)"
                     : "background replay buffer is turned off (enable it in Settings > Editor or run 'retro on')";
      }
      return false;
    }
    const double now = game_clock::FrameSeconds();
    const double from_s = std::max(g_started_at, now - static_cast<double>(g_settings.duration_s));
    job.played = record::Snapshot(from_s);
    if (job.played.body.size() < 2 && job.played.car.size() < 2) {
      if (error) *error = "not enough gameplay buffered yet (wait a second and try again)";
      return false;
    }
    if (g_settings.capture_audio) {
      double audio_dur = 0.0;
      job.stereo_pcm = g_audio_ring.Snapshot(std::max(1.0, job.played.seconds), &audio_dur);
    }
  }
  job.snapshot_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  if (queued_name) *queued_name = job.scene_name;
  {
    std::lock_guard<std::mutex> lock(g_save_mutex);
    g_save_queue.push_back(std::move(job));
  }
  g_save_cv.notify_one();
  return true;
}

State Get() {
  State s;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const RetroSettings cur = ClampRetroSettings(keys::Get().retro_recording);
    s.enabled = cur.enabled;
    s.active = g_active;
    s.duration_s = cur.duration_s;
    s.memory_mb = cur.memory_mb;
    s.capture_audio = cur.capture_audio;
    s.audio_running = g_audio_stream.Running();
    s.segments = g_window.SegmentCount();
    s.buffered_s = g_active ? std::min<double>(static_cast<double>(cur.duration_s),
                                               std::max(g_window.BufferedSeconds(),
                                                        std::max(0.0, game_clock::FrameSeconds() - g_started_at)))
                            : 0.0;
    s.scene_bytes = g_last_scene_bytes;
    s.body_bytes = g_active ? body_capture::Get().bytes : 0;
    s.audio_bytes = g_audio_ring.TotalBytes();
    s.total_bytes = s.scene_bytes + s.body_bytes + s.audio_bytes;
  }
  {
    std::lock_guard<std::mutex> lock(g_save_mutex);
    s.saving = g_saving || !g_save_queue.empty();
    s.saves_completed = g_saves_completed;
    s.last_saved_path = g_last_saved_path;
    s.last_wav_path = g_last_wav_path;
    s.last_error = g_last_error;
    s.last_snapshot_ms = g_last_snapshot_ms;
    s.last_save_ms = g_last_save_ms;
  }
  return s;
}

}  // namespace gta6d::retro_record
