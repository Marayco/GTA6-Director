#include "plugin/game_clock.h"

#include <atomic>

#include "core/exact_step.h"
#include "plugin/game.h"
#include "plugin/log.h"

namespace gta6d::game_clock {
namespace {

GameClock g_clock;   // the script thread's
FloorTold g_floor;   // the script thread's too
int64_t g_frame = -1;
float g_standing = 0;
std::atomic<double> g_frame_seconds{0}, g_world_seconds{0};
std::atomic<uint64_t> g_ticks{0};
std::atomic<int> g_read{-1};   // -1 before the first tick, then 0 or 1

}  // namespace

void Step(double wall) {
  GameTimer plain, scaled;
  const bool read = game::Timers(&plain, &scaled) && LooksLikeATimer(plain) && LooksLikeATimer(scaled);
  if (g_read.exchange(read ? 1 : 0) != (read ? 1 : 0)) {
    log::Line("clock: the film goes by %s", read ? "the game's own timers" : "steps worked out from the clock on the wall: the game's timers are not as read");
  }
  g_clock.Step(wall, read ? &plain : nullptr, read ? &scaled : nullptr, game::TimeScaleTold(), game::SmallestStepNow());
  g_frame_seconds.store(g_clock.total().frame, std::memory_order_release);
  g_world_seconds.store(g_clock.total().world, std::memory_order_release);
  g_ticks.fetch_add(1, std::memory_order_acq_rel);
}

void NewFrame(int64_t frame) {
  if (g_floor.TakeBack(frame)) game::SmallestStep(g_standing);
  g_frame = frame;
}

void StepOnce(float seconds, float standing) {
  if (!game::SmallestStep(seconds)) return;
  g_standing = standing;
  g_floor.Tell(g_frame);
}

TickSeconds Last() { return g_clock.last(); }
TickSeconds Frame() { return g_clock.frame(); }
TickSeconds Made() { return g_clock.made(); }
TickSeconds Total() { return g_clock.total(); }
double FrameSeconds() { return g_frame_seconds.load(std::memory_order_acquire); }
double WorldSeconds() { return g_world_seconds.load(std::memory_order_acquire); }
uint64_t Ticks() { return g_ticks.load(std::memory_order_acquire); }
bool Read() { return g_read.load(std::memory_order_acquire) > 0; }

}  // namespace gta6d::game_clock
