#include "core/recorded_scene.h"

#include <algorithm>
#include <cmath>

#include "core/drive_plan.h"

namespace gta6d {
namespace {

float Apart(const WalkPoint& a, const WalkPoint& b) {
  return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

// How near the track came to the way the person went, metres: every fifth of each is enough to tell.
float Nearest(const std::vector<BodySample>& part, const std::vector<BodySample>& path) {
  if (path.empty()) return 0;
  float nearest = 1e9f;
  const size_t step_part = std::max<size_t>(1, part.size() / 100);
  const size_t step_path = std::max<size_t>(1, path.size() / 200);
  for (size_t i = 0; i < part.size(); i += step_part) {
    for (size_t j = 0; j < path.size(); j += step_path) nearest = std::min(nearest, Apart(part[i].place, path[j].place));
  }
  return nearest;
}

const Item* ItemOf(const Shot& shot, int id) {
  for (const Item& item : shot.items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

}  // namespace

std::vector<BodySample> PlayablePart(const OtherTrack& track) {
  const float fastest = track.vehicle ? kVehicleFastest : kPersonFastest;
  std::vector<BodySample> best, piece;
  const auto done = [&] {
    const double length = piece.size() < 2 ? 0.0 : piece.back().seconds - piece.front().seconds;
    const double had = best.size() < 2 ? 0.0 : best.back().seconds - best.front().seconds;
    if (length > had) best = piece;
    piece.clear();
  };
  for (const OtherSample& sample : track.samples) {
    if (!track.vehicle && sample.seated) {
      done();
      continue;
    }
    if (!piece.empty()) {
      const BodySample& last = piece.back();
      const double gap = sample.body.seconds - last.seconds;
      if (!(gap > 0)) continue;   // not after the one before: left out
      if (gap > kOtherMostGap || Apart(sample.body.place, last.place) > fastest * gap) done();
    }
    piece.push_back(sample.body);
  }
  done();
  if (best.size() < 2 || best.back().seconds - best.front().seconds < kOtherLeastSeconds) best.clear();
  return best;
}

std::vector<KeptOther> KeptOthers(const std::vector<OtherTrack>& tracks, const std::vector<BodySample>& path) {
  std::vector<KeptOther> all;
  for (const OtherTrack& track : tracks) {
    if (track.kit.empty()) continue;
    KeptOther kept;
    kept.track = &track;
    kept.part = PlayablePart(track);
    if (kept.part.empty()) continue;
    kept.nearest = Nearest(kept.part, path);
    all.push_back(std::move(kept));
  }
  std::stable_sort(all.begin(), all.end(), [](const KeptOther& a, const KeptOther& b) { return a.nearest < b.nearest; });
  std::vector<KeptOther> out;
  int vehicles = 0, people = 0;
  for (KeptOther& kept : all) {
    int& count = kept.track->vehicle ? vehicles : people;
    if (count >= (kept.track->vehicle ? kMostKeptVehicles : kMostKeptPeople)) continue;
    ++count;
    out.push_back(std::move(kept));
  }
  return out;
}

bool InScene(const Shot& shot, const Item& item, double frame, int fps, const GaitTable& gaits) {
  const bool riding = item.kind == ItemKind::Actor && item.rides != 0 && frame >= item.rides_from &&
                      (item.rides_until < 0 || frame < item.rides_until);
  if (riding) {
    const Item* vehicle = ItemOf(shot, item.rides);
    if (vehicle && vehicle->kind == ItemKind::Vehicle) return InScene(shot, *vehicle, frame, fps, gaits);
  }
  if (!item.passing) return true;
  if (item.kind == ItemKind::Vehicle) {
    for (const DriveBlock& block : DriveBlocks(item, fps)) {
      if (frame >= block.start && frame <= block.start + block.frames) return true;
    }
    return false;
  }
  if (item.kind == ItemKind::Actor) {
    for (const WalkBlock& block : WalkBlocksOf(item, fps, gaits)) {
      if (frame >= block.start && frame <= block.start + block.frames) return true;
    }
    return false;
  }
  return true;
}

}  // namespace gta6d
