#include "ui/dialog_input.h"
#include "plugin/diagnostic.h"
#include "plugin/director.h"

#include <windows.h>

#include <process.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <set>
#include <thread>
#include <unordered_map>
#include <utility>

#include "core/actor_copy.h"
#include "core/anim_names.h"
#include "core/camera_path.h"
#include "core/camera_rig.h"
#include "core/camera_track.h"
#include "core/car_paint.h"
#include "core/car_perch.h"
#include "core/cast.h"
#include "core/chute.h"
#include "core/climbs.h"
#include "core/hand_props.h"
#include "core/act_clips.h"
#include "core/duo_acts.h"
#include "core/day_time.h"
#include "core/dress.h"
#include "core/drive_hold.h"
#include "core/drive_plan.h"
#include "core/exact_step.h"
#include "core/sound_way.h"
#include "core/stand_step.h"
#include "core/standing.h"
#include "core/sync_watch.h"
#include "core/tire_smoke.h"
#include "core/underneath.h"
#include "core/duo_list.h"
#include "core/export_settings.h"
#include "core/face_track.h"
#include "core/film.h"
#include "core/film_carry.h"
#include "core/file_names.h"
#include "core/film_io.h"
#include "core/game_hosts.h"
#include "core/game_walk.h"
#include "core/floor_guess.h"
#include "core/followed_gun.h"
#include "core/fly_camera.h"
#include "core/handheld.h"
#include "core/image_file.h"
#include "core/leads.h"
#include "core/left_behind.h"
#include "core/joined_video.h"
#include "core/json.h"
#include "core/layer_people.h"
#include "core/lens.h"
#include "core/light_place.h"
#include "core/light_preset.h"
#include "core/limp_watch.h"
#include "core/lock_within.h"
#include "core/look_track.h"
#include "core/model_key.h"
#include "core/own_character.h"
#include "core/first_look.h"
#include "core/look_wait.h"
#include "core/seen_pose.h"
#include "core/seen_stands.h"
#include "core/game_performances.h"
#include "core/performance.h"
#include "core/performance_carry.h"
#include "core/place_loading.h"
#include "core/picture_place.h"
#include "core/played_people.h"
#include "core/pose_track.h"
#include "core/ram_preview.h"
#include "core/way_ground.h"
#include "core/prop_list.h"
#include "core/scene_ease.h"
#include "core/scene_preview.h"
#include "core/scene_previews.h"
#include "core/scene_start.h"
#include "core/seat_fit.h"
#include "core/aim_pose.h"
#include "core/weapon_moves.h"
#include "core/siren_told.h"
#include "core/still_settings.h"
#include "core/take_fall.h"
#include "core/vehicle_engine.h"
#include "core/vehicle_kinds.h"
#include "core/vehicle_lift.h"
#include "core/overlay_tracks.h"
#include "core/video_layers.h"
#include "core/video_writer.h"
#include "core/view_cuts.h"
#include "plugin/game_audio.h"
#include "plugin/game_clock.h"
#include "core/grade.h"
#include "core/guarded_work.h"
#include "core/hdr_picture.h"
#include "core/held_moment.h"
#include "core/own_light.h"
#include "core/read_again.h"
#include "core/recording.h"
#include "core/render_samples.h"
#include "core/ride.h"
#include "core/take.h"
#include "core/take_gun.h"
#include "core/throw_watch.h"
#include "core/walk_plan.h"
#include "core/wardrobe_data.h"
#include "core/weapon_names.h"
#include "core/weather_kinds.h"
#include "core/world_blasts.h"
#include "core/world_time.h"
#include "core/worn_version.h"
#include "imgui.h"
#include "plugin/actors.h"
#include "plugin/arms.h"
#include "plugin/blasts.h"
#include "plugin/around.h"
#include "plugin/cast_list.h"
#include "plugin/clip_player.h"
#include "plugin/commands.h"
#include "plugin/faces.h"
#include "plugin/falls.h"
#include "plugin/kept_falls.h"
#include "plugin/film_lut.h"
#include "plugin/film_movement.h"
#include "plugin/fly.h"
#include "plugin/game.h"
#include "plugin/game_window.h"
#include "plugin/gamepad.h"
#include "plugin/glass.h"
#include "plugin/heat.h"
#include "plugin/hunt.h"
#include "plugin/interface_layer.h"
#include "plugin/keys.h"
#include "plugin/light_hands.h"
#include "plugin/log.h"
#include "plugin/looks.h"
#include "plugin/mod_shop.h"
#include "plugin/scene_props.h"
#include "plugin/scenes.h"
#include "plugin/vehicles.h"
#include "plugin/lights.h"
#include "plugin/body_cloth.h"
#include "plugin/body_player.h"
#include "plugin/parachute.h"
#include "plugin/bones.h"
#include "plugin/walker.h"
#include "plugin/mission.h"
#include "plugin/notices.h"
#include "plugin/overlay.h"
#include "plugin/performances.h"
#include "plugin/poser.h"
#include "plugin/props.h"
#include "plugin/population.h"
#include "plugin/record.h"
#include "plugin/reshade.h"
#include "plugin/scenery.h"
#include "plugin/script_tick.h"
#include "core/scenery_watch.h"
#include "plugin/spawn.h"
#include "plugin/studio_lights.h"
#include "plugin/switched_off.h"
#include "plugin/throws.h"
#include "plugin/travel.h"
#include "plugin/wardrobe.h"
#include "ui/files.h"
#include "ui/luts.h"

namespace gta6d::director {
namespace {

using ui::Knob;

constexpr float kPi = 3.14159265358979f;
constexpr float kLensWithoutOne = 55.0f;   // degrees, for a flight that says no field of view
constexpr float kDefaultSpeed = 6.0f;      // metres a second: the flight's own
constexpr float kSlowestWorld = 0.05f;     // the World page's speed, at its ends
// The game takes a time scale from 0 to 1 and no more (2026-12-15, its own timer against the
// clock: 0.25 ran at 0.248, 0 stopped it with the scripts still ticking, 2.0 ran at 0.97).
constexpr float kFastestWorld = 1.0f;
// While a video is made the world runs far slower than the World page lets it: one frame of the
// video in the time a frame takes to make.
constexpr float kSlowestVideoWorld = 0.002f;
constexpr float kChest = 1.3f;             // metres above an actor's feet: what Frame looks at
constexpr float kFrameDistance = 3.5f;

float Radians(float degrees) { return degrees * kPi / 180.0f; }
float Degrees(float radians) { return radians * 180.0f / kPi; }

// --- lines into the world (the editor asks where the pointer meets the ground) ------------------
//
// The game answers on its script thread only, and the editor is drawn on the presenting one: the
// line is handed over and waited for, for a moment only. An answer is kept, so a line asked again
// (the pointer rests) costs nothing.
//
// A line whose answer does not come in time is not "no ground": the editor would then guess a floor
// under the camera, and an actor put down in that frame stood 29 cm under the floor (seen live,
// 2026-12-15, with the game at 27 frames a second: three late answers in a row had the lines rest for
// half a second, and the click fell into it). The line stays asked, so its true answer is kept a frame
// later, and until then it is answered where it crosses the height of the last ground found: on a
// floor that is the floor.
struct Ray {
  float from[3];
  float to[3];
  float hit[3];
  bool found;
  ULONGLONG at;   // when it was answered (GetTickCount64)
};
struct AskedRay {
  Ray ray{};
  bool done = false;
  bool soon = false;   // nobody waits for it (RaySoon)
  bool foot = false;   // the line down from where it meets something is asked for next (LineToFoot, `direction`)
  float direction[3] = {};
};
constexpr size_t kRaysKept = 96;
constexpr size_t kRaysAsked = 8;           // lines waiting for the script thread at once
constexpr size_t kRaysAskedSoon = 6;       // ... of which nobody waits for so many at most (RaySoon)
constexpr uint32_t kRayWaitMs = 60;        // two of the game's frames at 30 a second
constexpr double kScriptsAsleepMs = 250;   // no tick for this long: a menu or a load, nothing is waited for
constexpr ULONGLONG kFloorFreshMs = 5000;  // how long the last ground found says where the floor is
std::mutex g_ray_mutex;
std::condition_variable g_ray_answered;
std::vector<Ray> g_rays;                   // the last answers, the newest last
std::vector<Ray> g_rays_soon;              // the same of what is only drawn: a long way's many looks put out no answer that is waited for
std::vector<std::shared_ptr<AskedRay>> g_rays_asked;
float g_floor_height = 0;                  // the height of the last ground found
ULONGLONG g_floor_at = 0;                  // ... and when (GetTickCount64); 0 before the first
std::atomic<uint64_t> g_rays_cast{0}, g_rays_kept{0}, g_rays_late{0}, g_rays_guessed{0};

bool SameRay(const Ray& ray, const float from[3], const float to[3]) {
  for (int i = 0; i < 3; ++i) {
    if (std::fabs(ray.from[i] - from[i]) > 0.002f || std::fabs(ray.to[i] - to[i]) > 0.002f) return false;
  }
  return true;
}

// With g_ray_mutex held.
bool KeptRay(const std::vector<Ray>& rays, const float from[3], const float to[3], float hit[3], bool* found, ULONGLONG freshest = 0) {
  for (size_t i = rays.size(); i-- > 0;) {
    if (!SameRay(rays[i], from, to)) continue;
    if (rays[i].at < freshest) return false;
    if (rays[i].found) std::memcpy(hit, rays[i].hit, sizeof(float) * 3);
    *found = rays[i].found;
    return true;
  }
  return false;
}

// With g_ray_mutex held.
void KeepRay(const Ray& ray, bool soon = false) {
  std::vector<Ray>& rays = soon ? g_rays_soon : g_rays;
  const auto same = std::find_if(rays.begin(), rays.end(), [&](const Ray& kept) { return SameRay(kept, ray.from, ray.to); });
  if (same != rays.end()) rays.erase(same);
  else if (rays.size() >= kRaysKept) rays.erase(rays.begin());
  rays.push_back(ray);
  rays.back().at = GetTickCount64();
  if (ray.found && !soon) {
    g_floor_height = ray.hit[1];
    g_floor_at = rays.back().at;
  }
}

// On the script thread.
void CastNow(Ray* ray) {
  // The player's own ped is no ground: the camera often starts inside him. Nor is a vehicle of the
  // film's: the one carried by the pointer stood on its own bonnet, a metre up (2026-12-15), nor the prop the
  // editor has in hand. The line goes on through it.
  float from[3] = {ray->from[0], ray->from[1], ray->from[2]};
  natives::Entity ignore = game::Player();
  for (int pass = 0; pass < 4; ++pass) {
    uint64_t struck[2] = {};
    ray->found = game::Probe(from, ray->to, ray->hit, ignore, game::kProbeStanding, struck);
    natives::Entity met;
    met.a = struck[0];
    met.b = struck[1];
    if (!ray->found || !met.valid() || !(vehicles::Owns(met) || scene_props::InHand(met))) break;
    ray->found = false;
    float along[3] = {ray->to[0] - from[0], ray->to[1] - from[1], ray->to[2] - from[2]};
    const float length = std::sqrt(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
    if (!(length > 1e-4f)) break;
    for (int i = 0; i < 3; ++i) from[i] = ray->hit[i] + along[i] / length * 0.02f;
    ignore = met;
  }
  // The game's lines go through water: one that went into a canal or the sea stops at its surface, where a
  // boat is put (its mark on the bottom, the boat came up under the water). The surface is asked over where
  // the line ended and again where it went in, which a dry hollow beside the water is not.
  const float* end = ray->found ? ray->hit : ray->to;
  float surface = 0, again = 0, wet[3] = {};
  if (game::Water(end, end[1], &surface) && MeetsWater(ray->from, end, surface, wet) &&
      game::Water(wet, end[1], &again) && std::fabs(again - surface) < 0.5f) {
    std::memcpy(ray->hit, wet, sizeof(wet));
    ray->found = true;
  }
  g_rays_cast.fetch_add(1, std::memory_order_relaxed);
}

// On the script thread, every frame: the lines asked for since the last one.
void AnswerRays(float) {
  std::vector<std::shared_ptr<AskedRay>> asked;
  {
    std::lock_guard<std::mutex> lock(g_ray_mutex);
    asked.swap(g_rays_asked);
  }
  if (asked.empty()) return;
  std::vector<Ray> feet(asked.size());
  for (size_t i = 0; i < asked.size(); ++i) {
    AskedRay& one = *asked[i];
    CastNow(&one.ray);
    if (!one.foot || !one.ray.found) continue;
    LineToFoot(one.ray.hit, one.direction, feet[i].from, feet[i].to);
    CastNow(&feet[i]);
  }
  {
    std::lock_guard<std::mutex> lock(g_ray_mutex);
    for (size_t i = 0; i < asked.size(); ++i) {
      const std::shared_ptr<AskedRay>& one = asked[i];
      KeepRay(one->ray, one->soon);
      if (one->foot && one->ray.found) KeepRay(feet[i]);
      one->done = true;
    }
  }
  g_ray_answered.notify_all();
}

// Where the line crosses the height of the last ground found (core/floor_guess.h), if that was lately.
// With g_ray_mutex held.
bool GuessedHit(const float from[3], const float to[3], float hit[3]) {
  if (g_floor_at == 0 || GetTickCount64() - g_floor_at > kFloorFreshMs) return false;
  if (!CrossesFloor(from, to, g_floor_height, hit)) return false;
  g_rays_guessed.fetch_add(1, std::memory_order_relaxed);
  return true;
}

// What a line meets as far as it is known now, no longer ago than `fresh_ms`; else it is asked for (`known` false) and there
// a tick or two later. For what is only drawn: the editor's frame has the film's lock, and one that waited for the game's
// next tick kept that very tick from the film. A pause ran on for up to 0.9 s so, and every two seconds after it the
// editor and the film stood for three frames, for the rings under three actors (2026-12-22).
bool RaySoon(const float from[3], const float to[3], double fresh_ms, float hit[3], bool* known) {
  *known = false;
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(from[i]) || !std::isfinite(to[i])) return false;
  }
  const ULONGLONG now = GetTickCount64();
  std::lock_guard<std::mutex> lock(g_ray_mutex);
  bool found = false;
  const ULONGLONG freshest = now > fresh_ms ? now - static_cast<ULONGLONG>(fresh_ms) : 0;
  if (KeptRay(g_rays_soon, from, to, hit, &found, freshest) || KeptRay(g_rays, from, to, hit, &found, freshest)) {
    g_rays_kept.fetch_add(1, std::memory_order_relaxed);
    *known = true;
    return found;
  }
  if (g_rays_asked.size() >= kRaysAskedSoon || !script_tick::Get().hooked) return false;
  for (const std::shared_ptr<AskedRay>& one : g_rays_asked) {
    if (SameRay(one->ray, from, to)) return false;
  }
  auto asked = std::make_shared<AskedRay>();
  std::memcpy(asked->ray.from, from, sizeof(asked->ray.from));
  std::memcpy(asked->ray.to, to, sizeof(asked->ray.to));
  asked->soon = true;
  g_rays_asked.push_back(std::move(asked));
  return false;
}

// `direction` (of length one) for a line of sight: its foot is looked up with it (AskedRay::foot).
bool CastRay(const float from[3], const float to[3], float hit[3], const float* direction = nullptr) {
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(from[i]) || !std::isfinite(to[i])) return false;
  }
  if (script_tick::OnThread()) {
    Ray ray{};
    std::memcpy(ray.from, from, sizeof(ray.from));
    std::memcpy(ray.to, to, sizeof(ray.to));
    CastNow(&ray);
    std::lock_guard<std::mutex> lock(g_ray_mutex);
    KeepRay(ray);
    if (ray.found) std::memcpy(hit, ray.hit, sizeof(float) * 3);
    return ray.found;
  }
  const script_tick::State tick = script_tick::Get();
  const bool awake = tick.hooked && tick.age_ms >= 0 && tick.age_ms < kScriptsAsleepMs;
  std::unique_lock<std::mutex> lock(g_ray_mutex);
  bool found = false;
  if (KeptRay(g_rays, from, to, hit, &found)) {
    g_rays_kept.fetch_add(1, std::memory_order_relaxed);
    return found;
  }
  // Asked for, unless it is already or too many are: the one asked first is answered first.
  std::shared_ptr<AskedRay> mine;
  for (const std::shared_ptr<AskedRay>& one : g_rays_asked) {
    if (SameRay(one->ray, from, to)) mine = one;
  }
  if (mine) mine->soon = false;
  if (!mine && tick.hooked && g_rays_asked.size() < kRaysAsked) {
    mine = std::make_shared<AskedRay>();
    std::memcpy(mine->ray.from, from, sizeof(mine->ray.from));
    std::memcpy(mine->ray.to, to, sizeof(mine->ray.to));
    g_rays_asked.push_back(mine);
  }
  if (mine && direction) {
    std::memcpy(mine->direction, direction, sizeof(mine->direction));
    mine->foot = true;
  }
  if (mine && awake &&
      g_ray_answered.wait_for(lock, std::chrono::milliseconds(kRayWaitMs), [&] { return mine->done; })) {
    if (mine->ray.found) std::memcpy(hit, mine->ray.hit, sizeof(float) * 3);
    return mine->ray.found;
  }
  g_rays_late.fetch_add(1, std::memory_order_relaxed);
  return GuessedHit(from, to, hit);
}

// --- the film -----------------------------------------------------------------------------------

std::mutex g_mutex;   // everything below, unless it says otherwise

// The film's lock, held by name: the game's tick leaves the film out for as long as somebody has it, so one who has it for
// long is written down (a pause was seen 0.9 s after it was asked for, 2026-12-22).
class FilmLock {
 public:
  explicit FilmLock(std::mutex& mutex, const char* who = __builtin_FUNCTION(), int line = __builtin_LINE())
      : lock_(mutex), who_(who), line_(line), since_(std::chrono::steady_clock::now()) {}
  ~FilmLock() {
    const double held = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since_).count();
    lock_.unlock();
    if (held >= kLong) log::Line("film: %s (director.cpp:%d) had its lock for %.0f ms", who_, line_, held);
  }
  FilmLock(const FilmLock&) = delete;
  FilmLock& operator=(const FilmLock&) = delete;

 private:
  static constexpr double kLong = 30.0;   // a frame of the film
  std::unique_lock<std::mutex> lock_;
  const char* who_;
  int line_;
  std::chrono::steady_clock::time_point since_;
};
std::unique_ptr<Document> g_doc;
std::unique_ptr<ui::DirectorUi> g_ui;
std::vector<std::string> g_actions;      // asked for by command, run in the editor's next frame
std::atomic<bool> g_typing{false};
// When the editor last had its playhead dragged along the ruler (GetTickCount64; 0 never). While it is, the world
// stands (KeepWorld):
// each tick the scrubbed people were put where the plan has them and their animation began again, at the game's pace.
std::atomic<ULONGLONG> g_scrubbed_at{0};
constexpr ULONGLONG kScrubLasts = 250;   // ms after the editor's last frame of a drag
bool Scrubbing() {
  const ULONGLONG at = g_scrubbed_at.load(std::memory_order_relaxed);
  return at != 0 && GetTickCount64() - at < kScrubLasts;
}
std::atomic<bool> g_fly_request{false};
// Record mode. The editor's Record button and an actor's Record a take only ask (the free camera's
// watcher carries it out); whose take it is, is decided when it starts (RecordingStarted).
// 0 nothing asked, 1 a take with the editor hidden, 2 with it shown (Show director).
std::atomic<int> g_record_request{0};
constexpr auto kTakeAskedFor = std::chrono::seconds(5);   // an actor asked for longer ago is forgotten
int g_take_asked = 0;                                     // the actor the next take is for; 0 a camera's
std::chrono::steady_clock::time_point g_take_asked_at{};
int g_take_actor = 0;       // the take under way is this actor's; 0 the camera's
int g_take_frame = 0;       // where on the timeline it began
bool g_take_looked = false; // the view was the film's camera's as it began
bool g_taking = false;
// The take that came back last, until the person keeps or discards it (AnswerTake): the one undo step it
// made, and what the film and the city were before it.
struct TakeQuestionNow {
  bool asking = false;
  uint64_t doc = 0;            // Document::serial
  uint64_t step = 0;           // Document::last_step right after the take
  std::string name;            // "Recording 3"
  double seconds = 0;
  int playhead_before = 0;     // where the take began
  double second_0 = 0;         // the film's frame of the recording's second 0, before the first for a take that is a film of its own
  int recorded_actor_before = 0;
};
TakeQuestionNow g_take_question;
// Why the movement of the bodies was not taken, of the recordings of this run of the game: by Document::serial and the
// recording's name. The Actor page says it under the take.
std::map<std::pair<uint64_t, std::string>, std::string> g_not_taken;
// The person in an actor's place for its take (StepIntoTheActor): the actor's ped waits, hidden, where
// the person's character stood, and both go back when the take ends (StepOutOfTheActor).
struct StandIn {
  int actor = 0;              // the film's item
  bool in = false;            // the person's character is in its place now
  uint64_t ped = 0;           // plugin/actors.h; 0 when the actor has no ped in the game yet
  bool was_visible = true;
  float body[3] = {};         // where the actor stood, at the feet
  float body_heading = 0;
  float person_was[3] = {};   // where the person's character stood, at the feet
  float person_origin[3] = {};   // and as the game has it (its middle), to put it back exactly
  float person_heading = 0;
  natives::Entity person;     // the character that was moved, and its model: the person may play the other lead by the end
  uint64_t person_model = 0;
};
StandIn g_stand_in;
float g_monitor[4] = {};
float g_picture_aspect = 16.0f / 9.0f;
std::string g_notice;                    // the editor's last, for commands

// How the picture on the screen is bent, as the last tick gave it to the look (KeepGrade).
std::atomic<float> g_shown_fisheye{0};
std::atomic<bool> g_shown_upright{false};
void BendAsShown(CameraView* view) {
  view->fisheye = g_shown_fisheye.load(std::memory_order_relaxed);
  view->upright = g_shown_upright.load(std::memory_order_relaxed);
}

// The camera in use as a path, made again when its keys change.
CameraPath g_path;
int g_path_camera = 0;
double g_placed_time = -1;
bool g_was_cinematic = false;
bool g_was_looking = false;
std::atomic<uint64_t> g_placed{0};

// The director's own camera, kept through Play cinematic to go back to.
struct FreePose {
  bool kept = false;
  float position[3] = {};
  float angles[3] = {};
  float fov = 0;
};
FreePose g_free_pose;
float g_game_fov = kLensWithoutOne;      // the lens the flight started with: what Reset gives back

// What passed since the last tick that had the film (core/game_timer.h): one that found the editor holding its lock has
// left it to the next.
SincePart g_since;
FilmTold g_film_pace;     // how fast the film and its world were told to go, for the frame that follows
double g_played_to = -1;   // the film's time at the end of the last tick, while it played then; -1 else
double g_film_ran = 0;    // how far it moved on since the last tick that had it, the frames between with this one
// What the game's next frame will take the film on by (its own frames; the scene may stand in them) and the world by
// (seconds), as this tick has told it (KeepWorld): its length is a guess, but for an exact step.
struct StepAhead {
  double film = 0, world = 0;
};
StepAhead g_ahead;
// How long that frame is made while the film plays (core/game_timer.h StepPlan). `film steps off` leaves it to the frame
// itself, as before 2026-12-22, to compare.
StepPlan g_frame_plan;
unsigned g_frames_alone = 0;   // of the game since the last tick, no script ran in them (Tick)
std::atomic<bool> g_frames_told{true};
// A video's way from one picture to the next (core/exact_step.h): its thread asks for it, the director's tick makes it.
// Under g_mutex.
struct VideoStep {
  bool on = false;        // the world stands between the video's pictures, and makes one exact step to each
  StepOrder order;
  double to = 0;          // the moment of the film to go on to, and the camera there
  FlyPose pose;
  float fov = 0;
  bool part = false;      // that is one point of a glass, and the camera's own view is:
  FlyPose whole;
  float whole_fov = 0;
  bool coming = false;    // told in this tick: the next frame of the game makes the step
  bool stands = false;    // none is told: what is a little off is put where the film has it
  bool put = false;       // all was put in the last tick: this one sees what the picture will show (`sync`)
  bool holds = false;     // all is in place, but the world still runs a moment for something that was posed there
};
VideoStep g_step;
// The film played through for a video's sound (WriteVideo): the director's tick moves it, by the game's own frames as when
// it is played in the editor. Under g_mutex.
struct SoundPass {
  bool on = false, began = false;
  double first = 0, last = 0, base = 0;   // from and to, in the film's frames; the game's clock as it began
  std::function<bool(double, FlyPose*, float*)> view;
  SoundWay way;           // where the film was, by SteadySeconds
};
SoundPass g_sound_pass;
std::atomic<bool> g_sound_over{false};    // it has come to its last frame
double SteadySeconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// Whether the game still loads the place its camera looks at (core/place_loading.h): its reads are looked at in every tick,
// in every frame of the editor and while an export waits, so it is known whichever of them stands.
std::mutex g_place_mutex;
PlaceLoading g_place_loading;
void LookAtLoading() {
  IO_COUNTERS io{};
  if (!GetProcessIoCounters(GetCurrentProcess(), &io)) return;
  std::lock_guard<std::mutex> lock(g_place_mutex);
  g_place_loading.See(SteadySeconds(), io.ReadOperationCount);
}
double PlaceCalmFor() {
  LookAtLoading();
  std::lock_guard<std::mutex> lock(g_place_mutex);
  return g_place_loading.CalmFor(SteadySeconds());
}
bool PlaceLoads() {
  std::lock_guard<std::mutex> lock(g_place_mutex);
  return g_place_loading.Loads(SteadySeconds());
}
constexpr double kPlaceCalm = 3.0;   // seconds nothing much is read for before a place is taken to be there
bool PlaceIsLoaded();
ArrivalNow SceneArrives();
std::atomic<uint64_t> g_steps_done{0};    // those the world has come to stand after, everything in its place
std::atomic<uint64_t> g_step_presents{0}; // the frames the game had presented when the last of those stood
// `video warm <seconds>`: the world's time that runs right before a video's first picture (RunBeforeTheFirstPicture).
std::atomic<float> g_video_warm{2.5f};
std::atomic<bool> g_video_steps{true};    // `video steps off`: a video's world creeps from picture to picture, as until 2026-12-22
std::atomic<uint64_t> g_ticks{0}, g_ticks_skipped{0};
std::atomic<uint64_t> g_ticks_done{0};   // those that kept the film: not skipped for the editor's frame

// The world's speed as the World page has it, and what the game was last told (the game takes a
// speed for one frame, so one that is not its own is told again every frame).
float g_world_speed = 1.0f;
// Below 0 until this plugin has told the game a speed: an earlier copy whose last jobs were dropped (a swap during
// one of the game's notices) may have left the world at 0, and the first tick of the camera tells it again.
// Written only on the script thread.
constexpr float kSpeedNotTold = -1.0f;
float g_told_speed = kSpeedNotTold;
// What the hands added to the camera the last time the film put it (core/handheld.h, Apply); zero without a
// shake. Guarded by g_mutex.
PoseHistory<HandheldShift> g_shook;
// Where everybody stood in the last pictures, for the editor's marks (KeepStands), and the tick they were asked for last:
// kept only while marks are drawn. Guarded by g_mutex.
SeenFilms g_seen_films;
uint64_t g_stands_asked = 0;
// The player's own ped is not drawn while the director's camera is on (World page, "Your character";
// Their character stood in every picture), and what the game was last told,
// and of which ped: a load or a switch of character gives the player another.
bool g_hide_player = true;
bool g_world_frozen = false;             // the World page's Frozen: the game's time stands, the camera flies on
// The person stood the world (the World page's Frozen, the timeline's Freeze), not a freeze of the shot, which the
// film runs through. Under g_mutex.
bool StoodByHand() { return g_world_frozen || (g_doc && g_doc->frozen()); }
// A video's next picture has another time of day than the last, further on than a lapse goes: its world waits as in a
// freeze of the shot, and runs a moment for the light (KeepSky). Under g_mutex.
bool g_sky_settles = false;
bool g_world_stood = false;    // KeepWorld's last answer: the world's time stands
// The game's time stands: the World page's Frozen, or the timeline's Freeze (Document::frozen), which holds the
// film's people and vehicles at its moment too. Under g_mutex.
bool WorldStands() {
  return g_world_frozen || g_sky_settles || (g_doc && (g_doc->frozen() || g_doc->shot().FrozenAt(g_doc->time())));
}
// The moment a paused or frozen film stands at, as the game played it to (core/held_moment.h): while it is held,
// the world's time stands and nobody of the film is put anywhere. Under g_mutex.
HeldMoment g_held;
bool g_player_hidden = false;
natives::Entity g_hidden_ped;
std::vector<natives::Entity> g_hidden_company;   // the game's other lead, hidden with them (KeepCompanyAway)

uint64_t g_heat_cleared_seen = 0;
uint64_t g_screen_movie_seen = 0;
std::atomic<ULONGLONG> g_exhaust_until{0};

// The World page's sky. The time of day is the game's clock: read every frame, set when the page
// asks (g_hour_wish, below 0 for nothing asked), and stopped when the page says so. The weather is
// one of core/weather_kinds.h the game is kept on, or below 0 the game's own.
float g_hour = 12.0f;
float g_hour_wish = -1.0f;
bool g_clock_runs = true;
bool g_clock_stopped = false;            // what the game was last told
int g_weather = -1;
int g_weather_told = -1;
uint32_t g_weather_before = 0;           // the game's own weather when the director first set one
uint32_t g_weather_seen = 0;             // the game's weather as last read, its name's hash
float g_wetness = 0.0f;                  // 0..1: road puddles/wetness (MISC::SET_RAIN)
float g_wetness_told = -1.0f;
PhoneBreathe g_phone_breathe;
// The film's keys of the time of day (core/day_time.h): with them the clock stands and is set to the playhead's hour every
// tick. The hour the game had before goes back when there are none any more, or the camera goes off.
float g_hour_before = -1.0f;             // below 0 while no key has the clock
float g_hour_of_film = -1.0f;            // FilmWorld::hour as last seen: an undo of the time of day changes it there
HourSettle g_hour_settle;
ClockOnKeys g_clock_on_keys;
constexpr int kSkyComes = 2;             // frames after the clock is set until the sky and the sun's shadows are there
int g_sky_comes = 0;                     // of those, still to come

// The hour the clock has without the film's keys.
float PlainHour() { return g_hour_wish >= 0 ? g_hour_wish : g_hour_before >= 0 ? g_hour_before : g_hour; }

// What the person sets on the World page is the open film's own from then on (core/film.h FilmWorld), and is there
// again when it is opened (BringTheFilmsWorld). With g_mutex held.
template <typename Change>
void NoteTheFilmsWorld(Change change) {
  if (!g_doc) return;
  FilmWorld world = g_doc->film().world;
  change(&world);
  g_doc->SetWorld(world);
}
void TellTheCity();

// The Look page's values as the page shows them, by the names a film keeps them under (core/film.h FilmLook). The depth
// of field is the shot's own.
constexpr std::pair<ui::Knob, const char*> kLookPage[] = {
    {ui::Knob::LookExposureShift, "exposure"},   {ui::Knob::LookBrightness, "brightness"},
    {ui::Knob::LookContrast, "contrast"},        {ui::Knob::LookSaturation, "saturation"},
    {ui::Knob::LookTemperature, "temperature"},  {ui::Knob::LookShadowTint, "shadow-tint"},
    {ui::Knob::LookHighlightTint, "highlight-tint"}, {ui::Knob::LookMatte, "matte"},
    {ui::Knob::LookFade, "fade"},                {ui::Knob::LookSharpness, "sharpness"},
    {ui::Knob::LookVignette, "vignette-on"},     {ui::Knob::LookVignetteAmount, "vignette"},
    {ui::Knob::LookGrain, "grain-on"},           {ui::Knob::LookGrainAmount, "grain"},
    {ui::Knob::LookGrainSize, "grain-size"},     {ui::Knob::LookGrainSaturation, "grain-saturation"},
    {ui::Knob::LookGrainHue, "grain-hue"},       {ui::Knob::LookGrainMoving, "grain-moving"},
    {ui::Knob::LookGrainSoft, "grain-soft"},     {ui::Knob::LookHalation, "halation"},
    {ui::Knob::LookChromatic, "chromatic"},      {ui::Knob::LookFisheye, "fisheye"},
    {ui::Knob::LookFlare, "flare"},              {ui::Knob::LookStreak, "streak"},
    {ui::Knob::LookLut, "lut"},
};

float LookOf(const Grade& grade, ui::Knob knob) {
  using ui::Knob;
  switch (knob) {
    case Knob::LookBrightness: return grade.brightness;
    case Knob::LookSharpness: return grade.sharpness;
    case Knob::LookFade: return grade.fade;
    case Knob::LookExposureShift: return grade.exposure;
    case Knob::LookVignette: return grade.vignette ? 1.0f : 0.0f;
    case Knob::LookVignetteAmount: return grade.vignette_amount;
    case Knob::LookGrain: return grade.grain ? 1.0f : 0.0f;
    case Knob::LookGrainAmount: return grade.grain_amount;
    case Knob::LookGrainSize: return grade.grain_size;
    case Knob::LookGrainSaturation: return grade.grain_saturation;
    case Knob::LookGrainHue: return grade.grain_hue;
    case Knob::LookGrainMoving: return grade.grain_moving ? 1.0f : 0.0f;
    case Knob::LookGrainSoft: return grade.grain_soft ? 1.0f : 0.0f;
    case Knob::LookContrast: return grade.contrast * 100.f;
    case Knob::LookSaturation: return grade.saturation * 100.f;
    case Knob::LookTemperature: return grade.temperature * 100.f;
    case Knob::LookShadowTint: return grade.shadow_tint * 100.f;
    case Knob::LookHighlightTint: return grade.highlight_tint * 100.f;
    case Knob::LookMatte: return grade.matte * 100.f;
    case Knob::LookHalation: return grade.halation * 100.0f;
    case Knob::LookChromatic: return grade.chromatic * 100.0f;
    case Knob::LookFisheye: return grade.fisheye * 100.0f;
    case Knob::LookFlare: return grade.flare * 100.0f;
    case Knob::LookStreak: return grade.streak * 100.0f;
    case Knob::LookLut: return grade.lut_strength * 100.0f;
    default: return 0.0f;
  }
}

void SetLookOf(Grade* grade, ui::Knob knob, float value) {
  using ui::Knob;
  switch (knob) {
    case Knob::LookBrightness: grade->brightness = std::clamp(value, -1.0f, 1.0f); return;
    case Knob::LookSharpness: grade->sharpness = std::clamp(value, 0.0f, 3.0f); return;
    case Knob::LookFade: grade->fade = ClampLookValue(LookChannel::Fade, value); return;
    case Knob::LookExposureShift: grade->exposure = std::clamp(value, -kGradeExposureMost, kGradeExposureMost); return;
    case Knob::LookVignette: grade->vignette = value > 0.5f; return;
    case Knob::LookVignetteAmount: grade->vignette_amount = std::clamp(value, 0.0f, 2.0f); return;
    case Knob::LookGrain: grade->grain = value > 0.5f; return;
    case Knob::LookGrainAmount: grade->grain_amount = std::clamp(value, 0.0f, 12.0f); return;
    case Knob::LookGrainSize: grade->grain_size = std::clamp(value, 0.5f, 8.0f); return;
    case Knob::LookGrainSaturation: grade->grain_saturation = std::clamp(value, 0.0f, 100.0f); return;
    case Knob::LookGrainHue: grade->grain_hue = std::clamp(value, 0.0f, 360.0f); return;
    case Knob::LookGrainMoving: grade->grain_moving = value > 0.5f; return;
    case Knob::LookGrainSoft: grade->grain_soft = value > 0.5f; return;
    case Knob::LookContrast: grade->contrast = std::clamp(value / 100.f, -1.f, 1.f); return;
    case Knob::LookSaturation: grade->saturation = std::clamp(value / 100.f, -1.f, 1.f); return;
    case Knob::LookTemperature: grade->temperature = std::clamp(value / 100.f, -1.f, 1.f); return;
    case Knob::LookShadowTint: grade->shadow_tint = std::clamp(value / 100.f, -1.f, 1.f); return;
    case Knob::LookHighlightTint: grade->highlight_tint = std::clamp(value / 100.f, -1.f, 1.f); return;
    case Knob::LookMatte: grade->matte = std::clamp(value / 100.f, 0.f, 1.f); return;
    case Knob::LookHalation: grade->halation = std::clamp(value / 100.0f, 0.0f, 1.0f); return;
    case Knob::LookChromatic: grade->chromatic = std::clamp(value / 100.0f, 0.0f, 1.0f); return;
    case Knob::LookFisheye: grade->fisheye = std::clamp(value / 100.0f, 0.0f, 1.0f); return;
    case Knob::LookFlare: grade->flare = std::clamp(value / 100.0f, 0.0f, 1.0f); return;
    case Knob::LookStreak: grade->streak = std::clamp(value / 100.0f, 0.0f, 1.0f); return;
    case Knob::LookLut: grade->lut_strength = std::clamp(value / 100.0f, 0.0f, 1.0f); return;
    default: return;
  }
}

// The Look page's depth of field: the script camera's lens (game::camera::Lens). The film's keys and
// its auto-focus go over what the page has, and turn the lens on (KeepLens).
constexpr float kDofFocus = 5.0f;        // metres
constexpr float kDofBlur = 0.5f;         // f/2.8 (core/lens.h)
struct Lens {
  bool on = false;
  float focus = kDofFocus;
  float blur = kDofBlur;
};
Lens g_lens_now;                         // with the film's keys: what the camera has, and the page shows
Grade g_grade;                           // the picture's grade as the Look page has it (core/grade.h)
Grade g_grade_now;                       // with the film's keys of exposure and fade: what the picture gets

// The page's values are the open film's own (core/film.h FilmLook), and are there again when it is opened
// (BringTheFilmsLook). With g_mutex held.
FilmLook LookPageNow() {
  FilmLook look;
  look.kept = true;
  if (g_doc) look.lut = g_doc->film().look.lut;   // chosen by an edit of the film, not a value of the page
  for (const auto& [knob, name] : kLookPage) {
    const float value = LookOf(g_grade, knob);
    if (value != LookOf(Grade(), knob)) look.set[name] = value;
  }
  return look;
}
void NoteTheFilmsLook() {
  if (g_doc) g_doc->SetLook(LookPageNow());
}

// What the game was last told, and for which camera: a new camera has no lens until it is given one.
struct LensTold {
  float settled_target = -1;
  int quiet_ticks = 0;
  int refresh_ticks = 0;
  int camera = -1;
  bool lens = false;
  float f_number = 0;
  float focus = 0;
};
LensTold g_lens_told;

// --- the cast: which ped plays which actor of the film --------------------------------------------

// What KeepWardrobe has done to a C Actor's ped (core/dress.h): its pieces go on one job at a time over its look,
// and a new ped (every remake is a new Lease) starts with none of it, so the film's list goes on it again.
struct DressKeep {
  ULONGLONG seen_at = 0;               // GetTickCount64 when its ped was first seen here
  ULONGLONG wait_until = 0;            // nothing is asked of the game before this (a look settling)
  ULONGLONG read_at = 0;               // a ped with nothing to do is read again from this (the game may dress it anew)
  int look = -1;                       // the look (Lease::outfit_told) its pieces went on over; -1 before the first
  bool avoid_bake = false;   // This ped lost pieces during a whole-look rebuild.
  bool restore_look = false; // Restore the original look and replay edits without rebuilding it.
  bool redressing = false;             // its look is being put on whole again (DressStep Redress)
  int redress_fails = 0;
  DressState before_redress;           // the state a Redress was asked from: back if the look did not go on, so it is asked again
  bool done = false;                   // the last step was Done: nothing to do until something changes
  bool gave_up = false;                // its peds were made anew for its clothes too often: tried again on a new list
  DressState state;
  enum class Job : uint8_t { None, Wear, TakeOff, Remove, Bake } job = Job::None;   // asked of plugin/wardrobe.h, not ended
  ULONGLONG job_at = 0;                // GetTickCount64 when it was asked
  DressPiece piece;                    // what a Wear or a TakeOff was asked for
  bool brought = false;                // the files of the list's other pieces were asked for
  uint32_t item = 0;                   // what a Remove was asked for
  uint64_t serial = 0;                 // wardrobe::JobNow::serial last seen
  OutfitSearch search;                 // the look that has a recording's clothes the wardrobe does not list
  std::map<uint64_t, int> tries;       // Wear asks, by PieceKey
  std::map<uint64_t, ULONGLONG> on_since;   // when each listed piece was first seen on, of late (by PieceKey)
  std::map<uint64_t, int> unloaded;    // asks the game did not load the piece in time for (streaming, far away)
  std::set<uint64_t> not_loaded;       // of the pieces given up, those the game had not loaded in time
  std::set<uint64_t> afresh;           // asked for again: the wardrobe is to forget once that they did not load
  ULONGLONG retry_at = 0;              // given-up pieces are asked for again from this (0: none given up)
  int retries = 0;                     // ... how many times that was done
  std::map<uint64_t, int> fails;       // ... and how many of them the game did not take
  std::map<uint32_t, int> removes;     // Remove asks, by item
  std::set<uint32_t> stuck;            // items of Item::undress that would not come off: left on
  std::vector<DressPiece> dress_seen;  // the film's list at the last pass: a piece new on it is tried anew
  std::vector<uint32_t> undress_seen;
  std::vector<wardrobe::Worn> worn;    // what it wore when last read
  bool read = false;                   // ... and it has been read
  int gender = -1;                     // wardrobe::Gender: the body its pieces' keys are built for
  int male = -1;                       // game::Male: a man (1) or a woman (0), what its lists show first
  bool body = false;                   // a body under its clothes (HasBodyLayers, or one of the leads)
  bool busy = false;                   // dressing, or waiting to: the store's window says "Dressing"
  std::string doing;                   // what it does or waits for now, as a sentence
  std::string note;                    // why the last piece did not go on, as a sentence; empty when it did
  bool fresh = false;                  // something changed since the editor was last given `shown`
  ui::WardrobeNowPtr shown;            // what the editor is shown (Host::WardrobeOf)
};

// Whether the film is where its last tick left it and what it ran since, and nobody put it elsewhere (Tick).
bool g_film_follows = false;
double g_film_was = -1;
bool g_film_went_round = false;   // it came to the end of its loop in this tick, and went on from the loop's beginning
bool g_film_followed_round = false;   // ... from where its last tick had left it
bool g_film_ended = false;        // it came to its end by itself in this tick

struct Lease {
  uint64_t actor = 0;         // plugin/actors.h
  uint64_t film = 0;          // the film it plays in (Document::serial): another's actors have the same numbers
  std::string kit;            // the actor's model when its ped was made: another (a recast, its undo) makes another
  ULONGLONG made_at = 0;      // GetTickCount64 when PumpMaking gave it its ped (0: given by the editor)
  bool placed = false;        // it has been put on the mark below
  float mark[3] = {};
  float heading = 0;          // radians
  bool visible = true;
  bool ghosted = false;       // out of the scene on foot (a passer-by outside its take, actors::SetGhost)
  int outfits = -1;           // how many outfits its model has; below 0 until it has been asked
  int outfit_told = 0;        // the outfit the ped was last put in, from 1; 0 as the game dressed it
  bool outfit_taken = false;  // the game took that ask (it may still not put the look on: looks::Of)
  ULONGLONG outfit_told_at = 0; // GetTickCount64 when it was first told that one
  ULONGLONG outfit_next = 0;  // ... and from which it may be told again
  uint64_t outfit_film = 0;   // the open film's serial then
  ULONGLONG outfits_asked = 0; // GetTickCount64 from which `outfits` is asked again
  ULONGLONG look_from = 0;    // GetTickCount64 from which its look is read to be kept (core/first_look.h); 0 not yet set
  bool outfit_kept = false;   // its first look was written into the film
  uint32_t scene_film = 0;    // the scene (its scenario) the film has it play at the playhead; 0 for none
  uint32_t scene_hand = 0;    // the scene the person had it play from the browser; 0 for none
  uint32_t scene_told = 0;    // the one the ped was last told to play
  SceneStart scene_start;     // how that one is being started (core/scene_start.h)
  uint32_t scene_refused = 0; // the last one the game took neither way; 0 for none
  int scene_refused_frame = 0;      // the playhead then, and whether the film ran: it is asked again when that changes
  bool scene_refused_ran = false;   // (core/scene_start.h, SceneTriedAgain)
  SceneAndPlace scene_round;        // whether its place was still on its way as it was told (core/scene_start.h)
  int scene_lifts = 0;              // how often it was told again as its ped had sunk (SceneAndPlace::Sank)
  bool scene_entered = false;       // the scene was told with its way in (and so its way in can be timed)
  bool scene_timed = false;         // ... and with a time to leave it (a clip's ease out), so the game leaves it by itself
  SceneLeave scene_end;             // ... which one (core/scene_ease.h)
  uint32_t scene_leaving = 0;       // the scene it leaves by its way out (a clip's ease out); 0 for none
  uint64_t scene_leave_ms = 0;      // the world's time it was let go then
  int scene_leave_frame = 0;        // and the film's frame
  int scene_leave_seen = -1;        // what the game held of it on its way out, as scene_held
  // Told at a seat, the ped is off its mark (its middle is at the seat): where the mark was then,
  // and for how many frames the mark has stood where it is now.
  bool scene_seated = false;
  float scene_place[3] = {};   // the seat it was told at
  float scene_mark[3] = {};
  float scene_heading = 0;
  float scene_seen[3] = {};
  float scene_seen_heading = 0;
  int scene_still = 0;
  int scene_held = -1;        // what the game held of it when last asked: 0 nothing, 1 its task, 2 the scene; -1 not asked
  // Where its scene is played: put there and held there each time the scene is told, so that what the scene does
  // with the ped is not carried into the next. Its mark, or where a walk left it standing (`loose`).
  bool scene_anchored = false;
  float scene_anchor[3] = {};
  // What it does with another actor (core/duo_acts.h): the act's id, the other's item, whether it
  // has the first part, whether its ped was told, and that the act was stopped and the ped is to go
  // back onto its mark.
  std::string act;
  int act_partner = 0;
  bool act_leads = false;
  bool act_told = false;
  bool act_ending = false;
  bool act_film = false;     // the act is a clip of the film's (core/act_clips.h), not one started by hand
  // The walk the game walks it on (KeepWalks): its index, how far along it the ped was sent off, and
  // how long it is. `landing`: the game was just told to stop walking it, and KeepCast sees whether it
  // stays where it stopped; `loose`: it does, a step or two from where the plan has it.
  int walk = -1;
  float walk_from = 0;
  float walk_metres = 0;
  double take_seconds = -1;   // seconds into its take at the last tick, for the take's jumps; below 0 for none
  bool landing = false;
  bool loose = false;
  bool from_walk = false;     // it stands there from a walk, whose end LandThem brings it to; out of a car it is left there
  float faces = NAN;          // the way they were last turned to on their walk (TurnThem); not a number for none
  double landed_for = 0;      // the film's seconds it has been brought there since (LandThem)
  // In a seat of one of the film's vehicles (KeepSeats, core/ride.h): the fleet's vehicle and the seat,
  // and how far it has come; why it is not in a seat the film gives it; and that it was taken out of
  // sight for a recording (RecordingStarted), to be brought back.
  uint64_t ride_vehicle = 0;
  int ride_seat = 0;
  bool ride_leaned = false;   // it leaned with the vehicle at some time of this ride: its body may keep that (LeaveSeat)
  int still_in_it = 0;        // ticks the game has had it in a vehicle since the film has it on foot (KeepArms)
  bool arms_shown = true;     // the film showed it at KeepArms' last look
  enum class Ride { None, Waiting, GettingIn, In, Probing, GettingOut } ride = Ride::None;
  double ride_since = 0;      // the world's clock (ms) then
  std::string seat_problem;
  bool put_away = false;
  // On one of the film's vehicles (KeepPerches, core/car_perch.h): fastened to the fleet's vehicle at a spot, in the
  // spot's pose (KeepStanding plays it while no performance has the whole body); the spot, where the attach put it
  // (across, along, up, turn), whether a woman's pose, and where it is in the level now.
  bool perched = false;
  uint64_t perch_vehicle = 0;
  std::string perch_spot;
  float perch_at[4] = {};
  bool perch_woman = false;
  float perch_place[3] = {};
  float perch_heading = 0;
  DWORD perch_checked = 0;
  // In a climb of a take (KeepClimbs, core/climbs.h): fastened to its anchor (props::Anchor), carried along the places
  // the person went and playing the game's clip for it. The walk and its climb; where the attach has it (the anchor's
  // axes, metres) and its turn; the seconds into the take its clip was told for (below 0: not yet).
  bool climbing = false;
  int climb_walk = -1;
  int climb_index = -1;
  float climb_at[4] = {};
  double climb_told = -1;
  double climb_seen = 0;         // the seconds into the take at the last tick of it
  bool climb_runs = false;       // it was told at the climb's pace, not to stand at that moment
  props::StandIn climb_anchor;   // where its anchor was asked to stand
  // A recording's gun (KeepGuns, core/gunplay.h): the aim it is in and how it is played, in which it is where the film had
  // it as it began; `aim_told` once the game was told, the tick after it was put there; `aim_runs`: the film ran then;
  // where a held weapon was told to stand and to point. The film's frame at the last tick, for the shots it plays
  // through. `dead`: shot dead at its frame (Item::dies_at), left lying where it fell; `falls`: dead in the film, while the
  // game's ped lives and is shown its fall as it was recorded, or kept from an earlier pass.
  AimNow aim;
  bool aiming() const { return aim.by != AimBy::None; }
  bool aim_told = false;
  bool aim_runs = false;
  float aim_place[3] = {};
  float aim_point[3] = {};
  // The world's seconds when a held aim or a weapon move was told, and when the weapon was seen up (WeaponUp); below 0:
  // not yet.
  double raise_from = -1, raised_at = -1;
  double gun_frame = -1;
  bool dead = false;
  bool falls = false;
  bool corpse() const { return dead && !falls; }
  // Hurt, it lies where its last take ended until it dies (LiesLow), and where that was last looked at.
  bool low = false;
  float low_at[3] = {NAN, NAN, NAN};
  // Hurt or knocked over in a take whose movement was not recorded (DecideWhoLies, core/take_fall.h): the falls of its walks'
  // takes, the one last looked at and whether the ground says it is one, and where it lies now.
  struct Fell {
    std::shared_ptr<const ActorPlan> plan;        // what `takes` were read from
    std::vector<std::vector<TakeFall>> takes;     // by walk; empty when nobody fell in any
    int walk = -1;
    double lands = -1;
    bool is = false;
    uint64_t looked = 0;
    bool now = false;
    float under = 0;
    float place[3] = {};
    float heading = 0;
  } fell;
  // A weapon move (KeepAims, core/weapon_moves.h): the one it is in, the clip's start (-1 for one played by hand), told,
  // the point it aims at; `weapon_hand` the move the animation browser plays on it by hand.
  WeaponMove weapon_move = WeaponMove::None;
  WeaponMove weapon_hand = WeaponMove::None;
  int weapon_clip = -1;
  bool weapon_told = false;
  bool weapon_fresh = false;
  float weapon_point[3] = {};
  // A performance (KeepPerformances, core/game_performances.h): what the game was told to play on it, when (the world's
  // clock, ms) and how often since its clip began; and one the animation browser plays on it by hand, from when.
  PerformanceTell perf;
  double perf_world_ms = 0;
  int perf_tells = 0;
  bool perf_upper = false;
  // The hand closed round what it holds (KeepGrips): the clip's dictionary, empty for none; which hand; told when (the
  // world's clock, ms).
  std::string grip;
  bool grip_left = false;
  double grip_ms = 0;
  int grip_frame = -1;     // the playhead it was told at
  int grip_again = 0;      // told again there while the film stands
  std::string perf_hand;
  double perf_hand_ms = -1;
  int preview_frame = -1;
  // Its face (KeepFaces, core/face_track.h): what the game was told and when (the world's clock, ms).
  PerformanceTell face;
  faces::Show face_shown;
  std::string face_refused;    // the last one the game would not show, said once
  std::string pose_refused;    // why it could not be posed (KeepPoses), said once
  float perf_feet = 0;         // the height its clip has its feet at
  bool perf_goes = false;      // its clip takes the body over the ground (core/performance_carry.h Carried)
  float perf_y = -1e9f;        // the height it was put at on that way (performances::KeepOnTheWay)
  int perf_round = 0;          // and which time round it was told
  bool perf_went = false;      // the last clip told did: the game has the ped by that one's place until it is put on another
  uint64_t halted = 0;         // the tick the game stopped walking it in, its tasks cleared (g_ticks_done)
  // Who only stands (KeepStanding, core/standing.h): the clip the game was told to stand it with, when, and on which put on
  // its mark. `sex`: 1 a man's body, 0 a woman's, -1 no person's, -2 not asked yet.
  PerformanceTell stand;
  double stand_world_ms = 0;
  uint32_t stand_puts = 0;
  // Where it was beside its mark as it began to stand there (across and along the ground, metres, and turned, radians), from
  // when in the film: a performance ends a step or a turn away, and is brought back as its pose is.
  float stand_off[4] = {};
  float stand_height = 0;     // of the middle, on the ground under the mark
  bool stand_on_ground = false;
  double stand_from = -1;     // the film's seconds; below 0 for one on its mark
  bool stand_waits = false;   // something that ends by clearing the ped's tasks had it up to this tick
  int sex = -2;
  // A C Actor's clothes (KeepWardrobe): the film's list put on this ped over its look.
  DressKeep dressed;
  // Taken to the store to be dressed (GoToStore, KeepCast): its ped stands there, shown, its mark on the set as it
  // was; nothing of the film walks, seats, fights or plays it there.
  bool at_store = false;
  // Its body as it was recorded (DecideBodies, core/body_play.h): where in the film it moves so, and how much of it does
  // now and at the film's next step.
  struct Real {
    std::vector<BodySpan> spans;
    KeptBodyPlace where;
    BodyMoment now, ahead;
    std::shared_ptr<const BodyFile> kept;   // the fall it shows, of an earlier pass (plugin/kept_falls.h), and its moment
    double kept_now = 0, kept_ahead = 0;    // now and at the film's next step
    int falls_missed = 0;     // how often its fall could not be put
    bool place = false;       // it is where the recording had it too: no one else moves it
    bool held = false;        // it was put there, with nothing else to do
    bool waits = false;       // its body is not there yet, and for how many ticks it has not been
    int waited = 0;
    std::string why;          // why it walks its takes again, though they have their movement
    double posed_for = -1;    // the moment whose pose it last had, or the world was run for, and how often it was
    int posed_again = 0;
    int rests = 0;            // ticks until it is tried again, once it could not be put
    bool shown = false;       // it was in the picture since it was made; one who is dead then not before its body is there
    int unshown = 0;          // ... for so many ticks at most
    LimpWatch limp;           // the game's physics have it though it is held here (HoldUp)
    bool tilted = false;      // it was put there risen or leaning (a parachute's take)
  } real;
};
std::map<int, Lease> g_leases;            // by the film's actor item
// A film vehicle's shape for its spots, read by lines down onto it (vehicles only) once it stands, and where it is.
struct PerchShape {
  uint64_t vehicle = 0;       // the fleet's (plugin/vehicles.h) it was read on
  VehicleShape shape;
  DWORD tried = 0;            // when a read last found nothing
  // What changes its shape, as it was when the shape was read: its doors, bonnet and boot (an open bonnet has no hood
  // to sit on), a convertible's roof, its parts (a spoiler, a roof). Changed, the shape is read again once the change
  // has had time to be seen (kPerchShapeSettles); the old one is kept meanwhile.
  uint8_t doors_open = 0;
  bool roof_down = false;
  std::vector<VehiclePart> parts;
  DWORD changed = 0;          // when it was seen to change; 0 for not
  DWORD asked = 0;            // when the editor last asked for its spots (PerchSpots)
  bool posed = false;         // `ground` and `heading` were read
  float ground[3] = {};       // the ground under its origin now
  float heading = 0;          // radians, the film's
};
std::map<int, PerchShape> g_perch_shapes;   // by the film's vehicle item
// An actor's joints for the editor's picture (Host::Joints): read on the script thread while it asks for them.
struct SeenJoints {
  DWORD asked = 0;
  bool there = false;
  PosedBody body;
};
std::map<int, SeenJoints> g_seen_joints;   // by the film's actor item
constexpr DWORD kJointsAsked = 500;        // ms after the last time they were asked for
// Who plays a C Actor, as the editor says it (Played by, the new actor's notice): not its person's model, which is
// only the face and body under the store's clothes. Its kind in the catalog has this name too.
constexpr char kCustomActorShown[] = "C Actor";
// The store a C Actor is dressed in: A1 Fashions on El Joven Blvd, Southside
// (Kerosene's place L2361, game x -1679.7, y -2092.4; the shop's front is 12 m from there), a hundred metres from the
// fuel station the person's sets are by, so no far load. Only the actor's ped goes there, and the camera: the person's
// character stays where it is (a shop's own script dresses the real Lucia or Jason, Kerosene's KNOWN-LIMITS), and the
// film does not change.
// Measured in the game on 2026-12-17: the shop is closed in this build ("Sorry we're closed", "Store closing sale"),
// and with the camera inside for 6 s it was black with no floor (Mami's Grocery next door no better), so no inside of
// a shop can be used without the interior natives this project does not call. The actor stands outside, under the
// walkway's roof in front of the shop's left window, its door to the actor's right in the picture, facing out to the
// car park (the strip mall's front faces (0.77, 0.64)). A shopping cart stands about 2.5 m to the actor's left front:
// the camera turns round the actor's right side, away from it. At first the actor stood 0.4 m from the window
// (-1682.3, 2075.15): there, in the picture, its legs ended at the shins (the shop's front, with no floor behind the
// glass, is that close); 1.2 m out the sidewalk reads 4.08 to 4.10 by lines straight down.
constexpr char kStoreName[] = "A1 Fashions, Southside";
constexpr float kStoreFeet[3] = {-1681.3f, 4.09f, 2076.0f};
constexpr float kStoreHeading = 4.019f;                        // radians: faces (0.77, 0.64), out of the shop
constexpr float kStoreCameraSide = 0.25f;                      // core/dress.h DressCameraFor: to the actor's right
// The piece the mouse rests on in the dressing window, and whose it would be: its files are asked for (DressOne).
std::pair<int, DressPiece> g_bring{0, {}};
float g_dress_across = 0;   // where across the picture the dressing window last had the actor framed (Host::FrameDress)
constexpr float kStoreFloorAbove = 1.5f;                       // the floor is looked for from this far over kStoreFeet
constexpr float kStoreFloorBelow = 6.0f;                       // ... down to this far under it
constexpr ULONGLONG kStoreGivesUpMs = 15000;                   // no floor found in this long: the actor stays on the set
struct StoreTrip {
  int item = 0;               // the actor there, or on its way; 0 none
  bool floor_known = false;   // its floor was found: its ped stands there (KeepCast)
  float feet[3] = {};
  float heading = kStoreHeading;
  ULONGLONG since = 0;        // GetTickCount64 when it set off
  uint64_t ticks = 0;         // ticks of the trip, for asking the game to load the store's ground
  bool stopped = false;       // the ped was stopped there (what it was playing ends)
  bool back_kept = false;     // the camera on the set, to go back to
  float back_position[3] = {};
  float back_angles[3] = {};
  float back_fov = 0;
  bool back_looking = false;  // the person looked through the film's camera: they do again when it is back
  std::string note;           // how the last trip went, as a sentence
};
StoreTrip g_store;
// Where an actor's ped stood when another was asked to play it (Host::LetGoOfSoldier): the new one is put there,
// as the game had the old one. The new ped
// stood on the actor's first mark, where its recording began, while the film was held tens of metres on.
struct StoodIn {
  float place[3] = {};
  float heading = 0;
  ULONGLONG at = 0;           // GetTickCount64 when it was let go: a ped made long after is made on the mark
  uint64_t film = 0;          // the film it stood in (Document::serial)
};
constexpr ULONGLONG kStoodInFor = 30000;   // ms
constexpr ULONGLONG kJustMade = 2000;      // ms: a ped made this recently is where it was put
std::map<int, StoodIn> g_stood_in;
// How many seats the cabin of a vehicle model has, once a ped has been tried on its places (KeepSeats);
// 0 for a model not tried yet.
std::map<std::string, int> g_cabin_seats;
int CabinSeatsKnown(const std::string& model) {
  const auto known = g_cabin_seats.find(model);
  return known == g_cabin_seats.end() ? 0 : known->second;
}
// A seek has a position but no live locomotion task. After the drag settles,
// let the native runner find its stride on the mark without advancing film time.
struct StridePreview {
  double frame = -1;
  uint64_t serial = 0, revision = 0;
  float quiet = 0, elapsed = 0;
  bool warming = false, ready = false;
  bool coming = false;   // whether anyone needs one is not known yet: the playhead was only just put here
  bool wide = false;     // the runners are everyone on their way, for a video (PrepareStride)
  std::set<int> runners;
} g_stride;
// Someone may still have to find their stride here (the end of Tick): a still waits for that (WaitForStride).
std::atomic<bool> g_stride_comes{false};

WalkFollower g_walk_follower;             // which actor the game walks now (core/walk_plan.h)

// Where an actor's walks go on after it got out of a vehicle (core/ride.h RideRestart): beside the door,
// where the vehicle's track has it then. None when it rides to the end or in nothing.
WalkRestart RestartNow(const Item& item);
const GamePerformance* PerformanceOfClip(const Item& actor, const Clip& clip);
// Where the film has an actor all along: after its rides, in and after what carries it (core/performance_carry.h).
std::shared_ptr<const ActorPlan> PlanNow(const Item& item);

// Where the film has an actor stand at its time: on its mark, or along its walks as their plan has
// it (core/walk_plan.h StandOf), or beside the vehicle it got out of.
constexpr double kLandsWithin = 1.5;   // seconds of the film someone whose walk ended is brought to their place in (LandThem)

struct Standing {
  float place[3] = {};
  float heading = 0;   // radians
};
bool PlaceOfTarget(int target_id, float out[3]);
Standing StandingOf(const Item& item) {
  Standing standing;
  if (!g_doc) {
    std::memcpy(standing.place, item.position, sizeof(standing.place));
    standing.heading = Radians(item.heading);
    return standing;
  }
  if (const auto lease = g_leases.find(item.id); lease != g_leases.end() && lease->second.fell.now) {
    std::memcpy(standing.place, lease->second.fell.place, sizeof(standing.place));
    standing.heading = lease->second.fell.heading;
    return standing;
  }
  const std::shared_ptr<const ActorPlan> plan = PlanNow(item);
  if (item.walks.empty() && plan->restart.frame < 0) {
    std::memcpy(standing.place, item.position, sizeof(standing.place));
    standing.heading = Radians(item.heading);
  } else {
    const Stand stand = BodyAt(item, *plan, g_doc->scene_time(), std::max(1, g_doc->film().fps), MeasuredGaits());
    for (int i = 0; i < 3; ++i) standing.place[i] = stand.position[i];
    standing.heading = stand.heading;
  }
  // In an aim of a recording's gun it faces whom the person aimed at, or where their aim went (core/gunplay.h).
  const int aim = AimAt(item.gun, g_doc->scene_time());
  if (aim >= 0) {
    const GunAim& now = item.gun.aims[static_cast<size_t>(aim)];
    float at[3] = {now.at[0], now.at[1], now.at[2]};
    bool known = at[0] != 0 || at[1] != 0 || at[2] != 0;
    const auto lease = now.target > 0 ? g_leases.find(now.target) : g_leases.end();
    actors::Actor target;
    // Where the actors' step last read it (this is also called off the script thread: no native here).
    if (lease != g_leases.end() && actors::Find(lease->second.actor, &target) && target.there) {
      std::memcpy(at, target.position, sizeof(at));
      known = true;
    }
    const float x = at[0] - standing.place[0];
    const float z = at[2] - standing.place[2];
    if (known && x * x + z * z > 0.25f) standing.heading = std::atan2(-x, -z);
  } else if (item.aim_target > 0) {
    // The Actor page's Aim at: turned to whom or what it was given, wherever that is now.
    float at[3] = {};
    float heading = 0;
    if (PlaceOfTarget(item.aim_target, at) && FacingStep(standing.place, at, &heading)) standing.heading = heading;
  }
  return standing;
}

// Ends the act an actor is in, for the other too: KeepActs puts both back on their marks.
void StopActLocked(int item) {
  const auto lease = g_leases.find(item);
  if (lease == g_leases.end() || lease->second.act.empty()) return;
  const auto other = g_leases.find(lease->second.act_partner);
  if (other != g_leases.end() && other->second.act_partner == item) {
    other->second.act.clear();
    other->second.act_ending = true;
  }
  lease->second.act.clear();
  lease->second.act_ending = true;
}

// Two of the film's actors begin an act (core/duo_acts.h): KeepActs tells their peds. One who was in
// an act goes on from where that left it; a scene played by hand is over.
bool StartActLocked(int first, int second, const std::string& id, std::string* error) {
  if (!FindDuoAct(id)) {
    *error = "no act of that name: fight, attack, chase, threaten, finish, knock-out";
    return false;
  }
  const auto a = g_leases.find(first);
  const auto b = g_leases.find(second);
  if (first == second || a == g_leases.end() || b == g_leases.end()) {
    *error = "an act needs two of the film's actors with peds in the game";
    return false;
  }
  StopActLocked(first);
  StopActLocked(second);
  for (const auto& one : {a, b}) {
    Lease& lease = one->second;
    lease.act = id;
    lease.act_partner = one == a ? second : first;
    lease.act_leads = one == a;
    lease.act_told = false;
    lease.act_ending = false;
    lease.scene_hand = 0;
  }
  return true;
}

// The person's own character's outfit (World page). Kept for the ped the game has now: a new ped
// (a load, a switch of character) is as the game dressed it.
struct OwnOutfit {
  natives::Entity ped;
  int count = -1;             // how many outfits its model has; below 0 until it has been asked
  int wish = 0;               // the one the person chose, from 1; 0 for none
  int told = 0;
};
OwnOutfit g_own_outfit;
// Actors whose ped could not be made (core/cast.h): asked for again after a while, a few times, and at once when the film
// or the person who plays them is another.
std::map<int, PersonNotMade> g_failed;
bool VideoTakesPictures();   // below, with the exports
// What is done about an actor that has no ped and none on its way. With g_mutex held.
NotMade PersonNow(const Item& item) {
  const auto failed = g_failed.find(item.id);
  if (failed == g_failed.end()) return NotMade::kAsk;
  const NotMade now = AfterNotMade(failed->second, item.kit, g_doc->serial(), GetTickCount64());
  // A video goes on without them: its frames would wait for an ask that takes as long as the last one did.
  return now == NotMade::kAsk && failed->second.film == g_doc->serial() && VideoTakesPictures() ? NotMade::kLater : now;
}
void NoteNotMade(int item, const std::string& kit, const std::string& why) {
  PersonNotMade& failed = g_failed[item];
  failed = NotMadeAgain(failed, kit, g_doc->serial(), GetTickCount64());
  log::Line("cast: actor %d has no ped: %s (%s)", item, why.c_str(),
            failed.times < kPersonAsks ? "asked for again later" : "not asked for again");
}

// The ped being made: for the editor (it makes the actor of it when it is there), or for an actor
// the film already has (a film opened, an undo, an actor added by command).
// Several are under way at once (actors::Make), each for its own actor; the editor's own ask is one at a time.
struct Make {
  bool ui = false;
  bool custom = false;        // the editor's ask was for a C Actor (ui::kCustomActorKind): it is named so
  int item = 0;
  std::string kit;
  uint64_t ask = 0;           // actors::Make's number for it
  uint64_t film = 0;          // the film it is for (Document::serial): another's actors have the same numbers
  float mark[3] = {};
  float heading = 0;
};
std::vector<Make> g_makes;

bool MakingFor(int item) {
  return std::any_of(g_makes.begin(), g_makes.end(), [item](const Make& make) { return !make.ui && make.item == item; });
}
bool EditorMaking() {
  return std::any_of(g_makes.begin(), g_makes.end(), [](const Make& make) { return make.ui; });
}
ui::NewSoldierNow g_new;                  // how the editor's last ask went

const Item* ActorItem(int id) {
  if (!g_doc) return nullptr;
  for (const Item& item : g_doc->shot().items) {
    if (item.id == id && item.kind == ItemKind::Actor) return &item;
  }
  return nullptr;
}

std::string Sentence(std::string text) {
  if (text.empty()) return text;
  text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
  if (text.back() != '.') text += '.';
  return text;
}

// What the editor shows of an outfit on its way: why the last one did not go on.
std::string OutfitNote(const looks::Worn& worn) {
  return worn.failed ? Sentence("The outfit did not go on: " + worn.note) : std::string();
}

// The ask under way has ended: the ped is the editor's to give, or the actor's it was made for.
// `closed`: only for those of a film that is not open any more. While somebody records it is never more than those: a new
// actor on its way is placed after the take (KeepCast), but one of a closed film would stand there in the recording.
void PumpMaking(bool closed = false) {
  closed = closed || g_taking;
  for (auto make = g_makes.begin(); make != g_makes.end();) {
    if (closed && (make->ui || make->film == g_doc->serial())) {
      ++make;
      continue;
    }
    // Asked first: an ask that ends leaves the asks and is among the outcomes at once (under one lock).
    if (actors::Asking(make->ask)) {
      ++make;
      continue;
    }
    actors::Making made;
    if (!actors::Outcome(make->ask, &made)) {
      // Lost to the outcomes nobody read (never while this reads them each tick): the actor is asked for again.
      make = g_makes.erase(make);
      continue;
    }
    const Make done = *make;
    make = g_makes.erase(make);
    if (done.ui) {
      ++g_new.serial;
      g_new.failed = made.failed;
      g_new.note = made.failed ? Sentence("No ped could be made: " + made.note) : std::string();
      g_new.soldier = made.failed ? 0 : made.actor;
      g_new.name = done.custom ? std::string(kCustomActorShown) : cast_list::ShownName(made.model);
      continue;
    }
    if (made.failed) {
      if (done.film == g_doc->serial()) NoteNotMade(done.item, done.kit, made.note);
      continue;
    }
    // The actor left the film, or has a ped already, or another film was opened, while this one was made: it goes.
    if (done.film != g_doc->serial() || g_leases.count(done.item) != 0) {
      actors::Remove(made.actor);
      continue;
    }
    Lease lease;
    lease.actor = made.actor;
    lease.film = done.film;
    lease.kit = done.kit;
    lease.made_at = GetTickCount64();
    lease.placed = true;
    std::memcpy(lease.mark, done.mark, sizeof(lease.mark));
    lease.heading = done.heading;
    // Played by another: where the one before it stood.
    const auto stood = g_stood_in.find(done.item);
    if (stood != g_stood_in.end() && stood->second.film == done.film && GetTickCount64() - stood->second.at < kStoodInFor) {
      std::memcpy(lease.mark, stood->second.place, sizeof(lease.mark));
      lease.heading = stood->second.heading;
      actors::Move(made.actor, lease.mark, lease.heading);
    }
    g_stood_in.erase(done.item);
    g_leases[done.item] = lease;
    log::Line("cast: actor %d is played by ped %llu", done.item, static_cast<unsigned long long>(made.actor));
  }
}

bool g_street_away = false;   // under g_mutex: PutTheStreetAway
const Item* VehicleItem(int id);
// Of the recorded street. One who rides in a vehicle that is not stays in it.
bool PutAway(const Item& item) {
  Riding riding;
  if (!item.passing) return false;
  if (item.kind != ItemKind::Actor || !RidesAt(g_doc->shot(), item, static_cast<int>(std::floor(g_doc->scene_time())), &riding)) return true;
  const Item* vehicle = VehicleItem(riding.vehicle);
  return !vehicle || vehicle->passing;
}

// The film's actors and the game's peds are brought together: a ped whose actor left the film goes,
// an actor with a model and a mark but no ped has one made, and each ped is kept on its actor's
// mark and drawn or not as the film says.
// Whether the film's `item` is in the scene at the playhead (core/recorded_scene.h): a passer-by of a
// recording only while its take plays, a rider while its vehicle is.
bool InSceneNow(const Item& item) {
  if (!g_doc) return true;
  if (g_street_away && PutAway(item)) return false;
  return InScene(g_doc->shot(), item, g_doc->scene_time(), std::max(1, g_doc->film().fps), MeasuredGaits());
}

// Who is out of the picture while the frames without them are read for a still's layers (core/layers.h), by item. The film
// and what they do in it stay as they are. ShowThemAgain ends it.
std::set<int> g_layer_hidden;   // under g_mutex
std::atomic<bool> g_layer_hides{false};
std::optional<LayerChoice> g_layer_follows;   // a video's: whoever is of it at each moment, the camera where it was before
bool HiddenForLayer(int item) { return g_layer_hides.load(std::memory_order_acquire) && g_layer_hidden.count(item) != 0; }

bool LiesLow(const Item& item, const float feet[3], const natives::Entity& ped, float* ground);
void OntoTheGroundOverThem(const float under, const natives::Entity& ped, float place[3]);
// An actor's ped goes, for another to play it: on foot and alive, the next ped of this actor takes its place as the
// game has it (PumpMaking). Returns the lease after it.
std::map<int, Lease>::iterator LetGo(std::map<int, Lease>::iterator lease) {
  const int item = lease->first;
  const Lease& old = lease->second;
  actors::Actor actor;
  g_stood_in.erase(item);
  if (old.ride == Lease::Ride::None && !old.put_away && !old.dead && !old.ghosted && !old.perched && actors::Find(old.actor, &actor) &&
      actor.there) {
    StoodIn stood;
    std::memcpy(stood.place, actor.position, sizeof(stood.place));
    stood.heading = actor.heading;
    // A ped made a moment ago has not been read where it was put yet (its place is still where it was asked for):
    // it stands on its mark, the place the one before it stood (the review, 2026-12-17: recast again while the next
    // was being made, and the third came on the first mark).
    if (old.made_at != 0 && GetTickCount64() - old.made_at < kJustMade) {
      std::memcpy(stood.place, old.mark, sizeof(stood.place));
      stood.heading = old.heading;
    }
    stood.at = GetTickCount64();
    stood.film = old.film;
    g_stood_in[item] = stood;
  }
  actors::Remove(old.actor);
  g_failed.erase(item);
  log::Line("cast: actor %d's ped goes (another plays it)", item);
  return g_leases.erase(lease);
}

// While a take is recorded the people are the recorder's: nothing of the film is made, moved or taken out until
// it ends (AddTake, TakeDropped). The editor drawn through a take (Show director) asks for the actors every frame.
bool GroundAtTheFeet(const float feet[3], const natives::Entity& ped, float* height, bool planned);
bool HasItsVehicle(int item);
// The film's actors, or its vehicles, in the film's order; while the game has some still to make, those the scene needs
// first come first.
std::vector<const Item*> TheSoonestFirst(ItemKind kind) {
  std::vector<const Item*> items;
  bool all_there = true;
  for (const Item& item : g_doc->shot().items) {
    if (item.kind != kind) continue;
    items.push_back(&item);
    all_there = all_there && (!item.passing || (kind == ItemKind::Actor ? g_leases.count(item.id) != 0 : HasItsVehicle(item.id)));
  }
  if (all_there) return items;
  const double frame = g_doc->scene_time();
  const int fps = std::max(1, g_doc->film().fps);
  std::map<const Item*, double> needed;
  for (const Item* item : items) needed[item] = NeededIn(g_doc->shot(), *item, frame, fps, MeasuredGaits());
  std::stable_sort(items.begin(), items.end(), [&](const Item* a, const Item* b) { return needed[a] < needed[b]; });
  return items;
}
void KeepCast() {
  if (!g_doc || g_taking) return;
  PumpMaking();
  for (auto it = g_leases.begin(); it != g_leases.end();) {
    actors::Actor actor;
    // One of the film before this one goes, whoever has its number here: what it was at there is no part of this film.
    const Item* item = it->second.film == g_doc->serial() ? ActorItem(it->first) : nullptr;
    const bool in_film = item != nullptr;
    const bool in_game = actors::Find(it->second.actor, &actor) && actor.there;
    // A ped given before the actor had its model (DirectorUi::AddActorWith) is of the model the actor gets.
    if (in_film && it->second.kit.empty()) it->second.kit = item->kit;
    // Played by another model now (a recast undone or done again): this ped goes and one of that model comes.
    if (in_film && in_game && !it->second.kit.empty() && item->kit != it->second.kit) {
      it = LetGo(it);
      continue;
    }
    if (in_film && in_game) {
      ++it;
      continue;
    }
    if (in_game || actors::Find(it->second.actor, &actor)) actors::Remove(it->second.actor);
    log::Line("cast: actor %d's ped goes (%s)", it->first, in_film ? "the game took it away" : "the actor left the film");
    it = g_leases.erase(it);
  }
  for (const Item* next : TheSoonestFirst(ItemKind::Actor)) {
    const Item& item = *next;
    const auto found = g_leases.find(item.id);
    // At the store (GoToStore) once its floor is found: a ped made for it meanwhile (its person changed) is made there.
    const bool stored = g_store.item == item.id && g_store.floor_known;
    const float heading = stored ? g_store.heading : Radians(item.heading);
    if (found == g_leases.end()) {
      if (item.kit.empty() || !item.marked || MakingFor(item.id) || PersonNow(item) != NotMade::kAsk) continue;
      const actors::Making now = actors::State();
      if (!now.can || now.busy) continue;
      const float* place = stored ? g_store.feet : item.position;
      std::string error;
      Make make;
      if (!actors::Make(item.kit, place, heading, true, &error, &make.ask)) {
        NoteNotMade(item.id, item.kit, error);
        continue;
      }
      make.item = item.id;
      make.film = g_doc->serial();
      make.kit = item.kit;
      std::memcpy(make.mark, place, sizeof(make.mark));
      make.heading = heading;
      g_makes.push_back(make);
      continue;
    }
    Lease& lease = found->second;
    lease.at_store = stored;
    // A passer-by of a recording outside its take is out of the scene: on foot a ghost, in a vehicle (which
    // is one then) only not drawn (core/recorded_scene.h). At the store it is in the store's scene, and shown.
    const bool present = InSceneNow(item) || stored;
    const bool ghost = !present && lease.ride == Lease::Ride::None;
    if (ghost != lease.ghosted) {
      actors::SetGhost(lease.actor, ghost);
      lease.ghosted = ghost;
    }
    // Just made for one who is dead by now: not seen on its feet before its body comes.
    const bool to_come = !lease.real.shown && !lease.corpse() && !stored && DeadAt(item.dies_at, g_doc->scene_time());
    lease.real.shown = lease.real.shown || !to_come;
    const bool visible = ((!item.hidden && present) || stored) && !to_come && !HiddenForLayer(item.id);
    if (visible != lease.visible) {
      actors::SetVisible(lease.actor, visible);
      lease.visible = visible;
    }
    // At the store it stands where it is dressed until it goes back; its mark on the set is as it was, and it is put
    // back there then (its place here is not the plan's: `moved` below).
    if (stored) {
      const bool there = lease.placed && lease.heading == g_store.heading && lease.mark[0] == g_store.feet[0] &&
                         lease.mark[1] == g_store.feet[1] && lease.mark[2] == g_store.feet[2];
      if (!there) {
        actors::Move(lease.actor, g_store.feet, g_store.heading);
        std::memcpy(lease.mark, g_store.feet, sizeof(lease.mark));
        lease.heading = g_store.heading;
        lease.placed = true;
        lease.loose = false;
        lease.landing = false;
      }
      continue;
    }
    if (!item.marked) continue;
    // In a vehicle's seat, or on its way into it (KeepSeats): it is where the vehicle is.
    if (lease.ride != Lease::Ride::None || lease.put_away) continue;
    // On a vehicle's hood or roof (KeepPerches), or in a climb (KeepClimbs): fastened there. Where the recording had it
    // (KeepBodies): put there with every tick.
    if (lease.perched || lease.climbing || lease.real.place) continue;
    // Fighting in an aim it stays where it was put, and dead where it fell (KeepGuns); in a weapon move where it was put
    // facing what it aims at (KeepAims).
    if (lease.aiming() || lease.dead || lease.weapon_told) continue;
    // Only a full-body performance owns the feet. A scrubbed run must
    // still place the actor on its path while a gesture is playing.
    if (!lease.perf.path.empty() && !lease.perf_upper) continue;
    // The game walks it (KeepWalks): it is where the game has it until that is over.
    if (g_walk_follower.Walking(item.id)) continue;
    // The ground under a way is asked for on the script thread alone (this runs for the editor's frame too).
    if (!item.walks.empty() && lease.placed && !script_tick::OnThread()) continue;
    const Standing stands = StandingOf(item);
    const bool moved = !lease.placed || lease.heading != stands.heading || lease.mark[0] != stands.place[0] ||
                       lease.mark[1] != stands.place[1] || lease.mark[2] != stands.place[2];
    // Just stopped by the game near where the plan has it: it stays where it came to a stand.
    bool stays = false, left = false;
    if (lease.landing) {
      actors::Actor actor;
      // Only where the film came there by playing: put there by the playhead, they stand on the place itself.
      stays = g_film_follows && lease.placed && actors::Find(lease.actor, &actor) && actor.there &&
              StaysWhereItStopped(actor.position, stands.place);
      // The film gone back in one tick from a walk to where they stood before it: the mark is the one they had, and they
      // are not on it. Taken for not moved, they stood where the walk had them (11 m off in a video's first second).
      left = !stays;
      lease.landing = false;
    }
    if (!moved && !stays && !left) continue;
    if (stays) {
      lease.loose = true;
      lease.landed_for = lease.from_walk ? 0 : kLandsWithin;
    } else {
      float place[3] = {stands.place[0], stands.place[1], stands.place[2]};
      // On a drawn walk (KeepWalks): on the ground under it.
      const int on = item.walks.empty() ? -1 : BodyAt(item, *PlanNow(item), g_doc->scene_time(), std::max(1, g_doc->film().fps), MeasuredGaits()).walk;
      if (on >= 0 && on < static_cast<int>(item.walks.size()) && !IsTake(item.walks[static_cast<size_t>(on)])) {
        actors::Actor walked;
        if (actors::Find(lease.actor, &walked) && walked.there && script_tick::OnThread()) GroundAtTheFeet(stands.place, walked.ped, &place[1], true);
      }
      if (actors::Actor low; script_tick::OnThread() && actors::Find(lease.actor, &low) && low.there) {
        if (lease.fell.now) OntoTheGroundOverThem(lease.fell.under, low.ped, place);
        else LiesLow(item, stands.place, low.ped, &place[1]);
      }
      actors::Move(lease.actor, place, stands.heading);
      lease.loose = false;
      lease.act_told = false;   // put on its mark it stands still: an act begins again from there
    }
    lease.placed = true;
    std::memcpy(lease.mark, stands.place, sizeof(lease.mark));
    lease.heading = stands.heading;
  }
}

// A ped no actor has goes out of the game: one the editor asked for and then gave up.
void DropSpares() {
  if (!g_makes.empty()) return;
  for (const actors::Actor& actor : actors::List()) {
    bool leased = false;
    for (const auto& [item, lease] : g_leases) leased = leased || lease.actor == actor.id;
    if (!leased) actors::Remove(actor.id);
  }
}


// --- the film's vehicles ---------------------------------------------------------------------------

// A vehicle of the film and the game's vehicle that is it (plugin/vehicles.h).
struct Parked {
  uint64_t vehicle = 0;       // 0 while the game is making it
  uint64_t ask = 0;           // vehicles::Make's number for it
  uint64_t film = 0;          // the film it is in (Document::serial): another's vehicles have the same numbers
  std::string kit;            // the kind it was asked as: another kind is another vehicle
  std::string police;         // made as this version of it, which the film is told once its look is known (KeepLook) ...
  bool no_police = false;     // ... or not, when nothing of that version came on it
  uint64_t take = 0;          // g_vehicle_takes when it was asked for: Refresh makes another
  float mark[3] = {};
  float heading = 0;          // radians
  bool visible = true;
  bool driving = false;       // its track takes it along (KeepDrives): not kept on its mark
  bool present = true;        // in the scene (core/recorded_scene.h InScene) and not hidden; else a ghost (vehicles::SetGhost)
  bool wrecked = false;       // blown up by its Explode cue (KeepWrecks)
  double wrecked_by_world_at = -1.0;  // blown up during playback by a grenade/gunfire without a cue: remade on rewind
};
struct VehicleFailure {
  uint64_t film = 0;          // Document::serial
  std::string kit;
  uint64_t take = 0;
  std::string note;
};
std::map<int, Parked> g_parked;                    // by the film's vehicle item
bool HasItsVehicle(int item) { return g_parked.count(item) != 0; }
std::map<int, VehicleFailure> g_vehicle_failed;    // not asked for again until its kind changes or it is refreshed
std::map<int, uint64_t> g_vehicle_takes;
uint64_t g_shown_for_the_person = 0;   // the one of them that was hidden and is in sight since the camera went (GiveTheGameBack)

// Where the director's view came to rest: an actor turned to a camera (Aim at) turns when the camera stops, never along a
// flight. Turned with each step of the flight it was put again every 5 degrees, frozen, its weapon dropped low each
// time. Read each tick
// (KeepViewRest).
bool FilmRuns();
struct ViewRest {
  bool known = false;
  float last[3] = {};     // where the view was at the last tick
  double moved_ms = 0;    // when it last moved (KeepViewRest's clock)
  float rested[3] = {};   // where it last stood still for kViewRestMs
};
ViewRest g_view_rest;
constexpr double kViewRestMs = 250.0;
// While the film runs its own time says how long the view stood: by the machine's, a slow computer or a video, which takes
// many times its length to make, turned the actor at other moments of the film than playing it did.
void KeepViewRest(double real_seconds) {
  static double now = 0, film = 0;
  const double time = g_doc->time();
  const double moved = std::fabs(time - film) / std::max(1, g_doc->film().fps);
  film = time;
  now += (FilmRuns() ? std::min(moved, 0.25) : real_seconds) * 1000.0;
  const fly::State view = fly::Get();
  const float* at = view.position;
  const float apart = std::hypot(at[0] - g_view_rest.last[0], at[1] - g_view_rest.last[1], at[2] - g_view_rest.last[2]);
  if (!g_view_rest.known) {
    std::memcpy(g_view_rest.rested, at, sizeof(g_view_rest.rested));
    g_view_rest.known = true;
  }
  if (apart > 0.01f) {
    std::memcpy(g_view_rest.last, at, sizeof(g_view_rest.last));
    g_view_rest.moved_ms = now;
  } else if (now - g_view_rest.moved_ms >= kViewRestMs) {
    std::memcpy(g_view_rest.rested, g_view_rest.last, sizeof(g_view_rest.rested));
  }
}

// Where a film item is now, for an actor turned to it by the Actor page's Aim at: an actor or a vehicle where the game
// last had it (its mark until it is made), a camera where the view last came to rest (KeepViewRest). Also called off the
// script thread: no native here.
bool PlaceOfTarget(int target_id, float out[3]) {
  if (!g_doc) return false;
  for (const Item& one : g_doc->shot().items) {
    if (one.id != target_id) continue;
    std::memcpy(out, one.position, sizeof(float) * 3);
    if (one.kind == ItemKind::Actor) {
      const auto lease = g_leases.find(one.id);
      actors::Actor actor;
      if (lease != g_leases.end() && actors::Find(lease->second.actor, &actor) && actor.there) std::memcpy(out, actor.position, sizeof(float) * 3);
      return true;
    }
    if (one.kind == ItemKind::Vehicle) {
      const auto parked = g_parked.find(one.id);
      vehicles::Vehicle vehicle;
      if (parked != g_parked.end() && parked->second.vehicle != 0 && vehicles::Find(parked->second.vehicle, &vehicle)) {
        std::memcpy(out, vehicle.position, sizeof(float) * 3);
      }
      return true;
    }
    if (one.kind == ItemKind::Camera) {
      if (g_view_rest.known) {
        std::memcpy(out, g_view_rest.rested, sizeof(float) * 3);
      } else {
        const fly::State view = fly::Get();
        std::memcpy(out, view.position, sizeof(float) * 3);
      }
      return true;
    }
    return false;
  }
  return false;
}
std::vector<VehicleSpot> g_vehicle_spots;          // the places given at the last pass (core/vehicle_kinds.h)
uint64_t g_vehicle_spots_film = 0;                 // the film they were given in (Document::serial)
std::vector<VehicleWait> g_vehicle_waits;
// What the game's mod shop offers the film's vehicles (Host::ShopOf, plugin/mod_shop.h): asked for by the editor, read
// on the script thread once the vehicle is made (KeepShops), its parts' colours asked a few hundred a tick, and shown
// to the editor once all are known. By the film's vehicle item; read again for another kind.
struct ShopRead {
  std::string kit;
  std::shared_ptr<VehicleShop> reading;   // filled on the script thread
  VehicleShopPtr shown;                   // what the editor gets
  bool read = false;                      // its lists are read; its colours may still be asked
  uint64_t again_at = 0;                  // a read that failed is tried again from this tick
};
std::map<int, ShopRead> g_shops;
constexpr size_t kColoursATick = 300;
constexpr uint64_t kShopAgainTicks = 120;
// The film's drives as tracks (core/drive_plan.h), baked again when the film or the ground read under
// them changes. A recorded drive (a take) needs no ground: it goes where it went. A drawn one is baked
// with the map's heights along its path (ReadDriveGround).
std::atomic<double> g_phone_export_seconds{-1};
std::atomic<float> g_phone_export_fov{0};   // the zoom of the frame that is laid over: the next one is asked for by then
std::atomic<bool> g_exporting{false};     // a video is being made: its frames put the camera
std::atomic<bool> g_still_running{false};   // from a still's start until it is saved
std::atomic<bool> g_export_dresses{false};  // a video or a still waits for its people's clothes and its cars' paint (WaitForDressed)
bool VideoTakesPictures() { return g_exporting.load(std::memory_order_acquire); }
// And it is not at its frames yet: its file is started, its first view settles (SettleBeforeExport runs the world for
// up to two seconds). The film stands meanwhile as a paused one does: taken as playing, a runner was metres ahead of
// the first frame, and a clip or a scene two seconds on.
std::atomic<bool> g_video_waits{false};
// The film runs: it plays, or a video's frames move it on.
bool FilmRuns() {
  return g_doc->playing() || (g_exporting.load(std::memory_order_acquire) && !g_video_waits.load(std::memory_order_acquire));
}
// The last of that wait, the light and the people settled: what has to be under way in the first frame gets under way
// (a runner finds its stride, a scene that leaves by itself is told when).
std::atomic<bool> g_video_opens{false};
std::atomic<bool> g_video_played{false};   // the film was played through already, for the video's sound
// A video gets ready at its first frame, in a world that is not frozen.
bool VideoGetsReady() { return g_exporting.load() && g_video_waits.load() && !WorldStands(); }
// The moment to show: what happens at the very first frame of a video that gets ready (a blast, a death, a shot) is
// still to come, or it would be over unseen.
double MomentToShow(double frame) { return VideoGetsReady() ? frame - 0.001 : frame; }
DriveBakery g_drive_bakery;
DriveWorld NewDriveWorld() {
  DriveWorld world;
  world.performance_for = PerformanceOfClip;
  return world;
}
DriveWorld g_drive_world = NewDriveWorld();

// The ground under the ways their clips take them, and their plans, each made once for the film as it is.
WayGrounds g_way_grounds;
ActorPlans g_actor_plans;
std::shared_ptr<const ActorPlan> PlanIn(const Document& doc, const Item& item) {
  std::shared_ptr<const DriveTracks> tracks;
  if (item.rides != 0) tracks = g_drive_bakery.Get(doc, g_drive_world);
  return g_actor_plans.Get(doc, item, tracks.get(), g_way_grounds.serial(), [&](const Item& actor) {
    WalkRestart rides;
    if (RestartOf(actor).frame >= 0) rides = RideRestart(doc.shot(), actor, tracks.get());
    return PlanActor(doc.shot().items, actor, rides, std::max(1, doc.film().fps), MeasuredGaits(), PerformanceOfClip,
                     [](const Carried& carry, double into, float* height) { return g_way_grounds.At(carry, into, height); });
  });
}
std::shared_ptr<const ActorPlan> PlanNow(const Item& item) {
  static const std::shared_ptr<const ActorPlan> kNone = std::make_shared<const ActorPlan>();
  return g_doc ? PlanIn(*g_doc, item) : kNone;
}
WalkRestart RestartNow(const Item& item) { return PlanNow(item)->restart; }
std::vector<ProfileWant> g_drive_paths;            // the paths of the film's drawn drives
std::vector<ProfileWant> g_drive_wants;            // those whose ground is not read yet
std::unique_ptr<ProfileReader> g_drive_reader;     // the one being read
uint64_t g_drive_paths_doc = ~0ull, g_drive_paths_revision = ~0ull, g_drive_paths_world = ~0ull;
int g_drive_paths_shot = -1;
uint64_t g_drive_casts = 0;
constexpr int kDriveCastsATick = 24;               // casts for the drives' ground in one tick of the scripts
constexpr double kDriveCastMs = 2.0;               // and the time they may take of it
constexpr size_t kStaleProfiles = 32;              // profiles of paths the film no longer has, kept for an undo
int g_recorded_actor = 0;       // the actor that stands in for the person in their recordings
uint64_t g_recorded_in = 0;     // and the film it is of (Document::serial): another film has others under the same numbers

// The vehicles the game takes along a drawn drive (core/vehicle_kinds.h): on wheels, and helicopters.
bool DrivenKind(const std::string& kit) { return CityDrivenKind(kit); }

const Item* VehicleItem(int id) {
  if (!g_doc) return nullptr;
  for (const Item& item : g_doc->shot().items) {
    if (item.id == id && item.kind == ItemKind::Vehicle) return &item;
  }
  return nullptr;
}

uint64_t VehicleTake(int item) {
  const auto found = g_vehicle_takes.find(item);
  return found == g_vehicle_takes.end() ? 0 : found->second;
}

// A vehicle's look (paint, livery, roof...: core/vehicle_parts.h): the film's is fitted on it, and one the film
// does not know yet (a vehicle added, or of a film from before looks were kept, or the person's car recorded) is
// the one the game gave it, learnt into the film once it is read, so every vehicle made for it again looks the
// same. Learnt, not edited: no undo step (Document::AmendItem), and a step of another version keeps its own.
void KeepLook(const Item& item, Parked* parked) {
  const uint64_t vehicle = parked->vehicle;
  std::vector<VehiclePart> look;
  if (!item.parts.empty()) {
    // A police car the film has as the plain one: it is the film's as a police car from here on, with what that version has
    // and the plain one has not, so that it comes back the same from its file. In one go: half of it would be a police car
    // that is told to have no light bar.
    VehicleKind police;
    const bool known = !parked->police.empty() && !parked->no_police && ParseVehicleKind(parked->police, &police) && vehicles::LookOf(vehicle, &look);
    const vehicles::VersionNow version = vehicles::VersionOn(vehicle);
    const PoliceCar is = known ? IsThePoliceCar(item.parts, look, version.came, version.whole) : PoliceCar::NotYet;
    if (known && is == PoliceCar::NotYet) {
      vehicles::ReadLookAgain(vehicle);   // its light bar may come after the rest
    } else if (is == PoliceCar::No) {
      parked->no_police = true;
      log::Line("vehicles: the film's vehicle %d looks like a police car (%s) and got nothing of one: the film keeps it as it is, and it is tried again the next time it is made",
                item.id, police.path.c_str());
    } else if (known) {
      g_doc->AmendItem(item.id, [&](Item* one) {
        if (PoliceVersionOf(vehicles::Kinds(), one->kit, one->parts) != police.path) return;
        one->kit = police.path;
        one->detail = police.version;
        one->parts = WithEmergencyOf(one->parts, look);
      });
      if (item.kit == police.path) {
        log::Line("vehicles: the film's vehicle %d is a police car (%s), as its look says", item.id, item.kit.c_str());
      }
      parked->kit = police.path;   // it was given another look in the meantime: another vehicle is made for it
      parked->police.clear();
    }
    vehicles::SetLook(vehicle, item.parts, !parked->police.empty());
    return;
  }
  if (!vehicles::LookOf(vehicle, &look) || look.empty()) return;
  // Not before all of its version is on it: the film would have it bare for good.
  const vehicles::VersionNow version = vehicles::VersionOn(vehicle);
  if (version.may_come) return;
  if (!version.whole) {
    vehicles::ReadLookAgain(vehicle);
    return;
  }
  const std::string kit = item.kit;
  const int id = item.id;
  g_doc->AmendItem(id, [&](Item* one) {
    if (one->kit == kit && one->parts.empty()) one->parts = look;
  });
  log::Line("vehicles: the film's vehicle %d keeps the look the game gave it (%zu parts)", id, look.size());
}

// The film's vehicles and the game's are brought together, on the script thread: a vehicle whose
// item left the film (or became another kind, or is to be made anew) goes, an item with no vehicle
// has one made on its mark, and each is kept where the film has it, shown or not, its engine on or
// off. Two of the film's are never put inside each other: the one moved into the other waits where
// it was (core/vehicle_kinds.h ClearVehicleSpots), as the Vehicle page says.
void KeepVehicles() {
  if (!g_doc) return;
  // It is off for half a second, so not while anything looks at it: a video or a still has it done before its pictures.
  const bool looked_at = g_exporting.load() || g_still_running.load() || g_doc->playing() || Scrubbing();
  if ((g_export_dresses.load() || !looked_at) && PlaceIsLoaded()) vehicles::FitLayersAgain();
  std::vector<VehicleSpot> wanted;
  for (const Item& item : g_doc->shot().items) {
    if (item.kind != ItemKind::Vehicle || item.hidden || !CityVehicle(item.kit, nullptr, nullptr)) continue;
    if (item.passing) continue;   // on its drive always, and a ghost out of the scene: its own place, below
    VehicleSpot spot;
    spot.item = item.id;
    std::memcpy(spot.position, item.position, sizeof(spot.position));
    spot.heading = Radians(item.heading);
    spot.size = VehicleSizeOf(item.kit);
    if (!item.drives.empty() && !item.drives.front().take.empty()) spot.recording = item.drives.front().name;
    wanted.push_back(spot);
  }
  g_vehicle_waits.clear();
  const uint64_t film = g_doc->serial();
  if (g_vehicle_spots_film != film) g_vehicle_spots.clear();   // those of the film before: its vehicles had the same numbers
  g_vehicle_spots_film = film;
  g_vehicle_spots = ClearVehicleSpots(wanted, g_vehicle_spots, &g_vehicle_waits);

  for (auto it = g_parked.begin(); it != g_parked.end();) {
    const Item* item = VehicleItem(it->first);
    Parked& parked = it->second;
    vehicles::Vehicle vehicle;
    const bool in_game = parked.vehicle == 0 || (vehicles::Find(parked.vehicle, &vehicle) && vehicle.there);
    const bool same = item && item->kit == parked.kit && VehicleTake(it->first) == parked.take;
    // One of the film before this one goes. The game's own that the person drove would only be let go, and stand where the
    // film opened again has it made: it is taken over, where this film has a look to put on it.
    if (same && parked.film != film && vehicle.of_the_game && !item->parts.empty()) parked.film = film;
    const bool wanted_still = same && parked.film == film;
    if (wanted_still && in_game) {
      ++it;
      continue;
    }
    if (parked.vehicle != 0) {
      vehicles::Remove(parked.vehicle);
    } else {
      vehicles::Forget(static_cast<uint64_t>(it->first));
    }
    log::Line("vehicles: the film's vehicle %d goes (%s)", it->first,
              !item || parked.film != film ? "it left the film" : !in_game ? "the game took it away" : "another is made in its place");
    it = g_parked.erase(it);
  }
  for (auto it = g_vehicle_failed.begin(); it != g_vehicle_failed.end();) {
    const Item* item = VehicleItem(it->first);
    const bool same = it->second.film == film && item && item->kit == it->second.kit && VehicleTake(it->first) == it->second.take;
    it = same ? std::next(it) : g_vehicle_failed.erase(it);
  }

  vehicles::TakeBack();   // before any is moved, and not those that have just gone
  const std::vector<vehicles::Vehicle> fleet = vehicles::List();
  const std::shared_ptr<const DriveTracks> tracks = g_drive_bakery.Get(*g_doc, g_drive_world);
  const double frame = g_doc->scene_time();
  // The game makes them one after the other, in the order they are asked for.
  for (const Item* next : TheSoonestFirst(ItemKind::Vehicle)) {
    const Item& item = *next;
    if (item.kind != ItemKind::Vehicle || !CityVehicle(item.kit, nullptr, nullptr)) continue;
    const VehicleSpot* spot = nullptr;
    for (const VehicleSpot& given : g_vehicle_spots) {
      if (given.item == item.id) spot = &given;
    }
    // A passer-by of a recording keeps its own place: recorded traffic queued on one spot, and one out of the
    // scene is made as a ghost there (vehicles::Make), which nothing can stand inside.
    VehicleSpot own;
    if (item.passing && !item.hidden) {
      own.item = item.id;
      std::memcpy(own.position, item.position, sizeof(own.position));
      own.heading = Radians(item.heading);
      spot = &own;
    }
    auto found = g_parked.find(item.id);
    if (found == g_parked.end()) {
      // Made once it is shown and has a clear place.
      if (!spot || g_vehicle_failed.count(item.id) != 0) continue;
      const bool out = !InSceneNow(item);
      const std::string police = PoliceVersionOf(vehicles::Kinds(), item.kit, item.parts);
      const std::string& as = police.empty() ? item.kit : police;
      std::string model;
      uint32_t preset = 0;
      if (!CityVehicle(as, &model, &preset)) continue;
      std::string error;
      uint64_t ask = 0;
      // One the film has no look of yet is new: it gets a paint the film can keep (core/car_paint.h).
      const uint32_t roll = static_cast<uint32_t>((GetTickCount64() * 2654435761ull) >> 16) + static_cast<uint32_t>(item.id);
      const std::vector<VehiclePart> paint = item.parts.empty() ? FirstPaint(item.kit, roll) : std::vector<VehiclePart>{};
      if (!vehicles::Make(model, preset, spot->position, spot->heading, static_cast<uint64_t>(item.id), &error, out, item.parts, &ask, paint, TakesFirstPaint(as))) {
        g_vehicle_failed[item.id] = VehicleFailure{film, item.kit, VehicleTake(item.id), error};
        log::Line("vehicles: the film's vehicle %d is not made: %s", item.id, error.c_str());
        continue;
      }
      Parked parked;
      parked.ask = ask;
      parked.film = film;
      parked.kit = item.kit;
      parked.police = police;
      parked.take = VehicleTake(item.id);
      std::memcpy(parked.mark, spot->position, sizeof(parked.mark));
      parked.heading = spot->heading;
      parked.present = !out;
      g_parked[item.id] = parked;
      continue;
    }
    Parked& parked = found->second;
    if (parked.vehicle == 0) {
      for (const vehicles::Vehicle& vehicle : fleet) {
        if (vehicle.ask == parked.ask) parked.vehicle = vehicle.id;
      }
      if (parked.vehicle == 0) {
        std::string note;
        if (vehicles::Failed(parked.ask, &note)) {
          g_vehicle_failed[item.id] = VehicleFailure{parked.film, item.kit, parked.take, note};
          g_parked.erase(found);
        }
        continue;
      }
      log::Line("vehicles: the film's vehicle %d is vehicle %llu", item.id, static_cast<unsigned long long>(parked.vehicle));
    }
    // A passer-by of a recording outside its take is out of the scene: a ghost, once it has come to rest on
    // its mark (how high it rests is measured then), which its drive holds where it is (KeepDrives). So is one that
    // is hidden: those who ride in it are still seen, where its drive takes them. A wreck is held by nothing, and would
    // fall through the ground.
    if (parked.vehicle == g_shown_for_the_person) {
      parked.present = parked.visible = true;
      g_shown_for_the_person = 0;
    }
    const bool present = InSceneNow(item) && (!item.hidden || parked.wrecked);
    if (present != parked.present) {
      bool ready = parked.driving;
      for (const vehicles::Vehicle& vehicle : fleet) {
        if (vehicle.id == parked.vehicle) ready = ready || vehicle.settled;
      }
      if (ready) {
        vehicles::SetGhost(parked.vehicle, !present);
        parked.present = present;
      }
    }
    const bool visible = !item.hidden && parked.present && !HiddenForLayer(item.id);
    if (visible != parked.visible) {
      vehicles::SetVisible(parked.vehicle, visible);
      parked.visible = visible;
    }
    if (parked.wrecked) continue;   // the game's now, until it is made whole again (KeepWrecks)
    KeepLook(item, &parked);
    const std::shared_ptr<const DriveTrack> track = TrackOf(*tracks, item.id);
    VehicleSwitches switches = item.vehicle_switches;
    const bool may_sound = MaySound(item.hidden, parked.present, parked.wrecked_by_world_at >= 0);
    switches.siren = (switches.siren || (track && track->SirenOn(frame))) && may_sound;
    vehicles::SetSwitches(parked.vehicle, switches);
    vehicles::Tune(parked.vehicle, MoverOf(item.kit) == VehicleMover::Ground ? item.tune : CarTune{});
    // One that is out of the scene or hidden is not heard either, and one whose engine was off in its recording is quiet.
    // A helicopter's goes on while it is out of the scene, or it would come into it with rotors that have yet to spin up.
    vehicles::SetEngine(parked.vehicle, item.engine && !item.hidden && (parked.present || TurnsRotors(item.kit)) && !(track && track->EngineOff(frame)));
    vehicles::SetRadio(parked.vehicle, may_sound && track && track->RadioOn(frame));
    if (!spot || parked.driving) continue;   // hidden, waiting where it is, or on a drive
    const bool moved = parked.heading != spot->heading || parked.mark[0] != spot->position[0] ||
                       parked.mark[1] != spot->position[1] || parked.mark[2] != spot->position[2];
    if (!moved) continue;
    vehicles::Move(parked.vehicle, spot->position, spot->heading);
    std::memcpy(parked.mark, spot->position, sizeof(parked.mark));
    parked.heading = spot->heading;
  }
  // A vehicle made for an item that has since gone, or become another kind: out again.
  for (const vehicles::Vehicle& vehicle : fleet) {
    if (vehicle.tag == 0) continue;   // made by command, not for the film
    const auto owner = g_parked.find(static_cast<int>(vehicle.tag));
    if (owner != g_parked.end() && (owner->second.vehicle == vehicle.id || (owner->second.vehicle == 0 && owner->second.ask == vehicle.ask))) continue;
    vehicles::Remove(vehicle.id);
  }
}

// The film's vehicles that have drives are taken along them, on the script thread: each is where its
// track has it at the film's time. While the film plays in the game's own time the game's physics takes
// it there (plugin/vehicles.h Go), so its wheels turn; while it stands, is moved by hand or runs at
// another speed, it is stood there exactly. The vehicle the person sits in while they record is theirs.
// The paths of the film's drawn drives, and those whose ground is not read yet: asked again only when the
// film or the world changed. Profiles of paths the film no longer has go once more than kStaleProfiles of
// them are kept (they do not change a bake: no new serial).
void AskDrivePaths() {
  if (g_drive_paths_doc == g_doc->serial() && g_drive_paths_revision == g_doc->revision() &&
      g_drive_paths_shot == g_doc->shot_index() && g_drive_paths_world == g_drive_world.serial) {
    return;
  }
  g_drive_paths_doc = g_doc->serial();
  g_drive_paths_revision = g_doc->revision();
  g_drive_paths_shot = g_doc->shot_index();
  g_drive_paths_world = g_drive_world.serial;
  DriveWorld bare;
  bare.tilt = g_drive_world.tilt;
  g_drive_paths = ProfilesWanted(g_doc->shot().items, std::max(1, g_doc->film().fps), bare);
  g_drive_wants.clear();
  for (const ProfileWant& want : g_drive_paths) {
    if (!g_drive_world.profiles.count(want.key)) g_drive_wants.push_back(want);
  }
  if (g_drive_world.profiles.size() > g_drive_paths.size() + kStaleProfiles) {
    std::set<ProfileKey> used;
    for (const ProfileWant& want : g_drive_paths) used.insert(want.key);
    for (auto it = g_drive_world.profiles.begin(); it != g_drive_world.profiles.end();) {
      it = used.count(it->first) ? std::next(it) : g_drive_world.profiles.erase(it);
    }
  }
}

// On the script thread: the ground under the film's drawn drives, read with lines straight down that only
// the map stops (mask 1: not the film's own vehicles, which stand on their paths, nor people), at most
// kDriveCastsATick casts or kDriveCastMs a tick, one path at a time. A path read is put into the world,
// and the tracks are baked again with it.
void ReadDriveGround() {
  if (!g_doc) return;
  AskDrivePaths();
  if (g_drive_reader) {
    const ProfileKey key = g_drive_reader->key();
    const bool still_wanted = std::any_of(g_drive_wants.begin(), g_drive_wants.end(),
                                          [&key](const ProfileWant& want) { return want.key == key; });
    if (!still_wanted) g_drive_reader.reset();   // its path changed or went: what it read is of no use
  }
  if (g_drive_wants.empty()) return;
  if (!g_drive_reader) g_drive_reader = std::make_unique<ProfileReader>(g_drive_wants.front());
  const auto began = std::chrono::steady_clock::now();
  int casts = 0;
  ProfileReader::Cast cast;
  while (casts < kDriveCastsATick && g_drive_reader->NextCast(&cast)) {
    const float from[3] = {cast.x, cast.from_y, cast.z};
    const float to[3] = {cast.x, cast.from_y - cast.depth, cast.z};
    float hit[3] = {};
    const bool found = game::Probe(from, to, hit, natives::Entity{}, 1);
    g_drive_reader->Took(found, found ? hit[1] : 0.0f);
    ++casts;
    if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count() >= kDriveCastMs) break;
  }
  g_drive_casts += static_cast<uint64_t>(casts);
  if (!g_drive_reader->Done()) return;
  g_drive_world.profiles[g_drive_reader->key()] = g_drive_reader->Profile();
  ++g_drive_world.serial;
  g_drive_reader.reset();
}

// The film's Explode cues (core/vehicle_cue.h): a vehicle is a wreck from its cue's frame on. A film that
// plays through the frame blows it up with the game's own blast; put past it, it is blown up silently, once
// the playhead has rested there (WreckWanted); back before the frame, the wreck goes and KeepVehicles makes
// the vehicle anew on its mark. With g_mutex held.
double g_cue_time = -1;
std::chrono::steady_clock::time_point g_cue_rest_from{};

bool g_wreck_goes = false;   // a wreck the film has whole again rests before it goes (kCueRewindRestNs)

// What the film does to the world around it and when, for its scenery (plugin/scenery.h), and where the film is: worked out anew
// when the film changes.
struct SceneryOfTheFilm {
  uint64_t serial = 0, revision = 0, drives = 0;
  int shot = -1;
  std::vector<SceneryMark> marks;    // blasts, shots that landed, vehicles that go up
  std::vector<SceneryMark> places;   // its people and vehicles, and the ways they drive
} g_scenery;
double g_scenery_frame = -1;
uint64_t g_scenery_rests = 0;             // GetTickCount64 when the playhead last moved
constexpr uint64_t kSceneryRestMs = 120;  // the playhead is not being dragged any more
// The film that the one the render queue shows was made from (RenderJob::document), 0 for none: what the person had broken before
// its takes is how it has the place, in its video too. Under g_mutex.
uint64_t g_scenery_of = 0;
std::atomic<bool> g_queue_runs{false};    // the render queue makes its scenes: the film open is its own

// Whether an actor is in a seat at `frame` as the film has it: what it fires there is kept with the shot (GunShot::weapon).
bool InASeatAt(const Item& item, int frame) {
  const std::vector<Ride> rides = RidesOf(item);
  return std::any_of(rides.begin(), rides.end(), [&](const Ride& ride) { return frame >= ride.from && (ride.until < 0 || frame <= ride.until); });
}

void ReadSceneryOfTheFilm() {
  if (g_scenery.serial == g_doc->serial() && g_scenery.revision == g_doc->revision() && g_scenery.shot == g_doc->shot_index() &&
      g_scenery.drives == g_drive_world.serial) {
    return;
  }
  g_scenery = SceneryOfTheFilm{g_doc->serial(), g_doc->revision(), g_drive_world.serial, static_cast<int>(g_doc->shot_index())};
  const int fps = std::max(1, g_doc->film().fps);
  const auto add = [](std::vector<SceneryMark>* to, double frame, const float at[3], bool burns = false) {
    to->push_back({frame, {at[0], at[1], at[2]}, burns});
  };
  const auto stands_at = [&](const Item& actor, double frame) { return BodyAt(actor, *PlanNow(actor), frame, fps, MeasuredGaits()); };
  const std::shared_ptr<const DriveTracks> tracks = g_drive_bakery.Get(*g_doc, g_drive_world);
  for (const Item& item : g_doc->shot().items) {
    if (item.kind == ItemKind::Vehicle) {
      add(&g_scenery.places, 0, item.position);
      const std::shared_ptr<const DriveTrack> track = TrackOf(*tracks, item.id);
      const bool drives = track && !track->poses.empty();
      for (size_t i = 0; drives && i < track->poses.size(); i += static_cast<size_t>(fps) * 3) add(&g_scenery.places, 0, track->poses[i].position);
      for (const VehicleCue& cue : PlaybackCues(item, track.get())) {
        if (cue.kind == VehicleCueKind::Explode) add(&g_scenery.marks, cue.frame, drives ? TrackAt(*track, cue.frame).position : item.position, true);
      }
    } else if (item.kind == ItemKind::Actor) {
      add(&g_scenery.places, 0, item.position);
      for (const GunShot& shot : item.gun.shots) {
        const WeaponGroup* kind = arms::KindOf(ShotWith(item.gun, shot, fps));
        const bool thrown = kind && *kind == WeaponGroup::Thrown;
        const bool burns = ShotBurns(shot, kind && *kind == WeaponGroup::Heavy, thrown);
        if (shot.landed.known()) {
          add(&g_scenery.marks, shot.frame + static_cast<double>(shot.landed.after) * fps, shot.landed.at, burns);
          add(&g_scenery.places, 0, shot.landed.at);
        } else {
          // Thrown at somebody or at a place, and no farther than an arm does (FireShots).
          float at[3] = {shot.at[0], shot.at[1], shot.at[2]};
          if (thrown) {
            const Item* whom = shot.target > 0 ? ActorItem(shot.target) : nullptr;
            const Stand from = stands_at(item, shot.frame), to = stands_at(whom ? *whom : item, shot.frame);
            ThrownAbout(InASeatAt(item, shot.frame) ? nullptr : from.position.data(),
                        !whom ? shot.at : InASeatAt(*whom, shot.frame) ? nullptr : to.position.data(), shot.at, at);
          }
          add(&g_scenery.marks, shot.frame, at, burns);
        }
      }
    }
  }
  for (const WorldBlast& blast : g_doc->shot().blasts) {
    if (!HasBlast(g_doc->shot(), blast)) continue;
    add(&g_scenery.marks, blast.frame, blast.at, true);
    add(&g_scenery.places, 0, blast.at);
  }
}

// The game's explosions since the film was last put elsewhere, each once, and which of them the film asked for or something it
// threw has (core/world_blasts.h). On the script thread.
BlastList g_blasts;
size_t g_blasts_fresh = 0;   // of them, new in this tick

void LookForBlasts() {
  std::vector<RunningBlast> running;
  g_blasts_fresh = blasts::Running(&running) ? g_blasts.Look(running, game_clock::Total().world) : 0;
}

void KeepScenery() {
  if (!g_doc) return;
  ReadSceneryOfTheFilm();
  scenery::Film film;
  film.serial = g_scenery_of != 0 ? g_scenery_of : g_doc->serial();
  film.id = g_doc->serial() * 64 + static_cast<uint64_t>(g_doc->shot_index());
  film.persons = !g_queue_runs.load();
  film.frame = g_doc->scene_time();
  film.goes_on = FilmRuns();
  film.wreck_goes = g_wreck_goes;
  film.runs = (!WorldStands() && FilmRuns()) || g_exporting.load();
  const uint64_t now = GetTickCount64();
  if (film.frame != g_scenery_frame) {
    g_scenery_frame = film.frame;
    g_scenery_rests = now;
  }
  // Nothing is put right while a take is made, nor until it is in the film: before that nothing here is known to be near it.
  film.settled = !g_taking && now - g_scenery_rests >= kSceneryRestMs;
  film.marks = &g_scenery.marks;
  film.places = &g_scenery.places;
  scenery::Keep(film);
}

void KeepWrecks() {
  g_wreck_goes = false;
  const double time = g_doc->scene_time();
  const auto now = std::chrono::steady_clock::now();
  if (time != g_cue_time) {
    g_cue_time = time;
    g_cue_rest_from = now;
  }
  const int64_t rested = std::chrono::duration_cast<std::chrono::nanoseconds>(now - g_cue_rest_from).count();
  const bool world = !WorldStands() && std::fabs(g_world_speed - 1.0f) < 0.01f;
  const bool plays = world && FilmRuns();
  const std::shared_ptr<const DriveTracks> tracks = g_drive_bakery.Get(*g_doc, g_drive_world);
  for (auto it = g_parked.begin(); it != g_parked.end();) {
    Parked& parked = it->second;
    const Item* item = VehicleItem(it->first);
    if (!item || parked.vehicle == 0) {
      ++it;
      continue;
    }
    const std::vector<VehicleCue>& cues = PlaybackCues(*item, TrackOf(*tracks, item->id).get());
    // Out of the scene it is met by nothing, and its wreck would fall through the ground: it goes up once it is in it.
    const bool want = WreckWanted(cues, MomentToShow(time), plays, parked.wrecked, rested, false, item->hidden || !parked.present);
    if (parked.wrecked && !WreckedAt(cues, MomentToShow(time))) g_wreck_goes = true;
    // A film vehicle without an Explode cue that was blown up during playback (e.g. by a replayed grenade) must be remade
    // whole when the playhead rewinds before the blast, loops, or starts an export.
    if (!want && !parked.wrecked) {
      vehicles::Vehicle vehicle;
      if (vehicles::Find(parked.vehicle, &vehicle) && vehicle.there && game::BurntOut(vehicle.entity)) {
        if (parked.wrecked_by_world_at < 0.0) parked.wrecked_by_world_at = time;
        const bool rewound = time + 0.5 < parked.wrecked_by_world_at || (!plays && rested >= kCueRewindRestNs && time <= parked.wrecked_by_world_at - 0.1) ||
                             g_film_went_round;
        if (rewound) {
          log::Line("vehicles: vehicle %d was blown up during playback and is whole again: the wreck goes and another is made", it->first);
          vehicles::Remove(parked.vehicle);
          it = g_parked.erase(it);
          continue;
        }
      } else {
        parked.wrecked_by_world_at = -1.0;
      }
    }
    if (want == parked.wrecked) {
      ++it;
      continue;
    }
    if (want && plays && g_step.on && !g_step.coming) {
      // In a video made by exact steps it goes up as the next step is told, and the blast has a whole one to throw it in:
      // in the frames of a standing world its push is no measure of anything (core/wreck_motion.h).
      ++it;
      continue;
    }
    if (want) {
      // Once it stands where the film has it: one still falling onto its mark would burn in the air.
      vehicles::Vehicle vehicle;
      const bool ready = vehicles::Find(parked.vehicle, &vehicle) && vehicle.there && (vehicle.settled || parked.driving);
      if (ready && vehicles::Wreck(parked.vehicle, plays)) {
        parked.wrecked = true;
        float at[3];
        if (game::Origin(vehicle.entity, at)) g_blasts.Asked(BlastList::kAnyVehicles, at);
      }
      ++it;
      continue;
    }
    log::Line("vehicles: the film's vehicle %d is whole again: the wreck goes and another is made", it->first);
    vehicles::Remove(parked.vehicle);
    it = g_parked.erase(it);
  }
}

// The wheelbase a drive's steering is worked out for: a car's, about (the game does not tell a model's).
constexpr float kSteerWheelbase = 2.7f;

void KeepDrives() {
  if (!g_doc) return;
  const std::shared_ptr<const DriveTracks> tracks = g_drive_bakery.Get(*g_doc, g_drive_world);
  const int fps = std::max(1, g_doc->film().fps);
  const bool world = !WorldStands() && std::fabs(g_world_speed - 1.0f) < 0.01f;
  const bool plays = world && FilmRuns();
  const double frame = g_doc->scene_time();
  // Where the game's next frame takes the film: they are told the speeds that take them there.
  const double comes_to = std::max(frame, g_doc->shot().SceneAt(g_doc->time() + g_ahead.film));
  vehicles::FilmAt(frame / fps, plays, FilmRuns());
  for (auto& [item_id, parked] : g_parked) {
    if (parked.vehicle == 0 || parked.wrecked) continue;
    const Item* item = VehicleItem(item_id);
    const std::shared_ptr<const DriveTrack> track = item ? TrackOf(*tracks, item_id) : nullptr;
    if (!track || track->poses.empty()) {
      if (parked.driving && item) {
        // No drive any more: back on its mark.
        parked.driving = false;
        std::memcpy(parked.mark, item->position, sizeof(parked.mark));
        parked.heading = Radians(item->heading);
        vehicles::Move(parked.vehicle, parked.mark, parked.heading);
      }
      continue;
    }
    vehicles::Vehicle vehicle;
    if (!vehicles::Find(parked.vehicle, &vehicle) || !vehicle.there) continue;
    if (!parked.driving && !vehicle.settled) continue;   // still coming to rest: how high it rests is not known
    const float rest = vehicle.lift > 0 ? vehicle.lift : vehicle.floor > 0 ? vehicle.floor : 0.6f;
    // Out of the scene, or hidden, it stands where its drive has it, held, until its take brings it in or it is shown.
    const bool moving = plays && parked.present;
    const DriveStep along = StepAlong(*track, moving ? comes_to : frame, moving ? comes_to - frame : 0, g_ahead.world, fps);
    vehicles::Going going;
    going.scene_seconds = frame / fps;
    going.place[0] = along.from.position[0];
    going.place[1] = along.from.position[1] - kVehicleRest + rest;
    going.place[2] = along.from.position[2];
    going.turn[0] = along.from.pitch;
    going.turn[1] = along.from.bank;
    going.turn[2] = along.from.heading;
    going.afloat = MoverOf(item->kit) == VehicleMover::Water;
    going.moving = moving;
    going.shown = g_step.on && g_step.stands;
    if (!track->tyres.empty() && !item->hidden) {   // the game's burst is heard
      going.has_tyres = true;
      going.tyres = TyresAt(track->tyres, static_cast<float>(going.scene_seconds));
    }
    going.condition = track->condition;
    going.found = track->found;
    going.flies = track->flies;
    going.whole = track->flies || LeansToTurn(item->kit);
    if (item->engine && TurnsRotors(item->kit)) going.rotor = track->RotorSpeed(frame);
    if (going.moving) {
      std::memcpy(going.velocity, along.velocity, sizeof(going.velocity));
      going.spin = along.spin;
      std::memcpy(going.turning, along.turning, sizeof(going.turning));
      going.burnout = track->Burning(frame) || (item->burnout_start >= 0 && frame >= item->burnout_start &&
                          frame < item->burnout_start + item->burnout_seconds * fps);
      going.wheels = WheelAt(track->wheels, static_cast<float>(going.scene_seconds));
      going.rolling = going.burnout || DriveRolls(going.velocity, going.spin);
      if (MoverOf(item->kit) == VehicleMover::Ground) going.steer = TrackSteering(*track, frame, kSteerWheelbase);
    }
    if (!track->doors.empty()) {
      going.has_doors = true;
      going.doors_move = FilmRuns() && !WorldStands() && parked.present;
      going.doors = DoorsAt(track->doors, static_cast<float>(going.scene_seconds));
    }
    vehicles::Go(parked.vehicle, going);
    parked.driving = true;
  }
}

// The mod shop's offer for each film vehicle the editor asked about (Host::ShopOf), on the script thread: its lists
// read once it is made, then its colours, a few hundred a tick. With g_mutex held.
void KeepShops() {
  const uint64_t tick = g_ticks.load(std::memory_order_relaxed);
  for (auto it = g_shops.begin(); it != g_shops.end();) {
    const Item* item = VehicleItem(it->first);
    if (!item) {
      it = g_shops.erase(it);
      continue;
    }
    ShopRead& shop = it->second;
    ++it;
    if (shop.kit != item->kit) {
      shop = ShopRead{};
      shop.kit = item->kit;
    }
    if (shop.shown && shop.shown->ready) continue;
    const auto note = [&](const std::string& text) {
      if (shop.shown && shop.shown->note == text) return;
      auto shown = std::make_shared<VehicleShop>();
      shown->kit = shop.kit;
      shown->note = text;
      shop.shown = shown;
    };
    if (!shop.read) {
      if (tick < shop.again_at) continue;
      const auto parked = g_parked.find(item->id);
      vehicles::Vehicle vehicle;
      if (parked == g_parked.end() || parked->second.vehicle == 0 || parked->second.wrecked ||
          !vehicles::Find(parked->second.vehicle, &vehicle) || !vehicle.entity.valid()) {
        note(item->hidden ? "It is hidden: show it, and what the game offers it is read" : "It is read once the game has made it");
        continue;
      }
      auto reading = std::make_shared<VehicleShop>();
      std::string why;
      if (!mod_shop::Read(vehicle.entity, reading.get(), &why)) {
        note("The game's mod shop could not be read: " + why);
        shop.again_at = tick + kShopAgainTicks;
        continue;
      }
      reading->kit = shop.kit;
      shop.reading = reading;
      shop.read = true;
    }
    const size_t left = mod_shop::AskColours(shop.reading.get(), kColoursATick);
    if (left > 0) {
      note("Reading the game's paints");
      continue;
    }
    shop.reading->ready = true;
    shop.reading->note.clear();
    shop.shown = shop.reading;
    log::Line("mod shop: the film's vehicle %d: %zu slots to customise", item->id, shop.reading->slots.size());
  }
}

// What the editor is shown for the film's vehicle `item_id` (Host::ShopOf); the first ask starts the read. With
// g_mutex held.
VehicleShopPtr ShopOfLocked(int item_id) {
  const Item* item = VehicleItem(item_id);
  if (!item) return nullptr;
  auto found = g_shops.find(item_id);
  if (found == g_shops.end()) {
    ShopRead fresh;
    fresh.kit = item->kit;
    auto shown = std::make_shared<VehicleShop>();
    shown->kit = item->kit;
    shown->note = "Reading what the game offers it";
    fresh.shown = shown;
    found = g_shops.emplace(item_id, std::move(fresh)).first;
  }
  return found->second.shown;
}

// How the keeper has the film's vehicle `item` (Host::FilmVehicle).
ui::FilmVehicleNow FilmVehicleOf(int item_id) {
  ui::FilmVehicleNow now;
  const Item* item = VehicleItem(item_id);
  if (!item) return now;
  for (const VehicleWait& wait : g_vehicle_waits) {
    if (wait.item == item_id) now.waiting = wait.inside;
  }
  const auto failed = g_vehicle_failed.find(item_id);
  if (failed != g_vehicle_failed.end()) {
    now.looked = true;
    now.failed = true;
    now.note = failed->second.note;
    return now;
  }
  const auto found = g_parked.find(item_id);
  if (found == g_parked.end()) return now;
  now.looked = true;
  vehicles::Vehicle vehicle;
  if (found->second.vehicle == 0 || !vehicles::Find(found->second.vehicle, &vehicle)) return now;
  now.made = true;
  now.wrecked = found->second.wrecked;
  now.placed = (vehicle.settled || found->second.driving) && now.waiting == 0;
  now.moving = vehicles::DriveOf(vehicle.id).moving;
  std::memcpy(now.position, vehicle.position, sizeof(now.position));
  if (vehicle.kit_known) {
    now.kit_known = true;
    now.doors_had = vehicle.doors_had;
    now.convertible = vehicle.convertible;
  }
  const fly::State camera = fly::Get();
  if (camera.flying) {
    now.distance = std::sqrt((vehicle.position[0] - camera.position[0]) * (vehicle.position[0] - camera.position[0]) +
                             (vehicle.position[1] - camera.position[1]) * (vehicle.position[1] - camera.position[1]) +
                             (vehicle.position[2] - camera.position[2]) * (vehicle.position[2] - camera.position[2]));
  }
  if (vehicle.settled && !vehicle.landed && !vehicle.hung) {
    now.note = "it did not come to rest on its wheels here (something is in its place), so it was stood on its mark as it is";
  }
  return now;
}

std::vector<ui::ActorInfo> ActorsLocked() {
  std::vector<ui::ActorInfo> out;
  const fly::State camera = fly::Get();
  for (const auto& [item, lease] : g_leases) {
    actors::Actor actor;
    const Item* film_actor = ActorItem(item);
    if (!film_actor || !actors::Find(lease.actor, &actor)) continue;
    ui::ActorInfo info;
    info.item = item;
    info.id = actor.id;
    info.name = film_actor->custom ? std::string(kCustomActorShown) : cast_list::ShownName(actor.model);
    info.visible = actor.visible;
    info.made = true;
    // Where the film has it, once it has been put there: the game reads a ped by its middle, and
    // what it gives back a frame after a move is still the old place.
    // In an act with another (core/duo_acts.h) it is where the game has taken it.
    // Walked by the game, or left where the game stopped it, it is where the game has it too.
    float walked[3] = {};
    float walked_heading = 0;
    const bool walking = walker::Where(lease.actor, walked, &walked_heading);
    const bool on_mark = lease.placed && lease.act.empty() && !walking && !lease.loose && lease.ride == Lease::Ride::None && !lease.perched &&
                         !lease.perf_goes;
    const float* at = on_mark ? lease.mark : walking ? walked : actor.position;
    for (int i = 0; i < 3; ++i) info.position[i] = at[i];
    info.heading = on_mark ? lease.heading : walking ? walked_heading : lease.loose ? lease.heading : actor.heading;
    if (camera.flying) {
      const float dx = at[0] - camera.position[0], dy = at[1] - camera.position[1], dz = at[2] - camera.position[2];
      info.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    out.push_back(std::move(info));
  }
  return out;
}

// Where the film has put an actor: on its mark, or going with something that takes it along. Under g_mutex.
enum class Stood { Nowhere, OnMark, Going };
Stood StandOf(const Lease& lease, float out[3], float* heading) {
  // On a vehicle's hood or roof it is on the spot (KeepPerches), whatever another keeper made of `placed`.
  if (lease.perched) {
    for (int i = 0; i < 3; ++i) out[i] = lease.perch_place[i];
    if (heading) *heading = lease.perch_heading;
    return Stood::OnMark;
  }
  if (!lease.placed) return Stood::Nowhere;
  // Walked by the game it is where the game has it: its name and its ring go with it.
  if (walker::Where(lease.actor, out, heading)) return Stood::Going;
  // In a vehicle's seat it is where the vehicle has taken it, and in a clip that goes somewhere where that has.
  actors::Actor actor;
  if ((lease.ride != Lease::Ride::None || lease.perf_goes || lease.climbing) && actors::Find(lease.actor, &actor) && actor.there) {
    for (int i = 0; i < 3; ++i) out[i] = actor.position[i];
    if (heading) *heading = actor.heading;
    return Stood::Going;
  }
  for (int i = 0; i < 3; ++i) out[i] = lease.mark[i];
  if (heading) *heading = lease.heading;
  return Stood::OnMark;
}

// Where everybody is in the picture made after this tick, for the editor's marks over it (core/seen_stands.h): read once
// everything of the tick was put, which the steps that walk and seat them read before.
void KeepStands() {
  constexpr uint64_t kAskedLately = 60;   // ticks
  if (g_ticks.load(std::memory_order_relaxed) > g_stands_asked + kAskedLately) return;
  SeenFilm film;
  film.time = g_doc->scene_time();
  for (const ui::ActorInfo& info : ActorsLocked()) {
    SeenStand one;
    one.item = info.item;
    for (int i = 0; i < 3; ++i) one.body[i] = info.position[i];
    const Stood stood = StandOf(g_leases[info.item], one.place, &one.heading);
    one.marked = stood != Stood::Nowhere;
    actors::Actor actor;
    float middle[3], heading = 0;
    if (stood == Stood::Going && actors::Find(info.id, &actor) && game::Where(actor.ped, middle, &heading)) {
      middle[1] -= actor.feet_below;
      for (int i = 0; i < 3; ++i) one.place[i] = one.body[i] = middle[i];
      one.heading = heading;
    }
    film.stands.push_back(one);
  }
  AddThings(g_doc->shot(), &film);
  g_seen_films.Push(game_clock::FrameOfTick(), std::move(film));
}

// --- the editor's host ------------------------------------------------------------------------------

// --- stills and videos (made further down, where the camera's path is) ----------------------------

std::atomic<bool> g_video_cancel{false};
std::atomic<ULONGLONG> g_pictures_from{0};  // a video's pictures are taken since then (GetTickCount64), 0 for none
std::atomic<bool> g_still_cancel{false};
std::atomic<int> g_still_done{0}, g_still_steps{0};   // the game's frames of it read, of all
std::atomic<bool> g_export_throws{false};   // a video waits for what the film threw to be over (WaitForThrows)
std::atomic<bool> g_video_warms{false};     // the world runs right before a video's first picture (RunBeforeTheFirstPicture)
std::atomic<bool> g_export_settles{false};  // an export waits for its view (SettleBeforeExport)

// The person ended what is being made.
bool ExportStopped() {
  return (g_exporting.load() && g_video_cancel.load()) || (g_still_running.load() && g_still_cancel.load());
}
// The pose a video holds the camera at, placed on every step of the flight so that the hands do not
// steer meanwhile. Its own lock: the flight's step never waits for the editor's frame.
struct Forced {
  bool on = false;
  float position[3] = {};
  float angles[3] = {};
  float fov = 0;
  bool part = false;    // it is one part of a large still, or taken from one point of the glass, and the shot's own view is:
  FlyPose whole;
  float whole_fov = 0;
};
std::mutex g_force_mutex;
Forced g_forced;
// The world's speed while a video is made, so that it moves on by one frame of the video in the
// time a frame takes to make; below 0 when no video asks for one.
std::atomic<float> g_export_scale{-1.0f};
// An export made of several of the game's frames (core/render_samples.h) grades the finished picture itself: the
// editor's pass leaves the game's frames as they are meanwhile.
std::atomic<bool> g_grade_raw{false};
// And it lays the film's overlays over that itself, and the phone's viewfinder over them (LayOverPicture).
std::atomic<bool> g_overlays_later{false};
std::string g_overlays_missing;   // why it has none of them; under g_mutex
std::atomic<bool> g_video_bare{false};   // the last video lacks its film's overlays
// Such a still is put together of parts, each a view of its own: a flare in each would not be the whole picture's.
std::atomic<bool> g_still_in_parts{false};
// A still made of several frames is being taken: the world stands, and the camera is held at the still's views.
std::atomic<bool> g_still_taking{false};
std::atomic<bool> g_still_views{false};   // its views are being read: nothing may move from one to the next
// A still of one frame waits for its view to settle, the camera held at it; the world is as it was.
std::atomic<bool> g_still_held{false};
bool StillHolds() { return g_still_taking.load(std::memory_order_acquire) || g_still_held.load(std::memory_order_acquire); }
std::atomic<bool> g_focus_shown{false};   // the editor's focus view (overlay::EditorLens::shows_focus)
float g_sharp_beyond = -1;   // what the lens leaves for it to tint (core/lens.h SharpBeyond), by the last tick; under g_mutex
// How many of the game's frames make each picture of the still or the video being written, and which is taken now.
std::atomic<int> g_samples{1}, g_sample{0};
std::mutex g_still_mutex;
ui::StillNow g_still;
std::thread g_still_thread;
std::mutex g_video_mutex;
ui::VideoNow g_video;
std::thread g_video_thread;
std::string NoDepthHere();
bool StartStill(const std::string& path, const StillSettings& settings);
// Where a video goes.
struct VideoGoes {
  std::string path;                // as it is written
  std::string target;              // what it is called once it is whole (PutRendered); empty: who asked for it sees to that
  std::string name;                // the frames' in a folder, before their number
  std::string folder;              // with layers: the one it is in with them, as it is made; `target` is that one's then
  JoinedVideo* joined = nullptr;   // a scene of one video: its frames go there, and no file of its own is made
  int scene = 0;                   // its place in that
  double fade_out = 0;             // seconds of crossfade into the scene after it
};
bool StartVideo(const VideoGoes& goes, const ExportSettings& settings);
bool StartVideo(const std::string& path, const ExportSettings& settings);
std::string PeopleNotMade();
int ScreensWithoutVideo();
std::function<std::string()> OpenFilmText();
void StopExports();
bool QueueOpenFilmLocked(ExportSettings settings, std::string* said);
struct PersonsFilm {
  std::string path;
  uint64_t serial = 0;
};
PersonsFilm PersonsFilmLocked();
bool QueueFilmFiles(const std::vector<std::string>& paths, const ExportSettings& settings, const PersonsFilm& open, std::string* said);
void FilmFilesMoved(const std::vector<FilmChange>& changes);
bool QueueDoNow(ui::QueueAct act, int id, std::string* error);
bool QueueOneVideoNow(bool on, const std::string& name);
bool QueueCrossfadeNow(int id, double seconds);
std::shared_ptr<const ui::QueueNow> QueueShown();
bool QueueWindowOpens(std::string* why);
void KeepPreview(const std::string& path, const std::string& before);
ui::PreviewNow PreviewShown(const std::string& film, double since);
ui::SmallPicture SmallPictureShown(const std::string& film);
bool InTheBackground(std::function<void()> work);
std::atomic<bool> g_queue_stop{false};     // the person ended the render queue's run
ui::FilmLightNow FilmLightOf(int item_id);
// The Keep or Discard of the take that came back last, with g_mutex held (after AddTake).
ui::TakeNow TakeQuestionLocked();
bool AnswerTakeLocked(bool keep, std::string* said);


// A scene's way in and out in the film's seconds at its own speed, for the editor (KeepScenes keeps the book).
ui::SceneEaseSeconds SceneEaseOf(const std::string& label);
ui::LimbNotice LimbsInLocked(int item);
bool CanFitLocked(int item, std::string* why);
uint64_t BeginFit(int item, const std::string& limb, uint64_t step);
bool PoseBeforeFitLocked(int item, std::vector<PoseTrack>* pose);

// --- C Actors: dressed piece by piece (core/dress.h, plugin/wardrobe.h) ------------------------------------

// What can be worn (data/wardrobe.txt, packed into the plugin as WARDROBE): read once by Init and never changed after.
WardrobePtr g_wardrobe;
// The MetaPed categories the wardrobe's categories take (each with its alt and proxy copies), and which category: a
// piece of an actor's own look in one of them is shown in the store, to be taken off; one in none of them (a part the
// wardrobe has no list for) is not.
std::unordered_map<uint32_t, int> g_wardrobe_parts;

// A ped is dressed from this long after it was first seen here, and after its look went on whole (1 s and 0.5 s until
// the latency pass, 2026-12-18; a ped that reads nothing yet is waited for anyway, and each change is watched).
constexpr ULONGLONG kDressAfterMs = 250;
constexpr ULONGLONG kDressAfterLookMs = 250;
constexpr ULONGLONG kDressReadEveryMs = 500;    // a dressed ped is read again this often (the game may dress it anew)
constexpr ULONGLONG kJobLostMs = 30000;         // a job the wardrobe says nothing of in this long is asked again
constexpr int kMostWears = 3;                   // asks for one piece before it is given up
constexpr ULONGLONG kDressStaysOnMs = 5000;     // ... counted again from none once it has stayed on this long
constexpr int kMostFailedWears = 2;             // ... of them the game did not take
constexpr int kMostUnloaded = 3;                // asks the game did not load in time before a piece is given up for now
constexpr ULONGLONG kDressRetryMs = 60000;      // pieces given up are asked for again after this long ...
constexpr int kMostDressRetries = 3;            // ... this many times, and again when the actor goes to the store
constexpr double kTriedLookFor = 30;            // seconds a look tried for a recording's clothes is asked for
constexpr int kMostRemoves = 2;                 // asks to take an item off before it is left on
constexpr int kMostRedressFails = 3;            // a look put on whole that did not go on, again and again: a new ped
constexpr int kMostRemakes = 2;                 // new peds for one actor's clothes before they are given up
// The ped each actor's clothes went on, by actor: one no lease has any more (gone, made anew) is forgotten by the
// wardrobe. And how many times an actor's ped was made anew for its clothes.
std::map<int, natives::Entity> g_dressed;
std::map<int, int> g_dress_remakes;
// The recorded clothes of an actor that none of its model's looks has: its next ped does not try them all again.
std::map<int, std::vector<DressPiece>> g_no_look_has;

// The character the person plays, as KeepWardrobe last read it (Host::DressLikeLead): the game's own shops and closets
// dress only the character, so what is chosen there comes onto a C Actor by a copy of what it wears.
struct LeadRead {
  std::string name;                    // "Lucia", "Jason", "the character"; empty until it was read
  int male = -1;                       // game::Male
  std::vector<wardrobe::Worn> worn;
  ULONGLONG read_at = 0;               // read again from this
};
LeadRead g_lead;
constexpr ULONGLONG kLeadReadEveryMs = 1000;

// Lucia and Jason have a body under their clothes the game knows of (Kerosene's storyPedNow), though Jason's look
// lists neither pair of body layers.
bool IsLead(const std::string& kit) {
  static const uint64_t kLucia = ModelKey("player_story000_00");
  static const uint64_t kJason = ModelKey("player_story000_01");
  const uint64_t key = ModelKey(kit);
  return key == kLucia || key == kJason;
}

// Whether KeepWardrobe has anything to do with an actor: a C Actor, or one with pieces on its lists or on its ped (a
// C Actor made an ordinary actor is put back in its look).
bool Dresses(const Item& item, const DressKeep& keep) {
  return item.custom || !item.dress.empty() || !item.undress.empty() || !keep.state.applied.empty() ||
         !keep.state.removed.empty() || keep.redressing;
}

// "C Actor 1", "C Actor 2"...: the first number no actor of the shot has (as FreeActorName does for "Actor N").
std::string FreeCustomName(const Shot& shot) {
  for (int n = 1;; ++n) {
    const std::string name = std::string(kCustomActorShown) + " " + std::to_string(n);
    const bool used = std::any_of(shot.items.begin(), shot.items.end(),
                                  [&](const Item& one) { return one.kind == ItemKind::Actor && one.name == name; });
    if (!used) return name;
  }
}

std::string_view PackedWardrobe() {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&PackedWardrobe), &own)) {
    return {};
  }
  const HRSRC found = FindResourceW(own, L"WARDROBE", MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return {};
  return std::string_view(static_cast<const char*>(bytes), SizeofResource(own, found));
}

// Reads the wardrobe the plugin carries. Without it there are no C Actors (Host::CanDress).
WardrobePtr LoadWardrobe() {
  const auto started = std::chrono::steady_clock::now();
  const std::string_view text = PackedWardrobe();
  auto parsed = std::make_shared<WardrobeData>();
  std::string error;
  if (text.empty() || !ParseWardrobe(text, parsed.get(), &error)) {
    log::Line("dress: the wardrobe could not be read: %s", text.empty() ? "it is not packed into the plugin" : error.c_str());
    return nullptr;
  }
  static constexpr const char* kCopies[] = {"", "alt", "proxy"};
  for (const WardrobeCategory& category : parsed->categories) {
    for (const std::string& part : category.parts) {
      for (const char* copy : kCopies) g_wardrobe_parts.emplace(Joaat(std::string(copy) + part), category.index);
    }
  }
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
  log::Line("dress: the wardrobe has %zu categories, %zu garments, %zu pieces, %zu pinned items (%.0f ms)", parsed->categories.size(),
            parsed->garments.size(), parsed->pieces.size(), parsed->pins.size(), ms);
  return parsed;
}

// The film's lists as KeepWardrobe last saw them: a piece new on the list is tried anew though it was given up before
// (the person asked for it again), and an item no longer to be taken off is not left on any more.
void SeeLists(const Item& item, DressKeep* keep) {
  if (item.dress == keep->dress_seen && item.undress == keep->undress_seen) return;
  if (item.dress != keep->dress_seen) keep->search = {};
  for (const DressPiece& piece : item.dress) {
    if (std::find(keep->dress_seen.begin(), keep->dress_seen.end(), piece) != keep->dress_seen.end()) continue;
    const uint64_t key = PieceKey(piece.item, piece.pack);
    keep->state.given_up.erase(key);
    keep->not_loaded.erase(key);
    keep->tries.erase(key);
    keep->fails.erase(key);
    keep->unloaded.erase(key);
    keep->retries = 0;
  }
  for (auto stuck = keep->stuck.begin(); stuck != keep->stuck.end();) {
    if (std::find(item.undress.begin(), item.undress.end(), *stuck) == item.undress.end()) {
      keep->removes.erase(*stuck);
      stuck = keep->stuck.erase(stuck);
    } else {
      ++stuck;
    }
  }
  keep->dress_seen = item.dress;
  keep->undress_seen = item.undress;
  keep->brought = false;
  keep->done = false;
  keep->gave_up = false;
  keep->note.clear();
  keep->fresh = true;
}

// The look went on whole: none of the pieces is on any more, and each is tried as if for the first time (but for those
// the game would not put on this ped at all).
void ResetDress(DressKeep* keep) {
  keep->state.applied.clear();
  keep->state.alone.clear();
  keep->state.removed.clear();
  keep->brought = false;
  keep->state.covering_since_bake = false;
  keep->tries.clear();
  keep->on_since.clear();
  keep->unloaded.clear();
  keep->fails.clear();
  keep->removes.clear();
  keep->stuck.clear();
  keep->done = false;
  keep->fresh = true;
}

// A piece is tried no more on this ped for now: pieces given up are asked for again after a while (DressOne), a few
// times, and when the actor goes to the store (a piece refused far from the camera or while the world streamed in may
// go on then).
void GiveUpPiece(DressKeep* keep, uint64_t key) {
  keep->state.given_up.insert(key);
  if (keep->retry_at == 0) keep->retry_at = GetTickCount64() + kDressRetryMs;
  keep->fresh = true;
}

// Every piece given up is asked for again from none.
void RetryGivenUp(DressKeep* keep) {
  keep->afresh = keep->not_loaded;
  keep->not_loaded.clear();
  keep->state.given_up.clear();
  keep->tries.clear();
  keep->fails.clear();
  keep->unloaded.clear();
  keep->retry_at = 0;
  keep->done = false;
  keep->note.clear();
  keep->fresh = true;
}

// What the wardrobe needs to put a listed piece on.
wardrobe::PieceAsk AskOf(const WardrobeData& book, const DressPiece& piece, const WardrobePiece& found, bool body) {
  wardrobe::PieceAsk ask;
  ask.piece = piece;
  ask.catalog = found.source == PieceSource::Catalog;
  ask.alts = found.alts;
  // A story or kit-table piece's alts hold its record: they go first (data/wardrobe.txt, Kerosene's wearOnPed).
  ask.alts_first = found.source == PieceSource::Story || found.source == PieceSource::KitTable;
  // Each item it may go on by is pinned by its own kits' models (Kerosene's loadBest: ensureKit per key).
  const auto pins_of = [&](uint32_t one) {
    std::vector<uint64_t> keys;
    for (const std::string& model : PinModelsOf(book, one)) keys.push_back(ModelKey(model));
    return keys;
  };
  ask.pins.emplace_back(piece.item, pins_of(piece.item));
  for (const uint32_t alt : found.alts) ask.pins.emplace_back(alt, pins_of(alt));
  ask.covers = CoveredCategories(book, found);
  const WardrobeCategory* category = CategoryOf(book, found);
  ask.stacks = category && StacksInCategory(*category);
  ask.body = body;
  return ask;
}

// A job of the wardrobe's ended: what it did goes into what the ped wears, and into the film when the game took a
// listed piece off for another (they share a part of the body the film's list could not know of).
void TookJob(int item_id, const wardrobe::JobNow& job, DressKeep* keep) {
  const WardrobeData& book = *g_wardrobe;
  const Item* item = ActorItem(item_id);
  const std::string name = item ? item->name : std::string("the actor");
  const DressKeep::Job was = keep->job;
  keep->job = DressKeep::Job::None;
  keep->fresh = true;
  const auto has = [](const std::vector<uint32_t>& items, uint32_t one) {
    return std::find(items.begin(), items.end(), one) != items.end();
  };
  if (was == DressKeep::Job::Wear) {
    const DressPiece asked = keep->piece;
    const uint64_t key = PieceKey(asked.item, asked.pack);
    const std::string piece_name = ItemName(book, asked.item, asked.pack);
    if (!job.ok) {
      // Not loaded in time (the world streaming, the actor far from the camera): asked again, and given up only for
      // now, to be asked for again later (DressOne's retry).
      if (job.unloaded) {
        const int times = ++keep->unloaded[key];
        log::Line("dress: actor %d: %s (%08X:%08X) was not loaded in time (%d): %s", item_id, piece_name.c_str(), asked.item,
                  asked.pack, times, job.note.c_str());
        if (times >= kMostUnloaded) {
          GiveUpPiece(keep, key);
          keep->not_loaded.insert(key);
          keep->note = Sentence("The game did not load " + piece_name + " for " + name + " yet: it is asked for again");
        }
        return;
      }
      if (!job.replaced.empty()) {
        // The replacement failed after stripping the previous layer. Rebuild from the base
        // outfit and skip this piece until another explicit selection.
        keep->state.given_up.insert(key);
        keep->restore_look = true;
        keep->note = Sentence(piece_name + " did not fit " + name + ". Restoring the outfit");
        log::Line("dress: actor %d: restoring clothes after a failed swap of %08X", item_id, asked.item);
        return;
      }
      const int fails = ++keep->fails[key];
      log::Line("dress: actor %d: %s (%08X:%08X) did not go on (%d): %s", item_id, piece_name.c_str(), asked.item, asked.pack, fails,
                job.note.c_str());
      if (job.never || fails >= kMostFailedWears) {
        GiveUpPiece(keep, key);
        keep->note = Sentence("The game would not put " + piece_name + " on " + name + (job.note.empty() ? std::string() : ": " + job.note));
      }
      return;
    }
    // A listed piece the game wears by one of its alts went when that alt did: the list knows it by its own item
    // (WithoutReplaced matches items), so it is counted as gone by that item, or it would be put on again and take
    // the new piece's place.
    const auto went = [&](const DressPiece& one) {
      if (has(job.replaced, one.item)) return true;
      const WardrobePiece* listed = FindPiece(book, one);
      return listed && std::any_of(listed->alts.begin(), listed->alts.end(), [&](uint32_t alt) { return has(job.replaced, alt); });
    };
    const auto gone_items = [&](const std::vector<DressPiece>& dress) {
      std::vector<uint32_t> items = job.replaced;
      for (const DressPiece& one : dress) {
        if (one != asked && went(one) && !has(items, one.item)) items.push_back(one.item);
      }
      return items;
    };
    std::vector<DressPiece>& applied = keep->state.applied;
    // It can come off alone when nothing went for it, or only pieces of the film's that could themselves.
    const bool alone = std::all_of(job.gone.begin(), job.gone.end(), [&](const DressPiece& gone) {
      return std::any_of(applied.begin(), applied.end(), [&](const DressPiece& one) {
        if (one.pack != gone.pack || keep->state.alone.count(PieceKey(one.item, one.pack)) == 0) return false;
        const WardrobePiece* listed = FindPiece(book, one);
        return one.item == gone.item || (listed && has(listed->alts, gone.item));
      });
    });
    applied.erase(std::remove_if(applied.begin(), applied.end(),
                                 [&](const DressPiece& one) { return one != asked && (one.item == asked.item || went(one)); }),
                  applied.end());
    // One the game had dropped took what it takes off the first time.
    const bool again = std::find(applied.begin(), applied.end(), asked) != applied.end();
    if (!again) applied.push_back(asked);
    if (job.covering) keep->state.covering_since_bake = true;
    if (!alone) keep->state.alone.erase(key);
    else if (!again) keep->state.alone.insert(key);
    keep->note.clear();
    log::Line("dress: actor %d wears %s (%08X:%08X, as %08X) in %.1f s, %zu taken off for it%s", item_id, piece_name.c_str(), asked.item,
              asked.pack, job.worn.item, job.seconds, job.replaced.size(), job.covering ? ", a covering piece" : "");
    if (!item) return;
    const bool listed_went = std::any_of(item->dress.begin(), item->dress.end(),
                                         [&](const DressPiece& one) { return one != asked && went(one); });
    if (!listed_went) return;
    // The person sees why a piece left the list: the game wears one piece in each place (named before the list loses it).
    std::string gone_names;
    for (const DressPiece& one : item->dress) {
      if (one == asked || !went(one)) continue;
      gone_names += (gone_names.empty() ? "" : ", ") + ItemName(book, one.item, one.pack);
    }
    keep->note = Sentence(piece_name + " took the place of " + gone_names);
    // Not an edit of the person's: what the game did. Only the film's states that list the piece that went on lose
    // the pieces it took off (an undo to before it brings them back).
    g_doc->AmendItem(item_id, [&](Item* one) {
      if (std::find(one->dress.begin(), one->dress.end(), asked) == one->dress.end()) return;
      one->dress = WithoutReplaced(one->dress, gone_items(one->dress), asked);
    });
    keep->dress_seen = WithoutReplaced(keep->dress_seen, gone_items(keep->dress_seen), asked);
    log::Line("dress: actor %d: the game took listed pieces off for %s (%s); they are off the film's list too", item_id,
              piece_name.c_str(), gone_names.c_str());
    return;
  }
  if (was == DressKeep::Job::Remove || was == DressKeep::Job::TakeOff) {
    const std::string item_name = ItemName(book, keep->item);
    if (was == DressKeep::Job::TakeOff) {
      keep->state.alone.erase(PieceKey(keep->piece.item, keep->piece.pack));   // still on: the look puts it right
      if (job.ok) {
        std::vector<DressPiece>& on = keep->state.applied;
        on.erase(std::remove(on.begin(), on.end(), keep->piece), on.end());
      }
    } else if (job.ok && item && !has(item->undress, keep->item)) {
      TookOwnPiece(book, &keep->state);
    }
    if (!job.ok) {
      log::Line("dress: actor %d: %s (%08X) did not come off: %s", item_id, item_name.c_str(), keep->item, job.note.c_str());
      return;
    }
    if (item && has(item->undress, keep->item) && !has(keep->state.removed, keep->item)) keep->state.removed.push_back(keep->item);
    std::vector<DressPiece>& applied = keep->state.applied;
    const uint32_t gone = keep->item;
    applied.erase(std::remove_if(applied.begin(), applied.end(), [&](const DressPiece& one) { return one.item == gone; }), applied.end());
    // The game hides the body under clothes when it builds a look, not when a piece is taken off: a covering piece
    // that came off is followed by a bake, as Kerosene's dressOverLook does after a removal.
    const bool covering = std::any_of(keep->worn.begin(), keep->worn.end(), [&](const wardrobe::Worn& on) {
      return on.item == gone && (IsCoveringCategory(on.category) ||
                                 std::any_of(on.categories.begin(), on.categories.end(), [](uint32_t c) { return IsCoveringCategory(c); }));
    });
    if (covering) keep->state.covering_since_bake = true;
    log::Line("dress: actor %d: %s (%08X) is off in %.1f s", item_id, item_name.c_str(), keep->item, job.seconds);
    return;
  }
  if (was == DressKeep::Job::Bake) {
    if (!job.ok) {
      keep->avoid_bake = true;
      keep->restore_look = true;
      keep->fresh = true;
      log::Line("dress: actor %d: restoring the base outfit and reapplying pieces individually", item_id);
    }
    keep->state.covering_since_bake = false;
    log::Line("dress: actor %d's look %s in %.1f s%s%s", item_id, job.ok ? "was built again" : "was not built again", job.seconds,
              job.note.empty() ? "" : ": ", job.note.c_str());
  }
}

// Whether a piece of the person's own look is shown in the store: not a part of its body, and in a part the wardrobe
// has a list for (clothes, an accessory, hair), or a piece the wardrobe lists.
bool OwnShown(const wardrobe::Worn& on, bool listed_piece) {
  bool body_only = true;
  bool known = listed_piece;
  const auto see = [&](uint32_t category) {
    if (!IsBodyCategory(category)) body_only = false;
    if (IsCoveringCategory(category) || IsHairCategory(category) || g_wardrobe_parts.count(category) != 0) known = true;
  };
  see(on.category);
  for (const uint32_t category : on.categories) see(category);
  return !body_only && known;
}

bool HairWorn(const wardrobe::Worn& on) {
  if (IsHairCategory(on.category)) return true;
  return std::any_of(on.categories.begin(), on.categories.end(), [](uint32_t category) { return IsHairCategory(category); });
}

// The wardrobe's piece a worn item is: by its item and the pack its key carries, by its item alone, or as an alt of a
// piece (a story piece is worn by its record holder).
const WardrobePiece* PieceWornAs(const WardrobeData& book, const wardrobe::Worn& on) {
  const uint32_t pack = on.keyed ? static_cast<uint32_t>(on.key_lo >> 32) : 0u;
  if (const WardrobePiece* piece = FindPiece(book, on.item, pack)) return piece;
  if (pack != 0) {
    if (const WardrobePiece* piece = FindPiece(book, on.item)) return piece;
  }
  for (const WardrobePiece& piece : book.pieces) {
    if (pack != 0 && piece.pack != pack) continue;
    if (std::find(piece.alts.begin(), piece.alts.end(), on.item) != piece.alts.end()) return &piece;
  }
  return nullptr;
}

// Whether `on` is the listed `piece` (its item or one of its alts). A keyed component carries its pack: NPC gear comes
// as one item in many packs (styles, colours), and the same item under another pack is another piece.
bool WornAs(const wardrobe::Worn& on, const DressPiece& piece, const WardrobePiece* found) {
  const bool same_item = on.item == piece.item || (found && std::find(found->alts.begin(), found->alts.end(), on.item) != found->alts.end());
  if (!same_item) return false;
  return !on.keyed || static_cast<uint32_t>(on.key_lo >> 32) == piece.pack;
}

// Worn pieces as a list of the film's: those the wardrobe knows, the body never; the hair only of the same person.
std::vector<DressPiece> PiecesOf(const WardrobeData& book, const std::vector<wardrobe::Worn>& worn, bool hair) {
  std::vector<DressPiece> dress;
  for (const wardrobe::Worn& on : worn) {
    if ((!hair && HairWorn(on)) || IsBodyCategory(on.category)) continue;
    const WardrobePiece* piece = PieceWornAs(book, on);
    if (!piece && (!hair || !OwnShown(on, false))) continue;
    const DressPiece one = piece ? DressPiece{piece->item, piece->pack}
                                 : DressPiece{on.item, on.keyed ? static_cast<uint32_t>(on.key_lo >> 32) : kDefaultPack};
    if (std::find(dress.begin(), dress.end(), one) == dress.end()) dress.push_back(one);
  }
  return dress;
}

// What of an actor's own look sticks out from under a list: the pieces it has on that are of none of `lists`. Its hair
// stays, and so does what covers it where it has no body under that (without one it would leave a hole).
std::vector<uint32_t> OwnLeftOn(const WardrobeData& book, const std::vector<wardrobe::Worn>& worn, bool body,
                                std::initializer_list<const std::vector<DressPiece>*> lists) {
  std::vector<uint32_t> undress;
  const bool unlisted = std::any_of(lists.begin(), lists.end(), [&](const std::vector<DressPiece>* list) {
    return std::any_of(list->begin(), list->end(), [&](const DressPiece& piece) { return !FindPiece(book, piece); });
  });
  for (const wardrobe::Worn& on : worn) {
    if (HairWorn(on) || IsBodyCategory(on.category)) continue;
    if (std::any_of(lists.begin(), lists.end(), [&](const std::vector<DressPiece>* list) {
          return std::any_of(list->begin(), list->end(), [&](const DressPiece& piece) { return WornAs(on, piece, FindPiece(book, piece)); });
        })) {
      continue;
    }
    if (!OwnShown(on, PieceWornAs(book, on) != nullptr)) continue;   // a part the store has no list for stays
    const bool covering = IsCoveringCategory(on.category) ||
                          std::any_of(on.categories.begin(), on.categories.end(), [](uint32_t c) { return IsCoveringCategory(c); });
    if (covering && (!body || unlisted)) continue;
    if (std::find(undress.begin(), undress.end(), on.item) == undress.end()) undress.push_back(on.item);
  }
  return undress;
}

int PartCategory(const wardrobe::Worn& on) {
  const auto found = g_wardrobe_parts.find(on.category);
  if (found != g_wardrobe_parts.end()) return found->second;
  for (const uint32_t category : on.categories) {
    const auto part = g_wardrobe_parts.find(category);
    if (part != g_wardrobe_parts.end()) return part->second;
  }
  return -1;
}

// A piece worn under another pack than the list's piece of the same item: as the list sees it, that piece is not on
// yet (the wardrobe takes the other pack off before it puts this one on).
bool OtherPackOfListed(const WardrobeData& book, const Item& item, const wardrobe::Worn& on) {
  if (!on.keyed) return false;
  for (const DressPiece& piece : item.dress) {
    const WardrobePiece* found = FindPiece(book, piece);
    const bool same_item = on.item == piece.item || (found && std::find(found->alts.begin(), found->alts.end(), on.item) != found->alts.end());
    if (same_item) return !WornAs(on, piece, found);
  }
  return false;
}

// What the editor is shown of an actor's clothes (Host::WardrobeOf): the film's pieces it wears first, then the pieces
// of its own look.
ui::WardrobeNowPtr DressShown(const Item& item, const Lease& lease) {
  const WardrobeData& book = *g_wardrobe;
  const DressKeep& keep = lease.dressed;
  auto shown = std::make_shared<ui::WardrobeNow>();
  shown->ready = keep.read;
  shown->busy = keep.busy;
  shown->note = keep.note.empty() ? keep.doing : keep.note;
  // The game's own answer, not the key's body: a man of the city (a_m_y_aa_hiphop_casual_mixed_mid_00) has the key
  // body 0 (seen 2026-12-17), so the key's body showed him women's clothes first.
  shown->sex = keep.male == 1 ? Sex::Man : keep.male == 0 ? Sex::Woman : Sex::Any;
  shown->body = keep.body;
  shown->looks = std::max(0, lease.outfits);
  if (!g_lead.worn.empty()) shown->lead = g_lead.name;
  shown->given_up.assign(keep.state.given_up.begin(), keep.state.given_up.end());
  std::sort(shown->given_up.begin(), shown->given_up.end());
  std::vector<bool> used(keep.worn.size(), false);
  for (const DressPiece& piece : item.dress) {
    const WardrobePiece* found = FindPiece(book, piece);
    for (size_t i = 0; i < keep.worn.size(); ++i) {
      if (used[i] || !WornAs(keep.worn[i], piece, found)) continue;
      used[i] = true;
      ui::WornPiece one;
      one.item = piece.item;
      one.pack = piece.pack;
      one.name = found ? PieceName(book, *found) : ItemName(book, piece.item, piece.pack);
      const WardrobeCategory* category = found ? CategoryOf(book, *found) : nullptr;
      one.category = category ? category->index : PartCategory(keep.worn[i]);
      one.listed = true;
      one.hair = HairWorn(keep.worn[i]);
      shown->worn.push_back(std::move(one));
      break;
    }
  }
  for (size_t i = 0; i < keep.worn.size(); ++i) {
    if (used[i]) continue;
    const wardrobe::Worn& on = keep.worn[i];
    const uint32_t key_pack = on.keyed ? static_cast<uint32_t>(on.key_lo >> 32) : 0u;
    const WardrobePiece* found = FindPiece(book, on.item, key_pack);
    if (!found && key_pack != 0) found = FindPiece(book, on.item);
    if (!OwnShown(on, found != nullptr)) continue;
    ui::WornPiece one;
    one.item = on.item;
    one.pack = found ? found->pack : key_pack != 0 ? key_pack : kDefaultPack;
    one.name = found ? PieceName(book, *found) : ItemName(book, on.item, key_pack);
    const WardrobeCategory* category = found ? CategoryOf(book, *found) : nullptr;
    one.category = category ? category->index : PartCategory(on);
    one.own = true;
    one.hair = HairWorn(on);
    shown->worn.push_back(std::move(one));
  }
  return shown;
}

// The editor's copy made again when something changed.
void ShowDress(const Item& item, Lease* lease) {
  DressKeep& keep = lease->dressed;
  if (keep.shown && !keep.fresh && keep.shown->looks == std::max(0, lease->outfits)) return;
  keep.shown = DressShown(item, *lease);
  keep.fresh = false;
}

// The look an actor's ped is to be in, from 1: the film's, or the one tried for its clothes (DressOne) while the film
// still has the look and the clothes that was begun with.
int WishedLook(const Item& item, const Lease& lease) {
  const DressKeep& keep = lease.dressed;
  const bool tries = keep.search.look > 0 && !item.custom && item.outfit == keep.search.own && item.dress == keep.dress_seen;
  return std::min(tries ? keep.search.look : item.outfit, lease.outfits);
}

// The look a ped was told did not go on.
bool LookMissing(const Lease& lease, const looks::Worn& look) {
  if (lease.outfit_told <= 0 || lease.dressed.redressing) return false;
  return !lease.outfit_taken || (look.failed && !look.donor && look.index == lease.outfit_told - 1);
}
// Clothes went on over it, which a whole look takes off again.
bool DressedOver(const Lease& lease) {
  const DressKeep& keep = lease.dressed;
  return keep.look == lease.outfit_told && (!keep.state.applied.empty() || !keep.state.removed.empty());
}
// ... and is told again (KeepOutfits). Not while a video's pictures are taken: nobody changes in the middle of one.
bool LookComesAgain(const Lease& lease, const looks::Worn& look) {
  if (g_exporting.load() && !g_video_waits.load()) return false;
  const double told_for = static_cast<double>(GetTickCount64() - lease.outfit_told_at) / 1000.0;
  const OutfitSearch& search = lease.dressed.search;
  if (search.look > 0 && told_for >= kTriedLookFor) return false;   // one of several: the next is tried
  return LookAskedAgain(LookMissing(lease, look), DressedOver(lease), told_for);
}

// On the script thread: one step of putting the film's lists on an actor's ped. One job of the wardrobe's at a time,
// each piece asked for a few times at most; a ped whose look will not go on whole is made anew (into `remade`).
void DressOne(int item_id, Lease* lease, ULONGLONG now, std::vector<int>* remade) {
  DressKeep& keep = lease->dressed;
  const Item* item = ActorItem(item_id);
  if (!item) return;
  const WardrobeData& book = *g_wardrobe;
  const std::string name = item->name;
  const auto doing = [&](const std::string& text, bool busy) {
    if (keep.doing == text && keep.busy == busy) return;
    keep.doing = text;
    keep.busy = busy;
    keep.fresh = true;
  };
  const auto remake = [&](const std::string& why) {
    if (g_dress_remakes[item_id] >= kMostRemakes) {
      keep.gave_up = true;
      keep.note = Sentence(name + "'s clothes could not be put on: " + why);
      doing(std::string(), false);
      log::Line("dress: actor %d's clothes are given up: %s", item_id, why.c_str());
      return;
    }
    ++g_dress_remakes[item_id];
    log::Line("dress: actor %d is made again: %s", item_id, why.c_str());
    remade->push_back(item_id);
  };
  if (!item->custom && item->undress.empty() && item->dress != keep.dress_seen) {
    const int was = item->outfit;
    const int under = OutfitUnder(book, item->kit, was, keep.dress_seen, item->dress);
    if (under != was) {
      const std::string kit = item->kit;
      const std::vector<DressPiece> dress = item->dress;
      g_doc->AmendItem(item_id, [&](Item* one) {
        if (!one->custom && one->kit == kit && one->dress == dress && one->outfit == was) one->outfit = under;
      });
      log::Line("dress: actor %d: look %d was the last recording's clothes: these go on over look %d", item_id, was - 1, under - 1);
      item = ActorItem(item_id);
      if (!item) return;
    }
  }
  SeeLists(*item, &keep);
  if (keep.gave_up) return;
  actors::Actor actor;
  if (lease->dead || !actors::Find(lease->actor, &actor) || !actor.there) {
    doing(Sentence(name + " is not in the game now"), false);
    return;
  }
  if (keep.seen_at == 0) {
    keep.seen_at = now;
    keep.serial = wardrobe::Of(actor.ped).serial;
    keep.fresh = true;
  }
  if (g_bring.first == item_id) {
    const DressPiece piece = g_bring.second;
    g_bring = {0, {}};
    if (const WardrobePiece* found = FindPiece(book, piece)) wardrobe::Bring(actor.ped, AskOf(book, piece, *found, keep.body));
  }
  // A job under way: its outcome first.
  if (keep.job != DressKeep::Job::None) {
    const wardrobe::JobNow job = wardrobe::Of(actor.ped);
    if (job.busy) return;
    if (job.serial == keep.serial) {
      if (now - keep.job_at < kJobLostMs) return;
      log::Line("dress: actor %d: the wardrobe said nothing of its job in %llu s; it is asked again", item_id,
                static_cast<unsigned long long>((now - keep.job_at) / 1000));
      keep.job = DressKeep::Job::None;
    } else {
      keep.serial = job.serial;
      TookJob(item_id, job, &keep);
      item = ActorItem(item_id);   // the game may have taken a listed piece off the film's list
      if (!item) return;
      keep.done = false;
      keep.dress_seen = item->dress;
    }
  }
  // While a video's pictures are taken nobody who was there before them changes, dressed whole or not.
  if (const ULONGLONG from = g_pictures_from.load(); from && keep.seen_at < from) return;
  // Pieces given up a while ago are asked for again (a few times): the game may take them now. The first time as soon as
  // the place is loaded, which is what most of them were given up for. Not while a video is made, which asks for them once
  // itself before its pictures (WaitForDressed): one began in the model's own trousers, and the film's came on in its
  // fourth picture (seen 2026-12-24). Nor between the pictures a still is made of.
  const bool may_retry = keep.retry_at != 0 && keep.job == DressKeep::Job::None && !g_exporting.load() &&
                         (!g_still_running.load() || g_export_settles.load());
  const bool loaded_now = keep.done && keep.retries == 0 && !keep.not_loaded.empty() && PlaceCalmFor() >= kPlaceCalm;
  if (may_retry && (now >= keep.retry_at || loaded_now)) {
    if (keep.retries < kMostDressRetries) {
      ++keep.retries;
      log::Line("dress: actor %d: %zu pieces given up are asked for again (%d)", item_id, keep.state.given_up.size(), keep.retries);
      RetryGivenUp(&keep);
    } else {
      keep.retry_at = 0;
    }
  }
  // Its look first: the pieces go on over it, and a look put on whole takes them all off.
  const bool has_looks = looks::Ready(nullptr);
  int wish = 0;
  if (has_looks) {
    if (lease->outfits < 0 || (item->outfit == 0 && lease->outfits > 0 && !lease->outfit_kept)) {
      doing(Sentence("Waiting for " + name + "'s look"), true);
      return;
    }
    const looks::Worn look = looks::Of(actor.ped);
    wish = WishedLook(*item, *lease);
    if (wish != lease->outfit_told || look.busy || LookComesAgain(*lease, look)) {
      doing(Sentence("Putting " + name + "'s look on"), true);
      return;
    }
    if (keep.redressing) {
      keep.redressing = false;
      if (look.failed) {
        log::Line("dress: actor %d's look did not go on whole (%d): %s", item_id, keep.redress_fails + 1, look.note.c_str());
        if (++keep.redress_fails >= kMostRedressFails) {
          remake("its look would not go on again");
          return;
        }
        // Its pieces are still on as they were: the piece that came off the list is still worn and known as the
        // film's, so the next step asks for the look again (a look the game dropped once went on at the next ask).
        keep.state = keep.before_redress;
      } else {
        keep.restore_look = false;
        keep.redress_fails = 0;
      }
      keep.wait_until = now + kDressAfterLookMs;
    }
    if (keep.look != lease->outfit_told) {
      if (keep.look >= 0) log::Line("dress: actor %d is in look %d now: its pieces go on again", item_id, lease->outfit_told);
      keep.look = lease->outfit_told;
      ResetDress(&keep);
      keep.wait_until = now + kDressAfterLookMs;
    }
  }
  if (now < keep.seen_at + kDressAfterMs || now < keep.wait_until) {
    doing(Sentence("Getting " + name + " ready"), true);
    return;
  }
  if (keep.done && now < keep.read_at) return;
  std::vector<wardrobe::Worn> worn;
  std::string why;
  // A ped just made reads nothing, or nothing yet, for a moment (Kerosene: wait until it wears pieces).
  if (!wardrobe::Read(actor.ped, &worn, &why) || worn.empty()) {
    doing(Sentence("Reading what " + name + " wears"), true);
    return;
  }
  const bool same = keep.read && worn.size() == keep.worn.size() &&
                    std::equal(worn.begin(), worn.end(), keep.worn.begin(),
                               [](const wardrobe::Worn& a, const wardrobe::Worn& b) {
                                 return a.item == b.item && a.category == b.category && a.key_lo == b.key_lo;
                               });
  keep.body = keep.body || HasBodyLayers(wardrobe::CategoriesOf(worn)) || IsLead(lease->kit);
  if (keep.gender < 0) {
    keep.gender = wardrobe::Gender(actor.ped);
    if (keep.gender >= 0) keep.fresh = true;
  }
  if (keep.male < 0) {
    keep.male = game::Male(actor.ped);
    if (keep.male >= 0) keep.fresh = true;
  }
  if (!same) keep.fresh = true;
  keep.worn = std::move(worn);
  keep.read = true;
  std::vector<uint32_t> on_now;
  for (const wardrobe::Worn& one : keep.worn) on_now.push_back(one.item);
  const bool unlisted = !item->custom && UnlistedClothes(book, item->dress);
  // Once for a recording: `undress` is what came off for it. A look the person chooses later takes the list away.
  // Never in a video's pictures, where a ped may be made too.
  const auto none_has = g_no_look_has.find(item_id);
  const bool tried_all = none_has != g_no_look_has.end() && none_has->second == item->dress;
  if (unlisted && has_looks && lease->outfits > 0 && item->outfit > 0 && item->undress.empty() && !tried_all && !keep.search.over &&
      g_pictures_from.load() == 0) {
    std::vector<int> outfits = UnlistedOutfits(lease->kit);
    outfits.erase(std::remove_if(outfits.begin(), outfits.end(), [&](int one) { return one > lease->outfits; }), outfits.end());
    const int was = item->outfit;
    const int next = NextOutfit(book, on_now, item->dress, outfits, keep.search.look > 0 ? keep.search.look : was, &keep.search);
    if (!keep.search.over) {
      doing(Sentence("Putting " + name + "'s look on"), true);
      log::Line("dress: actor %d: the wardrobe lists none of the clothes the recording saw: look %d is tried for them", item_id, next - 1);
      return;   // KeepOutfits puts it on
    }
    if (keep.search.on > 0) {
      log::Line("dress: actor %d wears what the recording saw as look %d: %zu of %zu pieces", item_id, next - 1, keep.search.on,
                item->dress.size());
    } else {
      g_no_look_has[item_id] = item->dress;
      log::Line("dress: actor %d: the wardrobe lists none of the clothes the recording saw, and none of %zu looks tried has them: "
                "look %d stays on whole", item_id, outfits.size(), next - 1);
    }
    if (next != was) {
      const std::string kit = item->kit;
      const std::vector<DressPiece> dress = item->dress;
      g_doc->AmendItem(item_id, [&](Item* one) {
        if (!one->custom && one->kit == kit && one->dress == dress && one->outfit == was) one->outfit = next;
      });
    }
    if (next != was || next != lease->outfit_told) {
      doing(Sentence("Putting " + name + "'s look on"), true);
      return;   // KeepOutfits puts it on
    }
  }
  // Clothes that cannot go on leave the look under them as it is.
  if (!keep.done && !item->custom && !item->dress.empty() && item->undress.empty() && keep.state.applied.empty() && keep.state.removed.empty() &&
      (!unlisted || InClothes(book, on_now, item->dress))) {
    const std::vector<uint32_t> undress = OwnLeftOn(book, keep.worn, keep.body, {&item->dress});
    if (!undress.empty()) {
      log::Line("dress: actor %d wears what the recording saw: %zu pieces, %zu of the look under them come off", item_id, item->dress.size(),
                undress.size());
      const std::string kit = item->kit;
      const std::vector<DressPiece> dress = item->dress;
      g_doc->AmendItem(item_id, [&](Item* one) {
        if (!one->custom && one->kit == kit && one->dress == dress && one->undress.empty()) one->undress = undress;
      });
      return;   // the next step goes by it
    }
  }
  // Worn as the step sees it: an item that would not come off is left out, so it is not asked again.
  // One worn under another pack than the list's piece of its item is left out too: the list's piece is not on yet.
  std::vector<uint32_t> items;
  for (const wardrobe::Worn& one : keep.worn) {
    const uint32_t on = one.item;
    const bool listed = std::any_of(item->dress.begin(), item->dress.end(), [&](const DressPiece& piece) { return piece.item == on; });
    if (OtherPackOfListed(book, *item, one)) continue;
    if (keep.stuck.count(on) == 0 || listed) items.push_back(on);
  }
  // A listed piece seen on for a while: its asks start again from none. A piece is given up as never showing only when
  // it was asked for again and again without staying on in between (one the game keeps dropping is still given up).
  for (const DressPiece& piece : item->dress) {
    const WardrobePiece* found = FindPiece(book, piece);
    const uint64_t key = PieceKey(piece.item, piece.pack);
    const bool on = std::any_of(keep.worn.begin(), keep.worn.end(), [&](const wardrobe::Worn& one) { return WornAs(one, piece, found); });
    if (!on) {
      keep.on_since.erase(key);
      continue;
    }
    const auto since = keep.on_since.emplace(key, now).first;
    if (now - since->second >= kDressStaysOnMs) keep.tries.erase(key);
  }
  keep.state.body = keep.body;
  // This model loses its jeans and head when rebuilding the collection after a hoodie goes on.
  // Its individual wear operations already succeeded. Preserve them and the untouched base layers.
  if (keep.avoid_bake || lease->kit == "cs_boobie_driver") keep.state.covering_since_bake = false;
  DressStep step = NextDressStep(book, items, item->dress, item->undress, keep.state);
  if (keep.restore_look) step.kind = DressStep::Kind::Redress;
  switch (step.kind) {
    case DressStep::Kind::Done: {
      if (!keep.done) {
        log::Line("dress: actor %d is dressed: %zu pieces on its look, %zu of it off, %zu given up", item_id, keep.state.applied.size(),
                  keep.state.removed.size(), keep.state.given_up.size());
      }
      keep.done = true;
      keep.read_at = now + kDressReadEveryMs;
      g_dress_remakes.erase(item_id);
      doing(std::string(), false);
      break;
    }
    case DressStep::Kind::Redress: {
      if (!has_looks || lease->outfits <= 0) {
        remake("a piece came off its list, and its model has no look to put on whole");
        return;
      }
      const int index = std::clamp(wish, 1, lease->outfits) - 1;
      std::string error;
      if (!looks::Wear(actor.ped, index, 0, &error)) {
        log::Line("dress: actor %d's look %d could not be asked for: %s", item_id, index + 1, error.c_str());
        if (++keep.redress_fails >= kMostRedressFails) remake("its look would not go on again");
        return;
      }
      log::Line("dress: actor %d's look %d goes on whole again (a piece came off its list or one of the look is wanted back)",
                item_id, index + 1);
      keep.before_redress = keep.state;
      ResetDress(&keep);
      keep.redressing = true;
      doing(Sentence("Putting " + name + "'s look on again"), true);
      break;
    }
    case DressStep::Kind::TakeOff: {
      const std::string item_name = ItemName(book, step.item);
      std::string error;
      if (!wardrobe::Remove(actor.ped, step.item, &error)) {
        keep.state.alone.erase(PieceKey(step.piece.item, step.piece.pack));   // by the whole look then
        log::Line("dress: actor %d: %s (%08X) could not be asked off: %s", item_id, item_name.c_str(), step.item, error.c_str());
        break;
      }
      keep.job = DressKeep::Job::TakeOff;
      keep.piece = step.piece;
      keep.item = step.item;
      keep.job_at = now;
      doing(Sentence("Taking " + item_name + " off " + name), true);
      break;
    }
    case DressStep::Kind::Remove: {
      const std::string item_name = ItemName(book, step.item);
      if (++keep.removes[step.item] > kMostRemoves) {
        keep.stuck.insert(step.item);
        keep.note = Sentence(item_name + " would not come off " + name);
        keep.fresh = true;
        log::Line("dress: actor %d: %s (%08X) is left on: it would not come off", item_id, item_name.c_str(), step.item);
        break;
      }
      std::string error;
      if (!wardrobe::Remove(actor.ped, step.item, &error)) {
        log::Line("dress: actor %d: %s (%08X) could not be asked off: %s", item_id, item_name.c_str(), step.item, error.c_str());
        break;
      }
      keep.job = DressKeep::Job::Remove;
      keep.item = step.item;
      keep.job_at = now;
      doing(Sentence("Taking " + item_name + " off " + name), true);
      break;
    }
    case DressStep::Kind::Wear: {
      const uint64_t key = PieceKey(step.piece.item, step.piece.pack);
      const WardrobePiece* found = FindPiece(book, step.piece);
      const std::string piece_name = found ? PieceName(book, *found) : ItemName(book, step.piece.item, step.piece.pack);
      if (!found) {
        keep.state.given_up.insert(key);
        keep.note = Sentence("The wardrobe has no " + piece_name);
        keep.fresh = true;
        log::Line("dress: actor %d: %s (%08X:%08X) is given up: the wardrobe does not list it", item_id, piece_name.c_str(),
                  step.piece.item, step.piece.pack);
        break;
      }
      if (++keep.tries[key] > kMostWears) {
        GiveUpPiece(&keep, key);
        keep.note = Sentence(piece_name + " never showed on " + name);
        log::Line("dress: actor %d: %s (%08X:%08X) is given up: it never showed", item_id, piece_name.c_str(), step.piece.item,
                  step.piece.pack);
        break;
      }
      wardrobe::PieceAsk ask = AskOf(book, step.piece, *found, keep.body);
      // The others of the list load while this one goes on.
      if (!keep.brought) {
        keep.brought = true;
        for (const DressPiece& other : item->dress) {
          if (other == step.piece) continue;
          if (const WardrobePiece* one = FindPiece(book, other)) wardrobe::Bring(actor.ped, AskOf(book, other, *one, keep.body));
        }
      }
      ask.afresh = keep.afresh.erase(key) > 0;
      std::string error;
      if (!wardrobe::Wear(actor.ped, ask, &error)) {
        const int fails = ++keep.fails[key];
        log::Line("dress: actor %d: %s (%08X:%08X) could not be asked for (%d): %s", item_id, piece_name.c_str(), step.piece.item,
                  step.piece.pack, fails, error.c_str());
        if (fails >= kMostFailedWears) {
          GiveUpPiece(&keep, key);
          keep.note = Sentence("The game would not put " + piece_name + " on " + name + ": " + error);
        }
        break;
      }
      keep.job = DressKeep::Job::Wear;
      keep.piece = step.piece;
      keep.job_at = now;
      doing(Sentence("Putting " + piece_name + " on " + name), true);
      break;
    }
    case DressStep::Kind::Bake: {
      std::string error;
      if (!wardrobe::Bake(actor.ped, &error)) {
        keep.state.covering_since_bake = false;
        log::Line("dress: actor %d's look could not be asked to be built again: %s", item_id, error.c_str());
        break;
      }
      keep.job = DressKeep::Job::Bake;
      keep.job_at = now;
      doing(Sentence("Fitting " + name + "'s clothes"), true);
      break;
    }
  }
}

// On the script thread, while the film has a C Actor: what the character the person plays wears, read now and then.
void ReadLead(ULONGLONG now) {
  if (now < g_lead.read_at) return;
  g_lead.read_at = now + kLeadReadEveryMs;
  const bool any = g_doc && std::any_of(g_doc->shot().items.begin(), g_doc->shot().items.end(),
                                        [](const Item& item) { return item.kind == ItemKind::Actor && item.custom; });
  if (!any) return;
  const natives::Entity player = game::Player();
  std::vector<wardrobe::Worn> worn;
  if (!player.valid() || !wardrobe::Read(player, &worn, nullptr)) return;
  const uint64_t model = game::ModelOf(player);
  static const uint64_t kLucia = ModelKey("player_story000_00");
  static const uint64_t kJason = ModelKey("player_story000_01");
  const std::string name = model == kLucia ? "Lucia" : model == kJason ? "Jason" : "the character";
  if (name != g_lead.name) {
    for (auto& entry : g_leases) entry.second.dressed.fresh = true;   // the store's button names it
  }
  g_lead.name = name;
  g_lead.male = game::Male(player);
  g_lead.worn = std::move(worn);
}

// On the script thread, after KeepOutfits: each C Actor's ped wears the film's lists over its look (core/dress.h).
void KeepWardrobe() {
  if (!g_wardrobe || !wardrobe::Ready(nullptr)) return;
  const ULONGLONG now = GetTickCount64();
  ReadLead(now);
  for (auto dressed = g_dressed.begin(); dressed != g_dressed.end();) {
    const auto lease = g_leases.find(dressed->first);
    actors::Actor actor;
    const bool same = lease != g_leases.end() && actors::Find(lease->second.actor, &actor) && actor.there && actor.ped == dressed->second;
    if (same) {
      ++dressed;
      continue;
    }
    wardrobe::Forget(dressed->second);
    dressed = g_dressed.erase(dressed);
  }
  std::vector<int> remade;
  for (auto& [item_id, lease] : g_leases) {
    const Item* item = ActorItem(item_id);
    if (!item || !Dresses(*item, lease.dressed)) continue;
    DressOne(item_id, &lease, now, &remade);
    if (const Item* after = ActorItem(item_id)) ShowDress(*after, &lease);
    actors::Actor actor;
    if (actors::Find(lease.actor, &actor) && actor.there) g_dressed[item_id] = actor.ped;
  }
  for (const int item_id : remade) {
    const auto lease = g_leases.find(item_id);
    if (lease == g_leases.end()) continue;
    actors::Actor actor;
    if (actors::Find(lease->second.actor, &actor)) wardrobe::Forget(actor.ped);
    actors::Remove(lease->second.actor);
    g_dressed.erase(item_id);
    g_leases.erase(lease);
  }
}

// What the editor is shown of the actor `item_id`'s clothes (Host::WardrobeOf); with g_mutex held.
ui::WardrobeNowPtr WardrobeOfLocked(int item_id) {
  const Item* item = ActorItem(item_id);
  if (!item || !item->custom || !g_wardrobe) return nullptr;
  const auto lease = g_leases.find(item_id);
  if (lease != g_leases.end() && lease->second.dressed.shown) return lease->second.dressed.shown;
  auto shown = std::make_shared<ui::WardrobeNow>();
  std::string why;
  if (!wardrobe::Ready(&why)) {
    shown->note = Sentence("The game's wardrobe cannot be reached: " + why);
  } else if (!fly::Get().flying) {
    shown->note = "Clothes go on while the director's camera is on.";
  } else if (lease == g_leases.end()) {
    shown->note = Sentence(item->name + "'s person is on its way");
  } else {
    shown->note = Sentence("Getting " + item->name + " ready");
    shown->busy = true;
  }
  if (lease != g_leases.end()) shown->looks = std::max(0, lease->second.outfits);
  return shown;
}

// The film's C Actor `item`, or null with why.
const Item* CustomActorItem(int item, std::string* error) {
  const Item* found = ActorItem(item);
  if (!found) {
    *error = "the film has no actor " + std::to_string(item);
    return nullptr;
  }
  if (!found->custom) {
    *error = found->name + " is not a C Actor (dress " + std::to_string(item) + " custom on makes it one)";
    return nullptr;
  }
  if (!g_wardrobe) {
    *error = "the plugin carries no wardrobe";
    return nullptr;
  }
  return found;
}

// The actor `item_id`'s list made what the character wears now (Host::DressLikeLead), one undo step: the character's
// pieces the wardrobe knows go on (its hair and body stay the actor's own person's), and the pieces of the actor's
// own look that the copy does not wear come off (covering ones only over a body: without one they would leave a
// hole). With g_mutex held.
bool DressLikeLeadLocked(int item_id, std::string* error) {
  const Item* found = CustomActorItem(item_id, error);
  if (!found) return false;
  if (g_lead.worn.empty()) {
    *error = "What the character wears has not been read yet";
    return false;
  }
  const WardrobeData& book = *g_wardrobe;
  const std::string name = found->name;
  const std::string lead = g_lead.name;
  const std::vector<DressPiece> dress = PiecesOf(book, g_lead.worn, false);
  if (dress.empty()) {
    *error = "The wardrobe knows none of what " + lead + " wears";
    return false;
  }
  std::vector<uint32_t> undress;
  const auto lease = g_leases.find(item_id);
  if (lease != g_leases.end()) {
    DressKeep& keep = lease->second.dressed;
    undress = OwnLeftOn(book, keep.worn, keep.body, {&found->dress, &dress});
    if (g_lead.male >= 0 && keep.male >= 0 && g_lead.male != keep.male) {
      keep.note = Sentence(lead + "'s clothes are made for a " + (g_lead.male == 1 ? "man" : "woman") + ": some may not go on " + name);
      keep.fresh = true;
    }
  }
  if (Item* edit = g_doc->EditItem(item_id, "Dress " + name + " like " + lead)) {
    edit->dress = dress;
    edit->undress = undress;
  }
  g_doc->EndGesture();
  log::Line("dress: actor %d is dressed like %s: %zu pieces on, %zu of its own look off", item_id, lead.c_str(), dress.size(),
            undress.size());
  return true;
}

// --- the store a C Actor is dressed in ------------------------------------------------------------------

// An actor's ped back from the store onto where the film has it at the playhead, now rather than at the next KeepCast:
// a take started from the store (no KeepCast runs while it is recorded) and a film held in the middle of a walk
// (KeepCast leaves a walking actor where the game has it) would leave it at the store. With g_mutex held.
void BackFromStoreLocked(int item_id) {
  const auto lease = g_leases.find(item_id);
  if (lease == g_leases.end()) return;
  Lease& held = lease->second;
  held.at_store = false;
  const Item* item = ActorItem(item_id);
  if (!item || !item->marked) return;
  const Standing stands = StandingOf(*item);
  actors::Move(held.actor, stands.place, stands.heading);
  std::memcpy(held.mark, stands.place, sizeof(held.mark));
  held.heading = stands.heading;
  held.placed = true;
  held.loose = false;
  held.landing = false;
  held.act_told = false;
}

// The actor at the store, or on its way there, goes back to the set: its ped onto its mark, the camera (with
// `camera`) where it was before the trip. `why`, when it was not asked for. With g_mutex held.
void StoreBackLocked(const std::string& why, bool camera) {
  if (g_store.item == 0) return;
  BackFromStoreLocked(g_store.item);
  if (camera && g_store.back_kept && fly::Get().flying) fly::Place(g_store.back_position, g_store.back_angles, g_store.back_fov);
  if (g_store.back_looking && g_doc) g_doc->SetLookingThrough(true);
  log::Line("store: actor %d is back on the set%s%s", g_store.item, why.empty() ? "" : ": ", why.c_str());
  const Item* item = ActorItem(g_store.item);
  StoreTrip after;
  if (!why.empty()) after.note = Sentence((item ? item->name : std::string("The actor")) + " is back on the set: " + why);
  g_store = after;
}

// On the script thread, before KeepCast: the store's floor found under the actor's place in it, the camera to it, and
// what the actor played on the set stopped there. The trip ends when the film plays or a video is made; a still is
// taken of the store as the camera sees it, the actor in it.
void KeepStore() {
  if (g_store.item == 0) return;
  const Item* item = ActorItem(g_store.item);
  if (!item || !item->custom) {
    StoreBackLocked("it is no C Actor of the film's now", true);
    return;
  }
  if (g_doc->playing() || g_exporting.load(std::memory_order_acquire)) {
    StoreBackLocked(g_doc->playing() ? "the film plays" : "a video is made", true);
    return;
  }
  const ULONGLONG now = GetTickCount64();
  const auto lease = g_leases.find(g_store.item);
  actors::Actor actor;
  const bool there = lease != g_leases.end() && actors::Find(lease->second.actor, &actor) && actor.there;
  if (!g_store.floor_known) {
    ++g_store.ticks;
    if (g_store.ticks % 10 == 1) game::LoadCollisionAt(kStoreFeet);
    const float from[3] = {kStoreFeet[0], kStoreFeet[1] + kStoreFloorAbove, kStoreFeet[2]};
    const float to[3] = {kStoreFeet[0], kStoreFeet[1] - kStoreFloorBelow, kStoreFeet[2]};
    float hit[3] = {};
    if (game::Probe(from, to, hit, there ? actor.ped : natives::Entity{}, game::kProbeStanding)) {
      g_store.floor_known = true;
      g_store.feet[0] = kStoreFeet[0];
      g_store.feet[1] = hit[1];
      g_store.feet[2] = kStoreFeet[2];
      g_store.heading = kStoreHeading;
      const DressCamera view = DressCameraFor(g_store.feet, g_store.heading, DressView::Body, kStoreCameraSide, g_dress_across);
      if (fly::Get().flying) fly::Place(view.position, view.angles, view.fov);
      g_store.note = Sentence(item->name + " is at " + kStoreName);
      log::Line("store: actor %d is at %s, its floor at %.2f (%llu ticks)", g_store.item, kStoreName, hit[1],
                static_cast<unsigned long long>(g_store.ticks));
    } else if (now - g_store.since > kStoreGivesUpMs) {
      StoreBackLocked(std::string("no floor was found in ") + kStoreName, true);
    }
    return;
  }
  // There: what it played on the set ends, and it stands to be dressed.
  if (!g_store.stopped && there && lease->second.at_store) {
    scenes::Stop(actor.ped);
    g_store.stopped = true;
  }
}

// Takes the actor `item_id` to the store (Host::GoToStore), or (go false) back to the set. With g_mutex held.
bool GoToStoreLocked(int item_id, bool go, std::string* error) {
  if (!go) {
    if (g_store.item != 0) StoreBackLocked(std::string(), true);
    return true;
  }
  const Item* item = ActorItem(item_id);
  if (!item) {
    *error = "The film has no actor " + std::to_string(item_id);
    return false;
  }
  if (!item->custom) {
    *error = "Only a C Actor is dressed in the store";
    return false;
  }
  if (!fly::Get().flying) {
    *error = "Turn the director's camera on to go to the store";
    return false;
  }
  if (g_taking) {
    *error = "Not while a take is recorded";
    return false;
  }
  if (g_doc->playing()) {
    *error = "Stop the film to go to the store";
    return false;
  }
  if (g_exporting.load(std::memory_order_acquire) || g_still_running.load(std::memory_order_acquire)) {
    *error = "Not while a still or a video is made";
    return false;
  }
  const auto lease = g_leases.find(item_id);
  actors::Actor actor;
  if (lease == g_leases.end() || !actors::Find(lease->second.actor, &actor) || !actor.there) {
    *error = item->name + " has no person in the game yet";
    return false;
  }
  const Lease& held = lease->second;
  if (held.ride != Lease::Ride::None || held.put_away) {
    *error = item->name + " sits in a vehicle at the playhead";
    return false;
  }
  if (held.perched) {
    *error = item->name + " is on a vehicle: take it off the vehicle first (Actor page, On a vehicle)";
    return false;
  }
  if (held.dead) {
    *error = item->name + " lies dead at the playhead";
    return false;
  }
  if (held.aiming() || !held.act.empty()) {
    *error = item->name + " is in an aim or an act at the playhead";
    return false;
  }
  if (g_store.item == item_id) return true;
  if (g_store.item != 0) {
    // Another is there: it goes back to the set and this one comes; the camera goes back, later, to where it was
    // before the first.
    BackFromStoreLocked(g_store.item);
    log::Line("store: actor %d goes back to the set, actor %d comes", g_store.item, item_id);
  } else {
    const fly::State before = fly::Get();
    g_store = StoreTrip{};
    g_store.back_kept = true;
    std::memcpy(g_store.back_position, before.position, sizeof(g_store.back_position));
    g_store.back_angles[0] = before.yaw;
    g_store.back_angles[1] = before.pitch;
    g_store.back_angles[2] = before.roll;
    g_store.back_fov = before.fov;
    g_store.back_looking = g_doc->looking_through();
  }
  g_store.item = item_id;
  g_store.since = GetTickCount64();
  g_store.ticks = 0;
  g_store.stopped = false;
  g_store.note = Sentence(item->name + " goes to " + kStoreName);
  // The person looks at it now, near the camera: pieces given up on the set are asked for again.
  lease->second.dressed.retries = 0;
  RetryGivenUp(&lease->second.dressed);
  g_doc->SetLookingThrough(false);
  // The camera goes first: the store's ground streams in around it, and the floor is found under it (KeepStore).
  const DressCamera view = DressCameraFor(g_store.floor_known ? g_store.feet : kStoreFeet, g_store.heading, DressView::Body,
                                         kStoreCameraSide, g_dress_across);
  fly::Place(view.position, view.angles, view.fov);
  log::Line("store: actor %d goes to %s", item_id, kStoreName);
  return true;
}

ui::StoreNow StoreStateLocked() {
  ui::StoreNow now;
  now.can = g_wardrobe != nullptr && script_tick::Get().hooked;
  now.at_store = g_store.item != 0 && g_store.floor_known;
  now.going = g_store.item != 0 && !g_store.floor_known;
  now.item = g_store.item;
  now.name = kStoreName;
  now.note = g_store.note;
  return now;
}

// The camera to a part of the actor `item_id` (Host::FrameDress), where its ped stands now. With g_mutex held.
bool FrameDressLocked(int item_id, DressView view, float across) {
  if (!fly::Get().flying) return false;
  g_dress_across = across;
  // On its way to the store the camera is there already, for the store's ground to stream in (KeepStore).
  if (g_store.item == item_id && !g_store.floor_known) return false;
  const auto lease = g_leases.find(item_id);
  actors::Actor actor;
  if (lease == g_leases.end() || !actors::Find(lease->second.actor, &actor) || !actor.there) return false;
  // The free camera is moved: the film's camera is no longer looked through (a key made now would be the store's).
  if (g_doc->looking_through()) g_doc->SetLookingThrough(false);
  const bool stored = lease->second.at_store && g_store.item == item_id && g_store.floor_known;
  const float* feet = stored ? g_store.feet : actor.position;
  const float heading = stored ? g_store.heading : lease->second.placed ? lease->second.heading : actor.heading;
  const DressCamera camera = DressCameraFor(feet, heading, view, stored ? kStoreCameraSide : 0.25f, across);
  fly::Place(camera.position, camera.angles, camera.fov);
  return true;
}

PlanSource RigSourceLocked(int fps) {
  PlanSource source;
  source.fps = std::max(1, fps);
  const std::shared_ptr<const DriveTracks> tracks = g_doc ? g_drive_bakery.Get(*g_doc, g_drive_world) : nullptr;
  source.vehicle_at = [tracks](int item_id, double time, Placement* out) -> bool {
    if (!tracks || !out) return false;
    const auto track = TrackOf(*tracks, item_id);
    if (!track || track->poses.empty()) return false;
    const VehiclePose pose = TrackAt(*track, time);
    out->position[0] = pose.position[0];
    out->position[1] = pose.position[1] - kVehicleRest;
    out->position[2] = pose.position[2];
    out->heading = pose.heading;
    return true;
  };
  source.plan_for = [](const Item& actor) { return PlanNow(actor); };
  source.unmarked = [](int item_id, Placement* out) -> bool {
    if (!out) return false;
    const auto lease = g_leases.find(item_id);
    if (lease != g_leases.end()) {
      actors::Actor actor;
      if (actors::Find(lease->second.actor, &actor) && actor.there) {
        for (int i = 0; i < 3; ++i) out->position[i] = actor.position[i];
        out->heading = actor.heading;
        return true;
      }
    }
    const auto parked = g_parked.find(item_id);
    if (parked != g_parked.end()) {
      vehicles::Vehicle car;
      if (vehicles::Find(parked->second.vehicle, &car) && car.there) {
        out->position[0] = car.position[0];
        out->position[1] = car.position[1] - car.lift;
        out->position[2] = car.position[2];
        out->heading = car.heading;
        return true;
      }
    }
    return false;
  };
  return source;
}

bool SampleCameraLocked(const Shot& shot, const Item* camera, double time, int fps, FlyPose* pose, float* fov) {
  if (!camera || !pose || !fov) return false;
  if (!IsPlayerView(*camera) && RigsSubject(*camera)) {
    CameraView view;
    const SubjectPlan plan = PlanOf(shot, camera->subject, RigSourceLocked(fps));
    if (!CameraViewAt(*camera, time, fps, plan, &view)) return false;
    *pose = PoseOf(view);
    *fov = view.fov;
    return true;
  }
  return g_path.Sample(static_cast<float>(time / std::max(1, fps)), pose, fov);
}

void StreamAroundLocked(const float point[3]);
const std::string& OwnHost();

class GtaHost : public ui::Host {
 public:
  std::string Version() const override { return kPluginVersion; }
  std::string RunsIn() const override { return OwnHost(); }
  bool Has(Knob knob) const override {
    switch (knob) {
      case Knob::CameraFov: {
        const fly::State state = fly::Get();
        return state.flying && state.fov > 0;
      }
      case Knob::CameraRoll:
        return fly::Get().flying;
      case Knob::FlySpeed:
        return true;
      case Knob::WorldSpeed:
      case Knob::WorldFrozen:
      case Knob::WorldOwnSoldier:
      case Knob::WorldHour:
      case Knob::WorldClock:
      case Knob::WorldWeather:
      case Knob::WorldWetness:
      case Knob::WorldSoldiers:
      case Knob::WorldParked:
        return script_tick::Get().hooked;
      case Knob::LookDof:
      case Knob::LookDofFocus:
      case Knob::LookDofBlur:
        // The lens is the script camera's: there is one while the camera is flown.
        return fly::Get().flying;
      case Knob::LookBrightness:
      case Knob::LookSharpness:
      case Knob::LookFade:
      case Knob::LookExposureShift:
      case Knob::LookVignette:
      case Knob::LookVignetteAmount:
      case Knob::LookGrain:
      case Knob::LookGrainAmount:
      case Knob::LookGrainSize:
      case Knob::LookGrainSaturation:
      case Knob::LookGrainHue:
      case Knob::LookGrainMoving:
      case Knob::LookGrainSoft:
      case Knob::LookContrast:
      case Knob::LookSaturation:
      case Knob::LookTemperature:
      case Knob::LookShadowTint:
      case Knob::LookHighlightTint:
      case Knob::LookMatte:
      case Knob::LookHalation:
      case Knob::LookChromatic:
      case Knob::LookFisheye:
      case Knob::LookFlare:
      case Knob::LookStreak:
      case Knob::LookLut:
        // The grade is the editor's own pass over the game's frames (core/grade.h, KeepGrade): the
        // director's picture has it, the game played without its camera has not.
        return fly::Get().flying;
      default:
        // The rest of the Look page and of the World page change nothing in this game yet.
        return false;
    }
  }

  float Get(Knob knob) const override {
    switch (knob) {
      case Knob::CameraFov: return fly::Get().fov;
      case Knob::CameraRoll: return Degrees(fly::Get().roll);
      case Knob::FlySpeed: return fly::Get().speed;
      case Knob::WorldSpeed: return g_world_speed;
      case Knob::WorldFrozen: return g_world_frozen ? 1.0f : 0.0f;
      case Knob::WorldOwnSoldier: return g_hide_player ? 0.0f : 1.0f;
      case Knob::WorldHour: return g_hour_wish >= 0 ? g_hour_wish : g_hour;
      case Knob::WorldClock: return g_clock_runs ? 1.0f : 0.0f;
      case Knob::WorldWeather: return static_cast<float>(g_weather);
      case Knob::WorldWetness: return g_wetness * 100.0f;
      case Knob::WorldSoldiers: return population::Get().held ? 0.0f : 1.0f;
      case Knob::WorldParked: return population::Get().parked_cleared ? 0.0f : 1.0f;
      case Knob::LookDof: return g_lens_now.on ? 1.0f : 0.0f;
      case Knob::LookDofFocus: return g_lens_now.focus;
      case Knob::LookDofBlur: return g_lens_now.blur;
      default: return LookOf(g_grade_now, knob);
    }
  }

  void Set(Knob knob, float value) override {
    if (!std::isfinite(value)) return;
    switch (knob) {
      case Knob::CameraFov:
        fly::SetFov(value);
        return;
      case Knob::CameraRoll: {
        const fly::State state = fly::Get();   // where the camera is now, for it to stay there
        if (!state.flying) return;
        const float angles[3] = {state.yaw, state.pitch, Radians(value)};
        fly::Place(state.position, angles, 0);
        return;
      }
      case Knob::FlySpeed:
        fly::SetSpeed(value);
        return;
      case Knob::WorldSpeed:
        g_world_speed = std::max(kSlowestWorld, std::min(kFastestWorld, value));
        return;
      case Knob::WorldFrozen:
        g_world_frozen = value > 0.5f;
        return;
      case Knob::WorldOwnSoldier:
        g_hide_player = value < 0.5f;
        return;
      case Knob::WorldHour:
        g_hour_wish = std::max(0.0f, std::min(23.999f, value));
        NoteTheFilmsWorld([](FilmWorld* world) { world->hour = g_hour_wish; });
        return;
      case Knob::WorldClock:
        g_clock_runs = value > 0.5f;
        NoteTheFilmsWorld([this](FilmWorld* world) {
          world->clock_runs = g_clock_runs ? 1 : 0;
          if (!g_clock_runs && g_hour_before < 0) world->hour = Get(Knob::WorldHour);   // the hour it stands at
        });
        if (g_doc) g_hour_of_film = g_doc->film().world.hour;   // the clock is there already
        return;
      case Knob::WorldWeather: {
        const int kind = static_cast<int>(std::lround(value));
        g_weather = kind >= 0 && kind < kWeatherKindCount ? kind : -1;
        NoteTheFilmsWorld([](FilmWorld* world) {
          world->weather = g_weather >= 0 ? std::string(kWeatherKinds[g_weather].id) : std::string(kOwnWeather);
        });
        return;
      }
      case Knob::WorldWetness:
        g_wetness = std::clamp(value / 100.0f, 0.0f, 1.0f);
        NoteTheFilmsWorld([](FilmWorld* world) { world->wetness = g_wetness; });
        return;
      case Knob::WorldSoldiers:
        population::Choose(value < 0.5f);
        population::ForThisFilm(-1);
        NoteTheFilmsWorld([value](FilmWorld* world) { world->people = value < 0.5f ? 0 : 1; });
        if (g_doc) TellTheCity();
        return;
      case Knob::WorldParked:
        population::ClearParked(value < 0.5f);
        NoteTheFilmsWorld([value](FilmWorld* world) { world->parked = value < 0.5f ? 0 : 1; });
        return;
      case Knob::LookDof:
        g_lens_now.on = value > 0.5f;
        return;
      case Knob::LookDofFocus:
        g_lens_now.focus = ClampLookValue(LookChannel::DofFocus, value);
        return;
      case Knob::LookDofBlur:
        g_lens_now.blur = ClampLookValue(LookChannel::DofBlur, value);
        return;
      default:
        SetLookOf(&g_grade, knob, value);
        SetLookOf(&g_grade_now, knob, value);
        if (std::any_of(std::begin(kLookPage), std::end(kLookPage), [knob](const auto& one) { return one.first == knob; })) NoteTheFilmsLook();
        return;
    }
  }

  float GameFov() const override { return g_game_fov; }

  void Reset(Knob knob) override {
    switch (knob) {
      case Knob::CameraFov: fly::SetFov(g_game_fov); return;
      case Knob::CameraRoll: Set(Knob::CameraRoll, 0.0f); return;
      case Knob::FlySpeed: fly::SetSpeed(kDefaultSpeed); return;
      case Knob::WorldSpeed: g_world_speed = 1.0f; return;
      case Knob::WorldFrozen: g_world_frozen = false; return;
      case Knob::WorldOwnSoldier: g_hide_player = true; return;
      case Knob::WorldHour: return;        // the time it is stays: the game has no other to go back to
      case Knob::WorldClock: Set(knob, 1.0f); return;
      case Knob::WorldWeather: Set(knob, -1.0f); return;
      case Knob::WorldWetness: Set(knob, 0.0f); return;
      case Knob::WorldSoldiers: Set(knob, 1.0f); return;
      case Knob::WorldParked: Set(knob, 1.0f); return;
      case Knob::LookDof: Set(knob, 0.0f); return;
      case Knob::LookDofFocus: Set(knob, kDofFocus); return;
      case Knob::LookDofBlur: Set(knob, kDofBlur); return;
      default:
        if (std::any_of(std::begin(kLookPage), std::end(kLookPage), [knob](const auto& one) { return one.first == knob; }))
          Set(knob, LookOf(Grade(), knob));
        return;
    }
  }

  bool View(CameraView* view) const override { return SeenView(view, false); }
  bool KeyView(CameraView* view) const override { return SeenView(view, true); }
  bool PhoneLens(CameraView* view) const override {
    if (g_exporting.load() || g_still_taking.load()) return false;
    const auto state = fly::Get();
    if (!state.flying) return false;
    std::copy_n(state.position, 3, view->position);
    view->yaw = state.yaw;
    view->pitch = state.pitch;
    view->roll = state.roll;
    view->fov = state.fov;
    return true;
  }

  // The pose the presented picture was drawn from; for a key, without the hands' shake (g_shook).
  static bool SeenView(CameraView* view, bool steady) {
    const fly::State state = fly::Seen(steady);
    if (!state.flying) return false;
    FlyPose pose;
    for (int i = 0; i < 3; ++i) pose.position[i] = state.position[i];
    pose.yaw = state.yaw;
    pose.pitch = state.pitch;
    pose.roll = state.roll;
    if (steady) {
      HandheldShift shook;
      if (uint64_t frame = 0; !g_shook.Seen(fly::SeenFrame(), &shook)) g_shook.Back(0, &shook, &frame);
      pose = WithoutShift(pose, shook);
    }
    *view = ViewOf(pose, state.fov >= 1.0f ? state.fov : kLensWithoutOne);
    if (!steady) BendAsShown(view);
    return true;
  }

  bool CanFly() const override { return fly::Get().flying; }
  bool GradesItself() const override { return true; }
  bool DepthLensReady() const override { return overlay::DepthLensReady(); }
  bool CanShowFocus() const override { return true; }
  bool FocusShown() const override { return g_focus_shown.load(); }
  void ShowFocus(bool shown) override { g_focus_shown.store(shown); }
  std::string NoFocus() const override {
    if (g_exporting.load() || g_still_running.load()) return {};   // it is never in them
    uint32_t width = 0, height = 0;
    overlay::PictureSize(&width, &height);
    if (!PictureShapeTaken(width, height)) return "Show focus needs a game window from 16:10 to 32:9, as 1920 x 1080.";
    if (DepthTooSmall(width, height)) return "Show focus needs a larger game window, as 1920 x 1080.";
    return overlay::DepthLensLate() ? overlay::WhyNoDepth() : std::string();
  }
  std::string FocusNote() const override {
    if (g_exporting.load() || g_still_running.load()) return {};
    if (g_lens_told.camera < 0) return "The camera is not ready yet.";
    if (g_sharp_beyond == 0) return "Everything is sharp at this aperture.";
    if (g_sharp_beyond < 0) return {};
    char text[80];
    std::snprintf(text, sizeof(text), "Everything beyond %.*f m is sharp at this aperture.", g_sharp_beyond < 10 ? 1 : 0, g_sharp_beyond);
    return text;
  }
  // A still or a video is the game's own frames, read before the editor is drawn into them. The game's interface is
  // left out of them once it was recognised (plugin/interface_layer.h). The game draws at one size only: the dialogs
  // leave that choice out, and the HUD's until then.
  bool CanHideHud() const override { return interface_layer::Known(); }
  bool HudHidden() const override { return interface_layer::HiddenInView(); }
  void HideHud(bool hide) override {
    interface_layer::HideInView(hide);
    std::string error;
    if (!keys::KeepHudHidden(hide, &error)) log::Line("interface layer: the choice is not kept for next time: %s", error.c_str());
  }
  ui::StillNow StillState() const override {
    std::lock_guard<std::mutex> lock(g_still_mutex);
    ui::StillNow out = g_still;
    out.can = true;
    out.supersample = false;
    out.finer = true;
    out.can_layer = true;
    out.no_depth = NoDepthHere();
    out.hides_interface = interface_layer::Known();
    out.settling = g_export_settles.load();
    out.loading = PlaceLoads() || !scenery::PlaceIsSolid();
    out.done = g_still_done.load();
    out.steps = g_still_steps.load();
    return out;
  }
  void CancelStill() override { g_still_cancel.store(true); }
  void ExportStill(const std::string& path, const StillSettings& settings) override { StartStill(path, settings); }
  ui::VideoNow VideoState() const override {
    std::lock_guard<std::mutex> lock(g_video_mutex);
    ui::VideoNow out = g_video;
    out.can = true;
    out.hides_interface = interface_layer::Known();
    out.finer = true;
    out.can_layer = true;
    out.no_depth = NoDepthHere();
    out.settling = g_export_settles.load();
    out.throws = g_export_throws.load();
    out.loading = PlaceLoads() || !scenery::PlaceIsSolid();
    return out;
  }
  void ExportVideo(const std::string& path, const ExportSettings& settings) override { StartVideo(path, settings); }
  void CancelVideo() override {
    if (g_queue_runs.load()) g_queue_stop.store(true);
    g_video_cancel.store(true);
  }
  std::shared_ptr<const ui::QueueNow> Queue() const override { return QueueShown(); }
  bool QueueInHand(std::string* why) override { return QueueWindowOpens(why); }
  bool QueueOpenFilm(const ExportSettings& settings, std::string* said) override { return QueueOpenFilmLocked(settings, said); }
  bool QueueFilms(const std::vector<std::string>& paths, const ExportSettings& settings, std::string* said) override {
    return QueueFilmFiles(paths, settings, PersonsFilmLocked(), said);
  }
  bool QueueDo(ui::QueueAct act, int id, std::string* error) override { return QueueDoNow(act, id, error); }
  bool QueueOneVideo(bool on, const std::string& name) override { return QueueOneVideoNow(on, name); }
  bool QueueCrossfade(int id, double seconds) override { return QueueCrossfadeNow(id, seconds); }
  void BeforeSaving() override { NoteTheFilmsLook(); }
  void FilmSaved(const std::string& path, const std::string& before) override {
    KeepPreview(path, before);
    film_movement::Saved(path, g_doc->film());
  }
  ui::PreviewNow Preview(const std::string& film, double since) override { return PreviewShown(film, since); }
  ArrivalNow Arrival() const override { return SceneArrives(); }
  ui::SmallPicture FilmPicture(const std::string& film) override { return SmallPictureShown(film); }
  bool InBackground(std::function<void()> work) override { return InTheBackground(std::move(work)); }
  void FilmsSettle() override { film_movement::Settle(); }
  void FilmsMoved(const std::vector<FilmChange>& changes) override { FilmFilesMoved(changes); }
  std::vector<ui::DropdownOption> Weathers() const override {
    std::vector<ui::DropdownOption> weathers;
    for (int i = 0; i < kWeatherKindCount; ++i) weathers.push_back({i, kWeatherKinds[i].label, ""});
    return weathers;
  }

  ui::OutfitNow Outfit(int item) const override {
    ui::OutfitNow now;
    looks::Worn worn;
    if (item == 0) {
      now.count = std::max(0, g_own_outfit.count);
      now.worn = g_own_outfit.wish;
      if (g_own_outfit.ped.valid()) worn = looks::Of(g_own_outfit.ped);
    } else {
      const auto lease = g_leases.find(item);
      actors::Actor actor;
      if (lease == g_leases.end() || !actors::Find(lease->second.actor, &actor)) return now;
      now.count = std::max(0, lease->second.outfits);
      now.worn = lease->second.outfit_told;
      worn = looks::Of(actor.ped);
    }
    now.busy = worn.busy;
    now.note = OutfitNote(worn);
    return now;
  }
  void SetOwnOutfit(int outfit) override { g_own_outfit.wish = std::max(0, outfit); }

  ui::MissionNow MissionState() const override {
    const mission::State state = mission::Get();
    ui::MissionNow now;
    now.wish = keys::Get().hold_mission;
    now.can = state.can || state.problem.empty();
    now.held = now.wish && state.held;
    return now;
  }
  int StarsKept() const override { return hunt::Get().stars; }
  void ForgetStars() override { hunt::Forget(); }
  ui::NoticeNow NoticeState() const override {
    const notices::State state = notices::Get();
    ui::NoticeNow now;
    now.can = state.watching;
    now.up = state.up;
    now.answering = state.answering;
    now.wish = state.wish;
    now.answered = state.answered;
    return now;
  }
  void AnswerNotice() override { notices::Answer(); }
  // The game's window (plugin/game_window.h): the top bar is its title bar, with its buttons.
  bool HasWindow() const override { return game_window::Found(); }
  void Window(ui::WindowAct act) override {
    switch (act) {
      case ui::WindowAct::Grab: game_window::BeginDrag(); break;
      case ui::WindowAct::Drag: game_window::Drag(); break;
      case ui::WindowAct::Release: game_window::EndDrag(); break;
      case ui::WindowAct::Minimise: game_window::Minimise(); break;
      case ui::WindowAct::Close: game_window::Close(); break;
      case ui::WindowAct::FullScreen: game_window::ToggleFullScreen(); break;
    }
  }
  void ResizeWindow(int edges) override { game_window::BeginResize(edges); }
  ui::WindowNow WindowState() const override {
    const game_window::State state = game_window::Get();
    ui::WindowNow now;
    now.full_screen = state.full_screen;
    now.active = state.active;
    now.resizing = state.resizing;
    now.resize_width = state.resize_to.width;
    now.resize_height = state.resize_to.height;
    return now;
  }
  // Go to a place (plugin/travel.h): the places the plugin carries, and a trip to one.
  std::vector<Place> Places() const override { return travel::Places(); }
  bool GoToPlace(const Place& place, std::string* error) override {
    if (!travel::Go(place, error)) return false;
    // Detach from the film camera right away so Apply() never snaps the camera back to the old keyframe
    // while the destination streams in.
    if (g_doc) {
      if (g_doc->playing()) g_doc->Stop();
      if (g_doc->looking_through()) g_doc->SetLookingThrough(false);
    }
    return true;
  }
  ui::TravelNow TravelState() const override {
    const travel::State state = travel::Get();
    ui::TravelNow now;
    now.can = !travel::Places().empty();
    now.going = state.going;
    now.to = state.to;
    now.ended = state.ended;
    now.ok = state.ok;
    now.said = state.said;
    return now;
  }
  // The film's subject plan source (core/camera_rig.h): resolves baked DriveTracks for vehicles
  // and live positions for unmarked actors or vehicles.
  PlanSource CameraRigSource() const override {
    return RigSourceLocked(g_doc ? g_doc->film().fps : 30);
  }
  static constexpr uint64_t kWeaponMoveIds = 0x100000000ull;
  static constexpr uint64_t kWeaponSceneIds = 0x200000000ull;
  static constexpr uint64_t kPerformanceIds = 0x300000000ull;
  // The stage: the game's scenes (plugin/scenes.h). There are no cues of a level here: every scene
  // is in the animation browser, and the Actor page keeps only the button that stops one.
  ui::StageNow StageState() const override {
    ui::StageNow now;
    now.can = now.ready = !scenes::All().empty();
    return now;
  }
  ui::AnimListing Animations(const std::string& filter, size_t most) const override {
    ui::AnimListing listing;
    const std::vector<Scene>& all = scenes::All();
    listing.can_read = listing.read = !all.empty();
    listing.scenes = true;
    listing.generation = 1;
    for (const Scene& scene : all) {
      // An animal's scene is no use on a person: left out until an animal can be an actor.
      if (scene.group == "Animals") continue;
      ++listing.total;
      if (!ClipMatches(scene.path, filter)) continue;
      ++listing.matching;
      if (listing.shown.size() >= most) continue;
      ui::AnimInfo info;
      // A scene listed again in the Weapon folder has an id of its own: the browser tells its rows apart by it.
      info.id = scene.group == "Weapon" ? kWeaponSceneIds | scene.hash : scene.hash;
      info.name = scene.path;
      listing.shown.push_back(std::move(info));
    }
    // The weapon moves (core/weapon_moves.h), in the Weapon folder beside the game's scenes with a weapon.
    for (const WeaponMoveInfo& move : WeaponMoves()) {
      const std::string path = WeaponMovePath(move.move);
      ++listing.total;
      if (!ClipMatches(path, filter)) continue;
      ++listing.matching;
      if (listing.shown.size() >= most) continue;
      ui::AnimInfo info;
      info.id = kWeaponMoveIds + static_cast<uint64_t>(move.move);
      info.name = path;
      info.sixtieths = static_cast<int>(std::lround(move.seconds * 60.0f));
      listing.shown.push_back(std::move(info));
    }
    // The game's own clips (core/game_performances.h), in the Performances section: each as long as it plays once.
    const std::vector<GamePerformance>& own = performances::All();
    listing.read = listing.can_read = listing.read || !own.empty();
    for (size_t i = 0; i < own.size(); ++i) {
      ++listing.total;
      if (!ClipMatches(own[i].path, filter)) continue;
      ++listing.matching;
      if (listing.shown.size() >= most) continue;
      ui::AnimInfo info;
      info.id = kPerformanceIds + i;
      info.name = own[i].path;
      info.sixtieths = std::max(1, static_cast<int>(std::lround(own[i].seconds * 60.0f)));
      listing.shown.push_back(std::move(info));
    }
    std::sort(listing.shown.begin(), listing.shown.end(),
              [](const ui::AnimInfo& a, const ui::AnimInfo& b) { return ClipNameLess(a.name, b.name); });
    return listing;
  }
  // A scene is played where the actor stands.
  int ClipTravels(const std::string&) const override { return 0; }
  std::string PerformanceFolder(const std::string& weapon) const override {
    return PerformanceFolderFor(performances::All(), WeaponKindOf(weapon));
  }
  int WeaponPerformanceRank(const std::string& path, const std::string& weapon) const override {
    const auto* one = performances::Find(path);
    return one ? WeaponPick(*one, WeaponKindOf(weapon)) : 0;
  }
  void StagePlayClip(uint64_t id, const std::string& path) override {
    if (g_exporting.load(std::memory_order_acquire)) return;
    // A performance (KeepPerformances): played once from its start, the world running while it does.
    const WeaponMove pose = WeaponMoveOf(path);
    if (performances::Find(path) || pose == WeaponMove::Skyward || pose == WeaponMove::LowReady) {
      if (g_doc->playing()) g_doc->TogglePlay();
      for (auto& [item, lease] : g_leases) {
        if (lease.actor != id) continue;
        lease.scene_hand = 0;
        lease.weapon_hand = WeaponMove::None;
        lease.perf_hand = path;
        lease.preview_frame = g_doc->playhead();
        lease.perf_hand_ms = -1;   // asked for again starts it again
        lease.grip_again = 0;      // what is asked for here may open the hand (GripMayBeToldAgain)
      }
      return;
    }
    if (const WeaponMove move = WeaponMoveOf(path); move != WeaponMove::None) {
      for (auto& [item, lease] : g_leases) {
        if (lease.actor != id) continue;
        lease.scene_hand = 0;
        lease.perf_hand.clear();
        lease.weapon_hand = move;
        lease.weapon_move = WeaponMove::None;   // asked for again starts it again
        lease.grip_again = 0;
      }
      return;
    }
    const uint32_t scene = scenes::HashOf(path);
    for (auto& [item, lease] : g_leases) {
      if (lease.actor != id || !scene) continue;
      lease.perf_hand.clear();
      lease.scene_hand = scene;
      lease.scene_told = 0;   // asked for again starts it again
      lease.grip_again = 0;
    }
  }
  bool Performing(uint64_t id) const override {
    for (const auto& [item, lease] : g_leases) {
      if (lease.actor == id) return lease.scene_hand != 0 || lease.weapon_hand != WeaponMove::None || !lease.perf_hand.empty();
    }
    return false;
  }
  void StageStop(uint64_t id) override {
    for (auto& [item, lease] : g_leases) {
      if (lease.actor == id) {
        lease.scene_hand = 0;
        lease.weapon_hand = WeaponMove::None;
        lease.perf_hand.clear();
        lease.grip_again = 0;
      }
    }
  }

  // Two actors together: the scenes for two (data/duos.txt) and the game's own behaviour between
  // two people (core/duo_acts.h; KeepActs).
  std::vector<Duo> Duos() const override { return scenes::Duos(); }
  bool CanDuoAct() const override { return true; }
  void StageDuoAct(int first, int second, const std::string& id) override {
    std::string error;
    if (!StartActLocked(first, second, id, &error)) log::Line("acts: %s", error.c_str());
  }
  std::string DuoActOf(int item, int* partner, bool* leads) const override {
    const auto lease = g_leases.find(item);
    if (lease == g_leases.end() || lease->second.act.empty()) return {};
    if (partner) *partner = lease->second.act_partner;
    if (leads) *leads = lease->second.act_leads;
    return lease->second.act;
  }
  void StageDuoStop(int item) override { StopActLocked(item); }

  // An actor holds one of the game's weapons (plugin/arms.h), or nothing: a ped the game makes has
  // none of its own, so there is no "kit's own" here.
  bool CanArm() const override { return !arms::List().empty(); }
  bool HasKitWeapons() const override { return false; }
  std::vector<std::string> Weapons() const override { return arms::List(); }
  // An actor walks: the game's own walk and run along the path drawn for it, or along a take recorded
  // for it (KeepWalks). It has no crouched walk the director can ask for.
  bool CanWalk() const override { return true; }
  // Record mode starts from the flight; the free camera's watcher carries it out.
  bool CanRecord() const override { return fly::Get().flying; }
  void Record(bool show_director) override {
    g_take_asked = 0;   // the person plays: what they do is the recording
    g_record_request.store(show_director ? 2 : 1);
  }
  ui::TakeNow TakeState() const override { return TakeQuestionLocked(); }
  bool AnswerTake(bool keep, std::string* said) override { return AnswerTakeLocked(keep, said); }
  std::shared_ptr<const DriveTracks> DriveTracksNow(const Document& doc) const override {
    return g_drive_bakery.Get(doc, g_drive_world);
  }
  std::shared_ptr<const ActorPlan> ActorPlanNow(const Document& doc, const Item& actor) const override { return PlanIn(doc, actor); }
  void RecordTake(int item, bool show_director) override {
    g_take_asked = item;
    g_take_asked_at = std::chrono::steady_clock::now();
    g_record_request.store(show_director ? 2 : 1);
  }
  bool CanCrouchWalk() const override { return false; }

  // Lights: the film's own, which the game draws where the film has them (KeepLights). The level's
  // lamps cannot be taken.
  bool CanLight() const override { return true; }
  bool MakesLights() const override { return true; }
  bool EasesScenes() const override { return true; }
  ui::SceneEaseSeconds SceneEase(const std::string& label) const override { return SceneEaseOf(label); }
  ui::FilmLightNow FilmLight(int item) const override { return FilmLightOf(item); }
  ui::StudioLightsNow StudioLights() const override {
    const studio_lights::State now = studio_lights::Get();
    return {now.offered, now.coming, now.modes, now.why, now.missing};
  }
  std::string OverlayProblem() const override {
    return switched_off::Is(SwitchedPart::Overlays) ? "they are switched off in switched-off.txt" : overlay::OverlaysProblem();
  }
  std::string OwnFolder() const override { return ui::HomeFolder(); }
  bool SaveDiagnostic(const std::string& path, std::string* error) override { return diagnostic::Start(path, OpenFilmText(), error); }
  bool DiagnosticDone(std::string* error) override { return diagnostic::Done(error); }
  std::string LogFolder() const override { return diagnostic::Offered() ? std::string() : NarrowText(log::Folder()); }
  bool CanFlyLight() const override { return light_hands::Allowed() && fly::Get().flying; }
  LightMove FlyLight() override { return light_hands::Take(); }
  void LetLight() override { light_hands::Let(); }
  ui::LutNow Lut() const override {
    const film_lut::State now = film_lut::Get();
    return {now.reading, now.problem, now.title, now.size};
  }

  // The scene's props: objects of the game, made where the film puts them (KeepSceneProps).
  bool CanProp() const override { return !scene_props::Offered()->props.empty(); }
  PropListPtr PropModels() const override { return scene_props::Offered(); }
  std::vector<std::string> VideoScreenModels() const override { return scene_props::ScreenModels()->models; }
  bool PropBoxOf(const std::string& model, PropBox* box) const override { return scene_props::BoxOf(ModelKey(model), box); }
  ui::FilmPropNow FilmProp(int item) const override {
    const scene_props::Status status = scene_props::Of(item);
    return {status.there, status.making, status.why, status.has_screen, status.movie_playing, status.movie_why};
  }
  void AskForPropAgain(int item) override { scene_props::AskAgain(item); }
  void PropInHand(int item) override { scene_props::SetInHand(item); }

  // The film's vehicles: the game's own models and their versions, made on their marks and kept
  // there, or driven along their drives. They do not blow up yet.
  bool CanVehicle() const override { return !vehicles::Kinds().empty(); }
  bool CanSwitchVehicles() const override { return !vehicles::Kinds().empty(); }
  std::vector<VehicleKind> VehicleKinds() const override { return vehicles::Kinds(); }
  ui::FilmVehicleNow FilmVehicle(int item) const override { return FilmVehicleOf(item); }
  bool CanCustomise() const override { return !vehicles::Kinds().empty() && mod_shop::Can(nullptr); }
  VehicleShopPtr ShopOf(int item) const override { return ShopOfLocked(item); }
  // C Actors (core/dress.h): their peds dressed piece by piece by the game's own MetaPed routines (plugin/wardrobe.h,
  // KeepWardrobe), in the store (KeepStore) or on the set.
  bool CanDress() const override { return g_wardrobe != nullptr && wardrobe::Ready(nullptr); }
  WardrobePtr Wardrobe() const override { return g_wardrobe; }
  ui::WardrobeNowPtr WardrobeOf(int item) const override { return WardrobeOfLocked(item); }
  bool FrameDress(int item, DressView view, float across) override { return FrameDressLocked(item, view, across); }
  void BringPiece(int item, const DressPiece& piece) override { g_bring = {item, piece}; }
  bool GoToStore(int item, bool go, std::string* error) override { return GoToStoreLocked(item, go, error); }
  ui::StoreNow StoreState() const override { return StoreStateLocked(); }
  bool DressLikeLead(int item, std::string* error) override { return DressLikeLeadLocked(item, error); }
  void RemakeVehicle(int item) override { ++g_vehicle_takes[item]; }
  // Drives drawn on the ground: the game's own physics carry the vehicle along the baked track (KeepDrives,
  // vehicles::TakeAlong), so its wheels turn.
  bool CanDrive() const override { return true; }
  void TestExhaust(int item, CarTune tune) override {
    const auto it = g_parked.find(item);
    if (it != g_parked.end() && !g_exporting.load()) {
      g_exhaust_until = GetTickCount64() + 850;
      vehicles::Tune(it->second.vehicle, tune, true);
    }
  }
  void HideOutsideCar() override {
    const auto view = fly::Seen();
    FlyPose pose;
    pose.yaw = view.yaw;
    pose.pitch = view.pitch;
    float matrix[16], end[3];
    WriteFlyMatrix(pose, matrix);
    for (int i = 0; i < 3; ++i) end[i] = view.position[i] - 65.f * matrix[8+i];
    vehicles::HideAt(view.position, end);
  }
  int HiddenCarResult() override { return vehicles::HideResult(); }
  // For what goes on wheels: a car and a motorcycle were taken along drives in the game (2026-12-16); a
  // boat and an aircraft were not tried, and the track of one is not the ground's.
  bool CanDriveKind(const std::string& kit) const override { return DrivenKind(kit); }
  // People in vehicles (core/ride.h). A model's seats are known once a ped has been tried on them
  // (KeepSeats); until then two for what is ridden astride and four for the rest.
  bool CanSeat() const override { return true; }
  bool CanPerch() const override { return true; }
  bool MakesProps() const override { return true; }
  const std::vector<GamePerformance>* Faces() const override { return &faces::All(); }
  bool Poses() const override { return true; }
  bool Joints(int item, PosedBody* body) const override {
    SeenJoints& seen = g_seen_joints[item];
    seen.asked = GetTickCount();
    if (seen.there) *body = seen.body;
    return seen.there;
  }
  std::vector<ui::PerchSpotNow> PerchSpots(int item) const override {
    // Asked for, its shape is read and its pose kept up on the script thread for a while (KeepPerches).
    PerchShape& keep = g_perch_shapes[item];
    keep.asked = GetTickCount();
    std::vector<ui::PerchSpotNow> spots;
    if (!keep.shape.known || !keep.posed) return spots;
    // Read on the vehicle there now (one being made anew has none yet).
    const auto parked = g_parked.find(item);
    if (parked == g_parked.end() || parked->second.vehicle == 0 || parked->second.vehicle != keep.vehicle) return spots;
    for (const PerchKind& kind : PerchKinds()) {
      if (!PerchFits(kind, keep.shape)) continue;
      ui::PerchSpotNow spot;
      spot.key = kind.key;
      spot.name = kind.name;
      spot.chip = kind.chip;
      float marker[3] = {};
      PerchMarker(kind, keep.shape, marker);
      PerchToWorld(marker, keep.ground, keep.heading, spot.position);
      spots.push_back(spot);
    }
    return spots;
  }
  int SeatsOf(const std::string& kit) const override {
    std::string model;
    uint32_t preset = 0;
    if (CityVehicle(kit, &model, &preset)) {
      if (const int known = CabinSeatsKnown(model); known > 0) return known;
    }
    return kit.find("/Motorcycles") != std::string::npos ? 2 : 4;
  }
  std::string SeatProblem(int actor_item) const override {
    const auto lease = g_leases.find(actor_item);
    return lease == g_leases.end() ? std::string() : lease->second.seat_problem;
  }
  ui::TakeMovement MovementOf(int actor_item, const std::string& file) const override {
    ui::TakeMovement now;
    const BodyStore::State state = film_movement::StateOf(file, &now.problem);
    now.there = state != BodyStore::State::Missing;
    if (state != BodyStore::State::There) return now;
    const auto lease = g_leases.find(actor_item);
    now.problem = lease == g_leases.end() ? std::string() : lease->second.real.why;
    return now;
  }
  std::string WhyNotTaken(const std::string& take) const override {
    const auto why = g_not_taken.find({g_doc->serial(), take});
    return why == g_not_taken.end() ? std::string() : why->second;
  }
  bool CanBlowUp() const override { return script_tick::Get().hooked; }
  // Not here: the editor is drawn inside the present call, and taking it down from there would
  // wait on the very call it is in. The free camera's watcher does it.
  void Fly() override { g_fly_request.store(true); }

  std::vector<ui::ActorInfo> Actors() const override {
    KeepCast();
    return ActorsLocked();
  }

  bool SurroundingsAt(int item, const float feet[3], std::vector<Surround>* out) override {
    return around::At(item, feet, out);
  }
  bool CanFitActor(int item, std::string* why) const override { return CanFitLocked(item, why); }
  void FitActor(int item, const std::string& limb, uint64_t step) override { BeginFit(item, limb, step); }
  ui::LimbNotice LimbsIn(int item) override { return LimbsInLocked(item); }
  bool PoseBeforeFit(int item, std::vector<PoseTrack>* pose) const override { return PoseBeforeFitLocked(item, pose); }
  bool StandsAt(int item, float out[3], float* heading) const override {
    const auto lease = g_leases.find(item);
    return lease != g_leases.end() && StandOf(lease->second, out, heading) != Stood::Nowhere;
  }
  bool FilmInPicture(SeenFilm* out) const override {
    g_stands_asked = g_ticks.load(std::memory_order_relaxed);
    return g_seen_films.Seen(fly::SeenMoment(), out);
  }

  uint64_t SoldierInView(int item, std::string* name, std::string* error) const override {
    (void)item;
    (void)name;
    *error = "The game's own people cannot be taken into the film yet: add an actor with +";
    return 0;
  }

  void GiveSoldier(int item, uint64_t soldier) override {
    actors::Actor actor;
    if (!ActorItem(item) || !actors::Find(soldier, &actor)) return;
    for (auto it = g_leases.begin(); it != g_leases.end();) {
      it = it->second.actor == soldier ? g_leases.erase(it) : std::next(it);
    }
    const auto before = g_leases.find(item);
    if (before != g_leases.end()) actors::Remove(before->second.actor);
    Lease lease;
    lease.actor = soldier;
    lease.film = g_doc->serial();
    lease.kit = ActorItem(item)->kit;
    lease.visible = actor.visible;
    g_leases[item] = lease;
    g_failed.erase(item);
    log::Line("cast: actor %d is played by ped %llu (%s)", item, static_cast<unsigned long long>(soldier),
              actor.model.c_str());
  }

  void LetGoOfSoldier(int item) override {
    const auto lease = g_leases.find(item);
    if (lease == g_leases.end()) return;
    LetGo(lease);
    KeepCast();
  }

  void Recast() override {
    KeepCast();
    DropSpares();
  }

  void MarksChanged() override { KeepCast(); }

  bool Ground(const float from[3], const float to[3], float hit[3]) const override { return CastRay(from, to, hit); }
  double GameStandsFor() const override {
    const script_tick::State tick = script_tick::Get();
    return tick.hooked && tick.age_ms > 0 ? tick.age_ms / 1000.0 : 0;
  }
  bool GroundInSight(const float from[3], const float to[3], const float direction[3], float hit[3]) const override {
    return CastRay(from, to, hit, direction);
  }
  bool GroundSoon(const float from[3], const float to[3], double fresh_ms, float hit[3], bool* known) const override {
    return RaySoon(from, to, fresh_ms, hit, known);
  }

  ui::NewSoldierNow NewSoldierState() const override {
    PumpMaking();
    ui::NewSoldierNow out = g_new;
    const actors::Making now = actors::State();
    out.can = now.can && script_tick::Get().hooked;
    out.busy = EditorMaking() || now.busy;
    return out;
  }

  std::vector<ui::SoldierKind> SoldierKinds() const override {
    std::vector<ui::SoldierKind> out;
    // The C Actor first: a plain person dressed in the store.
    ui::SoldierKind custom;
    custom.id = ui::kCustomActorKind;
    custom.name = kCustomActorShown;
    custom.kit = ui::kCustomActorModel;
    custom.group = "Custom";
    // Only while it can be dressed: without the wardrobe (a fault switched it off, the plugin leaving) it would be
    // the plain person, named a C Actor.
    custom.ready = CanDress();
    std::unordered_map<std::string, int> in_film;   // the film's other actors by their model
    if (g_doc) {
      for (const Item& item : g_doc->shot().items) {
        if (item.kind != ItemKind::Actor) continue;
        if (item.custom) {
          ++custom.in_film;
        } else {
          ++in_film[item.kit];
        }
      }
    }
    out.push_back(std::move(custom));
    for (const cast_list::Kind& kind : cast_list::Offered()) {
      ui::SoldierKind one;
      one.id = kind.id;
      one.name = kind.name;
      one.kit = kind.model;
      one.group = kind.category;
      one.ready = true;
      if (const auto had = in_film.find(kind.model); had != in_film.end()) one.in_film = had->second;
      out.push_back(std::move(one));
    }
    return out;
  }

  bool MakeSoldier(uint64_t kind, const float place[3], float heading, bool grounded, std::string* error) override {
    // A C Actor is a ped of its plain person, named and dressed as one when the editor makes the actor of it.
    const bool custom = kind == ui::kCustomActorKind;
    cast_list::Kind found;
    if (custom) {
      found.model = ui::kCustomActorModel;
    } else if (!cast_list::Find(kind, &found)) {
      *error = "Choose an actor from the list";
      return false;
    }
    PumpMaking();
    const actors::Making now = actors::State();
    if (EditorMaking() || now.busy) {
      *error = "Another actor is still on its way";
      return false;
    }
    std::string why;
    Make make;
    if (!actors::Make(found.model, place, heading, grounded, &why, &make.ask)) {
      *error = Sentence(why);
      if (!error->empty() && error->back() == '.') error->pop_back();
      return false;
    }
    make.ui = true;
    make.custom = custom;
    g_makes.push_back(make);
    return true;
  }

  bool FrameActor(uint64_t id) override {
    actors::Actor actor;
    const fly::State camera = fly::Get();
    if (!camera.flying || !actors::Find(id, &actor)) return false;
    const float target[3] = {actor.position[0], actor.position[1] + kChest, actor.position[2]};
    return FramePoint(target, kFrameDistance);
  }

  // The camera keeps facing the way it does and backs away from the point.
  bool FramePoint(const float point[3], float metres) override {
    const fly::State camera = fly::Get();
    if (!camera.flying || !(metres >= 0)) return false;
    if (g_doc && g_doc->looking_through()) g_doc->SetLookingThrough(false);
    const float forward[3] = {-std::sin(camera.yaw) * std::cos(camera.pitch), std::sin(camera.pitch),
                              -std::cos(camera.yaw) * std::cos(camera.pitch)};
    float position[3];
    for (int i = 0; i < 3; ++i) position[i] = point[i] - forward[i] * metres;
    position[1] = std::max(position[1], point[1] + 0.35f);
    const float angles[3] = {camera.yaw, camera.pitch, camera.roll};
    fly::Place(position, angles, 0);
    StreamAroundLocked(point);
    return true;
  }

  bool JumpCamera(const CameraView& view, const float focus[3]) override {
    const fly::State camera = fly::Get();
    if (!camera.flying) return false;
    if (g_doc) {
      if (g_doc->playing()) g_doc->Stop();
      if (g_doc->looking_through()) g_doc->SetLookingThrough(false);
    }
    const float angles[3] = {view.yaw, view.pitch, view.roll};
    fly::Place(view.position, angles, view.fov);
    StreamAroundLocked(focus ? focus : view.position);
    return true;
  }

  Settings GetSettings() const override { return keys::Get(); }
  uint64_t SettingsRevision() const override { return keys::Revision(); }
  bool SetSettings(const Settings& settings, std::string* error) override { return keys::Set(settings, error); }
  bool PressedChord(Chord* chord) override { return keys::PollCapture(chord); }
  ui::PadNow Pad() const override {
    const gamepad::State pad = gamepad::Get();
    ui::PadNow now;
    now.can = pad.can;
    now.connected = pad.connected;
    now.other = pad.other;
    now.problem = Sentence(pad.problem);
    return now;
  }
};

GtaHost g_host;

// --- the camera along the film -----------------------------------------------------------------------

const Item* CameraInUse() { return g_doc ? ViewCamera(g_doc->shot(), g_doc->selected_id()) : nullptr; }

// Whether the view flies the camera's path: while the person looks through the film's camera, and
// while Play cinematic plays. A film played otherwise leaves the director's own camera where it is.
bool FliesThePath(const Document& doc) { return doc.looking_through() || (doc.playing() && doc.cinematic()); }

// Play cinematic begins: the director's own camera is remembered to go back to.
void CinematicBegan(const Document& doc) {
  g_free_pose.kept = false;
  if (doc.looking_through()) return;
  const fly::State camera = fly::Get();
  if (!camera.flying) return;
  g_free_pose.kept = true;
  for (int i = 0; i < 3; ++i) g_free_pose.position[i] = camera.position[i];
  g_free_pose.angles[0] = camera.yaw;
  g_free_pose.angles[1] = camera.pitch;
  g_free_pose.angles[2] = camera.roll;
  g_free_pose.fov = camera.fov;
}

// Play cinematic is over (it ended, was stopped, or a plain play took its place): the director's own
// camera goes back.
void CinematicOver(const Document& doc) {
  if (g_free_pose.kept && !doc.looking_through() && fly::Get().flying) {
    fly::Place(g_free_pose.position, g_free_pose.angles, g_free_pose.fov);
  }
  g_free_pose.kept = false;
}

// Brings the camera to the film: when the playhead or the camera's keys changed since the last
// time, the camera is put where its path is at the playhead. `place` false only notes where things
// are, so that a new flight starts where it is.
void Apply(bool place = true, bool scene_tick = false) {
  if (!g_doc) return;
  Document& doc = *g_doc;
  // A button or command can start playback between simulation ticks. Cut to
  // the first key only once the game thread has placed the cast for it.
  if (!g_was_cinematic && doc.cinematic()) {
    if (!scene_tick) return;
    CinematicBegan(doc);
    g_placed_time = -1;
  }
  if (g_was_cinematic && !doc.cinematic()) CinematicOver(doc);
  g_was_cinematic = doc.cinematic();
  // Looking through the camera again: the view goes to the path at once.
  if (doc.looking_through() != g_was_looking) {
    g_was_looking = doc.looking_through();
    if (g_was_looking) g_placed_time = -1;
  }
  const Item* camera = CameraInUse();
  const int fps = std::max(1, doc.film().fps);
  const int id = camera ? camera->id : 0;
  // Recorded cameras are immutable between document edits. Avoid rebuilding
  // thousands of samples every playback tick and every export subsample.
  static uint64_t recorded_serial = 0, recorded_revision = 0;
  static int recorded_rate = 0;
  // What its path is made of (PathOf): an edit of anything else leaves it as it is.
  static std::vector<PlayedView> recorded_views;
  static float recorded_smooth = 0;
  static int recorded_seed = 0;
  const auto same_view = [](const PlayedView& a, const PlayedView& b) {
    return a.frame == b.frame && std::equal(a.position, a.position + 3, b.position) && a.yaw == b.yaw && a.pitch == b.pitch &&
           a.roll == b.roll && a.fov == b.fov;
  };
  const bool recorded = camera && IsPlayerView(*camera);
  const bool cached = recorded && id == g_path_camera && recorded_rate == fps && recorded_serial == doc.serial() &&
                      (recorded_revision == doc.revision() ||
                       (recorded_smooth == camera->smooth && recorded_seed == camera->phone_seed &&
                        std::equal(recorded_views.begin(), recorded_views.end(), camera->played.begin(), camera->played.end(), same_view)));
  if (recorded && !cached) {
    recorded_views = camera->played;
    recorded_smooth = camera->smooth;
    recorded_seed = camera->phone_seed;
  }
  CameraPath path = camera && !cached ? PathOf(*camera, fps) : CameraPath();
  recorded_rate = recorded ? fps : 0;
  recorded_serial = doc.serial();
  recorded_revision = doc.revision();
  // A shake or rig changed on the Camera page shows at once, paused too.
  static float shown_shake = 0, shown_pace = 1;
  static CameraRig shown_rig = CameraRig::Own;
  static int shown_subject = 0;
  const float shake = camera ? camera->shake : 0, pace = camera ? camera->shake_pace : 1;
  const CameraRig rig = camera ? camera->rig : CameraRig::Own;
  const int subject = camera ? camera->subject : 0;
  const bool other_way = id != g_path_camera || shake != shown_shake || pace != shown_pace || rig != shown_rig || subject != shown_subject;
  const PathChange change = cached ? PathChange() : ChangeOf(g_path, path);
  const bool changed = other_way || change.any();
  // Only fields of view or rolls changed: the camera stays where it was flown to since, and takes those alone.
  const bool stays = changed && !other_way && !change.flight && doc.time() == g_placed_time;
  shown_shake = shake;
  shown_pace = pace;
  shown_rig = rig;
  shown_subject = subject;
  if (changed) {
    if (!cached) g_path = std::move(path);
    g_path_camera = id;
  }
  const double time = doc.time();
  if (!changed && time == g_placed_time) return;
  if (StillHolds()) {
    g_placed_time = -1;   // a still holds the camera: it is put here once that is taken
    return;
  }
  g_placed_time = time;
  // While a video is made its frames put the camera (Force): the path is only kept up to date.
  // While traveling to a place on the map, never overwrite the camera's jump to the destination.
  const bool rigged = camera && !IsPlayerView(*camera) && RigsSubject(*camera);
  if (!place || g_exporting.load(std::memory_order_acquire) ||
      travel::Get().going || (g_path.size() == 0 && !(rigged && camera->rig == CameraRig::Eyes)) ||
      !FliesThePath(doc)) {
    return;
  }
  FlyPose pose;
  float fov = 0;
  if (rigged) {
    CameraView rigged_view;
    const SubjectPlan plan = PlanOf(doc.shot(), camera->subject, RigSourceLocked(fps));
    if (!CameraViewAt(*camera, time, fps, plan, &rigged_view)) return;
    pose = PoseOf(rigged_view);
    fov = rigged_view.fov;
  } else {
    if (!g_path.Sample(static_cast<float>(time / fps), &pose, &fov)) return;
  }
  // Held by hand: the same shake at the same moment, in the picture and in a video (core/handheld.h). What it
  // added is kept, so a key made from this view is made without it (KeyView).
  const FlyPose steady = pose;
  if (camera) pose = WithHandheld(pose, HandheldAt(camera->shake, camera->shake_pace, time / fps, static_cast<uint32_t>(camera->id)));
  if (stays) {
    // At the same moment: the shake is the one put into the camera then.
    if (change.lens) fly::SetFov(fov);
    if (change.roll) fly::SetRoll(pose.roll);
    return;
  }
  g_shook.Push(game_clock::FrameOfTick(), ShiftOf(steady, pose));
  const float angles[3] = {pose.yaw, pose.pitch, pose.roll};
  fly::Place(pose.position, angles, fov);
  g_placed.fetch_add(1, std::memory_order_relaxed);
}

void Ensure() {
  if (g_doc) return;
  g_doc = std::make_unique<Document>(GameFilm());
}

// On the script thread: the game's clock and weather as the World page has them. True when the hour or the weather
// was changed now.
bool KeepSky() {
  bool changed = false;
  if (g_sky_comes > 0) --g_sky_comes;
  if (const float own = g_doc->film().world.hour; own != g_hour_of_film) {
    g_hour_of_film = own;
    if (own >= 0) g_hour_wish = own;
  }
  float keyed = 0;
  const bool by_keys = SampleHour(g_doc->shot().hour_keys, g_doc->hour_time(), &keyed);
  if (by_keys) {
    if (g_hour_before < 0) {
      g_hour_before = game::ClockHours();
      g_hour_settle.Step(g_hour_before, true, false, HourSettle::kFar);   // the light is that of the hour it has been
      g_clock_on_keys.Forget();
    }
    g_hour_wish = -1.0f;
  } else if (g_hour_before >= 0) {
    if (g_hour_wish < 0) g_hour_wish = g_hour_of_film >= 0 ? g_hour_of_film : g_hour_before;
    g_hour_before = -1.0f;
  }
  if (g_hour_wish >= 0) {
    game::SetClockHours(g_hour_wish);
    g_hour_wish = -1.0f;
    changed = true;
  }
  if (const bool stop = by_keys || !g_clock_runs || g_video_warms.load(); stop != g_clock_stopped) {
    game::StopClock(stop);
    g_clock_stopped = stop;
  }
  g_hour = game::ClockHours();
  if (by_keys) {
    const ClockOnKeys::Step step = g_clock_on_keys.To(keyed, g_hour);
    if (step.sky_comes) g_sky_comes = kSkyComes;
    if (step.set) {
      game::SetClockHours(keyed);
      g_hour = keyed;
    }
    // In a freeze of the shot that is played the world stands for good: its light follows once it is over.
    const bool waits = Scrubbing() || (FilmRuns() && !g_sky_settles);
    if (g_hour_settle.Step(keyed, !g_world_stood, waits, HourSettle::kFar)) changed = true;
  }
  if (std::fabs(g_wetness - g_wetness_told) > 0.001f) {
    game::SetWetness(g_wetness);
    g_wetness_told = g_wetness;
    changed = true;
  }
  static int look_again = 0;
  if (--look_again < 0) {
    look_again = 60;
    g_weather_seen = game::WeatherNow();
  }
  if (g_weather == g_weather_told) return changed;
  if (g_weather >= 0) {
    if (g_weather_told < 0) g_weather_before = game::WeatherNow();
    game::KeepWeather(Joaat(kWeatherKinds[g_weather].id));
  } else {
    game::FreeWeather(g_weather_before);
    g_weather_before = 0;
  }
  g_weather_told = g_weather;
  return true;
}

// The least the world moves in a frame while it stands (frozen, or a held moment), in seconds: the game's own
// floor, 1/3000 s, ran a frozen fight on at 1% until it fired again (game::SmallestStep).
std::atomic<float> g_still_step{0.0f};   // set by hand; 0: g_stand_step's
StandStep g_stand_step;                  // the script thread's
std::atomic<double> g_world_crept{0};    // its crept(), for a still's thread
std::atomic<int> g_world_apart_in{StandStep::kApartFrames};   // and its ApartIn()
constexpr float kStillestStep = 1e-7f;   // never 0: the game keeps the step's inverse

// On the script thread: the game's floor back, after a stand.
void GiveTheStepBack() { game::SmallestStep(-1.0f); }

// A ped or vehicle the game makes is drawn only after it has faded in over about a second of the WORLD's time (seen
// 2026-12-17: a Banshee made under FAF stood there, "visible", and was not in the picture; at a millisecond a frame
// it was a brown ghost after 0.36 s of game time, and whole once the world ran for a second; made out of view, the
// same). So when the film makes one while the world stands (FAF, a held pause, a scrub), the world runs for a moment
// of its time, in frames of a thirtieth of a second, and stands again. Only the film's things are held where the film
// has them through it; a pose moves on by that moment.
std::atomic<float> g_reveal_seconds{1.0f};
constexpr float kRevealStep = 1.0f / 30.0f;
float g_reveal_left = 0;       // of the world's time still to run for things just made
float g_reveal_told = 0;       // ... and what of it the world was told to run in the frame that follows
uint32_t g_made_seen = 0;      // spawn's count of entities made, when last looked at
bool g_made_known = false;
constexpr float kVehicleSettles = 0.1f;  // of the world's time at a time, for one let go over its mark
uint64_t g_heights_seen = 0;   // actors::HeightChanges when last looked at
bool g_heights_known = false;
constexpr float kSettleSeconds = 0.5f;   // of the world's time for a ped put at another height
// `film idle run`: the world runs while the film stands, as it did before 2026-12-17 (core/world_time.h).
std::atomic<bool> g_idle_world_runs{false};
std::atomic<uint64_t> g_player_model{0};   // the model of the person's character, read each tick (KeepWorld)
WorldClock g_world_clock;      // the world's own time the director has let run (core/world_time.h)

// While the world stands: it runs `seconds` of its time, in frames of a thirtieth of a second, for something the
// film just made or told (a ped or vehicle fades in, a scene takes its pose, one put past its death falls).
void RunTheWorldFor(float seconds, const char* why) {
  if (!g_world_stood || seconds <= 0) return;
  static double since = 0;   // the world's time at which this run began
  static bool said = false;
  if (g_reveal_left <= 0) {
    log::Pass("world runs %.2f s of its time: %s", seconds, why);
    since = g_world_clock.ms();
    said = false;
  } else if (g_export_throws.load()) {
    since = g_world_clock.ms();   // meant to run for as long as that takes (WaitForThrows)
  } else if (!said && g_world_clock.ms() - since > 6000) {
    said = true;
    log::Line("world: it stands, and yet has run for 6 s: %s, asked again and again", why);
  }
  g_reveal_left = std::max(g_reveal_left, seconds);
}

constexpr float kCityListed = 0.5f;         // of the world's time: until the game has listed who is near whom
// The view settling where the camera was put (core/world_time.h ViewSettle).
ViewSettle g_view_settle;
double g_view_settle_time = 0;              // the film's moment when it last had
std::atomic<bool> g_settle_asked{false};    // an export wants the view as it is now settled, whatever put it there
std::atomic<uint64_t> g_view_landed{0};      // GetTickCount64 when the camera last came to be somewhere else
bool g_view_owes = false;                   // the world still has to run for this view
std::atomic<bool> g_city_asked{false};      // the world is to run for a moment, so that the game lists what is around
std::atomic<bool> g_view_unsettled{false};  // it does, or runs for something just made or told (the end of Tick)

// What SettleTheView knows of the place the camera was put in; under g_mutex.
bool g_place_owes = false;    // the world is still to run once for a place that has just come
bool g_place_comes = false;   // the place the camera was put in is still on its way
int g_places_came = 0;        // how often one has come in whole

// On the script thread, each tick. A film that stands stays still after a seek, a scrub or in a frozen moment, so
// there the view waits: for an export, or for the camera to be put somewhere by hand.
void SettleTheView(const TickSeconds& passed, const WorldWants& wants, bool stands) {
  const fly::State view = fly::Get();
  g_place_comes = false;
  if (!view.flying) return;
  const bool asked = g_settle_asked.load(std::memory_order_acquire);
  const bool busy = wants.exporting || g_still_taking.load(std::memory_order_acquire);
  const double time = g_doc->time();
  const bool by_the_playhead = FliesThePath(*g_doc) && time != g_view_settle_time;
  // A video that gets ready settles its first view in a freeze of its shot too, and in a held moment: that was played
  // to, but not always through this camera. A world stood by hand stays so.
  const bool ready = wants.exporting && g_video_waits.load();
  const bool frozen = ready ? StoodByHand() : wants.frozen;
  const bool may = !frozen && (ready || !wants.held) && !travel::Get().going &&
                   (asked || (!busy && !wants.scrubbing && !by_the_playhead));
  const float run = g_view_settle.Step(passed.real, passed.world, view.position, !stands, may);
  if (g_view_settle.landed()) g_view_landed.store(GetTickCount64(), std::memory_order_release);
  if (run > 0) RunTheWorldFor(run, "the camera is somewhere else (the picture's exposure follows it)");
  if (!g_view_settle.owed()) g_view_settle_time = time;
  g_view_owes = may && g_view_settle.owed();
  // The cars and people of the city that are cleared away are found by the game's own lists of who is near whom, which it
  // makes only as its time runs. A place loaded while the world stood kept its parked cars until the film ran, and one was
  // gone from a video's eighth picture on (seen 2026-12-24): so it runs once more when the place is there. As long as the
  // picture's exposure takes, too: that had followed the bare ground of a place still on its way, and what came in after it
  // stayed burnt out for as long as the film stood.
  static ULONGLONG to_clear_from = 0;   // 0: nothing new to clear
  static bool counted = true;           // the place it is for has been seen to come: once, in a frozen moment too
  g_place_owes = false;
  if (run > 0 || g_view_settle.landed()) {
    to_clear_from = GetTickCount64() + static_cast<ULONGLONG>(kPlaceCalm * 1000);   // its reads begin a moment later
    counted = false;
  }
  const bool there = to_clear_from && GetTickCount64() >= to_clear_from && PlaceCalmFor() >= kPlaceCalm;
  if (there && !counted) {
    counted = true;
    ++g_places_came;
  }
  g_place_comes = to_clear_from && !counted;
  if (!stands && there) to_clear_from = 0;   // the time that runs anyway does it
  if (!stands || !may || g_view_owes) return;
  g_place_owes = to_clear_from && !there && !busy;
  const bool city_asked = g_city_asked.exchange(false);
  if (there && !busy) {
    to_clear_from = 0;
    RunTheWorldFor(ViewSettle::kSeconds, "the place is there (the picture's exposure follows it, and the city's cars around are cleared away)");
  } else if (city_asked) {
    to_clear_from = 0;
    RunTheWorldFor(kCityListed, "the city's cars around are found, to be cleared away");
  }
}

// Temporary collision-streaming focus after jumping the camera across the map (e.g. opening a film or
// double-clicking a distant actor/vehicle). Held under g_mutex.
float g_stream_focus[3] = {};
ULONGLONG g_stream_until = 0;
ULONGLONG g_stream_world_until = 0;

void StreamAroundLocked(const float point[3]) {
  for (int i = 0; i < 3; ++i) g_stream_focus[i] = point[i];
  const ULONGLONG now = GetTickCount64();
  g_stream_until = now + 3000;
  g_stream_world_until = now + 1500;
}

// On the script thread, while the film plays through its camera: the ground of the place it cuts to next is asked for a
// little before it is there, as it is after a jump (StreamAroundLocked). REQUEST_COLLISION_AT_COORD notes one place, the
// last it was told, so this moves nothing the picture has now; and nothing is asked for while somebody or something is
// being made, whose own ground is asked for the same way (actors.cpp, vehicles.cpp). How long the place then loads is
// logged.
void AskForTheNextPlace() {
  constexpr float kAhead = 5.0f, kFarOff = 80.0f;   // seconds, metres
  constexpr double kSaidWithin = 60.0;              // seconds
  static float asked = -1;
  static double arrived = -1;
  if (arrived >= 0 && !g_exporting.load(std::memory_order_relaxed)) {
    const double since = SteadySeconds() - arrived, calm = PlaceCalmFor();
    if (calm >= kPlaceCalm && since >= kPlaceCalm) {
      log::Line("film: the place after a far cut was read in %.1f s", std::max(0.0, since - calm));
      arrived = -1;
    } else if (since > kSaidWithin) {
      log::Line("film: the place after a far cut still loads after %.0f s", since);
      arrived = -1;
    }
  }
  if (!g_doc || !g_doc->playing() || !FliesThePath(*g_doc)) {
    asked = -1;
    return;
  }
  const float now = static_cast<float>(g_doc->time() / std::max(1, g_doc->film().fps));
  if (asked >= 0 && now >= asked) {
    if (now < asked + 1.0f) arrived = SteadySeconds();
    asked = -1;
  }
  float place[3], at = 0;
  if (!NextFarCut(g_path, now, now + kAhead, kFarOff, place, &at)) {
    asked = -1;
    return;
  }
  asked = at;
  if (spawn::InFlight() == 0) game::LoadCollisionAt(place);
}

// What the person asked to see move while the film stands: a scene played by hand from the browser, two actors
// in an act, a trip to a place (the world streams around the camera).
bool PreviewRuns() {
  for (const auto& [item, lease] : g_leases) {
    // An act of the film's (a clip) is the film's: it stands with it.
    if ((lease.scene_hand != 0 && lease.scene_film == 0) || (!lease.act.empty() && !lease.act_film)) return true;
    // A performance played by hand, until it is over (KeepPerformances).
    if (!lease.perf_hand.empty()) return true;
  }
  // On the way to the store: its ground streams in around the camera (KeepStore).
  if (g_store.item != 0 && !g_store.floor_known) return true;
  if (GetTickCount64() < g_stream_world_until) return true;
  return travel::Get().going;
}

// On the script thread: the game's other lead goes with the person, on foot or in a car, and stands about where they
// stopped playing. In a film that has an actor of that one they are out of it, as the person's character is: a recording of
// both would show them twice. Everybody hidden is given back when it is over (`away` false).
constexpr float kCompanyWithin = 60.0f;   // metres
void KeepCompanyAway(bool away) {
  static uint64_t ticks = 0;
  if (!away) {
    for (const natives::Entity& ped : g_hidden_company) {
      if (game::Exists(ped)) game::Ghost(ped, false);
    }
    g_hidden_company.clear();
    return;
  }
  if (ticks++ % 30 != 0) return;
  const auto in_the_film = [](const natives::Entity& ped) {
    const uint64_t model = game::ModelOf(ped);
    if (!IsLeadModel(model)) return false;
    const std::vector<Item>& items = g_doc->shot().items;
    return std::any_of(items.begin(), items.end(), [&](const Item& item) { return item.kind == ItemKind::Actor && ModelKey(item.kit) == model; });
  };
  const natives::Entity player = game::Player();
  for (size_t i = g_hidden_company.size(); i-- > 0;) {
    const natives::Entity ped = g_hidden_company[i];
    if (game::Exists(ped) && !(ped == player) && in_the_film(ped)) continue;
    if (game::Exists(ped) && !(ped == player)) game::Ghost(ped, false);
    g_hidden_company.erase(g_hidden_company.begin() + static_cast<std::ptrdiff_t>(i));
  }
  std::vector<natives::Entity> near_by;
  float me[3] = {};
  if (!game::Where(player, me, nullptr) || !game::Nearby(player, false, &near_by)) return;
  const std::vector<actors::Actor> cast = actors::List();
  for (const natives::Entity& ped : near_by) {
    float at[3] = {};
    if (ped == player || !game::Exists(ped) || std::find(g_hidden_company.begin(), g_hidden_company.end(), ped) != g_hidden_company.end() ||
        std::any_of(cast.begin(), cast.end(), [&](const actors::Actor& actor) { return actor.ped == ped; }) || !in_the_film(ped) || game::Down(ped) ||
        !game::Where(ped, at, nullptr) || std::hypot(at[0] - me[0], at[1] - me[1], at[2] - me[2]) > kCompanyWithin) {
      continue;
    }
    game::Ghost(ped, true);
    g_hidden_company.push_back(ped);
    log::Line("world: the game's own %s is out of the scene: the film has them", LeadName(game::ModelOf(ped)).c_str());
  }
}

// A throw of the film flies on and goes off when it does: nothing hurts the person's character for as long after the last one
// (seconds of the world's time), also when the director's camera goes and the character is given back within them. Where the
// character is not hidden, a throw whose way comes nearer to it than this (metres) is left out.
constexpr double kThrowsHurtFor = 20;
constexpr float kThrowsClear = 15.0f;
double g_threw_at = -1;           // on the world's clock; script thread
natives::Entity g_kept_unhurt;    // the character given back since, to be hurt again after them

// On the script thread, as `ped` (the character hidden till now) is given back.
void KeepUnhurt(const natives::Entity& ped) {
  if (g_threw_at < 0 || game_clock::Total().world - g_threw_at >= kThrowsHurtFor) return;
  game::Invincible(ped, true);
  g_kept_unhurt = ped;
}

// On the script thread: whom KeepUnhurt kept is to be hurt again. Hidden anew it is the hiding that keeps it.
void LetBeHurt() {
  if (g_kept_unhurt.valid() && !(g_player_hidden && g_hidden_ped == g_kept_unhurt) && game::Exists(g_kept_unhurt)) game::Invincible(g_kept_unhurt, false);
  g_kept_unhurt = natives::Entity{};
}

// Every frame, with the director's camera on or off.
void UnhurtStep(float) {
  if (g_kept_unhurt.valid() && (g_player_hidden || game_clock::Total().world - g_threw_at >= kThrowsHurtFor)) LetBeHurt();
}

// How long the film's last throw may still fly or burn (seconds of the world's time), 0 for none. Under g_mutex.
double ThrowsGoOnFor() { return g_threw_at < 0 ? 0.0 : std::max(0.0, g_threw_at + kThrowsHurtFor - game_clock::WorldSeconds()); }

// On the script thread: the world's speed and the player's ped as the World page has them.
// `passed`: the seconds since the last tick. What the game is told here it goes by in the frame that follows.
void KeepWorld(const TickSeconds& passed) {
  const bool plays = g_doc->playing() && !g_stride.warming;
  if (g_exporting.load(std::memory_order_acquire)) g_frame_plan.Forget();
  else g_frame_plan.Next(passed.real, g_frames_alone);
  // A take the person plays along with it goes by the game's own frames, as playing does.
  const bool tells = plays && g_frames_told.load(std::memory_order_relaxed) && !g_taking && !g_exporting.load(std::memory_order_acquire) &&
                     game_clock::Read() && game::SmallestStepNow() > 0;
  const double coming = tells ? g_frame_plan.step() : LikelyStep(game_clock::Frame().frame);
  const float film = plays ? g_doc->PlaybackRate(static_cast<float>(coming)) : 1.0f;
  // A video that gets ready stands the world, but for a runner that finds its stride (PrepareStride).
  const float video = g_stride.warming ? -1.0f : g_export_scale.load(std::memory_order_acquire);
  WorldWants wants;
  wants.frozen = WorldStands() && !g_stride.warming;   // a video may open in a freeze of its shot, on someone running
  wants.held = g_held.holding();
  wants.scrubbing = Scrubbing();
  wants.playing = g_doc->playing();
  wants.exporting = g_exporting.load(std::memory_order_acquire);
  for (auto& [id, lease] : g_leases) {
    if (lease.perf_hand.empty()) continue;
    if (wants.playing || wants.exporting || wants.scrubbing || lease.preview_frame != g_doc->playhead()) {
      lease.perf_hand.clear();
    } else {
      wants.audition = true;
    }
  }
  wants.previewing = g_stride.warming || PreviewRuns() || GetTickCount64() < g_exhaust_until.load();
  wants.idle_runs = g_idle_world_runs.load(std::memory_order_relaxed);
  // A still of several frames, and a video's samples taken at one moment of the world (a speed of 0), stand it.
  // Made by exact steps, a video's world stands between them for its pictures alone: it is one that runs.
  const bool by_steps = g_step.on && wants.exporting && !g_stride.warming;
  const bool stands = WorldStandsFor(wants) || g_still_taking.load(std::memory_order_acquire) ||
                      (wants.exporting && video == 0.0f && !by_steps);
  if (stands != g_world_stood) {
    log::Pass("world %s at frame %d%s", stands ? "stands" : "runs", g_doc->playhead(),
              stands ? "" : wants.playing ? ": the film plays" : wants.exporting ? ": a video is made" : wants.previewing ? ": a preview" : ": film idle run");
  }
  g_world_stood = stands;
  const float speed = stands || by_steps ? 0.0f
                      : video >= 0 ? std::max(kSlowestVideoWorld, std::min(kFastestWorld, video))
                                   : std::max(kSlowestWorld, std::min(kFastestWorld, g_world_speed * film));
  // While the film plays its world is told each step outright. Near a freeze of its shot, or its end, that is the very one
  // that takes it there: by its speed alone a frame of any length went past, and everyone was held where that had them.
  double step_told = 0;
  if (plays && !stands && !wants.exporting && speed > 0 && game_clock::Read() && game::SmallestStepNow() > 0) {
    const double left = g_doc->ToAStand() / film * speed;
    if (tells || (left > 0 && left <= kLongestGameStep * speed)) step_told = StepToAStand(left, coming * speed);
  }
  const float told = step_told > 0 ? 0.0f : speed;   // game_clock::StepOnce has the step's own
  // Told by a tick that was left out too (Tick).
  if (told != 1.0f || g_told_speed != 1.0f || game::TimeScaleTold() != 1.0f) game::TimeScale(told);
  g_told_speed = told;
  g_film_pace.Tell(plays ? film : 0.0f, speed, tells ? g_frame_plan.tick() : -1);
  SettleTheView(passed, wants, stands);
  // Read back each tick, not remembered: a floor another copy of the plugin could not give back (its jobs timed out
  // in a swap) is mended here.
  const uint32_t made = spawn::Get().entities;
  if (g_made_known && made != g_made_seen && stands) {
    const float reveal = g_reveal_seconds.load(std::memory_order_relaxed);
    if (reveal > 0 && g_reveal_left <= 0) log::Pass("world runs %.2f s of its time: something was made while it stands", reveal);
    if (reveal > 0) g_reveal_left = std::max(g_reveal_left, reveal);
  }
  g_made_seen = made;
  g_made_known = true;
  // A ped put higher or lower while the world stands is drawn at its old height until the world's time runs: half a
  // metre up, the body stayed on the ground and its clothes stretched; at the store a C Actor's legs were in the floor
  // (2026-12-17). The world runs a moment and it stands where it was put.
  const uint64_t heights = actors::HeightChanges();
  if (g_heights_known && heights != g_heights_seen && stands) RunTheWorldFor(kSettleSeconds, "an actor put at another height settles there");
  g_heights_seen = heights;
  g_heights_known = true;
  // A vehicle put somewhere falls the last centimetres onto its wheels: with the world standing it hung there.
  // Not in a moment that is held: the world would run on in it.
  if (!FilmRuns() && !wants.held && !wants.frozen && !wants.scrubbing && !wants.exporting && !g_still_taking.load()) vehicles::LetFall();
  if (stands && vehicles::Falling()) RunTheWorldFor(kVehicleSettles, "a vehicle put down settles on its wheels");
  const uint64_t heat_cleared = heat::ClearedSerial();
  if (heat_cleared != g_heat_cleared_seen) {
    g_heat_cleared_seen = heat_cleared;
    if (stands) RunTheWorldFor(0.8f, "police heat cleared so the HUD hides its stars and minimap");
  }
  const uint64_t screen_movies = scene_props::ScreenMovieChanges();
  if (screen_movies != g_screen_movie_seen) {
    g_screen_movie_seen = screen_movies;
    if (stands) RunTheWorldFor(1.5f, "a screen video was bound so its render target settles");
  }
  if (!stands) g_reveal_left = 0;
  const float usual_step = g_stand_step.Next(passed.world, !stands && !(by_steps && !g_step.coming),
                                             by_steps || g_still_views.load());
  g_world_crept.store(g_stand_step.crept(), std::memory_order_relaxed);
  g_world_apart_in.store(g_stand_step.ApartIn(), std::memory_order_relaxed);
  const float by_hand = g_still_step.load(std::memory_order_relaxed);
  const float still_step = by_hand > 0 ? by_hand : usual_step;
  float step = stands || by_steps ? still_step : game::GamesSmallestStep();
  // The renderer barely adjusts focus at the normal one-microsecond pause step.
  // Wait for dragging to stop, then allow 10 ms of simulation per adjustment.
  auto& lens = g_lens_told;
  if (!stands || wants.exporting || g_still_taking.load() || g_reveal_left > 0) {
    lens.quiet_ticks = lens.refresh_ticks = 0;
  } else if (lens.quiet_ticks > 0) {
    if (--lens.quiet_ticks == 0) lens.refresh_ticks = 10;
  } else if (lens.refresh_ticks > 0) {
    --lens.refresh_ticks;
    step = std::max(step, 0.001f);
  }
  float revealed = 0;
  if (stands && g_reveal_left > 0 && !g_step.coming) {
    step = revealed = kRevealStep;
    g_reveal_left -= kRevealStep;
    game::TimeScale(SpeedUnder(revealed));
  }
  if (by_steps && g_step.coming) game_clock::StepOnce(static_cast<float>(g_step.order.step()), still_step);
  else if (step_told > 0) game_clock::StepOnce(static_cast<float>(step_told), still_step);
  else if (game::SmallestStepNow() != step) game::SmallestStep(step);
  g_reveal_told = revealed;
  g_world_clock.Ran(passed.world);
  const int fps = std::max(1, g_doc->film().fps);
  g_ahead = {};
  if (by_steps) {
    if (g_step.coming) g_ahead = {std::max(0.0, g_step.to - g_doc->time()), g_step.order.step()};
  } else if (step_told > 0) {
    g_ahead = {step_told / speed * film * fps, step_told};
  } else if (g_sound_pass.on) {
    g_ahead = {std::clamp(g_sound_pass.last - g_doc->time(), 0.0, coming * fps), coming * speed};
  } else if (!stands) {
    g_ahead = {plays ? coming * film * fps : 0.0, coming * speed};
  }
  // Hidden only for the director's own camera: with it off the person plays, and sees their character.
  // And not while it sits in one of the film's vehicles: it is the driver the recording had. Nor while it
  // is down: a dying character is the game's (core/own_character.h).
  const natives::Entity player = game::Player();
  if (player.valid()) g_player_model.store(game::ModelOf(player), std::memory_order_release);
  const bool hide = GhostTheCharacter(g_hide_player, fly::Get().flying, vehicles::IdOf(game::VehicleOf(player)) != 0,
                                      game::Down(player));
  if (hide != g_player_hidden || (hide && player != g_hidden_ped)) {
    if (g_player_hidden && g_hidden_ped.valid() && g_hidden_ped != player && game::Exists(g_hidden_ped)) game::Ghost(g_hidden_ped, false);
    game::Ghost(player, hide);
    if (!hide) KeepUnhurt(player);
    // A weapon left drawn keeps the game's ammo count and crosshair in the picture, and in stills and videos
    // (seen 2026-12-16 after a recording with a pistol): put away.
    if (hide) game::HoldWeapon(player, kUnarmedWeapon);
    g_player_hidden = hide;
    g_hidden_ped = hide ? player : natives::Entity{};
  }
  KeepCompanyAway(hide);
  // The picture's exposure follows a new hour in the world's time: with the world standing a night set at noon
  // stayed black (seen 2026-12-17), so it runs a moment.
  if (KeepSky()) RunTheWorldFor(2.5f, "the hour or the weather changed (the picture's exposure follows it)");
}

// On the script thread: each actor's ped in the outfit its actor has in the film, and the person's
// own character in the one the World page chose. An actor whose outfit goes back to the game's own
// (an undo) gets a new ped, which the game dresses.
void KeepOutfits() {
  if (!looks::Ready(nullptr)) return;
  std::vector<int> remade;
  for (auto& [item_id, lease] : g_leases) {
    actors::Actor actor;
    const Item* item = ActorItem(item_id);
    if (!item || lease.corpse() || !actors::Find(lease.actor, &actor) || !actor.there) continue;
    // Asked again until the game says (a failed read once left the actor without outfits for good), once a second.
    const ULONGLONG ticks = GetTickCount64();
    if (lease.outfits < 0 && ticks >= lease.outfits_asked) {
      lease.outfits = looks::Count(actor.ped, nullptr);
      lease.outfits_asked = ticks + 1000;
    }
    if (lease.outfits < 0) continue;
    // The game's own look, kept: read from the looks in memory a moment after its first ped was made, and written into
    // the film as the actor's outfit (no undo step: learnt, not edited), so every ped after it wears the same
    // (core/first_look.h). Only for the model it was read on: the steps before a recast keep their own.
    if (item->outfit == 0 && lease.outfits > 0 && !lease.outfit_kept) {
      if (lease.look_from == 0) lease.look_from = ticks + kLookSettlesMs;
      if (ticks >= lease.look_from) {
        lease.outfit_kept = true;
        std::vector<int> resident;
        std::string why;
        if (!looks::Resident(actor.ped, &resident, &why)) resident.clear();
        const int pick = FirstLook(lease.outfits, resident, static_cast<uint32_t>(item_id) * 2654435761u ^ static_cast<uint32_t>(ticks));
        const std::string kit = item->kit;
        g_doc->AmendItem(item_id, [&](Item* one) {
          if (one->kit == kit && one->outfit == 0) one->outfit = pick + 1;
        });
        // Already in it, most likely: told so, the ped is not dressed again.
        if (resident.size() == 1) {
          lease.outfit_told = pick + 1;
          lease.outfit_taken = true;
        }
        log::Line("cast: actor %d keeps look %d of %d (%zu of them in memory%s%s)", item_id, pick, lease.outfits, resident.size(),
                  why.empty() ? "" : ": ", why.c_str());
        item = ActorItem(item_id);
        if (!item) continue;
      }
    }
    const int wish = WishedLook(*item, lease);
    if (wish == lease.outfit_told) {
      const looks::Worn look = looks::Of(actor.ped);
      // Given up in one scene, it is tried anew in the next: the game has loaded more by then.
      if (lease.outfit_film != g_doc->serial() && LookMissing(lease, look)) {
        lease.outfit_told_at = ticks;
        if (DressedOver(lease)) {   // clothes went on without it: the whole look, then they again (DressOne)
          lease.dressed.restore_look = true;
          lease.dressed.done = false;
        }
      }
      lease.outfit_film = g_doc->serial();
      if (ticks >= lease.outfit_next && LookComesAgain(lease, look)) {
        lease.outfit_taken = looks::Wear(actor.ped, wish - 1, 0, nullptr);
        lease.outfit_next = ticks + 1000;
      }
      continue;
    }
    if (wish == 0) {
      remade.push_back(item_id);
      continue;
    }
    std::string error;
    lease.outfit_taken = looks::Wear(actor.ped, wish - 1, 0, &error);
    if (!lease.outfit_taken) log::Line("cast: actor %d's outfit %d: %s", item_id, wish, error.c_str());
    lease.outfit_told = wish;
    lease.outfit_told_at = ticks;
    lease.outfit_next = ticks + 1000;
    lease.outfit_film = g_doc->serial();
    lease.dressed.redressing = false;   // that was the look before
  }
  for (int item_id : remade) {
    const auto lease = g_leases.find(item_id);
    actors::Remove(lease->second.actor);
    g_leases.erase(lease);
    log::Line("cast: actor %d is made again, as the game dresses it", item_id);
  }

  OwnOutfit& own = g_own_outfit;
  const natives::Entity player = game::Player();
  if (player.a != own.ped.a || player.b != own.ped.b) {
    own = OwnOutfit();
    own.ped = player;
  }
  if (!player.valid()) return;
  if (own.count < 0) own.count = std::max(0, looks::Count(player, nullptr));
  if (own.wish == own.told || own.wish <= 0 || own.wish > own.count) return;
  std::string error;
  if (!looks::Wear(player, own.wish - 1, 0, &error)) log::Line("outfit: your character's outfit %d: %s", own.wish, error.c_str());
  own.told = own.wish;
}

// On the script thread: each actor's ped plays the scene its row of the timeline has under the
// playhead, or else the one the person had it play from the browser; with neither it stands still.
// A scene cannot be posed at a moment of its own: the game plays it at the world's pace, from its
// way in, and what the film keeps is when it starts and ends.
// The game's tasks for the parts of an act (core/duo_acts.h), as tried in the game on 2026-12-15.
constexpr uint64_t kClearPedTasksNow = 0xE9500D321E10C3EDull;        // (ped, true, false)
constexpr uint64_t kTaskCombatPed = 0xF8453B7B0E991B7Bull;           // (ped, target, 0, 16, 0, 0)
constexpr uint64_t kTaskCower = 0x716F71EAC14E0161ull;               // (ped, -1 for good, of whom, 0)
constexpr uint64_t kTaskFleePed = 0x9202831602BAE8A5ull;             // (ped, from whom, 100, -1 for good)
constexpr uint64_t kTaskIntimidated = 0xE88E5D776CC533E5ull;         // (ped, by whom, 0, true, false, false, false, false)
constexpr uint64_t kTaskKnockedOut = 0xF5B6A5D706FBD80Full;          // (ped, -1 for good, false)
// A recording's fight (KeepGuns), as Kerosene sets a ped's combat style (engine_vicehook.cpp `combat::apply`,
// this build's ids from its builds/b1794606036.h).
constexpr uint64_t kSetPedCombatMovement = 0x65042FA8B2635EFFull;    // (ped, 0 stationary)
constexpr uint64_t kSetPedCombatAttributes = 0xF86A1FE660886B8Cull;  // (ped, flag, on)
constexpr int kCombatAlwaysFight = 7;
constexpr int kCombatCanCharge = 16;
constexpr int kCombatCanChaseOnFoot = 17;
constexpr int kCombatDisableFlee = 43;
constexpr int kCombatUseCover = 102;
constexpr uint64_t kTaskTurnPedToFaceEntity = 0xEEACAC53A52DC2BFull; // (ped, whom, -1 for good, 0, 0, 0)

// How much of the world's time an act told while the world stands is let run: the two turn to each other, one falls.
constexpr float kActPoseSeconds = 1.0f;

void TellPart(DuoPart part, const natives::Entity& ped, const natives::Entity& other) {
  using natives::Args;
  using natives::Call;
  game::Freeze(ped, false);
  Call(kClearPedTasksNow, Args().E(ped).B(true).B(false));
  switch (part) {
    case DuoPart::Attack: Call(kTaskCombatPed, Args().E(ped).E(other).U(0).I(16).I(0).I(0)); break;
    case DuoPart::Cower: Call(kTaskCower, Args().E(ped).I(-1).E(other).I(0)); break;
    case DuoPart::Flee: Call(kTaskFleePed, Args().E(ped).E(other).I(100).I(-1)); break;
    case DuoPart::Frightened: Call(kTaskIntimidated, Args().E(ped).E(other).I(0).B(true).B(false).B(false).B(false).B(false)); break;
    case DuoPart::KnockedOut: Call(kTaskKnockedOut, Args().E(ped).I(-1).B(false)); break;
    case DuoPart::Watch: Call(kTaskTurnPedToFaceEntity, Args().E(ped).E(other).I(-1).F(0).F(0).F(0)); break;
  }
}

// On the script thread: two actors in an act are told their parts once (and again after a mark of
// theirs moved: put on a mark a ped stands still), and those of an act that was stopped stand on
// their marks again. An act whose other actor is gone is over.
void KeepActs() {
  // The film's acts (clips, core/act_clips.h): an actor inside one is in it, one whose act's clip is over is back on its
  // mark. An act started by hand ends when the film plays: it was only to be seen (it never ended before 2026-12-17,
  // and the two stayed in it through every play).
  std::map<int, ActPart> film_acts = ActsAt(g_doc->shot(), static_cast<double>(g_doc->scene_frame()));
  // One that begins with a video's first frame begins with it, not while the video gets ready: a fight would be half
  // over by then. One that began before is taken up meanwhile, as under a playhead put inside its clip, and from its
  // marks: the pass for the video's sound, or a play before it, left a chase tens of metres on.
  static int ready_ticks = 0, ready_frame = -1;
  // In a freeze of the shot too, but only after that pass: until then they are as the paused picture has them.
  // While it waits for what the film threw the world runs on for many seconds: nobody is in an act through
  // that, and it is told from its beginning afterwards, though the film's frame is the same.
  // The same while the world runs right before a video's first picture.
  const bool throws = g_export_throws.load() || g_video_warms.load();
  const bool gets_ready = throws || VideoGetsReady() || (g_exporting.load() && g_video_waits.load() && g_video_played.load() && !StoodByHand());
  ready_ticks = gets_ready && !throws && ready_frame == g_doc->scene_frame() ? ready_ticks + 1 : 0;
  ready_frame = g_doc->scene_frame();
  if (gets_ready) {
    for (auto part = film_acts.begin(); part != film_acts.end();) {
      const bool first = VideoGetsReady() && part->second.start >= g_doc->scene_frame();
      part = ready_ticks <= kMarkStandsFrames || first ? film_acts.erase(part) : std::next(part);
    }
  }
  for (auto& [item_id, lease] : g_leases) {
    const auto part = film_acts.find(item_id);
    if (part != film_acts.end()) {
      if (!lease.act_film || lease.act != part->second.id || lease.act_partner != part->second.partner ||
          lease.act_leads != part->second.leads) {
        lease.act = part->second.id;
        lease.act_partner = part->second.partner;
        lease.act_leads = part->second.leads;
        lease.act_told = false;
        lease.act_ending = false;
        lease.act_film = true;
        lease.scene_hand = 0;
        log::Pass("act: actor %d %s \"%s\" with actor %d at frame %d", item_id, part->second.leads ? "leads" : "follows",
                  part->second.id.c_str(), part->second.partner, g_doc->scene_frame());
      }
    } else if (lease.act_film) {
      lease.act_film = false;
      if (!lease.act.empty()) {
        lease.act.clear();
        lease.act_ending = true;
        log::Pass("act: actor %d's act is over at frame %d, back on its mark", item_id, g_doc->scene_frame());
      }
    } else if (!lease.act.empty() && g_doc->playing()) {
      lease.act.clear();
      lease.act_ending = true;
      log::Pass("act: actor %d's act started by hand ends: the film plays", item_id);
    }
  }
  for (auto& [item_id, lease] : g_leases) {
    actors::Actor actor;
    const bool there = actors::Find(lease.actor, &actor) && actor.there;
    if (!lease.act.empty()) {
      const auto other = g_leases.find(lease.act_partner);
      if (other == g_leases.end() || other->second.act != lease.act || other->second.act_partner != item_id) {
        lease.act.clear();
        lease.act_ending = true;
      }
    }
    if (lease.act_ending) {
      lease.act_ending = false;
      lease.act_told = false;
      lease.scene_still = -1;   // a scene waits until it stands on its mark again (KeepScenes)
      if (there && !lease.perched) {
        scenes::Stop(actor.ped);
        actors::Move(lease.actor, lease.mark, lease.heading);
      }
      continue;
    }
    if (lease.act.empty() || lease.act_told || !there || lease.ride != Lease::Ride::None || lease.at_store || lease.perched ||
        lease.climbing) {
      continue;
    }
    const DuoAct* act = FindDuoAct(lease.act);
    actors::Actor partner;
    const Lease& other = g_leases[lease.act_partner];
    if (!act || !actors::Find(other.actor, &partner) || !partner.there) continue;
    TellPart(lease.act_leads ? act->first : act->second, actor.ped, partner.ped);
    lease.act_told = true;
    // Told while the world stands (the playhead put inside its clip): the world runs a moment so the two take it up.
    // Not in a video's frames, which alone move the world: everyone else would be that much ahead.
    if (lease.act_film && (!g_exporting.load() || g_video_waits.load())) RunTheWorldFor(kActPoseSeconds, "an act told while it stands is taken up");
  }
}

// On the script thread: the game walks each actor whose time is inside a walk while the film goes
// at the world's own pace (played, or made into a video), sent off and stopped as the follower says
// (core/walk_plan.h), and told each tick where its plan has it, so that it keeps to the timeline
// (plugin/walker.h Steer). A walk the game makes no way on is the plan's: the ped is moved along it
// by KeepCast, as it is while the film's time stands or is moved by hand.
// --- people in vehicles (core/ride.h) ---------------------------------------------------------------

// A model's places tried one after the other with an actor's ped, out of sight: the game counts places
// on the roof, the bonnet and the boot as seats, and only how high a ped sits there tells them from the
// cabin's (core/ride.h CabinSeats).
struct SeatProbe {
  int item = 0;           // the actor whose ped tries them; 0: none is under way
  uint64_t vehicle = 0;   // the fleet's
  std::string model;
  int places = 0;
  int place = 0;          // the one the ped is on now
  int waited = 0;         // ticks since it was put there
  std::vector<float> heights;
};
SeatProbe g_seat_probe;
constexpr int kProbeTicks = 3;          // a ped's place is the seat's some ticks after it was put there
constexpr int kMostPlaces = 10;
constexpr DWORD kGetsInMs = 9000;       // a ped that is not in its seat by then is put there
constexpr double kGetsInWithin = 6.0;   // seconds after the frame it rides from in which it still gets in by itself
constexpr float kGetsInFrom = 15.0f;    // and from no further than this, metres
// Out the same way: the film playing through the frame it gets out at, within this many seconds of it, has
// it get out with the game's own move (TASK_LEAVE_ANY_VEHICLE), given this long before it is put out.
constexpr double kGetsOutWithin = 2.0;
constexpr DWORD kGetsOutMs = 6000;
constexpr DWORD kSeatIsLeftMs = 500;   // a seat another of the film's people has is waited for this long
constexpr float kRunsFrom = 5.0f;       // from further than this it runs to the door
// A drive goes, for those who are getting in, from this speed on (metres a second): a recorded car rocks
// as the person gets in, which is no setting off (an actor was put on its seat at once for it, 2026-12-16).
constexpr float kSetsOff = 0.5f;
uint64_t g_seat_ticks = 0;

// Out of its seat: KeepCast puts it where the film has it on foot, which takes a ped out of a vehicle at once.
void LeaveSeat(Lease* lease, const natives::Entity& ped) {
  if (lease->ride != Lease::Ride::None) game::LetGoFromSeat(ped, lease->ride_leaned);
  lease->ride = Lease::Ride::None;
  lease->ride_leaned = false;
  lease->ride_vehicle = 0;
  lease->placed = false;
  lease->scene_still = 0;
}

// Actors on the film's vehicles (core/car_perch.h, Item::perch): Measured that day: a ped whose clip is
// anchored inside a vehicle's body is pushed out of it and its clip ends (once it was flung 100 m away and 80 m up);
// fastened to the vehicle (ATTACH_ENTITY_TO_ENTITY, as Kerosene's spooner.cpp fastens things, no collision) and
// playing its clip where it is (not anchored), it sits on the hood, the trunk or the roof's edge, stands on the roof,
// leans on the hood, as the game's own people do, and goes along with the vehicle.
constexpr uint64_t kAttachEntityToEntity = 0x54F86920946442C7ull;   // Kerosene's spooner.cpp applyAttach
constexpr uint64_t kDetachEntity = 0x4071352C9B321629ull;           // (entity, false, false): spooner.cpp
constexpr uint64_t kIsEntityAttached = 0x40A63F48119529C5ull;       // (entity) -> bool: spooner.cpp
constexpr DWORD kPerchLookedEvery = 500;    // ms: whether the game still has it fastened
constexpr DWORD kPerchSpotsAsked = 2000;    // ms the editor's ask for a vehicle's spots keeps its shape read


// Lines straight down onto the vehicle, every 0.2 m along its middle and every 0.1 m across its roof, and two at a
// door's height from its sides in: what they met of it, over the ground under it (core/car_perch.h ShapeFromLines).
bool ReadPerchShape(const vehicles::Vehicle& car, const float origin[3], float heading, VehicleShape* out, float* origin_up) {
  float ground[3] = {};
  const float down_from[3] = {origin[0], origin[1], origin[2]};
  const float down_to[3] = {origin[0], origin[1] - 4.0f, origin[2]};
  *origin_up = car.floor > 0 ? car.floor : 0.5f;
  if (game::Probe(down_from, down_to, ground, car.entity, 1 | 16)) *origin_up = origin[1] - ground[1];
  const float base[3] = {origin[0], origin[1] - *origin_up, origin[2]};
  int met_it = 0, met_other = 0;
  // Where a line meets this vehicle, over the ground; below 0 for none. A line that meets another vehicle first is
  // counted apart: should the game's answer not name the entity the way its handles do, every vehicle is taken.
  const auto line = [&](const float a[3], const float b[3], float hit[3]) -> int {
    uint64_t struck[2] = {};
    if (!game::Probe(a, b, hit, natives::Entity{}, 2, struck)) return 0;
    if (struck[0] == car.entity.a && struck[1] == car.entity.b) {
      ++met_it;
      return 1;
    }
    ++met_other;
    return 2;
  };
  const auto down = [&](float across, float along) -> std::pair<float, bool> {
    const float local[3] = {across, along, 0};
    float at[3] = {};
    PerchToWorld(local, base, heading, at);
    const float a[3] = {at[0], base[1] + 4.0f, at[2]};
    const float b[3] = {at[0], base[1] - 0.2f, at[2]};
    float hit[3] = {};
    const int met = line(a, b, hit);
    return met == 0 ? std::make_pair(-1.0f, false) : std::make_pair(hit[1] - base[1], met == 1);
  };
  const float half = std::max(1.5f, (car.length > 0 ? car.length : 5.0f) * 0.5f + 0.4f);
  const float step = 0.2f;
  const int count = static_cast<int>(std::ceil(half * 2 / step)) + 1;
  std::vector<std::pair<float, bool>> along_seen;
  for (int i = 0; i < count; ++i) along_seen.push_back(down(0, -half + static_cast<float>(i) * step));
  const bool any = met_it == 0 && met_other > 0;   // the answer names no entity as its handles do: any vehicle counts
  const auto keep = [&](const std::vector<std::pair<float, bool>>& seen) {
    std::vector<float> heights_kept;
    for (const auto& [height, own] : seen) heights_kept.push_back(own || any ? height : -1.0f);
    return heights_kept;
  };
  const std::vector<float> along = keep(along_seen);
  // The roof's middle, from the lines along, for the lines across and from the sides.
  VehicleShape first = ShapeFromLines(along, -half, step, {}, 0.1f, std::max(0.5f, car.width * 0.5f), *origin_up);
  if (!first.known) return false;
  std::vector<std::pair<float, bool>> across_seen;
  const float wide = std::max(0.8f, (car.width > 0 ? car.width : 2.0f) * 0.5f + 0.2f);
  for (float x = 0; x <= wide + 1e-3f; x += 0.1f) across_seen.push_back(down(x, first.roof_along));
  // Its body's half width at a door's height, from each side in.
  float side = 0;
  for (const float sign : {1.0f, -1.0f}) {
    const float outer[3] = {sign * (wide + 1.0f), first.roof_along, 0.85f};
    const float inner[3] = {0, first.roof_along, 0.85f};
    float a[3] = {}, b[3] = {}, hit[3] = {};
    PerchToWorld(outer, base, heading, a);
    PerchToWorld(inner, base, heading, b);
    if (line(a, b, hit) != 0) {
      const float dx = hit[0] - base[0], dz = hit[2] - base[2];
      // Across is along the vehicle's right: (cos h, 0, -sin h).
      side = std::max(side, std::fabs(dx * std::cos(heading) - dz * std::sin(heading)));
    }
  }
  if (side < 0.3f) side = std::max(0.5f, car.width * 0.5f);
  *out = ShapeFromLines(along, -half, step, keep(across_seen), 0.1f, side, *origin_up);
  std::string lines;
  char one[16];
  for (const float height : along) {
    std::snprintf(one, sizeof(one), "%s%.2f", lines.empty() ? "" : " ", height);
    lines += one;
  }
  log::Line("perch: the %s's lines along it from %.2f m, every %.1f m: %s", car.model.c_str(), -half, step, lines.c_str());
  if (out->known) {
    log::Line("perch: the %s's shape: front %.2f, back %.2f, side %.2f, hood %.2f, trunk %.2f, roof %.2f at %.2f (%.2f long, %.2f "
              "wide), origin %.2f up%s",
              car.model.c_str(), out->front, out->back, out->side, out->hood, out->trunk, out->roof, out->roof_along, out->roof_length,
              out->roof_side, out->origin_up, any ? "; the lines named no entity: every vehicle they met was taken" : "");
  }
  return out->known;
}

// The shape of the film's vehicle `vehicle_item` and its pose now, read when it is not known yet (only while the vehicle
// stands on its mark); null while it is not there or not known. A vehicle not there (being made anew, wrecked) offers no
// spots meanwhile (`posed` false: PerchSpots).
constexpr DWORD kPerchShapeSettles = 1500;   // ms from a door, the roof or a part changing to the shape read again
PerchShape* PerchShapeOf(int vehicle_item, vehicles::Vehicle* car) {
  const auto known = g_perch_shapes.find(vehicle_item);
  const auto gone = [&]() -> PerchShape* {
    if (known != g_perch_shapes.end()) known->second.posed = false;
    return nullptr;
  };
  const auto parked = g_parked.find(vehicle_item);
  if (parked == g_parked.end() || parked->second.vehicle == 0) return gone();
  if (!vehicles::Find(parked->second.vehicle, car) || !car->there || !car->entity.valid() || car->wrecked) return gone();
  const Item* item = VehicleItem(vehicle_item);
  if (!item) return gone();
  PerchShape& keep = g_perch_shapes[vehicle_item];
  if (keep.vehicle != parked->second.vehicle) {
    const DWORD asked = keep.asked;
    keep = PerchShape{};
    keep.vehicle = parked->second.vehicle;
    keep.asked = asked;
  }
  float origin[3] = {};
  float heading = 0;   // radians: an entity's heading is radians in this game (plugin/game.h)
  if (!game::Where(car->entity, origin, &heading)) return gone();
  const DWORD now = GetTickCount();
  const VehicleSwitches& switches = item->vehicle_switches;
  const bool same = keep.doors_open == switches.doors_open && keep.roof_down == switches.roof_down && keep.parts == item->parts;
  if (keep.shape.known && !same && keep.changed == 0) keep.changed = now;
  const bool again = keep.shape.known && keep.changed != 0 && now - keep.changed >= kPerchShapeSettles;
  if ((!keep.shape.known || again) && car->settled && now - keep.tried >= 1000) {
    float origin_up = 0;
    VehicleShape read;
    if (ReadPerchShape(*car, origin, heading, &read, &origin_up)) {
      keep.shape = read;
      // What it was read with: a change from here on is seen again.
      keep.doors_open = switches.doors_open;
      keep.roof_down = switches.roof_down;
      keep.parts = item->parts;
      keep.changed = 0;
    } else {
      keep.tried = now;   // tried again in a second; an old shape is kept meanwhile
    }
  }
  if (!keep.shape.known) return gone();
  keep.ground[0] = origin[0];
  keep.ground[1] = origin[1] - keep.shape.origin_up;
  keep.ground[2] = origin[2];
  keep.heading = heading;
  keep.posed = true;
  return &keep;
}

// Off the vehicle: unfastened, its pose ended, and KeepCast puts it on its mark.
void Unperch(Lease* lease, const natives::Entity* ped, int item_id, const char* why) {
  if (!lease->perched) return;
  if (ped && ped->valid()) {
    natives::Call(kDetachEntity, natives::Args().E(*ped).B(false).B(false));
    performances::Stop(*ped);
  }
  log::Line("perch: actor %d is off the vehicle (%s)", item_id, why);
  lease->perched = false;
  lease->perch_vehicle = 0;
  lease->perch_spot.clear();
  lease->perf = PerformanceTell{};
  lease->perf_tells = 0;
  lease->perf_upper = false;
  lease->stand = PerformanceTell{};
  lease->stand_waits = true;
  lease->placed = false;
}

void KeepPerches() {
  const Shot& shot = g_doc->shot();
  const DWORD now = GetTickCount();
  // Vehicles no longer in the film are forgotten (one made anew is read again: PerchShapeOf).
  for (auto it = g_perch_shapes.begin(); it != g_perch_shapes.end();) {
    if (g_parked.count(it->first) == 0 && now - it->second.asked >= kPerchSpotsAsked) {
      it = g_perch_shapes.erase(it);
    } else {
      ++it;
    }
  }
  // The shapes the editor asks for (an actor dragged near a vehicle): read, and their poses kept up.
  for (auto& [vehicle_item, keep] : g_perch_shapes) {
    vehicles::Vehicle car;
    if (now - keep.asked < kPerchSpotsAsked) PerchShapeOf(vehicle_item, &car);
  }
  for (auto& [item_id, lease] : g_leases) {
    actors::Actor actor;
    const Item* item = ActorItem(item_id);
    const bool there = item && actors::Find(lease.actor, &actor) && actor.there;
    const Item* on = there ? VehiclePerchedOn(shot, *item) : nullptr;
    const PerchKind* kind = on ? FindPerch(item->perch_spot) : nullptr;
    vehicles::Vehicle car;
    PerchShape* keep = kind && !lease.dead && lease.ride == Lease::Ride::None && !lease.put_away && !lease.at_store
                           ? PerchShapeOf(on->id, &car)
                           : nullptr;
    if (!keep || !PerchFits(*kind, keep->shape)) {
      // Its vehicle not there yet (or its shape not read): it waits on its mark. Else it is off.
      if (lease.perched) {
        Unperch(&lease, there ? &actor.ped : nullptr, item_id,
                !kind ? "the film has it on foot" : !keep ? "its vehicle is not there, or it is busy" : "the vehicle has no such spot");
      }
      continue;
    }
    const PerchPlace place = PlaceOn(*kind, keep->shape, actor.feet_below);
    const float at[4] = {place.across, place.along, place.up, place.turn};
    bool tell = !lease.perched || lease.perch_vehicle != keep->vehicle || lease.perch_spot != item->perch_spot ||
                std::memcmp(at, lease.perch_at, sizeof(at)) != 0;
    // The game may have let it go (its own doing, or a clear of the ped's tasks): looked at twice a second.
    if (!tell && now - lease.perch_checked >= kPerchLookedEvery) {
      lease.perch_checked = now;
      if (!natives::Call(kIsEntityAttached, natives::Args().E(actor.ped)).Bool()) {
        log::Line("perch: actor %d was let go of the %s: fastened again", item_id, on->name.c_str());
        tell = true;
      }
    }
    if (tell) {
      if (lease.scene_told) {
        scenes::Stop(actor.ped);
        lease.stand_waits = true;
      }
      lease.scene_told = lease.scene_leaving = 0;
      game::Freeze(actor.ped, false);
      if (natives::Call(kIsEntityAttached, natives::Args().E(actor.ped)).Bool()) {
        natives::Call(kDetachEntity, natives::Args().E(actor.ped).B(false).B(false));
      }
      natives::Vec3 offset;
      offset.x = place.across;
      offset.y = place.along;
      offset.z = place.up;
      natives::Vec3 turn;
      turn.z = place.turn;   // radians, as this build's entities take them
      natives::Call(kAttachEntityToEntity, natives::Args()
                                               .E(actor.ped)
                                               .E(car.entity)
                                               .I(0)
                                               .V(offset)
                                               .V(turn)
                                               .B(false)
                                               .B(false)
                                               .B(false)
                                               .B(false)
                                               .I(2));
      const bool fresh = !lease.perched || lease.perch_vehicle != keep->vehicle || lease.perch_spot != item->perch_spot;
      lease.perched = true;
      lease.perch_vehicle = keep->vehicle;
      lease.perch_spot = item->perch_spot;
      std::memcpy(lease.perch_at, at, sizeof(at));
      lease.perch_woman = game::Male(actor.ped) == 0;
      lease.perch_checked = now;
      lease.placed = true;
      lease.loose = false;
      lease.landing = false;
      // Its pose is told anew where it is now (KeepStanding).
      if (fresh) {
        lease.stand = PerformanceTell{};
        lease.perf = PerformanceTell{};
        lease.perf_tells = 0;
        lease.perf_upper = false;
      }
      log::Pass("perch: actor %d on the %s: %s, at (%.2f across, %.2f along, %.2f up, turned %.2f)", item_id, on->name.c_str(), kind->name,
                place.across, place.along, place.up, place.turn);
    }
    float marker[3] = {};
    PerchMarker(*kind, keep->shape, marker);
    PerchToWorld(marker, keep->ground, keep->heading, lease.perch_place);
    lease.perch_heading = keep->heading + place.turn;
    // Fastened, it is where the film has it: a keeper that let it go (a weapon move ended, a preview played through)
    // left `placed` false for KeepCast, which passes over a perched actor.
    lease.placed = true;
  }
}

// On the script thread: out of the vehicle and beside the door of its `seat`, where it is now. False when it is gone.
bool PutBesideTheSeat(const natives::Entity& ped, const natives::Entity& car, int seat) {
  float at[3] = {}, turn[3] = {};
  if (!game::Origin(car, at) || !game::Turn(car, turn)) return false;
  const float side = seat % 2 == 0 ? 2.0f : -2.0f, back = seat / 2 * 1.0f;
  const float beside[3] = {at[0] - std::cos(turn[2]) * side + std::sin(turn[2]) * back, at[1] + 0.6f,
                           at[2] + std::sin(turn[2]) * side + std::cos(turn[2]) * back};
  game::LetGoFromSeat(ped, false);
  game::Put(ped, beside, turn[2]);
  return true;
}

// Nor does the street ride along in a vehicle the film's people sit in. Told every few ticks, also while the film is held.
void KeepTheStreetOffItsSeats() {
  std::set<uint64_t> sat_in;
  for (const auto& [item_id, lease] : g_leases) {
    if (lease.ride != Lease::Ride::None && lease.ride_vehicle != 0) sat_in.insert(lease.ride_vehicle);
  }
  for (const uint64_t fleet : sat_in) {
    vehicles::Vehicle car;
    if (vehicles::Find(fleet, &car) && car.of_the_game && car.there) population::SeatsOfTheFilm(car.entity);
  }
}

// On the script thread: each actor that rides at the playhead is in its seat (core/ride.h). While the
// film plays at the world's own pace and comes to the frame an actor rides from, the actor gets in by
// itself with the game's own moves (it is near the vehicle then: it walked there, or stands there); in
// every other case, and when the drive sets off before it sits, it is put on the seat at once. An actor
// whose time is before that frame, or whose vehicle is gone, is on its feet where the film has it. The
// frame it gets out at, played through with the vehicle standing, has it get out with the game's own move
// and stay where that leaves it; scrubbed past, it is on its feet beside the door at once.
void KeepSeats() {
  ++g_seat_ticks;
  if (g_seat_probe.item != 0 && g_leases.count(g_seat_probe.item) == 0) g_seat_probe = SeatProbe{};
  const Shot& shot = g_doc->shot();
  const int frame = static_cast<int>(MomentToShow(g_doc->scene_time()));   // one who gets in at a video's first frame does so in it
  const int fps = std::max(1, g_doc->film().fps);
  const bool world = !WorldStands() && std::fabs(g_world_speed - 1.0f) < 0.01f;
  const bool plays = world && FilmRuns();
  // The world's time: a video's runs at a tenth of its pace, and by the wall's clock everyone sat after half a second.
  const double now = g_world_clock.ms();
  // The person's character in a vehicle the film seats its own people in (after a recording it sits at
  // the wheel the recording's actor has): out and beside it, where it is hidden like anywhere else. It
  // stayed at the wheel until the frame the actor got in at, and the game showed its radar (2026-12-16).
  if (g_seat_ticks % 10 == 0) {
    const uint64_t own = vehicles::IdOf(game::VehicleOf(game::Player()));
    for (const auto& [vehicle_item, parked] : g_parked) {
      if (own == 0 || parked.vehicle != own) continue;
      const bool seats_people = std::any_of(shot.items.begin(), shot.items.end(), [&](const Item& one) {
        return one.kind == ItemKind::Actor && RidesIn(one, vehicle_item);
      });
      if (seats_people) vehicles::PersonOut(own);
    }
    KeepTheStreetOffItsSeats();
  }
  // One of the game's own, on a seat.
  const auto of_the_game = [](const natives::Entity& ped) {
    if (!ped.valid() || ped == game::Player()) return false;
    const std::vector<actors::Actor> cast = actors::List();
    return std::none_of(cast.begin(), cast.end(), [&](const actors::Actor& actor) { return actor.ped == ped; });
  };
  for (auto& [item_id, lease] : g_leases) {
    actors::Actor actor;
    const Item* item = ActorItem(item_id);
    const bool there = item && actors::Find(lease.actor, &actor) && actor.there;
    if (lease.put_away) {
      if (g_street_away) continue;   // the camera is going: the job that puts it out of sight is still to come
      // Back from a recording: solid and in sight again, and where the film has it.
      lease.put_away = false;
      if (there) {
        game::Collides(actor.ped, true);
        game::Show(actor.ped, lease.visible);
      }
      LeaveSeat(&lease, actor.ped);
    }
    // Dressed in the store (KeepStore), it stands there: the ride is the set's, for when it is back.
    if (lease.at_store) continue;
    // The ride that matters now (core/ride.h RideNear): the one it is in, else the last it got out of, else
    // its first.
    Ride ride_now;
    const Item* ridden = item && RideNear(shot, *item, frame, &ride_now) ? VehicleItem(ride_now.vehicle) : nullptr;
    if (!ridden) lease.seat_problem.clear();
    // The vehicle it rides in at some time of the film, as the game has it.
    vehicles::Vehicle car;
    uint64_t fleet = 0;
    if (there && ridden) {
      const auto parked = g_parked.find(ridden->id);
      fleet = parked == g_parked.end() ? 0 : parked->second.vehicle;
      if (fleet == 0 || !vehicles::Find(fleet, &car) || !car.there || !car.entity.valid()) fleet = 0;
    }
    Riding riding;
    const bool rides_now = fleet != 0 && lease.placed && RidesAt(shot, *item, frame, &riding) && (car.settled || lease.ride_vehicle == fleet);
    const int game_seat = riding.seat - 1;   // the game counts from -1, the driver's
    int known = fleet != 0 ? CabinSeatsKnown(car.model) : 0;
    const bool goes = fleet != 0 && vehicles::DriveSpeed(fleet) > kSetsOff;
    // Whether it would get in by itself now: the film plays, and has just come to the frame it rides from.
    // (Not one who did so in the recording, and moves as in it: they only have to sit.)
    const bool gets_in = plays && !goes && ridden && ride_now.from > 0 && frame < ride_now.from + kGetsInWithin * fps &&
                         !RealUpTo(lease.real.spans, ride_now.from, RideReach(*item, fps));
    // And out: the film plays, and has just come to the frame it gets out at.
    const bool gets_out = plays && !goes && fleet != 0 && ridden && ride_now.until >= 0 && frame >= ride_now.until &&
                          frame < ride_now.until + kGetsOutWithin * fps && !RealFrom(lease.real.spans, ride_now.until, RideReach(*item, fps));

    if (lease.ride == Lease::Ride::Probing) {
      SeatProbe& probe = g_seat_probe;
      if (fleet == 0 || probe.item != item_id || probe.vehicle != fleet) {
        if (probe.item == item_id) probe = SeatProbe{};
        if (there) game::Show(actor.ped, lease.visible);
        LeaveSeat(&lease, actor.ped);
        continue;
      }
      if (probe.waited == 0) game::Seat(actor.ped, car.entity, probe.place - 1);
      if (++probe.waited < kProbeTicks) continue;
      float at[3] = {};
      probe.heights.push_back(game::Where(actor.ped, at, nullptr) ? at[1] : std::nanf(""));
      probe.waited = 0;
      if (++probe.place < probe.places) continue;
      const int cabin = std::max(1, CabinSeats(probe.heights));
      g_cabin_seats[probe.model] = cabin;
      log::Line("seats: the %s has %d seats in its cabin, of the %d places the game counts on it", probe.model.c_str(), cabin, probe.places);
      probe = SeatProbe{};
      game::Show(actor.ped, lease.visible);
      if (rides_now && riding.seat < cabin && !gets_in) {
        // Straight onto its seat: on its feet for a tick between it would be seen beside the vehicle.
        game::Seat(actor.ped, car.entity, game_seat);
        lease.ride = Lease::Ride::In;
        lease.ride_vehicle = fleet;
        lease.ride_seat = riding.seat;
      } else {
        LeaveSeat(&lease, actor.ped);
      }
      continue;
    }
    // The cabin's seats of this model are not known: its places are tried with this ped, when nobody sits
    // in the vehicle and it stands. Ahead of time while the film stands (the actor is out of sight for
    // some twenty ticks: an actor that was to get in by itself was put on its seat after them instead,
    // 2026-12-16); while it plays, only for a seat that may not be there (the driver's always is).
    if (fleet != 0 && known == 0 && g_seat_probe.item == 0 && lease.placed && car.settled && !goes &&
        (lease.ride == Lease::Ride::None || lease.ride == Lease::Ride::Waiting) && !walker::Busy(lease.actor) &&
        (!plays || (rides_now && riding.seat > 0))) {
      const int places = std::min(kMostPlaces, game::PlacesOn(ModelKey(car.model)));
      if (places <= 0) {
        g_cabin_seats[car.model] = kMostSeats;   // the game does not say: nothing is refused
        log::Line("seats: the game counts no places on a %s: any seat is tried", car.model.c_str());
      }
      bool empty = places > 0;
      for (int place = 0; place < places && empty; ++place) empty = !game::InSeat(car.entity, place - 1).valid();
      if (empty) {
        g_seat_probe = SeatProbe{};
        g_seat_probe.item = item_id;
        g_seat_probe.vehicle = fleet;
        g_seat_probe.model = car.model;
        g_seat_probe.places = places;
        if (lease.scene_told) scenes::Stop(actor.ped);
        game::Show(actor.ped, false);
        lease.ride = Lease::Ride::Probing;
        lease.ride_vehicle = fleet;
        lease.landing = false;
        lease.loose = false;
        continue;
      }
    }
    bool wants = rides_now;
    if (wants && known > 0 && riding.seat >= known) {
      lease.seat_problem = "The " + ridden->name + " has " + (known == 1 ? std::string("one seat") : std::to_string(known) + " seats") +
                           ": " + item->name + " stays on foot.";
      wants = false;
    } else if (wants) {
      lease.seat_problem.clear();
      // The game puts nobody on a seat that is taken.
      if (car.of_the_game && lease.ride != Lease::Ride::In) {
        const natives::Entity on_it = game::InSeat(car.entity, game_seat);
        if (of_the_game(on_it) && !population::LeavesTheSeat(on_it)) {
          lease.seat_problem = "Somebody the game needs there has the seat in the " + ridden->name + ": " + item->name + " stays on foot.";
          wants = false;
        }
      }
    }
    if (!wants && lease.ride == Lease::Ride::In && lease.ride_vehicle == fleet && gets_out) {
      // Out with the game's own move: the door, the step down.
      game::Freeze(actor.ped, false);
      game::GetOut(actor.ped);
      lease.ride = Lease::Ride::GettingOut;
      lease.ride_since = now;
      log::Line("seats: actor %d gets out of the %s", item_id, ridden->name.c_str());
      continue;
    }
    if (!wants && lease.ride == Lease::Ride::GettingOut) {
      // Out, or the game gave up, or the film was stopped or moved: on its feet, where it stands if that is
      // near where the film has it (KeepCast, lease.landing), else put there.
      const bool out = !game::VehicleOf(actor.ped).valid();
      // Not once a clip has them beside the vehicle and on their way: late out, they would be a step behind it.
      if (!out && plays && now - lease.ride_since < kGetsOutMs && fleet != 0 && !CarriedAt(*PlanNow(*item), frame)) continue;
      lease.ride = Lease::Ride::None;
      lease.ride_vehicle = 0;
      lease.scene_still = 0;
      lease.landing = out;
      if (out) {
        // Where the game left it, until KeepCast or a walk has it: its mark was where it got in.
        std::memcpy(lease.mark, actor.position, sizeof(lease.mark));
        lease.loose = true;
        lease.from_walk = false;
        lease.landed_for = kLandsWithin;
        lease.faces = NAN;
      } else {
        game::LetGoFromSeat(actor.ped, lease.ride_leaned);
        lease.placed = false;
      }
      lease.ride_leaned = false;
      log::Line("seats: actor %d is %s", item_id, out ? "out" : "put out");
      continue;
    }
    if (!wants) {
      // On the way into its seat by itself it was let go: held again where the film has it.
      if (lease.ride != Lease::Ride::None || lease.ride_vehicle != 0) LeaveSeat(&lease, actor.ped);
      continue;
    }
    if (lease.ride == Lease::Ride::None || lease.ride_vehicle != fleet || lease.ride_seat != riding.seat) {
      lease.ride = Lease::Ride::Waiting;
      lease.ride_vehicle = fleet;
      lease.ride_seat = riding.seat;
      lease.ride_since = now;
      lease.landing = false;
      lease.loose = false;
      if (lease.scene_told) scenes::Stop(actor.ped);
    }
    switch (lease.ride) {
      case Lease::Ride::None:
      case Lease::Ride::Probing:
        break;
      case Lease::Ride::Waiting: {
        // The game still walks it: the follower halts it first (KeepWalks; the walker's own next step
        // would take a task given now away again).
        if (walker::Busy(lease.actor)) break;
        // The person's character on that seat: the film's people have the film's seats.
        if (game::InSeat(car.entity, game_seat) == game::Player()) {
          vehicles::PersonOut(fleet);
          break;
        }
        // Another of the film's people has it. While the film plays, one who is just leaving it has a moment for that. Else
        // they make room now, and their own turn puts them where the film has them: two who changed seats in a film that
        // stands waited for each other for good.
        if (const natives::Entity on_it = game::InSeat(car.entity, game_seat); on_it.valid() && !(on_it == actor.ped)) {
          const auto other = std::find_if(g_leases.begin(), g_leases.end(), [&](const auto& one) {
            actors::Actor someone;
            return actors::Find(one.second.actor, &someone) && someone.ped == on_it;
          });
          if (other != g_leases.end()) {
            if (other->second.ride == Lease::Ride::Probing) break;   // it tries the places, and is on the next in a moment
            const bool leaves = other->second.ride == Lease::Ride::In || other->second.ride == Lease::Ride::GettingOut;
            if (plays && leaves && !game::Down(on_it) && now - lease.ride_since < kSeatIsLeftMs) break;
            PutBesideTheSeat(on_it, car.entity, riding.seat);
          } else if (car.of_the_game && population::LeavesTheSeat(on_it) && PutBesideTheSeat(on_it, car.entity, riding.seat)) {
            population::HideOffTheSeat(on_it, car.entity, riding.seat);
          }
        }
        const float away = std::hypot(actor.position[0] - car.position[0], actor.position[2] - car.position[2]);
        if (gets_in && away < kGetsInFrom) {
          game::Freeze(actor.ped, false);
          game::GetIn(actor.ped, car.entity, game_seat, static_cast<int>(kGetsInMs), away > kRunsFrom ? 2.0f : 1.0f);
          lease.ride = Lease::Ride::GettingIn;
          lease.ride_since = now;
        } else {
          game::Seat(actor.ped, car.entity, game_seat);
          lease.ride = Lease::Ride::In;
        }
        break;
      }
      case Lease::Ride::GettingIn:
        if (game::InSeat(car.entity, game_seat) == actor.ped) {
          lease.ride = Lease::Ride::In;
        } else if (!plays || now - lease.ride_since > kGetsInMs || goes) {
          // The film stands, the game gave up, or the drive sets off: it sits now.
          game::Seat(actor.ped, car.entity, game_seat);
          lease.ride = Lease::Ride::In;
        }
        break;
      case Lease::Ride::GettingOut:
        // The film was put back into the ride while it got out: in its seat again.
        game::Seat(actor.ped, car.entity, game_seat);
        lease.ride = Lease::Ride::In;
        break;
      case Lease::Ride::In:
        lease.ride_leaned = lease.ride_leaned || game::Leans(actor.ped);
        // Still there, about once a second: a ped the game took out of its seat is put back.
        if ((g_seat_ticks + static_cast<uint64_t>(item_id)) % 30 == 0 && !(game::InSeat(car.entity, game_seat) == actor.ped)) {
          game::Seat(actor.ped, car.entity, game_seat);
        }
        break;
    }
  }
}

// --- a take's climbs and vaults (core/climbs.h) ---------------------------------------------------------------

constexpr double kClimbReadyAhead = 4.0;   // seconds before a climb its anchor is made and its clip asked for
constexpr float kClimbBlendIn = 2.0f;      // the clip's (clip_player.h: 0 at once, 8 some tenths of a second)
constexpr float kClimbMoved = 0.003f;      // metres, or radians: the attach is made again when it is further off
constexpr uint64_t kClipHolds = 2;         // clip_player.h ClipAsk::flags: stands on its last moment past its end
constexpr double kClimbSlowest = 0.5;      // the clip's rate, fitted to how long the person's climb took
constexpr double kClimbFastest = 2.0;

// The climb is over (or the film left it): the actor is let go of where it is, on what it climbed onto, its clip ended;
// the walk takes it on from there, or KeepCast puts it where the film has it.
void LetGoOfTheClimb(Lease* lease, int item_id) {
  if (!lease->climbing) return;
  actors::Actor actor;
  if (actors::Find(lease->actor, &actor) && actor.there) {
    if (natives::Call(kIsEntityAttached, natives::Args().E(actor.ped)).Bool()) {
      natives::Call(kDetachEntity, natives::Args().E(actor.ped).B(false).B(false));
    }
    natives::Call(kClearPedTasksNow, natives::Args().E(actor.ped).B(true).B(false));
  }
  log::Line("climbs: actor %d is done with its climb", item_id);
  lease->climbing = false;
  lease->climb_walk = -1;
  lease->climb_index = -1;
  lease->climb_told = -1;
  lease->placed = false;
}

// On the script thread, before KeepWalks: each actor whose take is in a climb at the playhead is fastened to its anchor
// (a hidden stand-in where the climb begins, made a few seconds ahead), where the person was at that moment, playing the
// game's clip for the climb from that moment of it; the walk is not the game's
// meanwhile, and the actor is let go of where the climb ends.
float WorldPerFilm();
void KeepClimbs() {
  const int fps = std::max(1, g_doc->film().fps);
  const GaitTable gaits = MeasuredGaits();
  const double time = g_doc->scene_time();
  const bool moving = !WorldStands() && FilmRuns();
  for (auto& [item_id, lease] : g_leases) {
    const Item* item = ActorItem(item_id);
    bool any = false;
    if (item) {
      for (const Walk& walk : item->walks) any = any || !walk.climbs.empty();
    }
    actors::Actor actor;
    const bool free = any && lease.ride == Lease::Ride::None && !lease.put_away && !lease.perched && lease.act.empty() &&
                      !lease.act_ending && !lease.dead && !lease.aiming() && !lease.at_store && !lease.real.place;
    if (!free || !actors::Find(lease.actor, &actor) || !actor.there) {
      LetGoOfTheClimb(&lease, item_id);
      continue;
    }
    const std::shared_ptr<const ActorPlan> plan = PlanNow(*item);
    const Stand stand = StandByPlan(*item, *plan, time, fps, gaits);
    // The climb the playhead is in, else the next one of the walk it is in or the next walk with any: its anchor and
    // clip are made ready.
    int walk_index = -1, climb_index = -1, ready_walk = -1, ready_climb = -1;
    if (stand.walk >= 0 && stand.walk < static_cast<int>(item->walks.size())) {
      const Walk& walk = item->walks[static_cast<size_t>(stand.walk)];
      if (IsTake(walk)) {
        climb_index = ClimbAt(walk.climbs, stand.seconds);
        if (climb_index >= 0) walk_index = stand.walk;
        for (size_t c = 0; c < walk.climbs.size() && ready_climb < 0; ++c) {
          if (walk.climbs[c].until > stand.seconds && walk.climbs[c].from - stand.seconds < kClimbReadyAhead) {
            ready_walk = stand.walk;
            ready_climb = static_cast<int>(c);
          }
        }
      }
    }
    const std::vector<WalkBlock> blocks = BlocksByPlan(*item, *plan, fps, gaits);
    if (ready_climb < 0) {
      // A walk not begun yet whose first climb is near.
      for (size_t w = 0; w < item->walks.size() && w < blocks.size() && ready_climb < 0; ++w) {
        const Walk& walk = item->walks[w];
        if (walk.climbs.empty() || !IsTake(walk)) continue;
        const double at = blocks[w].start + walk.climbs.front().from * fps;
        if (at >= time && at - time < kClimbReadyAhead * fps) {
          ready_walk = static_cast<int>(w);
          ready_climb = 0;
        }
      }
    }
    if (climb_index < 0 && ready_climb < 0) {
      LetGoOfTheClimb(&lease, item_id);
      continue;
    }
    // The anchor stands where the climb (the one under way, else the next) begins, facing 0: its axes are the game's.
    const int anchor_walk = climb_index >= 0 ? walk_index : ready_walk;
    const int anchor_climb = climb_index >= 0 ? climb_index : ready_climb;
    if (anchor_walk >= static_cast<int>(blocks.size())) continue;
    const Walk& anchor_walk_of = item->walks[static_cast<size_t>(anchor_walk)];
    const WalkClimb& anchor_climb_of = anchor_walk_of.climbs[static_cast<size_t>(anchor_climb)];
    const WalkBlock& anchor_block = blocks[static_cast<size_t>(anchor_walk)];
    // While one is fastened to it, the anchor stays where it was.
    props::StandIn at;
    at.model = ModelKey(lease.kit);
    if (lease.climbing && lease.climb_walk == anchor_walk && lease.climb_index == anchor_climb) {
      at = lease.climb_anchor;
    } else {
      const OnPath begins = TakeAt(anchor_walk_of.take, anchor_block.from, anchor_block.from_heading, anchor_climb_of.from);
      for (int i = 0; i < 3; ++i) at.place[i] = begins.position[static_cast<size_t>(i)];
      at.heading = 0;
    }
    // Its clip's dictionary, asked for ahead.
    const int clip_index = FindClimbClip(anchor_climb_of.dict, anchor_climb_of.clip);
    const uint32_t dict = clip_player::Joaat(anchor_climb_of.dict);
    if (clip_index >= 0 && !clip_player::DictLoaded(dict)) clip_player::RequestDict(dict);
    const natives::Entity anchor = props::Anchor(-item_id, at);
    if (climb_index < 0) {
      LetGoOfTheClimb(&lease, item_id);
      continue;
    }
    if (!anchor.valid() || !game::Exists(anchor)) continue;   // not made yet: the actor goes on as it went
    const Walk& walk = item->walks[static_cast<size_t>(walk_index)];
    const WalkClimb& climb = walk.climbs[static_cast<size_t>(climb_index)];
    const WalkBlock& block = blocks[static_cast<size_t>(walk_index)];
    if (lease.climbing && (lease.climb_walk != walk_index || lease.climb_index != climb_index)) LetGoOfTheClimb(&lease, item_id);
    const bool fresh = !lease.climbing;
    if (fresh) {
      // The walk lets go of it first (the walker clears its tasks): its clip is told the tick after.
      walker::Halt(lease.actor);
      if (lease.scene_told) scenes::Stop(actor.ped);
      lease.scene_told = 0;
      lease.climbing = true;
      lease.climb_walk = walk_index;
      lease.climb_index = climb_index;
      lease.climb_told = -1;
      lease.climb_anchor = at;
      for (float& one : lease.climb_at) one = 1e9f;
      log::Line("climbs: actor %d climbs %.2f s into its take (%s %s)", item_id, stand.seconds, climb.dict.c_str(), climb.clip.c_str());
    }
    // Where the person was then, as the ped's middle, in the anchor's axes.
    const OnPath now = TakeAt(walk.take, block.from, block.from_heading, stand.seconds);
    float middle[3] = {now.position[0], now.position[1] + actor.feet_below, now.position[2]};
    float anchor_at[3] = {};
    float anchor_heading = 0;
    if (!game::Where(anchor, anchor_at, &anchor_heading)) continue;
    const natives::Vec3 to = game::ToGame(middle);
    const natives::Vec3 from = game::ToGame(anchor_at);
    const float dx = to.x - from.x, dy = to.y - from.y, dz = to.z - from.z;
    const float c = std::cos(anchor_heading), sn = std::sin(anchor_heading);
    const float offset[4] = {dx * c + dy * sn, -dx * sn + dy * c, dz, std::remainder(now.heading - anchor_heading, 6.2831853f)};
    bool moved = false;
    for (int i = 0; i < 4; ++i) moved = moved || std::fabs(offset[i] - lease.climb_at[i]) > kClimbMoved;
    if (moved || !natives::Call(kIsEntityAttached, natives::Args().E(actor.ped)).Bool()) {
      game::Freeze(actor.ped, false);
      if (natives::Call(kIsEntityAttached, natives::Args().E(actor.ped)).Bool()) {
        natives::Call(kDetachEntity, natives::Args().E(actor.ped).B(false).B(false));
      }
      natives::Vec3 place;
      place.x = offset[0];
      place.y = offset[1];
      place.z = offset[2];
      natives::Vec3 turn;
      turn.z = offset[3];
      natives::Call(kAttachEntityToEntity,
                    natives::Args().E(actor.ped).E(anchor).I(0).V(place).V(turn).B(false).B(false).B(false).B(false).I(2));
      // While the world stands the game draws it at its old height until some world time runs (KeepWorld runs it).
      if (!moving && std::fabs(offset[2] - lease.climb_at[2]) > 0.03f) actors::HeightChanged();
      std::memcpy(lease.climb_at, offset, sizeof(offset));
    }
    // Its clip from this moment of the climb: told once as the film plays through it, and again for each moment it is
    // put at while it stands (still there: rate 0); when it runs on from there, or stops; and when it goes round, or is put
    // elsewhere as it plays.
    if (clip_index < 0 || fresh || walker::Busy(lease.actor) || !clip_player::DictLoaded(dict)) continue;
    const double into = std::max(0.0, stand.seconds - climb.from);
    const bool elsewhere = ClimbPutElsewhere(std::exchange(lease.climb_seen, stand.seconds), stand.seconds);
    const bool tell = lease.climb_told < 0 || moving != lease.climb_runs || (moving && elsewhere) ||
                      (!moving && std::fabs(stand.seconds - lease.climb_told) > 0.5 / fps);
    if (!tell) continue;
    // The clip lasts as long as the person's climb did: its rate is made to fit (the game's clip for the climb was not
    // seen, and the one picked for it may be longer or shorter).
    const ClimbClip& one = ClimbClips()[static_cast<size_t>(clip_index)];
    const double lasts = std::max(0.1, static_cast<double>(climb.until - climb.from));
    clip_player::ClipAsk ask;
    ask.dict = dict;
    ask.clip = clip_player::Joaat(one.clip);
    ask.phase = static_cast<float>(std::clamp(into / lasts, 0.0, 0.999));
    // By the world's time, which the game plays it by.
    ask.rate = moving ? static_cast<float>(std::clamp(one.seconds / lasts, kClimbSlowest, kClimbFastest)) / WorldPerFilm() : 0.0f;
    ask.blend_in = lease.climb_told < 0 && into < 0.2 ? kClimbBlendIn : 0.0f;
    ask.flags = kClipHolds;
    std::string why;
    lease.climb_runs = moving;
    if (clip_player::Play(actor.ped, ask, &why)) {
      lease.climb_told = stand.seconds;
    } else {
      log::Line("climbs: actor %d's clip not played: %s", item_id, why.c_str());
      lease.climb_told = stand.seconds;   // not asked again every tick
    }
  }
}

constexpr double kSetsOffAhead = 0.6;   // seconds

// Whether the camera's picture has a person standing with its feet there (or near its edge), not too far to be seen:
// one it does not have is put on its plan each frame (core/game_walk.h KeepOnPlan).
bool SeenByTheCamera(const float feet[3]) {
  const fly::State flight = fly::Get();
  if (!flight.flying) return true;
  FlyPose pose;
  for (int i = 0; i < 3; ++i) pose.position[i] = flight.position[i];
  pose.yaw = flight.yaw;
  pose.pitch = flight.pitch;
  pose.roll = flight.roll;
  const CameraView view = ViewOf(pose, flight.fov >= 1.0f ? flight.fov : kLensWithoutOne);
  const float dx = feet[0] - view.position[0], dy = feet[1] - view.position[1], dz = feet[2] - view.position[2];
  if (dx * dx + dy * dy + dz * dz > 150.0f * 150.0f) return false;
  constexpr float kMargin = 0.2f;   // of the picture: about to come in
  for (const float up : {0.0f, 1.7f}) {
    const float point[3] = {feet[0], feet[1] + up, feet[2]};
    float u = 0, v = 0;
    if (PictureOf(view, g_picture_aspect, point, &u, &v) && u > -kMargin && u < 1.0f + kMargin && v > -kMargin && v < 1.0f + kMargin) {
      return true;
    }
  }
  return false;
}

void PutTheLastOfTheWay();
void PrepareStride(const TickSeconds& passed) {
  auto& pose = g_stride;
  const double frame = g_doc->scene_time();
  // Play Cine can cut straight to the middle of a run, even at quarter speed.
  // Prepare the same stride as a seek before letting the camera clock advance.
  // A pause/resume keeps its live task.
  const bool cuts_in = g_doc->cinematic() && g_doc->playing() && (!g_was_cinematic || pose.warming);
  // So does a video whose first frame is in the middle of a run: it opened on someone standing there. Found last of
  // all before that frame; one found while the film was paused there is kept.
  const bool exports = g_exporting.load(), waits = exports && g_video_waits.load();
  const bool opens = waits && g_video_opens.load();
  const bool opening = cuts_in || opens;
  if ((g_doc->playing() && !opening) || (exports && !waits) || g_taking || g_held.holding() ||
      (opens ? StoodByHand() : WorldStands()) || (!opening && (Scrubbing() || PreviewRuns() || g_idle_world_runs.load())) ||
      std::fabs(g_world_speed - 1.0f) >= .01f) {
    pose = {};
    return;
  }
  if (pose.serial != g_doc->serial() || pose.revision != g_doc->revision() || pose.frame != frame) {
    pose = {};
    pose.frame = frame;
    pose.serial = g_doc->serial();
    pose.revision = g_doc->revision();
    pose.coming = true;
    if (!opening) return;
  }
  // Who is on their way here; `coming` while one of them is still being made: looked at again.
  const auto collect = [&] {
    const int fps = std::max(1, g_doc->film().fps);
    pose.coming = false;
    for (const auto& item : g_doc->shot().items) {
      if (!item.marked || item.walks.empty() || item.kind != ItemKind::Actor) continue;
      const auto lease = g_leases.find(item.id);
      const bool due = lease == g_leases.end() && !item.kit.empty() && PersonNow(item) == NotMade::kAsk;
      if (!due && (lease == g_leases.end() || !lease->second.placed)) continue;
      if (!due && (lease->second.fell.now || RealBodyAt(item, lease->second.real.spans, frame, fps).inside)) continue;   // no stride to find
      const std::shared_ptr<const ActorPlan> plan = PlanNow(item);
      const Stand at = StandByPlan(item, *plan, frame, fps, MeasuredGaits());
      if (at.walk < 0 || at.metres < .1) continue;
      const Walk& walk = item.walks[at.walk];
      // A video's first frame has everyone who is on their way moving, a recording's people too; a paused one the
      // runners.
      const bool goes = IsTake(walk) ? opens && TakeSpeed(walk.take, at.seconds) > kTakeStands &&
                                           TakeSpeed(walk.take, at.seconds + kSetsOffAhead) > kTakeStands
                                     : opens || GaitAtSeconds(walk, at.seconds, fps) == Gait::Run;
      if (!goes) continue;
      if (due) pose.coming = true;
      else pose.runners.insert(item.id);
    }
    pose.wide = opens;
  };
  // Those an earlier look left out join (their ped was still being made, or only a video asks for them); the others keep
  // their stride.
  if ((pose.ready || pose.warming) && (pose.coming || (opens && !pose.wide)) && (!waits || opens) && !g_still_taking.load()) {
    const size_t had = pose.runners.size();
    collect();
    const bool joined = pose.runners.size() > had;
    if (joined) {
      pose.ready = false;
      pose.elapsed = 0;
      pose.warming = true;
    }
    if (joined || pose.ready) return;   // the new one has no walk yet: walker::Posed says nothing of it
  }
  if (waits && !opens) {
    pose.coming = pose.wide = false;   // looked at again as it opens
    if (pose.ready) return;
    pose.warming = false;
    pose.elapsed = 0;
    pose.runners.clear();
    return;
  }
  if (pose.ready || g_still_taking.load()) return;
  if (pose.warming) {
    pose.elapsed += static_cast<float>(passed.world);
    if (walker::Posed() || pose.elapsed >= 2.5f) {
      PutTheLastOfTheWay();   // the last step of their legs took them past the place they are held on
      pose.ready = true;
      pose.warming = false;
    }
    return;
  }
  pose.quiet += static_cast<float>(passed.real);
  if (!opening && pose.quiet < .12f) return;
  pose.quiet = 0;
  collect();
  pose.warming = !pose.runners.empty();
}

// Someone on their feet turned the way the film has them, `seconds` of it after they last were (core/game_walk.h
// TurnWithThePlan), from the way they were last given: what the game turned them by since, up to half a turn in a step, is none
// of the film's and is taken back whole. By their own steps they walked on 15 degrees off their way for as long as it was
// straight, and came to a stand 108 degrees off it (2026-12-22).
void TurnThem(Lease& lease, const natives::Entity& ped, float facing, float to, float seconds) {
  lease.faces = TurnWithThePlan(std::isfinite(lease.faces) ? lease.faces : facing, to, seconds);
  if (std::fabs(std::remainder(lease.faces - facing, 2 * kPi)) > 1e-4f) game::Face(ped, lease.faces);
}

// The height of what one stands on under someone whose feet are at `feet` or near it: False for nothing there, and for water
// too deep to stand in, which bears who swims in it. `planned`: the place is the plan's, whose straight line from one point
// of a walk to the next may be farther under a rise or over a dip than feet ever are.
bool GroundAtTheFeet(const float feet[3], const natives::Entity& ped, float* height, bool planned) {
  constexpr float kStandsIn = 1.2f;   // metres of water
  const auto look = [&](float over, float under, float hit[3]) {
    const float from[3] = {feet[0], feet[1] + over, feet[2]};
    const float to[3] = {feet[0], feet[1] - under, feet[2]};
    return game::Probe(from, to, hit, ped, game::kProbeStanding);
  };
  float hit[3] = {};
  if (!look(kGroundOverFeet, kGroundUnderFeet, hit) && !(planned && look(kGroundOverPlan, kGroundUnderPlan, hit))) return false;
  float surface = 0;
  if (game::Water(hit, hit[1], &surface) && surface - hit[1] > kStandsIn) return false;
  *height = hit[1];
  return true;
}

// Whether one who dies in a recording lay at a place of their take: their feet are kept a standing body's height under its
// middle, so those of one who lies are well under the ground. `ground`: its height there, else as it was.
bool LiesLow(const Item& item, const float feet[3], const natives::Entity& ped, float* ground) {
  constexpr float kUnderAtLeast = 0.45f, kUnderAtMost = 1.3f;   // metres
  if (item.dies_at < 0 || item.walks.empty() || !IsTake(item.walks.back())) return false;
  const float from[3] = {feet[0], feet[1] + kUnderAtMost, feet[2]};
  const float to[3] = {feet[0], feet[1] + kUnderAtLeast, feet[2]};
  float hit[3] = {};
  if (!game::Probe(from, to, hit, ped, game::kProbeFixed)) return false;
  *ground = hit[1];
  return true;
}

// Someone who lies there with their feet kept under the ground (Lease::Fell), about so far under it: put on it.
void OntoTheGroundOverThem(const float under, const natives::Entity& ped, float place[3]) {
  const float from[3] = {place[0], place[1] + under + 2 * kFellOnto, place[2]};
  const float to[3] = {place[0], place[1] - kFellOnto, place[2]};
  float hit[3] = {};
  if (game::Probe(from, to, hit, ped, game::kProbeFixed)) place[1] = hit[1];
}

// Those who fell in a take that is walked for want of their recorded movement, and lie on the ground at the playhead: hurt,
// or knocked over, whether they die in the film or not. It takes the way their feet came down (core/take_fall.h) and
// ground as high over them as they stood on before. Everyone else stands or walks as ever, one who sits too. On the
// script thread, once it is decided whose body moves as recorded.
void DecideWhoLies() {
  constexpr uint64_t kLookAgain = 1000;   // milliseconds, where no ground was found
  constexpr float kStillThere = 0.5f;     // metres
  const int fps = std::max(1, g_doc->film().fps);
  const GaitTable gaits = MeasuredGaits();
  const double time = g_doc->scene_time();
  for (auto& [item_id, lease] : g_leases) {
    Lease::Fell& fell = lease.fell;
    fell.now = false;
    const Item* item = ActorItem(item_id);
    actors::Actor actor;
    if (!item || !item->marked || item->walks.empty() || lease.corpse() || lease.real.place || lease.real.waits || lease.ride != Lease::Ride::None ||
        lease.put_away || lease.at_store || lease.perched || lease.climbing) continue;
    const std::shared_ptr<const ActorPlan> plan = PlanNow(*item);
    if (fell.plan != plan) {
      fell = Lease::Fell{};
      fell.plan = plan;
      bool any = false;
      for (const Walk& walk : item->walks) {
        fell.takes.push_back(IsTake(walk) ? FallsOf(walk) : std::vector<TakeFall>{});
        any = any || !fell.takes.back().empty();
      }
      if (!any) fell.takes.clear();
    }
    if (fell.takes.empty() || (HasRealMovement(*item) && film_movement::Loading())) continue;
    // The walk it is on, or the last one that is over.
    const std::vector<WalkBlock> blocks = BlocksByPlan(*item, *plan, fps, gaits);
    int on = WalkAt(blocks, time);
    const bool over = on < 0;
    for (size_t i = 0; over && i < blocks.size(); ++i) {
      if (blocks[i].start + blocks[i].frames <= time) on = static_cast<int>(i);
    }
    if (on < 0 || static_cast<size_t>(on) >= fell.takes.size()) continue;
    const WalkBlock& block = blocks[static_cast<size_t>(on)];
    const std::vector<BodyKey>& take = item->walks[static_cast<size_t>(on)].take;
    const double lasts = TakeSeconds(take), second = std::clamp((time - block.start) / fps, 0.0, lasts);
    const TakeFall* fall = FallAt(fell.takes[static_cast<size_t>(on)], second);
    if (!fall) continue;
    if (over) {   // taken elsewhere since by a vehicle or a performance
      const Stand stand = BodyAt(*item, *plan, time, fps, gaits);
      const WalkPoint last = TakeAt(take, block.from, block.from_heading, lasts).position;
      if (std::hypot(stand.position[0] - last[0], stand.position[1] - last[1], stand.position[2] - last[2]) > kStillThere) continue;
    }
    if (!actors::Find(lease.actor, &actor) || !actor.there) continue;
    if (fell.walk != on || fell.lands != fall->lands || (!fell.is && GetTickCount64() - fell.looked >= kLookAgain)) {
      const WalkPoint feet = TakeAt(take, block.from, block.from_heading, fall->lands).position;
      const float from[3] = {feet[0], feet[1] + fall->under + kFellOnto, feet[2]};
      const float to[3] = {feet[0], feet[1] + fall->under - kFellOnto, feet[2]};
      float hit[3] = {};
      fell.is = game::Probe(from, to, hit, actor.ped, game::kProbeFixed);
      if (fell.is) log::Pass("lies: actor %d fell %.1f s into its walk %d, and lies there", item_id, fall->lands, on);
      fell.walk = on;
      fell.lands = fall->lands;
      fell.looked = GetTickCount64();
    }
    if (!fell.is) continue;
    const OnPath lies = TakeAt(take, block.from, block.from_heading, std::min(LiesWhere(*fall, second), lasts));
    std::copy(lies.position.begin(), lies.position.end(), fell.place);
    fell.heading = lies.heading;
    fell.under = fall->under;
    fell.now = true;
  }
}

// Someone who walks, `moving` along `walk`, put where the plan (`stand`) has them, past its end too while they come to a
// stand, their feet on the ground there, and recorded jumps are left alone (climbs are KeepClimbs'). One who finds
// their stride does so on the spot.
void PutOnItsPlan(Lease& lease, const actors::Actor& moving, const Walk& walk, const Stand& stand) {
  const bool drawn = !IsTake(walk);
  if (!walker::Keeps() || !(drawn || g_stride.warming || game::OnItsFeet(moving.ped))) {
    lease.faces = NAN;
    return;
  }
  float origin[3] = {};
  float facing = 0;
  if (!game::Where(moving.ped, origin, &facing)) return;
  // All of it at once where no picture shows it, or where the picture is made of it.
  const bool picture = g_step.on && g_step.stands;
  const float ran = static_cast<float>(g_film_ran / std::max(1, g_doc->film().fps));
  if (picture && ran <= 0 && !std::isfinite(lease.faces)) lease.faces = stand.heading;   // its first picture
  if (picture || ran > 0 || g_stride.warming) TurnThem(lease, moving.ped, facing, stand.heading, g_stride.warming ? 1.0f : ran);
  else if (!g_film_follows) lease.faces = NAN;   // kept in a tick that only tells a video's step
  const float x = stand.position[0] - origin[0], z = stand.position[2] - origin[2];
  const float off = std::hypot(x, z);
  const bool at_once = drawn || picture || g_stride.warming || (!FilmRuns() && g_film_ran <= 0) ||
                       (g_exporting.load() && !g_step.on) || !SeenByTheCamera(moving.position);
  const float goes = at_once || stand.walk < 0 ? 0.0f : static_cast<float>(TakeSpeed(walk.take, stand.seconds));
  const float move = WalkShift(off, at_once, goes, ran, picture ? kTakeShownWithin : kTakeWithin);
  if (move <= 0) return;
  const float by_x = x / off * move, by_z = z / off * move;
  origin[0] += by_x;
  origin[2] += by_z;
  const float feet[3] = {origin[0], origin[1] - moving.feet_below, origin[2]};
  float ground = 0;
  // A video that is not made by exact steps moves the film itself: how long that took says the world.
  const float went = g_exporting.load() && !g_step.on ? static_cast<float>(game_clock::Last().world) : ran;
  if (GroundAtTheFeet(feet, moving.ped, &ground, false)) origin[1] += FeetShift(ground - feet[1], g_stride.warming, went);
  game::Shift(moving.ped, origin, true);
  walker::Shifted(lease.actor, by_x, by_z);
}

// Whose walk is over, and who came to a stand a step from where the plan has them (the game stops a ped over a step or two of
// its own): brought there and turned as they stop, no faster than a walk catches up, and left alone after that. From the very
// tick the walk ends in, before KeepCast has seen where they stand.
void LandThem() {
  if (!FilmRuns() || g_film_ran <= 0) return;
  const double seconds = g_film_ran / std::max(1, g_doc->film().fps);
  const bool picture = g_step.on && g_step.stands;
  for (auto& [item_id, lease] : g_leases) {
    const Item* ends = lease.landing && lease.from_walk && g_film_follows ? ActorItem(item_id) : nullptr;
    if ((!lease.loose && !ends) || (lease.loose && lease.landed_for >= kLandsWithin) || g_walk_follower.Walking(item_id)) continue;
    if (lease.ride != Lease::Ride::None || lease.put_away || lease.perched || lease.climbing || lease.aiming() || lease.dead ||
        lease.real.place || lease.weapon_told || lease.at_store || !lease.act.empty() || (!lease.perf.path.empty() && !lease.perf_upper)) continue;
    // A scene has them now: moved after it was told, the game lets it go.
    if (lease.scene_leaving || lease.scene_seated || (lease.scene_told && lease.scene_start.tells > 0)) {
      lease.landed_for = kLandsWithin;
      continue;
    }
    lease.landed_for += seconds;
    actors::Actor actor;
    float origin[3] = {}, facing = 0;
    if (!actors::Find(lease.actor, &actor) || !actor.there || !game::Where(actor.ped, origin, &facing)) continue;
    if (!game::OnItsFeet(actor.ped)) continue;
    Standing stands;
    std::memcpy(stands.place, lease.mark, sizeof(stands.place));
    stands.heading = lease.heading;
    if (ends) stands = StandingOf(*ends);
    if (ends && !StaysWhereItStopped(actor.position, stands.place)) continue;   // put there by KeepCast
    const float x = stands.place[0] - origin[0], z = stands.place[2] - origin[2];
    const float off = std::hypot(x, z);
    const float move = WalkShift(off, picture, 0, static_cast<float>(seconds), picture ? kTakeShownWithin : kTakeWithin);
    if (move > 0) {
      origin[0] += x / off * move;
      origin[2] += z / off * move;
      game::Shift(actor.ped, origin, true);
    }
    TurnThem(lease, actor.ped, facing, stands.heading, static_cast<float>(seconds));
  }
}

// In the tick the film comes to a stand (paused, at its end, at a freeze of its shot): those who walk are put as in every
// tick before it, and held there. The game's legs brought them this far by themselves.
void PutTheLastOfTheWay() {
  const int fps = std::max(1, g_doc->film().fps);
  const GaitTable gaits = MeasuredGaits();
  for (auto& [item_id, lease] : g_leases) {
    const Item* item = g_walk_follower.Walking(item_id) ? ActorItem(item_id) : nullptr;
    if (!item || lease.walk < 0 || lease.walk >= static_cast<int>(item->walks.size())) continue;
    const std::shared_ptr<const ActorPlan> plan = PlanNow(*item);
    const Stand stand = StandByPlan(*item, *plan, g_doc->scene_time(), fps, gaits);
    actors::Actor walked;
    if ((stand.walk != lease.walk && stand.walk >= 0) || !actors::Find(lease.actor, &walked) || !walked.there) continue;
    PutOnItsPlan(lease, walked, item->walks[static_cast<size_t>(lease.walk)], stand);
  }
}

// The game stops walking someone: they stand where they are, until KeepCast sees how far off their place that is.
void LetGoOfTheWalk(const WalkOrder& order) {
  walker::Halt(order.soldier);
  const auto lease = g_leases.find(order.item);
  if (lease == g_leases.end() || lease->second.actor != order.soldier) return;
  lease->second.from_walk = true;
  lease->second.walk = -1;
  lease->second.take_seconds = -1;
  lease->second.landing = true;
  lease->second.halted = g_ticks_done.load() + 1;
  lease->second.scene_still = 0;   // a scene waits until it stands again (KeepScenes)
  if (lease->second.fell.now) lease->second.landing = lease->second.placed = false;   // put where it lies by KeepCast
}

void KeepWalks() {
  const int fps = std::max(1, g_doc->film().fps);
  const GaitTable gaits = MeasuredGaits();
  const bool world = !WorldStands() && std::fabs(g_world_speed - 1.0f) < 0.01f;
  const bool game_walks = (world && FilmRuns()) || g_stride.warming || g_stride.ready;   // PrepareStride asks the rest
  const double time = g_doc->scene_time();
  const auto ped_of = [&](int item) -> uint64_t {
    if (!g_stride.runners.empty() && !g_stride.runners.count(item)) return 0;
    const auto lease = g_leases.find(item);
    // In an act with another (KeepActs) it is not walked, nor while it fights in an aim or lies dead (KeepGuns).
    if (lease == g_leases.end() || !lease->second.placed || !lease->second.act.empty() || lease->second.act_ending) return 0;
    if (lease->second.aiming() || lease->second.dead) return 0;
    // Nor in a vehicle's seat, or getting into it (KeepSeats), nor while it is dressed in the store (KeepStore).
    if (lease->second.ride != Lease::Ride::None || lease->second.put_away || lease->second.at_store) return 0;
    // Nor while it is on a vehicle's hood or roof (KeepPerches), or carried through a climb (KeepClimbs), or where the
    // recording had it (KeepBodies).
    if (lease->second.perched || lease->second.climbing || lease->second.real.place) return 0;
    // Nor while it lies on the ground (DecideWhoLies).
    if (lease->second.fell.now) return 0;
    // Nor once a clip that goes somewhere has it, however far from the walk's end it still is (KeepPerformances).
    if (const Item* actor = ActorItem(item); actor && CarriedAt(*PlanNow(*actor), time)) return 0;
    return lease->second.actor;
  };
  // A take goes as fast as the person went a moment later (a ped takes about that long to answer a new speed: asked
  // for the speed of the moment it crept off at a walk while the person sprinted, 2026-12-16); past its end, at a
  // walk's pace to its last place.
  const auto speed_of = [&](const Walk& walk, double seconds) {
    if (IsTake(walk)) {
      const double ahead = seconds + kSetsOffAhead;
      return ahead > TakeSeconds(walk.take) ? gaits[Gait::Walk].speed : static_cast<float>(TakeSpeed(walk.take, ahead));
    }
    return gaits[GaitAtSeconds(walk, seconds, fps)].speed * ClampedPace(walk.pace);
  };
  const auto restart_for = [](const Item& item) { return RestartNow(item); };
  for (const WalkOrder& order : g_walk_follower.Tick(g_doc->shot(), time, fps, game_walks, ped_of, gaits, restart_for)) {
    if (order.what == WalkOrder::What::Halt) {
      LetGoOfTheWalk(order);
      continue;
    }
    const auto lease = g_leases.find(order.item);
    const Item* item = ActorItem(order.item);
    if (!item || lease == g_leases.end() || order.walk < 0 || order.walk >= static_cast<int>(item->walks.size())) continue;
    const std::shared_ptr<const ActorPlan> plan = PlanNow(*item);
    const Stand stand = StandByPlan(*item, *plan, time, fps, gaits);
    const std::vector<WalkBlock> blocks = BlocksByPlan(*item, *plan, fps, gaits);
    Lease& mine = lease->second;
    mine.walk = order.walk;
    mine.walk_from = static_cast<float>(stand.metres);
    mine.walk_metres = order.walk < static_cast<int>(blocks.size()) ? static_cast<float>(blocks[static_cast<size_t>(order.walk)].metres) : 0.0f;
    mine.take_seconds = -1;
    mine.landing = false;
    mine.loose = false;
    mine.faces = g_film_follows ? NAN : stand.heading;   // put there by the playhead they face its way at once
    const Walk& walk = item->walks[static_cast<size_t>(order.walk)];
    // A take's way is thinned first: the sway of the person's steps is no corner to walk up to.
    // The plan goes straight from one of a drawn walk's points to the next, the ground does not: one put there is put on it.
    WalkPoint from = order.from;
    actors::Actor sets_off;
    if (!IsTake(walk) && actors::Find(order.soldier, &sets_off) && sets_off.there) GroundAtTheFeet(order.from.data(), sets_off.ped, &from[1], true);
    walker::Go(order.soldier, IsTake(walk) ? ThinnedPath(order.from, order.points) : order.points, speed_of(walk, stand.seconds),
               from, order.heading);
  }
  for (auto& [item_id, lease] : g_leases) {
    if (!g_walk_follower.Walking(item_id)) continue;
    if (walker::GaveUp(lease.actor)) {
      g_walk_follower.Refuse(item_id);
      walker::Halt(lease.actor);
      lease.walk = -1;
      lease.faces = NAN;
      log::Line("walks: the game made no way for actor %d: it is moved along the walk's plan", item_id);
      continue;
    }
    const Item* item = ActorItem(item_id);
    if (!item || lease.walk < 0 || lease.walk >= static_cast<int>(item->walks.size())) continue;
    const std::shared_ptr<const ActorPlan> plan = PlanNow(*item);
    const Stand stand = StandByPlan(*item, *plan, time, fps, gaits);
    // Past the walk's end (it may still be arriving) the plan has it at the end.
    const bool inside = stand.walk == lease.walk;
    if (walker::Arrived(lease.actor)) g_walk_follower.Arrived(item_id);
    const float metres = (inside ? static_cast<float>(stand.metres) : lease.walk_metres) - lease.walk_from;
    const Walk& walk = item->walks[static_cast<size_t>(lease.walk)];
    // A take's pauses: the ped is sent no further than where the person next stood, and sent on a
    // moment before the take goes on (a ped first moves 0.45 s after it is sent).
    float stand_at = -1.0f;
    if (inside && IsTake(walk)) {
      stand_at = std::max(0.0f, static_cast<float>(TakeStandAhead(walk.take, stand.seconds + kSetsOffAhead)) - lease.walk_from);
    }
    // While a take stands, the way the person faced (they looked round, or turned before setting off).
    const bool drawn = inside && !IsTake(walk);
    const float speed = speed_of(walk, inside ? stand.seconds : 1e9);
    walker::Steer(lease.actor, metres, speed, stand_at, inside && IsTake(walk) ? stand.heading : NAN,
                  drawn && GaitAtSeconds(walk, stand.seconds, fps) == Gait::Run, inside);
    actors::Actor walked;
    if (actors::Find(lease.actor, &walked) && walked.there) {
      walker::Seen(lease.actor, SeenByTheCamera(walked.position));
      if (inside || stand.walk < 0) PutOnItsPlan(lease, walked, walk, stand);
    }
    // Where the person jumped: the game's own jump as the film plays through the moment.
    if (inside && IsTake(walk)) {
      if (JumpsPlayed(walk.jumps, lease.take_seconds, stand.seconds) > 0) {
        walker::Jump(lease.actor);
        log::Line("walks: actor %d jumps %.2f s into its take", item_id, stand.seconds);
      }
      lease.take_seconds = stand.seconds;
    } else {
      lease.take_seconds = -1;
    }
  }
}

// --- a recording's gun (core/gunplay.h) ------------------------------------------------------------

// The film playing on by more frames than this is the playhead put there: no shot is fired for it.
constexpr double kShotPlayedWithin = 30;
// An aim the person went further than this during (metres) is fired with bullets alone: the game's fight holds
// the shooter where it stands.
constexpr float kAimStill = 1.5f;
// How far (metres) a held aim's place may be from where it was told: with the film standing it is put there anew; with the
// film running it steps there, aiming.
constexpr float kAimPutAgain = 0.05f;
constexpr float kAimSteps = 0.25f;
// Where a ped's weapon is, from its middle (game::Where): up, and on toward what it fires at (metres); and its
// chest.
constexpr float kHandUp = 0.35f;
constexpr float kHandAhead = 0.45f;
constexpr float kChestUp = 0.3f;

// A ped's chest, where it is now. False when the game says nothing.
bool ChestOf(const natives::Entity& ped, float at[3]) {
  if (!game::Where(ped, at, nullptr)) return false;
  at[1] += kChestUp;
  return true;
}

// Where a shot from `ped` toward `to` leaves its weapon.
bool HandOf(const natives::Entity& ped, const float to[3], float at[3]) {
  if (!game::Where(ped, at, nullptr)) return false;
  const float x = to[0] - at[0];
  const float z = to[2] - at[2];
  const float flat = std::sqrt(x * x + z * z);
  at[1] += kHandUp;
  if (flat > 0.01f) {
    at[0] += x / flat * kHandAhead;
    at[2] += z / flat * kHandAhead;
  }
  return true;
}

// The ped of an actor of the film that is there, dead or alive; invalid when not.
natives::Entity PedThere(int item) {
  const auto lease = g_leases.find(item);
  actors::Actor actor;
  if (lease == g_leases.end() || !actors::Find(lease->second.actor, &actor) || !actor.there) return {};
  return actor.ped;
}

// The ped of an actor of the film that is there, alive; invalid when not.
natives::Entity LivingPed(int item) {
  const auto lease = g_leases.find(item);
  if (lease == g_leases.end() || lease->second.dead) return {};
  return PedThere(item);
}

// The game's aim while going to a place, for a held aim and for the weapon moves (KeepAims).
constexpr uint64_t kTaskGoToCoordWhileAimingAtCoord = 0xC7A4753FEECEA54Cull;   // (ped, go to, aim at, blend, radius,
                                                                                //  time, flags: 0x40 shoots, firing, go-to entity)
constexpr uint64_t kGetScriptTaskStatus = 0x79CD772A880E4147ull;               // (ped, the task's script id, false): 7 none
constexpr int kAimWhileGoingTask = 84;   // the script id GO_TO_COORD_WHILE_AIMING_AT_COORD gives its task (1.0.2.1)
constexpr int kTaskGone = 7;

// Has someone who stands at `place` raise their weapon on `point` and keep it there. The task is a way to go: sent to where
// they stand it was over as soon as they were found there, in a sixth of a second, and the weapon went down and up again for
// as long as they were to aim (measured 2026-12-22; people used to be put less exactly). So it is sent a metre on, at no
// pace: it never gets there, and they do not move.
void AimFrom(const natives::Entity& ped, const float place[3], const float point[3]) {
  const float x = point[0] - place[0], z = point[2] - place[2], far_off = std::hypot(x, z);
  float on[3] = {place[0], place[1], place[2] - 1.0f};
  if (far_off > 0.01f) {
    on[0] = place[0] + x / far_off;
    on[2] = place[2] + z / far_off;
  }
  natives::Call(kTaskGoToCoordWhileAimingAtCoord, natives::Args().E(ped).V(game::ToGame(on)).V(game::ToGame(point))
                                                      .F(0.0f).F(0.0f).I(-1).I(0).U(0).E(natives::Entity{}));
}

// Where a recorded aim points now: at the chest of whom the person aimed at, wherever they are and lie; else where its line
// met the world. False when neither is known.
bool AimPointOf(const GunAim& aim, float point[3]) {
  if (aim.target > 0) {
    const natives::Entity ped = PedThere(aim.target);
    return ped.valid() && ChestOf(ped, point);
  }
  std::memcpy(point, aim.at, sizeof(aim.at));
  return point[0] != 0 || point[1] != 0 || point[2] != 0;
}

// Someone told to aim before their weapon is in their hand never raises it (an actor just made, or one who had put it away;
// seen 2026-12-22): arms::Keep has it put there, which takes the game up to half a minute.
bool WeaponDrawn(const natives::Entity& ped, uint32_t weapon) {
  return weapon == 0 || weapon == kUnarmedWeapon || game::HeldWeapon(ped) == weapon;
}
// While the film stands the world runs until a weapon told to aim at `point` is up: a third of a second of its time, but for
// an actor just made the game first reads the moves in (seen 2026-12-22: told a second to raise it in, one was drawn with
// the pistol at the hip in every still, and raised it as the film played on).
void WeaponUp(Lease* lease, int item_id, const natives::Entity& ped, const float point[3]) {
  if (lease->raise_from < 0) return;
  const double now = game_clock::Total().world;
  if (lease->raised_at < 0) {
    float face[3], chest[3], pelvis[3], hand[3];
    const bool seen = bones::CameraPoint(ped, 1, face) && bones::CameraPoint(ped, 2, chest) && bones::CameraPoint(ped, 5, pelvis) &&
                      bones::CameraPoint(ped, 4, hand);
    const AimReach is = seen ? AimReachOf(face, chest, pelvis, hand, point) : AimReach{};
    const bool late = now - lease->raise_from > kWeaponRaisesWithin;
    if (is.up() || late) {
      lease->raised_at = now;
      log::Line("weapon: actor %d's is %s %.2f s after it was told (rise %.2f, reach %.2f m)", item_id, is.up() ? "up" : "not up", now - lease->raise_from,
                is.rise, is.reach);
    }
  }
  if (lease->raised_at < 0 || now - lease->raised_at < kWeaponRests) RunTheWorldFor(0.1f, "an actor raises its weapon");
}

// A shot of the film: by the gun in the hand of `shooter` (the actor `item_id`), or a bullet from there while the gun is not in it.
void ShootAt(int item_id, int frame, const natives::Entity& shooter, const float hand[3], const float at[3], uint32_t weapon, int damage) {
  const uint32_t held = game::HeldWeapon(shooter);
  if (held == weapon) {
    game::Fire(shooter, at, damage);
    log::Line("guns: actor %d fires at frame %d by the gun", item_id, frame);
  } else {
    game::Bullet(hand, at, damage, weapon, shooter);
    log::Line("guns: actor %d fires at frame %d as a bullet, in the hand 0x%08X", item_id, frame, held);
  }
}

// A shot of somebody in a vehicle leaves outside of it: `from` moves on toward `to` to where the way comes out of the vehicle.
void OutOfTheVehicle(const natives::Entity& ped, const float to[3], float from[3]) {
  constexpr float kOutWithin = 4.0f, kBesideIt = 0.15f, kThroughTheWindow = 1.0f;   // metres
  const natives::Entity car = game::VehicleOf(ped);
  const float way[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
  const float far_off = std::hypot(way[0], way[1], way[2]);
  if (!car.valid() || !(far_off > kThroughTheWindow)) return;
  // Seen from outside, back along the way, the vehicle's side is met first, unless something else stands there.
  const float out = std::min(kOutWithin, far_off);
  float outside[3], met[3];
  for (int i = 0; i < 3; ++i) outside[i] = from[i] + way[i] / far_off * out;
  uint64_t struck[2] = {};
  float on = kThroughTheWindow;
  if (game::Probe(outside, from, met, ped, game::kProbeAll, struck) && natives::Entity{struck[0], struck[1]} == car) {
    on = std::hypot(met[0] - from[0], met[1] - from[1], met[2] - from[2]) + kBesideIt;
  }
  for (int i = 0; i < 3; ++i) from[i] += way[i] / far_off * std::min(on, far_off);
}

// What the film threw and is not over yet (core/throw_watch.h), on the script thread.
struct ThrownOut {
  int item = 0, frame = 0;
  uint64_t film = 0;
  natives::Entity by, it;
  uint32_t weapon = 0;
  Landed landed;
  ThrowPlayed played;
  float last[3] = {};   // where it was last
  bool told = false;
  bool lies = false;    // it did not move when the film last went on
  uint32_t number = 0;  // its own among the game's objects, once an explosion is of it (plugin/pools.h)
};
std::vector<ThrownOut> g_thrown_out;
std::vector<std::pair<int, int>> g_thrown_over;   // what was thrown since then and is over: the actor, and the frame
double g_thrown_frame = -1;   // up to which frame they were followed

// The film stopped, or it is somewhere else now: delete any live unexploded projectiles so scrolling/rewinding the timeline
// never fills the projectile pool or poisons later passes.
void ForgetThrown() {
  std::vector<natives::Entity> tracked;
  tracked.reserve(g_thrown_out.size());
  for (const ThrownOut& one : g_thrown_out) {
    if (one.it.valid()) tracked.push_back(one.it);
  }
  const fly::State cam = fly::Get();
  throws::CleanUp(tracked, cam.flying ? cam.position : nullptr);
  throws::ForgetBlasts();
  g_thrown_out.clear();
  g_thrown_over.clear();
  g_thrown_frame = -1;
}

// Whether the person's character, seen, is so near to a place that nothing is to blow up there.
bool PersonIsNear(const float at[3]) {
  const natives::Entity player = game::Player();
  float me[3];
  return !g_player_hidden && player.valid() && game::Where(player, me, nullptr) && std::hypot(me[0] - at[0], me[1] - at[1], me[2] - at[2]) < kThrowsClear;
}

// An explosion of the film's own at a place (throws::Blast). False when the game does not have it.
bool SetBlast(const natives::Entity& owner, const float at[3], int kind, float size = 1.0f, float shake = 1.0f) {
  if (!throws::Blast(owner, at, kind, size, shake)) return false;
  g_blasts.Asked(kind, at);
  g_threw_at = game_clock::Total().world;
  return true;
}
// One of this kind that came near a place just now by itself, and is nobody's yet: something thrown that could not be followed.
bool BlewUpJustNow(int kind, const float at[3]) {
  constexpr double kJustNow = 1.0;   // seconds of the world
  return g_blasts.Claim(kind, at, kThrowsBlastWithin, game_clock::Total().world - kJustNow);
}

// As the film plays through `frame`: what it threw goes off by itself, or the explosion the recording had is set at its moment,
// where the game's own does not come.
void FollowThrown(double frame, int fps) {
  if (g_thrown_frame >= 0 && (frame < g_thrown_frame || frame - g_thrown_frame > kShotPlayedWithin)) ForgetThrown();
  const bool went_on = frame > g_thrown_frame;
  g_thrown_frame = frame;
  g_thrown_out.erase(std::remove_if(g_thrown_out.begin(), g_thrown_out.end(),
                                    [](const ThrownOut& one) {
                                      const Item* item = ActorItem(one.item);
                                      return one.film != g_doc->serial() || !item || item->hidden;
                                    }),
                     g_thrown_out.end());
  std::vector<OpenThrow> open(g_thrown_out.size());
  std::vector<bool> there(g_thrown_out.size(), false);
  for (size_t i = 0; i < g_thrown_out.size(); ++i) {
    ThrownOut& one = g_thrown_out[i];
    std::vector<natives::Entity> others;
    for (size_t k = 0; k < g_thrown_out.size(); ++k) {
      if (k != i && g_thrown_out[k].it.valid()) others.push_back(g_thrown_out[k].it);
    }
    const float was[3] = {one.last[0], one.last[1], one.last[2]};
    there[i] = throws::Look(one.by, one.weapon, (frame - one.frame) / fps, others, &one.it, one.last);
    if (went_on || !there[i]) {
      one.lies = there[i] && one.played.seen() && std::hypot(one.last[0] - was[0], one.last[1] - was[1], one.last[2] - was[2]) < kLiesStill;
    }
    if (!there[i] && !one.played.seen()) continue;
    if (one.number == 0) one.number = blasts::NumberOf(one.it, g_blasts, g_blasts_fresh);
    open[i] = {one.last, one.number, !there[i], one.lies};
  }
  // Where the game's own list is not known, any explosion there is taken for its own.
  const std::vector<const BlastList::One*> theirs = g_blasts.OfThrows(open, game_clock::Total().world);
  std::vector<ThrownOut> still;
  for (size_t i = 0; i < g_thrown_out.size(); ++i) {
    ThrownOut& one = g_thrown_out[i];
    const double since = (frame - one.frame) / fps;
    const bool blast = blasts::Known() ? theirs[i] != nullptr : open[i].at && throws::AnyBlastAt(one.last, kThrowsBlastWithin);
    const bool set = one.played.Look(since, there[i], blast);
    if (!one.told && one.played.seen()) {
      one.told = true;
      log::Line("guns: what actor %d threw at frame %d is in the air at (%.2f, %.2f, %.2f)", one.item, one.frame, one.last[0], one.last[1], one.last[2]);
    }
    if (set) {
      const float* at = one.landed.at;
      const bool near_by = PersonIsNear(at);
      const bool there_is_one = !one.played.seen() && BlewUpJustNow(one.landed.blast, at);
      const bool done = !near_by && !there_is_one && SetBlast(one.by, at, one.landed.blast);
      log::Line("guns: what actor %d threw at frame %d %s, its explosion %d %s at frame %.0f at (%.2f, %.2f, %.2f)", one.item, one.frame,
                one.played.seen() ? "did not go off" : "was not seen in the air", one.landed.blast,
                done ? "is asked for" : near_by ? "is left out for the person's character, who is near," : there_is_one ? "came by itself" : "could not be set",
                frame, at[0], at[1], at[2]);
    } else if (one.played.went_off()) {
      log::Line("guns: what actor %d threw at frame %d went off by itself %.2f s after, explosion %d, at (%.2f, %.2f, %.2f), %.2f s after in the recording",
                one.item, one.frame, since, theirs[i] ? theirs[i]->blast.kind : kNoBlast, one.last[0], one.last[1], one.last[2], one.landed.after);
    } else if (one.played.over()) {
      log::Line("guns: what actor %d threw at frame %d was %s", one.item, one.frame, one.played.seen() ? "not seen to go off" : "not seen in the air");
    }
    if (one.played.over()) g_thrown_over.push_back({one.item, one.frame});
    else still.push_back(one);
  }
  g_thrown_out = std::move(still);
}

// The hand of `ped` opens on a weapon it throws at `aimed`, or to where that went off in the recording (ThrownTo).
void ThrowFrom(const natives::Entity& ped, int item_id, const GunShot& shot, uint32_t weapon, const float aimed[3]) {
  float at[3];
  const bool landed_there = ThrownTo(shot.landed, aimed, at);
  float middle[3], hand[3], to[3], me[3];
  if (!game::Where(ped, middle, nullptr) || !HandOf(ped, at, to)) return;
  const auto apart = [](const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); };
  if (!bones::CameraPoint(ped, 4, hand) || !(apart(hand, middle) < 1.5f)) std::memcpy(hand, to, sizeof hand);
  OutOfTheVehicle(ped, at, hand);
  if (landed_there) std::memcpy(to, at, sizeof to);
  else ThrowTo(hand, at, to);
  const natives::Entity player = game::Player();
  if (!g_player_hidden && player.valid() && game::Where(player, me, nullptr) && NearestOnTheWay(hand, to, me) < kThrowsClear) {
    log::Line("guns: actor %d's throw at frame %d is left out: the person's character is near", item_id, shot.frame);
    return;
  }
  game::Throw(hand, to, weapon, ped);
  g_threw_at = game_clock::Total().world;
  if (throws::CanSee()) {
    ThrownOut out{item_id, shot.frame, g_doc->serial(), ped, {}, weapon, shot.landed, ThrowPlayed(shot.landed)};
    g_thrown_out.push_back(out);
  }
  log::Line("guns: actor %d throws 0x%08X at frame %d, from (%.2f, %.2f, %.2f) to (%.2f, %.2f, %.2f)", item_id, weapon, shot.frame, hand[0],
            hand[1], hand[2], to[0], to[1], to[2]);
}

// Whether an aim the film is played into is the game's own fight (`film aims fight`), or held as the others (`hold`). Held
// since 2026-12-22: the fight had its weapon up two seconds into the aim, and shot when it chose.
std::atomic<bool> g_aims_fight{false};

constexpr double kDiesWithin = 0.5;   // seconds of the film past a death in which it is still played through

// Which fall the game's own fall of an actor is, and where: where the film has it die, on the ground if it lay there.
kept_falls::Of FallOf(const Item& item) {
  kept_falls::Of of;
  of.film = g_doc->serial();
  of.item = item.id;
  of.kit = item.kit;
  of.dies_at = item.dies_at;
  of.at = BodyAt(item, *PlanNow(item), item.dies_at, std::max(1, g_doc->film().fps), MeasuredGaits()).position;
  return of;
}

// Whether the fall an actor has in the recording is still to come: its movement is being read, or its body.
bool FallToCome(const Item& item, const Lease& lease) {
  constexpr int kFallsTried = 5, kFallComesWithin = 150;   // ticks
  const Lease::Real& real = lease.real;
  if (lease.ride != Lease::Ride::None || !item.marked) return false;
  if (real.waits) return real.waited < kFallComesWithin;
  if (lease.falls && real.rests > 0) return real.falls_missed < kFallsTried;
  return HasRealMovement(item) && film_movement::Loading();
}

// The shot that killed an actor, from its killer's weapon, as the film plays through it; not when the killer's gun has that
// shot itself, nor of a weapon that is thrown, nor when the killer is hidden.
void ShotOfTheKiller(const Item& item, const natives::Entity& ped, double frame, int fps) {
  const Item* by = item.killed_by > 0 ? ActorItem(item.killed_by) : nullptr;
  if (by && by->hidden) return;
  const natives::Entity killer = by ? LivingPed(item.killed_by) : natives::Entity{};
  bool armed = false;
  const uint32_t weapon = by ? HeldAt(by->gun, frame, &armed) : 0;
  float chest[3] = {}, hand[3] = {};
  if (killer.valid() && weapon != 0 && !arms::Thrown(weapon) && !ShotDead(by->gun, item.id, item.dies_at, fps) && ChestOf(ped, chest) && HandOf(killer, chest, hand)) {
    ShootAt(by->id, item.dies_at, killer, hand, chest, weapon, 200);
  }
}

// The shots an actor plays through that are not the fight's own (`aim`): bullets from its hand, and what it `throws`. None of
// one that is hidden.
void FireShots(const Item& item, const natives::Entity& ped, const AimNow& aim, const std::vector<int>& shots, int fps, bool throws) {
  if (item.hidden) return;
  for (const int index : shots) {
    const GunShot& shot = item.gun.shots[static_cast<size_t>(index)];
    bool armed = false;
    const uint32_t held = HeldAt(item.gun, shot.frame, &armed), left = LeftTheHand(item.gun, shot, fps);
    // Of what is out of the hand only a throw is played, and what was fired in a seat, by who is in one.
    const bool seat = shot.weapon != 0 && InASeatAt(item, shot.frame);
    const uint32_t weapon = seat || arms::Thrown(left) ? left : shot.weapon == 0 ? held : 0;
    const bool thrown = arms::Thrown(weapon);
    if (thrown && !throws) continue;
    if (aim.by == AimBy::Fight && !thrown && AimAt(item.gun, shot.frame) == aim.aim) continue;
    // At its person (one it shot dead lies there: at the body), else where the person's shot went; a shot at
    // someone the film has not made has nowhere to go.
    float to[3] = {shot.at[0], shot.at[1], shot.at[2]};
    const natives::Entity whom = shot.target > 0 ? PedThere(shot.target) : natives::Entity{};
    const bool somewhere = whom.valid() ? ChestOf(whom, to) : (to[0] != 0 || to[1] != 0 || to[2] != 0);
    float hand[3] = {};
    if (thrown && somewhere) ThrowFrom(ped, item.id, shot, weapon, to);
    if (thrown || weapon == 0 || !somewhere || !HandOf(ped, to, hand)) continue;
    if (seat) OutOfTheVehicle(ped, to, hand);
    // The one that kills hits as one that does.
    const Item* hit = shot.target > 0 ? ActorItem(shot.target) : nullptr;
    ShootAt(item.id, shot.frame, ped, hand, to, weapon, hit && std::abs(hit->dies_at - shot.frame) <= 2 ? 200 : 0);
  }
}

// The explosions of the shot that nobody in it throws (core/world_blasts.h): each goes off as the film plays through its frame, but
// not one that the game set off there by itself in this pass, as one pump does the next. After the scenery is whole for it and the
// vehicles that go up have.
WorldBlastClock g_blast_clock;
std::pair<uint64_t, int> g_blasts_of{0, -1};   // the film and the shot it is of

void KeepWorldBlasts() {
  if (!g_doc) return;
  const Shot& shot = g_doc->shot();
  const double frame = g_doc->scene_time();
  if (const std::pair<uint64_t, int> now{g_doc->serial(), static_cast<int>(g_doc->shot_index())}; g_blasts_of != now) {
    g_blasts_of = now;
    g_blast_clock.Forget();
  }
  const bool moved = g_doc->playing() && !g_film_follows;
  std::vector<size_t> due;
  if (!FilmRuns()) {
    if (g_film_ran > 0) g_blast_clock.RanOn(frame);
    else g_blast_clock.Stands(frame);
  } else if (moved || StoodByHand()) {
    g_blast_clock.Stands(frame);
  } else if (!WorldStands() && !g_held.holding() && (!g_step.on || g_step.coming)) {
    WorldBlastClock::Step step;
    step.now = frame;
    step.within = kShotPlayedWithin;
    int loop_from = 0, loop_to = 0;
    if (g_film_went_round && g_doc->GoesRound(&loop_from, &loop_to)) {
      step.begins_again = shot.SceneAt(loop_from);
      if (g_film_followed_round) step.ends = shot.SceneAt(loop_to);
    } else if (!g_exporting.load() && !g_step.on && !g_sound_pass.on) {
      // As the shots of its people (KeepGuns): at its end the world stands.
      if (const int ends = g_doc->EndsWithin(1.5 * g_ahead.film); ends >= 0) step.ends = shot.SceneAt(ends);
    }
    due = g_blast_clock.Runs(shot.blasts, step);
  }
  if (g_blast_clock.WentElsewhere()) {
    g_blasts.Anew();
    LookForBlasts();   // what runs now is of before
  }
  for (const size_t i : due) {
    const WorldBlast& one = shot.blasts[i];
    if (!HasBlast(shot, one)) continue;
    const char* went = g_blasts.Claim(one.kind, one.at, kChainWithin) ? "went off by itself"
                       : PersonIsNear(one.at)                         ? "is left out: the person's character is near"
                       : SetBlast({}, one.at, one.kind, one.size, -1) ? "is asked for"
                                                                      : "could not be set";
    log::Line("blasts: the film's explosion %d of frame %d at (%.2f, %.2f, %.2f), size %.2f, %s at frame %.1f", one.kind, one.frame, one.at[0], one.at[1],
              one.at[2], one.size, went, frame);
  }
}

// On the script thread: a recording's gun. One the person shot dead (Item::dies_at) falls as it was recorded (KeepBodies)
// and lives on for the game. Without a recorded fall it is killed at its frame: as the film plays through it, by a shot from
// its killer's weapon; put past it, where it stands; and put back before it, it is made again, alive. How it fell is kept
// for the next time (plugin/kept_falls.h). Until then nothing hurts it. An actor with a gun (Item::gun) in an aim is held
// where the film has it, facing whom or what the person aimed at (core/gunplay.h AimToPlay): the game fights them
// with the weapon in its hand (its own aim, shots and reloads) when the film is played
// into an aim at someone the person stood still for; else the weapon is kept on them. Its other shots are bullets of that
// weapon from its hand to where the person's went, as the film plays through them.
bool g_last_shots_gone = false;   // in the tick before, the film's shots up to its end were fired
void KeepGuns() {
  LookForBlasts();
  throws::KeepBlasts();
  const bool last_gone = std::exchange(g_last_shots_gone, false);
  using natives::Args;
  using natives::Call;
  const int fps = std::max(1, g_doc->film().fps);
  const GaitTable gaits = MeasuredGaits();
  const bool acting = !WorldStands() && FilmRuns();
  const double frame = g_doc->scene_time();
  for (auto it = g_leases.begin(); it != g_leases.end();) {
    const Item* item = ActorItem(it->first);
    Lease& lease = it->second;
    actors::Actor actor;
    const bool there = item && actors::Find(lease.actor, &actor) && actor.there;
    const bool down = there && (item->dies_at >= 0 || lease.dead) && game::Down(actor.ped);
    if (there && AliveAgain(item->dies_at, MomentToShow(frame), lease.dead, down)) {
      // Back before its death, or without one now (trimmed off, or another film's): a new ped where the film has it (KeepCast).
      log::Line("guns: actor %d is alive again at frame %.0f", it->first, frame);
      actors::Remove(lease.actor);
      it = g_leases.erase(it);
      continue;
    }
    if (!there || item->dies_at < 0) {
      lease.dead = lease.falls = false;
      ++it;
      continue;
    }
    const bool due = DeadAt(item->dies_at, MomentToShow(frame));
    // Played through its death, not put past it. One who is dead in the first frame of the film lies there.
    const bool through = acting && item->dies_at > 0 && frame - item->dies_at < kDiesWithin * fps;
    if (due && !down && ((lease.real.place && (lease.real.now.fallen || lease.real.kept)) || FallToCome(*item, lease))) {
      game::Invincible(actor.ped, true);
      if (!lease.dead) {
        if (through) ShotOfTheKiller(*item, actor.ped, frame, fps);
        log::Pass("guns: actor %d dies at frame %.0f (it falls as %s)", it->first, frame, lease.real.kept ? "in an earlier pass" : "recorded");
      }
      lease.dead = lease.falls = true;
    } else if (due && !down) {
      const natives::Entity killer = item->killed_by > 0 ? LivingPed(item->killed_by) : natives::Entity{};
      const bool on_foot = item->marked && lease.ride == Lease::Ride::None && !lease.perched && !lease.climbing && lease.act.empty();
      if (!through && on_foot) {
        // Put past its death it falls where the film has it then, not where it stood before.
        const Stand at = BodyAt(*item, *PlanNow(*item), item->dies_at, fps, gaits);
        float feet[3] = {at.position[0], at.position[1], at.position[2]};
        LiesLow(*item, at.position.data(), actor.ped, &feet[1]);
        game::Put(actor.ped, feet, at.heading);
      }
      falls::Begin(actor.ped);
      game::Kill(actor.ped, killer);
      if (on_foot) kept_falls::Begin(FallOf(*item), actor.ped);
      if (through) ShotOfTheKiller(*item, actor.ped, frame, fps);
      lease.dead = true;
      lease.falls = false;
      log::Line("guns: actor %d dies at frame %.0f (%s)", it->first, frame, through ? "shot" : "put past its death");
      RunTheWorldFor(1.5f, "one put past its death falls");
    } else if (due) {
      lease.dead = true;
      lease.falls = false;
      // A film paused in the middle of the fall shows that moment; put anywhere else, it shows how it ended.
      if (kept_falls::Follow(it->first, actor.ped) && !g_held.holding()) RunTheWorldFor(0.1f, "one who fell comes to rest");
      if (!acting && !g_held.holding() && kept_falls::TakesOver(it->first)) {
        // While the film stands: one that lives comes for it and shows the fall that was kept.
        actors::Remove(lease.actor);
        it = g_leases.erase(it);
        continue;
      }
    } else {
      lease.dead = lease.falls = false;
      lease.real.falls_missed = 0;
      game::Invincible(actor.ped, true);   // a ghost given back can be hurt (game::Ghost)
    }
    ++it;
  }
  // The film came to its end in this tick: the shots since the last one, up to its last frame, that did not go before it. Nothing is thrown any more, it
  // would hang in a world that stands.
  if (g_film_ended) ForgetThrown();
  if (g_film_ended && g_film_follows && !WorldStands()) {
    for (auto& [item_id, lease] : g_leases) {
      const Item* item = ActorItem(item_id);
      actors::Actor actor;
      if (!item || item->gun.empty() || lease.dead || !actors::Find(lease.actor, &actor) || !actor.there) continue;
      FireShots(*item, actor.ped, lease.aim, ShotsPlayed(item->gun, lease.gun_frame, frame, kShotPlayedWithin), fps, false);
      lease.gun_frame = -1;
    }
  }
  // Held (a paused or frozen film at the moment the game played it to), a fight stands as it is: the world stands
  // (KeepWorld: time scale 0 and the timer's smallest step lowered), so its shots wait with it.
  if (g_held.holding()) return;
  // The playhead was put elsewhere under a playing film: nothing between is fired.
  const bool moved = g_doc->playing() && !g_film_follows;
  int loop_from = 0, loop_to = 0;
  const bool round = g_film_went_round && g_doc->GoesRound(&loop_from, &loop_to);
  const double loop_begins = g_doc->shot().SceneAt(loop_from), loop_ends = g_doc->shot().SceneAt(loop_to);
  // The film ends with the step told now, or one a little longer: its last shots go in this tick. At the end the world stands,
  // and the game holds their sound back. A video's frames are told one by one.
  const int ends = acting && !moved && !g_exporting.load() && !g_step.on && !g_sound_pass.on ? g_doc->EndsWithin(1.5 * g_ahead.film) : -1;
  const double last = ends >= 0 ? g_doc->shot().SceneAt(ends) : -1;
  g_last_shots_gone = ends >= 0 || (last_gone && acting && !moved && !round);   // a shorter step than the last may not reach it
  if (moved || round || (!acting && std::fabs(frame - g_thrown_frame) > 1)) ForgetThrown();
  if (acting) FollowThrown(frame, fps);
  for (auto& [item_id, lease] : g_leases) {
    const Item* item = ActorItem(item_id);
    actors::Actor actor;
    const bool there = item && !item->gun.empty() && !lease.dead && actors::Find(lease.actor, &actor) && actor.there;
    // A clip of its track is what the person wants to see it do.
    const bool free = there && lease.ride == Lease::Ride::None && !lease.put_away && lease.act.empty() && !lease.at_store &&
                      !lease.perched && !lease.climbing && !lease.real.place && !lease.fell.now && ClipAt(item->clips, frame) < 0;
    const AimNow was = lease.aim;
    AimNow now = free ? AimToPlay(item->gun, frame, fps, acting, was, g_aims_fight.load(std::memory_order_relaxed)) : AimNow{};
    const GunAim* aim = now.by != AimBy::None ? &item->gun.aims[static_cast<size_t>(now.aim)] : nullptr;
    const natives::Entity target = aim && aim->target > 0 ? LivingPed(aim->target) : natives::Entity{};
    if (now.by == AimBy::Fight && (!target.valid() || item->hidden)) now.by = AimBy::Hold;   // the game's fight has its own shots
    float point[3] = {};
    if (now.by == AimBy::Hold && !AimPointOf(*aim, point)) now = AimNow{};
    Standing stands;
    if (now.by != AimBy::None) stands = StandingOf(*item);
    bool same = now.by != AimBy::None && was.by == now.by && was.aim == now.aim;
    const bool runs = acting || g_exporting.load();   // a video about to begin runs too: who walks in its aim gets going
    if (now.by != AimBy::None && runs && (!same || !lease.aim_runs)) {
      // Only an aim the person stood for (and, begun ahead, stood still for until it), from where a long one began.
      const std::shared_ptr<const ActorPlan> plan = PlanNow(*item);
      const Stand from = StandByPlan(*item, *plan, std::min(frame, static_cast<double>(AimRunFrom(item->gun, now.aim))), fps, gaits);
      const Stand until = StandByPlan(*item, *plan, aim->until, fps, gaits);
      if (std::hypot(until.position[0] - from.position[0], until.position[2] - from.position[2]) > kAimStill) now = AimNow{};
    }
    // The next stretch of one long aim, as the film plays on into it: only its point is another.
    if (now.by == AimBy::Hold && was.by == AimBy::Hold && acting && lease.aim_told && AimGoesOn(item->gun, was.aim, now.aim)) same = true;
    // Another moment of the same aim, with the film standing: put there anew.
    const float shift = same ? std::hypot(stands.place[0] - lease.aim_place[0], stands.place[2] - lease.aim_place[2]) : 0.0f;
    if (same && !acting && shift > kAimPutAgain) same = false;
    if (now.by == AimBy::None) {
      if (lease.aiming()) {
        if (there) Call(kClearPedTasksNow, Args().E(actor.ped).B(true).B(false));
        lease.placed = false;   // KeepCast puts it where the film has it
      }
      lease.aim_told = false;
    } else if (!same) {
      float at[3] = {point[0], point[1], point[2]};
      float heading = stands.heading;
      if (now.by == AimBy::Hold || game::Where(target, at, nullptr)) heading = std::atan2(-(at[0] - stands.place[0]), -(at[2] - stands.place[2]));
      actors::Move(lease.actor, stands.place, heading);
      std::memcpy(lease.mark, stands.place, sizeof(lease.mark));
      std::memcpy(lease.aim_place, stands.place, sizeof(lease.aim_place));
      lease.heading = heading;
      lease.placed = true;
      lease.aim_told = false;
    } else if (now.by == AimBy::Fight && !lease.aim_told) {
      // The tick after it was put there (and its walk halted): the game's fight, from where it stands. Let go: a
      // frozen ped in a fight holds its weapon low and never raises it (seen 2026-12-16); stationary, it stays.
      Call(kClearPedTasksNow, Args().E(actor.ped).B(true).B(false));
      game::Freeze(actor.ped, false);
      Call(kSetPedCombatMovement, Args().E(actor.ped).I(0));
      Call(kSetPedCombatAttributes, Args().E(actor.ped).I(kCombatUseCover).B(false));
      Call(kSetPedCombatAttributes, Args().E(actor.ped).I(kCombatCanCharge).B(false));
      Call(kSetPedCombatAttributes, Args().E(actor.ped).I(kCombatCanChaseOnFoot).B(false));
      Call(kSetPedCombatAttributes, Args().E(actor.ped).I(kCombatAlwaysFight).B(true));
      Call(kSetPedCombatAttributes, Args().E(actor.ped).I(kCombatDisableFlee).B(true));
      Call(kTaskCombatPed, Args().E(actor.ped).E(target).U(0).I(0).I(0).I(0));
      lease.aim_told = true;
      log::Line("guns: actor %d fights actor %d (aim %d, frames %d to %d)", item_id, aim->target, now.aim, aim->from, aim->until);
    } else if (now.by == AimBy::Fight) {
      game::Freeze(actor.ped, false);   // were it put on its mark again after it was told
    } else {
      game::Freeze(actor.ped, false);
      // Told again when what it aims at, or its own place, has moved, or the game took the task from it.
      const bool again = !lease.aim_told || shift > kAimSteps || AimTurnBetween(stands.place, lease.aim_point, point) > kWeaponAimTurn ||
                         Call(kGetScriptTaskStatus, Args().E(actor.ped).I(kAimWhileGoingTask).B(false)).Int() == kTaskGone;
      const bool drawn = lease.aim_told || WeaponDrawn(actor.ped, HeldAt(item->gun, frame, nullptr));
      if (again && drawn) {
        if (!lease.aim_told) {
          Call(kClearPedTasksNow, Args().E(actor.ped).B(true).B(false));
          lease.raise_from = game_clock::Total().world;
          lease.raised_at = -1;
        }
        AimFrom(actor.ped, stands.place, point);
        std::memcpy(lease.aim_place, stands.place, sizeof(lease.aim_place));
        std::memcpy(lease.aim_point, point, sizeof(lease.aim_point));
      }
      if (!lease.aim_told && drawn) {
        log::Line("guns: actor %d holds its aim %d (frames %d to %d) at (%.2f, %.2f, %.2f)", item_id, now.aim, aim->from, aim->until,
                  point[0], point[1], point[2]);
      }
      if (drawn) {
        lease.aim_told = true;
        WeaponUp(&lease, item_id, actor.ped, point);
      }
    }
    lease.aim = now;
    lease.aim_runs = runs;
    if (there && acting && round) {
      FireShots(*item, actor.ped, now,
                ShotsPlayedRound(item->gun, g_film_followed_round ? lease.gun_frame : -1, loop_ends, loop_begins, frame, kShotPlayedWithin), fps, true);
      if (!item->hidden && !ReloadsPlayed(item->gun, loop_begins - 1.0, frame, kShotPlayedWithin).empty()) game::Reload(actor.ped);
    } else if (there && acting && !moved) {
      FireShots(*item, actor.ped, now, ShotsPlayed(item->gun, lease.gun_frame, frame, kShotPlayedWithin), fps, true);
      if (!item->hidden && !ReloadsPlayed(item->gun, lease.gun_frame, frame, kShotPlayedWithin).empty()) {
        if (game::Reload(actor.ped)) log::Line("guns: actor %d reloads at frame %.0f", item->id, frame);
      }
      // If the user scrubbed in between a throw's release frame and its recorded detonation frame, g_thrown_out never saw the
      // release, so fire the recorded blast directly when playback crosses the detonation moment.
      if (lease.gun_frame >= 0 && frame > lease.gun_frame && frame - lease.gun_frame <= kShotPlayedWithin && !item->hidden) {
        for (const GunShot& shot : item->gun.shots) {
          if (!shot.landed.known() || shot.landed.blast == kNoBlast) continue;
          const double blast_frame = static_cast<double>(shot.frame) + static_cast<double>(shot.landed.after) * fps;
          if (blast_frame <= lease.gun_frame || blast_frame > frame) continue;
          // One that was thrown goes off by itself, or did, earlier than in the recording.
          const bool tracked = std::any_of(g_thrown_out.begin(), g_thrown_out.end(),
                                           [&](const ThrownOut& t) { return t.item == item->id && t.frame == shot.frame; }) ||
                               std::find(g_thrown_over.begin(), g_thrown_over.end(), std::make_pair(item->id, shot.frame)) != g_thrown_over.end();
          if (tracked) continue;
          const float* at = shot.landed.at;
          if (!PersonIsNear(at) && !BlewUpJustNow(shot.landed.blast, at) && SetBlast(actor.ped, at, shot.landed.blast)) {
            log::Line("guns: actor %d's throw from frame %d detonates (blast %d) at frame %.0f after scrubbing past release", item->id, shot.frame,
                      shot.landed.blast, frame);
          }
        }
      }
    }
    // Up to which frame they are fired: the film may take a tick more to its end than it was told.
    double fired = there && last_gone && acting && !moved && !round ? std::max(frame, lease.gun_frame) : frame;
    if (there && last > fired) {
      FireShots(*item, actor.ped, now, ShotsPlayed(item->gun, fired, last, kShotPlayedWithin), fps, false);
      fired = last;
    }
    // Kept in a freeze of the shot as well: one the film begins in is over before the first frame is left.
    const bool passes = FilmRuns() && !StoodByHand();
    lease.gun_frame = there && (passes || VideoGetsReady()) ? std::max(0.0, MomentToShow(fired)) : -1;
  }
}

// Weapon moves (core/weapon_moves.h): what an actor does with the weapon in its hands while the playhead is in a clip
// "Scenes/Weapon/<move>" of its track, or while the animation browser plays one on it by hand. The game's fight the
// Actor page's Aim at used to tell made the actor fight the camera, with another animation each time, and drift off
// its mark. An aim is now the game's aim while
// going to a place (TASK_GO_TO_COORD_WHILE_AIMING_AT_COORD), sent to where the actor stands, at a point the move gives
// (what Aim at names, the ground ahead, the sky): no fight, no shot, no step. With its time -1 it never ends (with 0 it
// ended 3.5 s of the world after the tell, with 20000 after 1.6 s).
// TASK_RELOAD_WEAPON (0xA94632D29D2D6E90) did nothing on a full magazine, and SET_AMMO_IN_CLIP crashes 1.0.2.1 (Kerosene
// ammo.cpp): no Reload move until a clip of the game can be played.
// The point an actor's move aims at, from where the film has it: Aim at's actor (its chest), vehicle or camera (where the
// camera rests while the film stands, else where it is), else straight ahead.
void WeaponPointOf(const Item& item, WeaponMove move, const Standing& stands, float out[3]) {
  float toward[3] = {};
  bool has = false;
  if (item.aim_target > 0 && item.aim_target != item.id) {
    for (const Item& one : g_doc->shot().items) {
      if (one.id != item.aim_target) continue;
      if (one.kind == ItemKind::Actor) {
        const natives::Entity ped = LivingPed(one.id);
        has = ped.valid() && ChestOf(ped, toward);
      } else if (one.kind == ItemKind::Camera) {
        if (g_world_stood && g_view_rest.known) {
          std::memcpy(toward, g_view_rest.rested, sizeof(toward));
        } else {
          std::memcpy(toward, fly::Get().position, sizeof(toward));
        }
        has = true;
      }
      if (!has) has = PlaceOfTarget(one.id, toward);
    }
  }
  WeaponMovePoint(move, stands.place, stands.heading, has ? toward : nullptr, out);
}

void KeepAims() {
  using natives::Args;
  using natives::Call;
  const int frame = g_doc->playhead();
  for (auto& [item_id, lease] : g_leases) {
    const Item* item = ActorItem(item_id);
    actors::Actor actor;
    const bool there = item && actors::Find(lease.actor, &actor) && actor.there;
    uint32_t weapon = 0;
    if (there) {
      if (!CityWeapon(item->weapon, &weapon)) weapon = 0;
      bool recorded = false;
      const uint32_t held = HeldAt(item->gun, g_doc->scene_time(), &recorded);
      if (recorded) weapon = held;
    }
    // The move: one of the film's clips at the playhead, else one played by hand from the browser.
    WeaponMove move = WeaponMove::None;
    int clip_start = -1;
    if (there) {
      const int at = WeaponMoveAt(item->clips, frame);
      if (at >= 0) {
        move = WeaponMoveOf(item->clips[static_cast<size_t>(at)].label);
        clip_start = item->clips[static_cast<size_t>(at)].start;
        lease.weapon_hand = WeaponMove::None;   // the film's clip takes over from one played by hand
      } else {
        move = lease.weapon_hand;
      }
    }
    if (!AimsAPoint(move)) move = WeaponMove::None;
    const bool scene = lease.scene_told != 0 || lease.scene_hand != 0 || lease.scene_leaving != 0 || !lease.perf.path.empty() ||
                       !lease.perf_hand.empty();
    const bool free = there && weapon != 0 && weapon != kUnarmedWeapon && !lease.dead && !lease.aiming() &&
                      lease.ride == Lease::Ride::None && !lease.put_away && lease.act.empty() && !lease.at_store && !scene &&
                      !lease.perched && !lease.climbing && !lease.real.place && !g_walk_follower.Walking(item_id);
    if (!free || move == WeaponMove::None) {
      if (lease.weapon_move != WeaponMove::None) {
        // A scene or a recording's fight told over it has its own task now: left to it.
        if (there && !scene && !lease.aiming()) Call(kClearPedTasksNow, Args().E(actor.ped).B(true).B(false));
        log::Line("weapon: actor %d is done with \"%s\"", item_id, WeaponMovePath(lease.weapon_move).c_str());
        lease.weapon_move = WeaponMove::None;
        lease.weapon_told = false;
        lease.placed = false;   // KeepCast puts it where the film has it
      }
      continue;
    }
    if (lease.weapon_move != move || lease.weapon_clip != clip_start) {
      // A move begins: this tick KeepCast puts it on its place facing what it aims at; told the next.
      if (lease.weapon_move != WeaponMove::None) Call(kClearPedTasksNow, Args().E(actor.ped).B(true).B(false));
      lease.weapon_move = move;
      lease.weapon_clip = clip_start;
      lease.weapon_told = false;
      lease.weapon_fresh = true;
      lease.placed = false;
      continue;
    }
    game::Freeze(actor.ped, false);   // were it put on its mark again: frozen, it plays nothing
    const Standing stands = StandingOf(*item);
    float point[3] = {};
    WeaponPointOf(*item, move, stands, point);
    if (lease.weapon_told) {
      // Told again when what it aims at moved, or the game took the task from it (KeepCast put it on its mark again).
      const bool turned = AimTurnBetween(stands.place, lease.weapon_point, point) > kWeaponAimTurn;
      const bool gone = Call(kGetScriptTaskStatus, Args().E(actor.ped).I(kAimWhileGoingTask).B(false)).Int() == kTaskGone;
      if (!turned && !gone) {
        WeaponUp(&lease, item_id, actor.ped, point);
        continue;
      }
      if (gone) log::Line("weapon: actor %d's aim was gone: told again", item_id);
    }
    if (lease.weapon_fresh) {
      if (!WeaponDrawn(actor.ped, weapon)) continue;
      Call(kClearPedTasksNow, Args().E(actor.ped).B(true).B(false));
      lease.raise_from = game_clock::Total().world;
      lease.raised_at = -1;
    }
    AimFrom(actor.ped, stands.place, point);
    std::memcpy(lease.weapon_point, point, sizeof(point));
    if (!lease.weapon_told) {
      log::Line("weapon: actor %d: \"%s\" at (%.2f, %.2f, %.2f), weapon %08X", item_id, WeaponMovePath(move).c_str(), point[0],
                point[1], point[2], weapon);
    }
    lease.weapon_told = true;
    WeaponUp(&lease, item_id, actor.ped, point);
    lease.weapon_fresh = false;
  }
}

// Performances (core/game_performances.h): the game's own clips, played on an actor while the playhead is in a clip
// "Performances/<folder>/<title>" of its track, or by hand from the animation browser. The game's fight played
// another animation each time and drifted off the mark. So a performance is the game's clip
// player (PLAY_ENTITY_SCRIPTED_ANIM, plugin/clip_player.h) told the moment of the clip the playhead is at, with its
// start at the actor's mark: the same frame each time the film is played, where it was placed.
// While the film plays the game plays the clip on at the clip's speed (its rate over the world's seconds in a film's
// second) and is told again only where it would be off the film's moment (the playhead moved, a clip played backward
// or past the end of one that does not loop: core/game_performances.h TellAgain); while the film stands it is told
// that moment held (rate 0), and the world runs long enough for it to be drawn.
// The clip player's blend in (core/game_performances.h ClipBlendFor, kClipAtOnce): the seconds it takes, 0 at once.
// Measured 2026-12-18: after 0.3 s of the world a clip told with 0 was all
// there, with 8 half, with 100 or 1000 not at all (the actor stood as before).
constexpr float kPerformanceCut = kClipAtOnce;     // a moment posed, a correction: at once
constexpr float kFaceBlend = 0.15f;               // seconds from one face to the next
constexpr float kFaceHolds = 3600.0f;             // a moment of a face held: until it is told another
constexpr float kPerformancePoseSeconds = 0.15f;   // the world's time a moment told while it stands takes to be drawn
constexpr int kScriptedAnimTask = 151;             // the script id PLAY_ENTITY_SCRIPTED_ANIM gives its task (1.0.2.1)
constexpr double kPerformanceGoneMs = 600;         // a tell this old (the world's time) whose task is gone was dropped
float WorldPerFilm();

void EndPerformance(Lease* lease, const natives::Entity* ped, int item_id, const char* why, bool keep_placed = false) {
  if (lease->perf.path.empty()) return;
  if (ped) {
    if (lease->perf_upper) performances::StopUpperBody(*ped);
    else performances::Stop(*ped);
  }
  log::Line("performance: actor %d is done with \"%s\" (%s; told %d times)", item_id, lease->perf.path.c_str(), why, lease->perf_tells);
  lease->perf = PerformanceTell{};
  lease->perf_tells = 0;
  lease->perf_upper = false;
  lease->perf_goes = false;
  if (!keep_placed) lease->placed = false;   // KeepCast puts it where the film has it
}

// What the film's actors hold, and the cash around them (core/hand_props.h, plugin/props.h): made, fastened to a
// hand, laid on the floor, and taken away again with the actor or the wish.
struct TriedFit {
  std::string bone;
  float offset[3] = {};
  float rotation[3] = {};
};
std::map<std::string, TriedFit> g_tried_fits;   // TryFit's, by "<prop>/<right|left>"; with g_mutex held

// Since when a clip of the film's is not in memory yet (GetTickCount64; 0 for none): a video waits for it, for a while.
ULONGLONG g_clips_late = 0;
bool g_clip_missing = false;                  // one of them in this tick
constexpr ULONGLONG kClipsWaitedFor = 5000;   // ms: one the game does not have at all never comes


const GamePerformance& GripPerformance(const GripClip& clip) {
  static std::map<std::string, GamePerformance> known;
  GamePerformance& one = known[clip.dict];
  if (one.dict.empty()) {
    one.path = one.dict = clip.dict;
    one.clip = clip.clip;
    one.seconds = 1.0f;
    one.loops = true;
  }
  return one;
}

// What the rest of its body plays: a performance, or what goes on underneath.
const std::string& BodyPlays(const Lease& lease) { return lease.perf.path.empty() ? lease.stand.path : lease.perf.path; }

// Whoever holds something has the hand closed round it, whatever the rest of the body does (core/hand_props.h GripFor). There
// is one layer for it: a clip of the upper body has it before a grip, the right hand before the left; what is not gripped then
// is put where the grip would have it (KeepProps).
void KeepGrips() {
  const double world_ms = g_world_clock.ms();
  const bool runs = FilmRuns() && !WorldStands();
  for (auto& [item_id, lease] : g_leases) {
    const Item* item = ActorItem(item_id);
    actors::Actor actor;
    if (!item || !actors::Find(lease.actor, &actor) || !actor.there || lease.perf_upper) {
      lease.grip.clear();
      continue;
    }
    if (lease.grip.empty() && item->hold_right.empty() && item->hold_left.empty()) continue;
    if (lease.sex == -2) lease.sex = game::Human(actor.ped) ? game::Male(actor.ped) : -1;
    GripClip want;
    bool left = false;
    for (const bool side : {false, true}) {
      if (lease.dead || lease.sex < 0) break;
      const HandProp* prop = FindHandProp(side ? item->hold_left : item->hold_right);
      if (!prop || !WeaponInHand(*item, side).empty() || HoldsItself(*prop, side, BodyPlays(lease))) continue;
      want = GripFor(*prop, side, lease.sex == 0);
      left = side;
      if (!want.dict.empty()) break;
    }
    if (want.dict.empty()) {
      if (!lease.grip.empty()) {
        performances::StopUpperBody(actor.ped);
        if (!runs) RunTheWorldFor(kPerformancePoseSeconds, "a hand is opened again");
      }
      lease.grip.clear();
      continue;
    }
    const GamePerformance& grip = GripPerformance(want);
    if (!performances::Ready(grip)) {
      g_clip_missing = true;
      continue;
    }
    // Told again when something cleared the ped's tasks.
    const bool same = lease.grip == want.dict;
    if (runs || !same || lease.grip_frame != g_doc->playhead()) lease.grip_again = 0;
    lease.grip_frame = g_doc->playhead();
    if (same && (!GripMayBeToldAgain(runs, world_ms - lease.grip_ms, lease.grip_again) ||
                 natives::Call(kGetScriptTaskStatus, natives::Args().E(actor.ped).I(clip_player::kScriptedAnimSecondaryTask).B(false)).Int() != kTaskGone)) {
      continue;
    }
    if (same) ++lease.grip_again;
    std::string why;
    if (!performances::CloseHand(actor.ped, grip, want.phase, left, &why)) {
      log::Line("grip: actor %d: \"%s\" was not played: %s", item_id, want.dict.c_str(), why.c_str());
      continue;
    }
    if (lease.grip != want.dict) log::Pass("grip: actor %d closes the %s hand (%s)", item_id, left ? "left" : "right", want.dict.c_str());
    lease.grip = want.dict;
    lease.grip_left = left;
    lease.grip_ms = world_ms;
    if (!runs) RunTheWorldFor(kPerformancePoseSeconds, "a hand is closed round what it holds");
  }
}

// An actor's parachute at the playhead (core/chute.h ChuteOfWalks); its things are asked for a little before the first of it,
// so that they are there. False: it has none.
bool ChuteNow(const Item& item, const Lease& lease, ChuteState* now) {
  constexpr double kChuteMadeBefore = 3.0;   // seconds
  if (std::all_of(item.walks.begin(), item.walks.end(), [](const Walk& walk) { return walk.chute.empty(); })) return false;
  const int fps = std::max(1, g_doc->film().fps);
  const ChuteMoment at = ChuteOfWalks(item.walks, BlocksByPlan(item, *PlanNow(item), fps, MeasuredGaits()), g_doc->scene_time(), fps, kChuteMadeBefore);
  *now = lease.ride != Lease::Ride::None || lease.dead ? ChuteState::None : at.now;
  return at.soon;
}

constexpr double kHeldMadeBefore = 3.0;   // seconds

// What somebody held in the recording at the playhead, and soon after it: `each` with the stretch of their movement, the
// number of the one held, itself, and in how many seconds: 0 or less when it is held now.
template <typename Each>
void EachHeld(const Lease& lease, Each each) {
  const int fps = std::max(1, g_doc->film().fps);
  const double time = g_doc->scene_time();
  for (size_t i = 0; i < lease.real.spans.size(); ++i) {
    const BodySpan& span = lease.real.spans[i];
    if (time >= span.until || time < span.from - kHeldMadeBefore * fps) continue;
    const std::shared_ptr<const BodyFile> file = film_movement::Get(span.use.file);
    if (!file || span.use.track < 0 || static_cast<size_t>(span.use.track) >= file->tracks.size()) continue;
    const std::vector<HeldSpan>& held = file->tracks[static_cast<size_t>(span.use.track)].held;
    if (held.empty()) continue;
    for (const HeldShown& one : HeldAt(held, span.at + (time - span.from) / fps, kHeldMadeBefore)) {
      each(i, one.index, held[static_cast<size_t>(one.index)].thing, std::max(one.in, (span.from - time) / fps));
    }
  }
}

// The weapon they had in the hand on a vehicle's seat, now or 0, and in `soon` the one that comes next. It is put away
// before they get out: one in the hand then can be dropped on the way.
uint32_t GunOnTheSeat(const Item& item, const Lease& lease, uint32_t* soon) {
  constexpr double kAwayBefore = 0.5;   // seconds
  constexpr double kTakesLong = 1.5;    // seconds until a weapon told on a seat is in the hand: told before the arm goes out
  const int fps = std::max(1, g_doc->film().fps);
  const double time = g_doc->scene_time();
  const std::vector<Ride> rides = RidesOf(item);
  const bool stays = std::any_of(rides.begin(), rides.end(), [&](const Ride& ride) {
    return time >= ride.from && (ride.until < 0 || time < ride.until - kAwayBefore * fps);
  });
  uint32_t now = 0;
  uint32_t next = 0;
  EachHeld(lease, [&](size_t, int, const HeldThing& thing, double in) {
    if (thing.weapon == 0) return;
    const bool there = stays && lease.ride == Lease::Ride::In;
    if (in <= 0) {
      if (there) now = thing.weapon;
      return;
    }
    if (*soon == 0) *soon = thing.weapon;
    if (there && in <= kTakesLong && next == 0 && FilmRuns() && !arms::Thrown(thing.weapon)) next = thing.weapon;
  });
  return now != 0 ? now : next;
}

// What they held in the recording (core/held_things.h) but weapons, as their movement is at the playhead, asked for a little
// before it is seen. A hand the film's own prop or weapon has keeps that.
void HeldAsRecorded(const Item& item, const Lease& lease, const natives::Entity& ped, std::vector<props::Want>* wants) {
  constexpr size_t kMostAtOnce = 6;
  if (lease.dead) return;
  const Lease::Real& real = lease.real;
  const size_t others = wants->size();
  // With a recorded weapon the hand has that (KeepArms), but for one the game would not give.
  bool gun_recorded = false;
  const uint32_t gun = HeldAt(item.gun, g_doc->scene_time(), &gun_recorded);
  const bool armed = gun_recorded && gun != 0 && gun != kUnarmedWeapon && lease.ride == Lease::Ride::None &&
                     (arms::KindOf(gun) != nullptr || game::CarriedWeapon(ped) == gun);
  EachHeld(lease, [&](size_t i, int index, const HeldThing& thing, double in) {
    const bool now = in <= 0;
    if (thing.weapon != 0 || armed || !(thing.left ? item.hold_left : item.hold_right).empty() || (!gun_recorded && !WeaponInHand(item, thing.left).empty())) return;
    const BodySpan& span = real.spans[i];
    props::Want want;
    want.key = "held " + span.use.file + " " + std::to_string(span.use.track) + "/" + std::to_string(index);   // the same from a walk to a seat
    want.model = thing.model;
    want.bone = bones::ById(thing.bone);
    for (int k = 0; k < 3; ++k) {
      want.offset[k] = thing.offset[k];
      want.rotation[k] = thing.rotation[k];
    }
    // On the seat or on their feet as the recording has them, and their body the recording's.
    want.seen = want.awaited = now && real.now.span == static_cast<int>(i) && real.now.upper >= 0.5f &&
                               lease.ride == (span.walk < 0 ? Lease::Ride::In : Lease::Ride::None);
    const auto had = std::find_if(wants->begin(), wants->end(), [&](const props::Want& other) { return other.key == want.key; });
    if (had != wants->end()) {
      if (want.seen) *had = want;
    } else if (wants->size() < others + kMostAtOnce) {
      wants->push_back(want);
    }
  });
}

void KeepProps() {
  for (auto& [item_id, lease] : g_leases) {
    actors::Actor actor;
    const Item* item = ActorItem(item_id);
    if (!item || !actors::Find(lease.actor, &actor) || !actor.there) continue;
    std::vector<props::Want> wants;
    const auto hand = [&](const std::string& key, bool left) {
      const HandProp* prop = FindHandProp(key);
      if (!prop) return;
      // Closed round it, or held by the clip the body plays, the hand's prop bone is where the thing goes.
      const bool closed = !lease.grip.empty() && lease.grip_left == left;
      const HandFit fit = closed || HoldsItself(*prop, left, BodyPlays(lease)) ? FitFor(*prop, left) : FitWithoutGrip(*prop, left);
      props::Want want;
      want.key = left ? "left" : "right";
      want.awaited = true;
      want.model = ModelKey(prop->model);
      want.bone = fit.bone;
      const auto tried = g_tried_fits.find(std::string(prop->key) + (left ? "/left" : "/right"));
      for (int i = 0; i < 3; ++i) {
        want.offset[i] = tried != g_tried_fits.end() ? tried->second.offset[i] : fit.offset[i];
        const float degrees = tried != g_tried_fits.end() ? tried->second.rotation[i] : fit.rotation[i];
        want.rotation[i] = degrees * 0.0174532925f;   // this build's attach takes radians
      }
      if (tried != g_tried_fits.end()) want.bone = tried->second.bone;
      wants.push_back(want);
    };
    if (!lease.dead) {
      // Not in a hand its weapon has (core/hand_props.h WeaponInHand).
      if (WeaponInHand(*item, false).empty()) hand(item->hold_right, false);
      if (WeaponInHand(*item, true).empty()) hand(item->hold_left, true);
    }
    if (item->floor_cash > 0) {
      // Around the mark, each on the ground there and turned its own way (fastened to a stand-in: plugin/props.h).
      const float turn = item->heading * 0.0174532925f;
      const float c = std::cos(turn), s = std::sin(turn);
      int number = 0;
      for (const FloorCash& one : SpreadCash(item->floor_cash)) {
        props::Want want;
        want.key = "floor " + std::to_string(number++);
        want.model = ModelKey(one.model);
        want.place[0] = item->position[0] + one.across * c + one.along * s;
        want.place[1] = item->position[1];
        want.place[2] = item->position[2] - one.across * s + one.along * c;
        want.heading = turn + one.turn;
        wants.push_back(want);
      }
    }
    HeldAsRecorded(*item, lease, actor.ped, &wants);
    if (ChuteState chute = ChuteState::None; ChuteNow(*item, lease, &chute)) {
      const size_t from = wants.size();
      parachute::AddWants(actor.ped, chute, &wants);
      for (size_t i = from; i < wants.size(); ++i) {
        const auto tried = g_tried_fits.find(wants[i].key + "/right");
        if (tried == g_tried_fits.end()) continue;
        wants[i].bone = tried->second.bone;
        for (int k = 0; k < 3; ++k) {
          wants[i].offset[k] = tried->second.offset[k];
          wants[i].rotation[k] = tried->second.rotation[k] * 0.0174532925f;
        }
      }
    }
    props::StandIn stand_in;
    stand_in.model = ModelKey(lease.kit);
    for (int i = 0; i < 3; ++i) stand_in.place[i] = item->position[i];
    stand_in.heading = item->heading * 0.0174532925f;
    props::Keep(item_id, actor.ped, wants, stand_in, lease.visible);
  }
  props::EndTick();
}

// The scene's props where the film has them (core/scene_props.h); a hidden one is not in the game.
void KeepSceneProps() {
  std::vector<scene_props::Want> wants;
  for (const Item& item : g_doc->shot().items) {
    if (item.kind != ItemKind::Prop || item.hidden || item.kit.empty()) continue;
    if (static_cast<int>(wants.size()) >= kMostSceneProps) break;
    scene_props::Want want;
    want.item = item.id;
    want.name = item.kit;
    want.model = ModelKey(item.kit);
    for (int i = 0; i < 3; ++i) want.position[i] = item.position[i];
    want.heading = item.heading;
    for (int i = 0; i < 2; ++i) want.tilt[i] = item.tilt[i];
    want.solid = item.solid;
    want.screen_movie = item.screen_movie;
    want.screen_brightness = ClampScreenBrightness(item.screen_brightness);
    wants.push_back(std::move(want));
  }
  const bool pictures = g_exporting.load() || g_still_running.load();   // a still of several samples sees one frame of a video
  scene_props::Keep(wants, pictures ? std::max(0.0, g_doc->scene_time() / std::max(1, g_doc->film().fps)) : -1.0);
}

// Keep existing film labels. Only Aim needs an aiming task. The other two are filmed poses.
const GamePerformance* PerformanceOf(const Item& item, const std::string& path) {
  const WeaponMove move = WeaponMoveOf(path);
  if (move == WeaponMove::None) return performances::Find(path);
  const std::string kind = WeaponKindOf(item.weapon);
  if (kind.empty()) return nullptr;
  if (move == WeaponMove::Skyward) return performances::Find("Performances/Guns/Carry/Raise overhead, one hand");
  if (move != WeaponMove::LowReady) return nullptr;
  const bool small = kind == "pistol" || kind == "revolver";
  return performances::Find(small ? "Performances/Guns/Carry/Relaxed low hold"
                                 : "Performances/Guns/Carry/Muzzle down at the side");
}

const GamePerformance* PerformanceOfClip(const Item& actor, const Clip& clip) { return PerformanceOf(actor, clip.label); }

constexpr float kStandsOverGround = 0.35f;    // metres between a mark and the ground its actor stands on, up or down
// The height of the ground (or whatever one stands on there) under a mark, where it is near enough for someone put on the
// mark to come to stand on it: held, the ped does not settle on it by itself.
bool GroundUnder(const float mark[3], const natives::Entity& ped, float* height, int what = game::kProbeStanding) {
  const float from[3] = {mark[0], mark[1] + kStandsOverGround, mark[2]};
  const float to[3] = {mark[0], mark[1] - kStandsOverGround, mark[2]};
  float hit[3] = {};
  if (!game::Probe(from, to, hit, ped, what)) return false;
  *height = hit[1];
  return true;
}

// A mark off the ground (core/way_ground.h kOffTheGround) has its performance played at its own height, wherever the clip
// goes. (Fastened to a stand-in instead, the ped swayed by up to 11 cm and turned by up to 40 degrees, another way each time:
// 2026-12-22.) On the ground, one that goes somewhere is told at the ground's height under the body and put by how much that
// has changed since (performances::KeepOnTheWay). Told again for it, the body was back where the clip began for a picture.
constexpr int kWayCastsATick = 24;   // looks for the ground under their ways in one tick of the scripts


std::atomic<bool> g_stands_by_the_film{true};
constexpr int kStandingStart = -3;            // PerformanceTell::clip_start of a standing
constexpr float kStandsOnIt = 0.001f;         // metres (and radians) from their place: there
constexpr float kStandsBackFrom = 0.6f;       // metres: from further off they are put there at once

const GamePerformance& StandingPerformance(const StandingClip& clip) {
  static std::map<const char*, GamePerformance> known;
  GamePerformance& one = known[clip.dict];
  if (one.dict.empty()) {
    one.path = one.dict = clip.dict;
    one.clip = kStandingClipName;
    one.seconds = static_cast<float>(clip.seconds());
    one.loops = true;
  }
  return one;
}

// How an actor stands (core/standing.h); null where the game has it as it likes: an animal, a weapon it has no clip for, a
// recording's gun.
const StandingWay* StandingWayOf(const Item& item, Lease& lease, const natives::Entity& ped) {
  if (!g_stands_by_the_film.load(std::memory_order_relaxed) || !item.gun.held.empty()) return nullptr;
  if (lease.sex == -2) lease.sex = game::Human(ped) ? game::Male(ped) : -1;
  if (lease.sex < 0) return nullptr;
  uint32_t weapon = 0;
  if (!CityWeapon(item.weapon, &weapon) || weapon == kUnarmedWeapon) weapon = 0;
  // Not while it is still drawn or put away.
  uint32_t held = game::HeldWeapon(ped);
  if (held == kUnarmedWeapon) held = 0;
  if (held != weapon) return nullptr;
  return StandingWayFor(lease.sex == 1, weapon ? WeaponKindOf(item.weapon) : std::string(), item.id);
}
// How one lies who was hurt and whose movement was not recorded: a loop of the game's own (data/performances.txt).
constexpr char kLiesHurt[] = "Performances/Poses/Pose lying ground lside";

// What an actor does under its clips (core/underneath.h): the film's performance for it, or its spot's pose on a vehicle; null
// for one that only stands.
const GamePerformance* UnderneathNow(const Item& item, const Lease& lease) {
  if (lease.low) {
    if (const GamePerformance* one = performances::Find(kLiesHurt)) return one;
  }
  if (!item.under.empty()) {
    if (const GamePerformance* one = performances::Find(item.under)) return one;
  }
  const PerchKind* perch = lease.perched ? FindPerch(lease.perch_spot) : nullptr;
  return perch ? performances::Find(PerchPose(*perch, lease.perch_woman)) : nullptr;
}
bool UnderneathReady(const GamePerformance& one) {
  const bool ready = performances::Ready(one);
  g_clip_missing = g_clip_missing || !ready;
  return ready;
}

// Whether all of a way's clips are in memory; asked for at once, so that none waits when its turn comes.
bool StandingReady(const StandingWay& way) {
  bool ready = true;
  for (const StandingClip& clip : way.clips) ready = performances::Ready(StandingPerformance(clip)) && ready;
  g_clip_missing = g_clip_missing || !ready;
  return ready;
}

void KeepPerformances() {
  if (performances::All().empty()) return;
  const int fps = std::max(1, g_doc->film().fps);
  const double frame = g_doc->scene_time();
  const bool runs = FilmRuns() && !WorldStands();
  const float per_film = std::max(0.001f, WorldPerFilm());
  const double world_ms = g_world_clock.ms();
  // Not a vehicle's roof: one may be gone when the clip comes.
  g_way_grounds.Read(kWayCastsATick, [](const float place[3], float* height) { return GroundUnder(place, natives::Entity{}, height, game::kProbeFixed); });
  // Every performance of the film is asked for ahead of its clip: none waits for its dictionary when its clip comes.
  for (const Item& item : g_doc->shot().items) {
    if (item.kind != ItemKind::Actor) continue;
    for (const Clip& clip : item.clips) {
      const GamePerformance* one = PerformanceOf(item, clip.label);
      if (one && !performances::Ready(*one)) g_clip_missing = true;
    }
    if (!item.under.empty()) {
      if (const GamePerformance* one = performances::Find(item.under)) UnderneathReady(*one);
    }
  }
  for (auto& [item_id, lease] : g_leases) {
    const Item* item = ActorItem(item_id);
    actors::Actor actor;
    const bool there = item && actors::Find(lease.actor, &actor) && actor.there;
    if (!there) {
      lease.perf = PerformanceTell{};
      lease.perf_upper = false;
      lease.perf_goes = false;
      lease.perf_hand.clear();
      continue;
    }
    // A browser preview temporarily owns the actor even over a timeline clip. Playback or seeking returns it.
    const int at = lease.perf_hand.empty() ? ClipAt(item->clips, frame) : -1;
    const Clip* clip = at >= 0 ? &item->clips[static_cast<size_t>(at)] : nullptr;
    const std::string& path = clip ? clip->label : lease.perf_hand;
    const WeaponMove pose = WeaponMoveOf(path);
    const GamePerformance* one = PerformanceOf(*item, path);
    if (!one) {
      clip = nullptr;
      lease.perf_hand.clear();
    }
    const bool by_hand = one && !clip;
    // What KeepStanding keeps under it.
    const GamePerformance* under = UnderneathNow(*item, lease);
    // Hard-busy states (dead, fighting, put away, act, store, climbing, scene) own the ped exclusively.
    // Walking and riding in a vehicle allow performance clips to layer onto the upper body via the secondary task tree.
    const bool scene = lease.scene_told != 0 || lease.scene_leaving != 0;
    // The follower is idle on a seek and can start later than the timeline
    // when a ped is streaming. Keep the same blend mode across play/pause.
    bool moving_or_seated = lease.ride != Lease::Ride::None || g_walk_follower.Walking(item_id);
    const std::shared_ptr<const ActorPlan> plan = one && item->marked && !lease.perched ? PlanNow(*item) : nullptr;
    if (!moving_or_seated && plan && !item->walks.empty()) {
      moving_or_seated = WalkAt(BlocksByPlan(*item, *plan, fps, MeasuredGaits()), frame) >= 0;
    }
    // The stretch of the film in which this clip takes the body over the ground.
    const Carried* carry = clip && plan && !moving_or_seated ? CarriedAt(*plan, frame) : nullptr;
    if (carry && carry->clip != at) carry = nullptr;
    const bool hard_busy = lease.dead || lease.aiming() || lease.put_away ||
                           (!lease.act.empty() && !lease.perched) || lease.at_store || lease.climbing;
    if (one && scene && !hard_busy) {
      // A scene played by hand gives way: KeepScenes ends it this tick, and the performance is told the next.
      lease.scene_hand = 0;
      continue;
    }
    if (!one || hard_busy || scene) {
      // If a full-body clip was superseded by something else (hard_busy, scene, or a walk/seat that started), don't
      // clear primary tasks over it. If an upper-body clip ended while walking/seated, clear only the secondary task.
      const bool stop_ped = !hard_busy && !scene && (lease.perf_upper || !moving_or_seated);
      // From the performance into its stand (KeepStanding), without a frame of the game's own between them.
      const bool stands_next = stop_ped && !lease.perf_upper && !lease.perf.path.empty() && (item->marked || lease.perched);
      const StandingWay* way = stands_next && !under && !lease.perched ? StandingWayOf(*item, lease, actor.ped) : nullptr;
      const bool stands_on = stands_next && (under ? UnderneathReady(*under) : way && StandingReady(*way));
      if (stands_on) lease.loose = lease.landing = false;
      if (stands_on && lease.perf_goes) {
        // Where the clip has left them, not a move from the mark they had: KeepStanding brings them over from where they are.
        const Standing left = StandingOf(*item);
        std::memcpy(lease.mark, left.place, sizeof(lease.mark));
        lease.heading = left.heading;
        lease.placed = true;
      }
      if (!lease.perf.path.empty()) lease.stand_waits = !stands_on;
      // Out of one of the upper body the game goes over in its own time: a film that stands shows what is under it, not a
      // moment halfway there.
      if (!runs && stop_ped && lease.perf_upper && !lease.perf.path.empty()) {
        RunTheWorldFor(clip_player::kUpperBodyBlendOut + 0.05f, "a gesture is over");
      }
      // One of the upper body alone left the ped where it stood.
      EndPerformance(&lease, stop_ped && !stands_on ? &actor.ped : nullptr, item_id,
                     !one ? "its clip is over" : "something else has the actor", moving_or_seated || stands_on || lease.perf_upper);
      if (hard_busy) lease.perf_hand.clear();
      continue;
    }
    // One tried by hand is seen as it will be once it is on the track.
    const bool upper_body = (clip && clip->upper_body) || moving_or_seated || (by_hand && under && GesturesGoOver(*item) && PlaysOver(path));
    const bool plays_on = runs && clip && !clip->hold && !clip->reverse;
    // A turn to the front ends in exactly the pose where the turn to the back begins.
    bool loops = clip ? RepeatPerformance(*one, *clip, fps) : one->loops;
    double turn_phase = -1;
    if (clip && loops && (one->clip == "flip_to_front" || one->clip == "flip_to_back")) {
      const auto* back = performances::OtherTurn(*one);
      if (back) {
        const auto turn = InspectionTurn(ClipMoment(*clip, frame, fps) / 60.0, one->seconds, back->seconds);
        if (turn.other) one = back;
        turn_phase = turn.phase;
        loops = false;
      }
    }
    if (!performances::Ready(*one)) continue;
    // Its tasks cleared in this tick, or on its way to its place: what it is told now, the game drops.
    if (!upper_body && !lease.perched && (lease.perf.path.empty() || lease.perf_upper) &&
        (lease.halted == g_ticks_done.load() + 1 || (carry && (!lease.placed || actor.going)))) continue;
    // What the game is to play now.
    PerformanceTell want;
    want.path = pose == WeaponMove::Skyward ? path : one->path;
    want.clip_start = clip ? clip->start : -1;
    want.world_ms = world_ms;
    const Standing stands = StandingOf(*item);
    std::memcpy(want.place, stands.place, sizeof(want.place));
    want.heading = stands.heading;
    if (!carry && !upper_body && !lease.perched && item->marked) {
      // Played on the spot the last clip left them on, or on a mark that was moved: that is where they stand (their ring).
      std::memcpy(lease.mark, stands.place, sizeof(lease.mark));
      lease.heading = stands.heading;
    }
    float speed = 1.0f;
    bool restart = false;
    int round = 0;
    if (carry) {
      // Told from where the clip itself begins, for the body to be where the film has it at this moment: by the plan alone,
      // which what they aim at does not turn.
      if (loops) round = static_cast<int>(std::floor(PerformanceInto(*clip, frame, fps, one->seconds, true)));
      StartOfRound(*carry, round, want.place, &want.heading);
    } else if (!upper_body && !lease.perched && !one->way.empty()) {
      CarryBy(Back(SpotAt(one->way, 0)), want.place, &want.heading);   // one that begins beside its own place
    }
    if (clip) {
      speed = ClipSpeed(clip->speed);
      const bool moves = plays_on && (turn_phase >= 0 || !PerformanceOver(*clip, frame, fps, one->seconds, loops));
      want.phase = turn_phase >= 0 ? turn_phase : PerformancePhase(*clip, frame, fps, one->seconds, loops);
      want.rate = moves ? speed / per_film : 0.0f;
    } else {
      // By hand: once from its start at the world's pace (a loop for its length), then it is over. Asked for again
      // (StagePlayClip leaves perf_hand_ms below 0), it starts again.
      restart = lease.perf_hand_ms < 0 && lease.perf.path == want.path;
      if (lease.perf_hand_ms < 0 || lease.perf.path != want.path) lease.perf_hand_ms = world_ms;
      const double played = (world_ms - lease.perf_hand_ms) / 1000.0;
      if (played >= std::max(1.5, static_cast<double>(one->seconds))) {
        lease.perf_hand.clear();
        continue;   // resume the timeline without clearing the actor between clips
      }
      want.phase = std::min(0.999, played / one->seconds);
      want.rate = 1.0f;
    }
    if (pose == WeaponMove::Skyward) {
      // Hold the peak of the one-handed raise. Face the lens horizontally, independent of its elevation.
      const auto camera = fly::Get();
      if (camera.flying) FacingStep(want.place, camera.position, &want.heading);
      want.phase = 0.33;
      want.rate = 0;
    }
    // An upper-body task follows the ped. Changes to the path alone must
    // not restart the gesture or its blend at every step.
    if (upper_body && lease.perf_upper) {
      std::memcpy(want.place, lease.perf.place, sizeof(want.place));
      want.heading = lease.perf.heading;
    }
    const bool mode_changed = !lease.perf.path.empty() && lease.perf_upper != upper_body;
    const bool changed = lease.perf.path != want.path || lease.perf.clip_start != want.clip_start || mode_changed;
    bool tell = changed || restart || (carry && round != lease.perf_round);
    const float feet_told = lease.perf_feet;
    Stand on_way;   // where the clip has them now
    float clip_feet = 0;   // and the height it is told at for that: without what its own floor rises by (WaySpot::up)
    if (carry) {
      on_way = BodyAt(*item, *plan, frame, fps, MeasuredGaits());
      clip_feet = on_way.position[1] - SpotAt(one->way, want.phase).up;
    } else if (!upper_body && !lease.perched && (tell || !std::equal(want.place, want.place + 3, lease.perf.place))) {
      float ground = 0;
      const bool grounded = GroundUnder(want.place, actor.ped, &ground) && std::fabs(ground - want.place[1]) < kOffTheGround;
      lease.perf_feet = grounded ? ground : want.place[1];
    }
    if (!by_hand && !tell)
      tell = TellAgain(lease.perf, want, one->seconds, loops, want.rate == 0 ? 0.001f : g_step.on && g_step.stands ? kPictureTolerance : kPerformanceTolerance);
    if (by_hand && !upper_body && !tell) {
      for (int i = 0; i < 3; ++i) tell = tell || std::fabs(lease.perf.place[i] - want.place[i]) > 0.001f;
      tell = tell || std::fabs(lease.perf.heading - want.heading) > 0.002f;
    }
    // The game dropped it (something cleared the ped's tasks): told again, once the world has run a while since the tell.
    const int expected_task = upper_body ? clip_player::kScriptedAnimSecondaryTask : kScriptedAnimTask;
    // (It keeps one record a ped: with something told underneath since, that one's. KeepStanding watches it then.)
    const bool on_record = !upper_body || lease.stand.path.empty() || lease.stand_world_ms < lease.perf_world_ms;
    if (!tell && on_record && world_ms - lease.perf_world_ms >= kPerformanceGoneMs &&
        natives::Call(kGetScriptTaskStatus, natives::Args().E(actor.ped).I(expected_task).B(false)).Int() == kTaskGone) {
      log::Line("performance: actor %d's \"%s\" was gone: told again", item_id, want.path.c_str());
      tell = true;
    }
    if (carry && !tell && lease.perf_goes) {
      performances::KeepOnTheWay(actor.ped, on_way.position.data(), on_way.heading, clip_feet - lease.perf_feet, &lease.perf_y);
    }
    if (!tell) continue;
    if (carry) lease.perf_feet = clip_feet;
    if (mode_changed) {
      if (lease.perf_upper) {
        performances::StopUpperBody(actor.ped);
        if (!runs) RunTheWorldFor(clip_player::kUpperBodyBlendOut + 0.05f, "a gesture is over");
      } else if (!moving_or_seated && !under) performances::Stop(actor.ped);   // else KeepStanding puts that in its place
    }
    const bool fresh = changed || restart;
    performances::Play play;
    play.phase = want.phase;
    play.rate = want.rate;
    // Into a clip that begins as the film plays it, or by hand: blended from what the actor did. Anything else (the
    // playhead moved, a moment held, a correction) at once.
    play.blend_in = fresh && (want.rate != 0) && (by_hand || want.phase * one->seconds < 0.25) ? ClipBlendFor(one->seconds)
                                                                                               : kPerformanceCut;
    std::memcpy(play.feet, want.place, sizeof(play.feet));
    if (!upper_body && !lease.perched) play.feet[1] = lease.perf_feet;
    play.feet_below = actor.feet_below;
    play.heading = want.heading;
    play.where_it_is = lease.perched || upper_body;
    play.goes = true;
    if (carry) {
      play.on_the_way = true;
      std::memcpy(play.now, on_way.position.data(), sizeof(play.now));
      play.now_heading = on_way.heading;
    }
    // Else held on its last moment (performances::Start). So is one that goes somewhere: the game would begin its next round
    // back where this one began, and a moment before or after the film does. It is told each round anew.
    play.loops = loops && !carry;
    play.upper_body = upper_body;
    std::string why;
    if (!performances::Start(actor.ped, *one, play, &why)) {
      log::Line("performance: actor %d: \"%s\" was not played: %s", item_id, want.path.c_str(), why.c_str());
      continue;
    }
    if (fresh) {
      lease.perf_tells = 0;
      log::Pass("performance: actor %d plays \"%s\" (%s/%s) from %.3f at rate %.2f%s%s", item_id, want.path.c_str(), one->dict.c_str(),
                one->clip.c_str(), want.phase, static_cast<double>(want.rate), upper_body ? ", upper body" : "",
                by_hand ? ", by hand" : "");
    }
    ++lease.perf_tells;
    if (!upper_body && !lease.perched && std::fabs(lease.perf_feet - feet_told) > 0.03f) actors::HeightChanged();
    lease.perf = want;
    lease.perf_goes = carry != nullptr;
    lease.perf_y = -1e9f;
    lease.perf_round = round;
    lease.perf_went = lease.perf_went || (!upper_body && !one->way.empty());
    lease.perf_upper = upper_body;
    lease.perf_world_ms = world_ms;
    // While the world stands, it runs long enough for the moment to be drawn. Not between two samples of a video's frame,
    // where it stands for a moment of a film that runs: everyone else would be left that much ahead.
    if ((want.rate == 0 || by_hand) && !runs) RunTheWorldFor(kPerformancePoseSeconds, "a performance's moment is posed");
  }
}

// The faces the film gives its actors: each at the moment of its clip the film's time says, on the face alone, whatever the
// body plays.
void KeepFaces() {
  const int fps = std::max(1, g_doc->film().fps);
  const double frame = g_doc->scene_time();
  const bool runs = FilmRuns() && !WorldStands();
  const float per_film = std::max(0.001f, WorldPerFilm());
  const double world_ms = g_world_clock.ms();
  for (const Item& item : g_doc->shot().items) {
    for (const FaceKey& key : item.faces) {
      const GamePerformance* one = faces::Find(key.face);
      if (one && !performances::Ready(*one)) g_clip_missing = true;
    }
  }
  for (auto& [item_id, lease] : g_leases) {
    const Item* item = ActorItem(item_id);
    actors::Actor actor;
    if (!item || !actors::Find(lease.actor, &actor) || !actor.there) {
      lease.face = PerformanceTell{};
      continue;
    }
    const FaceKey* key = lease.dead ? nullptr : FaceAt(item->faces, frame);
    const GamePerformance* one = key ? faces::Find(key->face) : nullptr;
    if (!one) {
      if (lease.face.path.empty()) continue;
      if (const GamePerformance* was = faces::Find(lease.face.path)) {
        lease.face_shown.phase = static_cast<float>(TellPhaseAt(lease.face, world_ms, was->seconds, false));
      }
      faces::Stop(actor.ped, lease.face_shown);
      lease.face = PerformanceTell{};
      if (!runs) RunTheWorldFor(kPerformancePoseSeconds, "a face is given back");
      continue;
    }
    if (!performances::Ready(*one)) continue;
    PerformanceTell want;
    want.path = one->path;
    want.clip_start = key->frame;
    want.phase = FacePhase(*key, frame, fps, one->seconds, one->loops);
    want.rate = runs ? key->pace / per_film : 0.0f;
    want.world_ms = world_ms;
    const bool fresh = lease.face.path != want.path || lease.face.clip_start != want.clip_start;
    // The game plays a face once: at a loop's end it is told anew, and goes over into its start.
    if (!fresh && !TellAgain(lease.face, want, one->seconds, false,
                             want.rate == 0 ? 0.001f : g_step.on && g_step.stands ? kPictureTolerance : kPerformanceTolerance)) {
      continue;
    }
    const bool round = !fresh && want.rate != 0 && lease.face.rate != 0 && want.phase * one->seconds < 0.1;
    faces::Show show;
    show.dict = clip_player::Joaat(one->dict);
    show.clip = clip_player::Joaat(one->clip);
    show.phase = static_cast<float>(want.phase);
    show.rate = want.rate;
    show.strength = key->amount;
    show.blend_in = want.rate != 0 && (fresh || round) ? kFaceBlend : 0.0f;
    show.blend_out = kFaceBlend;
    show.seconds = want.rate == 0 || !one->loops ? kFaceHolds : 0.0f;
    std::string why;
    if (!faces::Put(actor.ped, show, &why)) {
      // Asked again at the next tick: a body just made has no face yet, and one of the game's own may be on it.
      if (lease.face_refused != want.path) log::Line("face: actor %d: \"%s\" was not shown: %s", item_id, want.path.c_str(), why.c_str());
      lease.face_refused = want.path;
      continue;
    }
    if (fresh) log::Pass("face: actor %d has \"%s\" from %.3f at rate %.2f", item_id, want.path.c_str(), want.phase, static_cast<double>(want.rate));
    lease.face_refused.clear();
    lease.face = want;
    lease.face_shown = show;
    if (want.rate == 0 && !runs) RunTheWorldFor(kPerformancePoseSeconds, "a face's moment is posed");
  }
}

// The actors posed by hand: each joint turned as the film has it at its time (core/pose_track.h), over whatever the game
// plays on the body. A joint no list knows is a bone of the skeleton by its own name.
void KeepPoses() {
  const double frame = g_doc->scene_time();
  for (auto& [item_id, lease] : g_leases) {
    const Item* item = ActorItem(item_id);
    actors::Actor actor;
    if (!item || !actors::Find(lease.actor, &actor) || !actor.there) continue;
    std::vector<JointTurn> turns = PoseNow(item->pose, frame);
    // Room between the arms of what goes on underneath, and the person's own turns over it.
    if (const std::vector<JointTurn>& room = RoomForTheArms(lease.stand.path); !room.empty()) {
      const bool goes_over = FilmRuns() || g_held.holding();
      turns = WithRoom(turns, room, lease.perf_hand.empty() ? UnderneathShows(*item, frame, std::max(1, g_doc->film().fps), goes_over) : 0.0f);
    }
    if (turns.empty()) continue;
    std::vector<poser::Bone> bones;
    for (const JointTurn& now : turns) {
      float turn[3], move[3];
      std::copy(now.turn, now.turn + 3, turn);
      std::copy(now.move, now.move + 3, move);
      const int joint = PoseJointOf(now.joint);
      const char* const* names = joint >= 0 ? PoseJoints()[static_cast<size_t>(joint)].bones : nullptr;
      int count = names ? 0 : 1;
      while (names && count < 4 && names[count]) ++count;
      for (float& v : turn) v /= static_cast<float>(count);
      for (int i = 0; i < count; ++i) {
        poser::Bone bone;
        bone.name = names ? names[i] : now.joint;
        bone.turn = QuatOfTurn(turn);
        if (i == 0) std::copy(move, move + 3, bone.move);
        bones.push_back(std::move(bone));
      }
    }
    bool changed = false;
    std::string why;
    if (!poser::Put(actor.ped, bones, &changed, &why)) {
      if (lease.pose_refused != why) log::Line("pose: actor %d: %s", item_id, why.c_str());
      lease.pose_refused = why;
      continue;
    }
    lease.pose_refused.clear();
    if (changed) RunTheWorldFor(kPerformancePoseSeconds, "an actor is posed");
  }
  if (poser::Tick(frame)) RunTheWorldFor(kPerformancePoseSeconds, "a pose is given back");
  for (auto it = g_seen_joints.begin(); it != g_seen_joints.end();) {
    if (GetTickCount() - it->second.asked >= kJointsAsked) {
      it = g_seen_joints.erase(it);
      continue;
    }
    const auto lease = g_leases.find(it->first);
    actors::Actor actor;
    it->second.there = lease != g_leases.end() && actors::Find(lease->second.actor, &actor) && actor.there &&
                       poser::Stand(actor.ped, &it->second.body);
    ++it;
  }
}

// Whether something of the film has an actor's body now, so that it does not only stand.
bool HasSomethingToDo(const Item& item, const Lease& lease) {
  if (lease.at_store || lease.put_away || lease.dead || lease.aiming() || lease.weapon_told || lease.climbing || lease.real.place) return true;
  if (lease.ride != Lease::Ride::None) return true;
  // On a vehicle nobody aims or acts (KeepAims, KeepActs): what they do underneath goes on.
  if (!lease.perched && (lease.weapon_hand != WeaponMove::None || lease.weapon_move != WeaponMove::None || !lease.act.empty() ||
                         lease.act_ending)) {
    return true;
  }
  if (lease.scene_told || lease.scene_hand || lease.scene_leaving || lease.scene_seated) return true;
  // (A performance of the upper body alone goes on over the standing.)
  if ((!lease.perf_hand.empty() || !lease.perf.path.empty()) && !lease.perf_upper) return true;
  return g_walk_follower.Walking(item.id);
}

// Someone who stands put `share` of `off` (across, along the ground, up, turned) from where the film has them, their middle
// at `height`.
void PutBeside(const natives::Entity& ped, const PerformanceTell& on, float height, const float off[4], float share) {
  const float middle[3] = {on.place[0] + off[0] * share, height + off[2] * share, on.place[2] + off[1] * share};
  game::Shift(ped, middle, true);
  game::Face(ped, on.heading + off[3] * share);
}

// Last of the people's keepers: everyone the others leave standing stands by the film's time (core/standing.h), or does what the
// film has them do underneath their clips (core/underneath.h). It goes on under a performance of the upper body.
void KeepStanding() {
  const int fps = std::max(1, g_doc->film().fps);
  const double frame = g_doc->scene_time();
  const bool runs = FilmRuns() && !WorldStands();
  const float per_film = std::max(0.001f, WorldPerFilm());
  const double world_ms = g_world_clock.ms();
  for (auto& [item_id, lease] : g_leases) {
    const Item* item = ActorItem(item_id);
    actors::Actor actor;
    if (!item || !actors::Find(lease.actor, &actor) || !actor.there) {
      lease.stand = PerformanceTell{};
      lease.sex = -2;
      continue;
    }
    // In the middle of a walk, played or looked at, nobody leans or sits.
    bool in_walk = false;
    if (!lease.perched && !item->walks.empty()) {
      const std::shared_ptr<const ActorPlan> plan = PlanNow(*item);
      in_walk = WalkAt(BlocksByPlan(*item, *plan, fps, MeasuredGaits()), frame) >= 0;
    }
    // One who fell in a take lies there in the middle of it too (DecideWhoLies). One who dies later, and lay where its last
    // take ended (LiesLow): looked at once for each place.
    const bool fell = lease.fell.now && !lease.dead && !lease.perched;
    if (fell) {
      lease.low = true;
      lease.low_at[0] = NAN;
    } else if (item->dies_at < 0 || in_walk || lease.dead || lease.perched || !lease.placed) {
      lease.low = false;
      lease.low_at[0] = NAN;
    } else if (!std::equal(lease.mark, lease.mark + 3, lease.low_at)) {
      float ground = 0;
      std::copy(lease.mark, lease.mark + 3, lease.low_at);
      lease.low = LiesLow(*item, lease.mark, actor.ped, &ground);
    }
    const GamePerformance* under = in_walk && !fell ? nullptr : UnderneathNow(*item, lease);
    const StandingWay* way = under || lease.perched ? nullptr : StandingWayOf(*item, lease, actor.ped);
    const bool ready = under ? UnderneathReady(*under) : way && StandingReady(*way);
    if (HasSomethingToDo(*item, lease)) {   // whoever has it told the game so: there is nothing to end
      lease.stand = PerformanceTell{};
      lease.stand_waits = lease.perf.path.empty() || lease.perf_upper;   // a whole body's performance hands over by itself
      continue;
    }
    // Cleared and told in the same frame, the game drops the tell: it stands from the next one.
    if (std::exchange(lease.stand_waits, false)) continue;
    // On a walk the game does not walk it (KeepWalks): it is moved along the walk's plan, step by step.
    const bool on_its_way = runs && in_walk && !fell;
    if ((!way && !under) || (!item->marked && !lease.perched) || on_its_way) {
      if (lease.stand.path.empty()) continue;
      natives::Call(kClearPedTasksNow, natives::Args().E(actor.ped).B(true).B(false));
      lease.stand = PerformanceTell{};
      lease.placed = false;   // KeepCast puts it on its mark again, to stand as the game has it
      continue;
    }
    // Put somewhere in the next step, or come to the end of a walk and still brought to its place (LandThem).
    if (!ready) continue;
    if (!lease.perched && (!lease.placed || actor.going || lease.landing || (lease.loose && lease.landed_for < kLandsWithin))) continue;
    const bool fresh = lease.stand.path.empty();
    // What stands with the moment the film was stopped at stands as it is.
    if (!fresh && g_held.holding() && g_world_stood) continue;
    const StandingMoment moment = way ? StandingAt(*way, item_id, frame / fps) : StandingMoment{};
    if (!under && !moment.clip) continue;
    const GamePerformance& one = under ? *under : StandingPerformance(*moment.clip);
    PerformanceTell want;
    want.path = one.path;
    want.clip_start = kStandingStart;
    want.phase = under ? UnderneathPhase(*item, frame / fps, one.seconds) : moment.phase;
    want.rate = runs ? 1.0f / per_film : 0.0f;
    want.world_ms = world_ms;
    const Standing stands = StandingOf(*item);
    std::memcpy(want.place, stands.place, sizeof(want.place));
    want.heading = stands.heading;
    if (lease.perched && !fresh) {   // played where they are on the vehicle: their mark or a walk moving changes nothing
      std::memcpy(want.place, lease.stand.place, sizeof(want.place));
      want.heading = lease.stand.heading;
    }
    const bool put = !fresh && !lease.perched && lease.stand_puts != actor.puts;
    bool tell = fresh || put || TellAgain(lease.stand, want, one.seconds, true,
                                          want.rate == 0 ? 0.001f : g_step.on && g_step.stands ? kPictureTolerance : kPerformanceTolerance);
    // (Under a performance of the upper body the game says of its one script task what became of the one told last.)
    const bool on_record = lease.perf.path.empty() || lease.stand_world_ms >= lease.perf_world_ms;
    if (!tell && on_record && world_ms - lease.stand_world_ms >= kPerformanceGoneMs &&
        natives::Call(kGetScriptTaskStatus, natives::Args().E(actor.ped).I(kScriptedAnimTask).B(false)).Int() == kTaskGone) {
      log::Line("standing: actor %d's clip was gone: told again", item_id);
      tell = true;
      lease.perf.path.clear();   // what went over it is gone with it
    }
    if (!tell) {
      if (lease.stand_from >= 0) {   // brought onto their mark as their pose goes over into the standing
        const float left = StandingLeft(frame / fps - lease.stand_from);
        PutBeside(actor.ped, want, lease.stand_height, lease.stand_off, left);
        if (left <= 0) lease.stand_from = -1;
      }
      continue;
    }
    // Along a drag of the playhead they stand as they do; where it stops they are shown as they stood then.
    if (!fresh && !put && !runs && Scrubbing() && lease.stand.rate == 0) continue;
    performances::Play play;
    play.phase = want.phase;
    play.rate = want.rate;
    const bool goes_over = runs && g_film_follows && !put && (fresh || lease.stand.path != want.path);
    play.blend_in = goes_over ? kStandingBlend : kPerformanceCut;
    std::memcpy(play.feet, want.place, sizeof(play.feet));
    play.feet_below = actor.feet_below;
    play.heading = want.heading;
    play.loops = true;
    play.held = !lease.perched;   // who is fastened to a vehicle goes where that goes
    // On the ground: anchored on its mark at each going over, the whole body jumped by the 1 to 3 cm between the two
    // (2026-12-22).
    play.where_it_is = true;
    if (!lease.perched && (fresh || put || !lease.stand_on_ground)) {
      // Around the height they were put at: on the way of a drawn walk that is the ground's already (KeepCast).
      float mark[3] = {want.place[0], want.place[1], want.place[2]};
      if (actor.mark[0] == mark[0] && actor.mark[2] == mark[2]) mark[1] = actor.mark[1];
      if (fell) {
        mark[1] = want.place[1];   // their feet as the take has them, not the ground they were put on
        OntoTheGroundOverThem(lease.fell.under, actor.ped, mark);
      } else if (lease.low) LiesLow(*item, want.place, actor.ped, &mark[1]);
      float ground = mark[1];
      lease.stand_on_ground = GroundUnder(mark, actor.ped, &ground);
      lease.stand_height = ground + actor.feet_below;
    }
    // Read first: told another clip, the game puts it back where the last one was anchored.
    float at[3] = {}, facing = 0;
    const bool seen = !lease.perched && game::Where(actor.ped, at, &facing);
    std::string why;
    if (!performances::Start(actor.ped, one, play, &why)) {
      log::Line("standing: actor %d: \"%s\" was not played: %s", item_id, one.dict.c_str(), why.c_str());
      continue;
    }
    if (under && fresh) {
      log::Pass("underneath: actor %d plays \"%s\" (%s/%s) from %.3f at rate %.2f", item_id, want.path.c_str(), one.dict.c_str(),
                one.clip.c_str(), want.phase, static_cast<double>(want.rate));
    }
    lease.stand = want;
    lease.stand_world_ms = world_ms;
    lease.stand_puts = actor.puts;
    lease.loose = false;   // on its place now, not a step from it
    lease.stand_from = -1;
    if (seen) {
      const float off[4] = {at[0] - want.place[0], at[2] - want.place[2], at[1] - lease.stand_height,
                            std::remainder(facing - want.heading, 2 * kPi)};
      const float apart = std::hypot(off[0], off[1], off[2]);
      // After a clip that went somewhere always: told another, the game has them back where that one began.
      if (std::exchange(lease.perf_went, false) || apart > kStandsOnIt || std::fabs(off[3]) > kStandsOnIt) {
        if (goes_over && apart < kStandsBackFrom) {
          std::copy(off, off + 4, lease.stand_off);
          lease.stand_from = frame / fps;
        }
        PutBeside(actor.ped, want, lease.stand_height, off, lease.stand_from < 0 ? 0.0f : 1.0f);
      }
    }
    if (!runs) RunTheWorldFor(kPerformancePoseSeconds, "who stands is posed");
  }
}

// How far apart two places are along the ground, metres.
float FlatApart(const float a[3], const float b[3]) {
  const float x = a[0] - b[0], z = a[2] - b[2];
  return std::sqrt(x * x + z * z);
}

// Whether there is something to stand on at a place itself, not only under it.
bool GroundIsAt(const float place[3], const natives::Entity& ped) {
  const float from[3] = {place[0], place[1] + 0.3f, place[2]};
  const float to[3] = {place[0], place[1] - 0.3f, place[2]};
  float hit[3] = {};
  return game::Probe(from, to, hit, ped, game::kProbeStanding);
}

std::map<uint32_t, SceneWay> g_scene_ways;   // the way each scene was started by, once it played

// Whether a mark is on a seat itself: the floor in front of it is lower.
bool MarkOnTheSeat(const float place[3], float heading, const natives::Entity& ped) {
  const float ahead = 0.55f;
  const float from[3] = {place[0] - std::sin(heading) * ahead, place[1] + 0.3f, place[2] - std::cos(heading) * ahead};
  const float to[3] = {from[0], place[1] - 1.5f, from[2]};
  float hit[3] = {};
  const bool found = game::Probe(from, to, hit, ped, game::kProbeStanding);
  return MarkIsOnASeat(place[1], found, hit[1]);
}

// The seat of a scene for an actor: over its mark by the height of the seat the scene is made for,
// or the mark itself where that is on a seat already.
void TellAtSeat(Lease* lease, const natives::Entity& ped, uint32_t scene) {
  const float* mark = lease->scene_anchored ? lease->scene_anchor : lease->mark;
  float place[3] = {mark[0], mark[1], mark[2]};
  if (!MarkOnTheSeat(place, lease->heading, ped)) place[1] += SceneSeatHeight(scenes::NameOf(scene));
  scenes::PlayAt(ped, scene, place, lease->heading);
  std::memcpy(lease->scene_place, place, sizeof(lease->scene_place));
  lease->scene_timed = false;   // at a seat the game has no time to leave it: a cut at the clip's end
  lease->scene_seated = true;
  std::memcpy(lease->scene_mark, lease->mark, sizeof(lease->scene_mark));
  lease->scene_heading = lease->heading;
}

// The ped of a scene told at a seat goes back onto its mark.
void OffSeat(Lease* lease) {
  if (!lease->scene_seated) return;
  lease->scene_seated = false;
  actors::Move(lease->actor, lease->scene_anchored ? lease->scene_anchor : lease->mark, lease->heading);
}

// How much of the world's time a scene told while the world stands is let run (core/scene_start.h WorldForATell), for its
// ped to take the scene's pose (core/world_time.h). Told straight into a lean the game says the ped is in it after 0.69 to
// 0.70 s (2026-12-17); given 0.6 s the world stood again first and the game dropped it, tell after tell.

// Said by the editor once (EditorFrame): a scene the game would not start, or none at all.
std::string g_scene_notice;
bool g_said_no_scenes = false;   // the whole-game note was given; again only after a scene played

// What the game took how long to do, per scene: its way in and its way out (core/scene_ease.h), kept in
// Documents\GTA6 Director\scene-ways.txt across sessions.
SceneWayBook g_scene_book;
bool g_scene_book_read = false;

std::string SceneBookPath() {
  const std::string home = ui::HomeFolder();
  return home.empty() ? std::string() : home + "\\scene-ways.txt";
}

void ReadSceneBook() {
  if (g_scene_book_read) return;
  g_scene_book_read = true;
  const std::string path = SceneBookPath();
  std::string text, error;
  if (path.empty() || !ui::FileExists(path) || !ui::ReadText(path, &text, &error)) return;
  g_scene_book = ParseSceneWays(text);
  log::Line("scenes: the ways in and out of %zu scenes are known", g_scene_book.size());
}

void NoteSceneWay(uint32_t scene, bool way_in, double ms) {
  if (!NoteWay(&g_scene_book, scene, way_in, ms)) return;
  log::Pass("scene: \"%s\" takes %.2f s of the world to %s", scenes::NameOf(scene).c_str(), ms / 1000.0, way_in ? "go into" : "leave");
  const std::string path = SceneBookPath();
  std::string error;
  if (!path.empty() && !ui::WriteText(path, FormatSceneWays(g_scene_book), &error)) log::Line("scenes: %s", error.c_str());
}

ui::SceneEaseSeconds SceneEaseOf(const std::string& label) {
  ReadSceneBook();
  const uint32_t scene = scenes::HashOf(label);
  const WaySeconds ways = WaysOf(g_scene_book, scene);
  const auto known = g_scene_book.find(scene);
  // At the film's own speed the world runs at the World page's.
  const float per_film = std::max(kSlowestWorld, std::min(kFastestWorld, g_world_speed));
  ui::SceneEaseSeconds out;
  out.in = ways.in / per_film;
  out.out = ways.out / per_film;
  out.in_known = known != g_scene_book.end() && known->second.in_ms != 0;
  out.out_known = known != g_scene_book.end() && known->second.out_ms != 0;
  return out;
}

// The world's seconds in a second of the film as it is played now (core/scene_ease.h): as it plays, the World page's
// speed times the film's, held to the world's own pace. A video's frames move the two together at every speed of the
// film (WriteVideo's world_step), so there it is the World page's speed alone: with the film's in it too, at 0.5x a
// performance was told twice too fast and pulled back again and again, and a scene left halfway to its clip's end.
// The film's speed is the one a speed ramp of the shot gives it here.
float WorldPerFilm() {
  const float ramped = g_doc->PlaybackRate(0);
  const float film = ramped > 0 ? ramped : 1.0f;
  if (g_exporting.load(std::memory_order_acquire)) return std::max(0.001f, g_world_speed);
  return WorldPerFilmSecond(std::max(kSlowestWorld, std::min(kFastestWorld, g_world_speed * film)), film);
}

void KeepScenes() {
  if (scenes::All().empty()) return;
  ReadSceneBook();
  const int frame = g_doc->scene_frame();
  const bool runs = FilmRuns();
  const int fps = std::max(1, g_doc->film().fps);
  const int film_length = g_doc->shot().length;
  const float per_film = WorldPerFilm();
  // The world's time, not the wall's: while the world stands, the game takes no scene and none is given up.
  const uint64_t now = static_cast<uint64_t>(g_world_clock.ms());
  int wished = 0, refused = 0, played = 0;
  // The film moves on from here, or a video is about to: the time a scene has left is known.
  const bool times = !StoodByHand() && !g_stride.warming && (runs || (g_video_waits.load() && g_video_opens.load()));
  // A scene told in a world that stands has it run a moment. Not in a video's frames, which alone move it.
  const bool may_pose = !runs || WorldStands();
  // While a video gets ready each tell runs the world a moment, and everyone in it: a scene told its time before that
  // would leave as much too early. Once nothing runs any more, all are told again together if one is off.
  static int rounds = 0;
  const bool opens = times && !runs;
  if (!opens) rounds = 0;
  bool together = false;
  if (opens && g_world_stood && g_reveal_left <= 0 && rounds < 3) {
    bool all_in = true;
    for (const auto& [item_id, lease] : g_leases) {
      if (!lease.scene_told || !lease.scene_timed || lease.scene_start.failed) continue;
      all_in = all_in && lease.scene_start.settled;
      together = together || std::fabs(lease.scene_end.off_ms) > kLeaveSlackMs;
    }
    together = together && all_in;
    if (together) ++rounds;
  }
  for (auto& [item_id, lease] : g_leases) {
    actors::Actor actor;
    const Item* item = ActorItem(item_id);
    if (!item || !actors::Find(lease.actor, &actor) || !actor.there) continue;
    // In an act with another the ped is the game's: a scene begins anew once the act is over.
    // So it is while the game walks it: the walk comes first, and a scene begins where it ends.
    // And in a vehicle's seat (KeepSeats): a scene begins when it is on its feet again.
    // And while it fights in an aim, or lies dead (KeepGuns), or is dressed in the store (KeepStore).
    if (!lease.act.empty() || lease.act_ending || g_walk_follower.Walking(item_id) || lease.ride != Lease::Ride::None || lease.put_away ||
        lease.aiming() || lease.dead || lease.at_store || lease.perched || lease.climbing) {
      // A scene asked for by hand on a vehicle's spot is not played there (it keeps the spot's pose): it is over, and the
      // world it would run stands again.
      if (lease.perched) lease.scene_hand = 0;
      lease.scene_told = 0;
      lease.scene_start = SceneStart{};
      lease.scene_seated = false;
      lease.scene_still = 0;   // it is put back on its mark: a scene waits for that
      lease.scene_anchored = false;
      continue;
    }
    // Which of its clips has it now, and how (core/scene_ease.h): inside one, or in the way in or out of one that
    // eases, while the film plays.
    std::vector<WaySeconds> ways(item->clips.size());
    for (size_t i = 0; i < item->clips.size(); ++i) {
      const Clip& clip = item->clips[i];
      if (IsScenePath(clip.label) && (clip.ease_in || clip.ease_out)) ways[i] = WaysOf(g_scene_book, scenes::HashOf(clip.label));
    }
    const SceneAt at = lease.perf_hand.empty() ? SceneClipAt(item->clips, ways, frame, runs, per_film, fps, film_length) : SceneAt{};
    const Clip* at_clip = at.index >= 0 ? &item->clips[static_cast<size_t>(at.index)] : nullptr;
    uint32_t film = at_clip && at.part != ScenePart::WayOut ? scenes::HashOf(at_clip->label) : 0;
    bool way_in = at.part == ScenePart::WayIn;
    // A scene played at a seat is put there at once, without a way in: it waits for its clip.
    if (way_in && (SceneIsForASeat(scenes::NameOf(film)) || (g_scene_ways.count(film) && g_scene_ways[film] == SceneWay::AtSeat))) {
      film = 0;
      way_in = false;
    }
    const uint32_t way_out = at_clip && at.part == ScenePart::WayOut ? scenes::HashOf(at_clip->label) : 0;
    // A clip of the film takes over from a scene played by hand, which is over with that.
    if (film && film != lease.scene_film) lease.scene_hand = 0;
    lease.scene_film = film;
    const uint32_t wanted = film ? film : lease.scene_hand;
    const bool stands = lease.scene_seen[0] == lease.mark[0] && lease.scene_seen[1] == lease.mark[1] &&
                        lease.scene_seen[2] == lease.mark[2] && lease.scene_seen_heading == lease.heading;
    lease.scene_still = stands ? lease.scene_still + 1 : 0;
    if (!stands) lease.scene_anchored = false;   // its mark moved: its scene is played where the mark is now
    std::memcpy(lease.scene_seen, lease.mark, sizeof(lease.scene_seen));
    lease.scene_seen_heading = lease.heading;
    if (!wanted) {
      if (lease.scene_told) {
        // Past the end of a clip that eases out, the film playing on: the game leaves the scene by its own way out, at
        // the time it was told to (scenes::Play's leave_ms), and is watched while it does.
        if (way_out != 0 && way_out == lease.scene_told && lease.scene_timed && lease.scene_start.settled && !lease.scene_start.failed &&
            !lease.scene_seated) {
          lease.scene_leaving = way_out;
          lease.scene_leave_ms = now;
          lease.scene_leave_frame = frame;
          lease.scene_leave_seen = -1;
          log::Pass("scene: actor %d leaves \"%s\" by its way out from frame %d", item_id, scenes::NameOf(way_out).c_str(), frame);
        } else {
          scenes::Stop(actor.ped);
          OffSeat(&lease);   // onto its anchor while it is still known: a loose actor stands up where it sat
          log::Pass("scene: actor %d's scene stops at frame %d, %.2f m from its mark", item_id, frame, FlatApart(actor.position, lease.mark));
        }
      } else if (lease.scene_leaving) {
        // On its way out: done when the game holds nothing of the scene; cut short when the film stops or moves away.
        const int seen = scenes::Active(actor.ped) ? 2 : scenes::HasTask(actor.ped) ? 1 : 0;
        if (seen != lease.scene_leave_seen) {
          log::Line("scene: actor %d on its way out of \"%s\": %s, %llu ms of the world after", item_id,
                    scenes::NameOf(lease.scene_leaving).c_str(), seen == 2 ? "in it" : seen == 1 ? "its task" : "out",
                    static_cast<unsigned long long>(now - lease.scene_leave_ms));
          if (seen == 0 && lease.scene_leave_seen > 0) NoteSceneWay(lease.scene_leaving, false, static_cast<double>(now - lease.scene_leave_ms));
          lease.scene_leave_seen = seen;
        }
        // Played to its end, however long the game takes (the ramp on the bar is what it is expected to take), while
        // the film plays on: stopped, moved back, or past any way's length, it is cut short.
        const bool film_on = runs && frame >= lease.scene_leave_frame;
        const bool too_long = static_cast<double>(now - lease.scene_leave_ms) > kLongestWaySeconds * 1000.0;
        if (seen == 0 || !film_on || too_long) {
          scenes::Stop(actor.ped);   // on its feet, with nothing of the scene's in its hands
          log::Pass("scene: actor %d is out of \"%s\" at frame %d (%s)", item_id, scenes::NameOf(lease.scene_leaving).c_str(), frame,
                    seen == 0 ? "its way out played" : too_long ? "cut short: too long" : "cut short: the film stopped or moved");
          lease.scene_leaving = 0;
        }
      }
      lease.scene_anchored = false;
      lease.scene_told = 0;
      lease.scene_start = SceneStart{};
      continue;
    }
    if (lease.scene_leaving) {
      // Still on its way out as the next scene comes (the film looped, or the next clip's way in begins): stopped first,
      // and the next told once it has stood a few frames. Cleared and told in the same frame, the game dropped the tell
      // (2026-12-17, the film at 2x, every loop that came before the way out had ended).
      scenes::Stop(actor.ped);
      log::Pass("scene: actor %d is out of \"%s\" at frame %d (cut short: the next scene comes)", item_id,
                scenes::NameOf(lease.scene_leaving).c_str(), frame);
      lease.scene_leaving = 0;
      lease.scene_still = 0;
      continue;
    }
    // Another scene, or the same one asked for again: it is started anew. Where it plays is its mark, or where a
    // walk left the ped standing, taken once: a scene after it is played there too.
    if (wanted != lease.scene_told) {
      lease.scene_start = SceneStart{};
      lease.scene_refused = 0;
      lease.scene_lifts = 0;
    }
    // A clip that eases out: how long the game has until it leaves it, in the world's time (which runs `per_film` of a
    // second in each of the film's). Played on from a tell with none (told while the film stood), or with one that is no
    // longer its end (another pass over the film), it is told again, so that it leaves by its own way out where it ends.
    const bool eases_out = film && at_clip && at_clip->ease_out;
    const double left_ms =
        eases_out ? std::max(100.0, (at_clip->start + at_clip->length - g_doc->scene_time()) / fps * per_film * 1000.0) : 0;
    if (eases_out && wanted == lease.scene_told && lease.scene_start.scene == wanted && !lease.scene_start.failed && !lease.scene_seated &&
        lease.scene_start.way == SceneWay::InPlace) {
      // In a freeze of the shot the world may run a moment while the film's time stands: looked at again after it.
      const bool off = LeaveAnew(&lease.scene_end, lease.scene_timed, times && !(runs && WorldStands()), g_doc->playing(),
                                 g_world_clock.ms() + (std::max(0.0f, g_reveal_left) + g_reveal_told) * 1000.0 + left_ms);
      if (off || together) {
        log::Pass("scene: actor %d: \"%s\" is told again with its time to leave", item_id, scenes::NameOf(wanted).c_str());
        lease.scene_start = SceneStart{};
      }
    }
    // Given up: asked for again once the person moves the mark, plays, stops, or moves the playhead.
    const bool place_came = lease.scene_round.Again(runs, g_places_came);
    if (SceneTriedAgain(lease.scene_start.failed && lease.scene_start.scene == wanted, !stands, runs, lease.scene_refused_ran, frame,
                        lease.scene_refused_frame, place_came)) {
      log::Pass("scene: actor %d: \"%s\" is asked for again (%s)", item_id, scenes::NameOf(wanted).c_str(),
                !stands                            ? "its mark moved"
                : place_came                       ? "the place has come"
                : runs != lease.scene_refused_ran ? (runs ? "the film plays" : "the film stopped")
                                                   : "the playhead moved");
      lease.scene_start = SceneStart{};
      lease.scene_refused = 0;
    }
    if (!lease.scene_anchored) {
      // On its way to its mark still (LandThem), it is played there.
      const bool lands = runs && lease.landed_for < kLandsWithin;
      std::memcpy(lease.scene_anchor, lease.loose && !lands ? actor.position : lease.mark, sizeof(lease.scene_anchor));
      lease.scene_anchored = true;
    }
    lease.scene_told = wanted;
    // It plays, but was told before what it stands on had come (core/scene_start.h).
    if (stands && lease.scene_start.scene == wanted && lease.scene_start.settled && !lease.scene_start.failed &&
        lease.scene_round.MaySink(runs, actor.position[1], lease.scene_anchor[1], lease.scene_lifts) &&
        lease.scene_round.Sank(runs, g_places_came, actor.position[1], lease.scene_anchor[1], GroundIsAt(lease.scene_anchor, actor.ped),
                               lease.scene_lifts)) {
      log::Pass("scene: actor %d stands %.2f m under its place, begun before that had come: \"%s\" is told again", item_id,
                lease.scene_anchor[1] - actor.position[1], scenes::NameOf(wanted).c_str());
      ++lease.scene_lifts;
      game::Put(actor.ped, lease.scene_anchor, lease.heading);
      lease.scene_start = SceneStart{};
    }
    // A scene at a seat is where it was told: with the mark moved or turned it is told again there,
    // once the mark stands (a drag moves it every frame).
    if (lease.scene_seated && lease.scene_start.settled && !lease.scene_start.failed && lease.scene_still >= 10 &&
        (std::memcmp(lease.scene_mark, lease.mark, sizeof(lease.scene_mark)) != 0 || lease.scene_heading != lease.heading)) {
      TellAtSeat(&lease, actor.ped, wanted);
      continue;
    }
    // Not before the ped stands on its mark (core/scene_start.h).
    if (lease.scene_start.scene != wanted && !SceneMayBegin(lease.scene_still)) continue;
    const auto known = g_scene_ways.find(wanted);
    // What the game holds now: asked while the scene starts, and while it plays (a scene the game lets go is told again).
    const bool asked = lease.scene_start.scene == wanted && !lease.scene_start.failed;
    const bool active = asked && scenes::Active(actor.ped);
    const bool has_task = asked && (active || scenes::HasTask(actor.ped));
    const int held = asked ? (active ? 2 : has_task ? 1 : 0) : -1;
    if (asked && held != lease.scene_held) {
      static const char* const kHeld[] = {"has no task of it", "holds its task", "plays it"};
      log::Line("scene: actor %d %s, %llu ms of the world after the tell (tell %d%s)%s%s", item_id, kHeld[held],
                static_cast<unsigned long long>(now - lease.scene_start.told_ms), lease.scene_start.tells,
                lease.scene_start.settled ? ", it played" : "", held == 0 ? "; the ped: " : "",
                held == 0 ? scenes::Doing(actor.ped).c_str() : "");
    }
    // Into it from a tell with its way in, at the first tell: how long that way in takes (core/scene_ease.h).
    if (held == 2 && lease.scene_held != 2 && lease.scene_entered && lease.scene_start.tells == 1 && lease.scene_start.lost_times == 0 &&
        lease.scene_start.way == SceneWay::InPlace && !lease.scene_start.settled) {
      NoteSceneWay(wanted, true, static_cast<double>(now - lease.scene_start.told_ms));
    }
    lease.scene_held = held;
    // Held on its way in as the world stands: the world runs until the game plays it (core/scene_start.h).
    if (asked && may_pose && WorldRunsForATell(g_world_stood, has_task, active, lease.scene_start.settled, now - lease.scene_start.told_ms)) {
      RunTheWorldFor(0.5f, "a scene on its way in reaches its pose");
    }
    // The world stands and none of its time is being let run: a scene the game dropped will not come back by itself.
    // Not while a sample of a video's frame is read: the world stands for that between two moments of a film that runs.
    const bool world_stands = may_pose && g_world_stood && g_reveal_left <= 0;
    if (lease.scene_start.scene != wanted) lease.scene_round = SceneAndPlace();   // a new round of tells
    if (lease.scene_start.scene != wanted || !lease.scene_start.settled) lease.scene_round.Tick(g_place_comes, g_places_came);
    switch (NextSceneStep(&lease.scene_start, wanted, active, has_task, world_stands, known == g_scene_ways.end() ? SceneWay::None : known->second,
                          SceneIsForASeat(scenes::NameOf(wanted)), now)) {
      case SceneStep::TellInPlace: {
        // On its place, held there: what the scene does with the ped stays in the scene. (Put here, before it is
        // told: put by actors::Move, a frame later, the scene would be lost with the put.)
        // A ped a seat scene left seated is right over its anchor, at the seat's height: it is put down on it too.
        const bool was_seated = lease.scene_seated;
        lease.scene_seated = false;
        const float off = FlatApart(actor.position, lease.scene_anchor);
        if (was_seated || off > 0.03f) game::Put(actor.ped, lease.scene_anchor, lease.heading);
        game::Freeze(actor.ped, true);
        const bool by_hand = film == 0;
        // A video is made with the film stopped and moved frame by frame: it plays the scene's way in as playing does.
        // Told again (the game dropped it, or let it go): straight in.
        const bool enter = !lease.scene_start.straight && SceneEnters(by_hand, way_in);
        if (lease.scene_start.tells == 1 && lease.scene_start.lost_times == 0) lease.scene_entered = enter;
        // A clip that eases out, the film moving on: told when to leave it, after the moment it takes its pose in.
        int leave_ms = -1;
        if (eases_out && times) leave_ms = static_cast<int>(left_ms + (may_pose ? std::max(g_reveal_left, kScenePoseSeconds) * 1000.0 : 0.0));
        lease.scene_timed = leave_ms >= 0;
        lease.scene_end = SceneLeave{g_world_clock.ms() + std::max(0, leave_ms), 0, times};
        scenes::Play(actor.ped, wanted, enter, leave_ms);
        log::Pass("scene: actor %d told \"%s\" in place at frame %d (%s%s), %.2f m from its place%s%s", item_id,
                  scenes::NameOf(wanted).c_str(), frame, enter ? "with its way in" : "straight in",
                  leave_ms >= 0 ? (", to leave it in " + std::to_string(leave_ms) + " ms").c_str() : "", off,
                  g_world_stood ? ", the world stands" : "",
                  lease.scene_start.lost_times > 0 && lease.scene_start.tells == 1 ? ", again: the game let it go"
                  : lease.scene_start.tells > 1                                    ? ", again: the game dropped it"
                                                                                   : "");
        // Played by hand with its way in, the film paused or frozen: the world runs through the whole way in. With only
        // the pose's moment the actor stood frozen halfway in (a map held up like a newspaper) and each scene after it
        // was cut off the same way (2026-12-17).
        if (may_pose)
          RunTheWorldFor(WorldForATell(by_hand && enter, WaysOf(g_scene_book, wanted).in),
                         by_hand && enter ? "a scene played by hand goes all the way in" : "a scene told while it stands takes its pose");
        break;
      }
      case SceneStep::TellAtSeat:
        TellAtSeat(&lease, actor.ped, wanted);
        log::Pass("scene: actor %d told \"%s\" at a seat at frame %d", item_id, scenes::NameOf(wanted).c_str(), frame);
        if (may_pose) RunTheWorldFor(kScenePoseSeconds, "a scene told while it stands takes its pose");
        break;
      case SceneStep::GiveUp:
        scenes::Stop(actor.ped);
        OffSeat(&lease);
        lease.scene_refused = wanted;
        lease.scene_refused_frame = frame;
        lease.scene_refused_ran = runs;
        if (lease.scene_hand == wanted) lease.scene_hand = 0;
        log::Line("scenes: the game took \"%s\" neither in place nor at a seat for actor %d", scenes::NameOf(wanted).c_str(), item_id);
        log::Pass("scene: actor %d: the game took \"%s\" neither in place nor at a seat", item_id, scenes::NameOf(wanted).c_str());
        if (!film || !g_place_comes) {   // else it is asked for again by itself, and nothing is wrong
          const std::string name = scenes::NameOf(wanted);
          g_scene_notice = "The game did not start \"" + name + "\" on " + item->name + ".";
          // A scene the game keeps for women (or men) is refused on the other: its name says which.
          const auto ends = [&](std::string_view tail) { return name.size() >= tail.size() && name.compare(name.size() - tail.size(), tail.size(), tail) == 0; };
          if (lease.dressed.male == 1 && ends("(Female)")) g_scene_notice += " Its name says it is for women only.";
          if (lease.dressed.male == 0 && ends("(Male)")) g_scene_notice += " Its name says it is for men only.";
          // A clip of the film is asked for again; one played by hand from the browser is over.
          if (film) g_scene_notice += " It is asked for again when you move the playhead, play, or move " + item->name + ".";
        }
        break;
      case SceneStep::Nothing:
        break;
    }
    if (lease.scene_start.settled && !lease.scene_start.failed) g_scene_ways[wanted] = lease.scene_start.way;
    ++wished;
    if (lease.scene_start.failed) ++refused;
    if (lease.scene_start.settled && !lease.scene_start.failed) ++played;
  }
  // Every scene of the film refused: the game itself takes none now. On 2026-12-17, hours into a session, it dropped
  // every scene on every actor 0.67 s after its tell, anywhere in the city; a restart of the game was the only cure.
  if (played > 0) g_said_no_scenes = false;
  if (wished >= 2 && refused == wished && !g_said_no_scenes && !g_place_comes) {
    g_said_no_scenes = true;
    g_scene_notice = "The game is starting no scene for any actor. This has happened after a long session, and a "
                     "restart of the game brought them back (the film comes back with it).";
  }
}

// On the script thread: each actor's ped holds what the film gives its actor (Item::weapon, a path of
// core/weapon_names.h), or nothing. A part whose actor or ped is gone is forgotten.
std::set<int> g_armed;   // the parts arms was told of
std::map<int, ChosenWeapon> g_chosen_weapons;   // by actor: whether the person chose it while the film was paused
bool g_arms_pictured = false;                   // a picture was being made at the last tick
bool g_arms_settled = false;                    // a video waited for its view then
bool g_arms_held = false;                       // the film's moment was held then as it had played
bool g_arms_owe = false;                        // a picture waits for the weapon of somebody on a seat
void KeepArms() {
  arms::Step();
  g_arms_owe = false;
  // Nothing changes in a hand from one view of a still to the next.
  if (arms::List().empty() || g_still_views.load()) return;
  const bool exporting = g_exporting.load();
  const bool picture = exporting || StillHolds();
  const bool place = g_place_comes || PlaceLoads();
  const bool awaited = picture || place;
  // Between the pictures of a video the world stands for a moment only, but for one the person stood.
  const bool settles = exporting && g_export_settles.load();
  const bool for_good = exporting && !settles ? StoodByHand() : !place;
  // What did not come in a pause is waited for once more by a picture that begins, and by a video that waits for its view again,
  // its sound taken. And from when a moment is held no longer: nothing ran for it in there.
  const bool let_go = g_arms_held && !g_held.holding() && !g_doc->playing();
  if ((picture && !g_arms_pictured) || (settles && !g_arms_settled) || let_go) {
    for (const int item_id : g_armed) arms::WaitAnew(item_id);
  }
  g_arms_pictured = picture;
  g_arms_settled = settles;
  g_arms_held = g_held.holding();
  if (!g_held.holding()) g_chosen_weapons.clear();
  std::set<int> now;
  for (auto& [item_id, lease] : g_leases) {
    actors::Actor actor;
    const Item* item = ActorItem(item_id);
    const bool chosen = item && g_chosen_weapons[item_id].InTheHold(g_held.holding(), item->weapon);
    if (!item || lease.corpse() || !actors::Find(lease.actor, &actor) || !actor.there) continue;
    uint32_t wish = 0;
    if (!CityWeapon(item->weapon, &wish)) wish = 0;
    // A recording's gun: what the person held at this moment, and on it what they draw next.
    uint32_t carry = 0;
    bool recorded = false;
    const uint32_t held = HeldAt(item->gun, g_doc->scene_time(), &recorded);
    if (recorded) {
      wish = held;
      const double at = g_doc->scene_time();
      carry = CarriedGunAt(item->gun, at);
      // A recorded body reaches for its weapon whatever the game does: told only then, the game has it in the hand after the
      // hand has closed. A thrown one is left, that would be thrown from there.
      if (held == 0 && lease.real.place && FilmRuns()) {
        const uint32_t soon = DrawnWithin(item->gun, at, kDrawnAhead * std::max(1, g_doc->film().fps));
        if (soon != 0 && !arms::Thrown(soon)) wish = soon;
      }
      // What was in the hand before a ride or is in it after is not in it in the vehicle: what is there the movement has.
      const bool rides = lease.ride == Lease::Ride::In || lease.ride == Lease::Ride::GettingIn || lease.ride == Lease::Ride::GettingOut ||
                         lease.ride == Lease::Ride::Waiting;
      if (rides) {
        if (held != 0) carry = held;
        wish = 0;
      }
    }
    uint32_t soon = 0;
    // A weapon chosen for the actor is kept on a seat too.
    const uint32_t on_the_seat = item->weapon.empty() ? GunOnTheSeat(*item, lease, &soon) : 0;
    if (on_the_seat != 0) wish = on_the_seat;
    else if (soon != 0) carry = soon;
    // A ped that never held anything is left as the game made it.
    if (!wish && !carry && g_armed.count(item_id) == 0) continue;
    // Out of its seat in this tick, it is in the vehicle for the game until its body is put beside it (KeepBodies): told to hold
    // something before that, it may drop it on the way out.
    constexpr int kStillInIt = 30;   // ticks
    const bool still_in_it = lease.ride == Lease::Ride::None && game::VehicleOf(actor.ped).valid();
    lease.still_in_it = still_in_it ? lease.still_in_it + 1 : 0;
    if (still_in_it && lease.still_in_it <= kStillInIt) {
      now.insert(item_id);
      continue;
    }
    const bool scene = lease.scene_told != 0 || lease.scene_hand != 0 || lease.scene_leaving != 0;
    const bool hands_free = !scene && lease.act.empty() && (lease.ride == Lease::Ride::None || on_the_seat != 0) && !lease.put_away;
    // One the film does not show is told too, and waited for from when it does. Out of the picture for a layer alone he is in it.
    const bool shown = lease.visible || HiddenForLayer(item_id);
    if (shown && !lease.arms_shown) arms::WaitAnew(item_id);
    lease.arms_shown = shown;
    arms::Keep(item_id, actor.ped, wish, carry, hands_free, on_the_seat != 0 ? lease.ride_seat : WeaponWait::kNoSeat);
    // A still and a video wait for it, and a film that stands runs its world a moment. Not where the film was paused as it
    // played: that moment is held as the game had it, but for a weapon the person has chosen since.
    if (g_world_stood && g_reveal_left <= 0 && lease.visible && (!g_held.holding() || (chosen && !recorded))) {
      RunTheWorldFor(arms::RunsTheWorld(item_id, awaited, for_good), "an actor's weapon comes into the hand");
      if (picture && for_good && arms::StillOwes(item_id)) g_arms_owe = true;
    }
    now.insert(item_id);
  }
  for (const int item_id : g_armed) {
    if (now.count(item_id) == 0) arms::Forget(item_id);
  }
  g_armed = std::move(now);
}

// The view the game draws now, and the shot it is a part of while a still of parts is taken.
LensView SeenNow() {
  const auto cam = fly::Get();
  LensView view;
  std::copy_n(cam.position, 3, view.pose.position);
  view.pose.yaw = cam.yaw;
  view.pose.pitch = cam.pitch;
  view.pose.roll = cam.roll;
  view.fov = cam.fov >= 1 ? cam.fov : kLensWithoutOne;
  return view;
}
LensView StillWhole(const LensView& seen) {
  std::lock_guard<std::mutex> lock(g_force_mutex);
  return g_forced.on && g_forced.part ? LensView{g_forced.whole, g_forced.whole_fov} : seen;
}

// On the script thread: the film's own lights that are on at the playhead (core/own_light.h), for the
// lights' step to ask the game for in this frame and every one after (plugin/lights.h).
int g_lens_light = 0;
void KeepLights() {
  g_lens_light = 0;
  std::vector<lights::Light> shown;
  const int frame = g_doc->scene_frame();
  const double time = g_doc->scene_time();
  const std::vector<Item>& items = g_doc->shot().items;
  const bool goes = std::any_of(items.begin(), items.end(), [](const Item& item) { return item.light_follow != 0 || item.light_target != 0; });
  const PlanSource source = goes ? RigSourceLocked(std::max(1, g_doc->film().fps)) : PlanSource{};
  // A light at the camera shines on all parts of a large still as on the whole of it.
  const FlyPose lens = StillWhole(SeenNow()).pose;
  const auto aim_of = [&](const Item& item) {
    if (!item.light_camera || !fly::Get().flying) return LightAimAt(g_doc->shot(), item, time, source);
    Item at_lens = item;
    std::memcpy(at_lens.position, lens.position, sizeof(at_lens.position));
    at_lens.light_yaw = Degrees(lens.yaw);
    at_lens.light_pitch = Degrees(lens.pitch);
    return LightAimAt(g_doc->shot(), at_lens, time, source);
  };
  // Spots and softboxes on the game's studio lights, which keep a light that is off for when it comes on. What does not
  // get one shines every way.
  std::vector<StudioLight> studio;
  const std::vector<int> theirs = StudioLightsOf(g_doc->shot());
  for (const Item& item : items) {
    if (std::find(theirs.begin(), theirs.end(), item.id) == theirs.end() || (item.light_camera && !fly::Get().flying)) continue;
    studio.push_back(StudioLightOf(item, aim_of(item), time));
    studio.back().on = OwnLightOn(item, frame);
  }
  static ULONGLONG at = GetTickCount64();
  const ULONGLONG now = GetTickCount64();
  const std::vector<int> on_studio = studio_lights::Show(studio, static_cast<double>(now - at) / 1000.0);
  at = now;
  const bool studio_comes = !studio.empty() && studio_lights::Get().coming;
  for (const Item& item : items) {
    if (!OwnLightOn(item, frame)) continue;
    lights::Light light;
    light.key = item.id;
    if (item.light_camera) {
      if (!fly::Get().flying) continue;
      g_lens_light = item.id;
    }
    const bool wanted = std::any_of(studio.begin(), studio.end(), [&](const StudioLight& one) { return one.key == item.id; });
    if (wanted && (studio_comes || std::find(on_studio.begin(), on_studio.end(), item.id) != on_studio.end())) continue;
    const LightAim aim = aim_of(item);
    std::memcpy(light.position, aim.position, sizeof(light.position));
    // What its keys make of it at this moment of the film, or what it is without keys.
    const uint32_t colour = LightColourAt(item, time);
    light.colour[0] = static_cast<uint8_t>((colour >> 16) & 0xFF);
    light.colour[1] = static_cast<uint8_t>((colour >> 8) & 0xFF);
    light.colour[2] = static_cast<uint8_t>(colour & 0xFF);
    light.range = LightReachAt(item, time);
    light.power = LightPower(LightBrightAt(item, time));
    shown.push_back(light);
  }
  // Camera-mounted phone LED flashlight (forward-projected cool-white pair).
  if (const Item* camera = CameraInUse(); camera && camera->phone_flash > 0.001f) {
    if (fly::Get().flying) {
      const float sy = std::sin(lens.yaw), cy = std::cos(lens.yaw);
      const float sp = std::sin(lens.pitch), cp = std::cos(lens.pitch);
      const float fwd[3] = {-sy * cp, sp, -cy * cp};
      const float strength = std::clamp(camera->phone_flash, 0.0f, 1.0f);
      const auto add_flash = [&](int key_offset, float dist, float range, float power) {
        lights::Light flash;
        flash.key = camera->id * 16 + key_offset;
        for (int i = 0; i < 3; ++i) flash.position[i] = lens.position[i] + fwd[i] * dist;
        flash.colour[0] = 242;
        flash.colour[1] = 247;
        flash.colour[2] = 255;
        flash.range = range;
        flash.power = power * strength;
        shown.push_back(flash);
      };
      add_flash(1, 1.15f, 10.5f, 58.0f);
      add_flash(2, 4.20f, 16.0f, 38.0f);
      if (!g_lens_light) g_lens_light = camera->id;
    }
  }
  lights::Show(std::move(shown));
}

ui::FilmLightNow FilmLightOf(int item_id) {
  ui::FilmLightNow now;
  for (const Item& item : g_doc->shot().items) {
    if (item.id != item_id || item.kind != ItemKind::Light) continue;
    now.looked = true;
    now.found = item.light == LightKind::Own;
    now.on = OwnLightOn(item, g_doc->scene_frame());
    now.held = now.found;
    const fly::State camera = fly::Get();
    if (camera.flying && !item.light_camera) {
      const LightAim aim = item.light_follow == 0 ? LightAimAt(g_doc->shot(), item, 0, PlanSource{})
                                                  : LightAimAt(g_doc->shot(), item, g_doc->scene_time(), RigSourceLocked(g_doc->film().fps));
      const float dx = aim.position[0] - camera.position[0];
      const float dy = aim.position[1] - camera.position[1];
      const float dz = aim.position[2] - camera.position[2];
      now.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    }
  }
  return now;
}

// On the script thread: the script camera's lens as the Look page has it, and over that as the film
// keys it at the playhead: a key of the focus or of the blur, or an actor to keep in focus, turns the
// depth of field on. The game is told when something changed, and once for a new camera.
// The view of a camera on someone's bone, or turned to it, from where the film has it (`position`, `angles`). False when
// they are not there.
bool FromTheBone(const Item& cam, float position[3], float angles[3]) {
  const auto lease = g_leases.find(cam.subject);
  actors::Actor actor;
  float target[3] = {};
  if (lease == g_leases.end() || !actors::Find(lease->second.actor, &actor) || !actor.there ||
      !bones::CameraPoint(actor.ped, cam.camera_bone, target) ||
      std::hypot(target[0]-actor.position[0], target[1]-actor.position[1], target[2]-actor.position[2]) > 4.f) return false;
  if (cam.rig == CameraRig::Watch) {
    const float x = target[0]-position[0], y = target[1]-position[1], z = target[2]-position[2];
    if (std::hypot(x, y, z) < .05f) return false;
    angles[0] = std::atan2(-x,-z);
    angles[1] = std::atan2(y,std::hypot(x,z));
  } else {
    const float forward = kEyeAhead * std::cos(angles[1]);
    position[0] = target[0] - forward * std::sin(angles[0]);
    position[1] = target[1] + kEyeAhead * std::sin(angles[1]);
    position[2] = target[2] - forward * std::cos(angles[0]);
  }
  return true;
}

// The skeleton is only available on the game thread. Resolve it here after
// positioning the cast, including during a video frame's settle ticks.
void KeepCameraBone() {
  const Item* cam = CameraInUse();
  if (!cam || !cam->camera_bone || (cam->rig != CameraRig::Watch && cam->rig != CameraRig::Eyes) ||
      IsPlayerView(*cam) || travel::Get().going || g_taking || g_still_taking.load()) return;
  const bool video = g_exporting.load();
  if (g_layer_follows || (!video && !FliesThePath(*g_doc))) return;
  const auto now = fly::Get();
  if (!now.flying || (!video && (now.steering || now.by_pad))) return;
  float position[3] = {now.position[0], now.position[1], now.position[2]};
  float angles[3] = {now.yaw, now.pitch, now.roll};
  float fov = now.fov;
  if (video) {
    std::lock_guard<std::mutex> lock(g_force_mutex);
    if (!g_forced.on) return;
    if (g_forced.part) {   // from a point of the glass: the shot's own view goes to the bone, and the point with it
      FlyPose whole = g_forced.whole;
      float turned[3] = {whole.yaw, whole.pitch, whole.roll};
      if (!FromTheBone(*cam, whole.position, turned)) return;
      whole.yaw = turned[0];
      whole.pitch = turned[1];
      whole.roll = turned[2];
      FlyPose taken;
      std::copy_n(g_forced.position, 3, taken.position);
      taken.yaw = g_forced.angles[0];
      taken.pitch = g_forced.angles[1];
      taken.roll = g_forced.angles[2];
      taken = CarriedTo(taken, g_forced.whole, whole);
      std::copy_n(taken.position, 3, g_forced.position);
      g_forced.angles[0] = taken.yaw;
      g_forced.angles[1] = taken.pitch;
      g_forced.angles[2] = taken.roll;
      g_forced.whole = whole;   // what the lens focuses for (StillWhole)
      fly::Place(g_forced.position, g_forced.angles, g_forced.fov);
      return;
    }
    std::copy_n(g_forced.position, 3, position);
    std::copy_n(g_forced.angles, 3, angles);
    fov = g_forced.fov;
  }
  if (FromTheBone(*cam, position, angles)) fly::Place(position, angles, fov);
}

// Ask the script thread directly. Placement rays deliberately skip our cars and can guess a
// floor on a miss. Neither behaviour belongs in a rack focus.
float ReadingAtLens(const Shot& shot, const CameraView& view) {
  float point[3] = {};
  const int id = shot.dof_focus_actor;
  if (id == -1) {
    float origin[3], ray[3], end[3];
    CameraView bent = view;
    BendAsShown(&bent);
    RayThrough(bent, g_picture_aspect, shot.focus_u, shot.focus_v, origin, ray);
    for (int i = 0; i < 3; ++i) end[i] = origin[i] + 500 * ray[i];
    if (!game::Probe(origin, end, point, game::Player(), game::kProbeStanding | 8)) return 0;
  } else {
    const auto item = std::find_if(shot.items.begin(), shot.items.end(), [id](const Item& i) { return i.id == id; });
    if (item == shot.items.end() || item->hidden) return 0;
    if (item->kind == ItemKind::Vehicle) {
      const auto parked = g_parked.find(id);
      vehicles::Vehicle car;
      if (parked == g_parked.end() || !vehicles::Find(parked->second.vehicle, &car) || !car.there) return 0;
      std::copy_n(car.position, 3, point);
    } else {
      const auto lease = g_leases.find(id);
      actors::Actor subject;
      if (lease == g_leases.end() || !actors::Find(lease->second.actor, &subject) || !subject.there) return 0;
      if (!bones::FacePosition(subject.ped, point) ||
          !(std::hypot(point[0] - subject.position[0], point[1] - subject.position[1],
                       point[2] - subject.position[2]) < 4.0f)) {
        std::copy_n(subject.position, 3, point);
        point[1] += 1.45f;
      }
    }
  }
  const float depth = FocusDepth(view, g_picture_aspect, point);
  return depth > 0 ? std::clamp(depth + shot.focus_offset, 0.1f, 500.0f) : 0;
}

// A film whose blur is the game's own (no largest disc given) has the glass its aperture says.
constexpr float kNoLargestDisc = 1e6f;

struct TrackingLens {
  FocusPull pull;
  uint64_t serial = 0, revision = 0;
  int shot = 0, camera = 0;
  bool exporting = false;
  float reading = 0;   // the distance last read
  CameraView view;
};

void KeepLens() {
  static TrackingLens track;
  const int camera = game::camera::Handle();
  const Shot& shot = g_doc->shot();
  Lens lens{shot.dof_enabled, shot.focus_metres, shot.blur_amount};
  const double frame = g_doc->time();
  float keyed = 0;
  const bool manual = SampleFocusCurve(shot.dof_focus_keys, frame, shot.optical_pull, &keyed);
  if (manual) {
    lens.focus = ClampLookValue(LookChannel::DofFocus, keyed);
    lens.on = true;
  }
  const LensView seen = SeenNow();
  // A part of a large still focuses as the whole still does, not on what it sees of it.
  const LensView whole = StillWhole(seen);
  if (camera >= 0 && !manual && !shot.dof_bypass && shot.dof_focus_actor != 0) {
    CameraView view;
    std::copy_n(whole.pose.position, 3, view.position);
    view.yaw = whole.pose.yaw;
    view.pitch = whole.pose.pitch;
    view.roll = whole.pose.roll;
    view.fov = whole.fov;
    const Item* in_use = CameraInUse();
    const int id = in_use ? in_use->id : 0;
    const bool exporting = g_exporting.load();
    const double time = frame / std::max(1, g_doc->film().fps);
    const bool moved = time != track.pull.time || !SameView(view, track.view);
    if (camera != g_lens_told.camera || track.serial != g_doc->serial() || track.shot != shot.id ||
        track.revision != g_doc->revision() || track.camera != id || track.exporting != exporting)
      track.pull = {};
    track.serial = g_doc->serial();
    track.revision = g_doc->revision();
    track.shot = shot.id;
    track.camera = id;
    track.exporting = exporting;
    track.view = view;
    const float depth = ReadingAtLens(shot, view);
    // The film's time stands: there is none to pull focus in, so a new view, or something that only now came (an
    // actor made, the ground read in), is in focus at once. The same reading twice keeps a pull the pause stopped.
    const bool stands = !exporting && !g_doc->playing();
    const bool arrived = depth > 0 && std::fabs(1 / depth - 1 / std::max(0.01f, track.reading)) > 0.002f;
    // And an export begins in focus, on what is there once its view has settled.
    // (A still waits for its view too, but is of the moment the film shows, a pull half done and all.)
    const bool at_once = (exporting && g_settle_asked.load(std::memory_order_acquire)) || (stands && (moved || arrived));
    if (depth > 0) track.reading = depth;
    const float focus = track.pull.Sample(time, depth, at_once ? 0 : shot.focus_seconds);
    if (focus > 0) lens.focus = focus;
    lens.on = true;
  } else {
    track = {};
  }
  if (SampleLookCurve(shot.dof_blur_keys, frame, &keyed)) {
    lens.blur = ClampLookValue(LookChannel::DofBlur, keyed);
    lens.on = true;
  }
  if (shot.dof_bypass) lens.on = false;
  const bool still = g_still_running.load(), video = g_exporting.load();
  // Through a real lens the blur is made by the export: the editor's own only fills what is left between its points, also
  // in a film that has the game's.
  const bool through_glass = glass::Frames() > 0 && (still || video);
  const float largest = shot.bokeh_radius > 0 ? shot.bokeh_radius : through_glass ? kNoLargestDisc : 24.0f;
  overlay::EditorLens own;
  own.blurs = shot.bokeh_radius > 0 || through_glass;
  own.shows_focus = g_focus_shown.load() && !still && !video;
  if (camera >= 0 && lens.on && (own.blurs || own.shows_focus) && lens.blur > 0.02f && lens.focus > 0)
    own.seen = BokehOf(largest, lens.blur, lens.focus, whole, seen, g_picture_aspect);
  g_sharp_beyond = own.shows_focus && lens.on ? SharpBeyond(own.seen) : -1;
  own.highlights = shot.bokeh_highlights;
  own.blades = shot.bokeh_blades;
  own.samples = g_still_taking.load() || video ? g_samples.load() : 1;
  own.sample = g_sample.load();
  own.looks = still || video ? overlay::EditorLens::kFinest : 160;
  own.passes = (!still && !video) || TooFewLooks(own.samples * overlay::EditorLens::kFinest, own.seen.most);
  own.alone = g_lens_told.camera == camera && g_lens_told.lens && g_lens_told.f_number == kSharpFNumber;   // by an earlier tick
  if (through_glass) {
    Glass now;
    if (camera >= 0 && lens.on && lens.blur > 0.02f && lens.focus > 0)
      now = GlassOf(BokehOf(largest, lens.blur, lens.focus, whole, whole, g_picture_aspect), whole.fov, lens.focus);
    glass::Set(now);
    const float gap = GlassGap(glass::Frames());
    // The glass is no wider than its largest disc needs (GlassOf): the blur between its points neither. And the pass looks
    // around every pixel as far as the largest disc goes, so there is always an end to it.
    if (own.seen.power > 0) own.seen.scale = std::min(own.seen.scale, own.seen.most / own.seen.power);
    own.seen.scale *= gap;
    own.seen.most = std::min(own.seen.most * gap, 24.0f);
  }
  const bool custom = overlay::DepthLens(own) || through_glass;
  if (camera < 0) {
    g_lens_told = LensTold();
    g_lens_now = lens;
    return;
  }
  g_lens_now = lens;
  if (g_lens_told.camera != camera) {
    g_lens_told = LensTold();
    g_lens_told.camera = camera;
  }
  // A camera that never had a lens is left as the game made it: all of its picture sharp.
  if (!lens.on && !g_lens_told.lens) return;
  float f_number = lens.on && !custom ? FNumberOfBlur(lens.blur) : kSharpFNumber;
  if (lens.on && !custom) {
    const NativeLens part = NativeOf(f_number, lens.focus, whole, seen);
    f_number = part.f_number;
    lens.focus = part.focus;
  }
  if (g_lens_told.lens && g_lens_told.f_number == f_number && (!lens.on || g_lens_told.focus == lens.focus)) return;
  if (g_lens_told.f_number != f_number || std::fabs(lens.focus - g_lens_told.settled_target) > 0.01f) {
    g_lens_told.settled_target = lens.focus;
    g_lens_told.quiet_ticks = 4;
  }
  game::camera::Lens(f_number, lens.focus);
  g_lens_told.lens = true;
  g_lens_told.f_number = f_number;
  g_lens_told.focus = lens.focus;
}

// On the script thread: the picture's grade as the Look page has it, and over that the film's keys of
// exposure, fade, brightness, sharpness, vignette and grain at the playhead (the diamonds before their
// names on the Look page), for the editor's pass over the game's frames (plugin/overlay.h). Only the
// director's picture is graded: with its camera off the game's frames go out as they are.
Grade GradeAt(double frame) {
  Grade grade = g_grade;
  const Shot& shot = g_doc->shot();
  float keyed = 0;
  if (SampleLookCurve(shot.exposure_keys, frame, &keyed)) {
    grade.exposure = std::clamp(keyed, -kGradeExposureMost, kGradeExposureMost);
  }
  if (SampleLookCurve(shot.fade_keys, frame, &keyed)) grade.fade = ClampLookValue(LookChannel::Fade, keyed);
  if (SampleLookCurve(shot.brightness_keys, frame, &keyed)) grade.brightness = ClampLookValue(LookChannel::Brightness, keyed);
  if (SampleLookCurve(shot.sharpness_keys, frame, &keyed)) grade.sharpness = ClampLookValue(LookChannel::Sharpness, keyed);
  // The vignette's and the grain's keys say how much; their switches still say whether.
  if (SampleLookCurve(shot.vignette_keys, frame, &keyed)) grade.vignette_amount = ClampLookValue(LookChannel::Vignette, keyed);
  if (SampleLookCurve(shot.contrast_keys, frame, &keyed)) grade.contrast = ClampLookValue(LookChannel::Contrast, keyed) / 100.f;
  if (SampleLookCurve(shot.saturation_keys, frame, &keyed)) grade.saturation = ClampLookValue(LookChannel::Saturation, keyed) / 100.f;
  if (SampleLookCurve(shot.temperature_keys, frame, &keyed)) grade.temperature = ClampLookValue(LookChannel::Temperature, keyed) / 100.f;
  if (SampleLookCurve(shot.shadow_tint_keys, frame, &keyed)) grade.shadow_tint = ClampLookValue(LookChannel::ShadowTint, keyed) / 100.f;
  if (SampleLookCurve(shot.highlight_tint_keys, frame, &keyed)) grade.highlight_tint = ClampLookValue(LookChannel::HighlightTint, keyed) / 100.f;
  if (SampleLookCurve(shot.matte_keys, frame, &keyed)) grade.matte = ClampLookValue(LookChannel::Matte, keyed) / 100.f;
  if (SampleLookCurve(shot.halation_keys, frame, &keyed)) grade.halation = ClampLookValue(LookChannel::Halation, keyed) / 100.f;
  if (SampleLookCurve(shot.chromatic_keys, frame, &keyed)) grade.chromatic = ClampLookValue(LookChannel::Chromatic, keyed) / 100.f;
  if (SampleLookCurve(shot.fisheye_keys, frame, &keyed)) grade.fisheye = ClampLookValue(LookChannel::Fisheye, keyed) / 100.f;
  if (SampleLookCurve(shot.flare_keys, frame, &keyed)) grade.flare = ClampLookValue(LookChannel::Flare, keyed) / 100.f;
  if (SampleLookCurve(shot.streak_keys, frame, &keyed)) grade.streak = ClampLookValue(LookChannel::Streak, keyed) / 100.f;
  if (SampleLookCurve(shot.grain_keys, frame, &keyed)) grade.grain_amount = ClampLookValue(LookChannel::Grain, keyed);
  if (SampleLookCurve(shot.lut_keys, frame, &keyed)) grade.lut_strength = ClampLookValue(LookChannel::Lut, keyed) / 100.f;
  grade.lut = film_lut::Now();
  return grade;
}

std::string g_lut_said;   // the LUT the person was told of that it could not be read

// With g_mutex held.
bool FilmHasOverlays() { return g_doc && !g_doc->shot().overlays.empty() && !switched_off::Is(SwitchedPart::Overlays); }

// With g_mutex held. Whether something lies over the picture, which an export of several frames lays over each finished one:
// the film's overlays, or the phone's viewfinder alone.
bool HasLaterOverlays() {
  const Item* camera = switched_off::Is(SwitchedPart::Overlays) ? nullptr : CameraInUse();
  return FilmHasOverlays() || (camera && camera->phone_overlay);
}

// What the phone's viewfinder counts at a moment of the film, in seconds.
int PhoneClock(const Item* camera, double seconds) {
  const double export_time = g_phone_export_seconds.load();
  if (export_time >= 0) return static_cast<int>(export_time);
  const double start = camera && IsPlayerView(*camera) ? camera->played.front().frame : 0;
  return static_cast<int>(std::max(0.0, seconds - start / std::max(1, g_doc->film().fps)));
}

void KeepGrade(std::vector<DriftTrail> trails) {
  const Item* camera = CameraInUse();
  const double seconds = g_doc->time() / std::max(1, g_doc->film().fps);
  const bool flying = fly::Get().flying;
  const float pace = camera && camera->phone_walk ? camera->phone_pace : 0.0f;
  const bool path = FliesThePath(*g_doc) || g_exporting.load() || g_still_taking.load();
  fly::PhoneWalk(pace,
                 camera ? static_cast<uint32_t>(camera->phone_seed > 0 ? camera->phone_seed : camera->id) : 0, seconds,
                 path ? PhoneStride(g_path, seconds, pace) : -1.f,
                 camera && (camera->phone_walk || camera->phone_overlay || camera->phone_portrait),
                 camera ? camera->rattle : 0.0f);
  film_lut::Want(g_doc->file_path(), g_doc->film().look.lut);
  if (const film_lut::State lut = film_lut::Get(); lut.problem.empty()) {
    if (!lut.reading) g_lut_said.clear();
  } else if (lut.name != g_lut_said) {
    g_lut_said = lut.name;
    if (g_ui) g_ui->Notify("The film's LUT is not shown: " + lut.problem + ".", 2);
  }
  Grade grade = GradeAt(g_doc->time());
  if (flying && camera && camera->af_breathe) {
    float flash_stim = 0.0f, smoke_stim = 0.0f;
    fly::OpticsStimulus(&flash_stim, &smoke_stim);
    // Of a frame taken in views of its own, the whole's: they are wider or narrower, and that is no zoom.
    g_phone_breathe.Step(seconds, StillWhole({FlyPose(), fly::Get().fov}).fov, flash_stim, smoke_stim);
    grade.af_blur = g_phone_breathe.af_blur;
    grade.ae_ev = g_phone_breathe.ae_ev;
  } else {
    g_phone_breathe.Reset();
  }
  g_grade_now = grade;
  g_shown_fisheye.store(flying ? grade.fisheye : 0.0f, std::memory_order_relaxed);
  g_shown_upright.store(flying && camera && camera->phone_portrait, std::memory_order_relaxed);
  // An export of several frames grades its finished picture itself (core/render_samples.h GradePicture).
  const bool raw = g_grade_raw.load(std::memory_order_acquire);
  const bool overlays = FilmHasOverlays();
  OverlayLayers shown;
  if (overlays && flying && !raw) {
    shown = OverlayLayersAt(g_doc->shot(), g_doc->time(), std::max(1, g_doc->film().fps), grade.fade);
  }
  Grade given = flying ? grade : Grade();
  if (raw) {
    given = Grade();
    if (flying && !g_still_in_parts.load(std::memory_order_acquire)) {   // the flare is each frame's own: GradePicture has none
      given.flare = grade.flare;
      given.streak = grade.streak;
    }
  }
  const bool viewfinder = flying && camera && camera->phone_overlay && !g_overlays_later.load();
  // These reach over the edge of an upright phone's picture: what is beyond it is left for GradePicture then.
  const bool reaches = raw && !viewfinder && camera && (camera->af_breathe || grade.halation > 0.001f || grade.chromatic > 0.001f);
  overlay::SetGrade(given, std::move(trails), viewfinder ? PhoneClock(camera, seconds) : -1,
                    flying && camera && camera->phone_portrait && (camera->phone_overlay || !g_still_taking.load()) && !reaches,
                    g_phone_export_seconds.load(),
                    flying && camera && g_lens_light && !g_exporting.load() && !g_still_taking.load()
                        ? (static_cast<uint64_t>(camera->id) << 32) | static_cast<uint32_t>(g_lens_light) : 0,
                    overlays ? &shown : nullptr);
}

// An export of several frames begins: it lays the film's overlays over each finished picture, up to NoOverlaysLater. Where
// they are not to be had it is made without them (WithoutOverlays), and the phone's viewfinder is in the game's frames.
// Not under g_mutex.
void OverlaysLater() {
  {
    FilmLock lock(g_mutex);
    g_overlays_missing.clear();
    if (!HasLaterOverlays()) return;
  }
  std::string why;
  if (overlay::LayOverReady(&why)) {
    g_overlays_later.store(true);
    return;
  }
  FilmLock lock(g_mutex);
  g_overlays_missing = why;
}
// The film is gone through once more for its video's layers (plugin/video_layers.inl): nothing is laid over them, but the
// phone's viewfinder is left out of the game's frames as it was the first time.
void OverlaysNotAgain() {
  FilmLock lock(g_mutex);
  if (HasLaterOverlays() && g_overlays_missing.empty()) g_overlays_later.store(true);
}
void NoOverlaysLater() {
  if (g_overlays_later.exchange(false)) overlay::LayOverDone();
}

// The film's overlays at `frame` over its finished picture, already graded with `grade`. Where that fails, this picture and
// the export's later ones go without. False only for a picture that was spoiled by it.
bool LayOverPicture(double frame, const Grade& grade, bool portrait, Picture16* picture, std::string* why) {
  if (!g_overlays_later.load()) return true;
  OverlayLayers shown;
  int phone_seconds = -1;
  {
    FilmLock lock(g_mutex);
    const int fps = std::max(1, g_doc->film().fps);
    shown = OverlayLayersAt(g_doc->shot(), frame, fps, grade.fade);
    if (const Item* camera = CameraInUse(); camera && camera->phone_overlay) phone_seconds = PhoneClock(camera, frame / fps);
  }
  bool spoiled = false;
  if (overlay::LayOver(shown, phone_seconds, portrait, std::max(0.0, g_phone_export_seconds.load()), g_phone_export_fov.load(), picture, why, &spoiled)) return true;
  NoOverlaysLater();
  FilmLock lock(g_mutex);
  g_overlays_missing = *why;
  return !spoiled;
}

// One of the film's overlays alone (core/overlay_tracks.h), as it is at a moment (`shown`) over a picture of `width` x
// `height`, made as small as the export's file: its colour in `picture`, and for a Cut how much it covers. While an export
// lays them itself (OverlaysLater).
bool DrawOverlayAlone(const OverlayTrack& track, const OverlayLayers& shown, bool portrait, uint32_t width, uint32_t height,
                      uint32_t out_width, uint32_t out_height, Picture16* picture, Plane* cover, std::string* why) {
  const auto over = [&](uint16_t ground, Picture16* out) {
    const bool shrinks = shown.count > 0 && (out_width != width || out_height != height);
    out->width = shown.count > 0 ? width : out_width;
    out->height = shown.count > 0 ? height : out_height;
    out->rgb.assign(static_cast<size_t>(out->width) * out->height * 3, ground);
    bool spoiled = false;
    if (shown.count > 0 && !overlay::LayOver(shown, -1, portrait, 0, 0, out, why, &spoiled)) return false;
    if (!shrinks) return true;
    std::vector<uint16_t> smaller;
    ShrinkRgb16(out->rgb.data(), width, height, width, out_width, out_height, &smaller);
    out->rgb = std::move(smaller);
    out->width = out_width;
    out->height = out_height;
    return true;
  };
  if (!over(track.ground == OverlayGround::White ? 65535 : 0, picture)) return false;
  if (track.ground != OverlayGround::Cut) return true;
  Picture16 white;
  if (!over(65535, &white)) return false;
  if (CutOfOverlay(picture, white, cover)) return true;
  *why = "the picture changed its size";
  return false;
}

// The phone's viewfinder over a finished picture that the film's overlays are left out of.
bool LayViewfinder(double frame, bool portrait, Picture16* picture, std::string* why) {
  int phone_seconds = -1;
  {
    FilmLock lock(g_mutex);
    if (const Item* camera = CameraInUse(); camera && camera->phone_overlay) phone_seconds = PhoneClock(camera, frame / std::max(1, g_doc->film().fps));
  }
  bool spoiled = false;
  return phone_seconds < 0 || overlay::LayOver({}, phone_seconds, portrait, std::max(0.0, g_phone_export_seconds.load()), g_phone_export_fov.load(), picture, why, &spoiled);
}

// Those a still or a video of the film's frames `first` to `last` has, for its layers. `why`: there are none to be had, though
// the film has some.
std::vector<OverlayTrack> OverlayTracksNow(int first, int last, std::string* why) {
  why->clear();   // of another layer's
  FilmLock lock(g_mutex);
  if (!g_doc || g_doc->shot().overlays.empty()) return {};
  if (!FilmHasOverlays()) *why = g_host.OverlayProblem();
  else if (!g_overlays_later.load()) *why = g_overlays_missing.empty() ? "they could not be drawn" : g_overlays_missing;
  return why->empty() ? OverlayTracksOf(g_doc->shot(), first, last) : std::vector<OverlayTrack>();
}
OverlayLayers OverlayTrackNow(const OverlayTrack& track, double frame, const Grade& grade) {
  FilmLock lock(g_mutex);
  return OverlayTrackAt(g_doc->shot(), track, frame, std::max(1, g_doc->film().fps), grade.fade);
}

// For the note of a still or a video that was made without its film's overlays, `sampled` of several frames each; empty for
// any other.
std::string WithoutOverlays(bool sampled) {
  FilmLock lock(g_mutex);
  if (!g_doc || g_doc->shot().overlays.empty()) return {};
  const std::string why = sampled && FilmHasOverlays() ? g_overlays_missing : g_host.OverlayProblem();
  return why.empty() ? why : " Its overlays are missing: " + why + ".";
}

// The flight's step, once a frame of the game, on its script thread. It never waits for g_mutex,
// which the editor's frame holds while it is drawn: a tick that finds the lock taken leaves its
// seconds to the next tick that gets it, so a playing film still comes as far as it would have.
// A film that shows a recorded street (passers-by, Item::passing) plays without the city's own people and traffic, which
// would drive through it: they are hidden for as long as it is the film and the camera is on, unless the person has them in
// it (World > Game people). With g_mutex held.
uint64_t g_scene_serial = 0;
constexpr char kCityHidden[] = "The game's own people and traffic are hidden in the editor so they do not run into the recorded scene. World > Game people shows them.";
uint64_t g_city_said = 0;   // the film the notice was for
// The game's own vehicles that recordings of this session have in a film as its own, while the game's are still there.
struct RealCar {
  uint64_t film = 0;
  int item = 0;
  population::Recorded car;
  float place[3] = {};     // where the film's own stands
};
// Of the open film: by the film it was recorded for, or, once that was closed and opened again or runs in the queue, by the vehicle
// it has there. By its model: the film may have it as another version of that by now (core/worn_version.h).
bool IsOfTheFilm(const RealCar& one) {
  const Item* item = VehicleItem(one.item);
  if (!item) return false;
  if (one.film == g_doc->serial()) return true;
  constexpr float kThere = 0.1f;   // metres
  return IsOfModel(item->kit, one.car.model) && SceneryAway(item->position, one.place) < kThere;
}
std::vector<RealCar> g_recorded_cars;
constexpr size_t kMostRecordedCars = 400;
void TellTheCity() {
  const std::vector<Item>& items = g_doc->shot().items;
  const auto shown = std::count_if(items.begin(), items.end(), [](const Item& item) { return item.passing && !item.hidden; });
  const bool held = population::Get().held;
  population::OfTheFilm(g_doc->film().world.people, shown > 0);
  std::vector<population::Recorded> recorded;
  for (const RealCar& one : g_recorded_cars) {
    if (IsOfTheFilm(one)) recorded.push_back(one.car);
  }
  population::TheRecorded(recorded);
  if (held || !g_ui || g_city_said == g_doc->serial() || g_doc->film().world.people >= 0) return;
  if (population::Get().how != CityHeld::kHidden) return;
  g_city_said = g_doc->serial();
  g_ui->Notify(kCityHidden, 0);
}

// The film that became the film was set up at a time of day, in a weather...: they are there again (core/film.h
// FilmWorld). What it does not say stays as it is.
void BringTheFilmsWorld() {
  const FilmWorld& world = g_doc->film().world;
  g_hour_of_film = world.hour;
  population::ClearParked(world.parked == 0);   // a film that says nothing of them has them, one without a world too
  if (world.empty()) return;
  if (world.hour >= 0) g_hour_wish = world.hour;
  if (world.clock_runs >= 0) g_clock_runs = world.clock_runs != 0;
  if (!world.weather.empty()) g_weather = WeatherKindOf(world.weather);
  if (world.wetness >= 0) g_wetness = world.wetness;
  log::Line("world: the film's own: hour %.2f, clock %d, weather %s, wetness %.2f, people %d, parked cars %d", world.hour,
            world.clock_runs, world.weather.empty() ? "-" : world.weather.c_str(), world.wetness, world.people, world.parked);
}

// A film that was saved with its look has the Look page as it was then. Of one saved before films kept it the page stays
// as it is, but for this: the vignette's and the grain's keys say how much, their switches whether, and a film that has
// such keys was made with them on.
void BringTheFilmsLook() {
  if (const FilmLook& look = g_doc->film().look; look.kept) {
    g_grade = Grade();
    for (const auto& [knob, name] : kLookPage) {
      if (const auto set = look.set.find(name); set != look.set.end()) SetLookOf(&g_grade, knob, set->second);
    }
    g_grade_now = g_grade;
    return;
  }
  const Shot& shot = g_doc->shot();
  if (!shot.vignette_keys.empty()) g_grade.vignette = g_grade_now.vignette = true;
  if (!shot.grain_keys.empty()) g_grade.grain = g_grade_now.grain = true;
}

void HoldForTheFilmsScene() {
  if (g_doc->serial() != g_scene_serial) {
    g_scene_serial = g_doc->serial();
    BringTheFilmsWorld();
    BringTheFilmsLook();
    population::ForThisFilm(-1);
  }
  TellTheCity();
}

// The game plays the film now: it plays (or is made into a video) and the world runs at its own pace, so the game
// walks and drives its people.
bool GamePlays() {
  const bool world = !WorldStands() && std::fabs(g_world_speed - 1.0f) < 0.01f;
  return world && FilmRuns();
}

// An actor's saved look is still to go on: until it has, the game's own random one is seen, often another person.
bool LookToCome(const Item& item, const Lease& lease, const actors::Actor& actor) {
  if (item.outfit <= 0 || lease.outfits == 0 || !looks::Ready(nullptr)) return false;
  const looks::Worn look = looks::Of(actor.ped);
  return lease.outfit_told != WishedLook(item, lease) || look.busy || LookComesAgain(lease, look);
}

// An actor who is here is still to be put in their look or their clothes. With g_mutex held.
bool StillDresses(const Item& item, const Lease& lease, const actors::Actor& actor) {
  if (LookToCome(item, lease, actor)) return true;
  const DressKeep& keep = lease.dressed;
  return g_wardrobe && wardrobe::Ready(nullptr) && Dresses(item, keep) && !keep.done && !keep.gave_up;
}
bool SomeoneToDress() {
  const auto& items = g_doc->shot().items;
  return std::any_of(items.begin(), items.end(), [](const Item& item) {
    if (item.kind != ItemKind::Actor || !item.marked || item.kit.empty()) return false;
    const auto lease = g_leases.find(item.id);
    actors::Actor actor;
    return lease != g_leases.end() && !lease->second.corpse() && actors::Find(lease->second.actor, &actor) && actor.there &&
           StillDresses(item, lease->second, actor);
  });
}

// The pieces the game had not loaded in time for anyone are asked for once more, however often they were before. False when
// there are none. With g_mutex held.
bool AskNotLoadedAgain() {
  bool any = false;
  for (auto& [item_id, lease] : g_leases) {
    DressKeep& keep = lease.dressed;
    if (lease.corpse() || keep.gave_up || keep.not_loaded.empty()) continue;
    log::Line("dress: actor %d: %zu pieces the game had not loaded are asked for again for the video", item_id, keep.not_loaded.size());
    for (const uint64_t key : keep.not_loaded) {
      keep.state.given_up.erase(key);
      keep.tries.erase(key);
      keep.fails.erase(key);
      keep.unloaded.erase(key);
      keep.afresh.insert(key);
    }
    keep.not_loaded.clear();
    if (keep.state.given_up.empty()) keep.retry_at = 0;
    keep.done = false;
    any = true;
  }
  return any;
}

// --- recorded movement (core/body_play.h, plugin/body_player.h) ------------------------------------

constexpr double kBodySame = 1e-4;       // seconds: a pose this near its moment is that moment's
constexpr double kHeldBodyWithin = 0.05; // ... and one of a film that was stopped as it played
constexpr int kBodyRests = 30;           // ticks before a body that could not be put is tried again
constexpr float kPutAnew = 3.0f;         // metres: further away it is put there, not brought there
constexpr int kPosedAgain = 3;           // times the world is run for one pose while the film stands
constexpr int kBodyWaits = 4;            // ticks a video's picture waits for the bodies in it
constexpr int kWaitedInVain = 5;         // pictures in a row after which none waits any more
constexpr int kUnshownWithin = 30;       // ticks one who is dead may be out of the picture until their body comes
constexpr int kBodyComesWithin = 150;    // ticks a video waits for the skeleton of someone just made
// (ped, false, false): CLEAR_PED_TASKS_IMMEDIATELY, as plugin/scenes.cpp calls it.
constexpr uint64_t kClearPedTasksAtOnce = 0x834CDF67555CB075ull;

bool g_bodies_late = false;              // someone in view does not have this moment's pose yet
uint64_t g_pictures_late = 0;            // of videos, made all the same
std::map<uint64_t, natives::Entity> g_bodies_held;   // who is held where the recording has them, by actor; the script thread's
// Those of them that push nothing. Somebody put along their recorded way each tick, frozen, goes through whatever stands
// loose there now, and the game throws it off them: a box somebody carried or walked round, a container door. The street's
// people alone (OfTheStreet), not the leads and who rides with them, but on their way out of a vehicle, which they begin
// inside it (LeavesItsSeat); who dies has to be hit. `movement solid on` has them all solid.
std::map<uint64_t, natives::Entity> g_bodies_apart;
std::atomic<bool> g_bodies_solid{false};
void KeepApart(uint64_t actor, const natives::Entity& ped, bool apart) {
  if (apart) {
    game::Collides(ped, false);   // with each tick: shown again it is made solid
    g_bodies_apart[actor] = ped;
  } else if (g_bodies_apart.erase(actor) != 0) {
    game::Collides(ped, true);
  }
}

bool LeavesItsSeat(const Item& item, double frame, int fps) {
  constexpr double kOutWithin = 3.0;   // seconds
  const std::vector<Ride> rides = RidesOf(item);
  return std::any_of(rides.begin(), rides.end(), [&](const Ride& ride) { return ride.until >= 0 && frame >= ride.until && frame < ride.until + kOutWithin * fps; });
}

// On the script thread, as the director's camera goes: nobody is held or moved as recorded, until its next tick.
void GiveTheBodiesBack() {
  // One whose ped went meanwhile (another plays them, or they left the film) has nothing to be given back: the game may have
  // something else under that ped's handle by now.
  const auto theirs = [](uint64_t id, const natives::Entity& ped) {
    actors::Actor actor;
    return actors::Find(id, &actor) && actor.ped == ped && game::Exists(ped);
  };
  for (const auto& [actor, ped] : g_bodies_held) {
    if (theirs(actor, ped)) game::Freeze(ped, false);
  }
  g_bodies_held.clear();
  for (const auto& [actor, ped] : g_bodies_apart) {
    if (theirs(actor, ped)) game::Collides(ped, true);
  }
  g_bodies_apart.clear();
  body_player::Clear();
}

// Turns someone the way a take on a parachute has them, or upright again after it. False when neither is needed: the
// heading is all there is to tell then.
bool Tilt(Lease::Real* real, const natives::Entity& ped, float pitch, float roll, float heading) {
  const bool tilted = std::fabs(pitch) > kTakeRadians || std::fabs(roll) > kTakeRadians;
  if (!std::exchange(real->tilted, tilted) && !tilted) return false;
  const float turn[3] = {tilted ? pitch : 0, tilted ? roll : 0, heading};
  float is[3] = {};
  bool there = game::Turn(ped, is);
  for (int i = 0; i < 3; ++i) there = there && std::fabs(std::remainder(is[i] - turn[i], 2 * kPi)) <= 5e-4f;
  if (!there) game::SetTurn(ped, turn);
  return true;
}

// Someone who was where the recording had them is the others' again.
void LetGoOfTheBody(Lease* lease, const Item* item) {
  lease->real.place = false;
  lease->real.limp.LetGo();
  g_bodies_held.erase(lease->actor);
  if (!std::exchange(lease->real.held, false)) return;
  actors::Actor actor;
  if (actors::Find(lease->actor, &actor) && actor.there) {
    // Out of the scene it hits nothing either way (actors::SetGhost).
    if (lease->ghosted) g_bodies_apart.erase(lease->actor);
    else KeepApart(lease->actor, actor.ped, false);
    Tilt(&lease->real, actor.ped, 0, 0, lease->heading);
    game::Freeze(actor.ped, false);
  } else {
    g_bodies_apart.erase(lease->actor);
  }
  lease->real.tilted = false;
  Riding riding;
  // One who sits down now does so from where they are; everyone else is put where the film has them.
  if (!item || !RidesAt(g_doc->shot(), *item, static_cast<int>(g_doc->scene_time()), &riding)) lease->placed = false;
  lease->landing = lease->loose = false;
}

// An actor who is dead at `time`, whose fall was not recorded and who fell in an earlier pass over the film: the same again.
void ShowTheFallKept(const Item& item, Lease* lease, double time, double next, int fps) {
  Lease::Real& real = lease->real;
  actors::Actor actor;
  if (!item.marked || !DeadAt(item.dies_at, time) || real.rests > 0 || lease->corpse() || lease->ride != Lease::Ride::None || lease->perched ||
      lease->at_store || lease->put_away || !lease->act.empty() || lease->act_ending || !actors::Find(lease->actor, &actor) || !actor.there) return;
  const kept_falls::Fall* fall = kept_falls::Find(FallOf(item));
  if (!fall) return;
  std::string why;
  const body_player::Fit fit = body_player::FitOf(item.id, actor.ped, fall->file, 0, true, &why);
  real.waits = fit == body_player::Fit::NotYet;
  if (fit != body_player::Fit::Yes) return;
  body_cloth::HookIn(&why);
  const auto second = [&](double at) { return KeptFallSecond(item.dies_at, at, fps, fall->last); };
  real.spans.clear();
  real.now = real.ahead = BodyMoment{};
  real.kept = fall->file;
  real.now.seconds = real.kept_now = second(time);
  real.kept_ahead = second(next);
  real.place = true;
}

// Its moment for the player: out of the pose it had as it died.
body_player::Moment KeptMoment(const Lease::Real& real, double seconds) {
  constexpr double kIntoIt = 0.2;   // seconds
  body_player::Moment out;
  out.file = real.kept;
  out.seconds = seconds;
  const float share = static_cast<float>(std::clamp(seconds / kIntoIt, 0.05, 1.0));
  for (float& one : out.shares.of) one = share;
  return out;
}

// On the script thread, once the film has moved on and before anyone is seated, walked or put: whose body moves as it was
// recorded at this moment, and at the film's next step. The others who move people leave those alone.
void DecideBodies() {
  const int fps = std::max(1, g_doc->film().fps);
  const GaitTable gaits = MeasuredGaits();
  const double time = g_doc->scene_time();
  const double next = g_ahead.film > 0 ? std::max(time, g_doc->shot().SceneAt(g_doc->time() + g_ahead.film)) : time;
  film_movement::Tracks tracks;
  const BodyTrackFor track_for = tracks.For();
  for (auto& [item_id, lease] : g_leases) {
    Lease::Real& real = lease.real;
    real.spans.clear();
    real.now = real.ahead = BodyMoment{};
    real.place = real.waits = false;
    real.kept.reset();
    const Item* item = ActorItem(item_id);
    actors::Actor actor;
    if (real.rests > 0) --real.rests;
    if (item && item->marked && HasRealMovement(*item) && real.rests == 0 && !lease.corpse() && !lease.perched && !lease.at_store && !lease.put_away && lease.act.empty() &&
        !lease.act_ending && actors::Find(lease.actor, &actor) && actor.there) {
      const std::vector<WalkBlock> blocks = item->walks.empty() ? std::vector<WalkBlock>() : BlocksByPlan(*item, *PlanNow(*item), fps, gaits);
      real.spans = BodySpansOf(*item, blocks, fps, track_for);
      real.now = RealBodyAt(*item, real.spans, time, fps);
      real.ahead = next > time ? RealBodyAt(*item, real.spans, next, fps) : real.now;
      if (const int span = real.now.span >= 0 ? real.now.span : real.ahead.span; span >= 0) {
        const BodyUse& use = real.spans[static_cast<size_t>(span)].use;
        const bool fallen = real.now.span >= 0 ? real.now.fallen : real.ahead.fallen;
        std::string why;
        const body_player::Fit fit = body_player::FitOf(item_id, actor.ped, film_movement::Get(use.file), use.track, fallen, &why);
        if (fit != body_player::Fit::Yes) {
          real.waits = fit == body_player::Fit::NotYet;
          real.spans.clear();
          real.now = real.ahead = BodyMoment{};
        } else {
          std::string cloth;
          body_cloth::HookIn(&cloth);
        }
        // A body that does not come at all is said too.
        const bool in_vain = fit == body_player::Fit::NotYet && real.waited >= kBodyComesWithin;
        if ((fit == body_player::Fit::No || in_vain) && real.why != why) log::Line("movement: actor %d walks its take again: %s", item_id, why.c_str());
        if (fit != body_player::Fit::NotYet || in_vain) real.why = why;
      }
      real.place = real.now.inside && real.spans[static_cast<size_t>(real.now.span)].walk >= 0;
    }
    if (item && !real.place && !real.waits) ShowTheFallKept(*item, &lease, time, next, fps);
    real.waited = real.waits ? real.waited + 1 : 0;
    real.shown = real.shown || real.place || ++real.unshown > kUnshownWithin;
    if (!real.place) LetGoOfTheBody(&lease, item);
  }
}

// The hand KeepGrips has closed round something: a recording's open fingers would let go of it.
uint8_t ClosedHands(const Lease& lease) { return lease.grip.empty() ? uint8_t{0} : lease.grip_left ? uint8_t{kLeftHand} : uint8_t{kRightHand}; }

body_player::Moment PlayedMoment(const Lease::Real& real, const BodyMoment& moment) {
  body_player::Moment out;
  if (moment.span < 0) return out;
  const BodySpan& span = real.spans[static_cast<size_t>(moment.span)];
  out.file = film_movement::Get(span.use.file);
  out.track = span.use.track;
  out.seconds = moment.seconds;
  out.shares.of[kBodyLower] = moment.body;
  out.shares.of[kBodyUpper] = moment.upper;
  out.shares.of[kBodyFace] = moment.face;
  return out;
}

// Someone held where the recording had them, in the air perhaps, may go limp all the same: the game's physics have the body
// then, and it may not take the recording's pose. The game is asked to clear their tasks at once. Read from the handlers
// (1.0.2.1): IS_PED_RAGDOLL (game+0x4BD1410) is whether the state of the ped's physics is 6, and CLEAR_PED_TASKS_IMMEDIATELY
// (game+0x44BD5C0) comes to a routine that sets a 6 to 2 (0x2D8FFD0). CLEAR_PED_TASKS only asks each task to end, and one may
// refuse. Whether they are out of it is looked at some ticks later.
void HoldUp(Lease::Real* real, int item_id, const natives::Entity& ped) {
  constexpr int kLimpLines = 8;   // asks that are logged
  const LimpWatch::Step step = real->limp.Tick(game::Limp(ped));
  const bool said = real->limp.asks() <= kLimpLines;
  if (step.looked && said) {
    log::Line("movement: actor %d is %s %d ticks after its tasks were cleared", item_id, real->limp.limp() ? "still limp" : "not limp", LimpWatch::kLookAfter);
  }
  if (!step.ask) return;
  if (said) log::Line("movement: actor %d is limp %.2f s into its track: the game is asked to clear its tasks at once", item_id, real->now.seconds);
  natives::Call(kClearPedTasksAtOnce, natives::Args().E(ped).B(false).B(false));
}

// Those of DecideBodies: their pose is left for the game's threads, and they are put where the recording had them. After
// everyone else who moves people.
void KeepBodies() {
  static BodyReader reader;
  const int fps = std::max(1, g_doc->film().fps);
  g_bodies_late = false;
  film_movement::Tracks tracks;
  for (auto& [item_id, lease] : g_leases) {
    Lease::Real& real = lease.real;
    const int at_span = real.now.span >= 0 ? real.now.span : real.ahead.span;
    if (at_span < 0 && !real.kept) continue;
    const Item* item = ActorItem(item_id);
    const bool seat = !real.kept && real.spans[static_cast<size_t>(at_span)].walk < 0;
    actors::Actor actor;
    BodyBone own;
    if (!item || lease.ride != (seat ? Lease::Ride::In : Lease::Ride::None) || !actors::Find(lease.actor, &actor) || !actor.there) {
      LetGoOfTheBody(&lease, item);
      continue;
    }
    body_player::Moment now = real.kept ? KeptMoment(real, real.kept_now) : PlayedMoment(real, real.now);
    body_player::Moment ahead = real.kept ? KeptMoment(real, real.kept_ahead) : PlayedMoment(real, real.ahead);
    now.closed = ahead.closed = ClosedHands(lease);
    if (!body_player::Put(item_id, actor.ped, now, ahead, &own)) {
      real.rests = kBodyRests;
      if (lease.falls) ++real.falls_missed;
      LetGoOfTheBody(&lease, item);
      continue;
    }
    if (real.kept) {
      if (!std::exchange(real.held, true) && lease.perf.path.empty()) natives::Call(kClearPedTasksNow, natives::Args().E(actor.ped).B(true).B(false));
      HoldUp(&real, item_id, actor.ped);
      game::Freeze(actor.ped, true);
      g_bodies_held[lease.actor] = actor.ped;
      const float heading = 2 * std::atan2(own.turn[1], own.turn[3]);
      float is[3] = {}, faces = 0;
      const bool known = game::Where(actor.ped, is, &faces);
      const float off = known ? std::hypot(is[0] - own.place[0], is[1] - own.place[1], is[2] - own.place[2]) : kPutAnew;
      if (off > 5e-4f) game::Shift(actor.ped, own.place, off < kPutAnew);
      if (!Tilt(&real, actor.ped, 0, 0, heading) && (!known || std::fabs(std::remainder(faces - heading, 2 * kPi)) > 5e-4f)) {
        game::Face(actor.ped, heading);
      }
      lease.placed = true;
      lease.landing = lease.loose = false;
      lease.faces = NAN;
    } else if (real.place) {
      const BodySpan& span = real.spans[static_cast<size_t>(real.now.span)];
      const BodyTrack* track = tracks.Of(span.use);
      const std::vector<WalkBlock> blocks = BlocksByPlan(*item, *PlanNow(*item), fps, MeasuredGaits());
      WalkPoint feet{};
      float heading = 0;
      if (track && static_cast<size_t>(span.walk) < blocks.size() &&
          real.where.Of(*g_doc, *track, &reader, item->walks[static_cast<size_t>(span.walk)], blocks[static_cast<size_t>(span.walk)], span, own, &feet,
                        &heading)) {
        if (!std::exchange(real.held, true) && lease.perf.path.empty()) {
          // What it was told before would go on moving it.
          natives::Call(kClearPedTasksNow, natives::Args().E(actor.ped).B(true).B(false));
        }
        HoldUp(&real, item_id, actor.ped);
        game::Freeze(actor.ped, true);
        KeepApart(lease.actor, actor.ped, item->dies_at < 0 && !g_bodies_solid.load(std::memory_order_relaxed) &&
                                              (OfTheStreet(g_doc->shot(), *item) || LeavesItsSeat(*item, g_doc->scene_time(), fps)));
        g_bodies_held[lease.actor] = actor.ped;
        const float middle[3] = {feet[0], feet[1] + track->feet_below, feet[2]};
        float is[3] = {}, faces = 0;
        const bool known = game::Where(actor.ped, is, &faces);
        const float off = known ? std::hypot(is[0] - middle[0], is[1] - middle[1], is[2] - middle[2]) : kPutAnew;
        if (off > 5e-4f) game::Shift(actor.ped, middle, off < kPutAnew);
        float pitch = 0, roll = 0;
        TakeTilt(item->walks[static_cast<size_t>(span.walk)].take, real.now.seconds - span.use.from, &pitch, &roll);
        if (!Tilt(&real, actor.ped, pitch, roll, heading) && (!known || std::fabs(std::remainder(faces - heading, 2 * kPi)) > 5e-4f)) {
          game::Face(actor.ped, heading);
        }
        std::copy(feet.begin(), feet.end(), lease.mark);
        lease.heading = heading;
        lease.placed = true;
        lease.landing = lease.loose = false;
        lease.faces = NAN;
      }
    }
    // The second time through a video for its layers a world the person stood runs as it did the first time, when this one
    // was in the picture: what else moves with it is where it was. In a freeze of the shot nobody needed that.
    if (g_layer_follows && HiddenForLayer(item_id)) {
      if (g_world_stood && StoodByHand() && !g_held.holding() && PlayedMoment(real, real.now).any() &&
          std::fabs(real.posed_for - real.now.seconds) > kBodySame) {
        real.posed_for = real.now.seconds;
        RunTheWorldFor(kPerformancePoseSeconds, "a body stands as it was recorded");
      }
      continue;
    }
    // One out of the picture, for a still's layers or by the film, needs no new pose: a still's world stands for all its views.
    const double late = lease.visible ? body_player::Late(item_id) : 0;
    if (late <= kBodySame) {
      if (lease.visible && real.posed_for != real.now.seconds) {
        real.posed_for = real.now.seconds;
        real.posed_again = 0;
      }
      continue;
    }
    if (SeenByTheCamera(actor.position)) g_bodies_late = true;
    // While the world stands the game poses nobody: it runs a moment for a new pose. Not without end, should it leave
    // this one out.
    if (!g_world_stood || g_reveal_left > 0 || late <= (g_held.holding() ? kHeldBodyWithin : kBodySame)) continue;
    if (std::fabs(real.posed_for - real.now.seconds) > 1e-9) real.posed_again = 0;
    real.posed_for = real.now.seconds;
    if (real.posed_again++ < kPosedAgain) RunTheWorldFor(kPerformancePoseSeconds, "a body stands as it was recorded");
  }
  if (body_player::Tick()) RunTheWorldFor(kPerformancePoseSeconds, "a recorded body is given back");
}

// A video's picture waits a few ticks for the bodies in it; not once that did not help several times in a row.
bool PictureWaitsForBodies() {
  static int waited = 0, in_vain = 0;
  static bool said = false;
  if (!g_bodies_late) {
    waited = in_vain = 0;
    return false;
  }
  if (in_vain < kWaitedInVain && ++waited <= kBodyWaits) return true;
  if (waited > 0 && ++in_vain == kWaitedInVain && !std::exchange(said, true)) {
    log::Line("movement: the game does not pose the bodies between a video's pictures: none waits for them");
  }
  waited = 0;
  ++g_pictures_late;
  return false;
}

// Someone or something the film has here is still being made, or goes to be made anew (one who died or blew up in an
// earlier pass over the film): an export waits for them.
bool SomeoneToCome() {
  if (g_wreck_goes || std::any_of(g_makes.begin(), g_makes.end(), [](const Make& make) { return !make.ui; })) return true;
  const uint64_t film = g_doc->serial();   // those of the film before this one are still to go, and this one's come after
  if (std::any_of(g_parked.begin(), g_parked.end(), [film](const auto& one) { return one.second.vehicle == 0 || one.second.film != film; })) return true;
  if (std::any_of(g_leases.begin(), g_leases.end(), [film](const auto& one) { return one.second.film != film; })) return true;
  if (g_clips_late && GetTickCount64() - g_clips_late < kClipsWaitedFor) return true;
  if (scene_props::AnyToCome() || props::AnyToCome()) return true;
  if (film_movement::Loading()) return true;
  if (std::any_of(g_leases.begin(), g_leases.end(), [](const auto& one) { return one.second.real.waited > 0 && one.second.real.waited < kBodyComesWithin; })) return true;
  const auto& items = g_doc->shot().items;
  return std::any_of(items.begin(), items.end(), [](const Item& item) {
    if (item.kind != ItemKind::Actor || !item.marked || item.kit.empty()) return false;
    return g_leases.count(item.id) == 0 && PersonNow(item) == NotMade::kAsk;
  });
}

// How much of the open scene has come (core/scene_arrival.h). Who the game would not make, and a vehicle that has no clear
// place, are not waited for. With g_mutex held.
ArrivalNow SceneArrives() {
  ArrivalNow now;
  if (!g_doc) return now;
  now.can = true;
  now.calm = scenery::PlaceIsSolid() ? PlaceCalmFor() : 0.0;   // a film played before that has its blasts break nothing
  for (const Item& item : g_doc->shot().items) {
    if (item.kind == ItemKind::Actor && item.marked && !item.kit.empty()) {
      const auto lease = g_leases.find(item.id);
      if (lease == g_leases.end()) {
        now.people += PersonNow(item) != NotMade::kGivenUp;
        continue;
      }
      ++now.people;
      actors::Actor actor;
      const bool here = lease->second.corpse() || (actors::Find(lease->second.actor, &actor) && actor.there);
      now.people_here += here;
      now.people_dressed += here && (lease->second.corpse() || !StillDresses(item, lease->second, actor));
    } else if (item.kind == ItemKind::Vehicle && !item.hidden && CityVehicle(item.kit, nullptr, nullptr)) {
      const auto parked = g_parked.find(item.id);
      const bool here = parked != g_parked.end() && parked->second.vehicle != 0;
      if (!here && (g_vehicle_failed.count(item.id) != 0 || std::any_of(g_vehicle_waits.begin(), g_vehicle_waits.end(), [&](const VehicleWait& wait) { return wait.item == item.id; }))) continue;
      ++now.vehicles;
      now.vehicles_here += here;
    }
  }
  // The world's run for the picture's exposure is part of it: without it the scene came out burnt or dark and settled
  // before the person's eyes.
  now.more = SomeoneToCome() || vehicles::LooksToCome() || g_view_owes || g_place_owes || (g_world_stood && g_reveal_left > 0);
  MEMORYSTATUSEX memory{sizeof(MEMORYSTATUSEX)};
  now.short_of_memory = GlobalMemoryStatusEx(&memory) && memory.ullAvailPhys < (1ull << 30);
  return now;
}

// --- how far everything is from the film (`sync`, core/sync_watch.h) --------------------------------

SyncWatch g_sync;   // under g_mutex
// What the last tick left, while it is looked at: the film's moment (below 0 before the first), where it put the camera,
// and for how many ticks the film has stood there.
struct SyncLast {
  double scene = -1, time = 0;
  bool viewed = false;   // the film's camera has the view: where it belonged in the picture just made, its world as it was
  float view[3] = {}, view_angles[3] = {};
  int stood = 0;
  bool people = false;   // this tick's people are still to be looked at, once they are put
  SyncRow row;           // what their rows begin with
  // The vehicles of the last tick, their rows still to be given: one that was put on its drive in it was seen there.
  struct Vehicle {
    uint64_t id = 0, tick = 0;
    double scene = 0, film = 0;   // the moment it was put for, if it was
    SyncRow row;
  };
  std::vector<Vehicle> vehicles;
} g_sync_last;
constexpr int kSyncStands = 5;   // a film that stands is looked at for so many: nothing in it moves any more

// Someone the film has standing, walking or performing, against their plan at the scene's moment `scene`. Not one something
// else has: an act, a seat, a vehicle's roof, a climb, a performance played by hand.
void WatchPerson(int item_id, const Lease& lease, const Item& item, const actors::Actor& actor, SyncRow row, double scene) {
  if (!lease.act.empty() || lease.aiming() || lease.ride != Lease::Ride::None || lease.perched || lease.climbing ||
      !lease.perf_hand.empty()) return;
  float heading = 0;
  if (!game::Where(actor.ped, row.place, &heading)) return;
  const Stand stand = BodyAt(item, *PlanNow(item), scene, std::max(1, g_doc->film().fps), MeasuredGaits());
  constexpr float kInDegrees = 180.0f / kPi;
  row.kind = g_walk_follower.Walking(item_id) ? 'w' : 'p';
  row.heading = heading * kInDegrees;
  row.metres = std::hypot(row.place[0] - stand.position[0], row.place[2] - stand.position[2]);
  row.degrees = std::fabs(std::remainder(heading - stand.heading, 2 * kPi)) * kInDegrees;
  g_sync.Add(row);
}

void PoseOf(const natives::Entity& ped, SyncRow* row) {
  row->posed = bones::CameraPoint(ped, 3, row->points) && bones::CameraPoint(ped, 4, row->points + 3) &&
               bones::CameraPoint(ped, 5, row->points + 6);
}

void SyncTickEnds() {
  const double scene = g_doc->scene_time();
  // A played film's picture has its people where this tick put them.
  if (g_sync_last.people) {
    for (const auto& [item_id, lease] : g_leases) {
      const Item* item = ActorItem(item_id);
      actors::Actor actor;
      if (!item || !lease.placed || lease.dead || lease.put_away || !actors::Find(lease.actor, &actor) || !actor.there) continue;
      SyncRow row = g_sync_last.row;
      row.item = item_id;
      PoseOf(actor.ped, &row);
      WatchPerson(item_id, lease, *item, actor, row, scene);
    }
  }
  g_sync_last.people = false;
  g_sync_last.stood = FilmRuns() || scene != g_sync_last.scene ? 0 : g_sync_last.stood + 1;
  g_sync_last.scene = scene;
  g_sync_last.time = g_doc->time();
  const Item* camera = CameraInUse();
  FlyPose pose;
  float fov = 0;
  const int fps = std::max(1, g_doc->film().fps);
  g_sync_last.viewed = fly::Get().flying && camera && !travel::Get().going && !StillHolds() &&
                       (g_exporting.load(std::memory_order_acquire) || FliesThePath(*g_doc)) &&
                       SampleCameraLocked(g_doc->shot(), camera, g_sync_last.time, fps, &pose, &fov);
  if (!g_sync_last.viewed) return;
  pose = WithHandheld(pose, HandheldAt(camera->shake, camera->shake_pace, g_sync_last.time / fps, static_cast<uint32_t>(camera->id)));
  float* const angles = g_sync_last.view_angles;
  std::copy_n(pose.position, 3, g_sync_last.view);
  angles[0] = pose.yaw;
  angles[1] = pose.pitch;
  angles[2] = pose.roll;
  if (camera->camera_bone && !IsPlayerView(*camera) && (camera->rig == CameraRig::Watch || camera->rig == CameraRig::Eyes)) {
    FromTheBone(*camera, g_sync_last.view, angles);
  }
}

// How far a vehicle's row is from its drive at the scene's moment `scene`.
void AgainstItsDrive(SyncRow* row, const DriveTrack& track, double scene) {
  const VehiclePose should = TrackAt(track, scene);
  constexpr float kInDegrees = 180.0f / kPi;
  row->metres = std::hypot(row->place[0] - should.position[0], row->place[2] - should.position[2]);
  row->degrees = std::fabs(std::remainder(row->heading / kInDegrees - should.heading, 2 * kPi)) * kInDegrees;
}

// On the script thread, once the film has moved on and before anything is told or put: the game has made the step the film
// was moved on by, and everything should be where the film is now.
void WatchSync(bool picture) {
  const bool runs = FilmRuns();
  const std::shared_ptr<const DriveTracks> tracks = g_drive_bakery.Get(*g_doc, g_drive_world);
  for (SyncLast::Vehicle& last : g_sync_last.vehicles) {
    const vehicles::Driven driven = vehicles::DriveOf(last.id);
    const std::shared_ptr<const DriveTrack> track = TrackOf(*tracks, last.row.item);
    if (driven.put_tick == last.tick && track && !track->poses.empty()) {
      std::copy_n(driven.put, 3, last.row.place);
      last.row.heading = driven.put_heading * 180.0f / kPi;
      last.row.film = last.film;
      AgainstItsDrive(&last.row, *track, last.scene);
    }
    g_sync.Add(last.row);
  }
  g_sync_last.vehicles.clear();
  if (g_stride.warming || g_sync_last.scene < 0 || (!runs && g_sync_last.stood > kSyncStands)) return;
  const int fps = std::max(1, g_doc->film().fps);
  // Put somewhere else while it runs (a loop gone round, a click on the ruler), everything is still where it was.
  const bool follows = std::fabs(g_doc->time() - g_film_ran - g_sync_last.time) < 1e-3;
  const double scene = follows ? g_doc->scene_time() : g_sync_last.scene;
  constexpr float kInDegrees = 180.0f / kPi;
  SyncRow all;
  all.tick = g_ticks.load(std::memory_order_relaxed);
  all.film = follows ? g_doc->time() : g_sync_last.time;
  all.stands = !runs;
  all.step_ms = static_cast<float>(game_clock::Last().world * 1000.0);
  all.picture = picture;
  const auto apart = [](const auto& a, const auto& b) { return std::hypot(a[0] - b[0], a[2] - b[2]); };
  // What the game says it drew from is the last picture's: against where the film's camera belonged in that one.
  game::View seen;
  if (g_sync_last.viewed && game::RenderedView(&seen)) {
    const float* const told = g_sync_last.view;
    const float* const angles = g_sync_last.view_angles;
    SyncRow row = all;
    row.kind = 'k';
    row.film = g_sync_last.time;
    std::memcpy(row.place, seen.position, sizeof(row.place));
    row.heading = seen.yaw * kInDegrees;
    row.metres = std::hypot(apart(seen.position, told), seen.position[1] - told[1]);
    row.degrees = std::max({std::fabs(std::remainder(seen.yaw - angles[0], 2 * kPi)), std::fabs(seen.pitch - angles[1]),
                            std::fabs(std::remainder(seen.roll - angles[2], 2 * kPi))}) * kInDegrees;
    g_sync.Add(row);
  }
  for (const auto& [item_id, parked] : g_parked) {
    if (parked.vehicle == 0 || parked.wrecked || !parked.driving || !parked.present) continue;
    const std::shared_ptr<const DriveTrack> track = TrackOf(*tracks, item_id);
    vehicles::Vehicle vehicle;
    float turn[3] = {};
    SyncRow row = all;
    if (!track || track->poses.empty() || !vehicles::Find(parked.vehicle, &vehicle) || !vehicle.there ||
        !game::Origin(vehicle.entity, row.place) || !game::Turn(vehicle.entity, turn)) continue;
    row.item = item_id;
    row.kind = 'v';
    row.heading = turn[2] * kInDegrees;
    AgainstItsDrive(&row, *track, scene);
    // A video's picture has it where the last tick put it; a played film's where this one does.
    if (picture) g_sync.Add(row);
    else g_sync_last.vehicles.push_back({parked.vehicle, game_clock::Ticks(), g_doc->scene_time(), g_doc->time(), row});
  }
  g_sync_last.people = !picture;
  g_sync_last.row = all;
  for (auto& [item_id, lease] : g_leases) {
    const Item* item = ActorItem(item_id);
    actors::Actor actor;
    if (!item || !lease.placed || lease.dead || lease.put_away || !actors::Find(lease.actor, &actor) || !actor.there) continue;
    SyncRow row = all;
    float heading = 0;
    if (!game::Where(actor.ped, row.place, &heading)) continue;
    row.item = item_id;
    row.heading = heading * kInDegrees;
    PoseOf(actor.ped, &row);
    if (picture) WatchPerson(item_id, lease, *item, actor, row, scene);
    if (!lease.stand.path.empty() && lease.sex >= 0) {
      const StandingWay* way = StandingWayOf(*item, lease, actor.ped);
      const StandingMoment moment = way ? StandingAt(*way, item_id, scene / fps) : StandingMoment{};
      if (moment.clip && lease.stand.path == moment.clip->dict) {   // else it goes over into its next clip in this tick
        double off = std::fabs(TellPhaseAt(lease.stand, g_world_clock.ms(), static_cast<float>(moment.clip->seconds()), true) - moment.phase);
        off = std::min(off, 1.0 - off);
        SyncRow clip_row = row;
        clip_row.kind = 'c';
        clip_row.metres = 0;
        clip_row.clip_ms = static_cast<float>(off * moment.clip->seconds() * 1000.0);
        g_sync.Add(clip_row);
      }
    }
    const int at = ClipAt(item->clips, scene);
    const Clip* clip = at >= 0 ? &item->clips[static_cast<size_t>(at)] : nullptr;
    const GamePerformance* one = clip ? PerformanceOf(*item, clip->label) : nullptr;
    if (!one || one->seconds <= 0 || lease.perf.path != one->path || lease.perf.clip_start != clip->start) continue;
    const bool loops = RepeatPerformance(*one, *clip, fps);
    const double shown = TellPhaseAt(lease.perf, g_world_clock.ms(), one->seconds, loops);
    double off = std::fabs(shown - PerformancePhase(*clip, scene, fps, one->seconds, loops));
    if (loops) off = std::min(off, 1.0 - off);
    row.kind = 'c';
    row.metres = 0;
    row.clip_ms = static_cast<float>(off * one->seconds * 1000.0);
    g_sync.Add(row);
  }
}

// ---- An actor on its seat, and limbs that go through something (core/seat_fit.h) --------------------------------------

constexpr int kFitLinesATick = 24;
constexpr ULONGLONG kFitTakesMs = 14000;   // a scene told anew at a seat takes a few seconds to be in its pose
constexpr ULONGLONG kSceneFitTakesMs = 45000;   // one just chosen may be asked for again and again before the game plays it (kMostTells)
constexpr float kFitWithin = 0.015f;       // metres
void Say(std::string text, int level);

// A body once it has come to rest: the same, but for the breath, in a few looks after one another.
struct RestingBody {
  PosedBody body;
  int looks = 0;
  bool Look(const natives::Entity& ped, int enough) {
    PosedBody now;
    if (!poser::Stand(ped, &now)) {
      looks = 0;
      return false;
    }
    bool same = body.joints.size() == now.joints.size();
    for (size_t j = 0; same && j < now.joints.size() && j < static_cast<size_t>(PoseJointOf("l-thumb")); ++j) {
      const float *a = now.joints[j].at, *b = body.joints[j].at;
      same = now.joints[j].there == body.joints[j].there && std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) < 0.025f;
    }
    looks = same ? looks + 1 : 0;
    if (!same) body = std::move(now);
    return looks >= enough;
  }
};

// The game's lines, with the things they met kept for their names.
struct FitLines {
  LineBook book;
  std::map<uint64_t, natives::Entity> met;
  template <class Work>
  bool Turn(Work&& work) {
    return book.Turn(
        [this](const float from[3], const float to[3]) {
          natives::Entity thing;
          const RayHit hit = around::Line(from, to, &thing);
          if (hit.hit && thing.valid()) met[hit.entity] = thing;
          return hit;
        },
        kFitLinesATick, work);
  }
};

// Why an actor is not fitted, nor its limbs looked at, as its name goes on with it; empty when it can be.
std::string WhyNoFit(const Item& item, const Lease& lease) {
  if (lease.at_store || lease.put_away) return "is not on the set now";
  if (lease.dead) return "lies where it fell";
  if (lease.ride != Lease::Ride::None) return "is in a vehicle";
  if (lease.perched || item.perch != 0) return "is on a vehicle's spot, which places it";
  if (lease.climbing) return "climbs";
  if (lease.real.place) return "moves as it was recorded";
  if (!lease.act.empty()) return "is in an act with another actor";
  return {};
}

// Its mark says where it is: no walk or ride has taken it on from there.
bool StandsByItsMark(const Item& item) {
  const std::shared_ptr<const ActorPlan> plan = PlanNow(item);
  return item.walks.empty() && !(plan->restart.frame >= 0 && plan->restart.frame <= g_doc->playhead());
}

// The thing a line met, as a sentence has it; `map` for the level itself, which is not told apart.
std::string ThingName(const RayHit& hit, const std::map<uint64_t, natives::Entity>& met, const char* map) {
  const auto it = met.find(hit.entity);
  if (it == met.end() || !it->second.valid()) return map;
  const natives::Entity& thing = it->second;
  int item = scene_props::ItemOf(thing);
  for (const auto& [id, parked] : g_parked) {
    vehicles::Vehicle vehicle;
    if (hit.vehicle && vehicles::Find(parked.vehicle, &vehicle) && vehicle.entity.a == thing.a && vehicle.entity.b == thing.b) item = id;
  }
  for (const Item& one : g_doc->shot().items) {
    if (one.id == item) return one.name;
  }
  if (hit.vehicle) return "the vehicle";
  const uint64_t model = game::ModelOf(thing);
  for (const PropModel& prop : scene_props::Offered()->props) {
    if (ModelKey(prop.model) != model) continue;
    std::string title = prop.title;
    while (!title.empty() && (std::isdigit(static_cast<unsigned char>(title.back())) || title.back() == ' ')) title.pop_back();
    if (title.empty()) break;
    title[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(title[0])));
    return "the " + title;
  }
  return "the object";
}

std::string LowerFirst(std::string text) {
  if (!text.empty()) text[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[0])));
  return text;
}

// What a limb goes into.
std::string ThingName(const LimbIn& limb, const std::map<uint64_t, natives::Entity>& met) {
  const bool stands = std::string_view(limb.name).find("foot") != std::string_view::npos && limb.into.normal[1] > 0.64f;
  return ThingName(limb.into, met, stands ? "the ground" : "the scenery");
}

// A prop of the film within `beside` of the hips that no line can meet, by its name; empty for none. `free`: how far down from
// the hips nothing was met.
std::string PropWithoutCollision(const PosedBody& body, const std::map<uint64_t, natives::Entity>& met, float beside = 0.2f, float free = 2) {
  const float* hips = body.joints.front().at;
  const float down[3] = {0, -1, 0};
  for (const Item& item : g_doc->shot().items) {
    PropBox box;
    if (item.kind != ItemKind::Prop || item.hidden || !scene_props::BoxOf(ModelKey(item.kit), &box)) continue;
    const float away = PropHit(box, item.position, item.heading, item.tilt, hips, down, beside);
    if (away < 0 || away > std::min(1.0f, free - 0.05f)) continue;
    if (std::none_of(met.begin(), met.end(), [&](const auto& one) { return scene_props::ItemOf(one.second) == item.id; })) return item.name;
  }
  return {};
}

struct FitJob {
  uint64_t id = 0;
  int item = 0;
  std::string limb;          // the one to bring out; empty: the whole actor
  uint64_t step = 0;         // the undo step it is part of; 0 until it has made its own
  uint64_t newest = 0;       // the newest one as it was asked for: with another the actor may have been moved by hand
  bool quiet = false;        // part of something else that says what it did
  ULONGLONG began = 0, since = 0;   // GetTickCount64 when it was asked for, and when it last changed the film
  uint64_t film = 0;         // the document's serial,
  int clip = -1;             // and the clip at the playhead: with another there the body is not the one it was asked for
  RestingBody rest;
  PosedBody seen;            // the body that lines are being asked for, while `looking`
  FitLines lines;
  bool looking = false;
  BodyFit fit;
  std::string thing;
  bool put = false;          // the film has it: the game's body is looked at again
  uint64_t revision = 0;     // the film's then, and as the lines were begun
  double time = 0;
  int mended = 0;
  float mend[3] = {};        // what the mark was last moved by for it
};
std::optional<FitJob> g_fit;
struct FitSaid {
  uint64_t id = 0;
  std::string text;
  bool good = false;
} g_fit_said;
uint64_t g_fits = 0;

uint64_t BeginFit(int item, const std::string& limb, uint64_t step) {
  FitJob job;
  job.id = ++g_fits;
  job.item = item;
  job.limb = limb;
  job.step = step;
  job.newest = g_doc->last_step();
  job.film = g_doc->serial();
  if (const Item* actor = ActorItem(item)) job.clip = ClipAt(actor->clips, g_doc->scene_time());
  job.quiet = step != 0;
  job.began = job.since = GetTickCount64();
  g_fit = std::move(job);
  return g_fits;
}

// What an actor's pose was before it was fitted, and what it is since: another scene in the place of the one it was fitted
// in begins with the first (DirectorUi::FitScene).
struct FittedPose {
  uint64_t film = 0;
  std::vector<PoseTrack> before, after;
};
std::map<int, FittedPose> g_fitted_poses;

void NoteFittedPose(std::vector<PoseTrack> before, const Item& item) {
  if (item.pose == before) return;
  FittedPose& known = g_fitted_poses[item.id];
  if (known.film != g_doc->serial() || known.after != before) known.before = std::move(before);
  known.film = g_doc->serial();
  known.after = item.pose;
}

bool PoseBeforeFitLocked(int item_id, std::vector<PoseTrack>* pose) {
  const Item* item = ActorItem(item_id);
  const auto known = g_fitted_poses.find(item_id);
  if (!item || known == g_fitted_poses.end() || known->second.film != g_doc->serial() || known->second.after != item->pose) return false;
  *pose = known->second.before;
  return true;
}

// The item changed for the fit: in the step it belongs to while that is the newest, or in one of its own.
Item* EditForFit(FitJob* job, const Item& item) {
  Item* edit = job->step ? g_doc->EditInStep(job->step, item.id) : nullptr;
  if (!edit) {
    edit = g_doc->EditItem(item.id, item.name + ": " + (job->limb.empty() ? "fitted to what is there" : LowerFirst(job->limb) + " brought out"));
    g_doc->EndGesture();
    job->step = g_doc->last_step();
  }
  return edit;
}

void PutTheFit(FitJob* job, const Item& item, const Lease& lease, const natives::Entity& ped) {
  // A scene at a seat is played over its mark, or on it: the seat it is told at is what goes with the body.
  const float* at = lease.scene_seated ? lease.scene_place : item.marked ? item.position : lease.mark;
  const float mark[3] = {at[0], at[1], at[2]}, heading = item.faced ? item.heading : lease.heading / 0.0174532925f;
  const uint32_t seated = lease.scene_seated ? lease.scene_told : 0;
  Item* edit = EditForFit(job, item);
  if (!edit) return;
  const float was = edit->position[1];
  std::vector<PoseTrack> before = edit->pose;
  PutFit(job->fit, g_doc->scene_frame(), g_doc->shot().length, mark, heading, edit);
  NoteFittedPose(std::move(before), *edit);
  if (seated && edit->position[1] != was && !MarkOnTheSeat(edit->position, (heading + job->fit.turn) * 0.0174532925f, ped)) {
    edit->position[1] -= SceneSeatHeight(scenes::NameOf(seated));
  }
}

// The game put the body off from where the fit has it by `off`: ground under a mark draws it down, or a seat's own height
// lifts it. The mark makes up for it, and where that changes nothing the hips are moved by hand.
void MendTheFit(FitJob* job, const Item& item, const float off[3]) {
  const float was = std::hypot(job->mend[0], job->mend[1], job->mend[2]);
  const bool by_mark = job->mended == 0 || (job->mended == 1 && std::hypot(off[0], off[1], off[2]) < was / 2);
  Item* edit = EditForFit(job, item);
  if (!edit) return;
  if (by_mark) {
    for (int i = 0; i < 3; ++i) edit->position[i] -= job->mend[i] = off[i];
  } else {
    for (int i = 0; i < 3; ++i) edit->position[i] += job->mend[i];
    float by[3];
    const float back[3] = {-job->mend[0], -job->mend[1], -job->mend[2]};
    Turned(Back(job->seen.root), back, by);
    JointTurn hips;
    hips.joint = "hips";
    if (const PoseTrack* track = TrackOf(*edit, hips.joint)) PoseAt(*track, g_doc->scene_time(), hips.turn, hips.move);
    for (int i = 0; i < 3; ++i) hips.move[i] += by[i];
    std::vector<PoseTrack> before = edit->pose;
    BendAt(edit, g_doc->scene_frame(), g_doc->shot().length, {hips});
    NoteFittedPose(std::move(before), *edit);
  }
  ++job->mended;
}

// The middle between the joints of the hip.
void HipsOf(const PosedBody& body, float out[3]) {
  static const size_t left = static_cast<size_t>(PoseJointOf("l-thigh")), right = static_cast<size_t>(PoseJointOf("r-thigh"));
  for (int i = 0; i < 3; ++i) out[i] = (body.joints[left].at[i] + body.joints[right].at[i]) / 2;
}

// An actor asked to be fitted: once its body has come to rest the fit is worked out, a few lines a tick, and put into the
// film; the body is looked at again in the game, and what it is off by made up for.
void KeepFit() {
  if (!g_fit) return;
  FitJob& job = *g_fit;
  const Item* item = ActorItem(job.item);
  const auto lease = g_leases.find(job.item);
  actors::Actor actor;
  const auto over = [&](const std::string& text, bool good) {
    g_fit_said = {job.id, text, good};
    g_fit.reset();
  };
  if (job.film != g_doc->serial()) return over("Another film was opened meanwhile", false);   // its actors are others
  const auto say = [&](const std::string& text, bool good) {
    const std::string whole = (item ? item->name : "The actor") + " " + text;
    log::Line("fit: actor %d: %s", job.item, whole.c_str());
    if (!job.quiet) Say(whole + ".", good ? 1 : 2);
    over(whole, good);
  };
  if (!item) return say("is gone", false);
  const bool changed = g_doc->revision() != job.revision || g_doc->scene_time() != job.time;
  const bool taken = g_exporting.load() || StillHolds() || g_taking;   // the film stays as it was when that was asked for
  // Changed by hand since, or played: it stays as it is.
  if (job.put && (changed || FilmRuns() || taken)) return over(item->name + " is fitted", true);
  if (!job.put && g_doc->last_step() != job.newest) return say("is not fitted: the film was changed meanwhile", false);
  if (taken) return say("is not fitted while a picture, a video or a take is made", false);
  if (FilmRuns()) return say("is fitted only while the film stands", false);
  if (!job.put && ClipAt(item->clips, g_doc->scene_time()) != job.clip) return say("is not fitted: the playhead was moved", false);
  const ULONGLONG now = GetTickCount64();
  const bool late = job.quiet ? now - job.since > kSceneFitTakesMs : now - job.began > kFitTakesMs;
  if (lease == g_leases.end() || !actors::Find(lease->second.actor, &actor) || !actor.there) {
    if (late) say("is not in the game yet", false);
    return;
  }
  const Lease& kept = lease->second;
  if (const std::string why = WhyNoFit(*item, kept); !why.empty()) return say(why, false);
  if (job.looking && changed) {   // moved while the lines were asked: from the beginning
    job.looking = false;
    job.lines = {};
    job.rest = {};
  }
  // What it was told last has to be in its pose, and the world to stand again.
  const bool at_seat = !kept.scene_seated || (std::equal(kept.mark, kept.mark + 3, kept.scene_mark) && kept.heading == kept.scene_heading);
  const bool told = kept.scene_film == 0 || kept.scene_refused == kept.scene_film ||
                    (kept.scene_told == kept.scene_film && kept.scene_start.settled && at_seat);
  if (job.quiet && !job.put && kept.scene_film != 0 && kept.scene_refused == kept.scene_film) return say("is not fitted: the game does not play that scene here", false);
  if (!job.looking) {
    const bool rests = job.rest.Look(actor.ped, 10);
    if (!rests || !told || g_reveal_left > 0 || now - job.since < 500) {
      if (late && job.put) return over(item->name + " is fitted", true);
      if (late) say("does not come to rest: try it again in a moment", false);
      return;
    }
    job.seen = job.rest.body;   // asked for as it is now, however long the lines take
  }
  const bool whole = StandsByItsMark(*item);
  if (!job.put) {
    if (job.limb.empty() && !whole) return say("stands where its walk or ride leaves it: its mark does not move it", false);
    if (!job.looking) {
      job.looking = true;
      job.revision = g_doc->revision();
      job.time = g_doc->scene_time();
    }
    const PosedBody& body = job.seen;
    BodyFit fit;
    const bool may_turn = item->aim_target == 0 && !item->aim_has_point;
    const bool done = job.lines.Turn([&](const RayFn& ray) {
      if (job.limb.empty()) {
        fit = FitToSeat(body, item->pose, g_doc->scene_time(), may_turn, ray);
        return;
      }
      LimbIn limb;
      limb.name = job.limb.c_str();
      for (const LimbIn& one : LimbsThrough(body, ray)) {
        if (job.limb == one.name) limb.joint = one.joint;
      }
      fit = BringOut(body, item->pose, g_doc->scene_time(), limb, whole, ray);
    });
    if (!done) return;
    job.looking = false;
    if (fit.kind == FitKind::None) {
      if (const std::string prop = job.limb.empty() ? PropWithoutCollision(body, job.lines.met) : std::string(); !prop.empty())
        return say("is not fitted: " + prop + " has no collision, so nothing can be found there", false);
      return say("is not fitted: " + LowerFirst(fit.why), false);
    }
    if (std::hypot(fit.move[0], fit.move[1], fit.move[2]) < 0.01f && fit.turn == 0 && fit.joints.empty()) return say("is as it should be already", true);
    job.fit = std::move(fit);
    job.thing = ThingName(job.fit.on, job.lines.met, job.fit.kind == FitKind::Seat ? "the ledge" : job.fit.kind == FitKind::Rest ? "the ground" : job.fit.kind == FitKind::Lean ? "the wall" : "the scenery");
    PutTheFit(&job, *item, kept, actor.ped);
    log::Line("fit: actor %d: onto %s, moved %.3f %.3f %.3f, turned %.1f, %zu joints bent%s", job.item, job.thing.c_str(), job.fit.move[0],
              job.fit.move[1], job.fit.move[2], job.fit.turn, job.fit.joints.size(), job.fit.floor ? ", a foot on the floor" : "");
    job.put = true;
  } else {
    float is[3], wanted[3], off[3];
    HipsOf(job.seen, is);
    HipsOf(job.fit.body, wanted);
    for (int i = 0; i < 3; ++i) off[i] = is[i] - wanted[i];
    const float away = std::hypot(off[0], off[1], off[2]);
    if (!job.looking && job.fit.kind != FitKind::Limb && away > kFitWithin && away < 0.9f && job.mended < 2) {
      log::Line("fit: actor %d: the game has it off by %.3f %.3f %.3f", job.item, off[0], off[1], off[2]);
      MendTheFit(&job, *item, off);
    } else {
      if (!job.looking) job.lines.book.Clear();
      job.looking = true;
      std::vector<LimbIn> left;
      if (!job.lines.Turn([&](const RayFn& ray) { left = LimbsThrough(job.seen, ray); })) return;
      std::string text;
      switch (job.fit.kind) {
        case FitKind::Seat: text = "sits on " + job.thing; break;
        case FitKind::Rest: text = "rests on " + job.thing; break;
        case FitKind::Lean: text = "leans on " + job.thing; break;
        default: text = "has the " + LowerFirst(job.limb) + " free of " + job.thing; break;
      }
      const auto parked = std::find_if(g_doc->shot().items.begin(), g_doc->shot().items.end(), [&](const Item& one) {
        return one.kind == ItemKind::Vehicle && one.name == job.thing && !one.drives.empty();
      });
      if (!kept.pose_refused.empty() && !job.fit.joints.empty()) {
        text += ", but its legs cannot be bent: " + kept.pose_refused;
      } else if (!left.empty()) {
        text += ", but its " + LowerFirst(left.front().name) + " goes into " + ThingName(left.front(), job.lines.met);
      } else if (parked != g_doc->shot().items.end()) {
        text += ", which drives off without it";
      }
      return say(text, left.empty() && (kept.pose_refused.empty() || job.fit.joints.empty()));
    }
  }
  job.revision = g_doc->revision();
  job.time = g_doc->scene_time();
  job.since = GetTickCount64();
  job.rest = {};
}

// The picked actor's limbs, looked at while the editor asks and the film stands.
struct LimbWatch {
  int item = 0;
  DWORD asked = 0;
  uint32_t ticks = 0;
  uint64_t film = 0;         // the document's serial
  RestingBody rest;
  PosedBody seen;            // the body as it was looked at last, or is
  FitLines lines;
  bool looking = false;
  uint64_t revision = 0;     // the film's as it was looked at
  ULONGLONG looked = 0;      // when; 0 for not yet
  bool again = false;        // looked at again with nothing of the film changed
  std::vector<LimbIn> limbs;
  ui::LimbNotice notice;
} g_limb_watch;
constexpr ULONGLONG kLimbsAgainMs = 3000;   // what stands around may have moved

// What would put it right: the fit to its seat for one that sits in it, or the worst limb alone.
void RemedyFor(const PosedBody& body, const Item& item, bool whole, const std::vector<LimbIn>& limbs, const RayFn& ray, ui::LimbNotice* notice) {
  const double frame = g_doc->scene_time();
  const auto any = [&](std::initializer_list<const char*> names) {
    return std::any_of(limbs.begin(), limbs.end(), [&](const LimbIn& limb) {
      return std::any_of(names.begin(), names.end(), [&](const char* name) { return std::string_view(limb.name).find(name) != std::string_view::npos; });
    });
  };
  if (whole && any({"Body", "Head", "thigh", "shin", "foot"})) {
    const BodyFit fit = FitToSeat(body, item.pose, frame, item.aim_target == 0 && !item.aim_has_point, ray);
    const bool leans = fit.kind == FitKind::Lean;
    if (fit.kind != FitKind::None && std::hypot(fit.move[0], fit.move[1], fit.move[2]) < 0.8f && (!leans || any({"Body", "Head"})) &&
        LimbsThrough(fit.body, ray).size() < limbs.size()) {
      notice->button = leans ? "Fit to the wall" : "Fit to the seat";
      return;
    }
  }
  if (BringOut(body, item.pose, frame, limbs.front(), whole, ray).kind == FitKind::None) return;
  notice->button = "Bring it out";
  notice->limb = limbs.front().name;
}

void KeepLimbWatch() {
  LimbWatch& watch = g_limb_watch;
  if (watch.item == 0) return;
  const Item* item = ActorItem(watch.item);
  const auto lease = g_leases.find(watch.item);
  actors::Actor actor;
  if (GetTickCount() - watch.asked >= kJointsAsked || g_fit || !item || FilmRuns() || Scrubbing() || lease == g_leases.end() ||
      !actors::Find(lease->second.actor, &actor) || !actor.there || !WhyNoFit(*item, lease->second).empty()) {
    watch = {};
    return;
  }
  if (!watch.looking) {
    if (++watch.ticks % 4 != 0) return;
    const bool rests = watch.rest.Look(actor.ped, 4);
    if (watch.looked && !watch.rest.body.joints.empty()) {
      // Put elsewhere, or never at rest for long: what was seen is over. An arm that moves with the clip ends it not, or what
      // is said of the actor would come and go with every breath.
      float is[3], was[3];
      HipsOf(watch.rest.body, is);
      HipsOf(watch.seen, was);
      if (std::hypot(is[0] - was[0], is[1] - was[1], is[2] - was[2]) > 0.05f || GetTickCount64() - watch.looked > 3 * kLimbsAgainMs) {
        watch.notice = {};
        watch.looked = 0;
      }
    }
    if (!rests || (watch.looked && watch.revision == g_doc->revision() && GetTickCount64() - watch.looked < kLimbsAgainMs)) return;
    watch.looking = true;
    watch.again = watch.looked && watch.revision == g_doc->revision();
    watch.lines = {};
    watch.seen = watch.rest.body;
    watch.revision = g_doc->revision();
  }
  std::vector<LimbIn> limbs;
  ui::LimbNotice notice;
  const PosedBody& body = watch.seen;
  const bool whole = StandsByItsMark(*item);
  bool same = false;   // as it was: what puts it right, most of the lines, is known
  const bool done = watch.lines.Turn([&](const RayFn& ray) {
    notice = {};
    limbs = LimbsThrough(body, ray);
    same = watch.again && std::equal(limbs.begin(), limbs.end(), watch.limbs.begin(), watch.limbs.end(), [](const LimbIn& a, const LimbIn& b) {
             return std::string_view(a.name) == b.name && a.into.entity == b.into.entity;
           });
    if (!limbs.empty() && !same) RemedyFor(body, *item, whole, limbs, ray, &notice);
  });
  if (!done) return;
  watch.looking = false;
  watch.looked = GetTickCount64();
  if (same) return;
  watch.limbs = limbs;
  if (!limbs.empty()) notice.text = LimbsSaid(limbs, ThingName(limbs.front(), watch.lines.met));
  if (notice.text != watch.notice.text) log::Pass("limbs: actor %d: %s", watch.item, notice.text.empty() ? "all free" : notice.text.c_str());
  watch.notice = std::move(notice);
}

ui::LimbNotice LimbsInLocked(int item) {
  LimbWatch& watch = g_limb_watch;
  if (watch.item != item || watch.film != g_doc->serial()) watch = {};
  watch.item = item;
  watch.film = g_doc->serial();
  watch.asked = GetTickCount();
  return watch.notice;
}

bool CanFitLocked(int item_id, std::string* why) {
  const Item* item = ActorItem(item_id);
  const auto lease = g_leases.find(item_id);
  if (!item || lease == g_leases.end()) return false;
  *why = WhyNoFit(*item, lease->second);
  if (why->empty() && !StandsByItsMark(*item)) *why = "stands where its walk or ride leaves it";
  return why->empty();
}

void ForcePose(const FlyPose& pose, float fov);
std::set<int> CutOutNow(const LayerChoice& layers);
void ForcePart(const LensView& whole, const FlyPose& pose, float fov);

// Of the script thread's alone, for a tick that cannot have the film: whether it ran in the last one that had it (not
// made into a video, whose pictures have their own order), and the ticks left out since.
bool g_film_goes = false;
int g_left_out = 0;

// Longer than the editor's frame has the film's lock (0.5 ms, seen), shorter than the game's own frames are uneven by.
constexpr std::chrono::microseconds kFilmLockWait{2000};

void Tick(float seconds) {
  g_ticks.fetch_add(1, std::memory_order_relaxed);
  LookAtLoading();
  travel::Step();   // a trip to a place has its own lock: it goes on while the editor holds the film's
  hunt::KeepAway();
  if (g_exporting.load(std::memory_order_acquire) || StillHolds()) {
    std::lock_guard<std::mutex> force(g_force_mutex);
    if (g_forced.on) fly::Place(g_forced.position, g_forced.angles, g_forced.fov);
  }
  const int64_t asked = overlay::Now();
  std::unique_lock<std::mutex> lock = LockWithin(g_mutex, kFilmLockWait);
  overlay::Took(overlay::Cost::TickWait, asked);
  if (!lock.owns_lock()) {
    // What passes is not lost: the next tick that has the film takes it too (g_since).
    g_ticks_skipped.fetch_add(1, std::memory_order_relaxed);
    overlay::TickSkipped();
    // One tick left out, everyone goes on as they were told. From the second on the world waits for the film: nobody is
    // steered along it, and one that was paused meanwhile would run on.
    if (g_film_goes && ++g_left_out == 2) game::TimeScale(0.0f);
    return;
  }
  g_left_out = 0;
  const TickSeconds passed = g_since.Take(game_clock::Total());
  {
    static uint64_t seen = game_clock::MissedFrames().without_scripts;
    const uint64_t now = game_clock::MissedFrames().without_scripts;
    g_frames_alone = static_cast<unsigned>(std::min<uint64_t>(now - seen, 60));
    seen = now;
  }
  // Each part's time is counted (`tick parts`, the latency pass of 2026-12-18).
  const auto timed = [](const char* name, auto&& part) {
    script_tick::Timed timer(name);
    part();
  };
  if (g_doc) timed("director: the film's scene held", [] { HoldForTheFilmsScene(); });
  if (GetTickCount64() < g_stream_until && !travel::Get().going) game::LoadCollisionAt(g_stream_focus);
  else if (!travel::Get().going) AskForTheNextPlace();
  timed("director: the city's people", [] { population::Step(static_cast<double>(GetTickCount64()) / 1000.0); });
  if (!g_doc) {
    g_film_pace.Tell(0, 1);
    return;
  }
  if (StillHolds() && g_doc->playing()) g_doc->TogglePlay();   // the still is of the moment it was asked for
  if (g_exporting.load() && g_doc->playing()) g_doc->Stop();   // a video's frames alone move the film
  // A video's film goes on to its next picture once the game has made the step there, as if it were played.
  double video_ran = 0;
  bool video_there = false, video_picture = false;
  g_step.coming = g_step.stands = false;
  if (!g_step.on || g_reveal_left <= 0) g_sky_settles = false;
  if (g_step.on) {
    const StepOrder::Now now = g_step.order.Tick(game_clock::Total().world, g_reveal_left > 0 || g_stride.warming);
    video_picture = g_step.put && now != StepOrder::Now::Make;
    g_step.put = now == StepOrder::Now::Stand;
    g_step.coming = now == StepOrder::Now::Tell;
    video_there = now == StepOrder::Now::Stand;
    if (now == StepOrder::Now::Make) {
      video_ran = std::max(0.0, g_step.to - g_doc->time());
      float was = 0, comes = 0;
      const std::vector<LookKey>& hours = g_doc->shot().hour_keys;
      if (SampleHour(hours, g_doc->hour_time(), &was) && SampleHour(hours, g_step.to, &comes)) {
        g_sky_settles = HoursApart(was, comes) > HourSettle::kFarInAVideo && !StoodByHand();
      }
      g_doc->SetTime(g_step.to);   // the editor's playhead shows how far it is
      if (g_layer_follows && g_layer_hides.load(std::memory_order_acquire)) g_layer_hidden = CutOutNow(*g_layer_follows);
      Apply(false);
      if (g_step.part) ForcePart({g_step.whole, g_step.whole_fov}, g_step.pose, g_step.fov);
      else ForcePose(g_step.pose, g_step.fov);
      const float angles[3] = {g_step.pose.yaw, g_step.pose.pitch, g_step.pose.roll};
      fly::Place(g_step.pose.position, angles, g_step.fov);
    }
    g_step.stands = !g_step.coming;
  }
  walker::BetweenSteps(g_step.on && g_step.stands && !g_stride.warming);
  if (g_sound_pass.on) {
    const int fps = std::max(1, g_doc->film().fps);
    const double total = game_clock::Total().frame;
    if (!g_sound_pass.began) g_sound_pass.base = total;   // the world is told to run at the end of this tick
    g_sound_pass.began = true;
    const double at = std::min(g_sound_pass.last, g_sound_pass.first + (total - g_sound_pass.base) * fps);
    video_ran = std::max(0.0, at - g_doc->time());
    g_doc->SetTime(at);
    Apply(false);
    FlyPose pose;
    float fov = 0;
    if (g_sound_pass.view && g_sound_pass.view(at, &pose, &fov)) {
      ForcePose(pose, fov);
      const float angles[3] = {pose.yaw, pose.pitch, pose.roll};
      fly::Place(pose.position, angles, fov);
    }
    g_sound_pass.way.Add(SteadySeconds(), at);
    if (at >= g_sound_pass.last) g_sound_over.store(true, std::memory_order_release);
  }
  g_doc->KeepClipsToTheEnd();   // a scene lasting to the end grows with the film, the editor up or not
  const auto holds = [](bool plays, double ran) {
    // One that runs into a freeze of its shot is held where that begins: everyone stopped there, stood on their marks,
    // and set off anew after it. `ran`: how far it ran on, in frames.
    const bool freeze = g_sky_settles || g_doc->shot().FrozenAt(g_doc->time());
    return g_held.Holds(plays, g_doc->scene_time(), g_doc->paused() || g_doc->frozen() || freeze, g_doc->serial(),
                        freeze && FilmRuns() && !StoodByHand() ? ran : 0);
  };
  // The film moves on by what its world moves, at the rates both were told a tick ago (core/game_timer.h FilmTold).
  const double film_seconds = g_film_pace.world() > 0 ? g_film_pace.Film(passed) : g_doc->ToThaw(g_film_pace.Film(passed));
  const bool was_held = g_held.holding();
  g_film_ran = 0;
  // Paused since the last tick, and not moved: the game has made the step it was told before that, and the film goes with it.
  if (g_played_to >= 0 && g_doc->paused() && g_doc->time() == g_played_to) {
    const int playhead = g_doc->playhead();
    g_doc->RunOn(film_seconds);
    g_held.RanOn(g_doc->scene_time());
    // What was asked for with the pause (a performance tried by hand) was asked for here too, not left behind by a seek.
    for (auto& [id, lease] : g_leases) {
      if (lease.preview_frame == playhead) lease.preview_frame = g_doc->playhead();
    }
    g_film_ran = std::max(0.0, g_doc->time() - g_played_to);
  }
  const bool played = GamePlays();
  // A video that opens in such a freeze holds those who found their stride for it.
  if (g_exporting.load() && FilmRuns() && g_stride.ready && !StoodByHand() && g_doc->shot().FrozenAt(g_doc->time()))
    g_held.Played(g_doc->scene_time(), g_doc->serial());
  // A video's frames are put between two ticks and only go on, so however far they went they ran.
  const bool held = holds(played, g_exporting.load() ? 1e9 : 0);
  // Read first: while these last PrepareStride looks for nobody, so the tick they end in must not say that nobody comes.
  const bool moves = Scrubbing() || GetTickCount64() < g_stream_world_until;
  PrepareStride(passed);
  walker::Hold(held || g_stride.ready);
  walker::Pose(g_stride.warming);
  if (g_ui) g_ui->SamplePhoneTake();
  const double before = g_doc->time();
  g_film_went_round = g_film_followed_round = g_film_ended = false;
  if (g_doc->playing() && !g_stride.warming && !g_stride.ready) {
    g_doc->AdvanceFilm(film_seconds);
    g_film_ran = std::max(0.0, g_doc->time() - before);
    g_film_went_round = g_doc->time() < before;
    g_film_followed_round = g_film_went_round && std::fabs(before - g_film_was) < 1e-3;
    g_film_ended = !g_doc->playing();
  }
  if (g_step.on || g_sound_pass.on) g_film_ran = video_ran;
  if (GamePlays()) {
    g_held.Played(g_doc->scene_time(), g_doc->serial());
    if (held) walker::Hold(g_stride.ready);   // out of a freeze in this tick: the world is told to run, and they to go
  } else if (played && holds(false, g_doc->time() - before + 1e-6)) {
    walker::Hold(true);   // at its end, or run into a freeze of its shot
  }
  g_film_follows = std::fabs(g_doc->time() - g_film_ran - g_film_was) < 1e-3;
  g_film_was = g_doc->time();
  // After the film has moved: one that has come to its end or to a freeze stands its world in the same tick.
  timed("director: world", [&] { KeepWorld(passed); });
  fly::GoesWithTheFilm(g_doc->playing());
  g_played_to = g_doc->playing() ? g_doc->time() : -1;
  if (g_sync.on()) timed("director: how far off everything is", [&] { WatchSync(video_picture); });
  film_movement::Follow(*g_doc);
  timed("director: recorded bodies", [] {
    DecideBodies();
    DecideWhoLies();
  });
  // Held, the film's people stay as the game has them: nobody is walked, seated, put out or stopped.
  if (g_held.holding() && ++g_seat_ticks % 10 == 0) KeepTheStreetOffItsSeats();
  if (!g_held.holding()) {
    const bool ended = played && !FilmRuns() && g_film_ran > 0;   // the film came to its end in this tick
    timed("director: seats", [] { KeepSeats(); });
    timed("director: climbs", [] { KeepClimbs(); });
    timed("director: walks", [&] {
      if (ended) PutTheLastOfTheWay();
      KeepWalks();
      LandThem();
    });
  } else if (!was_held && g_film_ran > 0) {
    timed("director: walks", [] { PutTheLastOfTheWay(); });
  }
  timed("director: perches", [] { KeepPerches(); });
  timed("director: guns", [] { KeepGuns(); });
  timed("director: view at rest", [&] { KeepViewRest(passed.real); });
  timed("director: aims", [] { KeepAims(); });
  timed("director: performances", [] { KeepPerformances(); });
  timed("director: store", [] { KeepStore(); });
  timed("director: cast", [] { KeepCast(); });
  timed("director: outfits", [] { KeepOutfits(); });
  timed("director: wardrobe", [] { KeepWardrobe(); });
  timed("director: acts", [] { KeepActs(); });
  timed("director: scenes", [] { KeepScenes(); });
  timed("director: arms", [] { KeepArms(); });
  timed("director: standing", [] { KeepStanding(); });
  timed("director: faces", [] { KeepFaces(); });
  timed("director: recorded bodies", [] { KeepBodies(); });
  timed("director: poses", [] { KeepPoses(); });
  timed("director: grips", [] { KeepGrips(); });
  // After every Ready of the performances, the standings and the grips: a dictionary someone still plays is never let go
  // here, however long the director's tick stood (the camera off, a recording).
  performances::Tidy();
  g_clips_late = !g_clip_missing ? 0 : g_clips_late ? g_clips_late : GetTickCount64();
  g_clip_missing = false;
  timed("director: props", [] { KeepProps(); });
  timed("director: the scene's props", [] { KeepSceneProps(); });
  timed("director: a fit to a seat", [] { KeepFit(); });
  timed("director: limbs through things", [] { KeepLimbWatch(); });
  timed("director: vehicles", [] { KeepVehicles(); });
  timed("director: shops", [] { KeepShops(); });
  if (!g_step.on) timed("director: wrecks", [] { KeepWrecks(); });
  timed("director: scenery", [] { KeepScenery(); });
  timed("director: drive ground", [] { ReadDriveGround(); });
  std::vector<DriftTrail> trails;
  timed("director: drives", [&] {
    KeepDrives();
    vehicles::DriveOnNow();
  });
  if (g_step.on) timed("director: wrecks", [] { KeepWrecks(); });   // told its drive's speed for the step it goes up in
  timed("director: explosions", [] { KeepWorldBlasts(); });
  timed("director: camera", [] { Apply(true, true); KeepCameraBone(); });
  timed("director: stands", [] { KeepStands(); });
  timed("director: lights", [] { KeepLights(); });
  timed("director: lens", [] { KeepLens(); });
  timed("director: grade", [&] { KeepGrade(std::move(trails)); });
  // Last: what this tick told or made counts.
  const bool stride = g_stride.coming || g_stride.warming;
  const bool someone = SomeoneToCome();
  g_stride_comes.store(stride || moves || Scrubbing() || someone, std::memory_order_release);
  g_view_unsettled.store(g_view_owes || (g_world_stood && g_reveal_left > 0) || (stride && !g_still_taking.load()) || someone || g_arms_owe,
                         std::memory_order_release);
  if (g_sync.on()) SyncTickEnds();
  const bool light_comes = g_reveal_left > 0 || g_sky_comes > 0;
  const bool due = video_there || (g_step.on && g_step.holds && !light_comes);
  if ((video_there && light_comes) || (due && PictureWaitsForBodies())) {
    g_step.holds = true;   // what is posed for a freeze is drawn once the world has run a moment, a new hour's sky frames later
  } else if (due) {
    g_step.holds = false;
    g_step_presents.store(overlay::PresentCount(), std::memory_order_relaxed);
    g_steps_done.fetch_add(1, std::memory_order_release);
  }
  g_film_goes = FilmRuns() && !g_exporting.load() && !g_world_stood;
  g_ticks_done.fetch_add(1, std::memory_order_release);
}

// --- stills and videos ---------------------------------------------------------------------------

void Force(const float position[3], const float angles[3], float fov) {
  std::lock_guard<std::mutex> lock(g_force_mutex);
  g_forced.on = true;
  std::memcpy(g_forced.position, position, sizeof(g_forced.position));
  std::memcpy(g_forced.angles, angles, sizeof(g_forced.angles));
  g_forced.fov = fov;
}

// Until Unforce, the views forced are parts of this one: the lens stays its lens.
void ForceAsPartsOf(const FlyPose& whole, float fov) {
  std::lock_guard<std::mutex> lock(g_force_mutex);
  g_forced.part = true;
  g_forced.whole = whole;
  g_forced.whole_fov = fov;
}

// Both at once: a tick between the two would carry a point of the last picture's glass over to this one's view.
void ForcePart(const LensView& whole, const FlyPose& pose, float fov) {
  std::lock_guard<std::mutex> lock(g_force_mutex);
  g_forced.on = g_forced.part = true;
  std::copy_n(pose.position, 3, g_forced.position);
  g_forced.angles[0] = pose.yaw;
  g_forced.angles[1] = pose.pitch;
  g_forced.angles[2] = pose.roll;
  g_forced.fov = fov;
  g_forced.whole = whole.pose;
  g_forced.whole_fov = whole.fov;
}

void Unforce() {
  std::lock_guard<std::mutex> lock(g_force_mutex);
  g_forced.on = false;
  g_forced.part = false;
}

// Waits, without a lock, until the game has presented `count` frames since it had presented `since`
// (overlay::State::presents), at most `most` seconds. False when it drew fewer. The pictures that frame generation puts
// between them are none of the game's.
bool WaitForPresents(uint64_t since, uint64_t count, double most) {
  count *= static_cast<uint64_t>(game_clock::PicturesEachFrame());
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(most);
  while (overlay::PresentCount() < since + count) {
    if (ExportStopped()) return false;
    if (std::chrono::steady_clock::now() >= end) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return true;
}

// How many frames a second the game draws now, measured over a few of them; 0 when it draws none.
double PresentRate() {
  // From one frame's arrival to the eighth after it: counted from any other moment, the part of a
  // frame before the first one makes the rate look higher than it is (34 for 30, seen live).
  const uint64_t first = overlay::PresentCount();
  if (!WaitForPresents(first, 1, 2.0)) return 0.0;
  const auto started = std::chrono::steady_clock::now();
  const uint64_t counted = overlay::PresentCount();
  WaitForPresents(counted, 8, 2.0);
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  const uint64_t drawn = overlay::PresentCount() - counted;
  return seconds > 0 && drawn > 0 ? drawn / seconds / game_clock::PicturesEachFrame() : 0.0;
}

// The game's own clock in milliseconds (it runs at the world's speed), asked on the script thread;
// below 0 when the scripts did not answer.
int64_t GameClock() {
  static constexpr uint64_t kGetGameTimer = 0x582C0998B0981713ull;
  int64_t now = -1;
  std::string ignored;
  script_tick::Run([&now] { now = natives::Call(kGetGameTimer).Int(); }, 1000, &ignored);
  return now;
}

std::string FileNameOf(const std::string& path) {
  const size_t slash = path.find_last_of("\\/");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

// How long the game may draw nothing before a still or a video is given up: with little memory free Windows reads
// the game back from disk for ten seconds and more (seen live), and what was made before that is still good.
constexpr double kStallSeconds = 45.0;

// A frame of the game's, read through such a stall: a read gives up after 3 s, and one stall ended a video at its 13th
// frame (2026-12-22, a scene opened with 1 GB free). Nothing moves meanwhile, so the frame that comes is the one asked for.
// All the tries together have that long: a game that goes on drawing while none of its frames is ever read ends it too.
template <typename Read>
bool ReadThroughAStall(Read&& read, std::string* why) {
  const auto again = [&](double left) {
    if ((*why != overlay::kNoFrameCame && *why != overlay::kCardStood) || !WaitForPresents(overlay::PresentCount(), 1, left)) return false;
    log::Line("export: %s; it is read again", why->c_str());
    return true;
  };
  return ReadAgainWithin(kStallSeconds, read, again, SteadySeconds);
}
// The game's notices ("Couldn't autosave") cover the picture, and its scripts stand from the frame one comes up in until it
// is answered; so they do in its pause menu. A frame counts once they have run after it was taken (`ticks`: how often they had).
// False when they stood: they run again by now, and the frame is to be read anew. One nobody answers is not waited for on and on.
constexpr uint64_t kScriptsLateMs = 500;
constexpr uint64_t kScriptsLateFrames = 10;   // drawn meanwhile: without them it is a stall, and no notice
constexpr uint64_t kNoticeMostMs = 30000;
constexpr uint64_t kFramesAfterNotice = 10;
bool ScriptsRanAfter(uint64_t ticks) {
  const auto ran = [ticks] { return script_tick::Get().ticks > ticks; };
  const uint64_t began = GetTickCount64(), drawn = overlay::PresentCount();
  bool stand = false;
  while (!ran()) {
    if (ExportStopped() || GetTickCount64() - began > kNoticeMostMs) return true;
    if (!stand && GetTickCount64() - began > kScriptsLateMs && overlay::PresentCount() > drawn + kScriptsLateFrames) {
      stand = true;
      log::Line("export: the game's scripts stand, as at a notice of its own: the frame is taken again when they run");
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(stand ? 20 : 2));
  }
  if (stand) WaitForPresents(overlay::PresentCount(), kFramesAfterNotice, kStallSeconds);
  return !stand;
}
template <typename Read>
bool ReadWithoutANotice(const overlay::Stats& stats, Read&& read, std::string* why) {
  do {
    if (!ReadThroughAStall(read, why)) return false;
  } while (!ScriptsRanAfter(stats.ticks));
  return true;
}
bool ReadFrame(overlay::Stats* stats, std::string* why, std::vector<uint8_t>* pixels) {
  return ReadWithoutANotice(*stats, [&] { return overlay::Measure(stats, why, pixels, false); }, why);
}
bool ReadFrameDeep(overlay::Stats* stats, std::string* why, std::vector<uint16_t>* deep) {
  return ReadWithoutANotice(*stats, [&] { return overlay::MeasureDeep(stats, why, deep); }, why);
}

// The depth of the game's next frame, packed. False with why: none is looked for behind a picture of another shape
// than PictureShapeTaken has (core/scene_depth.h).
bool ReadDepth(DepthFrame* out, std::string* why) {
  overlay::DepthStats depth;
  std::vector<float> raw;
  const auto read = [&] {
    const uint64_t since = overlay::PresentCount();
    if (overlay::MeasureDepth(&depth, why, nullptr, &raw)) return true;
    // It drew next to nothing meanwhile: a stall, which says nothing about the depth.
    if (overlay::PresentCount() - since < 10) *why = overlay::kNoFrameCame;
    return false;
  };
  if (!ReadThroughAStall(read, why)) return false;
  // One distance all over is the sky, or a depth nothing was drawn in yet: the next frame's says which.
  if (!(depth.max > depth.min) && !ReadThroughAStall(read, why)) return false;
  if (PackDepth(raw, depth.width, depth.height, DepthRange{depth.near_plane, depth.far_plane, depth.inverted}, out)) return true;
  *why = "the game's depth is not one that can be read";
  return false;
}

// The camera held at `pose` for a view of an export made of several frames (core/render_samples.h).
// The game's next frame at 16 bits a channel, passed over while the frame after it is brighter: a frame the game drew
// without its bounced light, and the frames that take it back, are not taken (core/render_samples.h SteadyLight).
// g_frames_passed counts the frames passed over, for the log.
std::atomic<uint32_t> g_frames_passed{0};
// `spare`: memory for the frame after it, the same again for every sample.
bool ReadSteadyFrame(overlay::Stats* stats, std::vector<uint16_t>* deep, std::vector<uint16_t>* spare, std::string* why) {
  if (!ReadFrameDeep(stats, why, deep)) return false;
  double level = FrameLevel(deep->data(), deep->size());
  overlay::Stats next_stats;
  std::vector<uint16_t>& next = *spare;
  for (int tries = 0; tries < kSteadyTries; ++tries) {
    if (!ReadFrameDeep(&next_stats, why, &next)) return false;
    const double next_level = FrameLevel(next.data(), next.size());
    if (SteadyLight(level, next_level) || next_stats.width != stats->width || next_stats.height != stats->height) return true;
    deep->swap(next);
    *stats = next_stats;
    level = next_level;
    g_frames_passed.fetch_add(1, std::memory_order_relaxed);
  }
  return true;
}

void ForcePose(const FlyPose& pose, float fov) {
  const float angles[3] = {pose.yaw, pose.pitch, pose.roll};
  Force(pose.position, angles, fov);
}

// Until the director has kept the film for `count` whole ticks from here (without a flight, until the game's script
// thread has run as many), through a stall of kStallSeconds. A single wait that timed out in one took the still of the
// view the camera had just left (seen live). A stopped export does not wait on.
bool WaitForTicks(int count) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(kStallSeconds);
  // The tick under way began before this, and one that finds the editor's frame at work does nothing.
  const uint64_t done = g_ticks_done.load(std::memory_order_acquire) + static_cast<uint64_t>(count) + 1;
  std::string ignored;
  int ran = 0;
  while (!ExportStopped() && std::chrono::steady_clock::now() < end) {
    if (fly::Get().flying) {
      if (g_ticks_done.load(std::memory_order_acquire) >= done) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(4));
    } else if (script_tick::Run([] {}, 2000, &ignored) && ++ran >= count) {
      return true;
    }
  }
  return false;
}

// People are drawn with the meshes the game has in: near the camera the finest come 1 to 10 s of real time after it
// lands (measured 2026-12-21), and nothing found in the game's memory says which are in. A still taken before that
// has a face of a few flat planes. A view held this long already is not waited for.
constexpr uint64_t kDetailMs = 10000;
// With little memory free Windows reads the game's own back from disk meanwhile, which is none of its reads: the finest came
// 23 s after the landing there, once 40 s and more. A video waits longer then.
constexpr uint64_t kLateDetailMs = 30000;
uint64_t DetailMs() {
  MEMORYSTATUSEX memory{sizeof(MEMORYSTATUSEX)};
  const bool short_of_it = GlobalMemoryStatusEx(&memory) && memory.ullAvailPhys < (1ull << 30);
  return g_exporting.load() && short_of_it ? kLateDetailMs : kDetailMs;
}
// A place just come to takes longer: that is seen by what the game reads (PlaceCalmFor). A video waits for one until it
// was come to so long ago (one took 62 s with the card's memory full), or for a while where the camera has been for long;
// and once a video: a game that reads on and on is not waited for again.
constexpr uint64_t kPlaceNewMs = 120000;
constexpr uint64_t kPlaceMostMs = 20000;
constexpr uint64_t kPlaceMostStillMs = 25000;
std::atomic<bool> g_place_given_up{false};
bool PlaceIsLoaded() { return g_place_given_up.load() || PlaceCalmFor() >= kPlaceCalm; }
std::atomic<bool> g_still_early{false};   // the still's place was not all there when the wait for it was over

// How long something is waited for, by the time the game goes on in: its scripts stood for 142 s after a film was opened
// (seen 2026-12-24), and an export's patience was over before anyone was there. One that stands for good ends it too.
class Patience {
 public:
  explicit Patience(uint64_t ms) : left_(ms), seen_(GetTickCount64()) {}
  bool Over() {
    const uint64_t now = GetTickCount64(), passed = now - seen_;
    seen_ = now;
    uint64_t& of = script_tick::Get().age_ms > kStands ? stands_ : left_;
    of -= std::min(of, passed);
    return left_ == 0 || stands_ == 0;
  }

 private:
  static constexpr double kStands = 1000.0;
  uint64_t left_, stands_ = 300000, seen_;
};

// Until the things around the camera, which was just put there, have their bodies: a blast breaks nothing before that.
void WaitForBodies() {
  WaitForTicks(2);
  Patience patience(kPlaceNewMs);
  const uint64_t landed = g_view_landed.load(std::memory_order_acquire);
  const auto began = std::chrono::steady_clock::now();
  // Nobody looks when that many ticks pass without one, as where the game's list of things cannot be read. By the ticks, not by
  // the clock: a game that stands for seconds has not looked either.
  constexpr uint64_t kNobodyLooks = 300;
  uint64_t looked = 0, ticks = g_ticks_done.load(std::memory_order_acquire);
  const auto there = [&] {
    const uint64_t last = scenery::PlaceLookedAt(), done = g_ticks_done.load(std::memory_order_acquire);
    if (last != looked) {
      looked = last;
      ticks = done;
    }
    return done - ticks >= kNobodyLooks || (last >= landed && scenery::PlaceSeenSolid());
  };
  while (!ExportStopped() && fly::Get().flying && !there() && !patience.Over()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
  const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
  if (waited > 0.5) log::Line("export: waited %.1f s for the things around the camera to have their bodies", waited);
}

// Until the place the camera was just put in is loaded.
void WaitForPlace() {
  WaitForTicks(2);   // the camera has been seen where it is
  Patience patience(kPlaceMostMs);
  while (!ExportStopped() && fly::Get().flying) {
    // Its reads begin a moment after the landing: what was calm before that was the place it came from.
    if (GetTickCount64() - g_view_landed.load(std::memory_order_acquire) >= static_cast<uint64_t>(kPlaceCalm * 1000) && PlaceIsLoaded()) return;
    if (patience.Over() && GetTickCount64() >= g_view_landed.load(std::memory_order_acquire) + kPlaceNewMs) {
      g_place_given_up.store(true);
      return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
}

// Until everyone is there and has their look and clothes, and every vehicle its paint, the place being loaded. The pieces the
// game had not loaded for them before are asked for once more, by a video and once in it. False when not all are on after a time.
std::atomic<bool> g_asked_again{false};
bool WaitForDressed() {
  const bool video = g_exporting.load();
  g_export_dresses.store(true);
  AtEnd over([] { g_export_dresses.store(false); });
  // The queue has waited for them already (SceneWaitsFor).
  Patience patience(!video ? kPlaceMostStillMs : g_queue_runs.load() ? 60000 : static_cast<uint64_t>(kLookAskedForUpTo * 1000) + 10000);
  while (!ExportStopped() && fly::Get().flying && !patience.Over()) {
    {
      FilmLock lock(g_mutex);
      const bool lit = StudioLightsOf(g_doc->shot()).empty() || !studio_lights::Get().coming;
      if (lit && !SomeoneToCome() && !SomeoneToDress() && !vehicles::LooksToCome() && !vehicles::MendsToCome()) {
        if (!video || g_asked_again.load() || !AskNotLoadedAgain()) return true;
        g_asked_again.store(true);   // someone made anew in the pass for the sound may still need it
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  return false;
}

// Until what the film threw last, as it was gone through before, is over: a video's first pictures would show it. The world
// runs on while the film stands. A world the person stood stays so, with what is in it.
void WaitForThrows() {
  constexpr uint64_t kStandsMs = 45000;   // a world that does not run is not waited for any longer
  constexpr double kAtATime = 0.5;        // of its time: a wait broken off does not run on
  float hour = -1;
  const auto goes_on = [&] {
    FilmLock lock(g_mutex);
    const double left = StoodByHand() ? 0.0 : ThrowsGoOnFor();
    if (left > 0 && hour < 0) hour = g_hour;
    if (left > 0) RunTheWorldFor(static_cast<float>(std::min(left, kAtATime)), "what the film threw is still out");
    if (left <= 0 && hour >= 0 && g_clock_runs) g_hour_wish = hour;   // the day does not go on by the wait
    return left > 0;
  };
  if (ExportStopped() || !goes_on()) return;
  g_export_throws.store(true);
  AtEnd over([] { g_export_throws.store(false); });
  const double began = SteadySeconds();
  double world = game_clock::WorldSeconds();
  Patience patience(kStandsMs);
  while (!ExportStopped() && fly::Get().flying && goes_on()) {
    if (const double now = game_clock::WorldSeconds(); now > world + 0.1) {
      world = now;
      patience = Patience(kStandsMs);
    } else if (patience.Over()) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  log::Line("export: waited %.1f s for what the film threw to be over", SteadySeconds() - began);
}

// Until the world has nothing left to run for and the camera has been where it is for `detail` ms, for some of the
// director's ticks on end: a scene is told a few after its actor was put on its mark. True when that took a wait.
constexpr uint64_t kCalmTicks = 8;
bool WaitForCalm(uint64_t detail) {
  const uint64_t place = detail == 0 ? 0 : g_exporting.load() ? kPlaceMostMs : kPlaceMostStillMs;
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(detail + 10000 + place);
  uint64_t calm = g_ticks_done.load(std::memory_order_acquire);
  bool waited = false;
  while (!ExportStopped() && fly::Get().flying && std::chrono::steady_clock::now() < end) {
    const uint64_t done = g_ticks_done.load(std::memory_order_acquire);
    if (g_view_unsettled.load(std::memory_order_acquire) || GetTickCount64() - g_view_landed.load(std::memory_order_acquire) < detail ||
        (detail > 0 && !PlaceIsLoaded())) {
      waited = true;
      calm = done;
    } else if (done - calm >= kCalmTicks) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return waited;
}

// What the film clears away of the city is gone, before a video's first picture.
void WaitForTheCityToGo() {
  constexpr int kRounds = 12;   // only some go at a time (core/parked_cars.h)
  constexpr std::chrono::seconds kAtMost{12};
  {
    FilmLock lock(g_mutex);
    const population::State city = population::Get();
    // Nothing of the city's may stand in the film's vehicles either (vehicles::Meets).
    if (!(city.held || city.parked_cleared || !vehicles::List().empty()) || StoodByHand()) return;
  }
  const auto end = std::chrono::steady_clock::now() + kAtMost;
  const auto time_left = [&] { return !ExportStopped() && std::chrono::steady_clock::now() < end; };
  for (int i = 0; i < kRounds && time_left(); ++i) {
    const auto gone = [] {
      const population::State now = population::Get();
      return now.people_gone + now.vehicles_gone + now.put_out;
    };
    const uint64_t before = gone();   // the sweep of each second may take them in the middle of this
    g_city_asked.store(true);
    WaitForTicks(1);
    WaitForCalm(0);
    const uint64_t asked = population::SweepSoon();
    while (population::Get().answered < asked && time_left()) WaitForTicks(1);
    if (gone() == before) break;
  }
  g_city_asked.store(false);
}

// Before what an export reads its look from: the LUT of a film opened since the last tick is not even asked for yet.
// Not on the script thread, without the locks.
void WaitForTheLut() {
  {
    FilmLock lock(g_mutex);
    if (g_doc) film_lut::Want(g_doc->file_path(), g_doc->film().look.lut);
  }
  for (int i = 0; i < 150 && film_lut::Get().reading && !ExportStopped(); ++i) film_lut::WaitFor(0.1);
}

// A video waits in a world that stands, for its place, the city and its file. Its first pictures then had trees that hung
// still and began to sway a second or two in. So the world runs for a moment last of all, the film's people and vehicles
// where they are, nobody in an act and the game's clock stopped. Not a world the person stood, nor a held moment: nobody is
// put anywhere in one.
void RunBeforeTheFirstPicture() {
  constexpr uint64_t kStandsMs = 10000;   // a world that does not run is not waited for any longer
  const float seconds = g_video_warm.load();
  if (seconds <= 0 || ExportStopped()) return;
  {
    FilmLock lock(g_mutex);
    if (StoodByHand() || !g_world_stood || g_held.holding()) return;
  }
  g_video_warms.store(true);
  AtEnd over([] { g_video_warms.store(false); });
  WaitForTicks(1);   // the clock stands, and nobody is in an act
  {
    FilmLock lock(g_mutex);
    RunTheWorldFor(seconds, "what the wind moves is in motion at a video's first picture");
  }
  // By the world's time, not the wall's: a heavy scene takes long for it, and what was left would run into the opening.
  double world = game_clock::WorldSeconds();
  Patience patience(kStandsMs);
  while (!ExportStopped() && fly::Get().flying) {
    {
      FilmLock lock(g_mutex);
      if (!g_world_stood || g_reveal_left <= 0) break;
    }
    if (const double now = game_clock::WorldSeconds(); now > world + 0.02) {
      world = now;
      patience = Patience(kStandsMs);
    } else if (patience.Over()) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
}

// Before an export's first picture: the light of the view settled, its people in full detail, and what was just made
// drawn whole. `start`: a video's file is started, which takes a while; false when it could not be. Not on the script
// thread, without the locks.
void SettleBeforeExport(const std::function<bool()>& start = {}) {
  g_settle_asked.store(true, std::memory_order_release);
  g_export_settles.store(true);
  WaitForPresents(overlay::PresentCount(), 3, kStallSeconds);
  WaitForTicks(2);   // the camera has been seen where it is
  const auto began = std::chrono::steady_clock::now();
  bool waited = WaitForCalm(DetailMs());
  const bool loads_on = !PlaceIsLoaded();
  if (g_exporting.load() && !ExportStopped()) {
    WaitForBodies();   // the pass for the sound may have ended somewhere else: only now are the things here again
    // Someone who died in the pass for the sound was made anew since, and stands there in the game's own clothes.
    if (!WaitForDressed()) log::Line("export: not everyone's look and clothes are on");
    WaitForTheCityToGo();
    if (!ExportStopped() && fly::Get().flying && (!start || start())) RunBeforeTheFirstPicture();
    g_video_opens.store(true);   // until its frames begin (WriteVideo)
    WaitForTicks(1);
    waited = WaitForCalm(0) || waited;
  } else if (!ExportStopped()) {
    WaitForDressed();
    WaitForCalm(0);
    g_still_early.store(loads_on && !PlaceIsLoaded());
  }
  g_export_settles.store(false);
  g_settle_asked.store(false, std::memory_order_release);
  if (waited)
    log::Line("export: waited %.1f s for the view to settle",
              std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count());
}

// The film's own weight of bright places in the blur, and its iris.
void BokehNow(float* highlights, int* blades) {
  FilmLock lock(g_mutex);
  *highlights = g_doc->shot().bokeh_highlights;
  *blades = g_doc->shot().bokeh_blades;
}

// One of the game's frames added to a picture made of several; taken through the glass it is put straight first (`spare`
// is written over). False when the picture changed its size.
bool AddFrame(LinearMean* mean, const GlassLook& look, float view_fov, float highlights, const std::vector<uint16_t>& frame,
              uint32_t width, uint32_t height, std::vector<uint16_t>* spare) {
  if (glass::Frames() <= 0) return mean->Add(frame.data(), width, height);
  if (!look.askew) return mean->AddShining(frame.data(), width, height, highlights);
  PutStraight(look, view_fov, frame.data(), width, height, spare);
  return mean->AddShining(spare->data(), width, height, highlights);
}

// One view of a still, or a frame of a video, as the mean of `samples` of the game's frames: the camera put at
// `pose` and given `settle` of the game's frames, then a frame read; before each of the others the camera is
// nudged by less than a pixel (a run of offsets that covers the pixel evenly) and given `each` frames. False with a
// reason. With `depths` the depth of the first kLeastLayerSamples of them is read too; one that cannot be read costs the
// layers, not the picture: `no_depth` says why, and `depths` is empty. Without `mean` the depths are all that is read.
bool ViewSamples(const FlyPose& pose, float fov, int samples, int settle, int each, LinearMean* mean, std::string* error,
                 std::vector<DepthFrame>* depths = nullptr, std::string* no_depth = nullptr) {
  g_sample.store(0);
  ForcePose(pose, fov);
  if (!WaitForPresents(overlay::PresentCount(), static_cast<uint64_t>(std::max(1, settle)), kStallSeconds)) {
    *error = "the game drew no new frames";
    return false;
  }
  const uint32_t height = overlay::Get().height;
  const bool through = glass::Frames() > 0 && mean;
  float highlights = 0;
  int blades = 0;
  if (through) BokehNow(&highlights, &blades);
  std::vector<uint16_t> deep, spare;
  for (int j = 0; j < samples; ++j) {
    GlassLook look;
    if (j > 0 || through) {
      float across = 0, down = 0;
      SampleOffset(j, &across, &down);
      g_sample.store(j);
      look.pose = pose;
      look.fov = fov;
      if (through) look = glass::Look(StillWhole({pose, fov}), {pose, fov}, j, blades, g_picture_aspect, height);
      ForcePose(NudgedByPixels(look.pose, look.fov, height, across, down), look.fov);
      if (!WaitForPresents(overlay::PresentCount(), static_cast<uint64_t>(std::max(1, each)), kStallSeconds)) {
        *error = "the game drew no new frames";
        return false;
      }
    }
    if (!fly::Get().flying) {
      *error = "the free camera was left";   // the picture is the game's own view by now
      return false;
    }
    overlay::Stats stats;
    std::string why;
    if (mean) {
      if (!ReadSteadyFrame(&stats, &deep, &spare, &why)) {
        *error = "the frame could not be read (" + why + ")";
        return false;
      }
      if (!AddFrame(mean, look, fov, highlights, deep, stats.width, stats.height, &spare)) {
        *error = "the picture changed its size";
        return false;
      }
    }
    if (depths && no_depth->empty() && j < kLeastLayerSamples) {
      bool read = false;
      char broke[kWhyRoom] = "";
      if (!RunWork([&] {
            DepthFrame depth;
            read = ReadDepth(&depth, &why);
            if (read) depths->push_back(std::move(depth));
          }, broke)) {
        read = false;
        why = broke;
      }
      if (!read) {
        *depths = {};
        *no_depth = "the depth could not be read (" + why + ")";
      }
    }
    g_still_done.fetch_add(1);
  }
  return true;
}

// A paused film put into the middle of a run has its runner find their stride (PrepareStride). That takes some of the
// world's time, so a still waits for it before it stands the world: taken sooner, the runner stood there.
void WaitForStride() {
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(8);   // their ped may still have to be made
  while (g_stride_comes.load(std::memory_order_acquire) && !ExportStopped() && fly::Get().flying && std::chrono::steady_clock::now() < end) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
}

// Whom a still's layers cut out of the scene as it is at the playhead, by item (core/layer_people.h). Under g_mutex.
std::set<int> CutOutNow(const LayerChoice& layers) {
  return CutOutAt(g_doc->shot(), layers.who, g_doc->scene_time(), std::max(1, g_doc->film().fps), MeasuredGaits());
}

// Where those are, for the matte: each vehicle by its size, each person by the middle the game has them at and by their
// pelvis, which some clips take away from it. Not under g_mutex: the script thread reads the pelvis. `known`: where they
// were a moment ago, taken as they are when there are any, for a frame of the game's less to wait.
std::vector<CutPlace> PlacesOf(const std::set<int>& ids, std::vector<CutPlace>* known = nullptr) {
  std::vector<CutPlace> places;
  std::vector<natives::Entity> people;
  {
    FilmLock lock(g_mutex);
    for (const int id : ids) {
      const auto lease = g_leases.find(id);
      actors::Actor actor;
      if (lease != g_leases.end() && actors::Find(lease->second.actor, &actor) && actor.there) {
        places.push_back({{actor.position[0], actor.position[1] + actor.feet_below, actor.position[2]}, kPersonReach});
        people.push_back(actor.ped);
      }
      const auto parked = g_parked.find(id);
      const Item* item = VehicleItem(id);
      vehicles::Vehicle vehicle;
      if (item && parked != g_parked.end() && vehicles::Find(parked->second.vehicle, &vehicle) && vehicle.there) {
        const VehicleSize usual = VehicleSizeOf(item->kit);
        places.push_back({{vehicle.position[0], vehicle.position[1], vehicle.position[2]},
                          VehicleReach(std::max(vehicle.length, usual.length), std::max(vehicle.width, usual.width))});
      }
    }
  }
  if (people.empty()) return places;
  if (known && !known->empty()) {
    places.insert(places.end(), known->begin(), known->end());
    return places;
  }
  std::vector<CutPlace> pelvises;
  std::string ignored;
  const bool read = script_tick::Run([&] {
    for (const natives::Entity& ped : people) {
      CutPlace pelvis;
      pelvis.reach = kPersonReach;
      if (bones::CameraPoint(ped, 5, pelvis.at)) pelvises.push_back(pelvis);
    }
  }, 1000, &ignored);
  if (read) places.insert(places.end(), pelvises.begin(), pelvises.end());
  if (read && known) *known = pelvises;
  return places;
}

// Why the game has no depth to make layers of, "" when it has one.
std::string NoDepthHere() {
  uint32_t width = 0, height = 0;
  overlay::PictureSize(&width, &height);   // the editor asks as it is drawn, with the film's lock held
  if (!PictureShapeTaken(width, height)) return "they need a game window from 16:10 to 32:9, as 1920 x 1080";
  return DepthTooSmall(width, height) ? "they need a larger game window, as 1920 x 1080" : "";
}

// The disc the lens makes of whoever is cut out and in the picture, the widest of them: its radius in pixels of a picture
// 1080 lines high.
float DiscOnThem(const std::vector<CutPlace>& places, const FlyPose& pose, float fov) {
  Lens lens;
  float aspect = 0;
  {
    FilmLock lock(g_mutex);
    lens = g_lens_now;
    aspect = g_picture_aspect;
  }
  if (!lens.on || !(lens.blur > 0.02f) || !(lens.focus > 0)) return 0;
  constexpr float kAround = 1.0f;   // metres of them about their middle, which may be out of the picture
  const LensView view{pose, fov};
  const BokehLens seen = BokehOf(24.0f, lens.blur, lens.focus, view, view, aspect);
  const float tall = std::tan(fov * 0.00872664626f);
  float axes[16];
  WriteFlyMatrix(pose, axes);
  float most = 0;
  for (const CutPlace& place : places) {
    float on[3] = {};   // the view's right, up and back
    for (int row = 0; row < 3; ++row) {
      for (int i = 0; i < 3; ++i) on[row] += axes[row * 4 + i] * (place.at[i] - pose.position[i]);
    }
    const float ahead = -on[2];
    if (ahead < 0.15f || std::fabs(on[0]) > ahead * tall * aspect + kAround || std::fabs(on[1]) > ahead * tall + kAround) continue;
    most = std::max(most, std::fabs(DiscOf(seen, 1 / ahead, 0, 0)));
  }
  return most;
}
constexpr float kSoftDisc = 2.0f;   // from here on a matte's sharp edge shows: a tenth of the street is left in theirs

// A still's views as the game drew them, before they are joined: its picture's, and what its layers are made of.
struct StillViews {
  FlyPose pose;
  float fov = 0;
  int parts = 1;
  std::vector<StillPart> plan;        // with more than one part
  Picture16 whole;                    // the whole view: the picture itself without parts
  std::vector<Picture16> pictures;    // each part's
  Picture16 clean_whole;              // the same two without the people cut out
  std::vector<Picture16> cleans;
  std::vector<Plane> metres, mattes;  // each part's; the whole's own without parts
  std::string no_depth, no_cut;       // why the distances, or what needs a view without the people, are not there
  double moved = 0;                   // seconds of the world between the views with the people and without (MovedApart)
  float disc = 0;                     // of the lens on those cut out (DiscOnThem)
  uint64_t film = 0;                  // the film (its serial) and the scene of it that the picture is of
  int scene = 0;

  // What the layers are made of is let go, for the still's sake or because it is no use by itself.
  void DropDepths(const char* why) {
    metres = {};
    mattes = {};
    if (no_depth.empty()) no_depth = why;
  }
  void DropCuts() {
    mattes = {};
    clean_whole = {};
    cleans = {};
  }
  void DropLayers(const char* why) {
    DropCuts();
    DropDepths(why);
    if (no_cut.empty()) no_cut = why;
  }

  // The picture (or the clean plate) and the planes joined; what they were made of is let go.
  bool Join(bool clean, Picture16* out) {
    Picture16& all = clean ? clean_whole : whole;
    std::vector<Picture16>& each = clean ? cleans : pictures;
    if (parts > 1 && !JoinStillParts(pose, fov, parts, kStillPartOverlap, plan, each, all, out)) return false;
    if (parts <= 1) *out = std::move(all);
    all = {};
    each = {};
    return !out->rgb.empty();
  }
  bool Join(std::vector<Plane>* planes, bool depth, Plane* out) {
    if (planes->empty() || (parts > 1 && !JoinStillPlanes(pose, fov, parts, kStillPartOverlap, plan, *planes, depth, out))) return false;
    if (parts <= 1) *out = std::move(planes->front());
    *planes = {};
    return true;
  }
};

// Those out of the picture for the layers are in it again, what they hold too, and told so here: the director's next tick
// would show them (KeepCast, KeepVehicles, KeepProps), but with the camera left there is none. Whoever calls it first does
// it, so that a take that has begun since is not touched.
void ShowThemAgain() {
  FilmLock lock(g_mutex);
  g_layer_hides.store(false, std::memory_order_release);
  const std::set<int> hidden = std::exchange(g_layer_hidden, {});
  for (const int id : hidden) {
    const auto lease = g_leases.find(id);
    const Item* actor = ActorItem(id);
    if (actor && lease != g_leases.end() && !lease->second.visible && (!actor->hidden || lease->second.at_store)) {
      actors::SetVisible(lease->second.actor, true);
      lease->second.visible = true;
      script_tick::Post([id] { props::Show(id, true); });
    }
    const auto parked = g_parked.find(id);
    const Item* vehicle = VehicleItem(id);
    if (vehicle && parked != g_parked.end() && !parked->second.visible && !vehicle->hidden && parked->second.present) {
      vehicles::SetVisible(parked->second.vehicle, true);
      parked->second.visible = true;
    }
  }
}

// The still's views once more without the people cut out: the clean plate where one is needed, and the matte of each view
// from its depths with them (`with`) and without. False with a reason; they are seen again however it ends.
bool ViewsWithoutThem(StillViews* views, const LayerChoice& layers, int samples, std::vector<std::vector<DepthFrame>>* with,
                      std::string* error) {
  constexpr char kLeft[] = "the free camera was left";
  constexpr char kAnother[] = "another scene was opened";
  const auto another = [&] { return g_doc->serial() != views->film || g_doc->shot_index() != views->scene; };   // under g_mutex
  std::set<int> hidden;
  {
    FilmLock lock(g_mutex);
    if (another()) {
      *error = kAnother;
      return false;
    }
    // Left since the last view: nobody would show them again (TicksEnded has been).
    if (!fly::Get().flying) {
      *error = kLeft;
      return false;
    }
    g_layer_hidden = CutOutNow(layers);
    if (g_layer_hidden.empty()) {
      *error = layers.who.empty() ? "there is nobody in the scene to cut out" : "none of those chosen is in the scene";
      return false;
    }
    hidden = g_layer_hidden;
    g_layer_hides.store(true, std::memory_order_release);
  }
  AtEnd seen([] {
    ShowThemAgain();
    WaitForTicks(2);
  });
  const bool plate = layers.Plate(), cuts = layers.Cuts();
  CutView cut;
  if (cuts) {
    cut.places = PlacesOf(hidden);
    views->disc = DiscOnThem(cut.places, views->pose, views->fov);
  }
  if (!WaitForTicks(2) || !WaitForPresents(overlay::PresentCount(), plate ? kGoneFrames : kShapeGoneFrames, kStallSeconds)) {
    *error = "the game drew no new frames";
    return false;
  }
  LinearMean mean;
  // `picture`: the same view with them.
  const auto view = [&](const FlyPose& pose, float fov, const Picture16& picture, std::vector<DepthFrame>* theirs, Picture16* clean) {
    const bool depth = theirs != nullptr;
    mean.Clear();
    std::vector<DepthFrame> without;
    std::string no_depth;
    if (!ViewSamples(pose, fov, plate ? samples : kLeastLayerSamples, kStillPartSettleFrames, kStillSampleFrames, plate ? &mean : nullptr,
                     error, depth ? &without : nullptr, &no_depth)) {
      return false;
    }
    if (!g_layer_hides.load(std::memory_order_acquire)) {   // left, and on again since: they are in this view
      *error = kLeft;
      return false;
    }
    {
      FilmLock lock(g_mutex);
      if (another()) {
        *error = kAnother;
        return false;
      }
    }
    if (!no_depth.empty()) {
      *error = no_depth;
      return false;
    }
    if (plate) {
      if (!mean.Mean(&clean->rgb)) return false;
      clean->width = mean.width();
      clean->height = mean.height();
      if (clean->width != picture.width || clean->height != picture.height) {   // the window's, since
        *error = "the picture changed its size";
        return false;
      }
    }
    if (!depth) return true;
    CoverMean cover;
    std::vector<uint8_t> covers;
    cut.pose = pose;
    cut.fov = fov;
    for (size_t i = 0; i < std::min(theirs->size(), without.size()); ++i) {
      if (CutOut((*theirs)[i], without[i], &covers, &cut)) cover.Add(covers, without[i].width, without[i].height, picture.width, picture.height);
    }
    *theirs = {};
    Plane matte;
    if (!cover.Mean(&matte)) {
      *error = "the depths with them and without are not of one size";
      return false;
    }
    DropSpecks(LeastPiece(matte.width, matte.height), &matte);
    views->mattes.push_back(std::move(matte));
    return true;
  };
  if (views->parts <= 1) return view(views->pose, views->fov, views->whole, cuts ? &with->front() : nullptr, &views->clean_whole);
  if (plate && !view(views->pose, views->fov, views->whole, nullptr, &views->clean_whole)) return false;
  for (size_t i = 0; i < views->plan.size(); ++i) {
    Picture16 clean;
    if (!view(views->plan[i].pose, views->plan[i].fov, views->pictures[i], cuts ? &(*with)[i] : nullptr, &clean)) return false;
    if (plate) views->cleans.push_back(std::move(clean));
  }
  return true;
}

// A still made finer than the game's frame (core/render_samples.h): the world stands, the film pauses where it is,
// and the camera is held at the view; each view
// is the mean of its samples, and a still of parts is joined from them and a view of the whole. The views come
// back ungraded, with the grade, the film's moment and the frame to grade them as.
bool TakeFinerStill(const StillSettings& settings, StillViews* out, Grade* grade, double* at, unsigned* frame, std::string* error) {
  FlyPose pose;
  float fov = 0;
  // A Look through or a seek asked for just before the still has moved the camera by the second tick from here.
  if (!WaitForTicks(2)) {
    *error = "the game's scripts stand still";
    return false;
  }
  bool played = false;
  {
    FilmLock lock(g_mutex);
    Ensure();
    played = g_doc->playing() && fly::Get().flying;
    if (played) g_doc->TogglePlay();   // paused where it is: the still is of this moment
  }
  // And of the step its world still makes: the view is read once the film has gone on by it.
  if (played && !WaitForTicks(1)) {
    *error = "the game's scripts stand still";
    return false;
  }
  {
    FilmLock lock(g_mutex);
    if (!fly::Get().flying) {
      *error = "the free camera is off";
      return false;
    }
    const fly::State view = fly::Get();
    for (int i = 0; i < 3; ++i) pose.position[i] = view.position[i];
    pose.yaw = view.yaw;
    pose.pitch = view.pitch;
    pose.roll = view.roll;
    fov = view.fov;
    *at = g_doc->time();
    *grade = GradeAt(*at);
    grade->af_blur = g_phone_breathe.af_blur;
    grade->ae_ev = g_phone_breathe.ae_ev;
    *frame = static_cast<unsigned>(std::max(0, g_doc->playhead()));
    out->film = g_doc->serial();
    out->scene = g_doc->shot_index();
  }
  // The view asked for, held from here: the person may fly on meanwhile. The lens stays this view's for each part of it
  // and each nudge of less than a pixel: taken for a new view, a nudge ended a focus pull the pause had stopped halfway.
  ForceAsPartsOf(pose, fov);
  ForcePose(pose, fov);
  g_still_held.store(true, std::memory_order_release);
  const interface_layer::LeftOut no_hud(settings.hide_interface);   // of the film where it was paused; back before the still is put together
  WaitForStride();
  // A camera on someone's head or hand, or turned to it, goes with them (KeepCameraBone) through all that this still runs
  // of the world: it is settled before its view is noted. Not in a world that runs on: nothing there would end that wait.
  const auto on_a_bone = [] {   // under g_mutex
    const Item* camera = CameraInUse();
    return camera && camera->camera_bone && (camera->rig == CameraRig::Watch || camera->rig == CameraRig::Eyes) &&
           !IsPlayerView(*camera) && FliesThePath(*g_doc);
  };
  bool follows = false;
  if (WaitForTicks(1)) {
    FilmLock lock(g_mutex);
    follows = g_world_stood && on_a_bone();
  }
  if (follows) SettleBeforeExport();
  if (WaitForTicks(1)) {
    FilmLock lock(g_mutex);
    const fly::State view = fly::Get();
    if (on_a_bone() && view.flying && !view.steering && !view.by_pad) {
      std::copy_n(view.position, 3, pose.position);
      pose.yaw = view.yaw;
      pose.pitch = view.pitch;
      pose.roll = view.roll;
      fov = view.fov;
      ForceAsPartsOf(pose, fov);
      ForcePose(pose, fov);
    }
  }
  const LayerChoice& layers = settings.layers;
  const int samples = StillSamples(settings);
  const int parts = std::clamp(settings.parts, 1, kMostStillParts);
  g_still_in_parts.store(parts > 1, std::memory_order_release);
  const int tiles = parts * parts, views = parts > 1 ? tiles + 1 : 1;
  g_still_steps.store(samples * views + (layers.Plate() ? samples * views : layers.Hides() ? kLeastLayerSamples * tiles : 0));
  g_grade_raw.store(true, std::memory_order_release);
  g_samples.store(samples);
  const glass::InUse through(settings.lens > 0 ? samples : 0);
  g_still_taking.store(true, std::memory_order_release);
  g_still_held.store(false, std::memory_order_release);
  log::Line("still: %d frames a view, %d x %d views, from (%.2f, %.2f, %.2f) at %.1f degrees", samples, parts, parts,
            pose.position[0], pose.position[1], pose.position[2], fov);
  if (follows) WaitForTicks(1);
  else SettleBeforeExport();
  // What touches comes apart before its first view (core/stand_step.h).
  if (const int ticks = g_world_apart_in.load(); !follows && ticks > 0) WaitForTicks(ticks);
  g_still_views.store(true);
  const double world_before = game_clock::WorldSeconds();
  const double crept_before = g_world_crept.load();
  LinearMean mean;
  std::vector<std::vector<DepthFrame>> depths(static_cast<size_t>(tiles));
  out->pose = pose;
  out->fov = fov;
  out->parts = parts;
  // A view's picture, its distances, and its depths kept for the matte.
  const auto view = [&](const FlyPose& at, float at_fov, Picture16* picture, std::vector<DepthFrame>* depth) {
    mean.Clear();
    if (!ViewSamples(at, at_fov, samples, kStillPartSettleFrames, kStillSampleFrames, &mean, error, depth, &out->no_depth) ||
        !mean.Mean(&picture->rgb)) {
      return false;
    }
    picture->width = mean.width();
    picture->height = mean.height();
    if (!depth || depth->empty() || !layers.depth) return true;
    char broke[kWhyRoom] = "";
    if (!RunWork([&] {
          Plane metres;
          if (DepthPlane(*depth, picture->width, picture->height, &metres)) out->metres.push_back(std::move(metres));
        }, broke)) {
      out->DropDepths(broke);
    }
    if (!layers.Cuts()) *depth = {};
    return true;
  };
  const bool reads_depth = layers.depth || layers.Cuts();
  // One without the other is no use: with one view's distances missing, those of the others are let go.
  const auto drop_depths = [&](const char* why) {
    for (std::vector<DepthFrame>& one : depths) one = {};
    out->DropDepths(why);
  };
  // Where memory is short the picture is taken once more without the distances.
  const auto view_of = [&](const FlyPose& at, float at_fov, Picture16* picture, std::vector<DepthFrame>* depth) {
    const bool holds = reads_depth && out->no_depth.empty();
    const int done = g_still_done.load();
    bool drawn = false;
    char broke[kWhyRoom] = "";
    if (!RunWork([&] { drawn = view(at, at_fov, picture, depth); }, broke)) {
      drawn = false;
      *error = broke;
    }
    if (!drawn && holds && error->find(kNoMemory) != std::string::npos) {
      drop_depths(kNoMemory);
      error->clear();
      g_still_done.store(done);
      if (!RunWork([&] { drawn = view(at, at_fov, picture, nullptr); }, broke)) *error = broke;
    }
    if (!out->no_depth.empty()) drop_depths("");
    return drawn;
  };
  // The whole view first: the still itself when it has no parts, and what the parts' light is matched to.
  bool ok = view_of(pose, fov, &out->whole, reads_depth && parts <= 1 ? &depths[0] : nullptr);
  if (ok && parts > 1) {
    const float aspect = static_cast<float>(out->whole.width) / static_cast<float>(std::max(1u, out->whole.height));
    out->plan = PlanStillParts(pose, fov, aspect, parts, kStillPartOverlap);
    for (size_t i = 0; ok && i < out->plan.size(); ++i) {
      Picture16 picture;
      ok = view_of(out->plan[i].pose, out->plan[i].fov, &picture, reads_depth ? &depths[i] : nullptr);
      out->pictures.push_back(std::move(picture));
    }
  }
  LayerChoice left = layers;
  if (!out->no_depth.empty()) left.green = left.matte = false;
  if (ok && left.Hides()) {
    // No memory for it, or anything else in the way of it, costs the layers and not the still.
    char broke[kWhyRoom] = "";
    if (!RunWork([&] { ViewsWithoutThem(out, left, samples, &depths, &out->no_cut); }, broke)) out->no_cut = broke;
    if (!out->no_cut.empty()) out->DropCuts();
    out->moved = MovedApart(game_clock::WorldSeconds() - world_before, g_world_crept.load() - crept_before);
    if (out->moved > 0) log::Line("still: the world went on by %.3f s between the views with the people and without", out->moved);
    if (ExportStopped()) {
      ok = false;
      *error = "it was stopped";
    }
  }
  // The camera back where it was, and the world and the grade to the film.
  ForcePose(pose, fov);
  WaitForPresents(overlay::PresentCount(), 2, 2.0);
  Unforce();
  {
    FilmLock lock(g_mutex);
    if (fly::Get().flying) {
      const float angles[3] = {pose.yaw, pose.pitch, pose.roll};
      fly::Place(pose.position, angles, fov);
    }
  }
  g_still_views.store(false);
  g_still_taking.store(false, std::memory_order_release);
  g_grade_raw.store(false, std::memory_order_release);
  g_still_in_parts.store(false, std::memory_order_release);
  return ok;
}

bool WriteStillPicture(const std::string& path, StillFormat format, const uint16_t* pixels, uint32_t width, uint32_t height,
                       uint32_t stride, std::string* why) {
  const std::wstring file = std::filesystem::u8path(path).wstring();
  if (format == StillFormat::Png16) return WritePng16File(file, pixels, width, height, stride, why);
  std::vector<uint8_t> narrow;
  NarrowRgb16(pixels, width, height, stride, &narrow);
  return WritePngFile(file, narrow.data(), width, height, width, why);
}

// A finished still's layers, each beside it at its size (`width` x `height`, `format`) and with its look: `picture` is it
// joined and not graded. What was written is in `made`; one that could not be, in `why`.
void WriteLayers(const std::string& path, const LayerChoice& layers, StillFormat format, const Grade& grade, unsigned frame, bool portrait,
                 uint32_t width, uint32_t height, StillViews* views, Picture16* picture, LayerChoice* made, std::string* why) {
  const auto missing = [&](Layer layer, const std::string& reason) {
    if (why->find(reason) == std::string::npos) *why += (why->empty() ? "" : "; ") + reason;
    log::Line("still: no %s: %s", LayerFileWord(layer), reason.c_str());
  };
  const auto write_picture = [&](Layer layer, const Picture16& full) {
    // Never read past its end: every layer is as large as the still.
    if (full.width < width || full.height < height || full.rgb.size() != static_cast<size_t>(full.width) * full.height * 3) {
      missing(layer, "the picture changed its size");
      return;
    }
    std::vector<uint16_t> smaller;
    const bool shrinks = width < full.width || height < full.height;
    if (shrinks) ShrinkRgb16(full.rgb.data(), full.width, full.height, full.width, width, height, &smaller);
    const std::string file = LayerPath(path, layer);
    std::string error;
    if (WriteStillPicture(file, format, shrinks ? smaller.data() : full.rgb.data(), width, height, shrinks ? width : full.width, &error)) made->Set(layer, true);
    else missing(layer, "it could not be written (" + error + ")");
  };
  const auto write_plane = [&](Layer layer, const Plane& full, bool nearest, float white) {
    Plane smaller;
    const bool shrinks = width < full.width || height < full.height;
    if (shrinks) ShrinkPlane(full, width, height, nearest, &smaller);
    Plane16 coded;
    CodePlane(shrinks ? smaller : full, white, &coded);
    const std::string file = LayerPath(path, layer);
    std::string error;
    if (WriteGrey16PngFile(std::filesystem::u8path(file).wstring(), coded.value.data(), coded.width, coded.height, coded.width, &error)) {
      made->Set(layer, true);
      return true;
    }
    missing(layer, "it could not be written (" + error + ")");
    return false;
  };
  if (layers.depth) {
    Plane metres;
    if (!views->no_depth.empty()) {
      missing(Layer::Depth, views->no_depth);
    } else if (!views->Join(&views->metres, true, &metres)) {
      missing(Layer::Depth, "the views' depths could not be joined");
    } else {
      BendPlane(grade.fisheye, portrait, true, &metres);
      if (write_plane(Layer::Depth, metres, true, layers.far_metres)) {
        // Its far end in words: the picture alone does not say it.
        const std::string file = LayerPath(path, Layer::Depth);
        std::ofstream note(std::filesystem::u8path(LayerNotePath(file)), std::ios::binary | std::ios::trunc);
        note << DepthNote(FileNameOf(file), layers.far_metres);
        if (!note.flush()) missing(Layer::Depth, "the note beside it could not be written");
      }
    }
  }
  if (!layers.Hides()) return;
  const std::string no_cut = !views->no_cut.empty() ? views->no_cut : layers.Cuts() ? views->no_depth : std::string();
  Plane matte;
  Picture16 clean;
  const bool cut = layers.Cuts() && no_cut.empty() && views->Join(&views->mattes, false, &matte);
  const bool plate = layers.Plate() && views->no_cut.empty() && views->Join(true, &clean);
  if (cut && std::none_of(matte.value.begin(), matte.value.end(), [](float there) { return there > 0; })) {
    *why += std::string(why->empty() ? "" : "; ") + "none of the people cut out are in the picture";
  }
  if (layers.green) {
    if (cut && plate && OffThePlate(*picture, clean, matte, picture)) {
      GradePicture(grade, frame, picture, portrait, views->parts);
      Plane bent = matte;
      BendPlane(grade.fisheye, portrait, false, &bent);
      if (LayOnGreen(bent, picture)) write_picture(Layer::Green, *picture);
    } else {
      missing(Layer::Green, !no_cut.empty() ? no_cut : picture->rgb.empty() ? kNoMemory : "the views could not be joined");
    }
  }
  *picture = {};
  if (layers.matte) {
    if (cut) {
      BendPlane(grade.fisheye, portrait, false, &matte);
      write_plane(Layer::Matte, matte, false, 1.0f);
    } else {
      missing(Layer::Matte, no_cut.empty() ? "the views could not be joined" : no_cut);
    }
  }
  matte = {};
  if (layers.clean) {
    if (plate) {
      GradePicture(grade, frame, &clean, portrait, views->parts);
      write_picture(Layer::Clean, clean);
    } else {
      missing(Layer::Clean, !views->no_cut.empty() ? views->no_cut : "the views could not be joined");
    }
  }
}

// And its overlays, each alone and the picture without them (`bare`, graded, empty where there was no memory for it), at the
// film's moment `at`. The pictures they lie on are `full_width` x `full_height`. `files`: what was written.
void WriteOverlayStills(const std::string& path, StillFormat format, double at, const Grade& grade, bool portrait, uint32_t full_width,
                        uint32_t full_height, uint32_t width, uint32_t height, Picture16* bare, std::vector<std::string>* files,
                        std::string* why, std::string* less) {
  std::string error;
  const auto missing = [&](const std::string& reason) {
    *why += (why->empty() ? "" : "; ") + reason;
    log::Line("still: its overlays: %s", reason.c_str());
  };
  const int frame = static_cast<int>(std::floor(at));
  const std::vector<OverlayTrack> tracks = OverlayTracksNow(frame, frame, &error);
  if (!error.empty()) missing("no overlays: " + error);
  if (tracks.empty()) return;
  const auto written = [&](const std::string& word, const std::string& file, bool ok) {
    if (ok) files->push_back(file);
    else missing("no " + word + ": it could not be written (" + error + ")");
  };
  if (bare->rgb.empty()) {
    missing(std::string("no picture without overlays: ") + kNoMemory);
  } else {
    if (width < full_width || height < full_height) {
      std::vector<uint16_t> smaller;
      ShrinkRgb16(bare->rgb.data(), full_width, full_height, full_width, width, height, &smaller);
      bare->rgb = std::move(smaller);
    }
    const std::string file = OverlayStillPath(path, kBareWord);
    written(std::string("picture ") + kBareWord, file, WriteStillPicture(file, format, bare->rgb.data(), width, height, width, &error));
  }
  *bare = {};
  for (const OverlayTrack& track : tracks) {
    if (track.ground == OverlayGround::None) continue;
    Picture16 picture;
    Plane cover;
    if (!DrawOverlayAlone(track, OverlayTrackNow(track, at, grade), portrait, full_width, full_height, width, height, &picture, &cover, &error)) {
      missing("no layer of " + track.title + ": " + error);
      continue;
    }
    const std::string file = OverlayStillPath(path, track.word);
    if (track.ground != OverlayGround::Cut) {
      written(track.word, file, WriteStillPicture(file, format, picture.rgb.data(), width, height, width, &error));
      continue;
    }
    Plane16 covers;
    CodePlane(cover, 1.0f, &covers);
    std::vector<uint16_t> rgba(covers.value.size() * 4);
    for (size_t i = 0; i < covers.value.size(); ++i) {
      std::copy_n(picture.rgb.data() + i * 3, 3, rgba.data() + i * 4);
      rgba[i * 4 + 3] = covers.value[i];
    }
    written(track.word, file, WriteCutPng16File(std::filesystem::u8path(file).wstring(), rgba.data(), width, height, width, &error));
  }
  if (const std::string none = OverlayTracksNote(tracks, true); !none.empty()) missing(none);
  *less = OverlayTracksNote(tracks, false);
}

// File > Export still (core/still_settings.h): the game's next frame, without the editor, at 16 bits
// a channel or 8, made smaller when asked; or made finer of several (TakeFinerStill), its layers beside it. On its own
// thread.
void TakeStill(const std::string& path, StillSettings settings) {
  using Clock = std::chrono::steady_clock;
  bool portrait = false, phone = false, no_overlays_there = false;
  // ReShade draws its effects for the whole screen: a border, grain or a blur in each part would not be the whole picture's.
  const bool in_one = settings.parts > 1 && reshade::Effects();
  if (in_one) settings.parts = 1;
  {
    FilmLock lock(g_mutex);
    if (const Item* camera = CameraInUse()) {
      portrait = camera->phone_portrait;
      phone = camera->phone_overlay;
      // A viewfinder drawn into every tile would be repeated in the join.
      if (portrait && camera->phone_overlay) settings.parts = 1;
      // And it is part of every frame: those of a glass would smear it.
      if (camera->phone_overlay && settings.lens > 0) {
        settings.lens = 0;
        log::Line("still: with the phone's viewfinder it is not taken through the real lens");
      }
    }
    if (settings.layers.overlays && g_doc && g_doc->shot().overlays.empty()) {
      settings.layers.overlays = false;
      no_overlays_there = !settings.layers.Any();   // said where nothing else was asked for
    }
  }
  const Clock::time_point began = Clock::now();
  g_still_early.store(false);
  std::string error;
  if (g_exporting.load()) error = "a video is being made";
  else WaitForTheLut();
  const uint32_t passed_before = g_frames_passed.load(std::memory_order_relaxed);
  overlay::Stats stats;
  std::vector<uint16_t> deep, spare;
  std::string why;
  uint32_t picture_width = 0, picture_height = 0;
  LayerChoice& layers = settings.layers;
  std::string no_layers;       // why one asked for is missing
  if (no_overlays_there) no_layers = "the film has no overlays";
  LayerChoice layers_made;
  if (layers.depth || layers.Cuts()) {
    no_layers = NoDepthHere();
    if (!no_layers.empty()) {
      LayerChoice asked = layers;
      asked.clean = asked.overlays = false;   // those are made all the same
      no_layers = "no " + LayersWords(asked) + ": " + no_layers;
      layers.depth = layers.green = layers.matte = false;
    }
  }
  StillViews views;
  Picture16 plain;   // the picture before its grade, for the green screen
  Picture16 bare;    // and before its overlays
  double at = 0;     // of the film
  std::vector<std::string> overlay_files;
  std::string overlays_less;
  Grade grade;
  unsigned frame = 0;
  // The still goes before its layers: what there is no memory for is done once more without what they are made of.
  const auto with_room = [&](const auto& work) {
    char broke[kWhyRoom] = "";
    if (RunWork(work, broke)) return;
    if (layers.Any()) {
      plain = bare = {};
      views.DropLayers(broke);
      if (RunWork(work, broke)) return;
    }
    error = broke;
  };
  AtEnd no_overlays(NoOverlaysLater);
  if (error.empty() && Sampled(settings)) {
    Picture16 picture;
    OverlaysLater();
    StillSettings taken = settings;
    if (phone && !g_overlays_later.load() && taken.parts > 1) {
      taken.parts = 1;   // the viewfinder is drawn into every view then
      log::Line("still: with the phone's viewfinder in every view it is made of one");
    }
    if (!TakeFinerStill(taken, &views, &grade, &at, &frame, &why)) {
      error = why;
    } else {
      bool joined = false;
      with_room([&] { joined = views.Join(false, &picture); });
      if (error.empty() && !joined) error = "the views could not be joined";
    }
    if (error.empty()) {
      if (layers.green && views.no_cut.empty() && views.no_depth.empty() && !RunWork([&] { plain = picture; })) plain = {};
      with_room([&] { GradePicture(grade, frame, &picture, portrait, views.parts); });
      if (error.empty() && layers.overlays && !RunWork([&] { bare = picture; })) bare = {};
      if (error.empty() && !bare.rgb.empty() && !LayViewfinder(at, portrait, &bare, &why)) bare = {};
      if (error.empty() && !LayOverPicture(at, grade, portrait, &picture, &why)) error = "its overlays could not be drawn (" + why + ")";
      deep = std::move(picture.rgb);
      picture_width = picture.width;
      picture_height = picture.height;
    }
  } else if (error.empty()) {
    const interface_layer::LeftOut no_hud(settings.hide_interface);
    // A playing film's still is of this moment, and so is one of a world that runs (a scene tried from the browser). Any
    // other is of the view as it is now, held while it settles: the person may fly on meanwhile.
    bool holds = false;
    {
      FilmLock lock(g_mutex);
      holds = g_doc && !g_doc->playing() && fly::Get().flying && (g_world_stood || g_stride.warming);
    }
    // By the second tick the camera is where a Look through or a seek just asked for puts it, and the focus view is off.
    if ((holds || (g_focus_shown.load() && fly::Get().flying)) && !WaitForTicks(2)) {
      error = "the game's scripts stand still";
    } else if (holds) {
      ForcePose(SeenNow().pose, fly::Get().fov);
      g_still_held.store(true, std::memory_order_release);
      SettleBeforeExport();
      if (!fly::Get().flying) error = "the free camera was left";
    }
    const bool flew = fly::Get().flying;
    if (ExportStopped()) {
      error = "it was stopped";
    } else if (!error.empty()) {
      // said below
    } else if (ReadSteadyFrame(&stats, &deep, &spare, &why)) {
      picture_width = stats.width;
      picture_height = stats.height;
      // It may have waited for the picture's look (plugin/grade_pipelines.h).
      if (ExportStopped()) error = "it was stopped";
      else if (flew && !fly::Get().flying) error = "the free camera was left";
    } else {
      error = "the frame could not be read (" + why + ")";
    }
    if (holds) {
      Unforce();
      g_still_held.store(false, std::memory_order_release);
    }
  }
  if (!error.empty() || !layers.overlays) no_overlays.Now();
  uint32_t width = 0, height = 0;
  if (error.empty()) {
    StillSettings finished = settings;
    finished.parts = 1;  // any tiles have already been joined
    const StillPlan size = PlanStill(finished, picture_width, picture_height, portrait);
    width = size.width;
    height = size.height;
    std::error_code made;
    const std::filesystem::path file = std::filesystem::u8path(path);
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), made);
    bool written = false;
    with_room([&] {
      const uint16_t* pixels = deep.data();
      uint32_t stride = picture_width;
      std::vector<uint16_t> smaller;
      if (width < picture_width || height < picture_height) {
        ShrinkRgb16(deep.data(), picture_width, picture_height, picture_width, width, height, &smaller);
        pixels = smaller.data();
        stride = width;
      }
      written = WriteStillPicture(path, settings.format, pixels, width, height, stride, &why);
    });
    if (error.empty() && !written) error = "it could not be written (" + why + ")";
  }
  LayerChoice there_before;   // the layers of an earlier still of that name
  if (error.empty() && layers.Any()) {
    deep = {};
    spare = {};
    for (const Layer layer : kLayers) {
      std::error_code ignored;
      there_before.Set(layer, std::filesystem::exists(std::filesystem::u8path(LayerPath(path, layer)), ignored));
    }
    // The still is safe: what goes wrong from here on costs a layer.
    char broke[kWhyRoom] = "";
    std::string missing;
    if (layers.overlays && !RunWork([&] {
          WriteOverlayStills(path, settings.format, at, grade, portrait, picture_width, picture_height, width, height, &bare, &overlay_files, &missing, &overlays_less);
        }, broke)) {
      missing += (missing.empty() ? "" : "; ") + std::string(broke);
    }
    layers_made.overlays = !overlay_files.empty();
    LayerChoice others = layers;
    others.overlays = false;
    if (layers.overlays && !layers_made.overlays && missing.empty() && !others.Any()) missing = "no overlay shows at this moment of the film";
    bare = {};
    no_overlays.Now();   // the graphics card has the room again
    if (!RunWork([&] {
          WriteLayers(path, layers, settings.format, grade, frame, portrait, width, height, &views, &plain, &layers_made, &missing);
        }, broke)) {
      missing += (missing.empty() ? "" : "; ") + std::string(broke);
    }
    if (!missing.empty()) no_layers += (no_layers.empty() ? "" : "; ") + missing;
  }
  const bool moved = layers_made.Hides() && views.moved > 0;   // of another moment than the picture then
  char apart[128] = "";
  if (moved) {
    std::snprintf(apart, sizeof(apart), " The world moved on by %.2f s between the picture and its views without the people.",
                  std::max(0.01, views.moved));
  }
  const bool soft = layers_made.Cuts() && views.disc > kSoftDisc;
  LayerChoice replaced, stale;
  for (const Layer layer : kLayers) {
    if (there_before.Has(layer)) (layers_made.Has(layer) ? replaced : stale).Set(layer, true);
  }
  char detail[160];
  std::snprintf(detail, sizeof(detail), " (%u x %u, %d bits a channel; it took %.1f s)", width, height,
                settings.format == StillFormat::Png16 ? 16 : 8, std::chrono::duration<double>(Clock::now() - began).count());
  const bool stopped = !error.empty() && g_still_cancel.load();
  const std::string without = WithoutOverlays(Sampled(settings));
  const bool early = g_still_early.load();
  std::lock_guard<std::mutex> lock(g_still_mutex);
  g_still_running.store(false);
  g_still.busy = false;
  g_still.failed = !error.empty() && !stopped;
  const std::string where = SavedWhere(path, ui::StillsFolder(), "Documents\\GTA6 Director\\Stills");
  g_still.note = stopped         ? std::string("Stopped: no still was saved.")
                 : error.empty() ? "Saved the still " + FileNameOf(path) + " " + where + detail +
                                       (layers_made.Any() ? ", and beside it its " + LayersWords(layers_made) : "") + "." +
                                       (no_layers.empty() ? "" : " Not all its layers: " + no_layers + ".") + apart +
                                       (early ? " The game was still loading this place, and parts of it may be missing, such as a "
                                                "road: take it again in a minute or two." : "") +
                                       (soft ? " Depth of field blurs some of those cut out, and a matte's edges are sharp: turn it "
                                               "off, or focus on them, for a clean cut." : "") +
                                       (replaced.Any() ? " It replaced an earlier still's " + LayersWords(replaced) + "." : "") +
                                       (stale.Any() ? " An earlier still's " + LayersWords(stale) + " is left beside it." : "") +
                                       (in_one ? " It is one view and not several joined: ReShade's effects need the whole picture." : "") +
                                       (overlays_less.empty() ? "" : " " + overlays_less) + without
                                 : "The still could not be saved: " + error + ".";
  g_still.path = error.empty() ? path : std::string();
  g_still.layers.clear();
  for (const Layer layer : kLayers) {
    if (error.empty() && layer != Layer::Overlays && layers_made.Has(layer)) g_still.layers.push_back(LayerPath(path, layer));
  }
  if (error.empty()) g_still.layers.insert(g_still.layers.end(), overlay_files.begin(), overlay_files.end());
  g_still.partly = error.empty() && (!no_layers.empty() || moved || early);
  ++g_still.serial;
  log::Line("still: %s (%u frames passed over, their light unsteady)", g_still.note.c_str(),
            g_frames_passed.load(std::memory_order_relaxed) - passed_before);
}

// A still that ended in the middle (no memory): the camera, the grade and the lens let go of as it would have done, and
// why is said. With g_still_mutex held.
void StillBrokeLocked(const char* why) {
  g_still_views.store(false);
  if (!g_exporting.load()) {   // else they are the video's
    Unforce();
    g_still_taking.store(false, std::memory_order_release);
    g_still_held.store(false, std::memory_order_release);
    g_grade_raw.store(false, std::memory_order_release);
    g_still_in_parts.store(false, std::memory_order_release);
    g_export_settles.store(false);
    g_settle_asked.store(false, std::memory_order_release);
  }
  g_still_running.store(false);
  g_still.busy = false;
  g_still.failed = true;
  g_still.partly = false;
  g_still.path.clear();
  g_still.layers.clear();
  ++g_still.serial;
  RunWork([&] {
    g_still.note = std::string("The still could not be saved: ") + why + ".";
    log::Line("still: %s", g_still.note.c_str());
  });
}

// Starts a still on its thread; false when one is being taken.
bool StartStill(const std::string& path, const StillSettings& settings) {
  std::lock_guard<std::mutex> lock(g_still_mutex);
  if (g_still.busy) return false;
  if (g_still_thread.joinable()) g_still_thread.join();
  g_still.busy = true;
  g_still_cancel.store(false);
  g_still_done.store(0);
  g_still_steps.store(0);
  g_still_running.store(true);
  // Not on the caller's: the frame is read on the presenting thread, which may be drawing the call.
  char none[kWhyRoom] = "";
  const bool runs = RunWork([&] {
    g_still_thread = std::thread([path, settings]() {
      char why[kWhyRoom] = "";
      if (RunWork([&] { TakeStill(path, settings); }, why)) return;
      std::lock_guard<std::mutex> done(g_still_mutex);
      StillBrokeLocked(why);
    });
  }, none);
  if (!runs) StillBrokeLocked(none);
  return true;
}

struct VideoEnd {
  bool ok = false, whole = false;
  std::string note;     // the video's: nothing said of its layers
  bool begun = false;   // its file was, and what was left there of an earlier one is gone
};

void VideoDone(const VideoEnd& end, const std::string& note, const LayerChoice& made = {}, const std::string& no_layers = {}) {
  std::lock_guard<std::mutex> lock(g_video_mutex);
  g_video.busy = g_video.layers = false;
  g_video.failed = !end.ok;
  g_video.whole = end.whole;
  g_video.made = made;
  g_video.no_layers = no_layers;
  g_video.note = note;
  ++g_video.serial;
  log::Line("video: %s", note.c_str());
}

// What each frame of a video takes on the clock: the camera is put on the frame, the game draws it
// (the settle, ExportSettings::settle_ms, and kExportFramesEach of its frames), the frame is read and
// encoded. The world makes one step of the picture's length before it and stands (core/exact_step.h); where the game's
// timers cannot be read it runs meanwhile at the speed that moves it one video frame on in that time.
constexpr double kVideoFrameSeconds = 0.12;      // at least
constexpr double kVideoAfterSettle = 0.045;      // read, resize and encode, about

// The video's file: "<name>.mp4", or a folder of "<name> 000001.png" ... and timing.json. A path
// that is a folder of frames has no extension.
struct VideoOut {
  bool png = false;
  bool deep = false;                // png: 16 bits a channel
  std::string path;
  VideoWriter mp4;
  std::vector<int16_t> audio;
  std::vector<double> boundaries;
  int fps = 0;
  bool opened = false;
  uint32_t width = 0, height = 0;   // as written
  std::string stem;                 // png: the frames' name before their number
  std::string name;                 // ... without their folder
  JoinedVideo* joined = nullptr;    // the one video this is a scene of (VideoGoes)
  int scene = 0;
  double fade_out = 0;
  std::unique_ptr<PreviewTaker> preview;   // what the scene's preview is made of
};

bool HardwareOf(const VideoOut& out) { return out.joined ? out.joined->hardware() : !out.png && out.mp4.hardware(); }

// "2026-12-25 21-55-10": the time now, for a file's name.
std::string TimeInAName() {
  const std::time_t seconds = std::time(nullptr);
  std::tm now = {};
  localtime_s(&now, &seconds);
  char stamp[32];
  std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H-%M-%S", &now);
  return stamp;
}

bool OpenVideoOut(VideoOut* out, uint32_t width, uint32_t height, const ExportPlan& plan, const ExportSettings& settings,
                  std::string* error) {
  out->width = width;
  out->height = height;
  if (out->joined) {
    JoinScene scene;
    scene.number = out->scene;
    scene.width = width;
    scene.height = height;
    scene.fps = out->fps = plan.fps;
    scene.frames = plan.frames;
    scene.fade_out = out->fade_out;
    out->opened = out->joined->Begin(scene, error);
    return out->opened;
  }
  if (!FitsWindows(out->png ? out->path + "\\timing.json.saving" : out->path)) {   // the longest there is beside the frames
    *error = "its name and its folder's are too long together for Windows: a shorter name, or another folder";
    return false;
  }
  std::error_code made;
  const std::filesystem::path file = std::filesystem::u8path(out->path);
  if (out->png) {
    std::filesystem::create_directories(file, made);
    if (made) {
      *error = "the folder could not be made (" + made.message() + ")";
      return false;
    }
    out->stem = out->path + "\\" + FramesName(out->path, out->name) + " ";
  } else {
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), made);
    VideoOptions options;
    const int quality = settings.quality == ExportQuality::Good ? 0 : settings.quality == ExportQuality::Best ? 2 : 1;
    options.bits_per_second = VideoBitrate(width, height, static_cast<uint32_t>(plan.fps), quality);
    options.hardware = true;
    options.audio = !out->audio.empty();
    out->fps = plan.fps;
    options.keyframe_every = static_cast<uint32_t>(plan.fps);   // a whole picture every second
    if (!out->mp4.Open(file.wstring(), width, height, static_cast<uint32_t>(plan.fps), options, error)) return false;
  }
  out->opened = true;
  return true;
}

bool WriteVideoFrame(VideoOut* out, const uint8_t* rgb, uint32_t stride, int index, std::string* error) {
  if (out->preview && out->preview->Wants(index)) out->preview->Take(rgb, nullptr, out->width, out->height, stride);
  if (!out->png) {
    if (!out->joined && !out->mp4.Write(rgb, stride, error)) return false;
    if (out->audio.empty()) return !out->joined || out->joined->Write(rgb, stride, nullptr, error);
    // Round absolute sample boundaries so non-divisor frame rates never drift.
    const uint32_t count = out->joined ? out->joined->SamplesAt(index)
                                       : static_cast<uint32_t>(SoundBefore(index + 1, out->fps) - SoundBefore(index, out->fps));
    std::vector<int16_t> pcm(count * 2);
    const double start = out->boundaries[index];
    const double step = (out->boundaries[index + 1] - start) / count;
    for (uint32_t i = 0; i < count; ++i) {
      const double at = start + step * i;
      const size_t j = static_cast<size_t>(at);
      if (2 * j + 3 >= out->audio.size()) break;
      const double fraction = at - static_cast<double>(j);
      for (int c = 0; c < 2; ++c) {
        const auto* p = &out->audio[2 * j + c];
        pcm[2 * i + c] = static_cast<int16_t>(std::lround(p[0] + fraction * (p[2] - p[0])));
      }
    }
    if (index < 3) {
      int peak = 0;
      for (int v : pcm) peak = std::max(peak, std::abs(v));
      log::Line("game sound: at %.1f step %.3f peak %d", start, step, peak);
    }
    return out->joined ? out->joined->Write(rgb, stride, pcm.data(), error) : out->mp4.WriteAudio(pcm.data(), count, error);
  }
  char number[16];
  std::snprintf(number, sizeof(number), "%06d", index + 1);
  return WritePngFile(std::filesystem::u8path(out->stem + number + ".png").wstring(), rgb, out->width, out->height, stride,
                      error);
}

bool WriteVideoFrame16(VideoOut* out, const uint16_t* rgb, uint32_t stride, int index, std::string* error) {
  if (out->preview && out->preview->Wants(index)) out->preview->Take(nullptr, rgb, out->width, out->height, stride);
  char number[16];
  std::snprintf(number, sizeof(number), "%06d", index + 1);
  return WritePng16File(std::filesystem::u8path(out->stem + number + ".png").wstring(), rgb, out->width, out->height, stride,
                        error);
}

bool CloseVideoOut(VideoOut* out, const ExportPlan& plan, int written, double film_fps, double speed, std::string* error) {
  if (!out->opened || out->joined) return true;   // the video goes on with the next scene
  if (!out->png) return out->mp4.Close(error);
  // timing.json beside the frames, for an editing program.
  json::Value timing = json::Value::Object();
  timing.Set("fps", json::Value::Number(plan.fps));
  timing.Set("width", json::Value::Number(out->width));
  timing.Set("height", json::Value::Number(out->height));
  timing.Set("frames", json::Value::Number(written));
  timing.Set("bits", json::Value::Number(out->deep ? 16 : 8));
  timing.Set("first_film_frame", json::Value::Number(plan.first));
  timing.Set("last_film_frame", json::Value::Number(plan.last));
  timing.Set("film_fps", json::Value::Number(film_fps));
  timing.Set("film_speed", json::Value::Number(speed));
  timing.Set("names", json::Value::String(std::filesystem::u8path(out->stem).filename().u8string() + "000001.png"));
  return ui::WriteText(out->path + "\\timing.json", json::Write(timing), error);
}

#include "plugin/video_tracks.inl"
#include "plugin/video_layers.inl"

// --- the scenes' previews (core/scene_preview.h) ---

ScenePreviews g_previews;            // those on disk
std::mutex g_reel_mutex;
PreviewReel g_reel;                      // the open film's, as it was last seen playing
ImTextureID g_preview_texture = nullptr; // where the overlay shows the one the pointer is at
ImTextureID g_stills_texture = nullptr;  // and the small pictures of a list
ScenePreview g_video_preview;            // of the video made last; guarded by g_video_mutex
std::string g_saved_unseen;              // a film saved before it ever played: one picture of it is wanted; by g_reel_mutex
uint64_t g_saved_unseen_serial = 0;      // the open film it is of
constexpr int kOnePicture = -1;          // that picture's slot

// The stretch of the open film its video would be made of, all of it when none can be made, and its preview's gap.
struct PreviewStretch {
  int first = 0, last = 0, gap = 1;
};
PreviewStretch StretchOfTheFilm() {
  static uint64_t serial = 0, revision = 0;
  static int shot = -1;
  static PreviewStretch known;
  if (serial == g_doc->serial() && revision == g_doc->revision() && shot == g_doc->shot_index()) return known;
  serial = g_doc->serial();
  revision = g_doc->revision();
  shot = g_doc->shot_index();
  const Item* camera = CameraInUse();
  ExportSettings settings;
  TakeCaptureRange(g_doc->shot(), &settings);
  const ExportPlan plan = PlanExport(settings, SourceOf(g_doc->film(), shot, camera ? camera->id : 0));
  known.first = plan.ok ? plan.first : 0;
  known.last = plan.ok ? plan.last : std::max(0, g_doc->shot().length - 1);
  known.gap = PreviewGap(known.last - known.first + 1, std::max(1, g_doc->film().fps));
  return known;
}

// On the presenting thread, some frames after PictureForPreview asked for it.
void TakePictureForPreview(const overlay::ScrubCaptureMeta& meta, std::vector<uint8_t>&& raw, size_t row_pitch) {
  const uint32_t width = meta.width / 2, height = meta.height / 2;
  if (!width || !height || raw.size() < row_pitch * meta.height) return;
  const bool ten = meta.dxgi_format == kDxgiFormatR10G10B10A2Unorm;
  const bool blue_first = meta.dxgi_format == kDxgiFormatB8G8R8A8Unorm || meta.dxgi_format == kDxgiFormatB8G8R8A8UnormSrgb;
  std::vector<uint8_t> small(static_cast<size_t>(width) * height * 4, 255);
  const auto add = [&](const uint8_t* at, uint32_t* sum) {
    uint32_t pixel;
    std::memcpy(&pixel, at, 4);
    for (int c = 0; c < 3; ++c) sum[c] += ten ? (pixel >> (10 * c) & 1023u) >> 2 : pixel >> (8 * (blue_first ? 2 - c : c)) & 255u;
  };
  for (uint32_t y = 0; y < height; ++y) {
    const uint8_t* above = raw.data() + row_pitch * (2 * y);
    uint8_t* to = small.data() + static_cast<size_t>(y) * width * 4;
    for (uint32_t x = 0; x < width; ++x, above += 8, to += 4) {
      uint32_t sum[3] = {2, 2, 2};
      add(above, sum);
      add(above + 4, sum);
      add(above + row_pitch, sum);
      add(above + row_pitch + 4, sum);
      for (int c = 0; c < 3; ++c) to[c] = static_cast<uint8_t>(sum[c] / 4);
    }
  }
  auto bc1 = std::make_shared<std::vector<uint8_t>>();
  if (!EncodeBc1FromSurface(small.data(), static_cast<size_t>(width) * 4, width, height, kDxgiFormatR8G8B8A8Unorm, bc1.get())) return;
  std::lock_guard<std::mutex> lock(g_reel_mutex);
  if (meta.frame == kOnePicture) {
    ScenePreview one;
    one.width = width;
    one.height = height;
    one.frames.push_back(std::move(bc1));
    // It may have come to a better one meanwhile: from its video, with the editor hidden all along.
    if (!g_saved_unseen.empty() && meta.doc_serial == g_saved_unseen_serial && !ui::FileExists(PreviewPathOf(g_saved_unseen)))
      g_previews.Put(g_saved_unseen, std::move(one));
    g_saved_unseen.clear();
    return;
  }
  g_reel.Take(meta.doc_serial, meta.camera_id, static_cast<int>(meta.pass_id), meta.frame, width, height, std::move(bc1));
}

// The open film was saved to `path`: with what was last seen of it, or with what its file had. g_mutex is held.
void KeepPreview(const std::string& path, const std::string& before) {
  const PreviewStretch stretch = StretchOfTheFilm();
  ScenePreview seen;
  {
    std::lock_guard<std::mutex> lock(g_reel_mutex);
    seen = g_reel.Of(g_doc->serial(), g_doc->shot_index(), stretch.first, stretch.last, std::max(1, g_doc->film().fps));
  }
  // A moment of it seen is less than all of it seen before.
  const int whole = (stretch.last - stretch.first) / stretch.gap + 1;
  const bool has = ui::FileExists(PreviewPathOf(path)), had = !before.empty() && ui::FileExists(PreviewPathOf(before));
  if (!seen.frames.empty() && (static_cast<int>(seen.frames.size()) * 2 >= whole || !(has || had))) {
    g_previews.Put(path, std::move(seen));
  } else if (had) {
    g_previews.Copy(before, path);
  } else if (!has) {
    std::lock_guard<std::mutex> lock(g_reel_mutex);
    g_saved_unseen = path;
    g_saved_unseen_serial = g_doc->serial();
  }
}

// A video of the open film is whole: what it shows is the film's preview, there and then if the film is as its file
// has it, else when it is saved. A queue's scene is seen to by MakeQueued.
void KeepVideosPreview(const ExportPlan& plan, const PreviewTaker& taker) {
  ScenePreview made = taker.Made();
  if (made.frames.empty()) return;
  if (g_queue_runs.load()) {
    std::lock_guard<std::mutex> lock(g_video_mutex);
    g_video_preview = std::move(made);
    return;
  }
  FilmLock lock(g_mutex);
  if (!g_doc) return;
  {
    std::lock_guard<std::mutex> reel(g_reel_mutex);
    const PreviewStretch stretch = StretchOfTheFilm();
    if (stretch.first == plan.first && stretch.last == plan.last) {
      g_reel.Fill(g_doc->serial(), g_doc->shot_index(), plan.first, std::max(1, static_cast<int>(std::lround(taker.gap() * plan.step))), made);
    }
  }
  if (!g_doc->dirty()) g_previews.Put(g_doc->file_path(), std::move(made));
}

ui::PreviewNow PreviewShown(const std::string& film, double since) {
  ui::PreviewNow now;
  std::shared_ptr<const ScenePreview> preview;
  uint64_t id = 0;
  const ScenePreviews::State state = g_previews.Find(film, &preview, &id);
  now.state = state == ScenePreviews::State::Ready ? ui::PreviewNow::State::Ready
              : state == ScenePreviews::State::Reading ? ui::PreviewNow::State::Reading
                                                           : ui::PreviewNow::State::None;
  if (!preview) return now;
  const int frame = PreviewFrameAt(*preview, since);
  overlay::SetRamPreviewFrame(preview->frames[static_cast<size_t>(frame)], preview->width, preview->height, id * 4096 + static_cast<uint64_t>(frame) + 1);
  now.texture = g_preview_texture;
  now.aspect = static_cast<float>(preview->width) / static_cast<float>(preview->height);
  now.seconds = preview->seconds;
  return now;
}

ui::SmallPicture SmallPictureShown(const std::string& film) {
  if (switched_off::Is(SwitchedPart::ScenePictures)) return {};
  int place = 0;
  if (g_previews.Still(film, &place) != ScenePreviews::State::Ready) return {};
  uint64_t id = 0;
  const Bc1Frame sheet = g_previews.StillSheet(&id);
  overlay::SetStillSheet(sheet, kStillSheetWidth, kStillSheetHeight, id);
  ui::SmallPicture picture;
  picture.texture = g_stills_texture;
  StillUv(place, &picture.uv0.x, &picture.uv1.x);
  return picture;
}

bool InTheBackground(std::function<void()> work) { return g_previews.Work(std::move(work)); }

// File > Export video (core/export_settings.h): the film from its first frame to its last, a frame
// at a time. The camera is put where its path has it at each frame, the game draws that, and the
// frame is read without the editor and written. On its own thread. With `layers` it makes those that need no other view
// too; and `again` they are all it makes, from the same film without the people and vehicles they cut out.
VideoEnd WriteVideo(const VideoGoes& into, ExportSettings settings, VideoLayers* layers) {
  using Clock = std::chrono::steady_clock;
  const std::string& path = into.path;
  const uint32_t passed_before = g_frames_passed.load(std::memory_order_relaxed);
  const bool again = layers && layers->second();
  if (again) settings.game_audio = false;
  ExportPlan plan;
  int film_fps = 60;
  double speed = 1.0;   // of the film: at 0.25 each frame of the video is a quarter of one of the film
  double time_before = 0;
  bool on_path = false; // the camera has keys: it is put on its path at each frame
  bool portrait = false;
  float shake = 0, shake_pace = 1;   // held by hand (core/handheld.h)
  uint32_t shake_seed = 0;
  FreePose own;         // the director's own camera, to go back to when the view is not the film's
  std::vector<SpeedKey> speed_keys;
  Shot freezes;   // the shot's, alone: where its scene stands while the cameras go on
  std::string error;
  bool still_busy = false;
  {
    std::lock_guard<std::mutex> lock(g_still_mutex);
    still_busy = g_still.busy;
  }
  // Everything back as it was, however this ends: the world's speed, the grade, the camera, the playhead.
  AtEnd at_end([&] {
    NoOverlaysLater();
    if (!g_exporting.load()) return;
    g_export_scale.store(-1.0f);
    g_grade_raw.store(false, std::memory_order_release);
    g_still_in_parts.store(false, std::memory_order_release);
    g_export_settles.store(false);
    g_settle_asked.store(false, std::memory_order_release);
    if (again) ShowThemAgain();
    FilmLock lock(g_mutex);
    g_layer_follows.reset();
    g_step = VideoStep{};
    g_sound_pass = SoundPass{};
    g_phone_export_seconds.store(-1);
    g_phone_export_fov.store(0);
    g_exporting.store(false);
    g_video_waits.store(false);
    g_video_opens.store(false);
    g_place_given_up.store(false);
    g_pictures_from.store(0);
    Unforce();
    if (g_doc) {
      g_doc->SetTime(time_before);
      g_placed_time = -1;
      Apply();
      if (own.kept && fly::Get().flying) fly::Place(own.position, own.angles, own.fov);
    }
  });
  {
    FilmLock lock(g_mutex);
    Ensure();
    ExportSource source;
    source.film_fps = std::max(1, g_doc->film().fps);
    source.film_speed = g_doc->speed();
    source.film_length = g_doc->shot().length;
    const Item* camera = CameraInUse();
    if (camera) source.camera_keys.assign(camera->keys.begin(), camera->keys.end());
    if (camera) {
      source.portrait = portrait = camera->phone_portrait;
      source.viewfinder = camera->phone_overlay;
      if (source.viewfinder && settings.lens > 0) {
        settings.lens = 0;
        settings.separate = false;   // its place was chosen without a folder for them
        log::Line("video: with the phone's viewfinder it is not taken through the real lens");
      }
      shake = camera->shake;
      shake_pace = camera->shake_pace;
      shake_seed = static_cast<uint32_t>(camera->id);
    }
    // A player view goes from its first moment to its last.
    if (int first = 0, last = 0; camera && IsPlayerView(*camera) && CameraSpan(*camera, &first, &last)) source.camera_keys = {first, last};
    std::sort(source.camera_keys.begin(), source.camera_keys.end());
    plan = PlanExport(settings, source);
    if (!plan.ok) {
      error = plan.problem;
    } else if (!fly::Get().flying) {
      error = "the free camera is off";
    } else if (still_busy) {
      error = "a still is being taken";
    } else if (layers && !layers->SameFilm()) {
      error = "the film was changed since";
    } else {
      g_video_waits.store(true);
      g_video_played.store(false);
      g_export_scale.store(0.0f);
      time_before = g_doc->time();
      g_exporting.store(true);   // from here, until everything is put back (at_end)
      film_fps = source.film_fps;
      speed = source.film_speed;
      on_path = !source.camera_keys.empty() ||
                (camera && !IsPlayerView(*camera) && RigsSubject(*camera) && camera->rig == CameraRig::Eyes);
      speed_keys = g_doc->shot().speed_keys;
      freezes.freezes = g_doc->shot().freezes;
      g_doc->Stop();
      const std::string without = PeopleNotMade();
      if (g_ui && !without.empty() && !again && !g_queue_runs.load()) {   // the queue says it by its scene
        g_ui->Notify("The game did not make " + without + " of this film: the video is made without them.", 2);
      }
      Apply(false);   // the path, as the keys are now
      if (!g_doc->looking_through()) {
        const fly::State view = fly::Get();
        own.kept = true;
        for (int i = 0; i < 3; ++i) own.position[i] = view.position[i];
        own.angles[0] = view.yaw;
        own.angles[1] = view.pitch;
        own.angles[2] = view.roll;
        own.fov = view.fov;
      }
      if (layers) layers->OwnCamera(&own);
    }
  }
  if (!error.empty()) {
    if (error.back() == '.') error.pop_back();
    if (again) layers->Close(0, error, film_fps, speed);
    return {false, false, "No video: " + error + "."};
  }
  const interface_layer::LeftOut no_hud(settings.hide_interface);
  const FlyPose held_view = [] {
    const fly::State view = fly::Get();
    FlyPose p;
    for (int k = 0; k < 3; ++k) p.position[k] = view.position[k];
    p.yaw = view.yaw;
    p.pitch = view.pitch;
    p.roll = view.roll;
    return p;
  }();
  const float held_fov = fly::Get().fov;
  // The camera at a moment of the film: on its path (and its hand-held shake), or where it was.
  const auto view_at = [&](double at, FlyPose* pose, float* fov) {
    if (!on_path) {
      *pose = held_view;
      *fov = held_fov;
      return true;
    }
    if (!SampleCameraLocked(g_doc->shot(), CameraInUse(), at, film_fps, pose, fov)) return false;
    *pose = WithHandheld(*pose, HandheldAt(shake, shake_pace, at / film_fps, shake_seed));
    return true;
  };
  // The first view and moment. The place, and who is near enough to be dressed, are those there from here on, and the camera
  // is out of the person's hands.
  const auto at_first = [&] {
    WaitForThrows();
    FilmLock lock(g_mutex);   // from here on the scenery is what the film has at its first moment (KeepScenery)
    FlyPose pose;
    float fov = 0;
    if (!fly::Get().flying || !view_at(plan.first, &pose, &fov)) {
      error = "the camera path could not be read";
      return false;
    }
    ForcePose(pose, fov);
    g_doc->SetTime(plan.first);
    Apply(false);
    return true;
  };
  // Its place and its people as the film has them before its sound, which a game that loads plays too slowly: right after
  // the game started their looks and clothes can take a minute or two. (The queue has waited for more: SceneWaitsFor.)
  g_place_given_up.store(false);
  g_asked_again.store(false);
  if (at_first()) {
    if (again) {
      FilmLock lock(g_mutex);
      g_layer_follows = settings.layers;
      g_layer_hidden = CutOutNow(settings.layers);
      g_layer_hides.store(true, std::memory_order_release);
      if (g_clock_runs) g_hour_wish = layers->hour();   // the day went on with the film the first time
    }
    const auto began = std::chrono::steady_clock::now();
    g_export_settles.store(true);
    WaitForPlace();
    if (const double place = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count(); place > 0.5) log::Line("export: waited %.1f s for its place to load", place);
    WaitForBodies();
    vehicles::AskLayersAgain();
    const bool dressed = WaitForDressed();
    g_export_settles.store(false);
    if (!again && !g_queue_runs.load()) {   // the queue says it by its scene
      FilmLock lock(g_mutex);
      const int dark = ScreensWithoutVideo();
      if (g_ui && dark > 0) {
        g_ui->Notify(dark == 1 ? "A screen of this film does not show its video: the export is made without it. Its page says why."
                               : std::to_string(dark) + " screens of this film do not show their video: the export is made without them. Their pages say why.", 2);
      }
    }
    const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    if (waited > 0.5) log::Line("export: waited %.1f s for its place and its people's looks and clothes%s", waited, dressed ? "" : ": not all are on");
  }
  // The game draws about thirty frames a second here: a frame of the video is given the time for
  // kExportFramesEach of them after its settle, whatever the rate is now.
  const double settle_seconds = std::clamp(settings.settle_ms, kExportSettleLeast, kExportSettleMost) / 1000.0;
  const double rate = PresentRate();
  double frame_seconds = std::max(kVideoFrameSeconds, settle_seconds + kVideoAfterSettle);
  if (rate > 0) frame_seconds = std::max(frame_seconds, settle_seconds + kExportFramesEach / rate * 1.15 + kVideoAfterSettle);
  if (Sampled(settings)) {   // made of several (below): for the time left only
    const double r = rate > 0 ? rate : 30.0;
    frame_seconds = kOpeningFrames / r * 1.15 + VideoSamples(settings) * (kSampleFrames / r * 1.15 + 0.05) + 0.08;
  }
  std::vector<double> ramped_frames;
  if (!speed_keys.empty()) {
    ramped_frames = BuildRampedFrames(plan.first, plan.last, film_fps, plan.fps, speed, speed_keys);
    if (!ramped_frames.empty()) plan.frames = static_cast<int>(ramped_frames.size());
  }
  {
    std::lock_guard<std::mutex> lock(g_video_mutex);
    g_video.frame = 0;
    g_video.frames = plan.frames;
    g_video.fps = plan.fps;
    g_video.png = settings.format != ExportFormat::Mp4;
    g_video.seconds_left = plan.frames * frame_seconds;
    g_video.ms_wait = g_video.ms_read = g_video.ms_resize = g_video.ms_write = 0;
    g_video.hardware = false;
    g_video.layers = again;
  }
  // Where the film is at a frame of the video, and one step past the last.
  const auto film_at = [&](int i) {
    if (!ramped_frames.empty()) return i < plan.frames ? ramped_frames[static_cast<size_t>(i)] : ramped_frames.back() + plan.step;
    return i < plan.frames ? std::min(static_cast<double>(plan.last), plan.first + i * plan.step) : plan.first + i * plan.step;
  };
  // The world runs as the World page has it (a frozen one stays frozen), slowed so that it moves on in each frame's time
  // by as much as the film's scene does. `world_step`: the seconds of the world from a frame of the video to the next.
  // Taken from the film itself: worked out from the speed alone it ran on through a freeze, and the world was twice as
  // fast after it until that was made up; and it was faster than the film where a ramp made that slower than 0.05x.
  const double world_speed = g_world_speed;
  const auto world_step = [&](int i) {
    return world_speed * std::max(0.0, freezes.SceneAt(film_at(i + 1)) - freezes.SceneAt(film_at(i))) / film_fps;
  };
  // A frame's time on the clock: longer where a ramp takes the film further on than the world can run in it.
  const auto share = [&](int i) { return std::max(frame_seconds, world_step(i) / kFastestWorld); };
  VideoOut out;
  bool begun = false;   // the file (VideoEnd)
  std::string no_sound;   // why it is made without the game's sound that was asked for
  if (!again) out.preview = std::make_unique<PreviewTaker>(plan.frames, plan.fps);
  out.png = settings.format != ExportFormat::Mp4;
  out.deep = settings.format == ExportFormat::Png16Sequence;
  out.path = path;
  out.name = into.name;
  out.joined = into.joined;
  out.scene = into.scene;
  out.fade_out = into.fade_out;
  uint32_t picture_width = 0, picture_height = 0;
  int written = 0;
  bool cancelled = false;
  double sum_wait = 0, sum_read = 0, sum_resize = 0, sum_write = 0;
  std::vector<uint8_t> smaller;
  std::vector<uint16_t> smaller_deep;
  // The pictures' memory, the same for all of them: 25 to 50 MB each in 4K, which Windows would have to give anew.
  std::vector<uint8_t> pixels;
  std::vector<uint16_t> deep, spare;
  LinearMean mean;
  Picture16 picture;
  const auto ms = [](Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
  const Clock::time_point began = Clock::now();
  // The game's mix, at the film's own speed: it is played through for it, as the editor plays it, before the pictures are
  // made (core/sound_way.h).
  if (!out.png && settings.game_audio) {
    const double tail = plan.frames > 1 ? film_at(plan.frames - 1) - film_at(plan.frames - 2) : plan.step;
    // A game that still loads stops its scripts for seconds, and the film with them: it is gone through once more then, with
    // the place waited for again.
    constexpr int kSoundTries = 2;
    for (int tries = 1; tries <= kSoundTries; ++tries) {
      double their_clock = 1e18;   // the recording's beginning, by this clock
      double over_at = -1;
      bool started = false, too_slow = false;
      const auto goes = [&](double seconds) {
        if (g_video_cancel.load()) return SoundGoes::Stop;
        if (!fly::Get().flying) {
          error = "the camera was closed";
          return SoundGoes::Stop;
        }
        const double now = SteadySeconds();
        their_clock = std::min(their_clock, now - seconds);
        if (!started) {
          started = true;
          FilmLock lock(g_mutex);
          g_sound_pass.on = true;   // the film runs from the next tick on
          g_export_scale.store(static_cast<float>(world_speed));
        }
        if (over_at < 0 && g_sound_over.load(std::memory_order_acquire)) over_at = now;
        return over_at >= 0 && now > over_at + tail / film_fps + 0.1 ? SoundGoes::Enough : SoundGoes::On;
      };
      if (at_first()) {
        // The pass looks at what this function has: it is taken back however this ends.
        AtEnd no_pass([] {
          FilmLock lock(g_mutex);
          g_sound_pass = SoundPass{};
        });
        {
          FilmLock lock(g_mutex);
          g_sound_pass = SoundPass{};
          g_sound_pass.first = plan.first;
          g_sound_pass.last = plan.last;
          g_sound_pass.view = view_at;
          g_sound_over.store(false);
        }
        g_video_waits.store(false);   // the film is played through for its sound
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        // By the clock on the wall: a game that runs slowly plays the film for longer (it counts 1/15 s a frame at most, so
        // at 3 frames a second it takes five times its length).
        const double length = (plan.last - plan.first + tail) / film_fps;
        const double stands = tries < kSoundTries ? 10.0 : 40.0;
        const double most = std::min(length * 5.0 + stands, std::max(length * 1.5 + 5.0, 4100.0));
        if (!CaptureGameAudio(GetCurrentProcessId(), most, goes, &out.audio, &no_sound)) out.audio.clear();
        if (!error.empty() || g_video_cancel.load()) no_sound.clear();   // stopped from here
        if (!no_sound.empty()) {
          // No sound is no reason for no pictures: no speakers, the game muted, or gta6d.exe kept from running.
          log::Line("export: no game sound: %s", no_sound.c_str());
          FilmLock lock(g_mutex);
          if (g_ui && !g_queue_runs.load()) g_ui->Notify("The video is made without sound: " + no_sound + ".", 2);
        } else if (error.empty() && !g_video_cancel.load() && !g_sound_over.load(std::memory_order_acquire)) {
          too_slow = true;
          if (tries == kSoundTries) error = "the game ran too slowly for the film's sound to be recorded";
        }
        g_export_scale.store(0);
        SoundWay way;
        {
          FilmLock lock(g_mutex);
          way = std::move(g_sound_pass.way);
          g_sound_pass = SoundPass{};
        }
        way.Thin();
        for (int i = 0; i <= plan.frames; ++i) {
          const double film = i < plan.frames ? film_at(i) : film_at(plan.frames - 1) + tail;
          out.boundaries.push_back(std::max(0.0, (way.SecondsAt(film, film_fps) - their_clock) * 48000.0));
        }
        int peak = 0;
        for (int v : out.audio) peak = std::max(peak, std::abs(v));
        log::Line("game sound: pid %lu, %zu stereo frames, peak %d, the pictures' from %.0f to %.0f", GetCurrentProcessId(),
                  out.audio.size() / 2, peak, out.boundaries.front(), out.boundaries.back());
        g_video_played.store(true);
        g_video_waits.store(true);
        if (too_slow && tries < kSoundTries) {
          log::Line("export: the game stood too long in the pass for the sound: once more, with its place there");
          if (FilmLock lock(g_mutex); g_ui && !g_queue_runs.load()) g_ui->Notify("The game was still loading while the film's sound was recorded: the export begins again.", 2);
          out.audio.clear();
          out.boundaries.clear();
          if (!at_first()) break;
          g_place_given_up.store(false);
          g_export_settles.store(true);
          WaitForPlace();
          WaitForBodies();
          WaitForDressed();
          g_export_settles.store(false);
          continue;
        }
        if (error.empty() && at_first()) {
          FilmLock lock(g_mutex);
          g_held.Forget();   // where that pass had them is not the moment the video opens on
        }
      }
      break;
    }
    cancelled = g_video_cancel.load();
  }
  // The world's clock is read at every frame, and its speed is set so that it has moved on by one
  // frame of the video when the next is placed: a frame that took longer than its share (seen live:
  // one in ten, by some hundredths of a second) is made up for at the next.
  int64_t clock_began = -1;
  int64_t clock_last = -1;
  Clock::time_point clock_began_at;
  double world_wanted = 0;      // seconds the world should have moved when the frame being placed is placed
  int late = 0;                 // frames that took longer than their share
  double shares = 0;            // of the frames placed so far
  // What was told or made in a freeze of the shot ran the world a moment there (RunTheWorldFor): the film does not owe
  // that back after it. Taken back, the world stood or crawled for as long.
  const auto let_go = [&](int i, int64_t now, double wanted) {
    if (i == 0 || now < 0 || clock_began < 0 || !freezes.FrozenAt(film_at(i - 1))) return;
    const double ahead = (now - clock_began) / 1000.0 - wanted;
    if (ahead > 0) clock_began += std::llround(ahead * 1000.0);
  };
  Clock::time_point frames_began = Clock::now();
  Clock::time_point due = Clock::now();
  // Each frame of several of the game's (core/render_samples.h): the world is moved on to the frame's opening
  // and the camera put there, then the samples are read as the world goes through the open shutter (or stands, for
  // none), the camera on its path at each sample's moment and nudged within a pixel; their mean is the frame, graded
  // here. The world's clock is asked once a frame, and what it owes is made up before the next frame opens.
  const bool sampled = Sampled(settings);
  const int samples = VideoSamples(settings);
  const glass::InUse through(settings.lens > 0 ? samples : 0);
  float highlights = 0;
  int blades = 0;
  if (settings.lens > 0) BokehNow(&highlights, &blades);
  GlassLook asked_look;       // how the frame on its way is taken
  float asked_fov = 0;        // and the camera's own view there
  const float shutter = std::clamp(settings.shutter, 0.0f, 1.0f);
  const double game_rate = rate > 0 ? rate : 30.0;
  const double opening_seconds = kOpeningFrames / game_rate * 1.15;
  const double sample_seconds = kSampleFrames / game_rate * 1.15 + 0.05;
  double centre = 0;            // where the world should be at the middle of this frame's shutter, from the first opening
  g_samples.store(sampled ? samples : 1);
  if (sampled) {
    g_grade_raw.store(true, std::memory_order_release);
    log::Line("video: each frame of %d of the game's, a shutter of %d degrees", samples, DegreesOfShutter(shutter));
  }
  if (sampled && error.empty() && !cancelled) {
    if (again) OverlaysNotAgain();
    else OverlaysLater();
  }
  // By exact steps: the film and its world go on to a moment, the camera with them, and stand there. Asked for and waited
  // for apart, so the next picture is on its way while this one is written.
  const bool by_steps = g_video_steps.load() && game_clock::Read() && game::SmallestStepNow() > 0;
  struct Leg {
    double at = 0, seconds = 0;   // a moment of the film, and how far the world goes to it
  };
  std::vector<Leg> legs;          // still to be asked for: a way longer than the world's longest step is made in several
  const LensView* seen_before = nullptr;   // the view at the end of the way, where a frame's layers are made again
  double film_now = film_at(0);
  double nudged_across = 0, nudged_down = 0;
  uint64_t steps_before = 0;
  int steps_made = 0;
  const auto ask = [&] {
    const Leg leg = legs.front();
    legs.erase(legs.begin());
    FlyPose pose;
    float fov = 0;
    FilmLock lock(g_mutex);
    if (!fly::Get().flying) {
      error = "the free camera was left";
      return false;
    }
    if (!view_at(leg.at, &pose, &fov)) {
      error = "the camera's path could not be read";
      return false;
    }
    g_step.part = settings.lens > 0;
    g_step.whole = pose;
    g_step.whole_fov = fov;
    if (legs.empty() && settings.lens > 0) {
      asked_look = glass::Look({pose, fov}, {pose, fov}, g_sample.load(), blades, g_picture_aspect, picture_height);
      asked_fov = fov;
      pose = asked_look.pose;
      fov = asked_look.fov;
    }
    if (legs.empty() && seen_before) {
      pose = seen_before->pose;
      fov = seen_before->fov;
    } else if (legs.empty() && (nudged_across != 0 || nudged_down != 0)) {
      pose = NudgedByPixels(pose, fov, picture_height, static_cast<float>(nudged_across), static_cast<float>(nudged_down));
    }
    steps_before = g_steps_done.load(std::memory_order_acquire);
    g_step.to = leg.at;
    g_step.pose = pose;
    g_step.fov = fov;
    g_step.order.Ask(StoodByHand() ? 0.0 : leg.seconds);   // a world the person froze stays so
    ++steps_made;
    return true;
  };
  // To `at`, never back: with a ramp the shutter of one frame may open before that of the last has closed.
  const auto set_out = [&](double at, float across, float down) {
    const double from = film_now, to = std::max(at, film_now);
    const auto world_at = [&](double film) { return world_speed * freezes.SceneAt(film) / film_fps; };
    const int parts = StepsFor(world_at(to) - world_at(from), kLongestGameStep);
    legs.clear();
    double last = world_at(from);
    for (int k = 1; k <= parts; ++k) {
      Leg leg;
      leg.at = k == parts ? to : from + (to - from) * k / parts;
      leg.seconds = std::max(0.0, world_at(leg.at) - last);
      last = world_at(leg.at);
      legs.push_back(leg);
    }
    film_now = to;
    nudged_across = across;
    nudged_down = down;
    return ask();
  };
  const auto arrive = [&] {
    for (;;) {
      auto until = Clock::now() + std::chrono::duration<double>(kStallSeconds);
      double world = game_clock::WorldSeconds();
      while (g_steps_done.load(std::memory_order_acquire) == steps_before) {
        // Something the world runs for (a thing just made fades in) holds the step back: that is no stall.
        const double now = game_clock::WorldSeconds();
        if (now > world + 0.001) {
          world = now;
          until = Clock::now() + std::chrono::duration<double>(kStallSeconds);
        }
        if (ExportStopped()) {
          cancelled = true;
          return false;
        }
        if (!fly::Get().flying) {
          error = "the free camera was left";
          return false;
        }
        if (Clock::now() >= until) {
          error = "the game's world did not go on to frame " + std::to_string(written + 1);
          return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
      if (legs.empty()) return true;
      if (!ask()) return false;
    }
  };
  // The file is started before the first frame: starting the graphics card's encoder took a second
  // and a half (seen live), which the world would otherwise run through between the first frame and
  // the second. And after the waits: stopped there, no file was touched.
  bool started = false;
  const auto start_file = [&] {
    started = true;
    overlay::Stats stats;
    std::string why;
    if (!ReadFrame(&stats, &why, nullptr)) {
      error = "the game's frame could not be read (" + why + ")";
    } else {
      picture_width = stats.width;
      picture_height = stats.height;
      uint32_t w = 0, h = 0;
      if (settings.width > 0 || portrait) { w = plan.width; h = plan.height; }
      else ExportSize(stats.width, stats.height, settings.height, !out.png, &w, &h);
      // What a game that closed in the middle of one of this name left. With layers it is their folder.
      std::error_code left;
      if (!again && !into.target.empty()) std::filesystem::remove_all(std::filesystem::u8path(layers ? into.folder : path), left);
      begun = true;
      if (!again && !OpenVideoOut(&out, w, h, plan, settings, &why)) {
        error = "the file could not be started (" + why + ")";
      } else if (layers && !layers->Open(plan, w, h, picture_width, picture_height, portrait, by_steps, &why)) {
        error = why;
      } else {
        std::lock_guard<std::mutex> lock(g_video_mutex);
        g_video.hardware = HardwareOf(out);
      }
    }
    return error.empty();
  };
  // The first picture's own view and moment, its light settled: a film opening far from where the person was came
  // out black or burnt for its first seconds.
  if (error.empty() && !cancelled) {
    const double at = film_at(0);
    FlyPose pose;
    float fov = 0;
    {
      FilmLock lock(g_mutex);
      if (fly::Get().flying && view_at(at, &pose, &fov)) {
        if (const LensView* before = layers ? layers->ViewOf(0, 0) : nullptr) {
          pose = before->pose;
          fov = before->fov;
        }
        g_doc->SetTime(at);
        Apply(false);
        ForcePose(pose, fov);
      }
    }
    WaitForTheLut();
    SettleBeforeExport(start_file);
    if (again) WaitForPresents(overlay::PresentCount(), settings.layers.Plate() ? kGoneFrames : kShapeGoneFrames, kStallSeconds);
    cancelled = g_video_cancel.load();
    if (!cancelled && error.empty() && !fly::Get().flying) error = "the free camera was left";
  }
  if (!cancelled && error.empty() && !started) start_file();
  if (error.empty() && !cancelled) {
    // The film runs from here: its people are told so while the world still stands, none of them ahead of the frame.
    {
      FilmLock lock(g_mutex);
      g_step = VideoStep{};
      g_step.on = by_steps;
      g_video_waits.store(false);
      g_pictures_from.store(GetTickCount64());
      g_video_opens.store(false);
    }
    WaitForTicks(1);
    if (!by_steps) g_export_scale.store(static_cast<float>(world_step(0) / share(0)));
    log::Line("video: %s", by_steps ? "the world makes one exact step to each picture" : "the world runs on slowly from picture to picture");
    frames_began = due = Clock::now();
  }
  // Of a frame's samples those that are taken.
  std::vector<int> taken;
  for (int j = 0; j < samples; ++j) {
    if (!layers || layers->Takes(j)) taken.push_back(j);
  }
  // The phone's focus, exposure and zoom at the middle of a frame's shutter: they follow the film from tick to tick, and the last
  // sample read has the next one's asked for already.
  PhoneBreathe breathe;
  const auto see_breathe = [&](size_t n) {
    if (n != taken.size() / 2) return;
    FilmLock lock(g_mutex);
    breathe = g_phone_breathe;
    g_phone_export_fov.store(fly::Seen().fov);
  };
  float last_light = 0;
  int while_loading = 0;   // pictures taken while the game read a piece of the place in
  // Each picture asks for tens of megabytes. With none to be had the video ends there, and what is written is finished.
  char broke[kWhyRoom] = "";
  const bool unbroken = RunWork([&] {
  for (int i = 0; i < plan.frames && error.empty(); ++i) {
    g_phone_export_seconds.store(static_cast<double>(i) / plan.fps);
    if (g_video_cancel.load()) {
      cancelled = true;
      break;
    }
    const double frame = film_at(i);
    if (sampled) {
      const Clock::time_point placed = Clock::now();
      // The world's seconds from this frame of the video to the next.
      const double step = world_step(i);
      if (i == 0) centre = 0.5 * shutter * step;
      // Opening: the world to the first sample's moment, the camera to its place there.
      const int64_t clock_now = by_steps ? -1 : GameClock();
      if (clock_now >= 0 && clock_began < 0) {
        clock_began = clock_now;
        clock_began_at = Clock::now();
      }
      if (!by_steps) let_go(i, clock_now, centre + ShutterOffset(0, samples, shutter) * step);
      if (clock_now >= 0) clock_last = clock_now;
      FlyPose pose;
      float fov = 0;
      mean.Clear();
      // Where a sample of a frame is in the film: none before its first moment, which with a ramp the second frame may ask for.
      const auto moment = [&](int of, int j) {
        const double opens = film_at(of), lasts = std::max(0.0, film_at(of + 1) - opens);
        const double next = of == 0 && plan.frames > 1 && lasts > 0 ? std::max(0.0, film_at(2) - film_at(1)) / lasts : 1.0;
        const double into_it = of == 0 ? FirstShutterOffset(j, samples, shutter, next) : ShutterOffset(j, samples, shutter);
        return std::max(opens + into_it * lasts, film_at(0));
      };
      // The first of the way: the others are set out on as soon as the one before is read.
      const auto to_sample = [&](int of, int j) {
        float across = 0, down = 0;
        SampleOffset(j, &across, &down);
        g_sample.store(j);
        seen_before = layers ? layers->ViewOf(of, j) : nullptr;
        return set_out(moment(of, j), across, down);
      };
      if (by_steps && i == 0 && !to_sample(0, taken.front())) break;
      for (size_t n = 0; n < taken.size() && error.empty(); ++n) {
        const int j = taken[n];
        const double at = moment(i, j);
        if (by_steps) {
          // Counted from when the world stood, not from when this thread came to look.
          const bool there = arrive() && WaitForPresents(g_step_presents.load(std::memory_order_relaxed),
                                                         static_cast<uint64_t>(n > 0 ? kSampleFrames : i == 0 ? kOpeningFrames * 3 : kOpeningFrames), kStallSeconds);
          if (cancelled || (!there && g_video_cancel.load())) {
            cancelled = true;
            break;
          }
          if (!there && error.empty()) error = "no fresh picture for frame " + std::to_string(i + 1);
          overlay::Stats stats;
          std::string why;
          const bool pictures = !layers || layers->ReadsPictures();
          if (error.empty() && pictures && !ReadSteadyFrame(&stats, &deep, &spare, &why)) error = "the game's frame could not be read (" + why + ")";
          if (error.empty() && layers) {
            if (!again) layers->Sample(j);
            else if (!layers->SampleWithout(j, &why)) error = why;
          }
          if (error.empty()) see_breathe(n);
          const GlassLook seen = asked_look;   // the next is asked for before this one is added
          const float seen_fov = asked_fov;
          if (error.empty() && (n + 1 < taken.size() || i + 1 < plan.frames)) {
            if (n + 1 < taken.size()) to_sample(i, taken[n + 1]);
            else to_sample(i + 1, taken.front());
          }
          if (error.empty() && pictures &&
              (stats.width != picture_width || stats.height != picture_height ||
               !AddFrame(&mean, seen, seen_fov, highlights, deep, stats.width, stats.height, &spare)))
            error = "the picture changed its size";
          continue;
        }
        {
          FilmLock lock(g_mutex);
          if (!fly::Get().flying) {
            error = "the free camera was left";
            break;
          }
          if (!view_at(at, &pose, &fov)) {
            error = "the camera's path could not be read";
            break;
          }
          // The film's people and vehicles at the sample's moment too, which is never before the first frame: a scene that
          // begins with it was stopped there, and told anew in the picture.
          g_doc->SetTime(at);
          Apply(false);
        }
        float across = 0, down = 0;
        SampleOffset(j, &across, &down);
        g_sample.store(j);
        const LensView own_view{pose, fov};
        if (settings.lens > 0) {
          asked_look = glass::Look({pose, fov}, {pose, fov}, j, blades, g_picture_aspect, picture_height);
          asked_fov = fov;
          pose = asked_look.pose;
          fov = asked_look.fov;
        }
        const FlyPose nudged = NudgedByPixels(pose, fov, picture_height, across, down);
        if (settings.lens > 0) ForcePart(own_view, nudged, fov);
        else ForcePose(nudged, fov);
        // The world to the sample's moment while the game draws the frames before it: what it still owes, by the
        // game's own clock, over the time of the wait. It stands while the sample is read, so the frames passed over
        // there (ReadSteadyFrame) take none of its time.
        double run = 0;   // seconds this wait has to last for the world to get there at its fastest: a film at 4x with a ramp
        {
          const int64_t clock = GameClock();
          if (clock >= 0) clock_last = clock;
          const double moved = clock >= 0 && clock_began >= 0 ? (clock - clock_began) / 1000.0 : centre;
          const double owed = centre + ShutterOffset(j, samples, shutter) * step - moved;
          run = std::clamp(owed, 0.0, step) / kFastestWorld;
          const double wait = std::max(j == 0 ? opening_seconds : sample_seconds, run);
          g_export_scale.store(owed > 1e-4 ? static_cast<float>(owed / wait) : 0.0f);
        }
        const uint64_t since = overlay::PresentCount();
        const uint64_t least = j > 0 ? kSampleFrames : static_cast<uint64_t>(i == 0 ? kOpeningFrames * 3 : kOpeningFrames);
        const uint64_t frames = std::max(least, static_cast<uint64_t>(std::ceil(run * game_rate)));
        const bool drawn = WaitForPresents(since, frames, kStallSeconds);
        g_export_scale.store(0.0f);
        if (!drawn && g_video_cancel.load()) {
          cancelled = true;
          break;
        }
        if (!drawn) {
          error = "no fresh picture for frame " + std::to_string(i + 1);
          break;
        }
        overlay::Stats stats;
        std::string why;
        if (!ReadSteadyFrame(&stats, &deep, &spare, &why)) {
          error = "the game's frame could not be read (" + why + ")";
          break;
        }
        see_breathe(n);
        if (stats.width != picture_width || stats.height != picture_height ||
            !AddFrame(&mean, asked_look, asked_fov, highlights, deep, stats.width, stats.height, &spare)) {
          error = "the picture changed its size";
          break;
        }
      }
      if (!error.empty() || cancelled) break;
      if (PlaceCalmFor() < 1.0) ++while_loading;
      centre += step;
      world_wanted = centre;
      const Clock::time_point settled = Clock::now();
      picture.width = picture_width;
      picture.height = picture_height;
      mean.Mean(&picture.rgb);
      Grade grade;
      {
        FilmLock lock(g_mutex);
        grade = GradeAt(frame);
      }
      grade.af_blur = breathe.af_blur;
      grade.ae_ev = breathe.ae_ev;
      if (again) {
        std::string why;
        layers->BreatheAsBefore(i, &grade);
        if (!layers->PictureWithout(i, &picture, grade, &why)) {
          error = why;
          break;
        }
        ++written;
        std::lock_guard<std::mutex> lock(g_video_mutex);
        g_video.frame = written;
        g_video.seconds_left = std::chrono::duration<double>(Clock::now() - frames_began).count() / written * (plan.frames - written);
        continue;
      }
      if (layers) layers->Picture(i, picture, grade);
      GradePicture(grade, static_cast<unsigned>(i), &picture, portrait);
      if (layers) layers->Graded(i, frame, picture, grade);
      if (std::string why; !LayOverPicture(frame, grade, portrait, &picture, &why)) {
        error = "the overlays could not be drawn (" + why + ")";
        break;
      }
      const Clock::time_point read = Clock::now();
      const bool resized = out.height != picture_height || out.width != picture_width;
      const uint16_t* frame_deep = picture.rgb.data();
      uint32_t stride = picture_width, rows = picture_height;
      if (resized) {
        ShrinkRgb16(picture.rgb.data(), picture_width, picture_height, picture_width, out.width, out.height, &smaller_deep);
        frame_deep = smaller_deep.data();
        stride = out.width;
        rows = out.height;
      }
      std::string why;
      bool wrote_ok = false;
      if (out.deep) {
        wrote_ok = WriteVideoFrame16(&out, frame_deep, stride, written, &why);
      } else {
        NarrowRgb16(frame_deep, stride, rows, stride, &smaller);
        wrote_ok = WriteVideoFrame(&out, smaller.data(), stride, written, &why);
      }
      const Clock::time_point wrote = Clock::now();
      if (!wrote_ok) {
        error = "a frame could not be written (" + why + ")";
        break;
      }
      ++written;
      sum_wait += ms(placed, settled);
      sum_resize += ms(settled, read);
      sum_write += ms(read, wrote);
      {
        std::lock_guard<std::mutex> lock(g_video_mutex);
        g_video.frame = written;
        g_video.ms_wait = sum_wait / written;
        g_video.ms_read = sum_read / written;
        g_video.ms_resize = sum_resize / written;
        g_video.ms_write = sum_write / written;
        g_video.hardware = HardwareOf(out);   // the card's encoder may have given up at the first
        const double each = std::chrono::duration<double>(wrote - frames_began).count() / written;
        g_video.seconds_left = each * (plan.frames - written) + (layers && layers->wants_second() ? each * plan.frames : 0);
      }
      continue;
    }
    const Clock::time_point placed = Clock::now();
    if (by_steps) {
      if ((i == 0 && !set_out(frame, 0, 0)) || !arrive()) break;
    } else {
      FilmLock lock(g_mutex);
      if (!fly::Get().flying) {
        error = "the free camera was left";
        break;
      }
      if (on_path) {
        FlyPose pose;
        float fov = 0;
        if (!SampleCameraLocked(g_doc->shot(), CameraInUse(), frame, film_fps, &pose, &fov)) {
          error = "the camera's path could not be read";
          break;
        }
        pose = WithHandheld(pose, HandheldAt(shake, shake_pace, frame / film_fps, shake_seed));
        const float angles[3] = {pose.yaw, pose.pitch, pose.roll};
        Force(pose.position, angles, fov);
      } else if (i == 0) {
        // No keys: the camera stays where it is, and the hands do not move it meanwhile.
        const fly::State view = fly::Get();
        const float angles[3] = {view.yaw, view.pitch, view.roll};
        Force(view.position, angles, view.fov);
      }
      g_doc->SetTime(frame);   // the editor's playhead shows how far it is
      Apply(false);
    }
    // The flight's next step takes the pose; the clock is read right after it, on the same tick.
    const int64_t clock_now = by_steps ? -1 : GameClock();
    const Clock::time_point taken_at = Clock::now();
    const double step = world_step(i);
    const double frame_share = share(i);
    float scale = static_cast<float>(step / frame_share);
    let_go(i, clock_now, world_wanted);
    if (clock_now >= 0 && clock_began < 0) {
      clock_began = clock_now;
      clock_began_at = taken_at;
    } else if (clock_now >= 0 && i > 0) {
      // How long this one will take: its share, by as much longer as those before it took than theirs.
      const double each = frame_share * std::chrono::duration<double>(taken_at - clock_began_at).count() / shares;
      const double moved = (clock_now - clock_began) / 1000.0;
      const double need = world_wanted + step - moved;   // by the time the next frame is placed
      if (each > 0) scale = std::clamp(static_cast<float>(need / each), scale * 0.25f, scale * 2.0f);
    }
    if (clock_now >= 0) clock_last = clock_now;
    world_wanted += step;
    if (clock_began >= 0) shares += frame_share;
    if (!by_steps) g_export_scale.store(scale);
    const uint64_t placed_presents = by_steps ? g_step_presents.load(std::memory_order_relaxed) : overlay::PresentCount();
    // A frame that took longer than its share starts the clock again from here.
    if (!by_steps) {
      if (Clock::now() > due + std::chrono::milliseconds(40)) {
        due = Clock::now();
        if (i > 0) ++late;
      }
      std::this_thread::sleep_until(due + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(settle_seconds)));
    }
    // And the game has drawn the new place a few times: as many for every picture, whatever each took, where the world
    // stands meanwhile (the settle is then in frames of a thirtieth of a second).
    const uint64_t draws = by_steps ? static_cast<uint64_t>(std::max<double>(kExportFramesEach, std::ceil(settle_seconds * 30.0 - 1e-6))) : kExportFramesEach;
    if (!WaitForPresents(placed_presents, draws, kStallSeconds)) {
      if (g_video_cancel.load()) {
        cancelled = true;
        break;
      }
      error = "no fresh picture for frame " + std::to_string(i + 1);
      break;
    }
    const Clock::time_point settled = Clock::now();
    overlay::Stats stats;
    std::string why;
    if (!(out.deep ? ReadFrameDeep(&stats, &why, &deep) : ReadFrame(&stats, &why, &pixels))) {
      error = "the game's frame could not be read (" + why + ")";
      break;
    }
    // A one-frame game light can miss a render tick. Re-read the same
    // pose on a drop, never blend adjacent timeline frames. The lights may be a small part of the picture: without
    // them it was 7 to 24 % darker (measured on a night street), so a small drop is looked at again too.
    const auto brightness = [](const overlay::Stats& s) {
      return 0.21f * s.mean[0] + 0.72f * s.mean[1] + 0.07f * s.mean[2];
    };
    const bool lit = !out.deep && !lights::Shown().empty();
    if (lit && (last_light == 0 || brightness(stats) < last_light * 0.95f)) {
      for (int retry = 0; retry < 2 && !g_video_cancel.load(); ++retry) {
        if (!WaitForPresents(overlay::PresentCount(), 1, 1.0)) break;
        overlay::Stats next;
        std::vector<uint8_t> fresh;
        if (!overlay::Measure(&next, &why, &fresh, false) ||
            next.width != stats.width || next.height != stats.height) break;
        if (brightness(next) > brightness(stats) * 1.04f) {
          log::Line("video: recovered light at frame %d (%.3f to %.3f)", i, brightness(stats), brightness(next));
          pixels.swap(fresh);
          stats = next;
        }
        if (brightness(stats) >= last_light * 0.95f) break;
      }
    }
    last_light = lit ? brightness(stats) : 0;
    if (PlaceCalmFor() < 1.0) ++while_loading;
    // The picture is taken: on to the next while this one is written.
    if (by_steps && i + 1 < plan.frames && !set_out(film_at(i + 1), 0, 0)) break;
    const Clock::time_point read = Clock::now();
    if (stats.width != picture_width || stats.height != picture_height) {
      error = "the picture changed its size";
      break;
    }
    // Smaller than the picture: made so in linear light. An MP4 of the picture's size takes it as it
    // is (the writer leaves an odd column or row out).
    const uint8_t* frame_pixels = pixels.data();
    const uint16_t* frame_deep = deep.data();
    uint32_t stride = stats.width;
    const bool resized = out.height != stats.height || out.width != stats.width;
    if (resized && out.deep) {
      ShrinkRgb16(deep.data(), stats.width, stats.height, stats.width, out.width, out.height, &smaller_deep);
      frame_deep = smaller_deep.data();
      stride = out.width;
    } else if (resized) {
      ShrinkRgb(pixels.data(), stats.width, stats.height, stats.width, out.width, out.height, &smaller);
      frame_pixels = smaller.data();
      stride = out.width;
    }
    const Clock::time_point shrunk = Clock::now();
    if (!(out.deep ? WriteVideoFrame16(&out, frame_deep, stride, written, &why)
                   : WriteVideoFrame(&out, frame_pixels, stride, written, &why))) {
      error = "a frame could not be written (" + why + ")";
      break;
    }
    const Clock::time_point wrote = Clock::now();
    ++written;
    sum_wait += ms(placed, settled);
    sum_read += ms(settled, read);
    sum_resize += ms(read, shrunk);
    sum_write += ms(shrunk, wrote);
    {
      std::lock_guard<std::mutex> lock(g_video_mutex);
      g_video.frame = written;
      g_video.ms_wait = sum_wait / written;
      g_video.ms_read = sum_read / written;
      g_video.ms_resize = sum_resize / written;
      g_video.ms_write = sum_write / written;
      g_video.hardware = HardwareOf(out);
      const double each = std::chrono::duration<double>(wrote - frames_began).count() / written;
      g_video.seconds_left = each * (plan.frames - written);
    }
    if (by_steps) continue;
    due += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(frame_share));
    std::this_thread::sleep_until(due);
  }
  }, broke);
  if (!unbroken) error = broke;
  // How far the world moved while the frames were made, against how long they play: the two agree
  // when the world's speed was held.
  if (clock_began >= 0 && clock_last > clock_began && written > 1) {
    log::Line("video: the world moved %.3f s from the first frame to the last, which are %.3f s apart in the video "
              "(%.3f s a frame, %d late, the game at %.1f frames a second)",
              (clock_last - clock_began) / 1000.0, world_wanted - world_step(0), frame_seconds, late, rate);
  }
  if (by_steps && written > 0) {
    FilmLock lock(g_mutex);
    log::Line("video: %d exact steps for %d pictures, the world %.2f ms further than the film at the last", steps_made, written, g_step.order.ahead() * 1000.0);
  }
  if (while_loading > 0) log::Line("video: %d of the %d pictures were taken while the game loaded more of the place", while_loading, written);
  if (sampled) log::Line("video: %u of the game's frames passed over, their light unsteady", g_frames_passed.load(std::memory_order_relaxed) - passed_before);
  if (layers) layers->Close(written, !error.empty() ? error : cancelled ? "it was stopped" : "", film_fps, speed);
  if (again) return {};
  std::string closing;
  bool finished = false;   // the file plays
  if (out.opened && written == 0 && !out.joined) {
    // Stopped (or failed) before the first frame: a file with nothing in it cannot be finished, and opens nowhere.
    if (!out.png) out.mp4.Close(&closing);
    std::error_code ignored;
    std::filesystem::remove(std::filesystem::u8path(path), ignored);   // the file, or the folder while it is empty
  } else {
    finished = CloseVideoOut(&out, plan, written, film_fps, speed, &closing);
    if (!finished && error.empty()) error = "the file could not be finished (" + closing + ")";
    if (!finished && out.opened && !out.png) {   // an MP4 without its index, which is written last, opens nowhere
      std::error_code ignored;
      std::filesystem::remove(std::filesystem::u8path(path), ignored);
    }
  }
  at_end.Now();
  const std::string without = WithoutOverlays(sampled);
  g_video_bare.store(!without.empty());
  // Whole, it gets its name; the first part of one that was stopped gets another, so that nothing called like the
  // video is ever half of one.
  std::string placed = path, unnamed;
  if (!into.target.empty() && out.opened && written > 0 && (finished || out.png)) {
    const bool whole = error.empty() && !cancelled;
    const std::string to = whole ? into.target : StoppedPath(into.target, out.png || layers);
    if (layers) placed = to + "\\" + FileNameOf(path);   // once they are made too: MakeVideo
    else PutRendered(path, to, TimeInAName(), &placed, &unnamed, 10.0, nullptr, into.name);
    if (!unnamed.empty()) log::Line("video: %s: %s", placed.c_str(), unnamed.c_str());
  }
  const std::string file = FileNameOf(placed);
  const std::string where = SavedWhere(placed, ui::VideosFolder(), "Documents\\GTA6 Director\\Videos");
  const double took = std::chrono::duration<double>(Clock::now() - began).count();
  if (!error.empty()) {
    const std::string in = layers ? FileNameOf(std::filesystem::u8path(placed).parent_path().u8string()) + "\\" : std::string();
    return {false, false, FailedVideoNote(out.png, written, plan.frames, error, g_queue_runs.load() ? std::string() : in + file, finished), begun};
  } else if (cancelled) {
    return {true, false, written > 0 ? "Stopped. The first " + std::to_string(written) + " of " + std::to_string(plan.frames) +
                                           " frames are in " + file + " " + where + "."
                                     : "Stopped before the first frame: no video.", begun};
  } else {
    RunWork([&] { KeepVideosPreview(plan, *out.preview); });   // without the memory for it there is none; the video is whole
    char text[240];
    std::snprintf(text, sizeof(text), " (%d frames, %ux%u, %d fps, %.1f s%s; it took %.0f s)", written, out.width, out.height,
                  plan.fps, static_cast<double>(written) / plan.fps, out.deep ? ", 16 bits a channel" : "", took);
    return {true, true, (out.png ? "Saved the frames in " : "Saved the video ") + file + " " + where + text + "." +
                            (unnamed.empty() ? std::string() : " It has not its own name yet: " + unnamed + ".") +
                            (no_sound.empty() ? std::string() : " It has no sound: " + no_sound + ".") + without, begun};
  }
}

// A video and its layers, and how it went.
void MakeVideo(const VideoGoes& goes, const ExportSettings& settings) {
  std::unique_ptr<VideoLayers> layers;
  if (Separate(settings) && !goes.folder.empty()) layers = std::make_unique<VideoLayers>(goes.path, settings);
  const std::filesystem::path folder = std::filesystem::u8path(goes.folder);
  // For those that cannot be made here at all, as VideoLayers says, no frame is made of more of the game's than were asked.
  ExportSettings can = settings;
  if (!NoDepthHere().empty()) can.layers.depth = can.layers.green = can.layers.matte = false;
  VideoEnd end = WriteVideo(goes, can, layers.get());
  if (!layers) {
    VideoDone(end, end.note);
    return;
  }
  if (end.whole && layers->wants_second()) {   // the video is there: what goes wrong from here on costs its layers
    layers->GoAgain();
    char why[kWhyRoom] = "";
    if (!RunWork([&] { WriteVideo(goes, can, layers.get()); }, why)) layers->Broke(why);
  }
  layers->End(end.whole);
  std::string words = layers->Words();
  const LayerChoice made = layers->made();
  const std::string missing = layers->missing();
  layers.reset();   // what was kept for them goes before the video is said to be done
  // Stopped before the first frame its folder has nothing in it (and stays if it has). One that was there before this
  // video began a file is another's.
  std::error_code ignored;
  if (end.begun && !end.whole && std::filesystem::symlink_status(folder, ignored).type() == std::filesystem::file_type::directory) std::filesystem::remove(folder, ignored);
  // The folder gets its name with all that is in it, as a video alone does (WriteVideo).
  if (end.begun && !goes.target.empty() && std::filesystem::exists(folder, ignored)) {
    const std::filesystem::path video = std::filesystem::u8path(goes.path);
    const std::string name = (settings.format == ExportFormat::Mp4 ? video.stem() : video.filename()).u8string();
    const std::string to = end.whole ? goes.target : StoppedPath(goes.target, true);
    std::string placed, unnamed;
    if (PutRendered(goes.folder, to, TimeInAName(), &placed, &unnamed, 10.0, nullptr, name)) {
      if (!unnamed.empty()) words += " Their folder has not its own name yet, it is " + FileNameOf(placed) + ": " + unnamed + ".";
      else if (!SamePath(placed, to)) words += " What has that folder's name stays where it is, so theirs is " + FileNameOf(placed) + ".";
    }
  }
  // Of a video of the queue that came to nothing no layer is left either.
  VideoDone(end, end.note + (end.ok || !g_queue_runs.load() ? words : std::string()), made, missing);
}

// A video that ended in the middle (no memory), everything put back already (WriteVideo's at_end). With g_video_mutex held.
void VideoBrokeLocked(const char* why) {
  g_video.busy = g_video.layers = g_video.whole = false;
  g_video.failed = true;
  g_video.made = {};
  g_video.no_layers.clear();
  ++g_video.serial;
  RunWork([&] {
    g_video.note = std::string("The video was given up: ") + why + ".";
    log::Line("video: %s", g_video.note.c_str());
  });
}

// Starts a video on its thread; false when one is being written.
bool StartVideo(const VideoGoes& goes, const ExportSettings& asked) {
  ExportSettings settings = asked;
  if (!Separate(settings)) settings.layers = {};   // from here on: those that are made
  std::lock_guard<std::mutex> lock(g_video_mutex);
  if (g_video.busy) return false;
  if (g_video_thread.joinable()) g_video_thread.join();
  g_video.busy = true;
  g_video.frame = 0;
  g_video.frames = 0;
  g_video.failed = g_video.whole = false;   // the last video's outcome is not this one's (`video state` showed it while busy)
  g_video.queued = g_queue_runs.load();
  g_video.note.clear();
  g_video.made = {};
  g_video.no_layers.clear();
  g_video_cancel.store(false);
  char none[kWhyRoom] = "";
  const bool runs = RunWork([&] {
    g_video_thread = std::thread([goes, settings]() {
      char why[kWhyRoom] = "";
      if (RunWork([&] { MakeVideo(goes, settings); }, why)) return;
      std::lock_guard<std::mutex> done(g_video_mutex);
      VideoBrokeLocked(why);
    });
  }, none);
  if (!runs) VideoBrokeLocked(none);
  return true;
}

// A video of the open film to that file, or folder of frames: written beside it, and called so once it is whole.
bool StartVideo(const std::string& path, const ExportSettings& settings) {
  const bool folder = settings.format != ExportFormat::Mp4;
  VideoGoes goes;
  if (Separate(settings)) {   // in a folder of its own with its layers
    const std::string in = InItsFolder(path);
    goes.target = std::filesystem::u8path(in).parent_path().u8string();
    goes.folder = BeingMadePath(goes.target, true);
    goes.name = FileNameOf(in);
    goes.path = goes.folder + "\\" + goes.name;
    return StartVideo(goes, settings);
  }
  goes.target = folder ? WithoutEndSlashes(path) : path;
  goes.path = BeingMadePath(goes.target, folder);
  goes.name = FileNameOf(goes.target);
  return StartVideo(goes, settings);
}

// The plugin leaves: a video under way stops at its next frame, and both threads are waited for.
void StopExports() {
  g_video_cancel.store(true);
  g_still_cancel.store(true);
  if (g_video_thread.joinable()) g_video_thread.join();
  if (g_still_thread.joinable()) g_still_thread.join();
}

// --- the editor's frame ---------------------------------------------------------------------------

std::atomic<bool> g_fault_next{false};
std::vector<ui::DirectorUi*> g_faulted;  // editors that faulted: never used nor taken apart again
std::string g_fault_notice;
// Said by the editor once it is up, with how it is said (DirectorUi::Notify): a film came back after a crash, was put
// among the person's films, or is not being kept (KeptFilmIn, KeepFilm). Under g_mutex.
std::vector<std::pair<std::string, int>> g_to_say;
void Say(std::string text, int level) { g_to_say.emplace_back(std::move(text), level); }

// What the program that runs the game is called; empty for one that is not known.
std::string OwnHostName() {
  char path[MAX_PATH * 2] = "";
  const DWORD n = GetModuleFileNameA(nullptr, path, static_cast<DWORD>(std::size(path)));
  const std::string full(path, n < std::size(path) ? n : 0);
  return HostName(full.substr(full.find_last_of("\\/") + 1));
}

// The same with its version, as its own change log beside it has it: such a program's file often says none. Read once.
const std::string& OwnHost() {
  static const std::string host = [] {
    std::string name = OwnHostName();
    wchar_t path[MAX_PATH * 2] = L"";
    const DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (name.empty() || n == 0 || n >= std::size(path)) return name;
    std::string text, error;
    const std::filesystem::path log = std::filesystem::path(path).parent_path() / L"CHANGELOG.md";
    if (!ui::ReadText(log.u8string(), &text, &error)) return name;
    const std::string version = NewestInChangelog(text);
    return version.empty() ? name : name + " " + version;
  }();
  return host;
}

struct EditorFrameArgs {
  const ui::Fonts* fonts = nullptr;
  const FrameArgs* args = nullptr;
};

// --- the person's passes (log::Pass) ------------------------------------------------------------------
//
// Each editor
// frame compares what it sees with the frame before: an edit, an undo or a redo by its name, play, pause and stop,
// a seek or a scrub, FAF, the camera looked through, the pick, a notice, a recording. While the film plays, and
// half a second, two and five seconds after the playhead was moved or the film was changed, one line says where
// each of the film's people and vehicles in the scene is against where the film has them. With g_mutex held.
struct PassWatch {
  bool started = false;
  uint64_t serial = 0;
  uint64_t revision = 0;
  uint64_t step = 0;
  uint64_t newest_step = 0;
  bool playing = false;
  bool paused = false;
  bool cinematic = false;
  int playhead = 0;
  float speed = 1.0f;
  double frozen_at = -1.0;
  bool looking = false;
  int selected = 0;
  bool scrubbing = false;
  int scrub_from = 0;
  bool recording = false;
  std::string notice;
  int page = -1;
  ULONGLONG next_sample = 0;               // while playing
  std::vector<ULONGLONG> checks;           // moments to look after a change
  std::map<int, ULONGLONG> missing_since;  // actors the film has in the scene and the game does not
};
PassWatch g_pass_watch;

std::string PassName(int id) {
  if (!g_doc) return std::to_string(id);
  for (const Item& item : g_doc->shot().items) {
    if (item.id == id) return item.name + " (#" + std::to_string(id) + ")";
  }
  return "#" + std::to_string(id);
}

void PassCheckSoon() {
  const ULONGLONG now = GetTickCount64();
  g_pass_watch.checks = {now + 500, now + 2000, now + 5000};
}

// One line: where the film's people and vehicles in the scene are against where the film has them.
void PassSample(const char* why) {
  if (!g_doc) return;
  const ULONGLONG now = GetTickCount64();
  std::string line;
  char part[256];
  std::snprintf(part, sizeof(part), "%s at frame %d%s%s:", why, g_doc->playhead(),
                g_doc->frozen() ? " (FAF, held at " : "", g_doc->frozen() ? std::to_string(g_doc->scene_frame()).append(")").c_str() : "");
  line = part;
  std::map<uint64_t, walker::State> walks;
  for (const walker::State& state : walker::States()) walks[state.actor] = state;
  int shown = 0;
  for (const Item& item : g_doc->shot().items) {
    if (item.kind != ItemKind::Actor || item.hidden) continue;
    if (!InSceneNow(item)) {
      g_pass_watch.missing_since.erase(item.id);
      continue;
    }
    ++shown;
    const auto lease = g_leases.find(item.id);
    actors::Actor actor;
    if (lease == g_leases.end() || !actors::Find(lease->second.actor, &actor) || !actor.there) {
      const ULONGLONG since = g_pass_watch.missing_since.emplace(item.id, now).first->second;
      std::snprintf(part, sizeof(part), " | %s NOT IN THE GAME YET (%.1f s)", item.name.c_str(), (now - since) / 1000.0);
      line += part;
      continue;
    }
    g_pass_watch.missing_since.erase(item.id);
    const Lease& held = lease->second;
    std::string state;
    if (held.dead) state = "dead";
    else if (held.ride != Lease::Ride::None) state = "riding";
    else if (held.perched) state = "on a vehicle";
    else if (held.ghosted) state = "out of the scene";
    if (state.empty()) {
      const Standing standing = StandingOf(item);
      const float x = actor.position[0] - standing.place[0], z = actor.position[2] - standing.place[2];
      const float off = std::sqrt(x * x + z * z);
      std::snprintf(part, sizeof(part), "%s%.1f m off", off > 1.5f ? "OFF " : "", off);
      state = part;
    }
    if (held.aiming()) state += held.aim.by == AimBy::Fight ? ", fighting" : ", aiming";
    if (held.scene_told) {
      std::snprintf(part, sizeof(part), ", scene %08X", held.scene_told);
      state += part;
    }
    if (!held.act.empty()) state += ", act " + held.act;
    const auto walk = walks.find(held.actor);
    if (walk != walks.end()) {
      std::snprintf(part, sizeof(part), ", walk along %.1f wanted %.1f worst %.1f%s%s", walk->second.along, walk->second.wanted,
                    walk->second.worst, walk->second.held ? " held" : "", !walk->second.seen ? " unseen" : walk->second.kept > 0.2f ? " SHIFTED" : "");
      state += part;
    }
    line += " | " + item.name + ": " + state;
  }
  for (const vehicles::Vehicle& vehicle : vehicles::List()) {
    const Item* item = nullptr;
    for (const Item& one : g_doc->shot().items) {
      if (one.id == static_cast<int>(vehicle.tag) && one.kind == ItemKind::Vehicle) item = &one;
    }
    if (!item || item->hidden) continue;
    const vehicles::Driven driven = vehicles::DriveOf(vehicle.id);
    std::snprintf(part, sizeof(part), " | %s: %s%s", item->name.c_str(), vehicle.there ? "" : "GONE ",
                  vehicle.wrecked ? "wrecked" : driven.on ? "" : "standing");
    line += part;
    if (driven.on) {
      std::snprintf(part, sizeof(part), "drive %.1f m off (worst %.1f), %.1f m/s", driven.off, driven.worst, driven.speed);
      line += part;
    }
  }
  for (const Item& item : g_doc->shot().items) {
    if (item.kind != ItemKind::Vehicle || item.hidden) continue;
    bool made = false;
    for (const vehicles::Vehicle& vehicle : vehicles::List()) made = made || static_cast<int>(vehicle.tag) == item.id;
    if (!made && InSceneNow(item)) line += " | " + item.name + ": NOT IN THE GAME YET";
  }
  if (shown == 0 && line.back() == ':') line += " nobody of the film in the scene";
  log::Pass("%s", line.c_str());
}

void WatchThePass(const FrameArgs& args) {
  if (!g_doc || !g_ui) return;
  PassWatch& w = g_pass_watch;
  const Document& doc = *g_doc;
  const ULONGLONG now = GetTickCount64();
  if (!w.started || w.serial != doc.serial()) {
    log::Pass("film \"%s\": %zu items, %d frames at %d fps, playhead %d", doc.film().title.c_str(), doc.shot().items.size(),
              doc.shot().length, doc.film().fps, doc.playhead());
    w = PassWatch{};
    w.started = true;
    w.serial = doc.serial();
    w.revision = doc.revision();
    w.step = w.newest_step = doc.last_step();
    w.playing = doc.playing();
    w.playhead = doc.playhead();
    w.frozen_at = doc.frozen_at();
    w.looking = doc.looking_through();
    w.selected = doc.selected_id();
    w.speed = doc.speed();
    w.recording = args.recording;
    w.notice = g_ui->last_notice();
    w.page = static_cast<int>(g_ui->page());
    return;
  }
  if (args.recording != w.recording) {
    w.recording = args.recording;
    log::Pass(args.recording ? "RECORDING started (%s)" : "recording ended", args.recording ? "the editor shown or hidden" : "");
    if (!args.recording) PassCheckSoon();
  }
  if (doc.revision() != w.revision) {
    const uint64_t step = doc.last_step();
    if (step > w.newest_step) {
      log::Pass("edit: %s", doc.UndoLabel().c_str());
      w.newest_step = step;
    } else if (step != w.step && doc.CanRedo() && step < w.step) {
      log::Pass("undo: %s", doc.RedoLabel().c_str());
    } else if (step != w.step) {
      log::Pass("redo: %s", doc.UndoLabel().c_str());
    } else {
      log::Pass("the film changed (%s)", doc.CanUndo() ? doc.UndoLabel().c_str() : "no step");
    }
    w.step = step;
    w.revision = doc.revision();
    PassCheckSoon();
  }
  if (doc.playing() != w.playing || doc.paused() != w.paused || doc.cinematic() != w.cinematic) {
    if (doc.playing()) {
      log::Pass("PLAY%s from frame %d at %.2fx", doc.cinematic() ? " (cinematic)" : "", doc.playhead(), doc.speed());
      w.next_sample = now + 1000;
    } else {
      log::Pass("%s at frame %d", doc.paused() ? "PAUSE" : "STOP", doc.playhead());
      PassCheckSoon();
    }
    w.playing = doc.playing();
    w.paused = doc.paused();
    w.cinematic = doc.cinematic();
  }
  const bool scrubbing = g_ui->scrubbing();
  if (scrubbing && !w.scrubbing) {
    w.scrub_from = w.playhead;
  } else if (!scrubbing && w.scrubbing) {
    log::Pass("scrubbed from frame %d to %d", w.scrub_from, doc.playhead());
    PassCheckSoon();
  } else if (!scrubbing && !doc.playing() && doc.playhead() != w.playhead) {
    log::Pass("playhead moved from frame %d to %d", w.playhead, doc.playhead());
    PassCheckSoon();
  }
  w.scrubbing = scrubbing;
  w.playhead = doc.playhead();
  if (doc.frozen_at() != w.frozen_at) {
    if (doc.frozen()) log::Pass("FAF on: held at frame %.0f, playhead %d", doc.frozen_at(), doc.playhead());
    else log::Pass("FAF off: playhead %d", doc.playhead());
    w.frozen_at = doc.frozen_at();
    PassCheckSoon();
  }
  if (doc.speed() != w.speed) {
    log::Pass("speed %.2fx", doc.speed());
    w.speed = doc.speed();
  }
  if (doc.selected_id() != w.selected) {
    w.selected = doc.selected_id();
    log::Pass("picked %s", w.selected ? PassName(w.selected).c_str() : "nothing");
  }
  if (doc.looking_through() != w.looking) {
    w.looking = doc.looking_through();
    log::Pass(w.looking ? "looking through %s" : "the free camera (not looking through)",
              w.looking ? PassName(ViewCamera(doc.shot(), doc.selected_id()) ? ViewCamera(doc.shot(), doc.selected_id())->id : 0).c_str() : "");
  }
  const int page = static_cast<int>(g_ui->page());
  if (page != w.page) {
    static const char* const kPages[] = {"Camera", "Look", "World", "Light", "Actor", "Vehicle", "Prop"};
    w.page = page;
    log::Pass("page %s", page >= 0 && page < 7 ? kPages[page] : "?");
  }
  const std::string& notice = g_ui->last_notice();
  if (notice != w.notice) {
    w.notice = notice;
    if (!notice.empty()) log::Pass("notice: %s", notice.c_str());
  }
  if (args.recording) return;
  if (doc.playing() && now >= w.next_sample) {
    w.next_sample = now + 1000;
    PassSample("playing");
  }
  if (!w.checks.empty() && now >= w.checks.front()) {
    w.checks.erase(w.checks.begin());
    PassSample("check");
  }
}

// The open film plays through its camera: now and then a small copy of the picture is kept, for its preview.
ScrubCaptureRequest PictureForPreview(const FrameArgs& args) {
  ScrubCaptureRequest want;
  const bool tinted = overlay::FocusInPicture();   // no preview is made of the focus view: it waits until that is off
  const auto ask = [&](int slot, int gap) {
    // The game's own picture's shape; the window may stretch it (Vodka).
    PreviewSize(static_cast<uint32_t>(std::lround(args.picture_aspect * 1000)), 1000, &want.width, &want.height);
    want.width *= 2;   // made half as large by TakePictureForPreview: smoother than the card's own shrinking
    want.height *= 2;
    want.want = true;
    want.doc_serial = g_doc->serial();
    want.camera_id = g_doc->shot_index();
    want.pass_id = static_cast<uint64_t>(gap);
    want.frame = slot;
  };
  {
    std::lock_guard<std::mutex> lock(g_reel_mutex);
    if (g_saved_unseen_serial != g_doc->serial()) g_saved_unseen.clear();
    if (!g_saved_unseen.empty()) {
      if (!tinted) ask(kOnePicture, 0);
      return want;
    }
  }
  // One that has none yet gets it from having been played, without being saved again.
  static bool played = false;
  if (g_doc->playing()) {
    played = true;
  } else if (played) {
    played = false;
    const std::string& file = g_doc->file_path();
    if (!file.empty() && !g_queue_runs.load() && !ui::FileExists(PreviewPathOf(file))) KeepPreview(file, {});
  }
  if (tinted || !g_doc->playing() || !g_doc->looking_through() || args.recording || g_exporting.load() || g_still_running.load() || g_queue_runs.load()) return want;
  const int frame = g_doc->playhead();
  const PreviewStretch stretch = StretchOfTheFilm();
  if (frame < stretch.first || frame > stretch.last || !CameraInUse()) return want;
  int slot = 0;
  {
    std::lock_guard<std::mutex> lock(g_reel_mutex);
    if (!g_reel.Wants(g_doc->serial(), g_doc->shot_index(), frame, stretch.gap, &slot)) return want;
  }
  ask(slot, stretch.gap);
  return want;
}

void EditorFrame(void* context) {
  const ui::Fonts& fonts = *static_cast<EditorFrameArgs*>(context)->fonts;
  const FrameArgs& args = *static_cast<EditorFrameArgs*>(context)->args;
  if (!g_ui) g_ui = std::make_unique<ui::DirectorUi>(g_doc.get(), &g_host);
  if (!g_fault_notice.empty()) {
    g_ui->Notify(g_fault_notice, 2);
    g_fault_notice.clear();
  }
  // Once: the tick caught a fault of its own and goes on, but what it was in the middle of may be half done.
  static bool tick_fault_told = false;
  if (!tick_fault_told && script_tick::Faults() > 0) {
    tick_fault_told = true;
    g_ui->Notify("Director ran into an error. Save the film under a new name, then restart the game.", 2);
  }
  // When the editor is first there, and again as a picture or a video is begun: that is what comes out wrong.
  static bool hdr_told = false, was_making = false;
  const bool making = g_exporting.load() || g_still_running.load();
  if (overlay::PictureIsHdr() && (!hdr_told || (making && !was_making))) {
    hdr_told = true;
    g_ui->Notify(HdrText(OwnHostName()), 2);
  }
  was_making = making;
  for (std::string& text : film_movement::ToSay()) g_to_say.emplace_back(std::move(text), 2);
  for (const auto& [text, level] : g_to_say) g_ui->Notify(text, level);
  g_to_say.clear();
  if (!g_scene_notice.empty()) {
    g_ui->Notify(g_scene_notice, 2);
    g_scene_notice.clear();
  }
  g_ui->SetFonts(fonts);
  // Actions asked for by command run here, where the editor runs its own; a take shown in the editor
  // keeps them for after it.
  if (!args.recording) {
    for (const std::string& id : g_actions) g_ui->RunAction(id);
    g_actions.clear();
  }
  const fly::State flight = fly::Get();
  ui::FrameInput input;
  input.width = args.width;
  input.height = args.height;
  input.scale = args.scale;
  input.dt = args.dt;
  input.picture = args.picture;
  input.retain_picture = args.retain_picture;
  input.steering = flight.steering || flight.by_pad;
  input.path_frames = args.path_frames;
  input.path_sheet = args.path_sheet;
  input.picture_aspect = args.picture_aspect;
  input.portraits = args.portraits;
  input.vehicle_previews = args.vehicle_previews;
  input.marks_pass = args.marks_pass;
  g_preview_texture = args.ram_preview;
  g_stills_texture = args.stills;
  if (std::isfinite(args.picture_aspect) && args.picture_aspect > 0.1f) g_picture_aspect = args.picture_aspect;
  input.connected = true;
  input.recording = args.recording;
  input.recording_seconds = args.recording_seconds;
  input.recording_note = args.recording_note;
  input.recording_stop = args.recording_stop;
  input.link = args.recording ? (args.recording_stop.empty() ? std::string("Recording")
                                                              : "Recording: " + args.recording_stop + " ends it")
               : PlaceLoads() && !g_doc->playing() ? "The game is loading this place"
               : flight.flying && gamepad::Get().connected ? "In the game: the right mouse button or the controller flies"
               : flight.flying ? "In the game: hold the right mouse button to fly"
                               : "In the game";
  input.own_clock = !flight.flying;   // while flying, the flight moves the film on
  // Minus or plus changed the flight's speed (plugin/fly.cpp): the editor says the new one.
  static uint32_t speed_keyed_seen = fly::SpeedKeyed();
  if (const uint32_t keyed = fly::SpeedKeyed(); keyed != speed_keyed_seen) {
    speed_keyed_seen = keyed;
    char said[64];
    std::snprintf(said, sizeof(said), "Fly speed %.1f m/s", fly::Speed());
    g_ui->NotifyOf("fly-speed", said);
  }
  if (g_fault_next.exchange(false)) {
    // `ui fault`: a fault in the middle of a window, with a colour and a font pushed, as a bug of
    // the editor's would leave it.
    ImGui::Begin("##fault-test");
    ImGui::PushStyleColor(ImGuiCol_Text, 0xFFFFFFFFu);
    ImGui::PushFont(ImGui::GetFont());
    volatile int* volatile nowhere = nullptr;
    *nowhere = 1;
  }
  g_ui->Frame(input);
  if (args.scrub_capture) *args.scrub_capture = PictureForPreview(args);
  g_typing.store(g_ui->typing() || ImGui::GetIO().WantTextInput);
  if (g_ui->scrubbing()) g_scrubbed_at.store(GetTickCount64(), std::memory_order_relaxed);
  const Rect& monitor = g_ui->monitor();
  g_monitor[0] = monitor.x;
  g_monitor[1] = monitor.y;
  g_monitor[2] = monitor.w;
  g_monitor[3] = monitor.h;
  g_notice = g_ui->last_notice();
  WatchThePass(args);
  // While a take is recorded the people and vehicles are the recorder's (plugin/record.cpp), not the film's.
  if (args.recording) return;
  KeepCast();
  Apply();
}

// On its own, so the structured exception handling has no C++ objects to unwind around it. The film's
// lock is held by the caller, above the handler: it stays held while the editor that faulted is put
// aside. What EditorFrame itself held is let go on the way (/EHa, core/guarded_call.h).
uint32_t RunGuarded(void (*body)(void*), void* context) {
  __try {
    body(context);
    return 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return GetExceptionCode();
  }
}

// --- the film across a swap of the plugin, and kept on disk for after a crash (core/film_carry.h) ---
//
// The game has one map: the files carry no map's part. The people and vehicles a film had are made again
// from it by the plugin that comes (the one that goes takes its own away as it leaves).

int64_t NowSeconds() {
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// Documents\GTA6 Director\carried-film-<this game's pid>.json; empty when there is no such folder.
std::string CarryPath() {
  const std::string home = ui::HomeFolder();
  if (home.empty()) return std::string();
  return home + "\\" + CarriedFilmName(static_cast<uint32_t>(_getpid()));
}

// Documents\GTA6 Director\left-behind-<this game's pid>.txt (core/left_behind.h); empty as above.
std::string LeftBehindPath() {
  const std::string home = ui::HomeFolder();
  if (home.empty()) return std::string();
  return home + "\\" + LeftBehindName(static_cast<uint32_t>(_getpid()));
}

// On the script thread: each is taken out if the game still has it as it was (its model the same), never the
// person's character, nor a vehicle the character is in or was in last (the game keeps such a car: see
// vehicles::Sink).
void TakeOutLeftBehind(const std::vector<LeftEntity>& left) {
  const natives::Entity player = game::Player();
  const natives::Entity in = game::VehicleOf(player), last = game::LastVehicle();
  const auto same = [](const natives::Entity& x, const natives::Entity& y) { return x.a == y.a && x.b == y.b; };
  int out = 0, gone = 0, kept = 0;
  for (const LeftEntity& one : left) {
    natives::Entity entity;
    entity.a = one.a;
    entity.b = one.b;
    if (!game::Exists(entity) || game::ModelOf(entity) != one.model) {
      ++gone;
      continue;
    }
    if (one.tyres || one.shield || one.siren) {
      if (one.siren) vehicles::SirenOff(entity);
      else vehicles::GiveTyresBack(entity, one.tyres, one.shield);
      ++kept;
      continue;
    }
    if (!one.object && (one.vehicle ? same(entity, in) || same(entity, last) : same(entity, player))) {
      ++kept;
      continue;
    }
    if (one.object) scene_props::ScreenAsItWas(entity, one.model);
    if (one.object) game::DeleteObject(&entity);
    else if (one.vehicle) game::DeleteVehicle(&entity);
    else game::DeletePed(&entity);
    ++out;
  }
  log::Line("left behind: %d taken out, %d gone already or another now, %d stay (the character's, and vehicles of the game's)", out, gone, kept);
}

// On the script thread: what that plugin had told the game, and only that.
void GiveBackLeftBehind(const LeftGame& left) {
  int cameras = 0;
  for (const LeftCamera& one : left.cameras) {
    if (!game::camera::TakeOut(one.handle, one.at)) continue;
    ++cameras;
    game::ClearFocus();
    game::Freeze(game::Player(), false);
  }
  if (left.speed) {
    game::TimeScale(1.0f);
    GiveTheStepBack();
  }
  if (left.clock) game::StopClock(false);
  if (left.hour >= 0) game::SetClockHours(static_cast<float>(left.hour) / 3600.0f);
  if (left.studio) studio_lights::TakeAway(left.studio_lights);
  if (left.weather) game::FreeWeather(left.weather_before);
  if (left.wet) game::SetWetness(-1.0f);
  population::TakeOver(left.city);
  scene_props::TakeOverScreens(left.screens);
  if (left.hidden) {
    game::Ghost(game::Player(), false);
    std::vector<natives::Entity> near_by;   // and the other lead (KeepCompanyAway)
    if (game::Nearby(game::Player(), false, &near_by)) {
      for (const natives::Entity& ped : near_by) {
        if (game::Exists(ped) && IsLeadModel(game::ModelOf(ped))) game::Ghost(ped, false);
      }
    }
  }
  hunt::GiveBackLeft(left);
  std::string said = LeftGameText(left);
  std::replace(said.begin(), said.end(), '\n', ';');
  log::Line("left behind: given back: %s (%d of %zu cameras taken out)", said.c_str(), cameras, left.cameras.size());
}

// What a plugin before this one left in the game is taken out in this one's first tick, and its file with it: a plugin that
// goes before a tick came leaves the file to the next.
void ReadLeftBehind() {
  const std::string path = LeftBehindPath();
  if (path.empty() || !ui::FileExists(path)) return;
  const auto take_away = [path] {
    std::error_code ignored;
    std::filesystem::remove(std::filesystem::u8path(path), ignored);
  };
  // An older game had this one's number.
  if (ui::FileWritten(path) < ui::ProcessStarted(static_cast<uint32_t>(_getpid()))) return take_away();
  std::string text, error;
  if (!ui::ReadText(path, &text, &error)) {
    log::Line("left behind: what the plugin before left cannot be read: %s", error.c_str());
    return;
  }
  const std::vector<LeftEntity> left = ReadLeftText(text);
  const LeftGame game = ReadLeftGame(text);
  log::Line("left behind: the plugin before left %zu in the game, to be taken out", left.size());
  if (game.studio && game.studio_lights.empty()) studio_lights::Expect();
  // The first job there is: a flight's own camera comes after it.
  script_tick::Post([left, game, take_away] {
    take_away();
    if (!LeftGameText(game).empty()) GiveBackLeftBehind(game);
    if (!left.empty()) TakeOutLeftBehind(left);
  });
}

// Documents\GTA6 Director\kept-film.json; empty as above.
std::string KeptPath() {
  const std::string home = ui::HomeFolder();
  if (home.empty()) return std::string();
  return home + "\\" + KeptFilmName({});
}

// Where Documents could not be written the film was kept in the other home folder (ui/files.h): that file; empty for
// no such folder.
std::string OtherKeptPath() {
  const std::string home = ui::OtherHomeFolder();
  return home.empty() ? home : home + "\\" + KeptFilmName({});
}

// The film as text, with the name of its file among the films. With g_mutex held.
std::string RecoveryText(const Document& doc) {
  const std::string name = RecoveryName(doc.file_path(), ui::FilmsFolders());
  return FilmToText(doc.film(), &name, doc.file_newer());
}

// The day of a moment, as a file's name has it: "2026-12-24". Today for none.
std::string DayOf(int64_t seconds) {
  const std::time_t at = static_cast<std::time_t>(seconds > 0 ? seconds : NowSeconds());
  std::tm day{};
  char text[32] = "film";
  if (localtime_s(&day, &at) == 0) std::snprintf(text, sizeof(text), "%04d-%02d-%02d", day.tm_year + 1900, day.tm_mon + 1, day.tm_mday);
  return text;
}

// A film that is not opened, put among the person's films by its text as it is, so that what a newer director wrote
// in it stays: beside the others of its project, while that is there. Its name there; empty, with the reason, when it could not
// be written.
std::string PutAmongFilms(std::string_view film_text, int64_t written, std::string* error) {
  const std::string folder = ui::FilmsFolder();
  if (folder.empty()) {
    *error = "Windows does not let the game write to Documents";
    return {};
  }
  const std::string day = DayOf(written), text(film_text);
  const std::string project = RecoveryProject(ListFilms({folder}), ReadRecoveryFile(film_text));
  for (int nth = 1; nth < 1000; ++nth) {
    const std::string name = RecoveredFilmName(day, nth);
    const std::string path = FilmPath(folder, project, name);
    if (!ui::FileExists(path)) return ui::WriteText(path, text, error, false) ? SceneName(project, name) : std::string();
    std::string there, ignored;
    if (ui::ReadText(path, &there, &ignored) && there == text) return SceneName(project, name);   // put there before: the file it is from could not go
  }
  *error = "there are too many recovered films of that day";
  return {};
}

// The film's own file when it says the same: its name there. Empty for none.
std::string SavedAs(const Film& film, const std::string& file) {
  if (file.empty()) return {};
  const FilmList list = ListFilms(ui::FilmsFolders());
  std::string text, error;
  Film other;
  const SavedFilm* saved = FindRecovered(list, file);
  const bool same = saved && ui::ReadText(saved->path, &text, &error) && FilmFromText(text, &other, &error) && FilmToText(other) == FilmToText(film);
  return same ? SceneName(saved->project, saved->name) : std::string();
}

// The film back as it was. Its file among the films is found again by its name and its project only (never a path read
// from the kept text), and is the film's file when the film is still that film. `written`: when the kept text was; a file saved
// since then holds more than the film may. With g_mutex held.
void RestoreDocument(Film film, const std::string& name, int64_t written, bool file_newer) {
  *g_doc = Document(std::move(film));
  g_doc->MarkRecovered();
  if (name.empty()) return;
  const FilmList list = ListFilms(ui::FilmsFolders());
  const SavedFilm* saved = FindRecovered(list, name);
  std::string original, error;
  Film previous;
  if (!saved || !ui::ReadText(saved->path, &original, &error) || !FilmFromText(original, &previous, &error)) return;
  if (previous.title != g_doc->film().title && saved->name != g_doc->film().title) return;
  g_doc->SetFilePath(saved->path);
  if (FilmToText(previous) == FilmToText(g_doc->film())) {
    g_doc->MarkSaved();
  } else if (file_newer || ui::FileWritten(saved->path) >= written) {   // to the second
    g_doc->MarkFileNewer(true);
    log::Line("film: its file %s was saved later than this film was kept", saved->name.c_str());
  }
}

// A film that does not become the one in hand, among the person's films, and they are told. With g_mutex held.
void SetFilmAside(std::string_view film_text, int64_t written) {
  std::string error;
  const std::string name = PutAmongFilms(film_text, written, &error);
  if (name.empty()) {
    log::Line("film: not put among the films: %s", error.c_str());
    return;
  }
  log::Line("film: put among the films as %s", name.c_str());
  Say("The film that was open before is in Films as \"" + name + "\".", 1);
}

// This copy wrote its own film for the next one: it never reads that back.
bool g_carried_out = false;
// The kept film this plugin opened: when it was written, and its text then (0 and empty: none).
int64_t g_carry_taken = 0;
std::string g_carry_taken_text;
CarryWatch g_carry_watch;
// The last reason a kept film could not be read, said once (the file stays for the next look).
std::string g_carry_unread;

// The plugin goes: a film with anything in it is written for the next one. With g_mutex held.
void CarryFilmOut() {
  if (!g_doc || !FilmWorthCarrying(g_doc->film())) return;
  const std::string path = CarryPath();
  std::string error = "Windows did not say where Documents is";
  if (path.empty() || !ui::WriteText(path, CarryText(NowSeconds(), {}, RecoveryText(*g_doc)), &error)) {
    log::Line("film: not kept for the next plugin: %s", error.c_str());
    return;
  }
  g_carried_out = true;
  log::Line("film: kept for the next plugin in %s", path.c_str());
}

// The film the plugin before kept, if it is fresh, is the film (core/film_carry TakeCarry says when it
// replaces the one in hand; else it is put among the person's films). The file goes once it was read; one that
// cannot be read yet stays for the next look. With g_mutex held, g_doc made.
void CarryFilmIn() {
  const uint32_t self = static_cast<uint32_t>(_getpid());
  // Films other games kept and nobody took (the game closed with the plugin in) go once stale.
  if (const std::string home = ui::HomeFolder(); !home.empty()) {
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::u8path(home), error)) {
      const uint32_t game = CarriedFilmGame(entry.path().filename().u8string());
      if (game == 0 || entry.path().extension() != ".json") continue;
      const int64_t written = ui::FileWritten(entry.path().u8string());
      const bool running = game != self && WriterStillRuns(ui::ProcessStarted(game), written);
      std::error_code ignored;
      if (written > 0 && CarryGoes(game, self, running, written, NowSeconds())) std::filesystem::remove(entry.path(), ignored);
    }
  }
  const std::string path = CarryPath();
  if (path.empty() || !ui::FileExists(path)) return;
  std::string text;
  std::string error;
  if (!ui::ReadText(path, &text, &error)) {
    if (error != g_carry_unread) log::Line("film: the one kept by the plugin before cannot be read yet: %s", error.c_str());
    g_carry_unread = error;
    return;
  }
  g_carry_unread.clear();
  // Taken away on every way out but one: a film there was no memory for is still there.
  const auto taken = [&path] {
    std::error_code ignored;
    std::filesystem::remove(std::filesystem::u8path(path), ignored);
  };
  int64_t written = 0;
  std::vector<CarriedLease> leases;
  std::string_view film_text;
  if (!ReadCarryText(text, &written, &leases, &film_text) || !CarryIsFresh(written, NowSeconds(), ui::ProcessStarted(self))) {
    log::Line("film: the one kept by the plugin before is stale and was not opened");
    taken();
    return;
  }
  const bool empty = !FilmWorthCarrying(g_doc->film());
  if (!TakeCarry(empty, g_carry_taken, !empty && FilmToText(g_doc->film()) == g_carry_taken_text, written)) {
    log::Line("film: a kept film was found but the film in hand stays (%lld s old)", static_cast<long long>(NowSeconds() - written));
    SetFilmAside(film_text, written);
    taken();
    return;
  }
  Film film;
  std::string origin;
  bool newer = false;
  if (!FilmFromText(film_text, &film, &error, &origin, &newer)) {
    log::Line("film: the one kept by the plugin before did not open: %s", error.c_str());
    SetFilmAside(film_text, written);
    taken();
    return;
  }
  if (newer) origin.clear();   // never saved over its own file, for this director leaves out what it does not know
  RestoreDocument(std::move(film), origin, written, ReadRecoveryFileNewer(film_text));
  g_carry_watch.Taken(SteadySeconds(), g_doc->serial());
  g_carry_taken = written;
  taken();
  g_carry_taken_text = FilmToText(g_doc->film());
  log::Line("film: opened the one the plugin before kept (%lld s old)", static_cast<long long>(NowSeconds() - written));
}

// One there was no memory for is not read again: the kept film (KeptFilmIn) has the same changes. With g_mutex held.
bool g_carry_broke = false;
void ReadCarried() {
  char broke[kWhyRoom] = "";
  if (RunWork([] { CarryFilmIn(); }, broke)) return;
  g_carry_broke = true;
  RunWork([&] { log::Line("film: the one the plugin before kept was not read: %s", broke); });
}

// The swap ejects the old copy before the new one comes, but a look twice a second for as long as this
// copy lives costs one check that a file is there, and finds a film written late. With g_mutex held.
void CarryFilmLater() {
  if (g_carried_out || g_carry_broke || !g_carry_watch.Look(SteadySeconds())) return;
  const std::string path = CarryPath();
  if (!path.empty() && ui::FileExists(path)) ReadCarried();
}

// The document and its revision as last written (or as found when this plugin came), when that was,
// and the thread writing it.
uint64_t g_kept_serial = 0, g_kept_revision = 0;
std::string g_kept_file;
std::chrono::steady_clock::time_point g_kept_at{};
std::thread g_kept_thread;
std::atomic<bool> g_kept_busy{false};
std::atomic<int> g_kept_failures{0};         // writes that failed one after another; 0 once one is done
std::atomic<bool> g_kept_in_the_way{false};  // a film kept before, which could be neither opened nor moved, is still in its place
std::string g_kept_error;                    // why the last failed; the thread's while g_kept_busy
double g_kept_took = 0;                      // seconds the last took, as above
bool g_kept_told = false;                    // the person was told that it fails
// The film that came back is on trial (core/film_carry.h kFilmTriedSeconds): its document, 0 for none, and when the
// director's camera came on in it (SteadySeconds), 0 while it has not.
uint64_t g_trial_serial = 0;
double g_trial_from = 0;
bool g_files_off = false;   // the plugin is leaving: no write is begun any more (Shutdown)

// Documents\GTA6 Director\kept-film-tried.txt: there while a film that came back is on trial, so the next game knows
// when this one closed in the middle of it. Empty as above.
std::string TriedPath() {
  const std::string home = ui::HomeFolder();
  return home.empty() ? home : home + "\\kept-film-tried.txt";
}

// The trial is over: the film's people have been there for a while, another film is open, or the plugin leaves.
void EndTrial() {
  if (g_trial_serial == 0) return;
  g_trial_serial = 0;
  std::error_code ignored;
  if (const std::string path = TriedPath(); !path.empty()) std::filesystem::remove(std::filesystem::u8path(path), ignored);
}

// With g_mutex held, every frame of the game.
void TrialStep() {
  if (g_trial_serial == 0) return;
  if (g_doc->serial() != g_trial_serial) {
    EndTrial();
  } else if (g_trial_from == 0) {
    if (!fly::Get().flying) return;
    g_trial_from = SteadySeconds();
    // Before the first of its people is there. Not waited for on the disk: the game may close, not the machine.
    if (const std::string path = TriedPath(); !path.empty()) std::ofstream(std::filesystem::u8path(path)) << "on trial\n";
  } else if (SteadySeconds() - g_trial_from >= kFilmTriedSeconds) {
    EndTrial();
  }
}

// A kept file that cannot be read goes out of the way of the next one, beside it. Its name there; empty with the reason.
std::string MoveUnreadFilm(const std::string& path, std::string* error) {
  const std::filesystem::path folder = std::filesystem::u8path(path).parent_path();
  const std::string day = DayOf(0);
  for (int nth = 1; nth < 1000; ++nth) {
    const std::string name = UnreadFilmName(day, nth);
    const std::string to = (folder / std::filesystem::u8path(name)).u8string();
    if (!ui::FileExists(to)) return ui::RenameFile(path, to, error) ? name : std::string();
  }
  *error = "there are too many of them";
  return {};
}

constexpr char kStaysBeside[] = ". It stays in the GTA6 Director folder, and is renamed to kept-film-unread there once this film changes.";

// One kept film, as the plugin comes (core/film_carry.h KeptFate): true when it is the film now. `tried`: the one
// opened last was on trial when its game closed. With g_mutex held.
bool KeptFilmFrom(const std::string& path, bool tried) {
  std::string text, error, origin;
  // Another program may have it for a moment.
  bool read = ui::ReadText(path, &text, &error);
  for (int again = 0; !read && again < 4; ++again) {
    Sleep(50);
    read = ui::ReadText(path, &text, &error);
  }
  int64_t written = 0;
  uint32_t writer = kKeptByNobody;
  std::string_view film_text;
  Film film;
  bool newer = false;
  const bool kept = read && ReadKeptText(text, &written, &writer, &film_text);
  const bool whole = kept && FilmFromText(film_text, &film, &error, &origin, &newer);
  const uint32_t self = static_cast<uint32_t>(_getpid());
  KeptFilmFound found;
  found.film_empty = !FilmWorthCarrying(g_doc->film()) && g_carry_taken == 0;
  found.writer = kept ? writer : kKeptByNobody;
  found.self = self;
  found.writer_running = kept && writer != kKeptByNobody && writer != self && WriterStillRuns(ui::ProcessStarted(writer), written);
  found.written = written;
  found.now = NowSeconds();
  found.readable = whole && !newer;
  found.worth = whole && FilmWorthCarrying(film);
  found.tried = tried;
  const long long age = static_cast<long long>(found.now - written);
  switch (FateOfKeptFilm(found)) {
    case KeptFate::Leave:
      if (found.worth) log::Line("film: the one kept on disk by game %u is left alone (%lld s old)", writer, age);
      return false;
    case KeptFate::Open:
      RestoreDocument(std::move(film), origin, written, ReadRecoveryFileNewer(film_text));
      if (writer == self) {
        // The director was away and comes back into the same game. A film the plugin before may still write as it
        // leaves is later than this, and takes its place while nobody has changed it.
        g_carry_taken = written;
        g_carry_taken_text = FilmToText(g_doc->film());
      } else {
        g_trial_serial = g_doc->serial();
        g_trial_from = 0;
      }
      log::Line("film: opened the one kept on disk by game %u (%lld s old)", writer, age);
      if (g_doc->file_newer()) {
        Say("The film kept from last time is back. Its saved file is newer: Save asks before it replaces it.", 2);
      } else {
        Say(writer == self ? "The film is back as you left it." : "The film is back as it was when the game closed.", 1);
      }
      return true;
    case KeptFate::SetAside:
      break;
  }
  // Not opened, and never lost for that: the next change of the film in hand is written over this file.
  std::error_code ignored;
  std::string name = found.readable ? SavedAs(film, origin) : std::string();
  const bool saved = !name.empty();
  if (!saved && (whole || newer)) name = PutAmongFilms(film_text, written, &error);
  if (!name.empty()) {
    std::filesystem::remove(std::filesystem::u8path(path), ignored);
    log::Line("film: the one kept on disk by game %u was not opened (%lld s old%s); it is among the films as %s", writer, age,
              tried ? ", the game closed on it before" : newer ? ", of a newer director" : "", name.c_str());
    if (tried && found.readable) {
      Say("The game closed soon after \"" + name + "\" came back, so it was not opened again. It is in Films.", 2);
    } else if (!saved) {
      Say("The film you had not saved is in Films as \"" + name + "\".", 1);
    }
    return false;
  }
  log::Line("film: the one kept on disk could not be opened: %s", error.c_str());
  name = MoveUnreadFilm(path, &error);
  if (!name.empty()) {
    log::Line("film: it is beside where it was, as %s", name.c_str());
    Say("The film kept from last time could not be opened. It is in the GTA6 Director folder as " + name + ".", 2);
  } else {
    log::Line("film: nor could it be moved: %s", error.c_str());
    if (path == KeptPath()) g_kept_in_the_way.store(true);   // nothing is written over it (KeepFilm)
    Say("The film kept from last time could not be opened: " + error + kStaysBeside, 2);
  }
  return false;
}

// The plugin comes into the game: a film kept by a game that has gone since (it crashed, or was closed
// with the plugin in) is the film, when this one has nothing and no swap carried one. Any other is put among
// the person's films before the first change is written over it. With g_mutex held, g_doc made.
void KeptFilmIn() {
  std::error_code ignored;
  const std::string tried_path = TriedPath();
  const bool tried = !tried_path.empty() && ui::FileExists(tried_path);
  if (tried) std::filesystem::remove(std::filesystem::u8path(tried_path), ignored);
  // The later one first: a game that could not write to Documents kept its film elsewhere.
  std::vector<std::string> paths;
  for (const std::string& path : {KeptPath(), OtherKeptPath()}) {
    if (!path.empty() && ui::FileExists(path)) paths.push_back(path);
  }
  if (paths.size() == 2 && ui::FileWritten(paths[1]) > ui::FileWritten(paths[0])) {
    std::swap(paths[0], paths[1]);
  } else if (paths.size() == 2 && !ui::HomeIsDocuments()) {
    paths.pop_back();   // it was looked at when this one was written, and cannot be taken away: it came back at every start
  }
  std::string opened;
  for (const std::string& path : paths) {
    if (KeptFilmFrom(path, tried)) opened = path;
  }
  if (!ui::HomeIsDocuments()) {
    Say("Windows does not let the game write to Documents. Your films go to " + ui::HomeFolder() + " for now.", 2);
  }
  if (opened.empty()) {
    g_kept_serial = g_doc->serial();
    g_kept_revision = g_doc->revision();
    return;
  }
  g_kept_serial = 0;   // written again as this game's
  if (opened == KeptPath() || g_kept_in_the_way.load()) return;
  // The other folder's file goes once the film is where this game keeps it: else it came back again next time.
  std::string error;
  if (ui::WriteText(KeptPath(), KeptText(NowSeconds(), static_cast<uint32_t>(_getpid()), RecoveryText(*g_doc)), &error)) {
    std::filesystem::remove(std::filesystem::u8path(opened), ignored);
  }
}

// A moment after each change the film is written for after a crash, on a thread of its own (the text of a long
// recording takes a while to make, and a write waits for the disk). One that fails is tried again, and the person
// told. With g_mutex held.
void KeepFilm() {
  if (!g_doc || g_kept_busy.load()) return;
  const int failures = g_kept_failures.load();
  if (failures == 0) {
    g_kept_told = false;
  } else if (failures >= kKeepFailuresTold && !g_kept_told) {
    g_kept_told = true;
    Say("This film is not being kept for after a crash: " + g_kept_error + ". Save it yourself.", 2);
  }
  const auto now = std::chrono::steady_clock::now();
  const bool changed = g_doc->serial() != g_kept_serial || g_doc->revision() != g_kept_revision ||
                       g_doc->file_path() != g_kept_file;
  // A long one rests three times as long as it took: it is not written without end while a slider is dragged.
  const double since = std::chrono::duration<double>(now - g_kept_at).count() - 4.0 * g_kept_took;
  if (!KeepFilmNow(changed, since, failures > 0)) return;
  g_kept_serial = g_doc->serial();
  g_kept_revision = g_doc->revision();
  g_kept_file = g_doc->file_path();
  g_kept_at = now;
  const std::string path = KeptPath();
  if (path.empty()) {
    g_kept_error = "Windows does not let the game write to Documents";
    g_kept_failures.fetch_add(1);
    return;
  }
  if (g_kept_thread.joinable()) g_kept_thread.join();   // done: it was not busy
  g_kept_busy.store(true);
  char none[kWhyRoom] = "";
  const bool runs = RunWork([&] {
  // Its time is that of the film taken here: one saved while the text is made is the later one.
  g_kept_thread = std::thread([path, film = g_doc->film(), name = RecoveryName(g_doc->file_path(), ui::FilmsFolders()), file_newer = g_doc->file_newer(),
                               written = NowSeconds()]() {
    const double from = SteadySeconds();
    std::string error;
    bool ok = false;
    try {
      std::string moved;
      if (g_kept_in_the_way.load() && ui::FileExists(path)) {
        moved = MoveUnreadFilm(path, &error);
        if (!moved.empty()) log::Line("film: the one that could not be opened is beside where it was, as %s", moved.c_str());
        ok = !moved.empty();
      } else {
        ok = true;
      }
      if (ok) {
        g_kept_in_the_way.store(false);
        ok = ui::WriteText(path, KeptText(written, static_cast<uint32_t>(_getpid()), FilmToText(film, &name, file_newer)), &error);
      }
    } catch (const std::bad_alloc&) {
      ok = false;
      error = "there is too little memory";
    } catch (const std::exception& broke) {
      ok = false;
      error = broke.what();
    }
    if (!ok) log::Line("film: not kept on disk: %s", error.c_str());
    g_kept_error = error;
    g_kept_took = SteadySeconds() - from;
    g_kept_failures.store(ok ? 0 : g_kept_failures.load() + 1);
    g_kept_busy.store(false);
  });
  }, none);
  if (runs) return;
  log::Line("film: not kept on disk: %s", none);
  g_kept_error = none;
  g_kept_failures.fetch_add(1);
  g_kept_busy.store(false);
}

void SayOfTheQueue();
// Every frame of the game, on its script thread, the camera on or not: the looks for a carried film and
// the writing of the kept one. Passed over in a frame the film is busy.
void FilmFilesStep(float) {
  std::unique_lock<std::mutex> lock(g_mutex, std::try_to_lock);
  if (!lock.owns_lock() || !g_doc || g_files_off) return;
  film_movement::Follow(*g_doc);
  SayOfTheQueue();
  // Tick runs with the camera on alone: whom a closed film had asked for came after it was off, and stood beside the person.
  if (!fly::Get().flying && !g_makes.empty()) PumpMaking(true);
  if (g_queue_runs.load()) return;   // the queue's scenes are not the person's film
  CarryFilmLater();
  TrialStep();
  KeepFilm();
}

// --- the render queue (core/render_queue.h) ---------------------------------------------------------
//
// Documents\GTA6 Director\Render Queue: queue.json, and each scene's film as it was added, "<id>.gta6film". The run has
// a thread of its own: it opens a scene, waits until everyone in it is there and dressed, has WriteVideo make the
// video, and goes on with the next. The person's film is put aside for that long, unsaved changes and all.

std::mutex g_queue_mutex;   // taken last: no other lock is asked for while it is held
RenderQueue g_queue;
bool g_queue_read = false;  // the list is in hand; before that nothing is written over it
std::string g_queue_shut;   // why it could not be read the last time
bool g_queue_shut_told = false;   // ... and the person knows
ReadAgain g_queue_again;    // when it is tried again (GetTickCount64)
bool g_queue_unwritten = false;   // the last write failed, and the person was told
std::string g_queue_says;         // for the person: Say wants the film's lock, which is never asked for here (SayOfTheQueue)
std::atomic<bool> g_queue_speaks{false};
ui::QueueNow g_queue_now;   // but for the queue itself
std::shared_ptr<const ui::QueueNow> g_queue_shown;
std::thread g_queue_thread;

std::string QueueListPath() {
  const std::string folder = ui::QueueFolder();
  return folder.empty() ? folder : folder + "\\" + kQueueList;
}
std::string QueuedFilmPath(int id) { return ui::QueueFolder() + "\\" + std::to_string(id) + ui::kFilmExtension; }

void TellOfTheQueueLocked(std::string text) {
  log::Line("queue: %s", text.c_str());
  g_queue_says = std::move(text);
  g_queue_speaks.store(true);
}
// Every frame of the game, with g_mutex held.
void SayOfTheQueue() {
  if (!g_queue_speaks.load()) return;
  std::unique_lock<std::mutex> lock(g_queue_mutex, std::try_to_lock);
  if (!lock.owns_lock()) return;
  g_queue_speaks.store(false);
  Say(std::exchange(g_queue_says, {}), 2);
}

// The queue's folder as it is now. False with the reason when its list is there and cannot be read.
bool LookAtTheQueuesFolder(QueueOnDisk* disk, std::string* error) {
  *disk = {};
  const std::string folder = ui::QueueFolder();
  if (folder.empty()) return true;
  std::error_code code;
  for (std::filesystem::directory_iterator it(std::filesystem::u8path(folder), code), end; !code && it != end; it.increment(code)) {
    disk->files.push_back(it->path().filename().u8string());
  }
  disk->folder = !code;
  if (!disk->folder || !disk->list()) return true;
  return disk->readable = ui::ReadText(folder + "\\" + kQueueList, &disk->text, error);
}

// With g_queue_mutex held: the list as the disk has it, once. False while it cannot be read, as when a program has it open or a
// cloud drive has it elsewhere: it is looked at again later, and at once when something is to be put in (`at_once`).
bool ReadQueueLocked(bool at_once = false) {
  if (g_queue_read) return true;
  const uint64_t began = GetTickCount64();
  if (!g_queue_again.Due(began, at_once)) return false;
  const auto failed = [&](std::string why, const std::string& told) {
    if (!told.empty() && !std::exchange(g_queue_shut_told, true)) TellOfTheQueueLocked(told);
    g_queue_shut = std::move(why);
    g_queue_again.Failed(began, GetTickCount64());
    return false;
  };
  QueueOnDisk disk;
  std::string error;
  if (!LookAtTheQueuesFolder(&disk, &error)) return failed(error, "The render queue's list cannot be read now: " + error + ". Nothing is added to it until it can.");
  QueueRead read = ReadQueue(disk, &g_queue, &error);
  if (read == QueueRead::Damaged) {   // beside it, before the next one is written in its place
    std::string moved_error;
    const std::string path = QueueListPath(), folder = ui::QueueFolder() + "\\";
    int nth = 1;
    while (nth < 1000 && ui::FileExists(folder + "queue-unread-" + std::to_string(nth) + ".json")) ++nth;
    const std::string name = "queue-unread-" + std::to_string(nth) + ".json";
    if (nth == 1000 || !ui::RenameFile(path, folder + name, &moved_error)) {
      return failed("it is damaged", "The render queue's list is damaged (" + error + ") and could not be put aside. Nothing is added to it.");
    }
    TellOfTheQueueLocked("The render queue's list was damaged and could not be read. It is " + name + " in its folder now, with the films of its scenes, and the queue is empty.");
    disk.files.erase(std::remove_if(disk.files.begin(), disk.files.end(), [](const std::string& one) { return SamePath(one, kQueueList); }), disk.files.end());
    read = ReadQueue(disk, &g_queue, &error);
  }
  // No folder is no empty list: it may be there in a moment.
  if (read != QueueRead::InHand) return failed(error, "The render queue's folder cannot be reached now. What waits in it is not shown, and nothing is added to it until it can.");
  g_queue_shut.clear();
  g_queue_shut_told = false;
  g_queue_shown.reset();   // it showed an empty one until now
  return g_queue_read = true;
}
// ... and with the reason for the person when it is not in hand.
bool QueueInHandLocked(std::string* error) {
  if (ReadQueueLocked(true)) return true;
  if (error) *error = "the render queue's list cannot be read now: " + g_queue_shut;
  return false;
}

// With g_queue_mutex held, after a change: on disk, and shown.
void QueueChangedLocked(bool written = true) {
  auto now = std::make_shared<ui::QueueNow>(g_queue_now);
  now->queue = g_queue;
  g_queue_shown = std::move(now);
  std::string error;
  if (!written || !g_queue_read) return;
  const std::string path = QueueListPath();
  if (!path.empty() && ui::WriteText(path, g_queue.Text(), &error)) {
    g_queue_unwritten = false;
    return;
  }
  if (path.empty()) error = "Windows did not say where Documents is";
  if (std::exchange(g_queue_unwritten, true)) log::Line("queue: its list was not written: %s", error.c_str());
  else TellOfTheQueueLocked("The render queue's list was not saved: " + error + ". Its last changes are lost when the game closes.");
}

std::shared_ptr<const ui::QueueNow> QueueShown() {
  std::lock_guard<std::mutex> lock(g_queue_mutex);
  ReadQueueLocked();
  if (!g_queue_shown) QueueChangedLocked(false);
  return g_queue_shown;
}

bool QueueWindowOpens(std::string* why) {
  std::lock_guard<std::mutex> lock(g_queue_mutex);
  if (QueueInHandLocked(why)) return true;
  if (g_queue_speaks.load()) why->clear();   // said with this very look
  else *why = "The render queue is not shown: " + *why + ".";
  return false;
}

// Puts a film into the queue, through one camera of one of its shots. Its id there, 0 with the reason for none.
int AddToQueue(const Film& film, const std::string& source, uint64_t document, int shot, int camera, ExportSettings settings,
                std::string* name, bool* again, std::string* error) {
  if (settings.folder.empty()) settings.folder = ui::VideosFolder();
  if (settings.folder.empty() || ui::QueueFolder().empty()) {
    *error = "Windows did not say where Documents is";
    return 0;
  }
  LeaveOutWhatItHasNot(film, shot, camera, &settings);   // the queue says how it will be made
  const ExportPlan plan = PlanExport(settings, SourceOf(film, shot, camera));
  if (!plan.ok) {
    *error = plan.problem;
    if (!error->empty() && error->back() == '.') error->pop_back();
    return 0;
  }
  RenderJob job;
  job.name = RenderNameOf(film, shot, camera, source);
  job.source = source;
  job.document = document;
  job.shot = shot;
  job.camera = camera;
  job.added = NowSeconds();
  job.settings = std::move(settings);
  const std::string text = FilmToText(film);
  std::lock_guard<std::mutex> lock(g_queue_mutex);
  if (!QueueInHandLocked(error)) return 0;
  const RenderQueue before = g_queue;
  const int id = g_queue.Add(std::move(job), again);
  if (!ui::WriteText(QueuedFilmPath(id), text, error)) {
    g_queue = before;
    return 0;
  }
  *name = g_queue.Find(id)->name;
  QueueChangedLocked();
  log::Line("queue: %s %s (%s)", name->c_str(), *again ? "is there already and has this version now" : "added", RenderQueueSummary(g_queue).c_str());
  return id;
}

// The world as it is now, where the film does not say: the queue makes it later, after others that change it.
void FillTheFilmsWorld(FilmWorld* world) {
  if (world->hour < 0) world->hour = PlainHour();
  if (world->clock_runs < 0) world->clock_runs = g_clock_runs ? 1 : 0;
  if (world->wetness < 0) world->wetness = g_wetness;
  if (world->people < 0) world->people = population::Get().held ? 0 : 1;
  if (world->parked < 0) world->parked = population::Get().parked_cleared ? 0 : 1;
  if (!world->weather.empty() && world->weather != kOwnWeather) return;
  for (const WeatherKind& kind : kWeatherKinds) {
    if (g_weather >= 0 ? &kind == &kWeatherKinds[g_weather] : Joaat(kind.id) == g_weather_seen) world->weather = kind.id;
  }
}

// The open film, from the editor's frame or a command: g_mutex is held.
bool QueueOpenFilmLocked(ExportSettings settings, std::string* said) {
  if (!g_doc) return false;
  const Item* camera = CameraInUse();
  Film film = g_doc->film();
  film.look = LookPageNow();
  FillTheFilmsWorld(&film.world);
  std::string name, error;
  bool again = false;
  const int id = AddToQueue(film, g_doc->file_path(), g_doc->serial(), g_doc->shot_index(), camera ? camera->id : 0, settings, &name, &again, &error);
  if (!id) {
    *said = "Not added to the render queue: " + error + ".";
    return false;
  }
  KeepPreview(QueuedFilmPath(id), g_doc->file_path());
  const int waiting = QueueShown()->queue.Count(RenderState::Waiting);
  *said = again ? name + " is in the render queue: it has this version now."
                : name + " is in the render queue, " + (waiting == 1 ? "the only one waiting." : std::to_string(waiting) + " waiting.");
  return true;
}

bool QueueFilmFiles(const std::vector<std::string>& paths, const ExportSettings& settings, const PersonsFilm& open, std::string* said) {
  int added = 0, updated = 0;
  std::string problem;
  {   // once for them all: a list that cannot be read may take long to say so
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    if (!QueueInHandLocked(&problem)) {
      *said = "Not added to the render queue: " + problem + ".";
      return false;
    }
  }
  for (const std::string& path : paths) {
    std::string text, error, name;
    Film film;
    bool again = false, ok = ui::ReadText(path, &text, &error) && FilmFromText(text, &film, &error);
    if (ok) {
      ExportSettings own = settings;
      TakeCaptureRange(film.shots.front(), &own);
      const Item* camera = ViewCamera(film.shots.front(), 0);
      const uint64_t document = !open.path.empty() && SamePath(open.path, path) ? open.serial : 0;
      ok = AddToQueue(film, path, document, 0, camera ? camera->id : 0, own, &name, &again, &error) != 0;
    }
    if (ok) ++(again ? updated : added);
    else if (problem.empty()) problem = std::filesystem::u8path(path).stem().u8string() + ": " + error;
  }
  const int not_added = static_cast<int>(paths.size()) - added - updated;
  *said = added || !updated ? std::to_string(added) + (added == 1 ? " film" : " films") + " added to the render queue" : std::string();
  if (updated) *said += (said->empty() ? "" : ", ") + std::to_string(updated) + " brought up to date";
  if (not_added) *said += ", " + std::to_string(not_added) + " not (" + problem + ")";
  *said += ".";
  return added + updated > 0;
}

// What the director has of its own, beside the film: a scene without a word about it is made with what was there when
// the queue began, and the person has it back afterwards.
struct OwnSession {
  float hour = 0, hour_before = -1, wetness = 0;
  bool clock_runs = true, parked_cleared = false;
  int weather = -1;
  Grade grade;
};
OwnSession SessionNow() {
  return {PlainHour(), g_hour_before, g_wetness, g_clock_runs, population::Get().parked_cleared, g_weather, g_grade};
}
void SessionBack(const OwnSession& own) {
  g_hour_wish = own.hour;
  g_hour_before = own.hour_before;
  g_wetness = own.wetness;
  g_clock_runs = own.clock_runs;
  g_weather = own.weather;
  g_grade = g_grade_now = own.grade;
  population::ClearParked(own.parked_cleared);
}

// The person's film while the queue has the director: whole, with its undo steps. Guarded by g_mutex.
struct PutAside {
  std::unique_ptr<Document> doc;
  OwnSession own;
  FreePose camera;
};
PutAside g_aside;

// The film the person has open, also while the render queue has put it aside: added from its file, it is that film too, and has
// its set as they broke it (RenderJob::document). With g_mutex held.
PersonsFilm PersonsFilmLocked() {
  const Document* open = g_aside.doc ? g_aside.doc.get() : g_doc.get();
  return open ? PersonsFilm{open->file_path(), open->serial()} : PersonsFilm{};
}

// The open film for a diagnostic, as it is at this moment: a copy, whose text is made by whoever calls it, for that of a long
// recording takes a while. Nothing when there is no memory for it. With g_mutex held.
std::function<std::string()> OpenFilmText() {
  std::function<std::string()> text;
  char broke[kWhyRoom] = "";
  if (!RunWork([&] {
        const Document& doc = g_aside.doc ? *g_aside.doc : *g_doc;
        text = [film = doc.film(), name = RecoveryName(doc.file_path(), ui::FilmsFolders())] { return FilmToText(film, &name); };
      }, broke)) {
    log::Line("diagnostic: the open film is not in it: %s", broke);
    return nullptr;
  }
  return text;
}

// Films' files were moved, renamed or deleted: what was kept by their names follows them. With g_mutex held.
void FilmFilesMoved(const std::vector<FilmChange>& changes) {
  bool queued = false, in_hand = false;
  if (std::any_of(changes.begin(), changes.end(), [](const FilmChange& change) { return !change.to.empty(); })) {
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    in_hand = QueueInHandLocked(nullptr);
  }
  for (const FilmChange& change : changes) {
    g_previews.Forget(change.from);
    g_previews.Forget(change.to);
    if (g_aside.doc) FollowFilm(g_aside.doc.get(), change);
    {
      std::lock_guard<std::mutex> lock(g_reel_mutex);
      if (!g_saved_unseen.empty() && SamePath(g_saved_unseen, change.from)) g_saved_unseen = change.to;
    }
    if (change.to.empty() || !in_hand) continue;   // its scenes in the queue are made of the film as it was added
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    queued |= g_queue.FilmMoved(change.from, change.to);
  }
  if (!queued) return;
  {
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    QueueChangedLocked(false);
  }
  g_previews.Work([] {   // its list on disk, away from the frame
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    QueueChangedLocked();
  });
}

// The film's actors the game made no person for: a video is made without them. In words; empty for none. With g_mutex held.
std::string PeopleNotMade() {
  int missing = 0;
  for (const Item& item : g_doc->shot().items) {
    if (item.kind == ItemKind::Actor && item.marked && !item.hidden && !item.kit.empty() && g_leases.count(item.id) == 0 &&
        !MakingFor(item.id) && PersonNow(item) != NotMade::kAsk) ++missing;
  }
  return missing == 0 ? std::string() : missing == 1 ? std::string("1 person") : std::to_string(missing) + " people";
}

// How many screens of the open scene are there without the video they should show. With g_mutex held.
int ScreensWithoutVideo() {
  int videos = 0;
  for (const Item& item : g_doc->shot().items) {
    if (item.hidden || item.kind != ItemKind::Prop || item.kit.empty() || item.screen_movie.empty()) continue;
    const scene_props::Status prop = scene_props::Of(item.id);
    if (prop.there && !prop.movie_playing) ++videos;
  }
  return videos;
}

// What a video of the open scene is made without, in words; empty for nothing. With g_mutex held.
std::string MadeWithout() {
  std::string out = PeopleNotMade();
  const auto add = [&](const char* what) { out += out.empty() ? what : std::string(" and ") + what; };
  if (!film_lut::Get().problem.empty()) add("its LUT");
  if (!StudioLightsOf(g_doc->shot()).empty() && !studio_lights::Get().why.empty()) add("its studio lights");
  const int videos = ScreensWithoutVideo();
  int props = 0;
  bool walked = false;   // though its takes have the movement they were recorded with
  for (const Item& item : g_doc->shot().items) {
    if (item.hidden) continue;
    if (item.kind == ItemKind::Prop && !item.kit.empty() && !scene_props::Of(item.id).there) ++props;
    if (item.kind != ItemKind::Actor || !HasRealMovement(item)) continue;
    const auto lease = g_leases.find(item.id);
    if (lease != g_leases.end() && !lease->second.real.why.empty()) walked = true;
    const auto missing = [](const BodyUse& use) { return use.has() && use.on && film_movement::StateOf(use.file) == BodyStore::State::Missing; };
    if (missing(item.seat_body) || std::any_of(item.walks.begin(), item.walks.end(), [&](const Walk& walk) { return missing(walk.body); })) walked = true;
  }
  if (props) add(props == 1 ? "1 prop" : (std::to_string(props) + " props").c_str());
  if (videos) add(videos == 1 ? "1 screen video" : (std::to_string(videos) + " screen videos").c_str());
  if (walked) add("some of its recorded movement");
  return out;
}

// Something of the open scene is still on its way, in words; empty when everything is there. With g_mutex held.
std::string SceneWaitsFor() {
  if (g_scene_serial != g_doc->serial()) return "the scene";
  int missing = 0, dressing = 0;
  for (const Item& item : g_doc->shot().items) {
    if (item.kind != ItemKind::Actor || !item.marked || item.kit.empty() || PersonNow(item) == NotMade::kGivenUp) continue;
    const auto lease = g_leases.find(item.id);
    actors::Actor actor;
    if (lease == g_leases.end() || !actors::Find(lease->second.actor, &actor) || !actor.there) {
      ++missing;
      continue;
    }
    if (StillDresses(item, lease->second, actor)) ++dressing;
  }
  if (missing) return missing == 1 ? "1 person" : std::to_string(missing) + " people";
  if (film_lut::Get().reading) return "its LUT";
  if (!StudioLightsOf(g_doc->shot()).empty() && studio_lights::Get().coming) return "its studio lights";
  if (dressing) return dressing == 1 ? "1 person to be dressed" : std::to_string(dressing) + " people to be dressed";
  return SomeoneToCome() ? "its vehicles and clips" : "";
}

void QueueStep(const std::string& step) {
  std::lock_guard<std::mutex> lock(g_queue_mutex);
  if (g_queue_now.step == step) return;
  g_queue_now.step = step;
  QueueChangedLocked(false);
}

bool VideoBusy() {
  std::lock_guard<std::mutex> lock(g_video_mutex);
  return g_video.busy;
}

constexpr double kSceneWaitsMost = 240.0;   // seconds for its people and vehicles: then it is made with those there are
constexpr double kSceneCalm = 2.0;          // seconds everything has been there

// Whether the film in that file is this one, but for the world and the look the queue wrote into it.
bool SameSceneAsFile(const Film& film, const std::string& path) {
  std::string text, error;
  Film saved;
  if (path.empty() || !ui::ReadText(path, &text, &error) || !FilmFromText(text, &saved, &error)) return false;
  saved.world = film.world;
  const std::string lut = saved.look.lut;
  saved.look = film.look;
  saved.look.lut = lut;
  return FilmToText(saved) == FilmToText(film);
}

// The one video its scenes are being made into, and what they all have of the first of them.
struct OneMade {
  JoinedVideo* video = nullptr;
  int scene = 0;
  double fade_out = 0;        // into the scene after this one
  ExportSettings first;
  int fps = 0;                // 0 before the first is planned
  bool portrait = false;
};

// Makes one scene of the queue: false with a reason, or `stopped` when the person ended it or the camera went off.
// `begun`: its video was begun and is not whole, so it may be tried again.
// With `one`, into that video, and no file of its own.
bool MakeQueued(const RenderJob& job, std::string* note, std::string* output, bool* stopped, bool* begun, OneMade* one = nullptr) {
  const std::string kept = QueuedFilmPath(job.id);
  const bool saved_since = !job.source.empty() && SavedSince(job, ui::FileWritten(job.source));
  std::string text, error;
  Film film;
  ExportSettings settings = job.settings;
  // The film's own file, if it was saved again since; else, or if that cannot be read any more, the film as added.
  if (saved_since && ui::ReadText(job.source, &text, &error) && FilmFromText(text, &film, &error) &&
      job.shot < static_cast<int>(film.shots.size())) {
    if (job.settings.range != ExportRange::CameraKeys || film.shots[static_cast<size_t>(job.shot)].capture_in >= 0)
      TakeCaptureRange(film.shots[static_cast<size_t>(job.shot)], &settings);
    log::Line("queue: %s was saved after it was added: made as saved", job.name.c_str());
  } else if (!ui::ReadText(kept, &text, &error) || !FilmFromText(text, &film, &error)) {
    *note = "its film could not be read: " + error;
    return false;
  }
  // What is made shows what the film's own file has too, if that is this scene.
  const bool as_saved = SameSceneAsFile(film, job.source);
  if (one) settings = SettingsInOneVideo(one->first, one->fps ? one->fps : one->first.fps, settings);
  const ExportSource source = SourceOf(film, job.shot, job.camera);
  const ExportPlan plan = PlanExport(settings, source);
  if (!plan.ok) {
    *note = plan.problem;
    return false;
  }
  if (one && one->fps == 0) {
    one->fps = plan.fps;
    one->portrait = source.portrait;
  } else if (one && one->portrait != source.portrait) {
    *note = source.portrait ? "it is upright, and the scenes before it are wide: one video has one shape"
                            : "it is wide, and the scenes before it are upright: one video has one shape";
    return false;
  }
  {
    FilmLock lock(g_mutex);
    if (!g_ui || !fly::Get().flying) {
      *stopped = true;
      *note = "the director's camera is off";
      return false;
    }
    SessionBack(g_aside.own);
    g_ui->ShowFilm(std::move(film), job.source);
    g_scenery_of = job.document;
    g_doc->SelectShot(job.shot);
    if (const Item* camera = ViewCamera(g_doc->shot(), job.camera)) g_doc->Select(camera->id);
    g_doc->SetPlayhead(plan.first);
    g_doc->SetLookingThrough(true);
    Apply(false);
  }
  using Clock = std::chrono::steady_clock;
  const auto began = Clock::now();
  auto calm = began;
  std::string waits;
  while (!g_queue_stop.load()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    if (!fly::Get().flying) {
      *stopped = true;
      *note = "the director's camera is off";
      return false;
    }
    {
      FilmLock lock(g_mutex);
      waits = SceneWaitsFor();
    }
    const auto now = Clock::now();
    if (!waits.empty()) calm = now;
    QueueStep("Waiting for " + (waits.empty() ? std::string("the scene to settle") : waits));
    if (waits.empty() && std::chrono::duration<double>(now - calm).count() >= kSceneCalm) break;
    if (std::chrono::duration<double>(now - began).count() >= kSceneWaitsMost) break;
  }
  if (g_queue_stop.load()) {
    *stopped = true;
    return false;
  }
  if (waits.empty()) {
    FilmLock lock(g_mutex);
    waits = MadeWithout();
  }
  log::Line("queue: %s is there after %.1f s%s%s", job.name.c_str(), std::chrono::duration<double>(Clock::now() - began).count(),
            waits.empty() ? "" : " but for ", waits.c_str());
  // Written beside its place, so that an earlier one is there until this one is whole.
  // With layers that is a folder with all of them in it, by the names they will have.
  RenderJob as = job;
  as.settings = settings;
  const std::string target = RenderPlace(as);
  const bool separate = Separate(settings), folder = separate || settings.format != ExportFormat::Mp4;
  const std::string making = BeingMadePath(target, folder);
  std::error_code code;
  const auto away = [&] { std::filesystem::remove_all(std::filesystem::u8path(making), code); };
  std::filesystem::create_directories(std::filesystem::u8path(settings.folder), code);
  if (!one) away();
  QueueStep(std::string());
  VideoGoes goes;
  goes.path = RenderTarget(as, making);
  goes.name = job.name;
  if (separate) goes.folder = making;
  if (one) {
    goes.joined = one->video;
    goes.scene = one->scene;
    goes.fade_out = one->fade_out;
  }
  if (!StartVideo(goes, settings)) {
    *note = "another video is being made";
    return false;
  }
  *begun = true;
  while (VideoBusy()) {
    if (g_queue_stop.load()) g_video_cancel.store(true);   // a stop just before StartVideo, which had forgotten it
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  ui::VideoNow made;
  ScenePreview seen;
  {
    std::lock_guard<std::mutex> lock(g_video_mutex);
    made = g_video;
    seen = std::move(g_video_preview);
    g_video_preview = {};
  }
  if (g_video_cancel.load() || !fly::Get().flying) *stopped = true;
  // One that is whole stays, though its layers were stopped.
  if (made.failed || (*stopped && (one || !made.whole)) || (one && !one->video->SceneWhole())) {
    if (!one) away();
    *note = *stopped ? std::string() : made.failed ? made.note : "its video ended before its last frame";
    return false;
  }
  *begun = false;   // whole: whatever becomes of its name, it is not made again over this one
  std::string placed, unnamed, before;
  if (!one && !PutRendered(making, target, TimeInAName(), &placed, &unnamed, 10.0, &before)) {
    *note = unnamed;
    return false;
  }
  if (!one) *output = RenderTarget(as, placed);
  if (as_saved) g_previews.Put(job.source, seen);
  g_previews.Put(kept, std::move(seen));
  char what[160];
  std::snprintf(what, sizeof(what), "%d frames, %.1f s of video", made.frames, static_cast<double>(made.frames) / std::max(1, plan.fps));
  *note = what;
  if (one) *note = std::to_string(made.frames) + " frames";
  else if (!unnamed.empty()) *note += "; it is in " + FileNameOf(placed) + ": " + unnamed;
  else if (!SamePath(placed, target)) *note += "; what has its name stays where it is, or is open in another program, so this is " + FileNameOf(placed);
  if (!before.empty()) *note += "; the one before is in Earlier versions";
  if (g_video_bare.load()) waits += waits.empty() ? "its overlays" : " and its overlays";
  if (!waits.empty()) *note += "; made without " + waits;
  if (made.made.Any()) *note += "; beside it its " + LayersWords(made.made);
  if (!made.no_layers.empty()) *note += "; " + made.no_layers;
  return true;
}

// What a run of the queue came to.
struct QueueRun {
  int made = 0, failed = 0;
  bool stopped = false;
  std::string why;
  std::string one;   // what is said of the one video its scenes were to be
};

// One scene of a run, tried once more where its video broke off: what went wrong while it was made may not again, and
// nobody is there to try.
bool MakeAScene(const RenderJob& job, std::string* note, std::string* output, bool* stopped, OneMade* one = nullptr) {
  bool begun = false, ok = false;
  const auto make = [&] {
    char broke[kWhyRoom] = "";
    if (RunWork([&] { ok = MakeQueued(job, note, output, stopped, &begun, one); }, broke)) return;
    ok = false;
    *note = broke;
  };
  make();
  if (!ok && begun && !*stopped && !(one && one->video->broken())) {
    log::Line("queue: %s is tried again: %s", job.name.c_str(), note->c_str());
    make();
  }
  return ok;
}

void MakeTheScenes(QueueRun* run) {
  using Clock = std::chrono::steady_clock;
  int &made = run->made, &failed = run->failed, number = 0;
  bool& stopped = run->stopped;
  std::string& why = run->why;
  while (!stopped && !g_queue_stop.load()) {
    RenderJob job;
    {
      std::lock_guard<std::mutex> lock(g_queue_mutex);
      const int id = g_queue.Next();
      if (!id) break;
      g_queue.Start(id);
      job = *g_queue.Find(id);
      g_queue_now.id = id;
      g_queue_now.number = ++number;
      g_queue_now.of = number + g_queue.Count(RenderState::Waiting);
      g_queue_now.step = "Opening the scene";
      QueueChangedLocked();
    }
    const auto began = Clock::now();
    std::string note, output;
    const bool ok = MakeAScene(job, &note, &output, &stopped);
    const double took = std::chrono::duration<double>(Clock::now() - began).count();
    {
      std::lock_guard<std::mutex> lock(g_queue_mutex);
      if (stopped && !ok) {
        g_queue.Wait(job.id, "Stopped before it was done.");
        why = note;
      } else {
        g_queue.Finish(job.id, ok, note, output, took);
        ++(ok ? made : failed);
      }
      QueueChangedLocked();
    }
    log::Line("queue: %s: %s (%s; %.0f s)", job.name.c_str(), stopped ? "stopped" : ok ? "made" : "not made", note.c_str(), took);
  }
}

// All that wait as one video (core/joined_video.h). It has its name once it is whole, and until then every scene of it
// waits: stopped, or without one of its scenes, there is no video, and the next run makes it from the start.
void MakeOneVideo(QueueRun* run) {
  using Clock = std::chrono::steady_clock;
  std::vector<RenderJob> jobs;
  std::string target;
  {
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    target = OneVideoTarget(g_queue);
    for (const int id : g_queue.Waiting()) jobs.push_back(*g_queue.Find(id));
  }
  if (jobs.empty()) return;
  const ExportSettings first = jobs.front().settings;
  const bool sound = std::any_of(jobs.begin(), jobs.end(), [](const RenderJob& job) { return job.settings.game_audio; });
  const int quality = first.quality == ExportQuality::Good ? 0 : first.quality == ExportQuality::Best ? 2 : 1;
  const std::string making = BeingMadePath(target, false), name = FileNameOf(target);
  const auto began = Clock::now();
  std::vector<std::string> notes(jobs.size());
  std::string why, output, unnamed;
  size_t failed_at = jobs.size();
  int64_t frames = 0;
  int fps = 0;
  bool whole = false;
  std::error_code code;
  // Twice at the most: an encoder of the graphics card may give up in the middle, and the processor's is used from then on.
  for (int go = 0; go < 2 && !whole && !run->stopped && !g_queue_stop.load(); ++go) {
    std::filesystem::remove(std::filesystem::u8path(making), code);
    JoinedVideo video(JoinIntoFile(making, quality, sound), sound, first.folder);
    OneMade one;
    one.video = &video;
    one.first = first;
    failed_at = jobs.size();
    for (size_t i = 0; i < jobs.size() && !run->stopped && !g_queue_stop.load(); ++i) {
      const RenderJob& job = jobs[i];
      {
        std::lock_guard<std::mutex> lock(g_queue_mutex);
        g_queue.Start(job.id);
        g_queue_now.id = job.id;
        g_queue_now.number = static_cast<int>(i) + 1;
        g_queue_now.of = static_cast<int>(jobs.size());
        g_queue_now.step = "Opening the scene";
        QueueChangedLocked();
      }
      one.scene = static_cast<int>(i);
      one.fade_out = i + 1 < jobs.size() ? jobs[i + 1].crossfade : 0;
      const bool ok = MakeAScene(job, &notes[i], &output, &run->stopped, &one);
      {
        std::lock_guard<std::mutex> lock(g_queue_mutex);
        g_queue.Wait(job.id, std::string());
        QueueChangedLocked();
      }
      log::Line("queue: %s: %s of %s (%s)", job.name.c_str(), ok ? "in the one video" : "not", name.c_str(), notes[i].c_str());
      if (ok) continue;
      failed_at = i;
      why = notes[i];
      break;
    }
    if (failed_at == jobs.size() && !run->stopped && !g_queue_stop.load()) {
      QueueStep("Finishing the video");
      whole = video.Finish(&why);
      frames = video.frames();
      fps = one.fps;
    }
    if (whole || !video.broken() || why.find("the disk") != std::string::npos) break;
    if (go == 0) log::Line("queue: %s is begun again: %s", name.c_str(), why.c_str());
  }
  if (g_queue_stop.load()) run->stopped = true;
  if (whole) {
    whole = PutRendered(making, target, TimeInAName(), &output, &unnamed);
    if (!whole) why = unnamed;
    else if (!unnamed.empty()) log::Line("queue: %s: %s", output.c_str(), unnamed.c_str());
  }
  if (!whole) std::filesystem::remove(std::filesystem::u8path(making), code);
  while (!why.empty() && why.back() == '.') why.pop_back();
  const double took = std::chrono::duration<double>(Clock::now() - began).count();
  std::lock_guard<std::mutex> lock(g_queue_mutex);
  for (size_t i = 0; i < jobs.size(); ++i) {
    if (whole) {
      g_queue.Finish(jobs[i].id, true, "Scene " + std::to_string(i + 1) + " of " + FileNameOf(output) + ", " + notes[i], output,
                     took / static_cast<double>(jobs.size()));
    } else if (i == failed_at && !run->stopped) {
      g_queue.Finish(jobs[i].id, false, why + ".", std::string(), 0);
    } else {
      g_queue.Wait(jobs[i].id, run->stopped ? "Stopped before the video was whole." : std::string());
    }
  }
  QueueChangedLocked();
  if (whole) {
    char text[160];
    std::snprintf(text, sizeof(text), " (%zu scenes, %.1f s; it took %.0f s)", jobs.size(), static_cast<double>(frames) / std::max(1, fps), took);
    run->made = 1;
    run->one = "Saved the video " + FileNameOf(output) + " " + SavedWhere(output, ui::VideosFolder(), "Documents\\GTA6 Director\\Videos") + text;
    if (!unnamed.empty()) run->one += ". It has not its own name yet: " + unnamed;
  } else if (run->stopped) {
    if (failed_at < jobs.size()) run->why = notes[failed_at];   // as when the camera was closed; empty when the person stopped it
  } else {
    run->failed = 1;
    run->one = "The video was not made: " + (failed_at < jobs.size() ? jobs[failed_at].name + ": " : std::string()) + why;
  }
  log::Line("queue: %s", run->one.empty() ? "the one video was stopped" : run->one.c_str());
}

// The person's film is the film again, with the world it had. With g_mutex held.
void FilmBackLocked() {
  if (g_doc) g_doc->Stop();
  if (!g_aside.doc) return;
  *g_doc = std::move(*g_aside.doc);
  g_aside.doc.reset();
  g_scenery_of = 0;
  SessionBack(g_aside.own);
  g_scene_serial = g_doc->serial();   // its world is the one just given back, the hour it had come to and all
  g_hour_of_film = g_doc->film().world.hour;
  g_placed_time = -1;
  Apply(false);
  if (g_aside.camera.kept && fly::Get().flying) {
    fly::Place(g_aside.camera.position, g_aside.camera.angles, g_aside.camera.fov);
    StreamAroundLocked(g_aside.camera.position);
  }
}

void RunQueue() {
  QueueRun run;
  char broke[kWhyRoom] = "";
  const bool one_video = QueueShown()->queue.one_video().on;
  if (!RunWork([&] { one_video ? MakeOneVideo(&run) : MakeTheScenes(&run); }, broke)) {
    run.stopped = true;
    RunWork([&] { run.why = broke; });
  }
  const auto film_back = [] {
    FilmLock lock(g_mutex);
    FilmBackLocked();
  };
  if (!RunWork(film_back, broke)) RunWork([&] { log::Line("queue: the film before it came back only in part: %s", broke); });
  std::lock_guard<std::mutex> lock(g_queue_mutex);
  const int id = g_queue_now.id;
  g_queue_now.running = false;
  g_queue_now.id = g_queue_now.number = g_queue_now.of = 0;
  g_queue_now.step.clear();
  g_queue_now.failed = run.failed > 0;
  g_queue_now.note.clear();
  ++g_queue_now.runs;
  g_queue_runs.store(false);
  const bool said = RunWork([&] {
    // The one it broke off at is still marked as being made.
    if (const RenderJob* job = g_queue.Find(id); job && job->state == RenderState::Rendering) g_queue.Wait(id, "Stopped before it was done.");
    const int waiting = g_queue.Count(RenderState::Waiting);
    std::string note = run.made == 1 ? "1 video made" : std::to_string(run.made) + " videos made";
    if (run.failed) note += ", " + std::to_string(run.failed) + " not: the render queue says why";
    if (!run.one.empty()) note = run.one;
    if (run.stopped || g_queue_stop.load()) {
      note = "The render queue stopped" + (run.why.empty() ? std::string() : " (" + run.why + ")") + ": " + note + ", " +
             std::to_string(waiting) + " still waiting";
    }
    g_queue_now.note = note + ".";
    QueueChangedLocked();
    log::Line("queue: %s", g_queue_now.note.c_str());
  });
  if (!said) g_queue_shown.reset();   // made anew when it is next looked at (QueueShown)
}

// With g_mutex held (the editor's frame, or a command): the person's film is put aside, and the run begins.
bool StartQueueLocked(std::string* error) {
  if (g_queue_runs.load()) {
    *error = "the render queue runs already";
    return false;
  }
  {   // empty is said of a list that was read, and not of one that cannot be
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    if (!QueueInHandLocked(error)) return false;
  }
  if (!QueueShown()->queue.Next()) {
    *error = "nothing waits in the render queue";
    return false;
  }
  if (!g_doc || !g_ui || !fly::Get().flying) {
    *error = "the director's camera is off";
    return false;
  }
  if (g_taking || g_exporting.load() || g_still_running.load() || VideoBusy()) {
    *error = g_taking ? "a take is being recorded" : "a still or a video is being made";
    return false;
  }
  if (g_queue_thread.joinable()) g_queue_thread.join();   // the last run, which is over
  // The film goes to disk first, as after each change (KeepFilm, which rests meanwhile): should the game crash in the
  // middle of the queue, it is this one that comes back.
  g_doc->Stop();
  if (g_kept_thread.joinable()) g_kept_thread.join();
  std::string why;
  if (const std::string path = KeptPath(); !path.empty() && !g_kept_in_the_way.load() && FilmWorthCarrying(g_doc->film()) &&
      !ui::WriteText(path, KeptText(NowSeconds(), static_cast<uint32_t>(_getpid()), RecoveryText(*g_doc)), &why)) {
    log::Line("film: not kept on disk before the queue: %s", why.c_str());
  }
  g_aside.own = SessionNow();
  const fly::State view = fly::Get();
  g_aside.camera.kept = true;
  std::copy_n(view.position, 3, g_aside.camera.position);
  g_aside.camera.angles[0] = view.yaw;
  g_aside.camera.angles[1] = view.pitch;
  g_aside.camera.angles[2] = view.roll;
  g_aside.camera.fov = view.fov;
  Document empty(GameFilm());   // made first: should there be no memory for it, the film is still in its place
  g_aside.doc = std::make_unique<Document>(std::move(*g_doc));
  *g_doc = std::move(empty);
  g_queue_stop.store(false);
  g_queue_runs.store(true);
  char none[kWhyRoom] = "";
  const bool runs = RunWork([] {
    {
      std::lock_guard<std::mutex> lock(g_queue_mutex);
      g_queue_now.running = true;
      g_queue_now.note.clear();
      g_queue_now.failed = false;
      g_queue_now.step = "Opening the scene";
      QueueChangedLocked(false);
    }
    g_queue_thread = std::thread(&RunQueue);
  }, none);
  if (runs) return true;
  FilmBackLocked();
  g_queue_runs.store(false);
  {
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    g_queue_now.running = false;
    g_queue_now.step.clear();
    RunWork([] { QueueChangedLocked(false); });
  }
  *error = none;
  return false;
}

bool QueueDoNow(ui::QueueAct act, int id, std::string* error) {
  using ui::QueueAct;
  if (act == QueueAct::Run) return StartQueueLocked(error);
  if (act == QueueAct::Stop) {
    if (!g_queue_runs.load()) return false;
    g_queue_stop.store(true);
    g_video_cancel.store(true);
    return true;
  }
  std::lock_guard<std::mutex> lock(g_queue_mutex);
  if (!QueueInHandLocked(error)) return false;
  if (g_queue_runs.load() && g_queue.one_video().on) {
    if (error) *error = "one video is being made of the queue's films";
    return false;
  }
  std::vector<int> before;
  for (const RenderJob& job : g_queue.jobs()) before.push_back(job.id);
  bool done = false;
  switch (act) {
    case QueueAct::Remove: done = g_queue.Remove(id); break;
    case QueueAct::Up: done = g_queue.Move(id, -1); break;
    case QueueAct::Down: done = g_queue.Move(id, 1); break;
    case QueueAct::Again: done = g_queue.Again(id); break;
    case QueueAct::ClearDone: done = g_queue.ClearDone() > 0; break;
    default: break;
  }
  if (!done) {
    if (error) *error = "nothing of the render queue changed";
    return false;
  }
  std::error_code code;
  for (const int one : before) {
    if (g_queue.Find(one)) continue;
    std::filesystem::remove(std::filesystem::u8path(QueuedFilmPath(one)), code);
    g_previews.Remove(QueuedFilmPath(one));
  }
  QueueChangedLocked();
  return true;
}

// How the queue's films become one video. False while it is at work, or when nothing changes.
bool QueueOneVideoNow(bool on, const std::string& name) {
  std::lock_guard<std::mutex> lock(g_queue_mutex);
  if (!QueueInHandLocked(nullptr) || g_queue_runs.load()) return false;
  g_queue.SetOneVideo(on, name);
  QueueChangedLocked();
  return true;
}
bool QueueCrossfadeNow(int id, double seconds) {
  std::lock_guard<std::mutex> lock(g_queue_mutex);
  if (!QueueInHandLocked(nullptr) || g_queue_runs.load() || !g_queue.SetCrossfade(id, seconds)) return false;
  QueueChangedLocked();
  return true;
}

// The plugin leaves: the scene being made stops and waits again, and the person's film is the film.
void StopQueue() {
  g_queue_stop.store(true);
  if (g_queue_runs.load()) g_video_cancel.store(true);
  if (g_queue_thread.joinable()) g_queue_thread.join();
}

// The question stands while the take is the film's last step, with nothing left to redo: an edit after it, an undo of it,
// another film, keep it as it is and the question goes (a redo of the take brings it back, as the lab's does).
ui::TakeNow TakeQuestionLocked() {
  ui::TakeNow now;
  if (!g_take_question.asking) return now;
  if (!g_doc || g_doc->serial() != g_take_question.doc || g_doc->last_step() != g_take_question.step || g_doc->CanRedo()) return now;
  now.asking = true;
  now.name = g_take_question.name;
  now.seconds = g_take_question.seconds;
  return now;
}

bool AnswerTakeLocked(bool keep, std::string* said) {
  if (!TakeQuestionLocked().asking) {
    if (said) *said = "No take is waiting for an answer.";
    return false;
  }
  const TakeQuestionNow take = g_take_question;
  if (keep) {
    g_take_question = TakeQuestionNow{};
    if (said) *said = take.name + " is kept.";
    log::Line("take: %s kept", take.name.c_str());
    return true;
  }
  bool exporting = false;
  {
    std::lock_guard<std::mutex> video(g_video_mutex);
    exporting = g_video.busy;
  }
  if (exporting) {
    if (said) *said = "A video is being made: discard the take once it is done.";
    return false;
  }
  g_doc->Stop();
  if (!g_doc->Retract(take.step)) {
    g_take_question = TakeQuestionNow{};
    if (said) *said = take.name + " was changed since: Undo takes it back.";
    return false;
  }
  g_take_question = TakeQuestionNow{};
  g_recorded_actor = take.recorded_actor_before;
  g_doc->SetPlayhead(take.playhead_before);
  KeepCast();
  Apply();
  script_tick::Post([start = take.second_0] { scenery::TakeTakenBack(start); });
  if (said) *said = take.name + " was thrown away: the film is as it was before it.";
  log::Line("take: %s discarded, the playhead back at frame %d", take.name.c_str(), take.playhead_before);
  return true;
}


constexpr std::pair<ui::DirectorUi::Page, const char*> kPages[] = {
    {ui::DirectorUi::Page::Camera, "camera"}, {ui::DirectorUi::Page::Look, "look"},
    {ui::DirectorUi::Page::World, "world"},   {ui::DirectorUi::Page::Actor, "actor"},
    {ui::DirectorUi::Page::Light, "light"},   {ui::DirectorUi::Page::Vehicle, "vehicle"},
    {ui::DirectorUi::Page::Prop, "prop"},
};

}  // namespace

void Init() {
  ui::folder_owner = &game_window::Handle;
  ui::folder_input = [](bool opening) {
    // RIDEV_NOLEGACY is process-wide, including the Windows shell dialog.
    static bool keys = false, mouse = true;
    if (opening) {
      keys = fly::KeyMessages();
      mouse = fly::Legacy();
      if (!keys) fly::SetKeyMessages(true);
      if (!mouse) fly::SetLegacy(true);
    } else {
      if (!keys) fly::SetKeyMessages(false);
      if (!mouse) fly::SetLegacy(false);
    }
    log::Line("folder picker: %s, keyboard messages %s", opening ? "opened" : "closed", fly::KeyMessages() ? "on" : "off");
  };
  fly::SetTick(&Tick);
  overlay::SetScrubCaptureCallback(&TakePictureForPreview);
  script_tick::AddFrame(&AnswerRays, "rays");
  script_tick::AddFrame(&FilmFilesStep, "film files");
  script_tick::AddFrame(&poser::Step, "poser");
  script_tick::AddFrame(&UnhurtStep, "the character after throws");
  ReadLeftBehind();
  FilmLock lock(g_mutex);
  if (!g_wardrobe) g_wardrobe = LoadWardrobe();
  Ensure();
  g_carry_watch.Came(SteadySeconds());
  // A long film takes many times its text in memory: with none to be had it stays on disk, and the game goes on.
  char broke[kWhyRoom] = "";
  ReadCarried();
  if (!RunWork([] { KeptFilmIn(); }, broke)) {
    g_kept_serial = g_doc->serial();
    g_kept_revision = g_doc->revision();
    g_kept_in_the_way.store(true);   // moved aside before anything is written there (KeepFilm)
    RunWork([&] {
      log::Line("film: the one kept on disk was not read: %s", broke);
      Say(std::string("The film kept from last time could not be opened: ") + broke + kStaysBeside, 2);
    });
  }
}

void LeaveBehind(const std::vector<LeftEntity>& left, const LeftGame& game) {
  const std::string lines = LeftText(left) + LeftGameText(game);
  if (lines.empty()) return;
  const std::string path = LeftBehindPath();
  std::string text, error = "Windows did not say where Documents is";
  if (!path.empty() && ui::FileExists(path)) ui::ReadText(path, &text, &error);   // one a swap before left, not read yet
  if (path.empty() || !ui::WriteText(path, text + lines, &error)) {
    log::Line("left behind: %zu not written down for the next plugin: %s", left.size(), error.c_str());
    return;
  }
  if (!left.empty()) log::Line("left behind: %zu written down for the next plugin to take out", left.size());
  if (!LeftGameText(game).empty()) log::Line("left behind: the camera and what the game was told are for the next plugin to give back");
}

LeftGame StillHeld() {
  LeftGame left;
  if (game::camera::IsOn()) {
    const float* at = game::camera::At();
    left.cameras.push_back({game::camera::Handle(), {at[0], at[1], at[2]}});
  }
  left.speed = game::camera::IsOn();
  left.clock = g_clock_stopped;
  if (g_hour_before >= 0) left.hour = ClockSecond(g_hour_before);
  left.studio = studio_lights::Left(&left.studio_lights);
  left.weather = g_weather_told >= 0;
  left.weather_before = g_weather_before;
  left.wet = g_wetness_told > 0.0f;
  left.city = population::StillHidden();
  left.screens = scene_props::ScreensLeft();
  left.hidden = g_player_hidden;
  hunt::Left(&left);
  return left;
}

void Shutdown() {
  StopQueue();
  StopExports();
  film_lut::Shutdown();
  overlay::SetScrubCaptureCallback(nullptr);
  g_previews.Stop();
  // The game gets its clock, its weather and the world's speed back: the plugin leaves nothing held. Waited for
  // as long as the people and vehicles are: a notice standing the scripts is answered in some 4 s.
  std::string ignored;
  const auto give_back = [] {
    game::TimeScale(1.0f);
    g_told_speed = kSpeedNotTold;
    GiveTheStepBack();
    GiveTheBodiesBack();
    population::GiveBack();
    if (g_player_hidden && g_hidden_ped.valid() && game::Exists(g_hidden_ped)) game::Ghost(g_hidden_ped, false);
    KeepCompanyAway(false);
    g_player_hidden = false;
    LetBeHurt();
    g_hidden_ped = natives::Entity{};
    hunt::LetGoNow();
    if (g_clock_stopped) game::StopClock(false);
    g_clock_stopped = false;
    if (g_hour_before >= 0) game::SetClockHours(g_hour_before);
    g_hour_before = -1.0f;
    studio_lights::Release();
    if (g_weather_told >= 0) game::FreeWeather(g_weather_before);
    g_weather_told = g_weather = -1;
    if (g_wetness_told > 0.0f) game::SetWetness(-1.0f);
    g_wetness = 0.0f;
    g_wetness_told = -1.0f;
  };
  // Later, should the scripts run again before the plugin is out (plugin_main.cpp looks once more at the end).
  if (!script_tick::Run(give_back, script_tick::kLeavingWaitMs, &ignored)) script_tick::Post(give_back);
  fly::SetTick(nullptr);
  FilmLock lock(g_mutex);
  if (g_doc) g_doc->Stop();
  RunWork([] { CarryFilmOut(); });
  EndTrial();
  g_files_off = true;
  if (g_kept_thread.joinable()) g_kept_thread.join();
  // The game may close without a next plugin, and the carried film is this game's only: the kept one has the last changes too.
  RunWork([] {
    if (!g_doc || g_kept_in_the_way.load()) return;
    if (g_doc->serial() == g_kept_serial && g_doc->revision() == g_kept_revision && g_doc->file_path() == g_kept_file && g_kept_failures.load() == 0) return;
    const std::string path = KeptPath();
    std::string error = "Windows does not let the game write to Documents";
    if (path.empty() || !ui::WriteText(path, KeptText(NowSeconds(), static_cast<uint32_t>(_getpid()), RecoveryText(*g_doc)), &error)) {
      log::Line("film: its last changes were not kept on disk: %s", error.c_str());
    }
  });
  g_leases.clear();
  g_makes.clear();
  g_store = StoreTrip{};
  g_dressed.clear();   // the wardrobe drops its own on Shutdown
  g_dress_remakes.clear();
  g_no_look_has.clear();
}

// Whether those a layer is to cut out are of this scene. Under g_mutex.
bool ThoseCutOutAreHere(const LayerChoice& layers, std::string* error) {
  for (const int who : layers.who) {
    if (ActorItem(who) || VehicleItem(who)) continue;
    *error = "who: no actor or vehicle " + std::to_string(who) + " in this scene";
    return false;
  }
  return true;
}

bool ExportVideo(const std::string& path, const ExportSettings& settings, std::string* error) {
  if (settings.lens > 0 && settings.separate && settings.layers.Any()) {
    *error = "a video through the real lens has no layers: leave out lens= or layers=";
    return false;
  }
  std::string to = path;
  if (to.empty()) {
    const std::string folder = ui::VideosFolder();
    if (folder.empty()) {
      *error = "Windows did not say where Documents is";
      return false;
    }
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch());
    to = folder + "\\Video " + std::to_string(now.count()) + (settings.format == ExportFormat::Mp4 ? ".mp4" : "");
  }
  if (Separate(settings) && settings.layers.Hides()) {
    FilmLock lock(g_mutex);
    Ensure();
    if (!ThoseCutOutAreHere(settings.layers, error)) return false;
  }
  if (!StartVideo(to, settings)) {
    *error = "a video is being written";
    return false;
  }
  return true;
}

ui::VideoNow VideoState() { return g_host.VideoState(); }
void CancelVideo() { g_host.CancelVideo(); }

std::shared_ptr<const ui::QueueNow> Queue() { return QueueShown(); }
bool QueueOpenFilm(const ExportSettings& settings, std::string* said) {
  FilmLock lock(g_mutex);
  Ensure();
  if (g_queue_runs.load()) {
    *said = "The render queue is at work: the film open is its own.";
    return false;
  }
  ExportSettings own = settings;
  TakeCaptureRange(g_doc->shot(), &own);
  return QueueOpenFilmLocked(own, said);
}
bool QueueFilms(const std::vector<std::string>& names, const ExportSettings& settings, std::string* said) {
  const FilmList list = ListFilms(ui::FilmsFolders());
  std::vector<std::string> paths;
  std::string missing, error;
  for (const std::string& name : names) {
    SavedFilm film;
    if (FindFilm(list, name, &film, &error)) paths.push_back(film.path);
    else missing += " " + name + " was not: " + error + ".";
  }
  PersonsFilm open;
  {
    FilmLock lock(g_mutex);
    open = PersonsFilmLocked();
  }
  const bool added = !paths.empty() && QueueFilmFiles(paths, settings, open, said);
  if (paths.empty()) *said = "No film was added to the render queue.";
  *said += missing;
  return added;
}
bool QueueDo(ui::QueueAct act, int id, std::string* error) {
  if (act != ui::QueueAct::Run) return QueueDoNow(act, id, error);
  FilmLock lock(g_mutex);
  Ensure();
  return StartQueueLocked(error);
}
bool QueueOneVideo(bool on, const std::string& name) { return QueueOneVideoNow(on, name); }
bool QueueCrossfade(int id, double seconds) { return QueueCrossfadeNow(id, seconds); }
void VideoWarm(float seconds) { g_video_warm.store(std::max(0.0f, std::min(10.0f, seconds))); }
float VideoWarm() { return g_video_warm.load(); }
void VideoBySteps(bool on) { g_video_steps.store(on); }
bool VideoBySteps() { return g_video_steps.load(); }

void SyncWatchOn(bool on) {
  FilmLock lock(g_mutex);
  g_sync_last = SyncLast{};
  if (on) g_sync.Begin();
  else g_sync.End();
}

SyncNow SyncState() {
  FilmLock lock(g_mutex);
  SyncNow now;
  now.on = g_sync.on();
  now.rows = g_sync.rows();
  for (const auto& [key, off] : g_sync.offs()) now.offs.push_back({key.first, key.second, off});
  return now;
}

std::string SyncCsv(bool pictures) {
  FilmLock lock(g_mutex);
  return g_sync.Csv(pictures);
}

void SolidBodies(bool on) { g_bodies_solid.store(on); }

MovementNow MovementState() {
  FilmLock lock(g_mutex);
  MovementNow now;
  now.pictures_late = g_pictures_late;
  if (!g_doc) return now;
  for (const Item& item : g_doc->shot().items) {
    if (item.kind != ItemKind::Actor) continue;
    std::vector<BodyUse> uses{item.seat_body};
    for (const Walk& walk : item.walks) uses.push_back(walk.body);
    for (size_t i = 0; i < uses.size(); ++i) {
      const BodyUse& use = uses[i];
      if (!use.has()) continue;
      MovementNow::One one;
      one.item = item.id;
      one.name = item.name;
      one.file = use.file;
      one.track = use.track;
      one.on = use.on;
      const BodyStore::State state = film_movement::StateOf(use.file, &one.why);
      one.state = state == BodyStore::State::There ? "there" : state == BodyStore::State::Missing ? "missing" : "loading";
      if (const auto lease = g_leases.find(item.id); lease != g_leases.end()) {
        const Lease::Real& real = lease->second.real;
        if (one.why.empty()) one.why = real.why;
        one.waits = real.waits;
        if (real.now.span >= 0 && real.spans[static_cast<size_t>(real.now.span)].walk == static_cast<int>(i) - 1) {
          one.now = true;
          one.placed = real.place;
          one.limp = real.limp.limp();
          one.limp_times = real.limp.times();
          one.limp_asks = real.limp.asks();
          one.seconds = real.now.seconds;
          one.body = real.now.body;
          one.upper = real.now.upper;
          one.face = real.now.face;
        }
      }
      now.actors.push_back(std::move(one));
    }
  }
  return now;
}

bool UseMovement(int item, bool on, std::string* error) {
  FilmLock lock(g_mutex);
  const Item* actor = g_doc ? ActorItem(item) : nullptr;
  if (!actor) {
    *error = "the film has no such actor";
    return false;
  }
  std::vector<std::string> files;
  if (actor->seat_body.has()) files.push_back(actor->seat_body.file);
  for (const Walk& walk : actor->walks) {
    if (walk.body.has()) files.push_back(walk.body.file);
  }
  if (files.empty()) {
    *error = "none of its takes has recorded movement";
    return false;
  }
  for (const std::string& file : files) PlayRealMovement(g_doc.get(), item, file, on);
  g_doc->EndGesture();
  return true;
}
void CancelStill() { g_still_cancel.store(true); }

bool ExportStill(const std::string& path, const StillSettings& settings, std::string* error) {
  std::string to = path;
  if (to.empty()) {
    const std::string folder = ui::StillsFolder();
    if (folder.empty()) {
      *error = "Windows did not say where Documents is";
      return false;
    }
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch());
    to = folder + "\\Still " + std::to_string(now.count()) + ".png";
  }
  if (settings.layers.Any()) to = WithPng(to);
  // One of its layers that cannot be made: said before anything is taken.
  if (settings.lens > 0 && settings.layers.Any()) {
    *error = "a still through the real lens has no layers: leave out lens= or layers=";
    return false;
  }
  if (settings.layers.depth || settings.layers.Cuts()) {
    *error = NoDepthHere();
    if (!error->empty()) {
      *error = "no depth, matte or green screen here: " + *error;
      return false;
    }
  }
  if (settings.layers.Hides()) {
    FilmLock lock(g_mutex);
    Ensure();
    if (!ThoseCutOutAreHere(settings.layers, error)) return false;
    if (CutOutNow(settings.layers).empty()) {
      *error = "there is nobody in the scene to cut out";
      return false;
    }
  }
  if (!StartStill(to, settings)) {
    *error = "a still is being taken";
    return false;
  }
  return true;
}

ui::StillNow StillState() { return g_host.StillState(); }

void FlightStarted() {
  FilmLock lock(g_mutex);
  Ensure();
  g_street_away = false;
  const fly::State state = fly::Get();
  if (state.fov >= 1.0f) g_game_fov = state.fov;
  g_since.Forget();     // what passed since an earlier flight is not this one's
  g_film_pace.Tell(0, 1);
  g_played_to = -1;
  // The camera starts where it is, not where the film was left: so it is not looking through the film's camera,
  // whatever it did before. Left on, the editor said Camera 1 and showed (and took stills of) another view.
  if (g_doc->looking_through()) g_doc->SetLookingThrough(false);
  if (g_ui) g_ui->ShowOnlyPicture(false);   // the editor opens with its panels, whatever it was left with
  if (g_ui) g_ui->DropArrival();            // nobody waits any more for the scene that was on its way then
  // The game's clock ran while the camera was off: a film whose clock stands has its hour again.
  if (const FilmWorld& world = g_doc->film().world; world.clock_runs == 0) {
    g_clock_runs = false;
    if (world.hour >= 0) g_hour_wish = world.hour;
  }
  Apply(false);
}

// On the script thread, as the director's camera goes: the world at its own speed, the character drawn, solid and to be
// hurt again, its police and its clock back. Nothing for what has been given back already.
void GiveTheGameBack(bool for_a_recording) {
  if (g_told_speed != 1.0f || game::TimeScaleTold() != 1.0f) game::TimeScale(1.0f);
  g_told_speed = 1.0f;
  GiveTheStepBack();
  GiveTheBodiesBack();
  throws::ForgetBlasts();   // one looked for at the next flight's first tick would be set anew, out of nowhere
  population::GiveBack();
  // The one that was hidden: the game may have the person in another by now.
  if (g_player_hidden) {
    const natives::Entity character = game::Exists(g_hidden_ped) ? g_hidden_ped : game::Player();
    game::Ghost(character, false);
    KeepUnhurt(character);
  }
  KeepCompanyAway(false);
  // Guarantee the player's current and last personal vehicle are visible and solid when handing control back to gameplay.
  const natives::Entity live_player = game::Player();
  for (const natives::Entity& car : {game::VehicleOf(live_player), game::LastVehicle()}) {
    if (!car.valid() || !game::Exists(car) || game::Shown(car) || vehicles::OutOfSight(car)) continue;
    if (const uint64_t id = vehicles::IdOf(car)) {
      // The film has it hidden: it is the person's while the camera is off, and hidden again with the film (KeepVehicles).
      vehicles::SetGhost(id, false);
      vehicles::SetVisible(id, true);
      g_shown_for_the_person = id;
      continue;
    }
    game::Show(car, true);
    game::Collides(car, true);
    game::Freeze(car, false);
  }
  g_player_hidden = false;
  g_hidden_ped = natives::Entity{};
  hunt::LetGo(for_a_recording);
  g_lens_told = LensTold();   // the camera went with the flight, and its lens with it
  // The game's clock runs again; the time of day and the weather stay as they were set. Not for a recording: the light
  // of a scene whose clock stands would move on while it is acted out.
  studio_lights::Release();
  if (for_a_recording) return;
  if (g_hour_before >= 0) game::SetClockHours(g_hour_before);   // the film's keys had it
  g_hour_before = -1.0f;
  if (g_clock_stopped) game::StopClock(false);
  g_clock_stopped = false;
  g_clock_runs = true;
}
std::atomic<bool> g_left_to_record{false};   // the last flight ended for a recording

// The city's own that were hidden for the film's recorded street come back as the camera goes, some of them where the
// film's stand: those are out of the scene until it is on again (KeepCast, KeepVehicles). With g_mutex held.
void PutTheStreetAway() {
  if (!g_doc || population::Get().hidden == 0) return;
  g_street_away = true;
  for (const Item& item : g_doc->shot().items) {
    if (!PutAway(item)) continue;
    // One that is still to come to rest on its mark would fall through the ground.
    if (const auto parked = g_parked.find(item.id);
        parked != g_parked.end() && parked->second.driving && !parked->second.wrecked && parked->second.present) {
      vehicles::SetGhost(parked->second.vehicle, true);
      parked->second.present = false;
    }
    const auto lease = g_leases.find(item.id);
    if (lease == g_leases.end()) continue;
    if (lease->second.ride == Lease::Ride::None && !lease->second.ghosted) {
      actors::SetGhost(lease->second.actor, true);
      lease->second.ghosted = true;
    }
    if (lease->second.visible) {
      actors::SetVisible(lease->second.actor, false);
      lease->second.visible = false;
      script_tick::Post([id = item.id] { props::Show(id, false); });   // what they hold is drawn by itself
    }
  }
}

// Those of the film's in a seat that `leaves` says are put where the film has them on foot, out of sight and met by nothing,
// until the camera is on again (KeepSeats). How many. With g_mutex held.
size_t PutOffTheirSeats(const std::function<bool(const Lease& lease)>& leaves) {
  struct Away {
    natives::Entity ped;
    float place[3];
    float heading;
    bool leaned;
    int item;
  };
  std::vector<Away> away;
  for (auto& [item_id, lease] : g_leases) {
    actors::Actor actor;
    if (lease.ride == Lease::Ride::None || !leaves(lease) || !actors::Find(lease.actor, &actor) || !actor.there) continue;
    if (g_seat_probe.item == item_id) g_seat_probe = SeatProbe{};
    Away one;
    one.ped = actor.ped;
    std::memcpy(one.place, lease.mark, sizeof(one.place));
    one.heading = lease.heading;
    one.leaned = std::exchange(lease.ride_leaned, false);
    one.item = item_id;
    away.push_back(one);
    lease.put_away = true;
    lease.ride = Lease::Ride::None;
    lease.ride_vehicle = 0;
  }
  if (away.empty()) return 0;
  script_tick::Post([away] {
    for (const Away& one : away) {
      game::LetGoFromSeat(one.ped, one.leaned);
      game::Put(one.ped, one.place, one.heading);
      game::Freeze(one.ped, true);
      game::Show(one.ped, false);
      props::Show(one.item, false);
      game::Collides(one.ped, false);
    }
  });
  return away.size();
}

void FlightEnded(bool for_a_recording) {
  g_left_to_record.store(for_a_recording);
  {
    FilmLock lock(g_mutex);
    if (g_doc) g_doc->Stop();
    PutTheStreetAway();
    // The game's own have their seats back.
    PutOffTheirSeats([](const Lease& lease) {
      vehicles::Vehicle car;
      return vehicles::Find(lease.ride_vehicle, &car) && population::SeatIsTheirs(car.entity, lease.ride_seat);
    });
    // A take for an actor begins on that actor's mark (StepIntoTheActor).
    if (const Item* asked = for_a_recording && g_take_asked != 0 ? ActorItem(g_take_asked) : nullptr; asked && asked->marked) {
      population::KeepClear(StandingOf(*asked).place);
    }
    // Without the director's camera there is no store to show: an actor there goes back onto its mark.
    StoreBackLocked(for_a_recording ? "a take is recorded" : "the director's camera is off", false);
  }
  // The world at its own speed and the player drawn again, on the game's script thread.
  const auto give_back = [for_a_recording] { GiveTheGameBack(for_a_recording); };
  std::string ignored;
  if (script_tick::Run(give_back, 1500, &ignored)) return;
  // No tick came (a notice of the game's stands its scripts): all of it is given back when they run again, or the character
  // stayed unseen and met by nothing, and the world crawled at 1% of its pace. Before fly::Stop's own, which lets the
  // character fall. The camera on again by then is no matter: it comes on by a job after this one.
  log::Line("director: the world and the character are given back later: %s", ignored.c_str());
  script_tick::Post(give_back);
}

void TicksEnded() {
  ShowThemAgain();   // a still may be reading its views without them
  {
    // No tick steers or halts those the game walks any more: let go as they are, they went on along their walks in the
    // person's own game, and through their recording. Whoever found their stride on the mark finds it anew.
    FilmLock lock(g_mutex);
    for (const WalkOrder& order : g_walk_follower.Leave()) LetGoOfTheWalk(order);
    g_stride = {};
    g_film_was = -1;   // the next flight does not go on from here: its first tick puts everybody on their place
  }
  walker::Hold(false);
  travel::Cancel();   // here and not in FlightEnded: until the camera was off another trip could set off
  std::string ignored;
  // A tick between FlightEnded and the camera's going had the character hidden again, and the world told: given back again.
  const auto let_go = [] {
    walker::BetweenSteps(false);
    scenery::FlightEnded();
    GiveTheGameBack(g_left_to_record.load());
  };
  if (!script_tick::Run(let_go, 1500, &ignored)) script_tick::Post(let_go);
}

void CameraStaysOff() {
  script_tick::Post([] { GiveTheGameBack(false); });
}

void FaultNextFrame() { g_fault_next.store(true); }

uint32_t Frame(const ui::Fonts& fonts, const FrameArgs& args) {
  const int64_t started = overlay::Now();
  LookAtLoading();
  FilmLock lock(g_mutex);
  Ensure();
  EditorFrameArgs pass;
  pass.fonts = &fonts;
  pass.args = &args;
  if (const uint32_t fault = RunGuarded(&EditorFrame, &pass)) {
    g_faulted.push_back(g_ui.release());
    g_actions.clear();   // an action asked for by command may have been the cause
    g_fault_notice = "The editor ran into an error and was started again. The film is as it was.";
    log::Line("director: the editor faulted (0x%08X); a new one takes its place (%zu so far)", fault, g_faulted.size());
    return fault;
  }
  overlay::Took(overlay::Cost::Frame, started);
  return 0;
}

bool Typing() { return g_typing.load(); }

bool TakeFlyRequest() { return g_fly_request.exchange(false); }

// --- record mode ---------------------------------------------------------------------------------

bool TakeRecordRequest(bool* shown) {
  const int asked = g_record_request.exchange(0);
  if (shown) *shown = asked == 2;
  return asked != 0;
}

ui::TakeNow TakeQuestion() {
  FilmLock lock(g_mutex);
  return TakeQuestionLocked();
}

bool AnswerTake(bool keep, std::string* said) {
  FilmLock lock(g_mutex);
  return AnswerTakeLocked(keep, said);
}

void RecordingStarted() {
  FilmLock lock(g_mutex);
  Ensure();
  g_doc->Stop();
  StoreBackLocked("a take is recorded", false);   // the people are the recorder's: none of them is in the store
  // Whose take it is, and where on the timeline it begins.
  const bool asked = g_take_asked != 0 && std::chrono::steady_clock::now() - g_take_asked_at < kTakeAskedFor;
  g_take_actor = asked && ActorItem(g_take_asked) ? g_take_asked : 0;
  g_take_asked = 0;
  g_take_frame = g_doc->playhead();
  g_take_looked = g_doc->looking_through();
  g_doc->Freeze(false);   // the person plays in a world whose time runs
  g_held.Forget();
  g_taking = true;
  g_take_question = TakeQuestionNow{};   // recording again keeps the last take
  if (g_ui) g_ui->ForgetRecordQuestion();   // a take begun by command or key answers Record's question
  g_stand_in = StandIn{};
  if (g_take_actor) log::Line("take: for actor %d, from frame %d", g_take_actor, g_take_frame);
  // The person plays: the wheel of each of the film's vehicles is theirs to take. An actor at a wheel is
  // put where the film has it on foot, out of sight and with nothing running into it, until the
  // recording is over (KeepSeats brings it back; the film's keeper does not run meanwhile). Who sits
  // beside or behind stays, and rides with the person.
  if (!g_take_actor) {
    const size_t away = PutOffTheirSeats([](const Lease& lease) { return lease.ride_seat == 0; });
    if (away > 0) log::Line("seats: %zu at the wheel put away while the person records", away);
  }
}

void RecordTakeFor(int item) {
  FilmLock lock(g_mutex);
  g_take_asked = item;
  g_take_asked_at = std::chrono::steady_clock::now();
}

int TakeActor() {
  FilmLock lock(g_mutex);
  return g_taking ? g_take_actor : 0;
}

std::vector<std::vector<BodyKey>> TakesOf(int item) {
  FilmLock lock(g_mutex);
  std::vector<std::vector<BodyKey>> takes;
  const Item* actor = g_doc ? ActorItem(item) : nullptr;
  if (!actor) return takes;
  for (const Walk& walk : actor->walks) {
    if (IsTake(walk)) takes.push_back(walk.take);
  }
  return takes;
}

void TakeDropped() {
  StepOutOfTheActor();
  FilmLock lock(g_mutex);
  g_taking = false;
  g_take_actor = 0;
  g_stand_in = StandIn{};
  script_tick::Post([] { scenery::TakeLost(); });
}

// How long the step into an actor's place waits on the game's scripts. Right after the free camera gives the game
// its camera back they stood longer than 1.5 s (2026-12-19: the person's first take on an actor, and the test after
// it; 6.5 s the time after), and the take was then recorded from wherever the character was. A job that runs out is
// never run late.
constexpr uint32_t kStepInWaitMs = 15000;

// The game is asked on its script thread, outside the lock.
bool StepIntoTheActor(std::string* why) {
  const auto asked = std::chrono::steady_clock::now();
  auto in = std::make_shared<StandIn>();
  {
    FilmLock lock(g_mutex);
    if (!g_taking || !g_take_actor) return true;
    const Item* item = ActorItem(g_take_actor);
    if (!item || !item->marked) {
      *why = "the actor has no mark: the take's first place will be its mark";
      return false;
    }
    const Standing stands = StandingOf(*item);
    in->actor = g_take_actor;
    // An actor whose ped the game has not made yet is nobody to move away: its place is free.
    const auto lease = g_leases.find(g_take_actor);
    if (lease != g_leases.end() && lease->second.placed) {
      in->ped = lease->second.actor;
      in->was_visible = lease->second.visible;
    }
    std::memcpy(in->body, stands.place, sizeof(in->body));
    in->body_heading = stands.heading;
  }
  // Where the person's character stands now: the actor's ped waits there, out of sight and out of the way.
  auto read = std::make_shared<bool>(false);
  std::string error;
  script_tick::Run(
      [in, read] {
        const natives::Entity player = game::Player();
        float middle[3] = {};
        if (!player.valid() || !game::Where(player, middle, &in->person_heading)) return;
        std::memcpy(in->person_origin, middle, sizeof(in->person_origin));
        in->person_was[0] = middle[0];
        const float up = game::MiddleOverFeet(player);
        in->person_was[1] = middle[1] - (up > 0 ? up : actors::kMiddleOverFeet);
        in->person_was[2] = middle[2];
        *read = true;
      },
      kStepInWaitMs, &error);
  if (!*read) {
    *why = error.empty() ? "your character could not be read" : error;
    return false;
  }
  if (in->ped) {
    actors::SetVisible(in->ped, false);
    script_tick::Post([id = in->actor] { props::Show(id, false); });
    actors::Move(in->ped, in->person_was, in->person_heading);
    // The actor's ped leaves within a tick or two; then the person's character takes its place.
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
  }
  auto put = std::make_shared<bool>(false);
  script_tick::Run(
      [in, put] {
        const natives::Entity player = game::Player();
        if (!player.valid()) return;
        in->person = player;
        in->person_model = game::ModelOf(player);
        game::Put(player, in->body, in->body_heading);
        *put = true;
      },
      kStepInWaitMs, &error);
  if (!*put) {
    if (in->ped) {
      actors::Move(in->ped, in->body, in->body_heading);
      actors::SetVisible(in->ped, in->was_visible);
      script_tick::Post([id = in->actor, seen = in->was_visible] { props::Show(id, seen); });
    }
    *why = error.empty() ? "your character could not be moved" : error;
    return false;
  }
  log::Line("take: the person stands in for actor %d at %.2f %.2f %.2f (heading %.1f deg); its ped waits at %.2f %.2f %.2f; %.0f ms", in->actor,
            in->body[0], in->body[1], in->body[2], in->body_heading * 57.29578, in->person_was[0], in->person_was[1], in->person_was[2],
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - asked).count());
  in->in = true;
  FilmLock lock(g_mutex);
  g_stand_in = *in;
  return true;
}

void StepOutOfTheActor() {
  StandIn in;
  {
    FilmLock lock(g_mutex);
    in = g_stand_in;
    g_stand_in.in = false;   // out; where the actor stood stays for AddTake
  }
  if (!in.actor || !in.in) return;
  // The person's character goes back first, then the actor's ped to its place, drawn as it was.
  std::string error;
  const bool back = script_tick::Run(
      [in] {
        const natives::Entity player = game::Player();
        const GoesBack who = WhoGoesBack(in.person_model, player.valid() ? game::ModelOf(player) : 0, game::Exists(in.person));
        if (who == GoesBack::Nobody) {
          log::Line("take: nobody goes back where your character stood: the game has it no more");
          return;
        }
        const natives::Entity& goes = who == GoesBack::Player ? player : in.person;
        game::LetGoFromSeat(goes, false);
        game::PutOrigin(goes, in.person_origin, in.person_heading);
      },
      1500, &error);
  if (!back) log::Line("take: your character stays where the take ended: %s", error.c_str());
  if (!in.ped) return;
  actors::Move(in.ped, in.body, in.body_heading);
  actors::SetVisible(in.ped, in.was_visible);
  script_tick::Post([id = in.actor, seen = in.was_visible] { props::Show(id, seen); });
}

namespace {

// A take (core/recording.h TakeOf) on an actor's track from `start`, one undo step, with what the person did with a weapon in
// it (`gun`, seconds from the take's first sample; `people` the items of those it was aimed at, core/gunplay.h GunplayOf), and
// what blew up meanwhile (`blasts`, on the same clock). An actor with no mark gets the take's first place as its mark.
bool AddActorTakeLocked(int item, int start, Walk take, const std::vector<GunSample>& gun, const std::vector<int>& people,
                        const std::vector<RecordedBlast>& blasts, std::string* name, std::string* error) {
  const Item* actor = ActorItem(item);
  if (!actor) {
    *error = "no actor " + std::to_string(item) + " in the film";
    return false;
  }
  if (take.take.size() < 2) {
    *error = "the take has nothing of your character: the game showed none the recorder could read";
    return false;
  }
  constexpr char kLabel[] = "Record a take";
  constexpr char kGesture[] = "record-take";
  const size_t key_count = take.take.size();
  const double seconds = TakeSeconds(take.take);
  take.start = std::max(0, start);
  take.name = NextTakeName(g_doc->shot());
  if (name) *name = take.name;
  if (!actor->marked) {
    Item* marked = g_doc->EditItem(item, kLabel, kGesture);
    for (int i = 0; i < 3; ++i) marked->position[i] = take.take.front().place[static_cast<size_t>(i)];
    marked->marked = true;
    marked->faced = true;
    marked->heading = take.take.front().heading * 57.29578f;
    actor = ActorItem(item);
  }
  const int fps = std::max(1, g_doc->film().fps);
  const WalkRestart restart = RestartNow(*actor);
  const Gunplay fired = GunplayOf(gun, fps, people);
  std::vector<FilmsOwnBlast> thrown;
  AddThrown(fired, fps, &thrown);
  std::vector<WorldBlast> now_blasts = g_doc->shot().blasts;
  const std::vector<WorldBlast> taken = BlastsNobodyThrew(blasts, thrown, fps, item);
  PlaceBlasts(&now_blasts, *actor, take, taken, fps, MeasuredGaits(), &restart);
  if (!now_blasts.empty() || !g_doc->shot().blasts.empty()) g_doc->EditShot(kLabel, kGesture)->blasts = std::move(now_blasts);
  PlaceTake(g_doc->EditItem(item, kLabel, kGesture), std::move(take), fired, fps, MeasuredGaits(), &restart);
  // The shot is at least as long as its walks.
  const WalkRestart now = RestartNow(*ActorItem(item));
  const int end = WalksEnd(WalkBlocksOf(*ActorItem(item), fps, MeasuredGaits(), &now));
  if (end > g_doc->shot().length) g_doc->EditShot(kLabel, kGesture)->length = end;
  g_doc->EndGesture();
  log::Line("take: actor %d has it from frame %d, %zu keys, %.1f s, %zu aims, %zu shots, %zu explosions nobody in it threw", item, std::max(0, start),
            key_count, seconds, fired.aims.size(), fired.shots.size(), taken.size());
  return true;
}

}  // namespace

namespace {

// A recording of the person driving: the vehicle they drove is the film's, standing where the drive
// began, with the drive on its row. The game's vehicle itself stays in the scene as that one.

// The model of one the person played, as the cast's list names it.
std::string PersonModel(uint64_t key) {
  // As the recorder read it, else as KeepWorld reads it each tick. Never asked of a tick here: the film's lock is held
  // and the director's tick waits on it, so the ask ran out every time (the editor stood 1.5 s after each take) and
  // the model was always Lucia's.
  if (key == 0) key = g_player_model.load(std::memory_order_acquire);
  if (key == 0) log::Line("take: the character's model was not read: Lucia's is taken");
  std::string model = "player_story000_00";
  for (const cast_list::Kind& kind : cast_list::All()) {
    if (key != 0 && ModelKey(kind.model) == key) model = kind.model;
  }
  return model;
}

// The name of an actor made of one of the leads, theirs when no actor of the shot has it; else the next "Actor N".
std::string PersonName(uint64_t key) {
  const std::string name = LeadName(key);
  const std::vector<Item>& items = g_doc->shot().items;
  const bool used = std::any_of(items.begin(), items.end(), [&](const Item& item) { return item.name == name; });
  return name.empty() || used ? FreeActorName(g_doc->shot()) : name;
}

// A recording that brought the street's people and traffic into the film plays them alone: the city's own
// are hidden while it is the film (World > Game people, plugin/population.h), or its traffic would run into the
// film's. Not when the person switched them on for this film. With g_mutex held.
void KeepTheSceneAlone(size_t made, size_t followed, const KeptCount& kept) {
  log::Line("recording: %zu of the %zu people and vehicles followed around came into the film", made, followed);
  log::Line("recording: %d vehicles in it; left out %d seen for less than %.0f s, %d over the most a film has", kept.vehicles, kept.short_vehicles,
            kOtherLeastSeconds, kept.more_vehicles);
  log::Line("recording: %d people in it; left out %d seen for less than %.0f s, %d in a vehicle that is not in it, %d over the most a film has", kept.people,
            kept.short_people, kOtherLeastSeconds, kept.lost_people, kept.more_people);
  if (kept.more_fighters) {
    log::Line("recording: %d of those over the most fought or died: a film has %d people and vehicles of its recordings at most", kept.more_fighters, kMostInAFilm);
  }
  if (!RecordedStreetHoldsTheCity(g_doc->film().world, made)) return;
  TellTheCity();
}

// The vehicles and people of a recording by a number each (core/recorded_scene.h OtherTrack::key): the others the recorder
// followed by their place in record::Played::others, then the rest as they come.
class Numbered {
 public:
  explicit Numbered(const record::Played& played) {
    for (const record::Other& other : played.others) Add(other.entity);
  }
  int Of(const natives::Entity& entity) {
    if (!entity.valid()) return -1;
    const int has = Find(entity);
    return has >= 0 ? has : Add(entity);
  }
  int Find(const natives::Entity& entity) const {
    const auto at = numbers_.find({entity.a, entity.b});
    return at == numbers_.end() ? -1 : at->second;
  }
  const natives::Entity& At(int key) const { return all_[static_cast<size_t>(key)]; }

 private:
  int Add(const natives::Entity& entity) {
    all_.push_back(entity);
    return numbers_.emplace(std::make_pair(entity.a, entity.b), static_cast<int>(all_.size()) - 1).first->second;
  }
  std::vector<natives::Entity> all_;
  std::map<std::pair<uint64_t, uint64_t>, int> numbers_;   // asked for each sample of a recording
};

// One of those the person played in a recording (record::Played::characters): what they did while they were played and
// what the recorder saw of them while they were not, one after the other, on the recorder's clock.
struct PlayedOne {
  uint64_t model = 0;
  int key = -1;
  int track = -1;                 // their movement's, of record::Played::movement
  double died = -1;
  std::vector<OtherSample> way;
  std::vector<record::GunTick> gun;
  std::vector<wardrobe::Worn> worn;
  std::vector<int> beside;        // others of the same lead's model who were there at the same time: a scene's of the game
};

// A tick of one of the others, on the recorder's clock; a vehicle's `lift` over the ground.
OtherSample SeenAt(const record::OtherSample& sample, bool vehicle, float lift, Numbered* numbers) {
  OtherSample one;
  one.body.seconds = sample.seconds;
  one.body.place = {sample.place[0], sample.place[1] - lift, sample.place[2]};
  one.body.heading = sample.turn[2];
  if (vehicle || sample.chute != ChuteState::None) {
    one.body.pitch = sample.turn[0];
    one.body.roll = sample.turn[1];
  }
  one.body.jumping = sample.jumping;
  one.body.climbing = sample.climbing;
  one.body.engine = sample.engine;
  one.body.siren = sample.siren;
  one.body.radio = sample.radio;
  one.body.chute = sample.chute;
  one.seated = sample.seated;
  one.car = numbers->Of(sample.car);
  one.seat = sample.seat;
  one.down = sample.down;
  one.off = sample.off;
  return one;
}

// The gun of one of the others, as the recorder saw it (core/followed_gun.h); nothing of one who never had a weapon.
std::vector<record::GunTick> FollowedGunOf(const record::Other& other) {
  std::vector<record::GunTick> gun = other.gun;
  const bool armed = std::any_of(gun.begin(), gun.end(), [](const record::GunTick& tick) { return tick.weapon != 0 && tick.weapon != kUnarmedWeapon; });
  if (!armed) gun.clear();
  DropShortAims(&gun);
  return gun;
}

// Whom the person played, the first they did first; one at least.
std::vector<PlayedOne> WhoWasPlayed(const record::Played& played, Numbered* numbers) {
  std::vector<PlayedOne> who;
  std::vector<record::Character> characters = played.characters;
  if (characters.empty()) characters.push_back({{}, played.person_model});
  for (size_t i = 0; i < characters.size(); ++i) {
    const int number = static_cast<int>(i);
    PlayedOne one;
    one.model = characters[i].model;
    one.key = numbers->Of(characters[i].ped);
    one.worn = characters[i].worn;
    std::vector<RecordedSeat> rode;
    for (const record::CarSample& sample : PlayedBy(played.car, played.spells, number)) {
      rode.push_back({sample.seconds, numbers->Of(sample.car), sample.seat, sample.off});
    }
    one.way = PlayedWay(PlayedBy(played.body, played.spells, number), rode);
    one.gun = PlayedBy(played.gun, played.spells, number);
    std::vector<int> not_theirs;   // the tracks of those beside them
    for (const bool themselves : {true, false}) {
      for (const record::Other& other : played.others) {
        // The same lead, made anew by the game after a death, is the same one.
        if (other.vehicle || (other.entity == characters[i].ped) != themselves) continue;
        if (!themselves && !(other.model == one.model && IsLeadModel(one.model))) continue;
        std::vector<OtherSample> followed, alive;
        double died = -1;
        for (const record::OtherSample& sample : other.samples) {
          followed.push_back(SeenAt(sample, false, 0, numbers));
          if (sample.dead && died < 0) died = sample.seconds;
          if (!sample.dead && !sample.put_away) alive.push_back(followed.back());
        }
        if (!themselves && SeenTogether(one.way, alive) >= kTwoPeopleFrom) {
          one.beside.push_back(numbers->Of(other.entity));
          not_theirs.push_back(played.movement.TrackOf(other.entity));
          log::Line("recording: another of %s was there from %.2f s to %.2f s beside the one played: somebody else", LeadName(one.model).c_str(),
                    followed.front().body.seconds - played.began, followed.back().body.seconds - played.began);
          continue;
        }
        if (one.died < 0) one.died = died;
        one.way = JoinedWay(one.way, followed);
        one.gun = JoinedGun(one.gun, FollowedGunOf(other));
      }
    }
    if (played.movement.file && played.movement.own >= 0) {
      one.track = played.movement.TrackOf(characters[i].ped);
      if (one.track < 0 && i == 0) one.track = played.movement.own;
      // Made anew by the game after a death, a lead has a track from each time. They are one, but for somebody who dies in
      // the film: of theirs it is the longest, which may end with the fall. The first one goes on (AddRecordedWalk).
      std::vector<BodyTrack>& tracks = played.movement.file->tracks;
      const std::vector<int> theirs = IsLeadModel(one.model) ? TracksOfOne(tracks, one.model, not_theirs) : std::vector<int>();
      if (!theirs.empty()) one.track = theirs.front();
      if (theirs.size() > 1 && (who.empty() || one.died < 0)) {
        JoinTracks(&tracks, theirs);
        log::Line("recording: the movement of %s is from %zu bodies, one after the other", LeadName(one.model).c_str(), theirs.size());
      }
    }
    if (one.way.size() >= 2 || (who.empty() && i + 1 == characters.size())) who.push_back(std::move(one));
  }
  return who;
}

// The second of the recorder's clock the recording begins at: the first tick the recorder had of the one it is of.
double BeginsAt(const record::Played& played, const PlayedOne& one) {
  return one.way.empty() ? played.began : std::max(played.began, one.way.front().body.seconds);
}

// Which of the vehicles the director knows a model is, in this version of it (record::Other::version), else as the plain one
// (its kind and model name); null when none.
const VehicleKind* RecordedKind(uint64_t key, uint32_t version, std::string* model) {
  key = ModelToMake(key);
  const VehicleKind* plain = nullptr;
  for (const VehicleKind& known : vehicles::Kinds()) {
    std::string name;
    uint32_t preset = 0;
    if (!CityVehicle(known.path, &name, &preset) || (preset != 0 && preset != version) || ModelKey(name) != key) continue;
    if (model) *model = name;
    if (preset == version) return &known;
    if (!plain) plain = &known;
  }
  return plain;
}

// A vehicle of the recording: its kind and model as the director knows them, how far its origin rests over the ground and
// where it was, with somebody the person played in it and while the recorder followed it like the others around.
struct RecordedVehicle {
  const VehicleKind* kind = nullptr;   // null: the director has not this one
  std::string model;
  float lift = kLiftGuess;
  std::vector<BodySample> samples;
  std::vector<DoorSample> doors;
  RecordedDamage damage;
  double blown = -1;   // when it blew up (record::Played::Wrecked)
  bool wreck = false;  // it was one when it came, or it sank
  double seen_until = 0;
  std::vector<VehiclePart> parts;   // its look, the fuller of what was read of it
};
RecordedVehicle RecordedVehicleOf(const record::Played& played, const natives::Entity& car, Numbered* numbers) {
  RecordedVehicle out;
  const record::Other* followed = nullptr;
  uint64_t model = 0;
  // How far its origin rests over the ground: as it was measured for one of the director's, else as the
  // recorder measured it (record::CarSample::lift). Never asked of a tick here: the film's lock is held, and the tick
  // waits on it, so the ask always ran out (1.5 s a car, 2026-12-18) and the lift was a guess.
  float lift = 0;
  const uint64_t had = vehicles::IdOf(car);
  vehicles::Vehicle known;
  if (had && vehicles::Find(had, &known)) lift = known.lift;
  float floor = known.floor;
  for (const record::CarSample& sample : played.car) {
    if (!(sample.car == car)) continue;
    if (model == 0) model = sample.model;
    if (lift <= 0) lift = sample.lift;
    if (floor <= 0) floor = sample.floor;
  }
  for (const record::Other& other : played.others) {
    if (!other.vehicle || !(other.entity == car)) continue;
    followed = &other;
    if (model == 0) model = other.model;
    if (lift <= 0) lift = other.lift;
  }
  uint32_t version = 0;
  if (followed) {
    out.parts = followed->parts;
    version = followed->version;
  }
  for (const record::CarLook& look : played.looks) {
    if (!(look.car == car)) continue;
    if (look.parts.size() > out.parts.size()) out.parts = look.parts;
    if (version == 0) version = look.version;
  }
  if (lift <= 0) lift = floor;
  if (lift > 0) out.lift = lift;
  out.kind = RecordedKind(model, version, &out.model);
  std::vector<OtherSample> driven, seen;
  for (const record::CarSample& sample : played.car) {
    if (!(sample.car == car)) continue;
    OtherSample one;
    one.body.seconds = sample.seconds;
    one.body.place = {sample.place[0], sample.place[1] - out.lift, sample.place[2]};
    one.body.heading = sample.turn[2];
    one.body.pitch = sample.turn[0];
    one.body.roll = sample.turn[1];
    one.body.burnout = sample.burnout;
    one.body.wheels = sample.wheels;
    one.body.engine = sample.engine;
    one.body.siren = sample.siren;
    one.body.radio = sample.radio;
    one.body.rotor = sample.rotor;
    driven.push_back(one);
  }
  if (followed) {
    for (const record::OtherSample& sample : followed->samples) seen.push_back(SeenAt(sample, true, out.lift, numbers));
  }
  for (const OtherSample& sample : JoinedWay(driven, seen)) out.samples.push_back(sample.body);
  std::vector<EngineRead> engines;
  for (const record::Played::EngineTick& tick : played.engines) {
    if (tick.car == car) engines.push_back({tick.seconds, tick.on});
  }
  out.samples = WithEngine(out.samples, engines);
  if (!out.samples.empty()) out.seen_until = out.samples.back().seconds;
  for (const record::VehicleDoors& one : played.doors) {
    if (one.car == car) out.doors = one.log.samples();
  }
  for (const record::VehicleDamage& one : played.damage) {
    if (one.car == car) out.damage = {one.tyres.samples(), one.condition, one.found};
  }
  for (const record::Played::Wrecked& one : played.wrecked) {
    if (one.car != car) continue;
    out.blown = one.seconds;
    out.wreck = one.seconds < 0;
  }
  return out;
}

// The recording's ticks of `way` from `first` on, counted from there.
std::vector<OtherSample> From(const std::vector<OtherSample>& way, double first) {
  std::vector<OtherSample> out;
  for (const OtherSample& sample : way) {
    if (sample.body.seconds < first - kSameTick) continue;
    out.push_back(sample);
    out.back().body.seconds -= first;
  }
  return out;
}

// The way of the person's character, or of one who goes with them, whose recorded body has the `track`: out of a vehicle as
// they left its seat (core/played_people.h). Who has no such body then walks once the game has them out.
// `first`: the second of the recorder's clock that the way counts from.
std::vector<OtherSample> OutOfTheirSeats(const record::Played& played, std::vector<OtherSample> way, int track, const std::string& who, double first = 0) {
  if (!played.movement.file || track < 0) return way;
  const BodyTrack& body = played.movement.file->tracks[static_cast<size_t>(track)];
  const double zero = played.movement.zero - first;
  const std::vector<size_t> out = OutAtTheSeat(&way, [&](double from, double until) { return SeenAllAlong(body, from - zero, until - zero); });
  // How high their middle is over their feet may not have been measured yet, for that they have to stand: the track has it.
  BodyReader reader;
  for (const size_t i : out) {
    BodyBone at;
    BodySample& sample = way[i].body;
    if (reader.BodyAt(body, sample.seconds - zero, &at) && at.place_is == BodyIs::Value) sample.place[1] = at.place[1] - body.feet_below;
  }
  if (!out.empty()) log::Line("recording: %s is off a vehicle's seat for %zu ticks before the game has them out", who.c_str(), out.size());
  return way;
}

// A gun of a recording (record::Played::gun, of one of those the person played) as the recording's (core/gunplay.h
// GunSample): seconds from `first`, a target by its number. `way`: where they were meanwhile, on the recorder's clock.
std::vector<GunSample> GunOf(const std::vector<record::GunTick>& ticks, double first, const Numbered& numbers, const std::vector<OtherSample>& way = {}) {
  std::vector<GunSample> out;
  out.reserve(ticks.size());
  size_t at = 0;
  for (const record::GunTick& tick : ticks) {
    if (tick.seconds < first) continue;
    GunSample sample;
    sample.seconds = tick.seconds - first;
    sample.weapon = tick.weapon;
    sample.picked_up = tick.picked_up;
    sample.aiming = tick.aiming;
    sample.shooting = tick.shooting;
    sample.reloading = tick.reloading;
    if (tick.target.valid()) sample.target = numbers.Find(tick.target);
    sample.has_at = tick.has_at;
    for (int i = 0; i < 3; ++i) sample.at[i] = tick.at[i];
    sample.guessed = tick.guessed;
    sample.seat = tick.seat;
    sample.landed = tick.landed;
    while (at < way.size() && way[at].body.seconds < tick.seconds - kSameTick) ++at;
    sample.has_from = at < way.size() && way[at].body.seconds <= tick.seconds + kSameTick;
    for (size_t i = 0; sample.has_from && i < 3; ++i) sample.from[i] = way[at].body.place[i];
    out.push_back(sample);
  }
  return out;
}

// The film's actors that a gun was aimed at, each at its number (core/gunplay.h GunplayOf); `own`, whose take it is, is none.
std::vector<int> FilmPeopleAimedAt(const std::vector<record::GunTick>& ticks, int own, Numbered* numbers) {
  std::vector<int> items;
  for (const auto& [item, lease] : g_leases) {
    actors::Actor actor;
    if (item == own || !ActorItem(item) || !actors::Find(lease.actor, &actor) || !actor.there) continue;
    if (std::none_of(ticks.begin(), ticks.end(), [&](const record::GunTick& tick) { return tick.target.valid() && tick.target == actor.ped; })) continue;
    const size_t number = static_cast<size_t>(numbers->Of(actor.ped));
    if (items.size() <= number) items.resize(number + 1, 0);
    items[number] = item;
  }
  return items;
}

// The film's vehicle a game vehicle already is, when the person or the other lead drove one of the film's; else 0.
int FilmVehicleOf(const natives::Entity& car) {
  const uint64_t had = vehicles::IdOf(car);
  int item = 0;
  for (const auto& [item_id, parked] : g_parked) {
    if (had && parked.vehicle == had && VehicleItem(item_id)) item = item_id;
  }
  return item;
}

// How one of those the person fought fared, for the log: when they were followed, since when they were `down` for good, when
// the game called them `dead`, and where it moved them faster than anybody runs.
void SayHowTheyFared(const OtherTrack& track, double down, double dead) {
  if (track.samples.empty()) return;
  int jumps = 0;
  double at = 0;
  float farthest = 0;
  for (size_t i = 1; i < track.samples.size(); ++i) {
    const BodySample& was = track.samples[i - 1].body;
    const BodySample& now = track.samples[i].body;
    const float far_off = std::hypot(now.place[0] - was.place[0], now.place[1] - was.place[1], now.place[2] - was.place[2]);
    if (track.samples[i].seated || track.samples[i - 1].seated || far_off <= kPersonFastest * (now.seconds - was.seconds)) continue;
    ++jumps;
    if (far_off > farthest) {
      farthest = far_off;
      at = now.seconds;
    }
  }
  log::Line("recording: fought %s: followed from %.2f s to %.2f s, down for good at %.2f, dead for the game at %.2f, dies in the film at %.2f (-1: no)%s; %d steps faster than a run, the longest %.2f m at %.2f s",
            track.kit.c_str(), track.samples.front().body.seconds, track.samples.back().body.seconds, down, dead,
            track.died >= 0 ? FellAt(track.samples, track.gun, track.died) : -1.0, track.lay ? ", lay there when first seen" : "", jumps, farthest, at);
}

// The people and the traffic the recorder followed (record::Played::others), and those the person played after the first
// (`who`), as tracks of the recording (core/recorded_scene.h): their seconds from `first`, the recording's start; a
// person's model by its name in the cast list or else by its key; names no item of the shot has, nor `taken`. `own`: the
// numbers of the vehicles the first of `who` was in, which are the recording's own. Which of them the film keeps is the
// recording's to say (KeptOthers).
std::vector<OtherTrack> OthersOf(const record::Played& played, const std::vector<PlayedOne>& who, double first, const std::vector<int>& own,
                                 std::vector<std::string> taken, Numbered* numbers) {
  std::vector<OtherTrack> out;
  for (const Item& item : g_doc->shot().items) taken.push_back(item.name);
  std::map<uint64_t, std::string> models;
  for (const cast_list::Kind& kind : cast_list::All()) models.emplace(ModelKey(kind.model), kind.model);
  const auto model_of = [&](uint64_t key) {
    const auto found = models.find(key);
    return found != models.end() ? found->second : KeyName(key);
  };
  // As NewVehicleName numbers them; a recording follows hundreds.
  std::set<std::string> used(taken.begin(), taken.end());
  std::map<std::string, int> numbered;
  const auto named = [&](const std::string& title) {
    const std::string base = title.empty() ? std::string("Vehicle") : title;
    int& number = numbered[base];
    std::string name;
    do {
      ++number;
      name = number == 1 ? base : base + " " + std::to_string(number);
    } while (!used.insert(name).second);
    return name;
  };
  const auto person = [&](uint64_t model, int key, std::vector<OtherSample> samples) {
    OtherTrack track;
    track.key = key;
    track.kit = model_of(model);
    track.detail = cast_list::ShownName(track.kit);
    track.samples = std::move(samples);
    track.movement_from = first - played.movement.zero;
    const std::string lead = LeadName(model);
    const auto sits = std::find_if(track.samples.begin(), track.samples.end(), [](const OtherSample& sample) { return sample.seat >= 0; });
    const bool came_sitting = !track.samples.empty() && track.samples.front().seated && sits != track.samples.end();
    track.name = named(!lead.empty() ? lead : !came_sitting ? "Passer-by" : sits->seat == 0 ? "Driver" : "Passenger");
    return track;
  };
  // Those the person played, but the first, whom the recording is of.
  for (size_t i = 1; i < who.size(); ++i) {
    OtherTrack track = person(who[i].model, who[i].key, From(OutOfTheirSeats(played, who[i].way, who[i].track, LeadName(who[i].model)), first));
    track.with = true;
    track.movement = who[i].track;
    track.gun = GunOf(who[i].gun, first, *numbers, who[i].way);
    if (g_wardrobe) track.dress = PiecesOf(*g_wardrobe, who[i].worn, true);
    if (who[i].died >= first) track.died = who[i].died - first;
    out.push_back(std::move(track));
  }
  std::vector<int> cars;   // the vehicles somebody played was in, but the recording's own
  for (const record::CarSample& sample : played.car) {
    const int key = numbers->Of(sample.car);
    if (std::find(own.begin(), own.end(), key) == own.end() && std::find(cars.begin(), cars.end(), key) == cars.end()) cars.push_back(key);
  }
  const std::vector<int> theirs = cars;
  const double ends = played.began + played.seconds - first;
  for (const record::Other& other : played.others) {
    const int key = numbers->Of(other.entity);
    if (other.vehicle) {
      if (std::find(own.begin(), own.end(), key) == own.end() && std::find(cars.begin(), cars.end(), key) == cars.end()) cars.push_back(key);
      continue;
    }
    const bool beside = std::any_of(who.begin(), who.end(), [&](const PlayedOne& one) { return std::find(one.beside.begin(), one.beside.end(), key) != one.beside.end(); });
    if (!beside && std::any_of(who.begin(), who.end(), [&](const PlayedOne& one) { return one.key == key || (one.model == other.model && IsLeadModel(one.model)); })) {
      continue;
    }
    std::vector<OtherSample> samples;
    for (const record::OtherSample& sample : other.samples) samples.push_back(SeenAt(sample, false, 0, numbers));
    OtherTrack track = person(other.model, key, From(samples, first));
    if (other.animal) track.name = named(track.detail.empty() ? std::string("Animal") : track.detail);
    // Of several of one lead's model the one there longest is the lead; the rest are a scene's, there while they were seen.
    const bool longer = IsLeadModel(other.model) && std::any_of(played.others.begin(), played.others.end(), [&](const record::Other& one) {
                          return !one.vehicle && &one != &other && one.model == other.model &&
                                 (one.samples.size() > other.samples.size() || (one.samples.size() == other.samples.size() && &one < &other));
                        });
    track.with = other.with && !beside && !longer;
    track.gun = GunOf(FollowedGunOf(other), first, *numbers, samples);
    if (g_wardrobe) track.dress = PiecesOf(*g_wardrobe, other.worn, true);
    if (played.movement.file) track.movement = played.movement.TrackOf(other.entity);
    if (track.with) track.samples = OutOfTheirSeats(played, std::move(track.samples), track.movement, track.name, first);
    // First seen dead or dying they died then (core/gunplay.h).
    for (const record::OtherSample& sample : other.samples) {
      if (sample.dead && track.died < 0 && sample.seconds >= first) track.died = sample.seconds - first;
    }
    track.fought = std::find(played.fought.begin(), played.fought.end(), other.entity) != played.fought.end();
    track.lay = other.lay;
    // Down until the end, though the game never called them dead: their recorded body shows it, else they die there.
    const double dead = track.died;
    const double down = track.with && dead < 0 ? -1 : dead >= 0 ? FellAt(track.samples, track.gun, dead) : DownSince(track.samples, track.gun);
    const bool body = dead < 0 && down >= 0 && track.movement >= 0 && track.samples.back().body.seconds >= ends - kBodyHolds &&
                      SeenAllAlong(played.movement.file->tracks[static_cast<size_t>(track.movement)], down + track.movement_from, ends + track.movement_from);
    if (dead < 0 && down >= 0 && !body) track.died = down;
    if (track.fought) SayHowTheyFared(track, down, dead);
    out.push_back(std::move(track));
  }
  for (const int key : cars) {
    const RecordedVehicle vehicle = RecordedVehicleOf(played, numbers->At(key), numbers);
    if (!vehicle.kind) continue;
    OtherTrack track;
    track.vehicle = true;
    track.key = key;
    track.with = std::find(theirs.begin(), theirs.end(), key) != theirs.end();
    track.kit = vehicle.kind->path;
    track.name = named(vehicle.kind->title);
    track.detail = vehicle.kind->version;
    track.item = FilmVehicleOf(numbers->At(key));
    track.parts = vehicle.parts;
    std::vector<OtherSample> samples(vehicle.samples.size());
    for (size_t i = 0; i < samples.size(); ++i) samples[i].body = vehicle.samples[i];
    track.samples = From(samples, first);
    track.doors = vehicle.doors;
    for (DoorSample& sample : track.doors) sample.seconds -= first;
    track.damage = vehicle.damage;
    for (TyreSample& sample : track.damage.tyres) sample.seconds -= first;
    if (vehicle.blown >= 0) track.blown = vehicle.blown - first;
    track.wreck = vehicle.wreck;
    if (static_cast<size_t>(key) < played.others.size()) {
      const record::Other& other = played.others[static_cast<size_t>(key)];
      track.stood = other.stood;
      track.police = other.police;
      if (other.driver != 0) {
        // At its wheel all along, should nobody of the people be kept on that seat.
        track.driver_kit = model_of(other.driver);
        track.driver_detail = cast_list::ShownName(track.driver_kit);
        for (const OtherTrack& someone : out) {
          if (someone.vehicle || !track.driver_name.empty()) continue;
          const bool drives = std::any_of(someone.samples.begin(), someone.samples.end(),
                                          [&](const OtherSample& sample) { return sample.car == key && sample.seat == 0; });
          if (drives) track.driver_name = someone.name;
        }
        if (track.driver_name.empty()) track.driver_name = named("Driver");
      }
    }
    out.push_back(std::move(track));
  }
  return out;
}

// How everyone moved in it (record::Played::movement), kept from now on under a name of its own.
void BringMovement(const record::Played& played, const PlayedOne& one, Recording* recording) {
  if (!played.movement.file) return;
  recording->movement = film_movement::Keep(played.movement.file);
  recording->movement_track = one.track;
  recording->movement_from = played.movement.zero;
}

// Of a recording whose bodies were not taken, or not to its end: said, the first once for each reason. The take's timer has
// it in every recording (body_capture::Note).
void SayHowItMoved(const body_capture::Captured& movement) {
  static std::string said;
  if (!movement.file && said != movement.why) {
    said = movement.why;
    Say("Body movement was not recorded: " + movement.why + ". Everyone walks where they went.", 0);
  }
  if (movement.file && movement.until >= 0) {
    char text[200];
    std::snprintf(text, sizeof(text), "The movement of the bodies was taken for the first %.0f seconds: there is no room for more. After that everyone is walked again.",
                  movement.until);
    Say(text, 2);
  }
}

// The game's vehicle the recording made a film's vehicle of: the film keeps it, where the film has it. One that burnt out in
// the recording is only kept to be cleared away: another is made in its place (KeepWrecks), which blows up when it did.
void KeepRecordedVehicle(const record::Played& played, const natives::Entity& car, const std::string& model, int item, float lift) {
  const Item* vehicle = VehicleItem(item);
  if (!vehicle) return;
  const bool wrecked = std::any_of(played.wrecked.begin(), played.wrecked.end(), [&](const record::Played::Wrecked& one) { return one.car == car; });
  uint32_t preset = 0;
  CityVehicle(vehicle->kit, nullptr, &preset);
  const uint64_t id = vehicles::Adopt(car, model, preset, static_cast<uint64_t>(item), lift, wrecked);
  // One the film had already may have been hidden or out of the scene: as `parked` has it now, KeepVehicles goes on from there.
  vehicles::SetGhost(id, false);
  vehicles::SetVisible(id, true);
  Parked parked;
  parked.vehicle = id;
  parked.film = g_doc->serial();
  parked.kit = vehicle->kit;
  parked.take = VehicleTake(item);
  std::memcpy(parked.mark, vehicle->position, sizeof(parked.mark));
  parked.heading = Radians(vehicle->heading);
  parked.visible = true;
  parked.driving = false;
  parked.wrecked = wrecked;
  g_parked[item] = parked;
  g_vehicle_failed.erase(item);
}

// What the game showed while the person played, on the recording's clock from `first` (core/recording.h
// Recording::views): the player view the recording brings.
std::vector<PlayedView> PlayerViewOf(const record::Played& played, double first) {
  std::vector<PlayedView> out;
  out.reserve(played.views.size());
  for (const record::Played::Seen& seen : played.views) {
    if (seen.seconds < first || !(seen.view.fov >= 1.0f && seen.view.fov <= 179.0f)) continue;
    PlayedView at;
    at.frame = seen.seconds - first;
    for (int i = 0; i < 3; ++i) at.position[i] = seen.view.position[i];
    at.yaw = seen.view.yaw;
    at.pitch = seen.view.pitch;
    at.roll = seen.view.roll;
    at.fov = seen.view.fov;
    out.push_back(at);
  }
  return out;
}

// The vehicles of the recording's own that are the film's, the longest ridden in first: those `one` was in, of a kind the
// director has.
std::vector<int> VehiclesOf(const record::Played& played, const PlayedOne& one, const Numbered& numbers) {
  std::map<int, size_t> counts;
  for (const OtherSample& sample : one.way) {
    if (sample.seated && sample.car >= 0) ++counts[sample.car];
  }
  std::vector<std::pair<size_t, int>> cars;
  for (const auto& [key, count] : counts) {
    uint64_t model = 0;
    const natives::Entity& car = numbers.At(key);
    for (const record::CarSample& sample : played.car) {
      if (sample.car == car) model = sample.model;
    }
    for (const record::Other& other : played.others) {
      if (other.vehicle && other.entity == car) model = other.model;
    }
    if (count < 2) continue;
    if (RecordedKind(model, 0, nullptr)) cars.emplace_back(count, key);
    else log::Line("recording: a vehicle the person was in is not in the director's list (model 0x%llX): left out", static_cast<unsigned long long>(model));
  }
  std::stable_sort(cars.begin(), cars.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  std::vector<int> out;
  for (const auto& [count, key] : cars) out.push_back(key);
  return out;
}

// What blew up in the recording, in seconds from `first`.
std::vector<RecordedBlast> BlastsOf(const record::Played& played, double first) {
  std::vector<RecordedBlast> blasts = played.blasts;
  for (RecordedBlast& one : blasts) one.seconds -= first;
  return blasts;
}

// What a recording has beside its vehicles: the first of `who` on foot and on the seats of the vehicles `own`, all the
// others, the guns, what blew up, the movement and what the game showed.
void BringEverybody(const record::Played& played, const std::vector<PlayedOne>& who, double first, const std::vector<int>& own,
                    const std::vector<std::string>& taken, Numbered* numbers, Recording* recording) {
  const PlayedOne& one = who.front();
  recording->seconds = played.seconds;
  recording->body_key = one.key;
  recording->seats_known = true;
  for (const OtherSample& sample : OutOfTheirSeats(played, one.way, one.track, "the person's character")) {
    if (!sample.seated) {
      recording->body.push_back(sample.body);
      continue;
    }
    const auto car = std::find(own.begin(), own.end(), sample.car);
    // In a vehicle the director has not they wait where they got in.
    if (car != own.end()) recording->seats.push_back({sample.body.seconds, static_cast<int>(car - own.begin()) - 1, sample.seat});
  }
  // The outfit the World page chose for the character; one the game dressed it in cannot be asked for by
  // a number, and the actor then wears what the game gives a new ped of the model.
  recording->outfit = g_own_outfit.wish;
  if (g_wardrobe) recording->dress = PiecesOf(*g_wardrobe, one.worn, true);
  recording->others = OthersOf(played, who, first, own, taken, numbers);
  recording->views = PlayerViewOf(played, first);
  recording->gun = GunOf(one.gun, first, *numbers, one.way);
  recording->blasts = BlastsOf(played, first);
  BringMovement(played, one, recording);
}

// Those of the game's vehicles that others who go with the person were in, or that somebody the person played drove, stay
// in the scene as the film's own: another of the kind would stand in the same place.
void KeepTheirVehicles(const record::Played& played, const Recording& recording, const Recorded& made, double first, Numbered* numbers) {
  for (const OtherTrack& track : recording.others) {
    const int item = track.vehicle ? made.Of(track.key) : 0;
    if (!item) continue;
    const bool theirs = track.with || std::any_of(recording.others.begin(), recording.others.end(), [&](const OtherTrack& one) {
                          return !one.vehicle && one.with && std::any_of(one.samples.begin(), one.samples.end(), [&](const OtherSample& sample) {
                                   return sample.car == track.key;
                                 });
                        });
    const natives::Entity car = numbers->At(track.key);
    const RecordedVehicle vehicle = RecordedVehicleOf(played, car, numbers);
    // One the game has taken away meanwhile is made again as the others are. One somebody played was in is taken for being
    // there still, as the first one's are: KeepVehicles notices when it is not.
    const bool sat_in = std::any_of(played.car.begin(), played.car.end(), [&](const record::CarSample& sample) { return sample.car == car; });
    if (theirs && (sat_in || vehicle.seen_until >= first + played.seconds - 0.5)) {
      KeepRecordedVehicle(played, car, vehicle.model, item, vehicle.lift);
      continue;
    }
    if (g_recorded_cars.size() >= kMostRecordedCars) g_recorded_cars.erase(g_recorded_cars.begin());
    RealCar& real = g_recorded_cars.emplace_back(RealCar{g_doc->serial(), item, {car, ModelKey(vehicle.model)}});
    if (const Item* its = VehicleItem(item)) {
      std::copy_n(its->position, 3, real.place);
    }
  }
}

// What the film has of each lead's recording: the weapons they held, their aims and shots, and whether their body moves as
// it was recorded. For the log. `actor`: who plays the person.
void SayWhatTheLeadsHave(const record::Played& played, const Recording& recording, const Recorded& made, int actor) {
  const auto say = [&](const std::string& name, int item_id) {
    const Item* item = ActorItem(item_id);
    if (!item) {
      log::Line("recording: %s did not come into the film", name.c_str());
      return;
    }
    std::vector<uint32_t> weapons;
    std::string held;
    for (const GunHeld& one : item->gun.held) {
      if (one.weapon == 0 || std::find(weapons.begin(), weapons.end(), one.weapon) != weapons.end()) continue;
      weapons.push_back(one.weapon);
      char text[16];
      std::snprintf(text, sizeof(text), " 0x%08X", one.weapon);
      held += text;
    }
    const std::string why = HasRealMovement(*item) ? "" : played.movement.why.empty() ? ": nothing was seen of it" : ": " + played.movement.why;
    log::Line("recording: %s is actor %d: %zu weapons held%s, %zu aims, %zu shots; the movement was %s%s", name.c_str(), item_id, weapons.size(),
              held.c_str(), item->gun.aims.size(), item->gun.shots.size(), HasRealMovement(*item) ? "taken" : "not taken", why.c_str());
  };
  const Item* person = ActorItem(actor);
  const std::string lead = person ? LeadName(ModelKey(person->kit)) : std::string();
  say(lead.empty() ? "the person's character" : lead, actor);
  for (const OtherTrack& track : recording.others) {
    if (const std::string other = track.vehicle ? std::string() : LeadName(ModelKey(track.kit)); !other.empty()) say(other, made.Of(track.key));
  }
}

// `picked`: the actor a take was recorded for (Actor page): it rides, in its own model and look; else an
// actor of the person's character. `own`: the vehicles they were in (VehiclesOf), one at least.
int AddRecordedDriveLocked(const record::Played& played, const std::vector<PlayedOne>& who, const std::vector<int>& own, Numbered* numbers,
                           std::string* name, std::string* error, int picked = 0) {
  // How far into the recording the drive began is counted from the first tick the recorder had: with the
  // game at five ticks a second the first comes 0.4 s after Record, and a drive the person sat in from
  // the start began at frame 26 (2026-12-16).
  const double first = BeginsAt(played, who.front());
  const auto of_the_recording = [&](const natives::Entity& car) {
    RecordedVehicle vehicle = RecordedVehicleOf(played, car, numbers);
    vehicle.samples.erase(std::remove_if(vehicle.samples.begin(), vehicle.samples.end(), [&](const BodySample& sample) { return sample.seconds < first - kSameTick; }),
                          vehicle.samples.end());
    return vehicle;
  };
  const natives::Entity car = numbers->At(own.front());
  const RecordedVehicle drove = of_the_recording(car);
  if (drove.samples.size() < 2 || !drove.kind) {
    *error = "the recording has too little of the vehicle";
    return 0;
  }
  Recording recording;
  recording.car_key = own.front();
  recording.car = drove.samples;
  recording.car_doors = drove.doors;
  recording.car_damage = drove.damage;
  recording.car_blown = drove.blown;
  recording.car_from = std::max(0.0, drove.samples.front().seconds - first);
  recording.car_parts = drove.parts;
  // The film's vehicle it already is, when the person drove one of the film's.
  const int item = FilmVehicleOf(car);
  std::vector<std::string> taken;
  for (const Item& other : g_doc->shot().items) {
    if (other.kind == ItemKind::Vehicle) taken.push_back(other.name);
  }
  const std::string title = NewVehicleName(taken, drove.kind->title);
  taken.push_back(title);
  // The other vehicles they got into (core/recording.h RecordedCar): each the film's too, with its drive.
  std::vector<RecordedVehicle> others;
  for (size_t i = 1; i < own.size(); ++i) {
    const natives::Entity theirs = numbers->At(own[i]);
    others.push_back(of_the_recording(theirs));
    RecordedCar recorded;
    recorded.key = own[i];
    recorded.samples = others.back().samples;
    recorded.doors = others.back().doors;
    recorded.damage = others.back().damage;
    recorded.blown = others.back().blown;
    recorded.item = FilmVehicleOf(theirs);
    recorded.kit = others.back().kind->path;
    recorded.title = NewVehicleName(taken, others.back().kind->title);
    recorded.version = others.back().kind->version;
    recorded.parts = others.back().parts;
    taken.push_back(recorded.title);
    recording.other_cars.push_back(std::move(recorded));
  }
  // On its seat: an actor of the person's character, in the outfit chosen for it, which walks what the
  // person walked before they got in (core/recording.h). The same actor as in their last recording.
  RecordedDriver driver;
  driver.kit = PersonModel(who.front().model);
  if (picked && ActorItem(picked)) {
    driver.item = picked;
    driver.picked = true;
  } else {
    const Item* stood_in = g_recorded_in == g_doc->serial() ? ActorItem(g_recorded_actor) : nullptr;
    // Never a C Actor, though its person be of the character's model: the recording's outfit would go over its clothes.
    driver.item = stood_in && stood_in->kit == driver.kit && !stood_in->custom ? g_recorded_actor : 0;
    driver.name = driver.item ? std::string() : PersonName(who.front().model);
    driver.detail = cast_list::ShownName(driver.kit);
  }
  taken.push_back(driver.name);
  BringEverybody(played, who, first, own, taken, numbers, &recording);
  const Recorded made =
      AddRecordedDrive(g_doc.get(), item, drove.kind->path, title, drove.kind->version, recording, MeasuredGaits(), &driver, PlanNow);
  if (!made.item) {
    *error = "the recording has too little of the vehicle";
    return 0;
  }
  // The character's own recordings go on with the actor they had; an actor's take is that actor's.
  if (!driver.picked) {
    g_recorded_actor = made.driver;
    g_recorded_in = g_doc->serial();
  }
  if (name) *name = made.name;
  KeepTheSceneAlone(made.others.size(), recording.others.size(), made.kept);
  KeepRecordedVehicle(played, car, drove.model, made.item, drove.lift);
  for (size_t i = 0; i < others.size() && i < made.cars.size(); ++i) {
    if (made.cars[i] != 0) KeepRecordedVehicle(played, numbers->At(own[i + 1]), others[i].model, made.cars[i], others[i].lift);
  }
  KeepTheirVehicles(played, recording, made, first, numbers);
  SayWhatTheLeadsHave(played, recording, made, made.driver);
  size_t rides = 0;
  if (const Item* you = ActorItem(made.driver)) rides = RidesOf(*you).size();
  const Item* vehicle = VehicleItem(made.item);
  log::Line("recording: %s is the film's vehicle %d, %s from frame %d: %zu samples, %.1f s, its origin %.2f m over the ground; "
            "%zu other vehicles, the actor rides %zu times",
            vehicle ? vehicle->name.c_str() : "?", made.item, made.name.c_str(), made.start, drove.samples.size(), played.seconds,
            static_cast<double>(drove.lift), others.size(), rides);
  return made.item;
}

// A recording on foot: an actor of the person's character's model stands where they began, with the walk
// on its row, which the game walks while the film plays (KeepWalks).
int AddRecordedWalkLocked(const record::Played& played, const std::vector<PlayedOne>& who, Numbered* numbers, std::string* name, std::string* error) {
  const std::string model = PersonModel(who.front().model);
  const double first = BeginsAt(played, who.front());
  const Item* had = g_recorded_in == g_doc->serial() ? ActorItem(g_recorded_actor) : nullptr;
  // Never a C Actor (its clothes are its own): a new actor walks the recording.
  const int item = had && had->kit == model && !had->custom ? g_recorded_actor : 0;
  const std::string title = item ? std::string() : PersonName(who.front().model);
  Recording recording;
  BringEverybody(played, who, first, {}, {title}, numbers, &recording);
  const Recorded made =
      AddRecordedWalk(g_doc.get(), item, model, title, cast_list::ShownName(model), recording, MeasuredGaits(), PlanNow);
  if (!made.item) {
    *error = "the recording has nothing of your character: the game showed none the recorder could read";
    return 0;
  }
  g_recorded_actor = made.item;
  g_recorded_in = g_doc->serial();
  if (name) *name = made.name;
  KeepTheSceneAlone(made.others.size(), recording.others.size(), made.kept);
  KeepTheirVehicles(played, recording, made, first, numbers);
  SayWhatTheLeadsHave(played, recording, made, made.item);
  log::Line("recording: actor %d walks %s: %zu samples, %.1f s", made.item, made.name.c_str(), recording.body.size(), played.seconds);
  return made.item;
}

int PutTheTakeIn(const record::Played& recorded, std::string* error) {
  const auto asked = std::chrono::steady_clock::now();
  const auto ms_since = [](std::chrono::steady_clock::time_point from) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
  };
  FilmLock lock(g_mutex);
  const double waited = ms_since(asked);
  Ensure();
  g_taking = false;
  // The film's vehicles the recorder let go for the person: each goes back to where the film has it (its
  // drive at the playhead, or its mark), which KeepDrives does for one that is marked as driving. One that was out of the
  // scene is met by things since it was let go (vehicles::Release), until KeepVehicles puts it out again. First of all: whatever
  // becomes of the take, they are the film's.
  for (auto& [item_id, parked] : g_parked) {
    if (std::find(recorded.freed.begin(), recorded.freed.end(), parked.vehicle) != recorded.freed.end()) parked.driving = parked.present = true;
  }
  // What the recording did to the scenery is the film's doing from here on, at its frames; of one that is not kept it is undone.
  std::optional<double> second_0;   // the film's frame of it
  AtEnd scenery_told([&second_0, fps = static_cast<double>(std::max(1, g_doc->film().fps))] {
    script_tick::Post([second_0, fps] {
      if (second_0) scenery::TakeAdded(*second_0, fps);
      else scenery::TakeLost();
    });
  });
  const auto frames = [](double seconds) { return seconds * std::max(1, g_doc->film().fps); };
  // A vehicle the director does not have is left out, and the rest of the recording kept (core/recording.h).
  std::vector<uint64_t> left_out;
  std::vector<record::CarSample> cars =
      CarsForTheFilm(recorded.car, [](uint64_t model) { return RecordedKind(model, 0, nullptr) != nullptr; }, &left_out);
  record::Played without;
  const bool all = cars.size() == recorded.car.size();
  if (!all) {
    without = recorded;
    without.car = std::move(cars);
    // They sat where the film has nothing to sit on. Not for a single tick in a vehicle it does have: that is no ride.
    if (!left_out.empty()) without.movement.own = -1;
    // Each of those the person played, by themselves.
    std::vector<BodySample> bodies;
    for (int one = 0; one < std::max(1, static_cast<int>(recorded.characters.size())); ++one) {
      std::vector<BodySample> theirs = PlayedBy(recorded.body, recorded.spells, one);
      StandWhileLeftOut(recorded.car, without.car, &theirs);
      bodies.insert(bodies.end(), theirs.begin(), theirs.end());
    }
    std::stable_sort(bodies.begin(), bodies.end(), [](const BodySample& a, const BodySample& b) { return a.seconds < b.seconds; });
    without.body = std::move(bodies);
    // They sat in it all along: with nobody on foot there is nothing to hang what they saw and who was around on. Their
    // character stands where the vehicle was at first.
    if (without.car.size() < 2 && without.body.size() < 2) {
      const record::CarSample& from = recorded.car.front();
      BodySample stood{from.seconds};
      stood.place = {from.place[0], from.place[1] - (from.lift > 0 ? from.lift : from.floor > 0 ? from.floor : kLiftGuess), from.place[2]};
      stood.heading = from.turn[2];
      without.body = {stood, stood};
      without.body.back().seconds = std::max(recorded.car.back().seconds, from.seconds + 0.1);
    }
  }
  const record::Played& played = all ? recorded : without;
  // Said once the take is in the film.
  const auto say_left_out = [&left_out, &recorded] {
    SayHowItMoved(recorded.movement);
    const std::pair<uint64_t, std::string> it{g_take_question.doc, g_take_question.name};
    if (recorded.movement.file) g_not_taken.erase(it);
    else g_not_taken[it] = recorded.movement.why;
    if (left_out.empty()) return;
    char text[160];
    std::snprintf(text, sizeof(text), "The recording is without a vehicle you were in: the director does not have it (model 0x%llX).",
                  static_cast<unsigned long long>(left_out.front()));
    log::Line("recording: %s", text);
    Say(text, 2);
  };
  const StandIn in = std::exchange(g_stand_in, StandIn{});
  Numbered numbers(played);
  std::vector<PlayedOne> who = WhoWasPlayed(played, &numbers);
  const std::vector<int> rode = VehiclesOf(played, who.front(), numbers);
  // What Discard gives back (AnswerTake): the film before the take's one step.
  TakeQuestionNow question;
  question.doc = g_doc->serial();
  question.seconds = played.seconds;
  question.playhead_before = g_take_frame;
  question.recorded_actor_before = g_recorded_actor;
  // An actor's take: on its track from where the take began, the actor picked, the playhead there.
  if (const int actor = std::exchange(g_take_actor, 0); actor != 0) {
    // From its place: what came before is the person's character on the way there.
    const WalkPoint at{in.body[0], in.body[1], in.body[2]};
    std::vector<BodySample> taken;
    for (const OtherSample& sample : who.front().way) taken.push_back(sample.body);
    if (in.actor == actor) taken = FromArrival(taken, at, kArrivedWithin);
    // They drove (an actor's take of a drift came back as the actor running the car's line):
    // the take is the vehicle's drive, this actor in it, walking to it first as the person did.
    if (!rode.empty()) {
      std::vector<OtherSample>& way = who.front().way;
      way.erase(way.begin(), way.begin() + static_cast<std::ptrdiff_t>(way.size() - taken.size()));
      const int vehicle = AddRecordedDriveLocked(played, who, rode, &numbers, &question.name, error, actor);
      if (!vehicle) return 0;
      question.asking = true;
      question.step = g_doc->last_step();
      g_take_question = question;
      second_0 = -frames(BeginsAt(played, who.front()));
      g_take_question.second_0 = *second_0;
      g_doc->Select(actor);
      // The camera where the game's stood as the take began, at the actor's place: the drive is in sight, not
      // the place the person's character went back to.
      if (played.has_view && fly::Get().flying) {
        const float angles[3] = {played.view.yaw, played.view.pitch, played.view.roll};
        fly::Place(played.view.position, angles, played.view.fov);
      }
      KeepCast();
      Apply();
      log::Line("take: actor %d drove: the take is vehicle %d's drive", actor, vehicle);
      say_left_out();
      return actor;
    }
    Walk take = TakeOf(taken);
    if (played.movement.file && who.front().track >= 0 && !taken.empty()) {
      take.body.file = film_movement::Keep(played.movement.file);
      take.body.track = who.front().track;
      take.body.from = static_cast<float>(std::max(0.0, taken.front().seconds - played.movement.zero));
    }
    const double from = taken.empty() ? 0.0 : taken.front().seconds;
    const std::vector<int> people = FilmPeopleAimedAt(who.front().gun, actor, &numbers);
    const std::vector<GunSample> gun = taken.empty() ? std::vector<GunSample>() : GunOf(who.front().gun, taken.front().seconds, numbers, who.front().way);
    if (!AddActorTakeLocked(actor, g_take_frame, std::move(take), gun, people, BlastsOf(played, from), &question.name, error)) return 0;
    question.asking = true;
    question.step = g_doc->last_step();
    g_take_question = question;
    second_0 = g_take_frame - frames(from);
    g_take_question.second_0 = *second_0;
    g_doc->Select(actor);
    g_doc->SetPlayhead(g_take_frame);
    // The person's character went back to where it stood, maybe far from the film, and the free camera starts there. The
    // view is the one the take was begun with: through the film's camera, or from where the game's saw the actor's place.
    if (g_take_looked) {
      g_doc->SetLookingThrough(true);
    } else if (played.has_view && fly::Get().flying) {
      const float angles[3] = {played.view.yaw, played.view.pitch, played.view.roll};
      fly::Place(played.view.position, angles, played.view.fov);
    }
    KeepCast();
    Apply();
    say_left_out();
    return actor;
  }
  // The person played: what they drove, or where they went on foot, is the recording, and the film is as
  // long as it (core/recording.h). No camera is made of it.
  const auto add_from = std::chrono::steady_clock::now();
  const int item = !rode.empty() ? AddRecordedDriveLocked(played, who, rode, &numbers, &question.name, error)
                                 : AddRecordedWalkLocked(played, who, &numbers, &question.name, error);
  const double add_ms = ms_since(add_from);
  if (!item) return 0;
  question.asking = true;
  question.step = g_doc->last_step();
  g_take_question = question;
  second_0 = -frames(BeginsAt(played, who.front()));
  g_take_question.second_0 = *second_0;
  if (played.has_view && fly::Get().flying) {
    // The camera stands where the game's stood when the recording began: what was recorded is in sight.
    const float angles[3] = {played.view.yaw, played.view.pitch, played.view.roll};
    fly::Place(played.view.position, angles, played.view.fov);
  }
  const auto cast_from = std::chrono::steady_clock::now();
  KeepCast();
  Apply();
  say_left_out();
  log::Line("take: in the film after %.0f ms (the film's lock %.0f, the take %.0f, the cast %.0f)", ms_since(asked), waited, add_ms,
            ms_since(cast_from));
  return item;
}

}  // namespace

int AddTake(const record::Played& recorded, std::string* error) {
  uint64_t before = 0, recorded_in = 0;
  int recorded_actor = 0;
  {
    FilmLock lock(g_mutex);
    Ensure();
    before = g_doc->last_step();
    recorded_actor = g_recorded_actor;
    recorded_in = g_recorded_in;
  }
  int item = 0;
  char why[kWhyRoom] = "";
  if (RunWork([&] { item = PutTheTakeIn(recorded, error); }, why)) return item;
  bool whole = false;
  RunWork([&] {
    FilmLock lock(g_mutex);
    // It was in the film already, and what came after it has another go at every tick.
    whole = g_doc->last_step() > before && g_take_question.asking && g_take_question.doc == g_doc->serial() && g_take_question.step == g_doc->last_step();
    if (whole) {
      const Item* picked = g_doc->selected();
      item = picked ? picked->id : 1;
      return;
    }
    // The film is as it was before the take. No second try: whose take it was is used up by the first, and the film's older steps
    // are not taken from the person for it.
    while (g_doc->last_step() > before && g_doc->Retract(g_doc->last_step())) {
    }
    g_recorded_actor = recorded_actor;
    g_recorded_in = recorded_in;
    g_doc->SetPlayhead(g_take_frame);   // as Discard has it
    g_take_question = TakeQuestionNow{};
  });
  if (whole) {
    RunWork([&] { log::Line("take: in the film, but not all that comes after it was done: %s", why); });
    return item;
  }
  RunWork([] { TakeDropped(); });
  RunWork([&] {
    *error = why;
    Tell("The recording could not be put into the film: " + std::string(why) + ".", 2);
  });
  return 0;
}

void Monitor(float* x, float* y, float* w, float* h) {
  FilmLock lock(g_mutex);
  *x = g_monitor[0];
  *y = g_monitor[1];
  *w = g_monitor[2];
  *h = g_monitor[3];
}

bool ShowPage(const std::string& name, std::string* error) {
  FilmLock lock(g_mutex);
  for (const auto& page : kPages) {
    if (name != page.second) continue;
    if (!g_ui) {
      *error = "the editor has not been drawn yet";
      return false;
    }
    g_ui->ShowPage(page.first);
    return true;
  }
  *error = "no such page: camera, look, world, light, actor or vehicle";
  return false;
}

std::string PageName() {
  FilmLock lock(g_mutex);
  if (!g_ui) return {};
  for (const auto& page : kPages) {
    if (g_ui->page() == page.first) return page.second;
  }
  return {};
}

bool RunAction(const std::string& id, std::string* error) {
  FilmLock lock(g_mutex);
  if (!g_ui) {
    *error = "the editor has not been drawn yet";
    return false;
  }
  if (!g_ui->HasAction(id)) {
    *error = "no such action: " + id;
    return false;
  }
  if (g_actions.size() >= 16) {
    *error = "the editor has not run the last actions yet";
    return false;
  }
  g_actions.push_back(id);
  return true;
}

std::string LastNotice() {
  FilmLock lock(g_mutex);
  return g_notice;
}

// A still or a video is of the film as it was asked for: nothing is played, stopped or keyed meanwhile. Says which.
static bool TakenByAnExport(std::string* why) {
  if (!StillHolds() && !g_exporting.load()) return false;
  *why = g_exporting.load() ? "a video is being made" : "a still is being taken";
  return true;
}

bool ExportUnderWay(std::string* what) {
  // From its start until it is saved: a still of a playing film holds nothing, and a video's layers are a second pass.
  const bool video = g_exporting.load() || VideoBusy() || g_queue_runs.load();
  if (!video && !g_still_running.load() && !StillHolds()) return false;
  *what = video ? "a video is being made" : "a still is being taken";
  return true;
}

void Tell(const std::string& text, int level) {
  FilmLock lock(g_mutex);
  Say(text, level);
}

bool KeyHere(std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (TakenByAnExport(error)) return false;
  CameraView view;
  if (!g_host.KeyView(&view)) {
    *error = "not flying: a key is what the flown camera sees";
    return false;
  }
  const Item* camera = CameraInUse();
  if (!camera) {
    *error = "the film has no camera";
    return false;
  }
  const int id = camera->id;
  Document& doc = *g_doc;
  // On the playhead; a key already there takes the new view. A playing film plays on.
  const int frame = doc.playhead();
  constexpr char kGesture[] = "flight-key";
  // A key past the end makes the film longer, in the same undo step as the key.
  if (frame >= doc.shot().length) doc.EditShot("Add key", kGesture)->length = frame + 1;
  if (!doc.playing()) doc.SetPlayhead(frame);
  const Item kept = *camera;
  const SubjectPlan plan = kept.subject ? PlanOf(doc.shot(), kept.subject, RigSourceLocked(doc.film().fps)) : SubjectPlan{};
  const CameraView keyed = AnchoredView(kept, view, frame, plan);
  doc.KeyCamera(id, keyed, kGesture);
  doc.EndGesture();
  Apply();
  return true;
}

bool SetRig(const std::string& mode, int subject, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* camera = CameraInUse();
  if (!camera) {
    if (error) *error = "the film has no camera";
    return false;
  }
  CameraRig rig = CameraRig::Own;
  if (!CameraRigFromName(mode, &rig)) {
    if (error) *error = "rig must be own, watch, follow or eyes";
    return false;
  }
  const int target = rig == CameraRig::Own ? 0 : subject;
  if (rig != CameraRig::Own && target <= 0) {
    if (error) *error = "a subject item id is needed";
    return false;
  }
  const PlanSource source = RigSourceLocked(g_doc->film().fps);
  if (!SetCameraRig(g_doc.get(), camera->id, rig, target, source)) {
    // Allow setting to the already-active rig without failing.
    const Item* now = CameraInUse();
    if (!now || now->rig != rig || now->subject != target) {
      if (error) *error = "no such actor or vehicle for the camera rig";
      return false;
    }
  }
  Apply();
  return true;
}

bool UndoHere(std::string* what, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (TakenByAnExport(error)) return false;
  *what = g_doc->UndoLabel();
  if (!g_doc->Undo()) {
    *error = "nothing to undo";
    return false;
  }
  if (g_ui) g_ui->NotifyOf("undo", "Undone: " + *what);
  Apply();
  return true;
}

bool UnkeyLast(std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (TakenByAnExport(error)) return false;
  const Item* camera = CameraInUse();
  if (!camera || camera->keys.empty()) {
    *error = "the camera has no keys";
    return false;
  }
  const int last = camera->keys.back();
  g_doc->Stop();
  g_doc->RemoveKey(camera->id, last);
  g_doc->SetPlayhead(last);   // the next key placed goes where this one was
  Apply();
  return true;
}

bool PlayCinematic(std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (TakenByAnExport(error)) return false;
  if (!g_doc->PlayCinematic()) {
    *error = "no camera has a path to play: place two keys or more";
    return false;
  }
  Apply();
  return true;
}

bool Stop() {
  FilmLock lock(g_mutex);
  std::string ignored;
  if (TakenByAnExport(&ignored)) return false;   // a pause let go of has its people stood on their marks
  if (g_doc) g_doc->Stop();
  return true;
}

bool TogglePlay() {
  FilmLock lock(g_mutex);
  Ensure();
  std::string ignored;
  if (TakenByAnExport(&ignored)) return g_doc->playing();
  g_doc->TogglePlay();
  Apply();
  return g_doc->playing();
}

namespace {

// The knobs a command can name.
struct NamedKnob {
  const char* name;
  Knob knob;
};
constexpr NamedKnob kNamedKnobs[] = {
    {"fov", Knob::CameraFov},           {"roll", Knob::CameraRoll},        {"fly-speed", Knob::FlySpeed},
    {"world-speed", Knob::WorldSpeed},  {"frozen", Knob::WorldFrozen},     {"own-character", Knob::WorldOwnSoldier},
    {"people", Knob::WorldSoldiers},    {"parked", Knob::WorldParked},
    {"dof", Knob::LookDof},             {"dof-focus", Knob::LookDofFocus}, {"dof-blur", Knob::LookDofBlur},
    {"hour", Knob::WorldHour},          {"clock", Knob::WorldClock},       {"weather", Knob::WorldWeather},
    {"wetness", Knob::WorldWetness},
    {"brightness", Knob::LookBrightness}, {"sharpness", Knob::LookSharpness}, {"fade", Knob::LookFade},
    {"exposure", Knob::LookExposureShift}, {"vignette", Knob::LookVignette}, {"vignette-amount", Knob::LookVignetteAmount},
    {"grain", Knob::LookGrain},         {"grain-amount", Knob::LookGrainAmount}, {"grain-size", Knob::LookGrainSize},
    {"grain-saturation", Knob::LookGrainSaturation}, {"grain-hue", Knob::LookGrainHue},
    {"grain-moving", Knob::LookGrainMoving}, {"grain-soft", Knob::LookGrainSoft},
    {"contrast", Knob::LookContrast},
    {"saturation", Knob::LookSaturation},
    {"temperature", Knob::LookTemperature},
    {"shadow-tint", Knob::LookShadowTint}, {"highlight-tint", Knob::LookHighlightTint}, {"matte", Knob::LookMatte},
    {"halation", Knob::LookHalation},   {"chromatic", Knob::LookChromatic},
    {"fisheye", Knob::LookFisheye},     {"flare", Knob::LookFlare},         {"streak", Knob::LookStreak},
    {"lut", Knob::LookLut},
};

}  // namespace

std::vector<KnobNow> Knobs() {
  FilmLock lock(g_mutex);
  std::vector<KnobNow> knobs;
  for (const NamedKnob& named : kNamedKnobs) {
    knobs.push_back({named.name, g_host.Has(named.knob), g_host.Get(named.knob)});
  }
  return knobs;
}

bool SetKnob(const std::string& name, float value, std::string* error) {
  FilmLock lock(g_mutex);
  for (const NamedKnob& named : kNamedKnobs) {
    if (name != named.name) continue;
    if (!g_host.Has(named.knob)) {
      *error = name + " cannot be changed now";
      return false;
    }
    g_host.Set(named.knob, value);
    if (g_doc && (named.knob == Knob::LookDof || named.knob == Knob::LookDofFocus || named.knob == Knob::LookDofBlur)) {
      Shot* shot = g_doc->EditShot("Set depth of field");
      if (named.knob == Knob::LookDof) {
        shot->dof_enabled = g_lens_now.on;
        shot->dof_bypass = !g_lens_now.on;
      } else if (named.knob == Knob::LookDofFocus) {
        shot->focus_metres = g_lens_now.focus;
      } else {
        shot->blur_amount = g_lens_now.blur;
      }
    }
    return true;
  }
  *error = "no such knob: " + name;
  return false;
}

bool SetLookKey(const std::string& channel, int frame, const float* value, std::string* error) {
  LookChannel which = LookChannel::DofFocus;
  if (!LookChannelFromName(channel, &which)) {
    *error = "no such look channel: " + channel;
    return false;
  }
  if (frame < 0) {
    *error = "a frame is 0 or above";
    return false;
  }
  FilmLock lock(g_mutex);
  Ensure();
  Shot* shot = g_doc->EditShot(value ? "Key look" : "Remove look key");
  std::vector<LookKey>* keys = &LookKeysOf(*shot, which);
  if (!value) {
    if (RemoveLookKey(keys, frame)) return true;
    *error = "no key of " + channel + " at that frame";
    return false;
  }
  if (frame >= shot->length) shot->length = frame + 1;
  gta6d::SetLookKey(keys, frame, ClampLookValue(which, *value));
  return true;
}

void TellTheFrames(bool on) { g_frames_told.store(on, std::memory_order_relaxed); }

bool SetStillStep(float seconds) {
  if (seconds != 0 && (!std::isfinite(seconds) || seconds < kStillestStep || seconds > 0.001f)) return false;
  g_still_step.store(seconds, std::memory_order_relaxed);
  return true;
}

float StillStep() { return g_still_step.load(std::memory_order_relaxed); }

bool SetRevealSeconds(float seconds) {
  if (!std::isfinite(seconds) || seconds < 0.0f || seconds > 5.0f) return false;
  g_reveal_seconds.store(seconds, std::memory_order_relaxed);
  return true;
}

float RevealSeconds() { return g_reveal_seconds.load(std::memory_order_relaxed); }

void SetStandsByTheFilm(bool on) { g_stands_by_the_film.store(on, std::memory_order_relaxed); }
bool StandsByTheFilm() { return g_stands_by_the_film.load(std::memory_order_relaxed); }
void SetIdleWorldRuns(bool runs) { g_idle_world_runs.store(runs, std::memory_order_relaxed); }
bool IdleWorldRuns() { return g_idle_world_runs.load(std::memory_order_relaxed); }
bool WorldStoodLast() { return g_world_stood; }
double WorldMs() { return g_world_clock.ms(); }

bool SetSpeed(float speed, std::string* error) {
  if (!(speed > 0.0f) || speed > Document::kFastest) {
    *error = "the speed is a number above 0, 4 at most";
    return false;
  }
  FilmLock lock(g_mutex);
  Ensure();
  g_doc->SetSpeed(speed);
  return true;
}

void SetLookingThrough(bool on) {
  FilmLock lock(g_mutex);
  Ensure();
  g_doc->SetLookingThrough(on);
  Apply();
}

bool GoToPlace(const Place& place, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!travel::Go(place, error)) return false;
  if (g_doc->playing()) g_doc->Stop();
  if (g_doc->looking_through()) g_doc->SetLookingThrough(false);
  return true;
}

State Get() {
  FilmLock lock(g_mutex);
  Ensure();
  State state;
  const Document& doc = *g_doc;
  state.fps = doc.film().fps;
  state.length = doc.shot().length;
  state.playhead = doc.playhead();
  state.time = doc.time();
  state.playing = doc.playing();
  state.paused = doc.paused();
  state.cinematic = doc.cinematic();
  state.speed = doc.speed();
  state.looking_through = doc.looking_through();
  for (const Item& item : doc.shot().items) {
    state.cameras += item.kind == ItemKind::Camera ? 1 : 0;
    state.actors += item.kind == ItemKind::Actor ? 1 : 0;
  }
  state.cast = static_cast<int>(g_leases.size());
  if (const Item* camera = CameraInUse()) {
    state.camera = camera->id;
    state.camera_name = camera->name;
    state.keys = camera->keys;
  }
  state.world_speed = g_world_speed;
  state.frozen_at = doc.frozen() ? doc.frozen_at() : -1.0;
  state.held = g_held.holding();
  state.rays_cast = g_rays_cast.load();
  state.rays_kept = g_rays_kept.load();
  state.rays_late = g_rays_late.load();
  state.rays_guessed = g_rays_guessed.load();
  state.ticks = g_ticks.load();
  state.ticks_skipped = g_ticks_skipped.load();
  state.placed = g_placed.load();
  return state;
}

void Freeze(bool on) {
  FilmLock lock(g_mutex);
  Ensure();
  // As the Tracks' FAF: frozen, the playhead goes to the start (Document::FreezeAtFrame).
  if (on && !g_doc->frozen()) {
    g_doc->FreezeAtFrame();
  } else if (!on) {
    g_doc->LetGoOfFrame();
  }
}

void Pause() {
  FilmLock lock(g_mutex);
  Ensure();
  if (g_doc->playing()) g_doc->TogglePlay();
  Apply();
}

bool SetPlayhead(int frame, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (frame < 0 || frame >= g_doc->shot().length) {
    *error = "the film is " + std::to_string(g_doc->shot().length) + " frames long";
    return false;
  }
  g_doc->Stop();
  g_doc->SetPlayhead(frame);
  Apply();
  return true;
}

bool Play(std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (TakenByAnExport(error)) return false;
  g_doc->Play();
  Apply();
  return true;
}

bool Unkey(int frame, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* camera = CameraInUse();
  if (!camera || !g_doc->RemoveKey(camera->id, frame)) {
    *error = "no key of the camera at frame " + std::to_string(frame);
    return false;
  }
  Apply();
  return true;
}

// The film as it was when `film copy` last wrote it whole: nothing of it is lost if another is opened.
uint64_t g_copied_serial = 0, g_copied_revision = 0;

bool SaveSceneCopy(const std::string& name, std::string* path, std::string* error) {
  const auto folder = ui::FilmsFolder();
  if (folder.empty()) { *error = "No Films folder"; return false; }
  const SavedFilm place = PlaceOf(folder + "\\" + name + ui::kFilmExtension, {folder});
  std::string project;
  if (place.folder < 0 || place.name.empty() || SafeFileName(place.name) != place.name) {
    *error = "Use a name Windows takes for a file, or <project>/<name>";
    return false;
  }
  if (!place.project.empty() && (!ProjectName(place.project, &project, error) || project != place.project)) {
    *error = "Use a project's name Windows takes for a folder";
    return false;
  }
  FilmLock lock(g_mutex);
  Ensure();
  *path = FilmPath(folder, project, place.name);
  if (ui::FileExists(*path)) { *error = "Choose a new scene name"; return false; }
  if (!project.empty() && !FolderExists(folder + "\\" + project) && !MakeProject({folder}, project, error)) return false;
  Film film = g_doc->film();
  film.title = place.name;
  // The copy's LUT lies beside it, as a saved film's does.
  if (const std::string lut = ui::FindLut(g_doc->file_path(), film.look.lut); !lut.empty() && !ui::PutLut(lut, *path, &film.look.lut, error)) return false;
  if (!ui::WriteText(*path, FilmToText(film), error, false)) return false;
  film_movement::Saved(*path, film);
  KeepPreview(*path, g_doc->file_path());
  g_copied_serial = g_doc->serial();
  g_copied_revision = g_doc->revision();
  return true;
}

FilmList SavedScenes(std::string* open) {
  {
    FilmLock lock(g_mutex);
    if (g_doc) *open = g_doc->file_path();
  }
  return ListFilms(ui::FilmsFolders());
}

bool MoveScene(const std::string& name, const std::string& project, std::string* said) {
  std::string error, folder;
  SavedFilm film;
  ScenesAt at;
  at.folders = ui::FilmsFolders();
  if (!FindFilm(ListFilms(at.folders), name, &film, said) || (!project.empty() && !ProjectName(project, &folder, said))) return false;
  static const auto own = std::make_shared<FilmFiles>(&film_movement::Settle);   // until the editor was drawn once
  std::shared_ptr<FilmFiles> files = own;
  {
    FilmLock lock(g_mutex);
    Ensure();
    if (g_ui) files = g_ui->film_files();
    at.open_film = g_doc->file_path();
    at.open_lut = g_doc->film().look.lut;
  }
  const ScenesDone done = MoveScenes(files.get(), at, {film.path}, folder);
  *said = done.said;
  FilmLock lock(g_mutex);
  std::unique_lock<std::mutex> hold;
  const std::vector<FilmChange> changes = files->Take(&hold);
  for (const FilmChange& change : changes) FollowFilm(g_doc.get(), change);
  FilmFilesMoved(changes);
  hold.unlock();
  if (g_ui) g_ui->FilesMoved();
  return done.well;
}

bool SetBokeh(float radius, float highlights, float blades, std::string* error) {
  if (!(radius >= 0 && radius <= 24 && highlights >= 0 && highlights <= 1 &&
        (blades == 0 || (blades >= 3 && blades <= 9 && blades == std::floor(blades))))) {
    *error = "Use radius 0..24, highlights 0..1, blades 0 or 3..9";
    return false;
  }
  FilmLock lock(g_mutex);
  Ensure();
  auto* shot = g_doc->EditShot("Set depth bokeh");
  shot->bokeh_radius = radius;
  shot->bokeh_highlights = highlights;
  shot->bokeh_blades = static_cast<int>(blades);
  if (radius > 0) {
    shot->dof_enabled = true;
    shot->dof_bypass = false;
  }
  return true;
}

bool SetLength(int frames, std::string* error) {
  if (frames > kMostFilmFrames) {
    *error = "a film has " + std::to_string(kMostFilmFrames) + " frames at most";   // core/film_io.h: read back shorter
    return false;
  }
  FilmLock lock(g_mutex);
  Ensure();
  int last = -1;
  for (const Item& item : g_doc->shot().items) {
    if (!item.keys.empty()) last = std::max(last, item.keys.back());
  }
  if (frames < 1 || frames <= last) {
    *error = "the length must be above the last key (frame " + std::to_string(last) + ")";
    return false;
  }
  g_doc->EditShot("Change length")->length = frames;
  g_doc->SetPlayhead(g_doc->playhead());
  Apply();
  return true;
}

bool OpenScene(const std::string& name, std::string* error) {
  SavedFilm film;
  if (!FindFilm(ListFilms(ui::FilmsFolders()), name, &film, error)) return false;
  FilmLock lock(g_mutex);
  Ensure();
  if (!g_ui) { *error = "the editor has not been drawn yet"; return false; }
  if (g_queue_runs.load()) { *error = "the render queue is at work"; return false; }
  if (g_exporting.load() || g_still_running.load()) { *error = "a still or a video is being made"; return false; }
  if (g_taking) { *error = "a take is being recorded"; return false; }   // it goes into the film that is open when it ends
  // Never over work that is not saved: `film copy <name>` keeps it, `film clear` lets it go.
  const bool copied = g_doc->serial() == g_copied_serial && g_doc->revision() == g_copied_revision;
  if (g_doc->dirty() && !copied) { *error = "the open film has changes that are not saved: film copy <name> or film clear first"; return false; }
  if (g_ui->OpenFilmFile(film.path)) return true;
  *error = "the film could not be read";
  return false;
}

void Clear() {
  FilmLock lock(g_mutex);
  if (g_doc) {
    *g_doc = Document(GameFilm());
  } else {
    Ensure();
  }
  g_path = CameraPath();
  g_path_camera = 0;
  g_failed.clear();
  KeepCast();     // the film has no actors: their peds go
  DropSpares();
  Apply(false);
}

std::vector<ui::ActorInfo> Actors() {
  FilmLock lock(g_mutex);
  Ensure();
  KeepCast();
  return ActorsLocked();
}

// A scene by its hash ("0x..."), its path, or words all found in its name; 0 for none.
const Scene* FindScene(const std::string& words) {
  auto lower = [](std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
  };
  const std::string wanted = lower(words);
  for (const Scene& one : scenes::All()) {
    char hash[16];
    std::snprintf(hash, sizeof(hash), "0x%08x", one.hash);
    if (wanted == hash || wanted == lower(one.path)) return &one;
  }
  for (const Scene& one : scenes::All()) {
    const std::string name = lower(one.name);
    bool all = !wanted.empty();
    size_t at = 0;
    while (all && at < wanted.size()) {
      size_t end = wanted.find(' ', at);
      if (end == std::string::npos) end = wanted.size();
      if (end > at && name.find(wanted.substr(at, end - at)) == std::string::npos) all = false;
      at = end + 1;
    }
    if (all) return &one;
  }
  return nullptr;
}

// A weapon move named by its path or its title ("Scenes/Weapon/Low Ready", "low ready"); None for other words.
WeaponMove WeaponMoveNamed(const std::string& words) {
  const auto lower = [](std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
  };
  const std::string wanted = lower(words);
  for (const WeaponMoveInfo& info : WeaponMoves()) {
    if (wanted == lower(info.title) || wanted == lower(WeaponMovePath(info.move))) return info.move;
  }
  return WeaponMove::None;
}

bool PlayScene(int item, const std::string& words, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const auto lease = g_leases.find(item);
  if (lease == g_leases.end()) {
    *error = "the film has no actor " + std::to_string(item) + " with a ped in the game";
    return false;
  }
  if (words == "off") {
    g_host.StageStop(lease->second.actor);
    return true;
  }
  const WeaponMove move = WeaponMoveNamed(words);
  if (move != WeaponMove::None || performances::Find(words)) {
    g_host.StagePlayClip(lease->second.actor, move == WeaponMove::None ? words : WeaponMovePath(move));
    return true;
  }
  const Scene* scene = FindScene(words);
  if (!scene) {
    *error = "no scene of that name";
    return false;
  }
  lease->second.perf_hand.clear();
  lease->second.scene_hand = scene->hash;
  lease->second.scene_told = 0;   // asked for again starts it again
  return true;
}

// A scene as a clip on an actor's track, as the animation browser puts one there (one undo step).
bool AddSceneClip(int item, int start, int frames, const std::string& words, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!ActorItem(item)) {
    *error = "the film has no actor " + std::to_string(item);
    return false;
  }
  const WeaponMove move = WeaponMoveNamed(words);
  // A performance by its path ("Performances/On a car/Sit on the hood (Man)").
  const GamePerformance* performance = move == WeaponMove::None ? performances::Find(words) : nullptr;
  const Scene* scene = move == WeaponMove::None && !performance ? FindScene(words) : nullptr;
  if (!scene && !performance && move == WeaponMove::None) {
    *error = "no scene or performance of that name";
    return false;
  }
  if (start < 0 || frames < 1) {
    *error = "a clip begins at a frame of the film and lasts a frame or more";
    return false;
  }
  if (Item* edit = g_doc->EditItem(item, "Add clip")) {
    Clip clip;
    clip.start = start;
    clip.length = frames;
    clip.label = performance ? performance->path : scene ? scene->path : WeaponMovePath(move);
    clip.upper_body = GesturesGoOver(*edit) && PlaysOver(clip.label);
    edit->clips.push_back(clip);
    std::sort(edit->clips.begin(), edit->clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
  }
  return true;
}

bool RemoveSceneClip(int item, int start, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* actor = ActorItem(item);
  if (!actor) {
    *error = "the film has no actor " + std::to_string(item);
    return false;
  }
  const auto removable = [&](const Clip& clip) {
    return clip.start == start && (IsScenePath(clip.label) || IsPerformancePath(clip.label));
  };
  bool found = false;
  for (const Clip& clip : actor->clips) found = found || removable(clip);
  if (!found) {
    *error = "no scene or performance clip of that actor begins at frame " + std::to_string(start);
    return false;
  }
  if (Item* edit = g_doc->EditItem(item, "Remove clip")) {
    edit->clips.erase(std::remove_if(edit->clips.begin(), edit->clips.end(), removable), edit->clips.end());
  }
  return true;
}

bool SetSceneEase(int item, int start, bool way_in, bool on, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* actor = ActorItem(item);
  if (!actor) {
    *error = "the film has no actor " + std::to_string(item);
    return false;
  }
  bool found = false;
  for (const Clip& clip : actor->clips) found = found || (clip.start == start && IsScenePath(clip.label));
  if (!found) {
    *error = "no scene clip of that actor begins at frame " + std::to_string(start);
    return false;
  }
  if (Item* edit = g_doc->EditItem(item, on ? (way_in ? "Ease scene in" : "Ease scene out") : (way_in ? "Cut scene in" : "Cut scene out"))) {
    for (Clip& clip : edit->clips) {
      if (clip.start == start && IsScenePath(clip.label)) (way_in ? clip.ease_in : clip.ease_out) = on;
    }
  }
  return true;
}

bool PlayAct(int first, int second, const std::string& id, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  return StartActLocked(first, second, id, error);
}

bool StopAct(int item, std::string* error) {
  FilmLock lock(g_mutex);
  const auto lease = g_leases.find(item);
  if (lease == g_leases.end() || lease->second.act.empty()) {
    *error = "actor " + std::to_string(item) + " is in no act";
    return false;
  }
  StopActLocked(item);
  return true;
}

std::vector<SceneNow> SceneStates() {
  FilmLock lock(g_mutex);
  std::vector<SceneNow> out;
  for (const auto& [item, lease] : g_leases) {
    SceneNow now;
    now.item = item;
    now.scene = lease.scene_told;
    now.name = scenes::NameOf(lease.scene_told ? lease.scene_told : lease.scene_refused);
    now.plays = lease.scene_told != 0 && lease.scene_start.settled && !lease.scene_start.failed;
    now.way = !now.plays ? "" : lease.scene_start.way == SceneWay::AtSeat ? "seat" : "place";
    now.refused = lease.scene_refused != 0;
    now.act = lease.act;
    now.act_with = lease.act.empty() ? 0 : lease.act_partner;
    now.act_told = lease.act_told;
    now.held = lease.scene_held;
    now.tells = lease.scene_start.tells;
    now.since_tell_ms = lease.scene_told ? g_world_clock.ms() - static_cast<double>(lease.scene_start.told_ms) : 0;
    out.push_back(std::move(now));
  }
  return out;
}

int AddActor(const std::string& model, const float place[3], float degrees, std::string* error) {
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(place[i])) {
      *error = "the place is not a place";
      return 0;
    }
  }
  if (model.empty() || !std::isfinite(degrees)) {
    *error = "which model, and facing where?";
    return 0;
  }
  cast_list::Kind kind;
  cast_list::FindModel(model, &kind);   // a model the list lacks is tried all the same
  FilmLock lock(g_mutex);
  Ensure();
  Document& doc = *g_doc;
  constexpr char kGesture[] = "add-actor";
  const int id = doc.AddItem(ItemKind::Actor, FreeActorName(doc.shot()), kGesture, false);
  if (Item* item = doc.EditItem(id, "Add actor", kGesture)) {
    item->kit = kind.model;
    item->detail = kind.name;
    for (int i = 0; i < 3; ++i) item->position[i] = place[i];
    item->marked = true;
    item->heading = degrees;
    item->faced = true;
  }
  doc.EndGesture();
  KeepCast();
  return id;
}

bool MoveActor(int item, const float place[3], const float* degrees, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!ActorItem(item)) {
    *error = "the film has no actor " + std::to_string(item);
    return false;
  }
  if (Item* edit = g_doc->EditItem(item, "Move actor")) {
    for (int i = 0; i < 3; ++i) edit->position[i] = place[i];
    edit->marked = true;
    if (degrees) {
      edit->heading = *degrees;
      edit->faced = true;
    }
  }
  KeepCast();
  return true;
}

bool SetAimTarget(int item, int target, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!ActorItem(item)) {
    *error = "the film has no actor " + std::to_string(item);
    return false;
  }
  if (target != 0) {
    const Item* whom = nullptr;
    for (const Item& one : g_doc->shot().items) {
      if (one.id == target) whom = &one;
    }
    if (!whom || target == item || (whom->kind != ItemKind::Actor && whom->kind != ItemKind::Vehicle && whom->kind != ItemKind::Camera)) {
      *error = "an actor aims at another actor, a vehicle or a camera of its shot";
      return false;
    }
  }
  if (Item* edit = g_doc->EditItem(item, "Aim at")) {
    edit->aim_target = target;
    edit->aim_has_point = false;
  }
  KeepCast();
  return true;
}

bool SetHidden(int item, bool hidden, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  bool found = false;
  for (const Item& one : g_doc->shot().items) found = found || one.id == item;
  if (!found) {
    *error = "the film has no item " + std::to_string(item);
    return false;
  }
  if (Item* edit = g_doc->EditItem(item, hidden ? "Hide" : "Show")) edit->hidden = hidden;
  KeepCast();
  return true;
}

bool AddWalk(int item, const Walk& walk, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* actor = ActorItem(item);
  if (!actor || !actor->marked) {
    *error = "the film has no actor " + std::to_string(item) + " on a mark";
    return false;
  }
  if (walk.points.empty()) {
    *error = "a walk needs a point";
    return false;
  }
  const int fps = std::max(1, g_doc->film().fps);
  std::vector<Walk> walks = actor->walks;
  const WalkRestart restart = RestartNow(*actor);
  PlaceWalk(&walks, walk, MarkOf(*actor), MarkHeading(*actor), fps, MeasuredGaits(), &restart);
  constexpr char kGesture[] = "add-walk";
  CarryBlasts(g_doc.get(), item, actor->walks, walks, "Draw walk", kGesture);
  if (Item* edit = g_doc->EditItem(item, "Draw walk", kGesture)) {
    CarryGun(&edit->gun, edit->walks, walks, fps, edit);
    edit->walks = std::move(walks);
  }
  // The shot is at least as long as its walks.
  const WalkRestart now = RestartNow(*ActorItem(item));
  const int end = WalksEnd(WalkBlocksOf(*ActorItem(item), fps, MeasuredGaits(), &now));
  if (end > g_doc->shot().length) g_doc->EditShot("Draw walk", kGesture)->length = end;
  g_doc->EndGesture();
  KeepCast();
  return true;
}

bool ClearWalks(int item, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* actor = ActorItem(item);
  if (!actor) {
    *error = "the film has no actor " + std::to_string(item);
    return false;
  }
  constexpr char kGesture[] = "clear-walks";
  CarryBlasts(g_doc.get(), item, actor->walks, {}, "Remove walk", kGesture);
  if (Item* edit = g_doc->EditItem(item, "Remove walk", kGesture)) {
    CarryGun(&edit->gun, edit->walks, {}, std::max(1, g_doc->film().fps), edit);
    edit->walks.clear();
  }
  g_doc->EndGesture();
  KeepCast();
  return true;
}

int AddVehicle(const std::string& model, const float place[3], float degrees, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const VehicleKind* kind = nullptr;
  for (const VehicleKind& known : vehicles::Kinds()) {
    std::string name;
    uint32_t preset = 0;
    if (!CityVehicle(known.path, &name, &preset) || preset != 0 || name != model) continue;
    kind = &known;
    break;
  }
  if (!kind) {
    *error = "no such vehicle in the director's list: " + model;
    return 0;
  }
  std::vector<std::string> taken;
  for (const Item& item : g_doc->shot().items) {
    if (item.kind == ItemKind::Vehicle) taken.push_back(item.name);
  }
  const int id = g_doc->AddItem(ItemKind::Vehicle, NewVehicleName(taken, kind->title), "command-vehicle", false);
  if (Item* item = g_doc->EditItem(id, "Add vehicle", "command-vehicle")) {
    item->kit = kind->path;
    item->detail = kind->version;
    for (int i = 0; i < 3; ++i) item->position[i] = place[i];
    item->heading = degrees;
  }
  g_doc->EndGesture();
  return id;
}

std::vector<FilmVehicle> FilmVehicles() {
  FilmLock lock(g_mutex);
  std::vector<FilmVehicle> out;
  if (!g_doc) return out;
  const int fps = std::max(1, g_doc->film().fps);
  for (const Item& item : g_doc->shot().items) {
    if (item.kind != ItemKind::Vehicle) continue;
    FilmVehicle vehicle;
    vehicle.item = item.id;
    vehicle.name = item.name;
    const auto parked = g_parked.find(item.id);
    if (parked != g_parked.end()) {
      vehicle.vehicle = parked->second.vehicle;
      vehicle.wrecked = parked->second.wrecked;
    }
    for (int i = 0; i < 3; ++i) vehicle.position[i] = item.position[i];
    vehicle.heading = item.heading;
    for (const VehicleCue& cue : item.cues) vehicle.explodes.push_back(cue.frame);
    const std::vector<DriveBlock> blocks = DriveBlocks(item, fps);
    // DriveBlocks are in the order of their starts; the drives are found again by their start.
    for (const DriveBlock& block : blocks) {
      FilmDrive drive;
      drive.start = block.start;
      drive.frames = block.frames;
      drive.metres = block.metres;
      for (const Drive& drawn : item.drives) {
        if (drawn.start != block.start) continue;
        drive.name = drawn.name;
        drive.take = !drawn.take.empty();
        break;
      }
      vehicle.drives.push_back(drive);
    }
    out.push_back(vehicle);
  }
  return out;
}

bool EditGun(int item, const std::string& what, int frame, int until, int target, uint32_t weapon, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!ActorItem(item)) {
    *error = "no actor " + std::to_string(item) + " in the film";
    return false;
  }
  if ((target != 0 && !ActorItem(target)) || frame < 0) {
    *error = target != 0 && !ActorItem(target) ? "no actor " + std::to_string(target) + " in the film" : "a frame is 0 or more";
    return false;
  }
  Item* edit = g_doc->EditItem(item, "Edit a gun");
  if (what == "off") {
    edit->gun = Gunplay{};
  } else if (what == "held") {
    auto& held = edit->gun.held;
    held.erase(std::remove_if(held.begin(), held.end(), [&](const GunHeld& one) { return one.frame == frame; }), held.end());
    held.push_back({frame, weapon});
    std::sort(held.begin(), held.end(), [](const GunHeld& a, const GunHeld& b) { return a.frame < b.frame; });
  } else if (what == "aim") {
    GunAim aim;
    aim.from = frame;
    aim.until = std::max(frame, until);
    aim.target = target;
    auto& aims = edit->gun.aims;
    aims.erase(std::remove_if(aims.begin(), aims.end(), [&](const GunAim& one) { return one.from <= aim.until && one.until >= aim.from; }),
               aims.end());
    aims.push_back(aim);
    std::sort(aims.begin(), aims.end(), [](const GunAim& a, const GunAim& b) { return a.from < b.from; });
  } else if (what == "shot") {
    GunShot shot;
    shot.frame = frame;
    shot.target = target;
    edit->gun.shots.push_back(shot);
    std::stable_sort(edit->gun.shots.begin(), edit->gun.shots.end(), [](const GunShot& a, const GunShot& b) { return a.frame < b.frame; });
  } else if (what == "dies") {
    edit->dies_at = frame;
    edit->killed_by = target;
  } else if (what == "lives") {
    edit->dies_at = -1;
    edit->killed_by = 0;
  } else {
    g_doc->EndGesture();
    *error = "held, aim, shot, dies, lives or off";
    return false;
  }
  g_doc->EndGesture();
  return true;
}

bool AddVehicleCue(int item, int frame, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!VehicleItem(item)) {
    *error = "no vehicle " + std::to_string(item) + " in the film";
    return false;
  }
  if (frame < 0) {
    *error = "a frame is 0 or more";
    return false;
  }
  Item* edit = g_doc->EditItem(item, "Add an explosion");
  edit->cues.push_back(VehicleCue{frame, VehicleCueKind::Explode});
  SettleVehicleCues(&edit->cues);
  g_doc->EndGesture();
  return true;
}

bool SwitchVehicle(int item, const std::vector<std::string>& words, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* found = VehicleItem(item);
  if (!found) {
    *error = "no vehicle " + std::to_string(item) + " in the film";
    return false;
  }
  VehicleSwitches switches = found->vehicle_switches;
  if (!SwitchByWords(words, &switches, error, HasRecordedDoors(found->drives))) return false;
  if (switches == found->vehicle_switches) return true;
  if (Item* edit = g_doc->EditItem(item, "Vehicle switches")) edit->vehicle_switches = switches;
  g_doc->EndGesture();
  return true;
}

bool RefreshVehicle(int item, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!VehicleItem(item)) {
    *error = "no vehicle " + std::to_string(item) + " in the film";
    return false;
  }
  ++g_vehicle_takes[item];
  return true;
}

VehicleShopPtr ShopFor(int item, std::vector<VehiclePart>* look) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* found = VehicleItem(item);
  if (!found) return nullptr;
  if (look) *look = found->parts;
  return ShopOfLocked(item);
}

bool CustomiseVehicle(int item, uint32_t slot, uint32_t part, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* found = VehicleItem(item);
  if (!found) {
    *error = "no vehicle " + std::to_string(item) + " in the film";
    return false;
  }
  if (found->parts.empty()) {
    *error = "its look has not been read from the game yet";
    return false;
  }
  const LookSlot* one = FindLookSlot(slot);
  if (!one) {
    *error = "not a slot of a vehicle's look";
    return false;
  }
  if (PartIn(found->parts, slot) == part) return true;
  if (Item* edit = g_doc->EditItem(item, std::string("Customise ") + one->name)) edit->parts = WithChosenPart(edit->parts, slot, part);
  g_doc->EndGesture();
  return true;
}

bool RemoveVehicleCue(int item, int frame, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* found = VehicleItem(item);
  if (!found) {
    *error = "no vehicle " + std::to_string(item) + " in the film";
    return false;
  }
  const bool has = std::any_of(found->cues.begin(), found->cues.end(), [&](const VehicleCue& cue) { return cue.frame == frame; });
  if (!has) {
    *error = "that vehicle has no cue at frame " + std::to_string(frame);
    return false;
  }
  Item* edit = g_doc->EditItem(item, "Remove an explosion");
  edit->cues.erase(std::remove_if(edit->cues.begin(), edit->cues.end(), [&](const VehicleCue& cue) { return cue.frame == frame; }),
                   edit->cues.end());
  g_doc->EndGesture();
  return true;
}

bool AddDrive(int item, const Drive& asked, int rolling, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* vehicle = VehicleItem(item);
  if (!vehicle) {
    *error = "the film has no vehicle " + std::to_string(item);
    return false;
  }
  if (asked.points.empty()) {
    *error = "a drive needs a point";
    return false;
  }
  if (!DrivenKind(vehicle->kit)) {
    *error = "this vehicle has no drives";
    return false;
  }
  Drive drive = asked;
  const Drive own = NewDrive(DriveTimingOf(vehicle->kit));
  drive.rolling_start = rolling < 0 ? own.rolling_start : (rolling & 1) != 0;
  drive.rolling_end = rolling < 0 ? own.rolling_end : (rolling & 2) != 0;
  const int fps = std::max(1, g_doc->film().fps);
  Item changed = *vehicle;
  PlaceDrive(&changed, drive, fps);
  if (Item* edit = g_doc->EditItem(item, "Draw drive")) edit->drives = changed.drives;
  // The shot is at least as long as its drives.
  const int end = DrivesEnd(DriveBlocks(*VehicleItem(item), fps));
  if (end > g_doc->shot().length) g_doc->EditShot("Draw drive")->length = end;
  return true;
}

bool SeatActorBy(int actor, int vehicle, int seat, int from, int until, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!ActorItem(actor)) {
    *error = "the film has no actor " + std::to_string(actor);
    return false;
  }
  if (vehicle != 0 && !VehicleItem(vehicle)) {
    *error = "the film has no vehicle " + std::to_string(vehicle);
    return false;
  }
  if (seat < 0 || seat >= kMostSeats) {
    *error = "a seat is 0 (the driver's) to " + std::to_string(kMostSeats - 1);
    return false;
  }
  if (vehicle != 0 && until >= 0 && until <= from) {
    *error = "it gets out after it gets in: until must be after from";
    return false;
  }
  // The seat and its time in one: whoever has it at another time keeps it.
  const bool seated = vehicle == 0 ? SeatActor(g_doc.get(), actor, 0, 0) : SeatActorDuring(g_doc.get(), actor, vehicle, seat, from, until);
  if (!seated) {
    *error = vehicle == 0 ? "it is on foot already" : "it has that seat from that frame already";
    return false;
  }
  return true;
}

bool PoseBy(int actor, const std::string& what, const std::string& joint, const float* numbers, int count, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* item = ActorItem(actor);
  if (!item) {
    *error = "the film has no actor " + std::to_string(actor);
    return false;
  }
  const int frame = g_doc->playhead();
  bool changed = false;
  if (what == "turn") {
    // A joint's own turn in degrees, and for the hips the way they are moved; the move it has stays without one.
    JointTurn turn;
    turn.joint = joint;
    if (const PoseTrack* track = TrackOf(*item, joint)) PoseAt(*track, frame, turn.turn, turn.move);
    std::copy(numbers, numbers + 3, turn.turn);
    if (count == 6) std::copy(numbers + 3, numbers + 6, turn.move);
    changed = TurnJoints(g_doc.get(), actor, frame, {turn});
  } else if (what == "drag") {
    const auto seen = g_seen_joints.find(actor);
    if (seen == g_seen_joints.end() || !seen->second.there) {
      g_seen_joints[actor].asked = GetTickCount();
      *error = "its joints are being read: ask again in a moment";
      return false;
    }
    seen->second.asked = GetTickCount();
    const std::vector<JointTurn> turns = DragJoint(seen->second.body, item->pose, frame, PoseJointOf(joint), numbers);
    if (turns.empty()) {
      *error = "that joint cannot be taken there";
      return false;
    }
    changed = TurnJoints(g_doc.get(), actor, frame, turns);
  } else if (what == "key") {
    changed = KeyPose(g_doc.get(), actor, frame);
  } else if (what == "unkey") {
    changed = RemovePoseKeysAt(g_doc.get(), actor, frame);
  } else if (what == "mirror") {
    changed = MirrorPose(g_doc.get(), actor, frame);
  } else if (what == "off") {
    changed = ClearPose(g_doc.get(), actor, joint);
  }
  if (!changed) *error = "nothing to change";
  return changed;
}

bool JointsBy(int actor, PosedBody* body, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  SeenJoints& seen = g_seen_joints[actor];
  seen.asked = GetTickCount();
  if (!seen.there) {
    *error = "its joints are being read: ask again in a moment";
    return false;
  }
  *body = seen.body;
  return true;
}

bool FitBy(int actor, const std::string& limb, uint64_t* fit, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* item = ActorItem(actor);
  if (!item) {
    *error = "the film has no actor " + std::to_string(actor);
    return false;
  }
  std::string name;
  for (char c : limb) name += static_cast<char>(name.empty() ? std::toupper(static_cast<unsigned char>(c)) : std::tolower(static_cast<unsigned char>(c)));
  if (!name.empty() && !IsLimb(name)) {
    *error = "no limb is called \"" + limb + "\": right shin, left hand, body, as `limbs` names them";
    return false;
  }
  *fit = BeginFit(actor, name, 0);
  return true;
}

bool FitAnswer(uint64_t fit, std::string* said, bool* good) {
  FilmLock lock(g_mutex);
  if (g_fit_said.id == fit) {
    *said = g_fit_said.text;
    *good = g_fit_said.good;
    return true;
  }
  if (g_fit && g_fit->id == fit) return false;
  *said = "another fit was asked for meanwhile";
  *good = false;
  return true;
}

std::vector<int> ActorsInShot() {
  FilmLock lock(g_mutex);
  Ensure();
  std::vector<int> actors;
  for (const Item& item : g_doc->shot().items) {
    if (item.kind == ItemKind::Actor) actors.push_back(item.id);
  }
  return actors;
}

bool LimbsBy(int actor_item, std::vector<LimbSeen>* seen, std::string* unseen, std::string* error) {
  uint64_t ped = 0;
  {
    FilmLock lock(g_mutex);
    Ensure();
    const Item* item = ActorItem(actor_item);
    const auto lease = g_leases.find(actor_item);
    if (!item || lease == g_leases.end()) {
      *error = "the film has no actor " + std::to_string(actor_item) + " in the game";
      return false;
    }
    if (*error = WhyNoFit(*item, lease->second); !error->empty()) return false;
    ped = lease->second.actor;
  }
  PosedBody body;
  FitLines lines;
  std::vector<LimbIn> limbs;
  bool there = false, done = false;
  float free = 2;   // metres under the hips without a thing
  while (!done) {
    const auto look = [&] {
      actors::Actor actor;
      if (!there) there = actors::Find(ped, &actor) && actor.there && poser::Stand(actor.ped, &body);
      done = !there || lines.Turn([&](const RayFn& ray) {
        limbs = LimbsThrough(body, ray);
        const float* hips = body.joints.front().at;
        for (const auto& [x, z] : {std::pair{0.0f, 0.0f}, {0.2f, 0.0f}, {-0.2f, 0.0f}, {0.0f, 0.2f}, {0.0f, -0.2f}}) {
          const float from[3] = {hips[0] + x, hips[1], hips[2] + z}, to[3] = {from[0], from[1] - 1.2f, from[2]};
          const RayHit under = ray(from, to);
          if (under.hit && x == 0 && z == 0) free = hips[1] - under.point[1];
        }
      });
    };
    if (!script_tick::Run(look, 3000, error)) return false;
  }
  if (!there) {
    *error = "the game has no body of it yet";
    return false;
  }
  std::vector<std::string> into(limbs.size());
  // The game's scripts do not wait for the film's lock longer than a tick does.
  bool named = false;
  const auto name = [&] {
    const std::unique_lock<std::mutex> lock = LockWithin(g_mutex, kFilmLockWait);
    if (!lock.owns_lock()) return;
    named = true;
    for (size_t i = 0; g_doc && i < limbs.size(); ++i) into[i] = ThingName(limbs[i], lines.met);
    if (g_doc) *unseen = PropWithoutCollision(body, lines.met, 0, free);
  };
  for (int tries = 0; !named; ++tries) {
    if (tries == 200) {
      *error = "the film is in use: ask again in a moment";
      return false;
    }
    if (!script_tick::Run(name, 3000, error)) return false;
  }
  for (size_t i = 0; i < limbs.size(); ++i) {
    LimbSeen one;
    one.limb = limbs[i].name;
    one.into = into[i];
    one.depth = limbs[i].depth;
    std::copy(limbs[i].at, limbs[i].at + 3, one.at);
    seen->push_back(std::move(one));
  }
  return true;
}

bool HoldBy(int actor, bool left, const std::string& key, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!ActorItem(actor)) {
    *error = "the film has no actor " + std::to_string(actor);
    return false;
  }
  if (!key.empty() && !FindHandProp(key)) {
    *error = "no prop \"" + key + "\": one of";
    for (const HandProp& prop : HandProps()) *error += std::string(" ") + prop.key;
    return false;
  }
  if (const std::string weapon = key.empty() ? std::string() : WeaponInHand(*ActorItem(actor), left); !weapon.empty()) {
    *error = "the " + weapon + " has that hand";
    return false;
  }
  if (!HoldInHand(g_doc.get(), actor, left, key)) {
    *error = "it holds that already";
    return false;
  }
  return true;
}

bool CashBy(int actor, int count, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!ActorItem(actor)) {
    *error = "the film has no actor " + std::to_string(actor);
    return false;
  }
  if (count < 0 || count > kMostFloorCash) {
    *error = "from 0 to " + std::to_string(kMostFloorCash);
    return false;
  }
  if (!CashOnTheFloor(g_doc.get(), actor, count)) {
    *error = "that much lies there already";
    return false;
  }
  return true;
}

void TryFit(const std::string& key, bool left, const std::string& bone, const float offset[3], const float rotation[3]) {
  FilmLock lock(g_mutex);
  const std::string name = key + (left ? "/left" : "/right");
  if (bone.empty()) {
    g_tried_fits.erase(name);
    return;
  }
  TriedFit& fit = g_tried_fits[name];
  fit.bone = bone;
  for (int i = 0; i < 3; ++i) {
    fit.offset[i] = offset[i];
    fit.rotation[i] = rotation[i];
  }
}

bool PerchActorBy(int actor, int vehicle, const std::string& spot, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!ActorItem(actor)) {
    *error = "the film has no actor " + std::to_string(actor);
    return false;
  }
  if (vehicle != 0 && !VehicleItem(vehicle)) {
    *error = "the film has no vehicle " + std::to_string(vehicle);
    return false;
  }
  if (vehicle != 0 && !FindPerch(spot)) {
    *error = "no spot \"" + spot + "\": one of";
    for (const PerchKind& kind : PerchKinds()) *error += std::string(" ") + kind.key;
    return false;
  }
  if (!PerchActor(g_doc.get(), actor, vehicle, spot)) {
    *error = vehicle == 0 ? "it is on no vehicle" : "it is on that spot already";
    return false;
  }
  return true;
}

bool UnderBy(int actor, const std::string& path, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!ActorItem(actor)) {
    *error = "the film has no actor " + std::to_string(actor);
    return false;
  }
  if (!path.empty() && !performances::Find(path)) {
    *error = "no performance \"" + path + "\"";
    return false;
  }
  if (!PutUnderneath(g_doc.get(), actor, path)) {
    *error = path.empty() ? "nothing is under its track" : "it is under its track already";
    return false;
  }
  return true;
}

bool ClipOverBy(int actor, int start, bool upper_body, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* item = ActorItem(actor);
  const auto starts = [&](const Clip& clip) { return clip.start == start; };
  if (!item || std::none_of(item->clips.begin(), item->clips.end(), starts)) {
    *error = "no clip of that actor begins at frame " + std::to_string(start);
    return false;
  }
  if (Item* edit = g_doc->EditItem(actor, upper_body ? "Layer performance on upper body" : "Play performance full body")) {
    std::find_if(edit->clips.begin(), edit->clips.end(), starts)->upper_body = upper_body;
  }
  return true;
}

std::string PerchState(int vehicle) {
  FilmLock lock(g_mutex);
  Ensure();
  const auto found = g_perch_shapes.find(vehicle);
  if (found == g_perch_shapes.end()) {
    g_perch_shapes[vehicle].asked = GetTickCount();
    return "{\"known\":false,\"note\":\"asked: its shape is read on the next ticks\"}";
  }
  PerchShape& keep = found->second;
  keep.asked = GetTickCount();
  const VehicleShape& shape = keep.shape;
  char line[512];
  std::snprintf(line, sizeof(line),
                "{\"known\":%s,\"front\":%.3f,\"back\":%.3f,\"side\":%.3f,\"hood\":%.3f,\"trunk\":%.3f,\"roof\":%.3f,"
                "\"roof_along\":%.3f,\"roof_length\":%.3f,\"roof_side\":%.3f,\"origin_up\":%.3f,\"heading\":%.4f,\"spots\":[",
                shape.known ? "true" : "false", shape.front, shape.back, shape.side, shape.hood, shape.trunk, shape.roof, shape.roof_along,
                shape.roof_length, shape.roof_side, shape.origin_up, keep.heading);
  std::string out = line;
  bool first = true;
  for (const PerchKind& kind : PerchKinds()) {
    if (!shape.known || !PerchFits(kind, shape)) continue;
    const PerchPlace place = PlaceOn(kind, shape, actors::kMiddleOverFeet);
    float marker[3] = {}, world[3] = {};
    PerchMarker(kind, shape, marker);
    PerchToWorld(marker, keep.ground, keep.heading, world);
    std::snprintf(line, sizeof(line),
                  "%s{\"key\":\"%s\",\"at\":[%.3f,%.3f,%.3f,%.3f],\"marker\":[%.3f,%.3f,%.3f]}", first ? "" : ",", kind.key,
                  place.across, place.along, place.up, place.turn, world[0], world[1], world[2]);
    out += line;
    first = false;
  }
  out += "]}";
  return out;
}

bool RideAgainBy(int actor, int vehicle, int seat, int from, int until, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* who = ActorItem(actor);
  if (!who) {
    *error = "the film has no actor " + std::to_string(actor);
    return false;
  }
  if (!VehicleItem(vehicle)) {
    *error = "the film has no vehicle " + std::to_string(vehicle);
    return false;
  }
  if (!RideAgain(g_doc.get(), actor, vehicle, seat, from, until)) {
    const std::vector<Ride> rides = RidesOf(*who);
    *error = rides.empty() ? "it rides in nothing yet: film seat first"
             : rides.back().until < 0 ? "its last ride goes to the film's end: give it an until first"
             : rides.back().until > from ? "it is still in its last ride then: from must be at or after " + std::to_string(rides.back().until)
                                         : "no such seat, or until is not after from";
    return false;
  }
  return true;
}

void AimsFight(bool on) { g_aims_fight.store(on, std::memory_order_relaxed); }

std::vector<FilmGun> FilmGuns() {
  FilmLock lock(g_mutex);
  std::vector<FilmGun> out;
  if (!g_doc) return out;
  for (const Item& item : g_doc->shot().items) {
    if (item.kind != ItemKind::Actor || (item.gun.empty() && item.dies_at < 0)) continue;
    FilmGun gun;
    gun.actor = item.id;
    gun.aims = static_cast<int>(item.gun.aims.size());
    gun.shots = static_cast<int>(item.gun.shots.size());
    gun.holds = HeldAt(item.gun, g_doc->scene_time(), nullptr);
    gun.dies_at = item.dies_at;
    gun.killed_by = item.killed_by;
    const auto lease = g_leases.find(item.id);
    if (lease != g_leases.end()) {
      gun.fighting = lease->second.aim.by == AimBy::Fight;
      gun.aiming = lease->second.aim.by == AimBy::Hold;
      gun.dead = lease->second.dead;
      if (gun.dead) gun.fall = !lease->second.falls ? "game" : lease->second.real.kept ? "kept" : "recorded";
    }
    out.push_back(gun);
  }
  return out;
}

std::vector<FilmRide> FilmRides() {
  FilmLock lock(g_mutex);
  std::vector<FilmRide> out;
  if (!g_doc) return out;
  const int frame = g_doc->scene_frame();
  for (const Item& item : g_doc->shot().items) {
    if (item.kind != ItemKind::Actor || !VehicleRidden(g_doc->shot(), item)) continue;
    Ride ride_now;
    const bool has_now = RideNear(g_doc->shot(), item, frame, &ride_now);
    for (const Ride& one : RidesOf(item)) {
      FilmRide ride;
      ride.actor = item.id;
      ride.vehicle = one.vehicle;
      ride.seat = one.seat;
      ride.from = one.from;
      ride.until = one.until;
      ride.state = "on foot";
      const bool now = has_now && one.from == ride_now.from;   // the ride the lease is about (KeepSeats)
      if (!now) ride.state = frame < one.from ? "later" : "over";
      const auto lease = now ? g_leases.find(item.id) : g_leases.end();
      if (lease != g_leases.end()) {
        switch (lease->second.ride) {
          case Lease::Ride::None: break;
          case Lease::Ride::Waiting: ride.state = "waiting"; break;
          case Lease::Ride::GettingIn: ride.state = "getting in"; break;
          case Lease::Ride::In: ride.state = "in"; break;
          case Lease::Ride::Probing: ride.state = "finding the seats"; break;
          case Lease::Ride::GettingOut: ride.state = "getting out"; break;
        }
        ride.problem = lease->second.seat_problem;
      }
      out.push_back(std::move(ride));
    }
  }
  return out;
}

std::vector<std::pair<std::string, int>> CabinSeatsFound() {
  FilmLock lock(g_mutex);
  return std::vector<std::pair<std::string, int>>(g_cabin_seats.begin(), g_cabin_seats.end());
}

bool ClearDrives(int item, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!VehicleItem(item)) {
    *error = "the film has no vehicle " + std::to_string(item);
    return false;
  }
  if (Item* edit = g_doc->EditItem(item, "Remove drive")) edit->drives.clear();
  return true;
}

bool RemoveVehicle(int item, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!VehicleItem(item)) {
    *error = "the film has no vehicle " + std::to_string(item);
    return false;
  }
  Shot* shot = g_doc->EditShot("Remove vehicle");
  TakeEveryoneOff(shot, item);
  shot->items.erase(std::remove_if(shot->items.begin(), shot->items.end(),
                                   [&](const Item& one) { return one.id == item && one.kind == ItemKind::Vehicle; }),
                    shot->items.end());
  return true;
}

int AddProp(const std::string& model, const float place[3], float degrees, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  std::string kit;
  if (!PropModelFromText(model, &kit, error)) return 0;
  if (PropsIn(g_doc->shot()) >= kMostSceneProps) {
    *error = "a scene holds " + std::to_string(kMostSceneProps) + " props at most";
    return 0;
  }
  const int id = g_doc->AddItem(ItemKind::Prop, FreePropName(g_doc->shot(), PropTitle(kit)), "command-prop", false);
  if (Item* item = g_doc->EditItem(id, "Add prop", "command-prop")) {
    item->kit = kit;
    for (int i = 0; i < 3; ++i) item->position[i] = place[i];
    item->marked = true;
    item->heading = degrees;
    StandNewProp(item);
  }
  g_doc->EndGesture();
  return id;
}

bool ChangeProp(int item, const char* label, const std::function<void(Item*)>& change, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  for (const Item& one : g_doc->shot().items) {
    if (one.id != item || one.kind != ItemKind::Prop) continue;
    if (Item* edit = g_doc->EditItem(item, label)) change(edit);
    return true;
  }
  *error = "the scene has no prop " + std::to_string(item);
  return false;
}

bool RemoveProp(int item, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const auto is_it = [&](const Item& one) { return one.id == item && one.kind == ItemKind::Prop; };
  const std::vector<Item>& items = g_doc->shot().items;
  if (std::none_of(items.begin(), items.end(), is_it)) {
    *error = "the scene has no prop " + std::to_string(item);
    return false;
  }
  Shot* shot = g_doc->EditShot("Remove prop");
  shot->items.erase(std::remove_if(shot->items.begin(), shot->items.end(), is_it), shot->items.end());
  return true;
}

FilmOverlays Overlays() {
  FilmLock lock(g_mutex);
  Ensure();
  FilmOverlays now;
  now.overlays = g_doc->shot().overlays;
  now.frame = g_doc->time();
  now.problem = g_host.OverlayProblem();
  if (now.problem.empty() && fly::Get().flying) now.drawn = OverlayLayersAt(g_doc->shot(), now.frame, std::max(1, g_doc->film().fps), 0).count;
  return now;
}

int AddOverlay(const ReadyOverlay& ready, int first, int frames, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Shot& now = g_doc->shot();
  if (now.overlays.size() >= kMostOverlays) {
    *error = "a scene holds " + std::to_string(kMostOverlays) + " overlays at most";
    return 0;
  }
  if (first < 0) first = g_doc->playhead();
  if (first >= now.length) {
    *error = "the film ends at frame " + std::to_string(now.length);
    return 0;
  }
  Overlay overlay = NewOverlay(now, std::max(1, g_doc->film().fps), ready.look, ready.seconds, first);
  overlay.ready = ready.id;
  if (frames > 0) SetOverlaySpan(&overlay, first, std::min(first + frames, now.length));
  return gta6d::AddOverlay(g_doc->EditShot("Add overlay"), std::move(overlay));
}

bool PutOverlay(const char* label, const Overlay& overlay, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (OverlayOf(g_doc->shot(), overlay.id)) {
    Shot* shot = g_doc->EditShot(label);
    *OverlayOf(shot, overlay.id) = overlay;
    OverlaysToTheEnd(shot);
    return true;
  }
  *error = "the scene has no overlay " + std::to_string(overlay.id);
  return false;
}

bool RemoveOverlay(int item, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (OverlayOf(g_doc->shot(), item)) return gta6d::RemoveOverlay(g_doc->EditShot("Remove overlay"), item);
  *error = "the scene has no overlay " + std::to_string(item);
  return false;
}

std::vector<Item> FilmLights() {
  FilmLock lock(g_mutex);
  std::vector<Item> out;
  if (!g_doc) return out;
  for (const Item& item : g_doc->shot().items) {
    if (item.kind == ItemKind::Light && item.light == LightKind::Own) out.push_back(item);
  }
  return out;
}

int AddLight(const float* place, LightPreset preset, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  float at[3], yaw = 0, pitch = 0;
  CameraView view;
  const bool camera = g_host.View(&view);
  if (!place && !camera) {
    *error = "no camera to put it in front of: give a place, or turn the free camera on";
    return 0;
  }
  if (preset != LightPreset::None && !place) {
    NewPresetPlace(view, at, &yaw, &pitch);
  } else if (place) {
    std::memcpy(at, place, sizeof(at));
    if (camera) yaw = view.yaw, pitch = view.pitch;
  } else {
    NewLightPlace(view, at);
  }
  int number = 1;
  const auto used = [&](const std::string& name) {
    for (const Item& item : g_doc->shot().items) {
      if (item.kind == ItemKind::Light && item.name == name) return true;
    }
    return false;
  };
  while (used("Light " + std::to_string(number))) ++number;
  const int id = g_doc->AddItem(ItemKind::Light, "Light " + std::to_string(number), "add-light", false);
  if (Item* item = g_doc->EditItem(id, "Add light", "add-light")) {
    item->light = LightKind::Own;
    std::memcpy(item->position, at, sizeof(at));
    item->detail = LightKindTitle(LightKind::Own);
    if (preset != LightPreset::None) {
      TakePreset(item, preset);
      PutLight(item, at, yaw, pitch, {});
    }
  }
  g_doc->EndGesture();
  return id;
}

namespace {

// What of a light has to do with its direction, its shape and the one it goes with. False with an empty `error`: `what` is
// nothing of these, or its values are not.
bool SetLightAim(const Item& light, const std::string& what, const std::vector<std::string>& values, std::string* error) {
  error->clear();
  float v[2] = {};
  bool numbers = !values.empty() && values.size() <= 2;
  for (size_t i = 0; i < values.size() && numbers; ++i) {
    char* end = nullptr;
    v[i] = std::strtof(values[i].c_str(), &end);
    numbers = end != values[i].c_str() && *end == 0 && std::isfinite(v[i]);
  }
  const auto someone = [&](float id) {
    for (const Item& item : g_doc->shot().items) {
      if (static_cast<float>(item.id) == id && (item.kind == ItemKind::Actor || item.kind == ItemKind::Vehicle)) return item.id;
    }
    return 0;
  };
  const int id = light.id;
  if (what == "follow" && (values.size() == 1 || values.size() == 2)) {
    const bool none = values[0] == "none";
    const int subject = none ? 0 : someone(std::strtof(values[0].c_str(), nullptr));
    if ((!none && !subject) || (values.size() == 2 && values[1] != "turn" && values[1] != "still")) return false;
    const bool turns = values.size() == 2 ? values[1] == "turn" : light.light_turns;
    Item changed = light;
    if (!FollowWith(&changed, g_doc->shot(), subject, turns, g_doc->scene_time(), RigSourceLocked(g_doc->film().fps))) {
      if (light.light_follow == subject && (!subject || light.light_turns == turns)) return true;
      *error = "the film has no place for " + values[0] + " now";
      return false;
    }
    if (Item* edit = g_doc->EditItem(id, "Light goes with")) *edit = changed;
    return true;
  }
  if (what == "shape" && values.size() == 1) {
    const LightShape shape = values[0] == "spot" ? LightShape::Spot : values[0] == "softbox" ? LightShape::Soft : LightShape::Point;
    if (shape == LightShape::Point && values[0] != "point") return false;
    if (Item* edit = g_doc->EditItem(id, "Light shape")) TakeShape(edit, shape);
    return true;
  }
  if (what == "aim" && numbers && values.size() == 1) {
    const int target = v[0] == 0 ? 0 : someone(v[0]);
    if (v[0] != 0 && !target) return false;
    if (Item* edit = g_doc->EditItem(id, "Aim light")) edit->light_target = target;
    return true;
  }
  if (what == "aim" && numbers && std::fabs(v[0]) <= 360 && std::fabs(v[1]) <= 90) {
    if (Item* edit = g_doc->EditItem(id, "Aim light")) {
      edit->light_target = 0;
      edit->light_yaw = v[0];
      edit->light_pitch = v[1];
    }
    return true;
  }
  if (what == "cone" && numbers && values.size() == 1 && v[0] >= kConeLeast && v[0] <= kConeMost) {
    if (Item* edit = g_doc->EditItem(id, "Light cone")) edit->light_cone = v[0];
    return true;
  }
  if (what == "edge" && numbers && values.size() == 1 && v[0] >= 0 && v[0] <= 100) {
    if (Item* edit = g_doc->EditItem(id, "Light edge")) edit->light_edge = v[0] / 100.0f;
    return true;
  }
  if (what == "size" && numbers && values.size() == 2 && std::min(v[0], v[1]) >= kSheetLeast && std::max(v[0], v[1]) <= kSheetMost) {
    if (Item* edit = g_doc->EditItem(id, "Light size")) {
      edit->light_width = v[0];
      edit->light_height = v[1];
    }
    return true;
  }
  if (what == "shadows" && values.size() == 1 && (values[0] == "on" || values[0] == "off")) {
    if (Item* edit = g_doc->EditItem(id, "Light shadows")) edit->light_shadows = values[0] == "on";
    return true;
  }
  return false;
}

// The rows of the Light page by their names there. As SetLightAim, `light` being the film's own item: gone after an edit.
bool SetLightRow(const Item& light, const std::string& what, const std::vector<std::string>& values, std::string* error) {
  const int id = light.id;
  if (what == "snap" && values.empty()) {
    CameraView view;
    if (!g_host.View(&view)) {
      *error = "no camera to snap to: turn the free camera on";
      return false;
    }
    const SubjectPlan plan = light.light_follow ? PlanOf(g_doc->shot(), light.light_follow, RigSourceLocked(g_doc->film().fps)) : SubjectPlan{};
    const SubjectAt with = plan ? plan(g_doc->scene_time()) : SubjectAt{};
    if (Item* edit = g_doc->EditItem(id, "Snap light to camera")) {
      edit->light_target = 0;
      PutLight(edit, view.position, view.yaw, view.pitch, with);
    }
    return true;
  }
  if (what == "default" && values.empty()) {
    if (light.light_preset == LightPreset::None) {
      *error = "a light without a preset has no default: give it one first";
      return false;
    }
    if (Item* edit = g_doc->EditItem(id, "Restore default")) RestorePreset(edit, g_doc->playhead());
    return true;
  }
  if (values.size() != 1) return false;
  if (LightPreset preset = LightPreset::None; what == "preset" && LightPresetFromWord(values[0], &preset)) {
    if (Item* edit = g_doc->EditItem(id, "Light preset")) TakePreset(edit, preset);
    return true;
  }
  char* end = nullptr;
  const float v = std::strtof(values[0].c_str(), &end);
  if (end == values[0].c_str() || *end != 0 || !std::isfinite(v)) return false;
  const auto within = [v](float least, float most) { return v >= least && v <= most; };
  const char* undo = nullptr;
  Item to = light;
  if (what == "intensity" && within(0, 100)) {
    undo = "Light intensity";
    to.light_bright = v / 100.0f;
  } else if (what == "range" && within(0, 100)) {
    undo = "Light range";
    to.light_reach = RangeMetres(light, v / 100.0f);
  } else if ((what == "hue" && within(0, 360)) || (what == "saturation" && within(0, 100))) {
    undo = "Light colour";
    const HueSat now = LightHueSat(light, light.light_colour);
    to.light_colour = ChooseHueSat(&to, light.light_colour, what == "hue" ? v : now.hue, what == "hue" ? now.saturation : v / 100.0f);
  } else if ((what == "inner" && within(kInnerLeast, OuterAngleMost(light))) || (what == "outer" && within(kConeLeast, OuterAngleMost(light)))) {
    if (!HasBeam(light)) {
      *error = std::string("a ") + LightKindTitle(light) + " has no beam angles";
      return false;
    }
    undo = what == "inner" ? "Inner beam angle" : "Outer beam angle";
    if (what == "inner") SetInnerAngle(&to, v);
    else SetOuterAngle(&to, v);
  } else if ((what == "rotate" && within(-180, 180)) || (what == "size" && within(kSheetLeast, kSheetMost))) {
    if (!HasSheet(light)) {
      *error = std::string("a ") + LightKindTitle(light) + " has no size and is not rotated";
      return false;
    }
    undo = what == "rotate" ? "Rotate light" : "Light size";
    if (what == "rotate") to.light_roll = v;
    else SetSheetSize(&to, v);
  } else {
    return false;
  }
  if (Item* edit = g_doc->EditItem(id, undo)) *edit = to;
  return true;
}

}  // namespace

bool SetLight(int item_id, const std::string& what, const std::vector<std::string>& values, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* light = nullptr;
  for (const Item& item : g_doc->shot().items) {
    if (item.id == item_id && item.kind == ItemKind::Light && item.light == LightKind::Own) light = &item;
  }
  if (!light) {
    *error = "the film has no light " + std::to_string(item_id) + " of its own";
    return false;
  }
  const auto number = [&](size_t index, float* out) {
    if (index >= values.size()) return false;
    char* end = nullptr;
    const float value = std::strtof(values[index].c_str(), &end);
    if (end == values[index].c_str() || *end != 0 || !std::isfinite(value)) return false;
    *out = value;
    return true;
  };
  if ((what == "on" || what == "off") && values.empty()) {
    g_doc->KeyLight(item_id, what == "on");
    return true;
  }
  if (what == "remove" && values.empty()) {
    const int before = g_doc->selected_id();
    g_doc->Select(item_id);
    g_doc->RemoveSelected();
    g_doc->Select(before);
    return true;
  }
  float v[3] = {};
  if (what == "move" && values.size() == 3 && number(0, &v[0]) && number(1, &v[1]) && number(2, &v[2])) {
    const SubjectPlan plan = light->light_follow ? PlanOf(g_doc->shot(), light->light_follow, RigSourceLocked(g_doc->film().fps)) : SubjectPlan{};
    const SubjectAt with = plan ? plan(g_doc->scene_time()) : SubjectAt{};
    if (Item* edit = g_doc->EditItem(item_id, "Move light")) MoveLight(edit, v, with);
    return true;
  }
  if (SetLightAim(*light, what, values, error) || (error->empty() && SetLightRow(*light, what, values, error))) return true;
  if (!error->empty()) return false;
  uint32_t colour = 0;
  if (what == "colour" && values.size() == 1 && LightColourFromText(values[0], &colour)) {
    if (Item* edit = g_doc->EditItem(item_id, "Light colour")) edit->light_colour = colour;
    return true;
  }
  if (what == "bright" && values.size() == 1 && number(0, &v[0]) && v[0] >= 0 && v[0] <= 100) {
    if (Item* edit = g_doc->EditItem(item_id, "Light brightness")) edit->light_bright = v[0] / 100.0f;
    return true;
  }
  if (what == "reach" && values.size() == 1 && number(0, &v[0]) && v[0] >= kLightReachLeast && v[0] <= kLightReachMost) {
    if (Item* edit = g_doc->EditItem(item_id, "Light reach")) edit->light_reach = v[0];
    return true;
  }
  // key bright|reach|colour <frame> [<value>]: a key of that value at a frame, or that key away.
  LightValue which = LightValue::Bright;
  if (what == "key" && (values.size() == 2 || values.size() == 3) && LightValueFromName(values[0], &which) && number(1, &v[0]) &&
      v[0] >= 0 && v[0] == std::floor(v[0]) && v[0] < 1000000) {
    const int frame = static_cast<int>(v[0]);
    const std::vector<LookKey>& keys = LightKeysOf(*light, which);
    if (values.size() == 2) {
      if (std::none_of(keys.begin(), keys.end(), [frame](const LookKey& key) { return key.frame == frame; })) {
        *error = std::string("no key of ") + LightValueName(which) + " at that frame";
        return false;
      }
      if (Item* edit = g_doc->EditItem(item_id, "Remove light key")) RemoveLookKey(&LightKeysOf(*edit, which), frame);
      return true;
    }
    if (frame >= g_doc->shot().length) {
      *error = "the film ends before that frame";
      return false;
    }
    float value = 0;
    bool good = false;
    if (which == LightValue::Colour) {
      good = LightColourFromText(values[2], &colour);
      value = static_cast<float>(colour);
    } else if (number(2, &value)) {
      good = which == LightValue::Bright ? value >= 0 && value <= 100 : value >= kLightReachLeast && value <= kLightReachMost;
      if (which == LightValue::Bright) value /= 100.0f;
    }
    if (good) {
      if (Item* edit = g_doc->EditItem(item_id, "Key light")) gta6d::SetLookKey(&LightKeysOf(*edit, which), frame, ClampLightValue(which, value));
      return true;
    }
  }
  *error = "a light takes: on | off | move <x> <y> <z> | colour <name or RRGGBB> | bright <0..100> | reach <" +
           std::to_string(static_cast<int>(kLightReachLeast)) + ".." + std::to_string(static_cast<int>(kLightReachMost)) +
           " m> | key bright|reach|colour <frame> [<value>] | follow none|<item> [turn|still] | shape point|spot|softbox | "
           "aim <item>|<turn> <tilt> | cone <degrees> | edge <0..100> | size <width> <height> | shadows on|off | remove | "
           "preset stage|reflector|flash|ring|softbox|bulb | intensity <0..100> | range <0..100> | hue <0..360> | saturation <0..100> | "
           "inner <degrees> | outer <degrees> | rotate <degrees> | size <metres> | snap | default";
  return false;
}

bool SetLut(const std::string& file, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  std::string name;
  if (!file.empty() && !ui::PutLut(file, g_doc->file_path(), &name, error)) return false;
  if (g_doc->film().look.lut == name) return true;
  if (Film* film = g_doc->EditFilm(name.empty() ? "Remove LUT" : "LUT")) film->look.lut = name;
  return true;
}

bool RemoveActor(int item, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!ActorItem(item)) {
    *error = "the film has no actor " + std::to_string(item);
    return false;
  }
  Shot* shot = g_doc->EditShot("Remove actor");
  shot->items.erase(std::remove_if(shot->items.begin(), shot->items.end(),
                                   [&](const Item& one) { return one.id == item && one.kind == ItemKind::Actor; }),
                    shot->items.end());
  KeepCast();
  return true;
}

// --- C Actors --------------------------------------------------------------------------------------------

namespace {

}  // namespace

WardrobePtr Wardrobe() {
  FilmLock lock(g_mutex);
  return g_wardrobe;
}

bool CanDress(std::string* why) {
  FilmLock lock(g_mutex);
  if (!g_wardrobe) {
    *why = "the plugin carries no wardrobe (data/wardrobe.txt)";
    return false;
  }
  return wardrobe::Ready(why);
}

bool DressOf(int item, DressNow* out, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* found = ActorItem(item);
  if (!found) {
    *error = "the film has no actor " + std::to_string(item);
    return false;
  }
  out->name = found->name;
  out->custom = found->custom;
  out->kit = found->kit;
  out->outfit = found->outfit;
  out->dress = found->dress;
  out->undress = found->undress;
  out->now = WardrobeOfLocked(item);
  return true;
}

bool WearPiece(int item, uint32_t piece_item, uint32_t pack, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* found = CustomActorItem(item, error);
  if (!found) return false;
  const WardrobeData& book = *g_wardrobe;
  const WardrobePiece* piece = FindPiece(book, piece_item, pack);
  if (!piece) {
    char text[64];
    std::snprintf(text, sizeof(text), "the wardrobe has no piece %08X:%08X", piece_item, pack);
    *error = text;
    return false;
  }
  const DressPiece wanted{piece->item, piece->pack};
  if (std::find(found->dress.begin(), found->dress.end(), wanted) != found->dress.end()) return true;
  // A piece that goes on with another (an animal costume's head with its body) goes on with it.
  const WardrobePiece* with = piece->with_item != 0 ? FindPiece(book, piece->with_item, piece->with_pack) : nullptr;
  if (Item* edit = g_doc->EditItem(item, "Dress " + found->name + " in " + PieceName(book, *piece))) {
    edit->dress = WithPiece(book, edit->dress, wanted, &edit->undress);
    if (with) edit->dress = WithPiece(book, edit->dress, DressPiece{with->item, with->pack}, &edit->undress);
  }
  g_doc->EndGesture();
  return true;
}

bool TakeOffPiece(int item, uint32_t piece_item, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* found = CustomActorItem(item, error);
  if (!found) return false;
  const WardrobeData& book = *g_wardrobe;
  const std::string name = found->name;
  // A piece of the list: off the list (each of its packs).
  const bool listed = std::any_of(found->dress.begin(), found->dress.end(), [&](const DressPiece& one) { return one.item == piece_item; });
  if (listed) {
    const auto first = std::find_if(found->dress.begin(), found->dress.end(), [&](const DressPiece& one) { return one.item == piece_item; });
    const WardrobePiece* piece = FindPiece(book, *first);
    const std::string piece_name = piece ? PieceName(book, *piece) : ItemName(book, piece_item);
    if (Item* edit = g_doc->EditItem(item, "Take " + piece_name + " off " + name)) {
      std::vector<DressPiece> kept;
      for (const DressPiece& one : edit->dress) {
        if (one.item != piece_item) kept.push_back(one);
      }
      edit->dress = std::move(kept);
    }
    g_doc->EndGesture();
    return true;
  }
  if (std::find(found->undress.begin(), found->undress.end(), piece_item) != found->undress.end()) return true;
  // A piece of its person's own look, as its ped was last read: into the list of what is taken off. Hair is never
  // just taken off (the ped would be left bald): another hairstyle takes its place.
  const auto lease = g_leases.find(item);
  const wardrobe::Worn* on = nullptr;
  if (lease != g_leases.end()) {
    for (const wardrobe::Worn& one : lease->second.dressed.worn) {
      if (one.item == piece_item) on = &one;
    }
  }
  if (!on) {
    *error = name + " does not wear " + ItemName(book, piece_item) + " (as its person was last read)";
    return false;
  }
  if (HairWorn(*on)) {
    *error = "hair changes with another hairstyle: it is not just taken off";
    return false;
  }
  if (Item* edit = g_doc->EditItem(item, "Take " + ItemName(book, piece_item) + " off " + name)) {
    edit->undress = WithUndressed(edit->undress, piece_item);
  }
  g_doc->EndGesture();
  return true;
}

bool PutBackPiece(int item, uint32_t piece_item, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* found = CustomActorItem(item, error);
  if (!found) return false;
  const WardrobeData& book = *g_wardrobe;
  if (std::find(found->undress.begin(), found->undress.end(), piece_item) == found->undress.end()) {
    *error = ItemName(book, piece_item) + " was not taken off " + found->name;
    return false;
  }
  if (Item* edit = g_doc->EditItem(item, "Put " + ItemName(book, piece_item) + " back on " + found->name)) {
    edit->undress = WithoutUndressed(edit->undress, piece_item);
  }
  g_doc->EndGesture();
  return true;
}

bool ClearDress(int item, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* found = CustomActorItem(item, error);
  if (!found) return false;
  if (found->dress.empty() && found->undress.empty()) return true;
  if (Item* edit = g_doc->EditItem(item, "Reset " + found->name + "'s clothes")) {
    edit->dress.clear();
    edit->undress.clear();
  }
  g_doc->EndGesture();
  return true;
}

bool DressLikeLead(int item, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  return DressLikeLeadLocked(item, error);
}

LeadNow LeadWears() {
  FilmLock lock(g_mutex);
  LeadNow now;
  now.name = g_lead.name;
  now.male = g_lead.male;
  if (!g_wardrobe) return now;
  const WardrobeData& book = *g_wardrobe;
  for (const wardrobe::Worn& on : g_lead.worn) {
    if (IsBodyCategory(on.category)) continue;
    LeadNow::Piece one;
    one.item = on.item;
    one.hair = HairWorn(on);
    if (const WardrobePiece* piece = PieceWornAs(book, on)) {
      one.known = true;
      one.piece = DressPiece{piece->item, piece->pack};
      one.name = PieceName(book, *piece);
    } else {
      one.name = ItemName(book, on.item);
    }
    now.pieces.push_back(std::move(one));
  }
  return now;
}

bool SetCustom(int item, bool custom, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  const Item* found = ActorItem(item);
  if (!found) {
    *error = "the film has no actor " + std::to_string(item);
    return false;
  }
  if (found->custom == custom) return true;
  if (custom && !g_wardrobe) {
    *error = "the plugin carries no wardrobe";
    return false;
  }
  if (Item* edit = g_doc->EditItem(item, custom ? "Make " + found->name + " a C Actor" : "Make " + found->name + " an ordinary actor")) {
    edit->custom = custom;
    // An ordinary actor wears its look: its ped is put back in it (KeepWardrobe).
    if (!custom) {
      edit->dress.clear();
      edit->undress.clear();
    }
  }
  g_doc->EndGesture();
  return true;
}

bool FrameDress(int item, DressView view, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!ActorItem(item)) {
    *error = "the film has no actor " + std::to_string(item);
    return false;
  }
  if (!fly::Get().flying) {
    *error = "the director's camera is off (freecam on)";
    return false;
  }
  if (!FrameDressLocked(item, view, g_dress_across)) {
    *error = "actor " + std::to_string(item) + " has no ped in the game now";
    return false;
  }
  return true;
}

bool GoToStore(int item, bool go, std::string* error) {
  FilmLock lock(g_mutex);
  Ensure();
  if (!GoToStoreLocked(item, go, error)) return false;
  KeepCast();
  return true;
}

ui::StoreNow StoreState() {
  FilmLock lock(g_mutex);
  return StoreStateLocked();
}

int AddCustomActor(const std::string& model, const float place[3], float degrees, std::string* error) {
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(place[i])) {
      *error = "the place is not a place";
      return 0;
    }
  }
  if (model.empty() || !std::isfinite(degrees)) {
    *error = "which model, and facing where?";
    return 0;
  }
  cast_list::Kind kind;
  cast_list::FindModel(model, &kind);   // a model the list lacks is tried all the same
  if (kind.model.empty()) kind.model = model;
  FilmLock lock(g_mutex);
  Ensure();
  if (!g_wardrobe) {
    *error = "the plugin carries no wardrobe";
    return 0;
  }
  Document& doc = *g_doc;
  constexpr char kGesture[] = "add-c-actor";
  const int id = doc.AddItem(ItemKind::Actor, FreeCustomName(doc.shot()), kGesture, false);
  if (Item* item = doc.EditItem(id, "Add C Actor", kGesture)) {
    item->kit = kind.model;
    item->detail = kind.name.empty() ? kind.model : kind.name;
    item->custom = true;
    for (int i = 0; i < 3; ++i) item->position[i] = place[i];
    item->marked = true;
    item->heading = degrees;
    item->faced = true;
  }
  doc.EndGesture();
  KeepCast();
  return id;
}

bool World(WorldNow* now, uint32_t longest_ms) {
  const std::unique_lock<std::mutex> lock = LockWithin(g_mutex, std::chrono::milliseconds(longest_ms));
  if (!lock.owns_lock()) return false;
  now->hour = PlainHour();
  now->clock_runs = g_clock_runs;
  now->wetness = g_wetness;
  now->weather = g_weather >= 0 ? kWeatherKinds[g_weather].label : "the game's own";
  if (g_weather < 0) {
    for (const WeatherKind& kind : kWeatherKinds) {
      if (g_weather_seen && Joaat(kind.id) == g_weather_seen) now->weather += std::string(", ") + kind.label;
    }
  }
  return true;
}

}  // namespace gta6d::director
