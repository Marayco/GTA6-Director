#include "core/actor_copy.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include "core/act_clips.h"
#include "core/away.h"
#include "core/dress_times.h"
#include "core/performance.h"
#include "core/pose_track.h"
#include "core/ride.h"
#include "core/take_gun.h"
#include "core/vehicle_kinds.h"

namespace gta6d {

namespace {
constexpr float kBesideAVehicle = 0.35f;   // metres from its sides to the middle of one who stands there
}  // namespace

WalkPoint BesideOffset(const Item& actor) {
  // He looks along (-sin h, 0, -cos h); his right, with y up, is (cos h, 0, -sin h). One who was
  // never turned has no facing of the film's: x is as good a side as any.
  const float h = actor.faced ? actor.heading * 3.14159265f / 180.0f : 0.0f;
  return {std::cos(h) * kCopyApart, 0.0f, -std::sin(h) * kCopyApart};
}

Item CopyOfActor(const Item& actor, const WalkPoint& offset) {
  Item copy = actor;
  copy.id = 0;
  copy.name.clear();
  copy.tape = 0;
  copy.hidden = false;
  copy.locked = false;
  copy.stands_in = false;
  // One actor a spot of a vehicle (core/car_perch.h): the copy stands beside its source's mark instead.
  copy.perch = 0;
  copy.perch_spot.clear();
  // Nor two on a seat (core/ride.h). What was recorded after a ride goes along with the mark from here on.
  const std::vector<Ride> rides = RidesOf(copy);
  copy.rides = copy.seat = copy.rides_from = 0;
  copy.rides_until = -1;
  copy.later_rides.clear();
  AwayWithoutRides(&copy, rides);
  KeepWalksInPlace(&copy, rides);
  ThereAllAlong(&copy);
  copy.seat_body = {};
  copy.seat_body_at = 0;
  for (int i = 0; i < 3; ++i) copy.position[i] = actor.position[i] + offset[static_cast<size_t>(i)];
  for (Walk& walk : copy.walks) {
    for (WalkPoint& point : walk.points) {
      for (size_t i = 0; i < 3; ++i) point[i] += offset[i];
    }
  }
  return copy;
}

std::string FreeActorName(const Shot& shot) {
  for (int n = 1;; ++n) {
    const std::string name = "Actor " + std::to_string(n);
    const bool used = std::any_of(shot.items.begin(), shot.items.end(),
                                  [&](const Item& item) { return item.kind == ItemKind::Actor && item.name == name; });
    if (!used) return name;
  }
}

CopiedActors CopyActorsOut(const Shot& shot, std::vector<Item> actors, int fps) {
  CopiedActors copied;
  copied.actors = std::move(actors);
  copied.fps = std::max(1, fps);
  copied.length = shot.length;
  for (const Item& item : shot.items) {
    Item known;
    known.id = item.id;
    known.kind = item.kind;
    known.name = item.name;
    known.kit = item.kit;
    copied.around.push_back(std::move(known));
  }
  return copied;
}

void ToFrameRate(Item* actor, int from_fps, int to_fps) {
  if (from_fps <= 0 || to_fps <= 0 || from_fps == to_fps) return;
  const auto now = [&](int frame) {
    return frame < 0 ? frame : static_cast<int>(std::lround(static_cast<double>(frame) * to_fps / from_fps));
  };
  // Two keys closer than a frame of the slower film are one: the later says how it goes on.
  const auto one_a_frame = [](auto* keys) {
    for (size_t i = 1; i < keys->size();) {
      if ((*keys)[i].frame == (*keys)[i - 1].frame) {
        keys->erase(keys->begin() + static_cast<std::ptrdiff_t>(i) - 1);
      } else {
        ++i;
      }
    }
  };
  for (Clip& clip : actor->clips) {
    const int end = now(clip.start + clip.length);
    clip.start = now(clip.start);
    clip.length = std::max(1, end - clip.start);
  }
  const std::vector<Walk> walks = actor->walks;
  AwayToFrameRate(actor, from_fps, to_fps);
  DressToFrameRate(actor, from_fps, to_fps);
  for (Walk& walk : actor->walks) {
    walk.start = now(walk.start);
    for (GaitKey& key : walk.gait_keys) key.at = std::max(1, now(key.at));
  }
  for (FaceKey& key : actor->faces) key.frame = now(key.frame);
  one_a_frame(&actor->faces);
  const double slower = static_cast<double>(from_fps) / to_fps;
  for (PoseTrack& track : actor->pose) {
    for (PoseKey& key : track.keys) {
      key.frame = now(key.frame);
      for (KeyBend& bend : key.bends) {   // told a frame, and there are more or fewer of them now
        bend.in_slope *= static_cast<float>(slower);
        bend.out_slope *= static_cast<float>(slower);
      }
    }
    one_a_frame(&track.keys);
  }
  GunToFrameRate(&actor->gun, walks, actor->walks, from_fps, to_fps);
  actor->dies_at = now(actor->dies_at);
}

void Relink(Item* actor, const std::function<int(int)>& now) {
  const auto link = [&now](int* id) {
    if (*id != 0) *id = now(*id);
  };
  link(&actor->aim_target);
  link(&actor->killed_by);
  for (GunAim& aim : actor->gun.aims) link(&aim.target);
  for (GunShot& shot : actor->gun.shots) link(&shot.target);
  std::vector<Clip> kept;
  for (Clip& clip : actor->clips) {
    std::string act;
    int partner = 0;
    if (ParseActClip(clip.label, &act, &partner)) {
      partner = now(partner);
      if (partner == 0) continue;
      clip.label = ActClipLabel(act, partner);
    }
    kept.push_back(std::move(clip));
  }
  actor->clips = std::move(kept);
}

WalkPoint FreeOffset(const Shot& shot, const std::vector<Item>& actors, WalkPoint offset) {
  if (actors.empty()) return offset;
  const WalkPoint step = BesideOffset(actors.front());
  const auto stands_in_one = [&] {
    for (const Item& item : shot.items) {
      if (!item.marked || (item.kind != ItemKind::Actor && item.kind != ItemKind::Vehicle)) continue;
      for (const Item& actor : actors) {
        if (item.kind == ItemKind::Vehicle) {
          const float at[3] = {actor.position[0] + offset[0], actor.position[1] + offset[1], actor.position[2] + offset[2]};
          if (std::fabs(at[1] - item.position[1]) < 2.0f &&
              OnVehicleFootprint(at, item.position, item.heading * 3.14159265f / 180.0f, VehicleSizeOf(item.kit), kBesideAVehicle)) {
            return true;
          }
          continue;
        }
        const float x = actor.position[0] + offset[0] - item.position[0];
        const float y = actor.position[1] + offset[1] - item.position[1];
        const float z = actor.position[2] + offset[2] - item.position[2];
        if (std::hypot(x, z) < kCopyApart * 0.6f && std::fabs(y) < 1.5f) return true;
      }
    }
    return false;
  };
  for (int i = 0; i < 200 && stands_in_one(); ++i) {
    for (size_t axis = 0; axis < 3; ++axis) offset[axis] += step[axis];
  }
  return offset;
}

std::vector<int> PasteActors(Document* doc, const CopiedActors& copied, const WalkPoint& offset,
                             const std::function<std::string(const Shot&, const Item&)>& name, std::string_view label,
                             std::string_view gesture) {
  const int fps = std::max(1, doc->film().fps);
  std::vector<int> made;
  for (const Item& actor : copied.actors) {
    Item copy = CopyOfActor(actor, offset);
    ToFrameRate(&copy, copied.fps, fps);
    copy.name = name(doc->shot(), copy);
    made.push_back(doc->AddCopy(std::move(copy), label, gesture, false));
  }
  // Those pasted with it by their new ids; an item of the shot it was copied in as long as it is that one still: another
  // film has other items under the same ids.
  const auto now = [&](int id) {
    for (size_t i = 0; i < made.size(); ++i) {
      if (copied.actors[i].id == id) return made[i];
    }
    for (const Item& known : copied.around) {
      if (known.id != id) continue;
      for (const Item& item : doc->shot().items) {
        if (item.id == id && item.kind == known.kind && item.name == known.name && item.kit == known.kit) return id;
      }
    }
    return 0;
  };
  int end = 0;
  for (const int id : made) {
    Item* item = doc->EditItem(id, label, gesture);
    if (!item) continue;
    Relink(item, now);
    end = std::max(end, ClipsEnd(item->clips));
    if (!item->walks.empty()) end = std::max(end, doc->shot().length + 1);   // how long a walk is, the game's gaits say
  }
  const int source = static_cast<int>(std::lround(static_cast<double>(copied.length) * fps / std::max(1, copied.fps)));
  if (end > doc->shot().length && source > doc->shot().length) {
    if (Shot* shot = doc->EditShot(label, gesture)) shot->length = source;
  }
  return made;
}

int ClipsEnd(const std::vector<Clip>& clips) {
  int end = 0;
  for (const Clip& clip : clips) end = std::max(end, clip.start + clip.length);
  return end;
}

int FirstStart(const Item& actor) {
  int first = -1;
  const auto take = [&first](int start) { first = first < 0 ? start : std::min(first, start); };
  for (const Clip& clip : actor.clips) take(clip.start);
  for (const Walk& walk : actor.walks) take(walk.start);
  for (const FaceKey& key : actor.faces) take(key.frame);
  // A pose at one frame is one over the whole film: only one that moves has a time.
  if (PoseFrames(actor.pose).size() > 1) {
    for (const PoseTrack& track : actor.pose) {
      for (const PoseKey& key : track.keys) take(key.frame);
    }
  }
  return first;
}

int ShiftPerformances(Item* actor, int delta, int fps) {
  const int first = FirstStart(*actor);
  if (first < 0) return 0;
  // Never before the film's start: the first of them stops there, and the rest keep their places
  // from it, so what he does keeps its own timing.
  int moved = std::max(delta, -first);
  // The death goes along, or the body dropped in the middle of the walk. One who is dead from the start stays so, and who dies on a
  // seat dies there: a ride keeps to its vehicle's drive.
  const std::vector<Ride> rides = RidesOf(*actor);
  const bool falls = actor->dies_at > 0 && std::none_of(rides.begin(), rides.end(), [&](const Ride& ride) {
    return actor->dies_at >= ride.from && (ride.until < 0 || actor->dies_at < ride.until);
  });
  if (falls) {
    // It stops at the end of the last ride before it, and a frame into the film: further, it was one on the seat or from the start,
    // and stayed there when the walk went back.
    int least = 1;
    for (const Ride& ride : rides) {
      if (ride.until >= 0 && ride.until <= actor->dies_at) least = std::max(least, ride.until);
    }
    moved = std::max(moved, least - actor->dies_at);
  }
  if (moved == 0) return 0;
  ShiftDress(actor, moved, fps);
  for (Clip& clip : actor->clips) clip.start += moved;
  for (Walk& walk : actor->walks) walk.start += moved;
  ShiftAway(actor, moved);
  for (FaceKey& key : actor->faces) key.frame += moved;
  if (PoseFrames(actor->pose).size() > 1) ShiftPose(&actor->pose, moved);
  if (falls) actor->dies_at += moved;
  return moved;
}

void PutShifted(Item* actor, Item shifted) {
  actor->clips = std::move(shifted.clips);
  actor->walks = std::move(shifted.walks);
  actor->away = std::move(shifted.away);
  actor->dress_at = std::move(shifted.dress_at);
  actor->dress_tied = std::move(shifted.dress_tied);
  actor->gun = std::move(shifted.gun);
  actor->faces = std::move(shifted.faces);
  actor->pose = std::move(shifted.pose);
  actor->dies_at = shifted.dies_at;
}

std::vector<Clip> CopyClips(const std::vector<Clip>& clips, int first, int last) {
  const int count = static_cast<int>(clips.size());
  if (first > last) std::swap(first, last);
  if (first < 0 || last >= count) return {};
  std::vector<Clip> copied(clips.begin() + first, clips.begin() + last + 1);
  const int from = copied.front().start;
  for (Clip& clip : copied) {
    clip.start -= from;
    // Where a stride was locked to the ground is the track's own, not the performance's.
    clip.rate = 1.0f;
    clip.moment = -1.0;
  }
  return copied;
}

int CopiedSpan(const std::vector<Clip>& copied) {
  if (copied.empty()) return 0;
  int first = copied.front().start;
  for (const Clip& clip : copied) first = std::min(first, clip.start);
  return ClipsEnd(copied) - first;
}

int PasteClips(std::vector<Clip>* clips, const std::vector<Clip>& copied, int at, int shot_length, std::vector<int>* placed) {
  int count = 0;
  std::vector<int> starts;   // where each one went, -1 for none: indices shift as later ones go in
  for (const Clip& one : copied) {
    Clip clip = one;
    clip.start = at + one.start;
    const int index = PlaceClip(clips, clip, shot_length);
    starts.push_back(index >= 0 ? (*clips)[static_cast<size_t>(index)].start : -1);
    count += index >= 0 ? 1 : 0;
  }
  if (placed) {
    placed->clear();
    for (const int start : starts) {
      int index = -1;
      for (size_t i = 0; start >= 0 && i < clips->size(); ++i) {
        if ((*clips)[i].start == start) index = static_cast<int>(i);
      }
      placed->push_back(index);
    }
  }
  return count;
}

}  // namespace gta6d
