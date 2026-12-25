#include "plugin/light_hands.h"

#include <atomic>
#include <mutex>

#include "plugin/switched_off.h"

namespace gta6d::light_hands {
namespace {

std::mutex g_mutex;
LightHands g_hands;   // under it
std::atomic<bool> g_on{false};

}  // namespace

bool Allowed() { return !switched_off::Is(SwitchedPart::LightFlight); }

LightMove Take() {
  if (!Allowed()) return {};
  std::lock_guard<std::mutex> lock(g_mutex);
  g_on.store(true);
  return g_hands.Take();
}

void Let() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_hands.Let();
  g_on.store(false);
}

bool On() { return g_on.load(); }

bool Step(FlyInput* input, PadFlight* pad, float* wheel, float seconds, const FlyPose& camera, float fov, float speed,
          const FlightSettings& settings) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const bool on = g_hands.Step(seconds);
  g_on.store(on);
  if (!on) return false;
  // As far as the camera itself would go and turn for the same.
  FlyTuning tuning;
  tuning.speed = speed;
  tuning.radians_per_count *= FlyLookScale(fov) * settings.mouse;
  pad->turn *= FlyLookScale(fov);
  pad->look_up *= FlyLookScale(fov);
  g_hands.Move(LightMoveOf(*input, *pad, settings.pad.layout == PadLayout::Drone, *wheel, seconds, camera, tuning));
  *input = {};
  *pad = {};
  *wheel = 0;
  return true;
}

}  // namespace gta6d::light_hands
