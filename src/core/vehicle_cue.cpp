#include "core/vehicle_cue.h"

#include <algorithm>
#include <cstring>

namespace gta6d {

const char* VehicleCueName(VehicleCueKind kind) {
  switch (kind) {
    case VehicleCueKind::Explode: return "explode";
  }
  return "explode";
}

bool VehicleCueFromName(const char* name, VehicleCueKind* out) {
  if (!name) return false;
  if (std::strcmp(name, "explode") == 0) {
    *out = VehicleCueKind::Explode;
    return true;
  }
  return false;
}

void SettleVehicleCues(std::vector<VehicleCue>* cues) {
  for (VehicleCue& cue : *cues) cue.frame = std::max(0, cue.frame);
  std::stable_sort(cues->begin(), cues->end(), [](const VehicleCue& a, const VehicleCue& b) { return a.frame < b.frame; });
  cues->erase(std::unique(cues->begin(), cues->end()), cues->end());
}

bool WreckedAt(const std::vector<VehicleCue>& cues, double frame) {
  for (const VehicleCue& cue : cues) {
    if (cue.kind == VehicleCueKind::Explode && static_cast<double>(cue.frame) <= frame) return true;
  }
  return false;
}

bool WreckWanted(const std::vector<VehicleCue>& cues, double frame, bool playing, bool was_wrecked,
                 int64_t rested_ns, bool dragging, bool hidden) {
  const bool at = WreckedAt(cues, frame) && (was_wrecked || !hidden);
  if (playing || at == was_wrecked) return at;
  // Forwards the blast only has to happen: at once under a drag of the ruler (the person scrubs
  // slowly to see it), after a short rest otherwise.
  if (at) return dragging || rested_ns >= kCueRestNs;
  // Backwards the wreck is taken away and the vehicle made again, and its whole group with it: never
  // in the middle of a drag, and only once the playhead rested the longer time.
  return dragging || rested_ns < kCueRewindRestNs;
}

int FirstExplodeFrame(const std::vector<VehicleCue>& cues) {
  int first = -1;
  for (const VehicleCue& cue : cues) {
    if (cue.kind != VehicleCueKind::Explode) continue;
    if (first < 0 || cue.frame < first) first = cue.frame;
  }
  return first;
}

double ExplosionAgeSeconds(const std::vector<VehicleCue>& cues, double frame, int fps) {
  const int start = FirstExplodeFrame(cues);
  if (start < 0 || frame < static_cast<double>(start)) return -1.0;
  const int safe_fps = std::max(1, fps);
  return (frame - static_cast<double>(start)) / static_cast<double>(safe_fps);
}

}  // namespace gta6d
