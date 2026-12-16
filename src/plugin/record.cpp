#include "plugin/record.h"

#include <windows.h>

#include <atomic>
#include <mutex>

#include "plugin/actors.h"
#include "plugin/game.h"
#include "plugin/script_tick.h"

namespace gta6d::record {
namespace {

std::mutex g_mutex;
std::atomic<bool> g_on{false};   // read without the lock too: a tick reads the game only during a take
TakeRecorder g_recorder;
std::vector<BodySample> g_body;   // the person's character, with each tick of the take
uint64_t g_ticks = 0;
uint64_t g_missed = 0;
double g_begun = 0;

double Seconds() {
  static const double frequency = [] {
    LARGE_INTEGER f{};
    QueryPerformanceFrequency(&f);
    return static_cast<double>(f.QuadPart);
  }();
  LARGE_INTEGER now{};
  QueryPerformanceCounter(&now);
  return static_cast<double>(now.QuadPart) / frequency;
}

// On the script thread, once a tick: the view the frame is drawn from, and the player's ped.
void Step(float) {
  if (!g_on.load(std::memory_order_acquire)) return;
  const double now = Seconds();
  game::View view;
  const bool read = game::RenderedView(&view);
  TakeSample sample;
  sample.seconds = now;
  for (int i = 0; i < 3; ++i) sample.pose.position[i] = view.position[i];
  sample.pose.yaw = view.yaw;
  sample.pose.pitch = view.pitch;
  sample.pose.roll = view.roll;
  sample.fov = view.fov;
  BodySample body;
  body.seconds = now;
  float place[3] = {};
  const game::Entity player = game::Player();
  const bool body_read = player.valid() && game::Where(player, place, &body.heading);
  if (body_read) {
    // A ped is read by its middle; a take is of its feet, as a walk's points are.
    body.place = {place[0], place[1] - actors::FeetBelow(), place[2]};
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_on) return;
  ++g_ticks;
  if (body_read) g_body.push_back(body);
  if (!read) {
    ++g_missed;
    return;
  }
  g_recorder.Add(sample);
}

}  // namespace

void Init() { script_tick::AddFrame(&Step); }

void Begin() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_recorder.Finish();
  g_body.clear();
  g_ticks = 0;
  g_missed = 0;
  g_begun = Seconds();
  g_on = true;
}

std::vector<TakeSample> End() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_on = false;
  return g_recorder.Finish();
}

std::vector<BodySample> TakeBody() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<BodySample> body;
  body.swap(g_body);
  return body;
}

State Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  State state;
  state.on = g_on;
  state.elapsed = g_on ? Seconds() - g_begun : 0;
  state.seconds = g_recorder.seconds();
  state.samples = g_recorder.size();
  state.ticks = g_ticks;
  state.missed = g_missed;
  state.body = g_body.size();
  return state;
}

}  // namespace gta6d::record
