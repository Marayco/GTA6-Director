#include "plugin/body_cloth.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

#include "core/stand_step.h"
#include "plugin/body_player.h"
#include "plugin/face_sync.h"
#include "plugin/game_clock.h"
#include "plugin/log.h"
#include "plugin/routines.h"
#include "plugin/switched_off.h"

namespace gta6d::body_cloth {
namespace {

// Of build 1.0.2.1.
constexpr routines::Routine kJob{"cloth", 0x048B0590,
                                 {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0xB8, 0x38, 0x84, 0x00,
                                  0x00, 0xE8, 0x9A, 0x6B, 0xD9, 0x00, 0x48, 0x29, 0xC4, 0xC5, 0xF8, 0x29, 0xB4, 0x24, 0x20, 0x84,
                                  0x00, 0x00, 0x48, 0x8B, 0x71, 0x38, 0x48, 0x8B, 0x51, 0x28, 0x4C, 0x8B, 0x41, 0x30, 0x48, 0x8D}};
constexpr uint32_t kMostFrameBytes = 1u << 20;
const char* const kFaulted = "it reached memory it could not read, and is off until the game starts again";

using JobFn = uintptr_t (*)(uintptr_t job);

uintptr_t OnJob(uintptr_t job);
routines::Site g_site(kJob, reinterpret_cast<void*>(&OnJob), &game_clock::WorldSeconds);
std::atomic<bool> g_faulted{false}, g_allowed{true};
std::atomic<bool> g_anew{false}, g_anew_allowed{kHairAnew};
HairOfOne g_leapt;
std::atomic<bool> g_by_pictures{false}, g_by_pictures_allowed{true};
std::atomic<uint64_t> g_kept{0};
std::atomic<uint64_t> g_jobs{0}, g_unknown{0}, g_followed{0}, g_anews{0}, g_anews_leapt{0};
std::atomic<float> g_anew_speed{0}, g_anew_turn{0};
health::Verdict g_found;

struct Found {
  uintptr_t skeleton = 0;
  float* frame = nullptr;
  uint32_t bytes = 0;
  const BoneChannels* channels = nullptr;
};

// Whose cloth it is and where its numbers are. 1 found, 0 the frame is laid out in another way, -1 a fault.
int Read(uintptr_t job, Found* found) {
  __try {
    const auto at = [](uintptr_t address) { return *reinterpret_cast<const uintptr_t*>(address); };
    const uintptr_t frame = at(job + 0x28), layout = at(job + 0x30), component = at(job + 0x38);
    if (!frame || !layout || !component) return 0;
    const uintptr_t own = component + 8;   // the layout the bones' places are for
    if (at(layout + 0x28) != at(own + 0x28)) return 0;
    const uint32_t bytes = *reinterpret_cast<const uint32_t*>(layout + 0x34);
    if (bytes != *reinterpret_cast<const uint32_t*>(own + 0x34) || bytes < 4 || bytes > kMostFrameBytes) return 0;
    const uintptr_t places = at(component + 0x88), body = at(component + 0x98);
    if (!places || !body) return 0;
    const uintptr_t pose = at(body + 0x80);
    if (!pose) return 0;
    found->skeleton = at(pose + 0x40);
    found->frame = reinterpret_cast<float*>(frame);
    found->bytes = bytes;
    found->channels = reinterpret_cast<const BoneChannels*>(places + 0x20);
    return found->skeleton ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

void KeepLargest(std::atomic<float>* most, const float (&of)[3]) {
  const float is = std::min(std::sqrt(of[0] * of[0] + of[1] * of[1] + of[2] * of[2]), 1e6f);
  float had = most->load(std::memory_order_relaxed);
  while (is > had && !most->compare_exchange_weak(had, is, std::memory_order_relaxed)) {
  }
}

// The game is told to put this body's hair and clothes on it anew. 1 told, 0 a frame the world stands in, -1 a fault.
// `runs`: the seconds a frame has at the least that the world runs in.
constexpr float kRunsForAPose = 0.01f;                                // a thirtieth, while the film stands
constexpr float kRunsWithTheFilm = static_cast<float>(HairOfOne::kRan);   // as fast as the PC draws, and a part of a video's picture
int PutAnew(uintptr_t job, float runs, float (&speed)[3], float (&turn)[3]) {
  __try {
    const uintptr_t cloth = *reinterpret_cast<const uintptr_t*>(job + 0x40);
    if (!cloth || !(*reinterpret_cast<const float*>(job + 0x48) > runs)) return 0;
    for (int i = 0; i < 3; ++i) {
      speed[i] = reinterpret_cast<const float*>(cloth + 0x178)[i];
      turn[i] = reinterpret_cast<const float*>(cloth + 0x184)[i];
    }
    *reinterpret_cast<uint8_t*>(cloth + 0x207) |= 0x10;
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}

void BeforeTheJob(uintptr_t job) {
  if (!job) return;
  if (face_sync::Active()) face_sync::OnClothJob(job);
  if (g_faulted.load(std::memory_order_relaxed) || !g_allowed.load(std::memory_order_relaxed) || !body_player::Plays()) return;
  g_jobs.fetch_add(1, std::memory_order_relaxed);
  Found found;
  const int read = Read(job, &found);
  if (read < 0) {
    g_faulted = true;
  } else if (read == 0) {
    g_unknown.fetch_add(1, std::memory_order_relaxed);
  } else {
    const int written = body_player::AtTheCloth(found.skeleton, found.frame, found.bytes / sizeof(float), found.channels);
    if (written < 0) g_faulted = true;
    if (written > 0) {
      g_followed.fetch_add(1, std::memory_order_relaxed);
      float speed[3] = {}, turn[3] = {};
      const bool all = g_anew.load(std::memory_order_relaxed);
      const bool leapt = !all && g_leapt.Has(found.skeleton);
      const int anew = all || leapt ? PutAnew(job, all ? kRunsForAPose : kRunsWithTheFilm, speed, turn) : 0;
      if (anew < 0) g_faulted = true;
      if (anew > 0) {
        g_anews.fetch_add(1, std::memory_order_relaxed);
        if (leapt) g_anews_leapt.fetch_add(1, std::memory_order_relaxed);
        KeepLargest(&g_anew_speed, speed);
        KeepLargest(&g_anew_turn, turn);
      }
    }
  }
}

// What a piece keeps of its wearer's way from one of its steps to the next (game+0x0429D220): where they were turned and stood at
// +0x20, their speeds, how those changed, their place and how long the step was from +0x130 on. Not the bits at +0x204: what is asked
// by those is done in whatever frame comes.
struct Way {
  static constexpr uintptr_t kPlace = 0x20, kSpeeds = 0x130;
  uint8_t place[0x40];
  uint8_t speeds[0xD0];
  uintptr_t cloth = 0;
  float seconds = 0;
};

// Before a frame the world stands in. 1 kept, and the job is one of no time; 0 a frame of another kind, or one that puts it anew.
int KeepTheWay(uintptr_t job, Way* way) {
  __try {
    const float seconds = *reinterpret_cast<const float*>(job + 0x48);
    const uintptr_t cloth = *reinterpret_cast<const uintptr_t*>(job + 0x40);
    if (!cloth || !(seconds > 0) || seconds > static_cast<float>(HairOfOne::kRan)) return 0;
    if ((*reinterpret_cast<const uint8_t*>(cloth + 0x205) & 0x02) || (*reinterpret_cast<const uint8_t*>(cloth + 0x207) & 0x10)) return 0;
    std::memcpy(way->place, reinterpret_cast<const void*>(cloth + Way::kPlace), sizeof(way->place));
    std::memcpy(way->speeds, reinterpret_cast<const void*>(cloth + Way::kSpeeds), sizeof(way->speeds));
    way->cloth = cloth;
    way->seconds = seconds;
    *reinterpret_cast<float*>(job + 0x48) = 0.0f;
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}
bool GiveTheWayBack(uintptr_t job, const Way& way) {
  __try {
    *reinterpret_cast<float*>(job + 0x48) = way.seconds;
    std::memcpy(reinterpret_cast<void*>(way.cloth + Way::kPlace), way.place, sizeof(way.place));
    std::memcpy(reinterpret_cast<void*>(way.cloth + Way::kSpeeds), way.speeds, sizeof(way.speeds));
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

uintptr_t OnJob(uintptr_t job) {
  const routines::Passing<JobFn> pass(&g_site);
  if (!pass.admitted()) return pass.AtItsAddress()(job);
  BeforeTheJob(job);
  if (job && g_by_pictures.load(std::memory_order_relaxed) && !g_faulted.load(std::memory_order_relaxed) && g_allowed.load(std::memory_order_relaxed)) {
    Way way;
    const int kept = KeepTheWay(job, &way);
    if (kept < 0) g_faulted = true;
    if (kept > 0) {
      const uintptr_t result = pass.Original()(job);
      if (!GiveTheWayBack(job, way)) g_faulted = true;
      g_kept.fetch_add(1, std::memory_order_relaxed);
      return result;
    }
  }
  return pass.Original()(job);
}

}  // namespace

bool HookIn(std::string* why) {
  if (switched_off::Is(SwitchedPart::BodyCloth)) {
    *why = "it is switched off";
    return false;
  }
  if (g_faulted.load()) {
    *why = kFaulted;
    log::Off(health::part::kCloth, *why);
    return false;
  }
  const int puts = g_site.puts;
  if (!routines::Keep(&g_found, health::part::kCloth, routines::PutIn(&g_site, why), *why)) return false;
  if (g_site.puts != puts) log::Line("movement: clothes follow the recorded bodies");
  return true;
}

void Allow(bool on) { g_allowed = on; }

void Anew(bool on) { g_anew.store(on, std::memory_order_relaxed); }
void AnewOf(uintptr_t skeleton) {
  if (AnewAllowed()) g_leapt.Thrown(skeleton);
}
void AnewRan(double world) { g_leapt.Tick(world); }
void ByPictures(bool on) { g_by_pictures.store(on && g_by_pictures_allowed.load(std::memory_order_relaxed), std::memory_order_relaxed); }
void AllowByPictures(bool on) { g_by_pictures_allowed.store(on, std::memory_order_relaxed); }
void AllowAnew(bool on) {
  g_anew_allowed = on;
  g_leapt.Clear();
  g_anews = g_anews_leapt = 0;
  g_anew_speed = g_anew_turn = 0.0f;
}
bool AnewAllowed() { return g_anew_allowed.load(std::memory_order_relaxed); }

State Get() {
  State state;
  state.in = routines::In(g_site);
  state.allowed = g_allowed && !switched_off::Is(SwitchedPart::BodyCloth);
  state.faulted = g_faulted;
  state.jobs = g_jobs;
  state.unknown = g_unknown;
  state.followed = g_followed;
  state.anew = g_anews;
  state.leapt = g_anews_leapt;
  state.kept = g_kept;
  state.speed = g_anew_speed;
  state.turn = g_anew_turn;
  return state;
}

bool Remove() { return routines::TakeOut(&g_site); }

health::Part Health() {
  const bool off = switched_off::Is(SwitchedPart::BodyCloth);
  health::Part part{health::part::kCloth, off || g_faulted.load() ? health::Is::Off : g_found.is(), g_found.why()};
  if (off) part.why = "it is switched off";
  else if (g_faulted.load()) part.why = kFaulted;
  part.routines = {routines::ForHealth(kJob)};
  return part;
}

}  // namespace gta6d::body_cloth
