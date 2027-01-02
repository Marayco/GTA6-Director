#include "plugin/cinematic_trigger.h"

#include <windows.h>

#include <atomic>
#include <mutex>

#include "core/film_projects.h"
#include "plugin/director.h"
#include "plugin/free_camera.h"
#include "plugin/log.h"
#include "plugin/mission_launcher.h"
#include "plugin/natives.h"
#include "plugin/parity.h"
#include "plugin/picture.h"
#include "plugin/script_tick.h"
#include "ui/files.h"

namespace gta6d::cinematic_trigger {
namespace {

constexpr uint64_t kCutsceneRuns = 0x5729033625EDA6F2ull;  // IS_CUTSCENE_ACTIVE (build 1.0.2.1)
constexpr uint64_t kLaunchTimeoutMs = 95000;
constexpr uint64_t kCutsceneWaitFallbackMs = 7000;         // start recording scripted scenes even if native flag stays false
constexpr uint64_t kMinCutsceneRecordMs = 2000;
constexpr uint64_t kCutsceneEndGraceMs = 1800;             // bridge brief black fades between back-to-back shots
constexpr double kDefaultMaxRecordS = 180.0;
constexpr double kNoCutsceneMaxRecordS = 20.0;             // cap when no native cutscene flag ever asserted

const char* PhaseName(Phase p) {
  switch (p) {
    case Phase::Idle: return "idle";
    case Phase::OpeningSaved: return "opening_saved";
    case Phase::Launching: return "launching";
    case Phase::WaitingForCutscene: return "waiting_for_cutscene";
    case Phase::Recording: return "recording";
    case Phase::Saving: return "saving";
    case Phase::Ready: return "ready";
    case Phase::Failed: return "failed";
  }
  return "idle";
}

struct Job {
  MissionEntry mission;
  int checkpoint_index = 0;
  std::string cinematic_id;
  std::string name;
  std::string scene_name;
  std::string parity_path;
  bool keep_outfits = true;
  bool rerecord = false;
  double max_record_s = kDefaultMaxRecordS;
};

std::mutex g_mutex;
State g_state;
std::atomic<bool> g_cutscene_active{false};
std::atomic<bool> g_screen_dark{false};
std::atomic<uint64_t> g_last_tick_ms{0};
std::atomic<bool> g_job_active{false};
std::atomic<bool> g_cancel{false};
std::atomic<bool> g_shutdown{false};
HANDLE g_worker = nullptr;
bool g_step_added = false;

void Step(float) {
  if (!g_job_active.load(std::memory_order_relaxed) || natives::Count() == 0) return;
  const bool active = (natives::Call(kCutsceneRuns, natives::Args()).Int() & 0xFF) != 0;
  const picture::Fade fade = picture::Look();
  g_cutscene_active.store(active, std::memory_order_relaxed);
  g_screen_dark.store(fade.out || fade.loading, std::memory_order_relaxed);
  g_last_tick_ms.store(GetTickCount64(), std::memory_order_relaxed);
}

void UpdatePhase(Phase phase, const std::string& detail, double elapsed_s = -1.0, double recorded_s = -1.0) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_state.phase = phase;
  g_state.phase_name = PhaseName(phase);
  g_state.detail = detail;
  g_state.cutscene_active = g_cutscene_active.load(std::memory_order_relaxed);
  g_state.busy = phase == Phase::OpeningSaved || phase == Phase::Launching || phase == Phase::WaitingForCutscene ||
                 phase == Phase::Recording || phase == Phase::Saving;
  if (elapsed_s >= 0.0) g_state.elapsed_s = elapsed_s;
  if (recorded_s >= 0.0) g_state.recorded_s = recorded_s;
}

bool SleepChecked(DWORD ms) {
  const uint64_t end = GetTickCount64() + ms;
  while (GetTickCount64() < end) {
    if (g_shutdown.load() || g_cancel.load()) return false;
    Sleep(25);
  }
  return !g_shutdown.load() && !g_cancel.load();
}

void RunJob(Job job) {
  struct ActiveGuard {
    ActiveGuard() { g_job_active.store(true, std::memory_order_release); }
    ~ActiveGuard() { g_job_active.store(false, std::memory_order_release); }
  } active_guard;
  const uint64_t started_ms = GetTickCount64();
  const auto elapsed = [&] { return static_cast<double>(GetTickCount64() - started_ms) / 1000.0; };
  auto fail = [&](const std::string& reason) {
    log::Line("cinematic_trigger: failed (%s): %s", job.scene_name.c_str(), reason.c_str());
    parity::Stop();
    if (free_camera::Recording()) {
      std::string ignored;
      free_camera::StopRecording(&ignored);
    }
    UpdatePhase(Phase::Failed, reason, elapsed());
    director::Tell("Cinematic capture failed: " + reason, 2);
  };

  // Fast path: if already captured and not re-recording, open the saved Director project directly.
  if (!job.rerecord) {
    SavedFilm existing;
    std::string find_err;
    if (FindFilm(ListFilms(ui::FilmsFolders()), job.scene_name, &existing, &find_err)) {
      UpdatePhase(Phase::OpeningSaved, "Opening saved cinematic project " + job.scene_name, elapsed());
      if (!free_camera::Get().on) {
        std::string enter_err;
        if (!free_camera::Enter(&enter_err)) {
          fail("could not open Director: " + enter_err);
          return;
        }
      }
      // Clear only if opening from a clean slate; OpenScene protects unsaved user changes.
      std::string open_err;
      if (!director::OpenScene(job.scene_name, &open_err)) {
        fail(open_err);
        return;
      }
      {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_state.saved_path = existing.path;
      }
      UpdatePhase(Phase::Ready, "Opened saved cinematic project: " + job.name, elapsed(), 0.0);
      director::Tell("Opened cinematic: " + job.name, 1);
      log::Line("cinematic_trigger: opened existing project %s", existing.path.c_str());
      return;
    }
  }

  // Capture path: leave Director cleanly so the game runs live, clear the staging film, and launch checkpoint.
  UpdatePhase(Phase::Launching, "Launching " + job.name + "...", elapsed());
  if (free_camera::Get().on) {
    std::string leave_err;
    if (!free_camera::Leave(&leave_err)) {
      fail("could not leave Director: " + leave_err);
      return;
    }
    if (!SleepChecked(250)) {
      fail("cancelled");
      return;
    }
    // Give freeroam a brief moment to spawn a hub donor after unfreezing from Director so direct launch succeeds.
    for (int i = 0; i < 30; ++i) {
      const mission_launcher::State ms = mission_launcher::Get();
      if (ms.donor_ready) break;
      if (!SleepChecked(100)) {
        fail("cancelled");
        return;
      }
    }
  }
  director::Clear();
  {
    std::string skip_err;
    mission_launcher::SkipIntro(&skip_err);
    SleepChecked(150);
  }

  {
    const mission_launcher::State pre = mission_launcher::Get();
    log::Line("cinematic_trigger: pre-launch state donor_ready=%d hub=0x%08X svc=%u mflag=%d",
              pre.donor_ready ? 1 : 0, pre.hub_donor, pre.service_id, pre.mission_flag ? 1 : 0);
  }
  std::string start_err;
  if (!mission_launcher::Start(job.mission, job.checkpoint_index, job.keep_outfits, &start_err)) {
    fail("mission launch failed: " + start_err);
    return;
  }
  log::Line("cinematic_trigger: launched %s cp=%d (%s)", job.mission.id.c_str(), job.checkpoint_index, job.scene_name.c_str());

  // Phase 1: Wait for the mission launcher to reach Running (never trigger on a stale prior cutscene!).
  uint64_t running_since = 0;
  while (true) {
    if (g_shutdown.load() || g_cancel.load()) {
      std::string ignored;
      mission_launcher::Stop(&ignored);
      fail("cancelled");
      return;
    }
    const mission_launcher::State ms = mission_launcher::Get();
    if (ms.phase == mission_launcher::Phase::Failed) {
      fail(ms.detail.empty() ? "mission launcher failed" : ms.detail);
      return;
    }
    if (ms.phase == mission_launcher::Phase::Running) {
      if (ms.active_tid == 0) {
        fail("mission launcher reported running without an active mission script thread");
        return;
      }
      running_since = GetTickCount64();
      break;
    }
    if (GetTickCount64() - started_ms > kLaunchTimeoutMs) {
      std::string ignored;
      mission_launcher::Stop(&ignored);
      fail("timed out waiting for mission checkpoint to start (" + ms.phase_name + ")");
      return;
    }
    UpdatePhase(Phase::Launching, "Loading " + job.name + " (" + ms.phase_name + ")...", elapsed());
    Sleep(40);
  }

  // Optional live parity trace while the cutscene runs.
  if (!job.parity_path.empty()) {
    std::string perr;
    if (!parity::Start(job.parity_path, 60.0f, 100u, nullptr, &perr)) {
      log::Line("cinematic_trigger: parity start failed (%s): %s", job.parity_path.c_str(), perr.c_str());
    }
  }

  // Phase 2: Wait for checkpoint teleport / fade-in to finish and IS_CUTSCENE_ACTIVE to go true
  // (or fall back after a short grace window of visible, active script ticks for in-engine scripted scenes).
  bool saw_cutscene = false;
  bool saw_dark = g_screen_dark.load(std::memory_order_relaxed);
  uint64_t active_wait_ms = 0;
  uint64_t last_script_ticks = script_tick::Get().ticks;
  uint64_t last_poll_ms = GetTickCount64();
  while (!saw_cutscene) {
    if (g_shutdown.load() || g_cancel.load()) {
      parity::Stop();
      std::string ignored;
      mission_launcher::Stop(&ignored);
      fail("cancelled");
      return;
    }
    const bool dark = g_screen_dark.load(std::memory_order_relaxed);
    if (dark) saw_dark = true;
    const bool cs_now = g_cutscene_active.load(std::memory_order_relaxed);
    if (cs_now && !dark) {
      saw_cutscene = true;
      break;
    }
    const uint64_t now = GetTickCount64();
    const uint64_t ticks_now = script_tick::Get().ticks;
    if (dark) {
      // Checkpoint is still fading out / teleporting / loading: reset wait timer so pre-teleport frames aren't recorded.
      active_wait_ms = 0;
      last_script_ticks = ticks_now;
    } else if (ticks_now != last_script_ticks) {
      active_wait_ms += (now - last_poll_ms);
      last_script_ticks = ticks_now;
    }
    last_poll_ms = now;
    // Once a checkpoint fade/teleport finishes, give the scene 4s to assert IS_CUTSCENE_ACTIVE before recording in-engine.
    const uint64_t fallback_ms = saw_dark ? 4000u : kCutsceneWaitFallbackMs;
    if (!dark && active_wait_ms >= fallback_ms) {
      log::Line("cinematic_trigger: cutscene flag stayed false after %.1fs of visible ticks (saw_dark=%d); recording in-engine scene",
                static_cast<double>(active_wait_ms) / 1000.0, saw_dark ? 1 : 0);
      break;
    }
    if (now - running_since >= 90000) {
      log::Line("cinematic_trigger: timed out waiting for scene load after 90s");
      break;
    }
    UpdatePhase(Phase::WaitingForCutscene,
                dark ? "Loading & fading into cutscene..." : "Waiting for cutscene to begin...", elapsed());
    Sleep(30);
  }

  // Phase 3: Start recording live from the game.
  std::string rec_err;
  if (!free_camera::StartRecording(false, &rec_err, /*from_the_game=*/true, /*count=*/0)) {
    parity::Stop();
    std::string ignored;
    mission_launcher::Stop(&ignored);
    fail("could not start recording: " + rec_err);
    return;
  }
  const uint64_t rec_started_ms = GetTickCount64();
  uint64_t cutscene_off_since = 0;
  uint64_t active_rec_ms = 0;
  uint64_t rec_last_ticks = script_tick::Get().ticks;
  uint64_t rec_last_poll = rec_started_ms;
  const double cap_s = job.max_record_s > 1.0 ? job.max_record_s : kDefaultMaxRecordS;
  log::Line("cinematic_trigger: recording %s (saw_cutscene=%d, cap=%.1fs)", job.scene_name.c_str(), saw_cutscene ? 1 : 0, cap_s);

  while (true) {
    const uint64_t now = GetTickCount64();
    const uint64_t ticks_now = script_tick::Get().ticks;
    if (ticks_now != rec_last_ticks) {
      active_rec_ms += (now - rec_last_poll);
      rec_last_ticks = ticks_now;
    }
    rec_last_poll = now;
    const double rec_s = static_cast<double>(active_rec_ms) / 1000.0;
    const bool cs_now = g_cutscene_active.load(std::memory_order_relaxed);
    if (cs_now) {
      saw_cutscene = true;
      cutscene_off_since = 0;
    } else if (saw_cutscene && cutscene_off_since == 0) {
      cutscene_off_since = now;
    }

    UpdatePhase(Phase::Recording,
                cs_now ? "Recording cutscene..." : (saw_cutscene ? "Finishing cutscene..." : "Recording scripted scene..."),
                elapsed(), rec_s);

    if (g_shutdown.load()) {
      parity::Stop();
      std::string ignored;
      free_camera::StopRecording(&ignored);
      mission_launcher::Stop(&ignored);
      UpdatePhase(Phase::Failed, "plugin unloading", elapsed(), rec_s);
      return;
    }
    // User cancel while recording stops early and saves what was captured (or cancels if < 1s).
    if (g_cancel.load()) {
      if (rec_s < 1.0) {
        parity::Stop();
        std::string ignored;
        free_camera::StopRecording(&ignored);
        mission_launcher::Stop(&ignored);
        fail("cancelled");
        return;
      }
      log::Line("cinematic_trigger: stopping early on user request at %.1fs", rec_s);
      break;
    }
    if (!free_camera::Recording()) {
      log::Line("cinematic_trigger: recording stopped externally at %.1fs", rec_s);
      break;
    }
    if (saw_cutscene && cutscene_off_since != 0 && active_rec_ms >= kMinCutsceneRecordMs &&
        (now - cutscene_off_since) >= kCutsceneEndGraceMs) {
      log::Line("cinematic_trigger: cutscene finished cleanly at %.1fs", rec_s);
      break;
    }
    if (!saw_cutscene && rec_s >= std::min(cap_s, kNoCutsceneMaxRecordS)) {
      log::Line("cinematic_trigger: scripted scene cap reached at %.1fs", rec_s);
      break;
    }
    if (rec_s >= cap_s || static_cast<double>(now - rec_started_ms) / 1000.0 >= cap_s + 90.0) {
      log::Line("cinematic_trigger: max capture cap reached at %.1fs", rec_s);
      break;
    }
    Sleep(30);
  }

  // Phase 4: Stop recording (enters Director and adds take), stop parity & mission, and save project file.
  const double recorded_s = static_cast<double>(GetTickCount64() - rec_started_ms) / 1000.0;
  parity::Stop();
  UpdatePhase(Phase::Saving, "Saving cinematic project " + job.scene_name + "...", elapsed(), recorded_s);

  std::string stop_err;
  const bool stopped = !free_camera::Recording() || free_camera::StopRecording(&stop_err);

  // Stop the background mission script so Director owns the stage cleanly.
  std::string mstop_err;
  mission_launcher::Stop(&mstop_err);

  // If StopRecording captured the take onto the timeline but couldn't re-enter Director during a
  // brief post-cutscene black fade, retry entering Director for a few seconds before failing.
  if (!stopped) {
    if (director::Get().length == 0) {
      fail("could not finish recording: " + stop_err);
      return;
    }
    log::Line("cinematic_trigger: StopRecording left camera off across fade (%s); retrying Enter...", stop_err.c_str());
    bool entered = free_camera::Get().on;
    for (int i = 0; i < 20 && !entered && !g_shutdown.load(); ++i) {
      Sleep(250);
      std::string enter_err;
      entered = free_camera::Enter(&enter_err);
    }
    if (!entered) {
      fail("could not return to Director after recording: " + stop_err);
      return;
    }
  }

  // Accept the recorded take automatically so no Keep/Discard banner lingers over the cinematic project.
  std::string keep_said;
  director::AnswerTake(true, &keep_said);

  // Save directly to Films/Cinematics/<Name>.gta6film, bind the open document, and select Player view.
  std::string saved_path;
  std::string save_err;
  if (!director::SaveSceneCopy(job.scene_name, &saved_path, &save_err, /*overwrite=*/true, /*bind_open=*/true)) {
    fail("could not save cinematic project: " + save_err);
    return;
  }
  director::SetLookingThrough(true);
  director::SetPlayhead(0, &save_err);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_state.saved_path = saved_path;
  }
  UpdatePhase(Phase::Ready, "Cinematic ready: " + job.name, elapsed(), recorded_s);
  director::Tell("Cinematic ready: " + job.name + " (saved in Cinematics).", 1);
  log::Line("cinematic_trigger: ready -> %s (%.1fs recorded)", saved_path.c_str(), recorded_s);
}

DWORD WINAPI WorkerProc(LPVOID param) {
  auto* job = static_cast<Job*>(param);
  RunJob(std::move(*job));
  delete job;
  return 0;
}

void ReapFinishedWorkerLocked() {
  if (!g_worker) return;
  if (WaitForSingleObject(g_worker, 0) == WAIT_OBJECT_0) {
    CloseHandle(g_worker);
    g_worker = nullptr;
  }
}

}  // namespace

void Init() {
  g_shutdown.store(false);
  g_cancel.store(false);
  if (!g_step_added) {
    script_tick::AddFrame(&Step, "cinematic trigger");
    g_step_added = true;
  }
}

bool Shutdown() {
  g_shutdown.store(true);
  g_cancel.store(true);
  HANDLE h = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    h = g_worker;
    g_worker = nullptr;
  }
  if (!h) return true;
  const DWORD wait = WaitForSingleObject(h, 8000);
  CloseHandle(h);
  return wait == WAIT_OBJECT_0;
}

bool Open(const MissionEntry& mission, int checkpoint_index, const std::string& scene_name, bool keep_outfits,
          bool rerecord, const std::string& parity_path, double max_record_s, std::string* error) {
  if (mission.script_hash == 0) {
    if (error) *error = "Mission has no verified script hash.";
    return false;
  }
  if (scene_name.empty()) {
    if (error) *error = "Cinematic project name is empty.";
    return false;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  ReapFinishedWorkerLocked();
  if (g_worker) {
    if (error) *error = "Another cinematic capture is already running.";
    return false;
  }
  std::string cp_name = "Start";
  if (checkpoint_index >= 0 && checkpoint_index < static_cast<int>(mission.checkpoints.size())) {
    cp_name = mission.checkpoints[static_cast<size_t>(checkpoint_index)].name;
  }
  auto* job = new Job();
  job->mission = mission;
  job->checkpoint_index = checkpoint_index < 0 ? 0 : checkpoint_index;
  job->cinematic_id = mission.id + ":" + std::to_string(job->checkpoint_index);
  job->name = mission.name + " - " + cp_name;
  job->scene_name = scene_name;
  job->parity_path = parity_path;
  job->keep_outfits = keep_outfits;
  job->rerecord = rerecord;
  job->max_record_s = max_record_s > 0.0 ? max_record_s : kDefaultMaxRecordS;

  g_cancel.store(false);
  g_state = State{};
  g_state.phase = Phase::Launching;
  g_state.phase_name = PhaseName(Phase::Launching);
  g_state.cinematic_id = job->cinematic_id;
  g_state.mission_id = mission.id;
  g_state.name = job->name;
  g_state.scene_name = scene_name;
  g_state.parity_path = parity_path;
  g_state.checkpoint_index = job->checkpoint_index;
  g_state.cutscene_active = g_cutscene_active.load(std::memory_order_relaxed);
  g_state.busy = true;
  g_state.detail = "Starting " + job->name + "...";

  g_worker = CreateThread(nullptr, 0, &WorkerProc, job, 0, nullptr);
  if (!g_worker) {
    delete job;
    g_state.phase = Phase::Failed;
    g_state.phase_name = PhaseName(Phase::Failed);
    g_state.busy = false;
    g_state.detail = "Could not start cinematic worker thread.";
    if (error) *error = g_state.detail;
    return false;
  }
  return true;
}

bool Cancel(std::string* error) {
  std::lock_guard<std::mutex> lock(g_mutex);
  ReapFinishedWorkerLocked();
  if (!g_worker) {
    if (error) *error = "No cinematic capture is running.";
    return false;
  }
  g_cancel.store(true);
  return true;
}

State Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  ReapFinishedWorkerLocked();
  State s = g_state;
  s.cutscene_active = g_cutscene_active.load(std::memory_order_relaxed);
  return s;
}

}  // namespace gta6d::cinematic_trigger
