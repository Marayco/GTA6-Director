#include "plugin/game_clock.h"

#include <atomic>

#include "core/exact_step.h"
#include "core/pictures_each.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/overlay.h"
#include "plugin/physics_rest.h"

namespace gta6d::game_clock {
namespace {

GameClock g_clock;   // the script thread's
FloorTold g_floor;   // the script thread's too
FloorTold g_let;     // the same of the one frame of a world that stands: no step of it (TickEnds)
float g_let_from = 0;
bool g_made = false;   // a step that was told is among what passed since the tick before
int64_t g_frame = -1;
float g_standing = 0, g_speed = 0;
std::atomic<double> g_frame_seconds{0}, g_world_seconds{0};
std::atomic<uint64_t> g_ticks{0};
std::atomic<uint32_t> g_frames{0};
std::atomic<uint64_t> g_counted{0}, g_no_tick{0}, g_no_scripts{0};
PicturesEach g_pictures;     // the script thread's
std::atomic<int> g_pictures_each{1}, g_most_pictures_each{1};
uint32_t g_called = 0;       // the timers' count when a script last called first in a frame (the script thread's)
std::atomic<int> g_read{-1};   // -1 before the first tick, then 0 or 1

}  // namespace

void Step(double wall) {
  GameTimer plain, scaled;
  const bool read = game::Timers(&plain, &scaled) && LooksLikeATimer(plain) && LooksLikeATimer(scaled);
  if (g_read.exchange(read ? 1 : 0) != (read ? 1 : 0)) {
    log::Line("clock: the film goes by %s", read ? "the game's own timers" : "steps worked out from the clock on the wall: the game's timers are not as read");
  }
  g_clock.Step(wall, read ? &plain : nullptr, read ? &scaled : nullptr, game::TimeScaleTold(), game::SmallestStepNow());
  g_made = g_floor.Made();
  g_frame_seconds.store(g_clock.total().frame, std::memory_order_release);
  g_world_seconds.store(g_clock.total().world, std::memory_order_release);
  const uint32_t before = g_frames.exchange(read ? plain.frames : 0, std::memory_order_acq_rel);
  if (read && before && plain.frames > before) {
    g_counted.fetch_add(plain.frames - before, std::memory_order_relaxed);
    g_no_tick.fetch_add(plain.frames - before - 1, std::memory_order_relaxed);
  }
  g_pictures.Tell(overlay::PresentCount(), read ? plain.frames : 0);
  g_most_pictures_each.store(g_pictures.Most(), std::memory_order_release);
  if (const int each = g_pictures.Get(); g_pictures_each.exchange(each, std::memory_order_acq_rel) != each) {
    log::Line("clock: %d picture%s shown for each frame of the game%s", each, each == 1 ? " is" : "s are", each == 1 ? "" : ": frame generation is on");
  }
  g_ticks.fetch_add(1, std::memory_order_acq_rel);
}

void NewFrame(int64_t frame) {
  if (g_let.TakeBack(frame) && game::SmallestStepNow() == kStandStep) game::SmallestStep(g_let_from);
  physics_rest::NewFrame();
  if (g_floor.TakeBack(frame)) {
    game::SmallestStep(g_standing);
    // A frame the director has no tick in stands. Not when somebody told the world another speed since.
    if (game::TimeScaleTold() == g_speed) game::TimeScale(0.0f);
  }
  g_frame = frame;
  const uint32_t now = FramesNow();
  if (now && g_called && now > g_called + 1) g_no_scripts.fetch_add(now - g_called - 1, std::memory_order_relaxed);
  g_called = now;
}

void StepOnce(float seconds, float standing) {
  if (!game::SmallestStep(seconds)) return;
  g_standing = standing;
  g_speed = SpeedUnder(seconds);
  game::TimeScale(g_speed);
  g_floor.Tell(g_frame);
  physics_rest::Tell(FrameTold::Step);
}

void TickEnds() {
  if (!physics_rest::LetOne()) return;
  g_let_from = game::SmallestStepNow();
  if (!game::SmallestStep(kStandStep)) return;
  g_let.Tell(g_frame);
  physics_rest::Tell(FrameTold::Once);
}

TickSeconds Last() { return g_clock.last(); }
TickSeconds Frame() { return g_clock.frame(); }
TickSeconds Total() { return g_clock.total(); }
WorldRan LastRan() { return {g_clock.last().world, g_made, physics_rest::Rests()}; }
WorldRan FrameRan() { return g_made ? LastRan() : WorldRan(g_clock.frame().world, false, physics_rest::Rests()); }
double FrameSeconds() { return g_frame_seconds.load(std::memory_order_acquire); }
double WorldSeconds() { return g_world_seconds.load(std::memory_order_acquire); }
uint64_t Ticks() { return g_ticks.load(std::memory_order_acquire); }
uint32_t FramesAtTick() { return g_frames.load(std::memory_order_acquire); }
uint64_t FrameOfTick() {
  const uint32_t frames = FramesAtTick();
  return frames ? frames : Ticks();
}
uint32_t FramesNow() {
  GameTimer plain, scaled;
  return Read() && game::Timers(&plain, &scaled) ? plain.frames : 0;
}
int PicturesEachFrame() { return g_pictures_each.load(std::memory_order_acquire); }
int MostPicturesEachFrame() { return g_most_pictures_each.load(std::memory_order_acquire); }
Missed MissedFrames() { return {g_counted.load(), g_no_tick.load(), g_no_scripts.load()}; }
bool Read() { return g_read.load(std::memory_order_acquire) > 0; }

}  // namespace gta6d::game_clock
