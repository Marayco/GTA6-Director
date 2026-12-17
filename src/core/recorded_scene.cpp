#include "core/recorded_scene.h"

#include <algorithm>
#include <cmath>

#include "core/drive_plan.h"
#include "core/ride.h"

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

std::vector<KeptOther> KeptOthers(const std::vector<OtherTrack>& tracks, const std::vector<BodySample>& path,
                                  const std::vector<GunSample>& gun) {
  std::vector<KeptOther> all;
  std::vector<bool> first;   // in the order of `all`
  for (const OtherTrack& track : tracks) {
    if (track.kit.empty()) continue;
    KeptOther kept;
    kept.track = &track;
    if (!track.vehicle && track.died >= 0) {
      // What it walked until it died: after that it lies where it fell.
      OtherTrack alive = track;
      alive.samples.erase(std::remove_if(alive.samples.begin(), alive.samples.end(),
                                         [&](const OtherSample& sample) { return sample.body.seconds > track.died; }),
                          alive.samples.end());
      kept.part = PlayablePart(alive);
    } else {
      kept.part = PlayablePart(track);
    }
    if (kept.part.empty()) continue;
    kept.nearest = Nearest(kept.part, path);
    const bool shot = track.key >= 0 && std::any_of(gun.begin(), gun.end(), [&](const GunSample& sample) {
                        return sample.target == track.key && (sample.aiming || sample.shooting);
                      });
    first.push_back(!track.vehicle && (shot || track.died >= 0));
    all.push_back(std::move(kept));
  }
  std::vector<size_t> order(all.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
    if (first[a] != first[b]) return static_cast<bool>(first[a]);
    return all[a].nearest < all[b].nearest;
  });
  std::vector<KeptOther> sorted;
  for (const size_t i : order) sorted.push_back(std::move(all[i]));
  all = std::move(sorted);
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
  Riding riding;
  if (item.kind == ItemKind::Actor && RidesAt(shot, item, static_cast<int>(std::floor(frame)), &riding)) {
    const Item* vehicle = ItemOf(shot, riding.vehicle);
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
    const std::vector<WalkBlock> blocks = WalkBlocksOf(item, fps, gaits);
    if (item.dies_at >= 0 && !blocks.empty()) return frame >= blocks.front().start;   // and lies where it fell
    for (const WalkBlock& block : blocks) {
      if (frame >= block.start && frame <= block.start + block.frames) return true;
    }
    return false;
  }
  return true;
}

}  // namespace gta6d
