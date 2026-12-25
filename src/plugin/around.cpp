#include "plugin/around.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>

#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/script_tick.h"

namespace gta6d::around {

namespace {

struct Place {
  float feet[3] = {};
  bool asked = false;      // a scan is on its way
  bool answered = false;
  uint64_t at = 0;         // when it was answered
  std::vector<Surround> found;
};

std::mutex g_mutex;
std::map<int, Place> g_places;   // by the film's item

bool Same(const float a[3], const float b[3]) {
  return std::fabs(a[0] - b[0]) < 0.05f && std::fabs(a[1] - b[1]) < 0.15f && std::fabs(a[2] - b[2]) < 0.05f;
}

// On the script thread.
std::vector<Surround> Scan(const float feet[3]) {
  // From the ground itself: the editor's floor under a mark can be a few centimetres off it, and a line meant to go
  // at a curb's height then went over the curb (live, 2026-12-17: 3 cm high, a 14 cm curb 1 m away not seen).
  float on[3] = {feet[0], feet[1], feet[2]};
  const float from[3] = {feet[0], feet[1] + 0.6f, feet[2]};
  const float to[3] = {feet[0], feet[1] - 1.0f, feet[2]};
  float ground[3] = {};
  if (game::Probe(from, to, ground, natives::Entity{}, 1 | 16)) on[1] = ground[1];
  return ScanSurroundings(on, [](const float a[3], const float b[3]) { return Line(a, b); });
}

void Log(const float feet[3], const std::vector<Surround>& found) {
  std::string text;
  for (const Surround& s : found) {
    char one[96];
    std::snprintf(one, sizeof(one), "%s%s %.2f m at %.0f deg (top %.2f)", text.empty() ? "" : ", ", SurroundName(s.kind),
                  s.distance, s.bearing, s.top);
    text += one;
  }
  log::Line("around: at %.2f %.2f %.2f: %s", feet[0], feet[1], feet[2], text.empty() ? "nothing" : text.c_str());
}

}  // namespace

RayHit Line(const float from[3], const float to[3], natives::Entity* thing) {
  constexpr uint64_t kIsEntityAttached = 0x40A63F48119529C5ull;   // (entity) -> bool: Kerosene's spooner.cpp
  RayHit hit;
  // The map, vehicles and props: a person is nothing to lean on (and the actor itself is one). A thing attached to
  // another is held (a bottle, a phone, a cigarette in a scene's hand) or carried: the line goes on past it (a
  // drunk's bottle at 0.26 m and 1.25 m up was a post, his other hand's a railing).
  float start[3] = {from[0], from[1], from[2]};
  const float lx = to[0] - from[0], ly = to[1] - from[1], lz = to[2] - from[2];
  const float length = std::sqrt(lx * lx + ly * ly + lz * lz);
  for (int pass = 0; pass < 4; ++pass) {
    uint64_t struck[2] = {};
    hit = RayHit{};
    hit.hit = game::Probe(start, to, hit.point, natives::Entity{}, game::kProbeStanding, struck, hit.normal);
    if (!hit.hit) break;
    natives::Entity met;
    met.a = struck[0];
    met.b = struck[1];
    hit.vehicle = game::IsVehicle(met);
    if (met.valid()) hit.entity = (struck[0] * 0x9E3779B97F4A7C15ull) ^ struck[1] ^ 1;   // never 0
    if (thing) *thing = met;
    if (!met.valid() || hit.vehicle || length < 1e-4f || !natives::Call(kIsEntityAttached, natives::Args().E(met)).Bool()) break;
    for (int k = 0; k < 3; ++k) start[k] = hit.point[k] + (k == 0 ? lx : k == 1 ? ly : lz) / length * 0.03f;
    hit = RayHit{};
  }
  return hit;
}

bool At(int item, const float feet[3], std::vector<Surround>* out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  Place& place = g_places[item];
  const uint64_t now = GetTickCount64();
  const bool same = Same(place.feet, feet);
  if (same && place.answered) {
    *out = place.found;
    if (!place.asked && now - place.at > kAroundFreshMs) {
      place.asked = true;   // asked again in the background; the old answer stands meanwhile
    } else {
      return true;
    }
  } else if (same && place.asked) {
    return false;
  } else {
    for (int i = 0; i < 3; ++i) place.feet[i] = feet[i];
    place.answered = false;
    place.found.clear();
    place.asked = true;
  }
  const float at[3] = {feet[0], feet[1], feet[2]};
  script_tick::Post([item, at] {
    std::vector<Surround> found = Scan(at);
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto it = g_places.find(item);
    if (it == g_places.end() || !Same(it->second.feet, at)) return;   // it moved meanwhile: asked anew
    Place& place = it->second;
    const bool changed = !place.answered || place.found.size() != found.size();
    place.found = std::move(found);
    place.answered = true;
    place.asked = false;
    place.at = GetTickCount64();
    if (changed) Log(at, place.found);
  });
  return same && place.answered;
}

bool ScanNow(const float feet[3], std::vector<Surround>* out, std::string* error) {
  const float at[3] = {feet[0], feet[1], feet[2]};
  std::vector<Surround> found;
  if (!script_tick::Run([&] { found = Scan(at); }, 3000, error)) return false;
  Log(at, found);
  *out = std::move(found);
  return true;
}

void Forget() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_places.clear();
}

}  // namespace gta6d::around
