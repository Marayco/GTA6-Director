#include "plugin/parity.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <vector>

#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/pools.h"
#include "plugin/script_tick.h"

namespace gta6d::parity {
namespace {

constexpr uint64_t kShownCameraAt = 0x13D4BE90ACAD1FDAull;     // GET_FINAL_RENDERED_CAM_COORD
constexpr uint64_t kShownCameraTurn = 0x7A22D9359FD97A42ull;   // GET_FINAL_RENDERED_CAM_ROT
constexpr uint64_t kShownCameraLens = 0xE1AF7095FB508868ull;   // GET_FINAL_RENDERED_CAM_FOV
constexpr uint64_t kCutsceneRuns = 0x5729033625EDA6F2ull;      // whether a cutscene plays

std::mutex g_lock;
State g_state;
float g_radius = 60.0f;
uint32_t g_every_ms = 200;
bool g_has_place = false;
float g_place[3] = {};
FILE* g_file = nullptr;
uint64_t g_last_ms = 0;

void Add(std::string* out, const char* form, ...) {
  char text[512];
  va_list list;
  va_start(list, form);
  const int n = std::vsnprintf(text, sizeof text, form, list);
  va_end(list);
  if (n > 0) out->append(text, static_cast<size_t>(std::min<int>(n, static_cast<int>(sizeof text) - 1)));
}

float Away(const float a[3], const float b[3]) {
  const float d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
  return std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

// The number of one of the people or vehicles, where it is and whether it is shown: [number,"model",x,y,z,shown].
uint32_t AddPlaces(pools::Kind kind, const char* name, const float centre[3], std::string* line) {
  std::vector<pools::Place> places;
  uint32_t count = 0;
  Add(line, ",\"%s\":[", name);
  if (pools::Places(kind, &places, true)) {
    for (const pools::Place& one : places) {
      if (Away(one.at, centre) > g_radius) continue;
      pools::More more;
      const bool read = pools::Ask(one.number, &more, kind);
      Add(line, "%s[%u,\"%016llx\",%.3f,%.3f,%.3f,%d]", count ? "," : "", one.number,
          static_cast<unsigned long long>(one.model), one.at[0], one.at[1], one.at[2], read ? static_cast<int>(more.flags & 1u) : -1);
      ++count;
    }
  }
  line->push_back(']');
  return count;
}

void Look() {
  const uint64_t now = GetTickCount64();
  LARGE_INTEGER from{}, until{}, rate{};
  QueryPerformanceCounter(&from);
  const natives::Vec3 camera = natives::Call(kShownCameraAt, natives::Args()).Vector();
  const natives::Vec3 turn = natives::Call(kShownCameraTurn, natives::Args().I(2)).Vector();
  const float lens = natives::Call(kShownCameraLens, natives::Args()).Float();
  const bool cutscene = (natives::Call(kCutsceneRuns, natives::Args()).Int() & 0xFF) != 0;
  float eye[3] = {}, centre[3] = {};
  game::FromGame(camera, eye);
  std::copy_n(g_has_place ? g_place : eye, 3, centre);
  std::string line;
  line.reserve(64 * 1024);
  Add(&line, "{\"ms\":%llu,\"cutscene\":%s,\"camera\":[%.3f,%.3f,%.3f],\"turn\":[%.4f,%.4f,%.4f],\"lens\":%.3f",
      static_cast<unsigned long long>(now), cutscene ? "true" : "false", eye[0], eye[1], eye[2], turn.x, turn.y, turn.z,
      std::isfinite(lens) ? lens : 0.0f);
  const natives::Entity player = game::Player();
  if (!pools::Known(player)) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_state.problem = "the game's own lists cannot be read now";
    return;
  }
  const uint32_t people = AddPlaces(pools::Kind::People, "people", centre, &line);
  const uint32_t vehicles = AddPlaces(pools::Kind::Vehicles, "vehicles", centre, &line);
  std::vector<pools::ThingSample> things;
  uint32_t objects = 0;
  line += ",\"objects\":[";
  if (pools::ObjectsAround(centre, g_radius, &things, true)) {
    for (const pools::ThingSample& one : things) {
      float at[3] = {};
      game::FromGame(natives::Vec3{one.at[0], one.at[1], one.at[2]}, at);
      // [number,"model",x,y,z,"forward and up, the game's axes",shown,of the map,mission,broken,on (number),"on (model)",bone,"weapon","map id"]
      Add(&line, "%s[%u,\"%016llx\",%.3f,%.3f,%.3f,[%.3f,%.3f,%.3f,%.3f,%.3f,%.3f],%d,%d,%d,%d,%u,\"%016llx\",%d,\"%08x\",\"%016llx\"]",
          objects ? "," : "", one.number, static_cast<unsigned long long>(one.model), at[0], at[1], at[2], one.axes[3], one.axes[4],
          one.axes[5], one.axes[6], one.axes[7], one.axes[8], one.shown, one.of_the_map, one.mission, one.broken,
          one.fastened ? one.on_number : 0u, static_cast<unsigned long long>(one.fastened ? one.on_model : 0ull),
          one.fastened ? one.bone : -1, one.is_weapon ? one.weapon : 0u, static_cast<unsigned long long>(one.id));
      ++objects;
    }
  }
  QueryPerformanceCounter(&until);
  QueryPerformanceFrequency(&rate);
  const double cost = 1000.0 * static_cast<double>(until.QuadPart - from.QuadPart) / static_cast<double>(rate.QuadPart);
  Add(&line, "],\"cost_ms\":%.2f}\n", cost);
  std::lock_guard<std::mutex> lock(g_lock);
  if (!g_state.on || !g_file) return;
  std::fwrite(line.data(), 1, line.size(), g_file);
  g_state.problem.clear();
  ++g_state.lines;
  g_state.people = people;
  g_state.vehicles = vehicles;
  g_state.objects = objects;
  g_state.cost_ms = std::max(g_state.cost_ms, cost);
  if (g_state.lines % 10 == 0) std::fflush(g_file);
}

void Step(float) {
  {
    std::lock_guard<std::mutex> lock(g_lock);
    if (!g_state.on) return;
    const uint64_t now = GetTickCount64();
    if (now - g_last_ms < g_every_ms) return;
    g_last_ms = now;
  }
  Look();
}

}  // namespace

void Init() { script_tick::AddFrame(&Step, "the parity check"); }

bool Start(const std::string& file, float radius, uint32_t every_ms, const float* place, std::string* error) {
  std::lock_guard<std::mutex> lock(g_lock);
  if (g_file) std::fclose(g_file);
  g_file = nullptr;
  g_state = State{};
  if (fopen_s(&g_file, file.c_str(), "wb") != 0 || !g_file) {
    g_file = nullptr;
    if (error) *error = "cannot write " + file;
    return false;
  }
  g_radius = std::clamp(radius, 1.0f, 500.0f);
  g_every_ms = std::clamp<uint32_t>(every_ms, 30u, 60000u);
  g_has_place = place != nullptr;
  if (place) std::copy_n(place, 3, g_place);
  g_last_ms = 0;
  g_state.on = true;
  g_state.file = file;
  return true;
}

void Stop() {
  std::lock_guard<std::mutex> lock(g_lock);
  g_state.on = false;
  if (g_file) std::fclose(g_file);
  g_file = nullptr;
}

State Get() {
  std::lock_guard<std::mutex> lock(g_lock);
  State now = g_state;
  now.now_ms = GetTickCount64();
  return now;
}

}  // namespace gta6d::parity
