#include "plugin/frame_order.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <vector>

#include "plugin/actors.h"
#include "plugin/bones.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/script_tick.h"
#include "plugin/vehicles.h"

namespace gta6d::frame_order {
namespace {

struct Row {
  uint64_t tick = 0;
  double wall = 0, total = 0;             // ms: the clock on the wall, the world's timer (this frame's step with it)
  double frame = 0, made = 0;             // ms: the frame's step, what GameClock says was moved since the tick before
  float car[3] = {}, ped[3] = {}, hand[3] = {};
  float heading = 0;
};

std::mutex g_mutex;
std::vector<Row> g_rows;
uint64_t g_vehicle = 0, g_actor = 0;
int g_left = 0;
bool g_throw = false;
int g_stall_ms = 0, g_stall_every = 0, g_stall_times = 0, g_since_stall = 0;
std::atomic<bool> g_watching{false};
std::atomic<bool> g_stalling{false};

void Look() {
  if (!g_watching.load(std::memory_order_relaxed)) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_left <= 0) {
    g_watching.store(false, std::memory_order_relaxed);
    return;
  }
  if (--g_left <= 0) g_watching.store(false, std::memory_order_relaxed);
  Row row;
  LARGE_INTEGER now, hz;
  QueryPerformanceCounter(&now);
  QueryPerformanceFrequency(&hz);
  row.tick = game_clock::Ticks();
  row.wall = static_cast<double>(now.QuadPart) * 1000.0 / static_cast<double>(hz.QuadPart);
  row.total = game_clock::Total().world * 1000.0;
  row.frame = game_clock::Frame().world * 1000.0;
  row.made = game_clock::Last().world * 1000.0;
  vehicles::Vehicle vehicle;
  if (g_vehicle && vehicles::Find(g_vehicle, &vehicle) && vehicle.there && game::Origin(vehicle.entity, row.car)) {
    float turn[3] = {};
    if (g_throw && game::Turn(vehicle.entity, turn)) {
      const float up[3] = {row.car[0], row.car[1] + 40.0f, row.car[2]};
      const float speed[3] = {15.0f, 0.0f, 0.0f};
      game::Freeze(vehicle.entity, false);
      game::PutOrigin(vehicle.entity, up, turn[2]);
      game::SetVelocity(vehicle.entity, speed);
    }
    g_throw = false;
  }
  actors::Actor actor;
  if (g_actor && actors::Find(g_actor, &actor) && actor.there) {
    game::Where(actor.ped, row.ped, &row.heading);
    bones::CameraPoint(actor.ped, 4, row.hand);
  }
  g_rows.push_back(row);
}

void HoldUp() {
  if (!g_stalling.load(std::memory_order_relaxed)) return;
  int ms = 0;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_stall_ms <= 0) {
      g_stalling.store(false, std::memory_order_relaxed);
      return;
    }
    if (++g_since_stall < g_stall_every) return;
    g_since_stall = 0;
    ms = g_stall_ms;
    if (g_stall_every == 0 || (g_stall_times > 0 && --g_stall_times == 0)) {
      g_stall_ms = 0;
      g_stalling.store(false, std::memory_order_relaxed);
    }
  }
  Sleep(static_cast<DWORD>(ms));
}

void Step(float) {
  Look();
  HoldUp();
}

}  // namespace

void Init() { script_tick::AddFrame(&Step, "frame order"); }

void Watch(uint64_t vehicle, uint64_t actor, int ticks, bool thrown) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_rows.clear();
  g_vehicle = vehicle;
  g_actor = actor;
  g_left = ticks;
  g_throw = thrown;
  g_watching.store(ticks > 0, std::memory_order_release);
}

bool Watching() { return g_watching.load(std::memory_order_acquire); }

std::string Csv() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::string text = "tick,wall,total,frame,made,car_x,car_y,car_z,ped_x,ped_y,ped_z,hand_x,hand_y,hand_z,heading\n";
  for (const Row& row : g_rows) {
    char line[320];
    std::snprintf(line, sizeof(line), "%llu,%.3f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f\n", static_cast<unsigned long long>(row.tick), row.wall, row.total,
                  row.frame, row.made, row.car[0], row.car[1], row.car[2], row.ped[0], row.ped[1], row.ped[2], row.hand[0], row.hand[1], row.hand[2], row.heading);
    text += line;
  }
  return text;
}

void Stall(int ms, int every, int times) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_stall_ms = ms;
  g_stall_every = every;
  g_stall_times = times;
  g_since_stall = 0;
  g_stalling.store(ms > 0, std::memory_order_release);
}

}  // namespace gta6d::frame_order
