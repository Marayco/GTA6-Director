#include "plugin/lights.h"

#include <atomic>
#include <mutex>

#include "plugin/game.h"
#include "plugin/natives.h"
#include "plugin/script_tick.h"

namespace gta6d::lights {
namespace {

using natives::Args;
using natives::Call;

// (the place, red, green, blue of 255, range in metres, intensity): a light without a body for this
// frame (Kerosene's research/sandbox/NOTES.md; checked here).
constexpr uint64_t kDrawLightWithRange = 0xF206D80B2D261FB3ull;

std::mutex g_mutex;
std::vector<Light> g_lights;
std::vector<Light> g_held;
std::atomic<bool> g_has_lights{false};
std::atomic<uint64_t> g_drawn{0};
std::atomic<size_t> g_last{0};

void Step(float) {
  if (!g_has_lights.load(std::memory_order_acquire)) {
    g_last.store(0, std::memory_order_relaxed);
    return;
  }
  std::vector<Light> lights;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    lights = g_lights;
    lights.insert(lights.end(), g_held.begin(), g_held.end());
  }
  for (const Light& light : lights) {
    Call(kDrawLightWithRange, Args()
                                  .V(game::ToGame(light.position))
                                  .I(light.colour[0])
                                  .I(light.colour[1])
                                  .I(light.colour[2])
                                  .F(light.range)
                                  .F(light.power));
  }
  g_last = lights.size();
  if (!lights.empty()) ++g_drawn;
}

}  // namespace

void Init() {}

void DrawOnce(int64_t frame) {
  static int64_t last = -1;
  if (last == frame) return;
  last = frame;
  Step(0);
}

void Show(std::vector<Light> lights) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_lights = std::move(lights);
  g_has_lights.store(!g_lights.empty() || !g_held.empty(), std::memory_order_release);
}

std::vector<Light> Shown() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_lights;
}

void Hold(std::vector<Light> lights) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_held = std::move(lights);
  g_has_lights.store(!g_lights.empty() || !g_held.empty(), std::memory_order_release);
}

std::vector<Light> Held() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_held;
}

uint64_t Drawn(size_t* last) {
  if (last) *last = g_last;
  return g_drawn;
}

}  // namespace gta6d::lights
