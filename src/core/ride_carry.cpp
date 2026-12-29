#include "core/ride_carry.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <utility>

#include "core/actor_copy.h"
#include "core/dress_times.h"
#include "core/drive_plan.h"
#include "core/film_io.h"
#include "core/pose_track.h"
#include "core/recorded_sky.h"
#include "core/ride.h"
#include "core/vehicle_cue.h"
#include "core/walk_plan.h"
#include "core/world_blasts.h"
#include "core/world_doors.h"
#include "core/world_things.h"

namespace gta6d {
namespace {

const Item* ItemOf(const Shot& shot, int id, ItemKind kind) {
  const auto at = std::find_if(shot.items.begin(), shot.items.end(), [&](const Item& item) { return item.id == id && item.kind == kind; });
  return at == shot.items.end() ? nullptr : &*at;
}

// A vehicle has one recorded drive: a recording takes the place of all it had. Null for none.
const Drive* RecordedOf(const std::vector<Drive>& drives) {
  const auto at = std::find_if(drives.begin(), drives.end(), [](const Drive& drive) { return !drive.take.empty(); });
  return at == drives.end() ? nullptr : &*at;
}

int EndOf(const Item& vehicle, const Drive& drive, int fps) {
  return drive.start + DriveTimes(vehicle, fps)[static_cast<size_t>(&drive - vehicle.drives.data())].frames;
}

// The keys from the frame `from` on, `by` later: not before the frame `least`, nor onto the last of those that stay. One at frame 0
// says how it is from the start, and stays.
template <typename Key>
void MoveKeys(std::vector<Key>* keys, int from, int by, int least) {
  const auto first = std::find_if(keys->begin(), keys->end(), [&](const Key& key) { return key.frame > 0 && key.frame >= from; });
  if (first == keys->end()) return;
  by = std::max(by, (first == keys->begin() ? least : std::prev(first)->frame + 1) - first->frame);
  for (auto key = first; key != keys->end(); ++key) key->frame += by;
}

// The same for what the gun does. What they did with it on foot in the frames they ride now goes: they get in with what they had in
// the hand as they did.
void MoveGun(Gunplay* gun, int from, int by, int least) {
  const int gets_in = std::max(0, from + by);
  const auto moved = [&](int frame) { return std::max(least, frame + by); };
  const auto ridden_now = [&](int frame) { return frame >= gets_in && frame < from; };
  std::vector<GunHeld> held;
  for (GunHeld one : gun->held) {
    one.frame = one.frame > 0 && one.frame >= from ? moved(one.frame) : std::min(one.frame, gets_in);
    while (!held.empty() && held.back().frame >= one.frame) held.pop_back();
    if (held.empty() || held.back().weapon != one.weapon || held.back().place != one.place) held.push_back(one);
  }
  gun->held = std::move(held);
  std::vector<GunAim> aims;
  for (GunAim one : gun->aims) {
    if (one.from >= from) {
      one.from = moved(one.from);
      one.until = moved(one.until);
    } else if (by < 0) {
      one.until = std::min(one.until, gets_in - 1);
    }
    if (one.until >= one.from) aims.push_back(one);
  }
  gun->aims = std::move(aims);
  const auto shot = [&](const GunShot& one) { return ridden_now(one.frame); };
  gun->shots.erase(std::remove_if(gun->shots.begin(), gun->shots.end(), shot), gun->shots.end());
  for (GunShot& one : gun->shots) one.frame = one.frame >= from ? moved(one.frame) : one.frame;
  gun->reloads.erase(std::remove_if(gun->reloads.begin(), gun->reloads.end(), ridden_now), gun->reloads.end());
  for (int& reload : gun->reloads) reload = reload >= from ? moved(reload) : reload;
}

// Those of `before` who go along when the recorded drive of `vehicle` begins `by` frames later, as they are then.
std::vector<Item> RidersThen(const Shot& before, const Item& vehicle, int by, int fps) {
  std::vector<Item> riders;
  for (const Item& item : before.items) {
    if (item.kind != ItemKind::Actor || !RidesIn(item, vehicle.id)) continue;
    riders.push_back(item);
    if (!CarryRider(&riders.back(), vehicle, by, fps)) riders.pop_back();
  }
  return riders;
}

}  // namespace

std::vector<VehicleCue> CarryRideCues(const Item& vehicle, const std::vector<Drive>& now, int fps) {
  const Drive *had = RecordedOf(vehicle.drives), *has = RecordedOf(now);
  std::vector<VehicleCue> cues;
  if (!had) return vehicle.cues;
  const int end = EndOf(vehicle, *had, fps);
  const int blown = had->blown < 0 ? -1 : had->start + static_cast<int>(std::lround(had->blown * static_cast<float>(fps)));
  for (VehicleCue cue : vehicle.cues) {
    const bool its = had->blown >= 0 && std::abs(cue.frame - blown) <= 1;
    if (!has && its) continue;
    if (has && (its || (cue.frame >= had->start && cue.frame <= end))) cue.frame += has->start - had->start;
    cues.push_back(cue);
  }
  SettleVehicleCues(&cues);
  return cues;
}

bool CarryRider(Item* actor, const Item& vehicle, int by, int fps) {
  const Drive* drive = RecordedOf(vehicle.drives);
  const std::vector<Ride> rides = RidesOf(*actor);
  if (!drive || rides.empty()) return false;
  const int end = EndOf(vehicle, *drive, fps);
  for (const Ride& ride : rides) {
    if (ride.vehicle != vehicle.id || ride.from >= end || (ride.until >= 0 && ride.until <= drive->start)) return false;
  }
  // In the vehicle from the film's start they sit there until it drives, and what they do then goes with the drive.
  const int got_in = actor->rides_from, out = rides.front().until;
  const int from = got_in > 0 ? got_in : drive->start;
  // Who got in does so in the film's second frame at the earliest, and nothing they do in the vehicle comes before that: let go at the
  // film's start and taken hold of again, the bar still finds what was before the ride apart from it.
  const int least = got_in > 0 ? 1 : 0;
  // A walk is before the ride also when it begins in it and is over before it is, as an earlier drag leaves the one to the vehicle.
  const std::vector<WalkBlock> blocks = WalkBlocksOf(*actor, fps, MeasuredGaits());
  size_t after = 0;   // the first walk that goes along
  int stays = 0;      // where those before it end
  for (; after < blocks.size(); ++after) {
    const int begins = blocks[after].start, ends = begins + blocks[after].frames;
    if (begins >= from && out >= 0 && (begins >= out || ends > out)) break;
    stays = std::max(stays, ends);
  }
  const int goes = after < blocks.size() ? blocks[after].start : -1;
  int on_foot = goes < 0 ? out : std::min(goes, out);   // again, below 0: never
  if (stays > on_foot) on_foot = goes;                  // over a walk they were put into the vehicle by hand
  if (on_foot >= 0) by = std::max(by, std::min(0, stays - on_foot));
  if (by == 0) return true;
  const auto move = [&](int* frame, int no_sooner) { *frame = std::max(no_sooner, *frame + by); };
  if (got_in > 0) actor->rides_from = std::max(1, (got_in == 1 && drive->start == 0 ? 0 : got_in) + by);
  if (actor->rides_until >= 0) move(&actor->rides_until, actor->rides_from + 1);
  for (Ride& ride : actor->later_rides) {
    move(&ride.from, least);
    if (ride.until >= 0) move(&ride.until, least);
  }
  if (actor->seat_body.has()) {
    // The movement's own clock: what of it would come before the film is left out.
    actor->seat_body.from += static_cast<float>(std::max(0, -(actor->seat_body_at + by))) / static_cast<float>(fps);
    move(&actor->seat_body_at, 0);
  }
  if (actor->dies_at > 0 && actor->dies_at >= from) move(&actor->dies_at, 1);
  for (; after < actor->walks.size(); ++after) move(&actor->walks[after].start, least);
  for (Away& gone : actor->away) {
    if (gone.from >= from && (gone.after_ride || gone.from > stays)) move(&gone.from, least);   // not one that begins as the walk before the ride ends
    if (gone.before_ride && gone.until == got_in) gone.until = actor->rides_from;
    else if (gone.until >= from && (gone.before_ride || gone.until > stays) && gone.until < kMostFilmFrames) move(&gone.until, least);
  }
  MoveGun(&actor->gun, from, by, least);
  const auto first = std::find_if(actor->clips.begin(), actor->clips.end(), [&](const Clip& clip) { return clip.start >= from; });
  if (first != actor->clips.end()) {
    const int free_from = first == actor->clips.begin() ? least : std::prev(first)->start + std::prev(first)->length;
    const int later = std::max(by, std::min(0, free_from - first->start));
    for (auto clip = first; clip != actor->clips.end(); ++clip) clip->start += later;
  }
  MoveKeys(&actor->faces, from, by, least);
  DressLaterFrom(actor, from, by);   // what they change into as they get in, on the seat or after it
  if (PoseFrames(actor->pose).size() > 1) {   // one alone is a pose over the whole film
    for (PoseTrack& track : actor->pose) MoveKeys(&track.keys, from, by, least);
  }
  return true;
}

void CarryRideCues(Document* doc, int vehicle, const std::vector<Drive>& now, const char* label, const char* gesture) {
  const Item *was = ItemOf(doc->ShotBefore(gesture), vehicle, ItemKind::Vehicle), *is = ItemOf(doc->shot(), vehicle, ItemKind::Vehicle);
  if (!was || !is) return;
  std::vector<VehicleCue> cues = CarryRideCues(*was, now, std::max(1, doc->film().fps));
  if (!(cues == is->cues)) doc->EditItem(vehicle, label, gesture)->cues = std::move(cues);
}

std::vector<int> CarryRiders(Document* doc, int vehicle, const std::vector<Drive>& now, const char* label, const char* gesture) {
  const int fps = std::max(1, doc->film().fps);
  const Shot& before = doc->ShotBefore(gesture);
  const Item *was = ItemOf(before, vehicle, ItemKind::Vehicle), *is = ItemOf(doc->shot(), vehicle, ItemKind::Vehicle);
  const Drive *had = was ? RecordedOf(was->drives) : nullptr, *last = is ? RecordedOf(is->drives) : nullptr, *has = RecordedOf(now);
  if (!had || !last || !has || has->start == last->start) return {};
  // All of them before the first edit, which may begin the step: from then on `before` is not the film before it.
  std::vector<Item> riders = RidersThen(before, *was, has->start - had->start, fps);
  std::vector<int> carried;
  for (Item& rider : riders) {
    const Item* actor = ItemOf(doc->shot(), rider.id, ItemKind::Actor);
    if (!actor) continue;
    const std::vector<Walk> walks = actor->walks;
    CarryBlasts(doc, rider.id, walks, rider.walks, label, gesture);
    CarryThings(doc, rider.id, walks, rider.walks, label, gesture);
    CarryDoors(doc, rider.id, walks, rider.walks, label, gesture);
    CarrySkies(doc, rider.id, walks, rider.walks, label, gesture);
    Item* edit = doc->EditItem(rider.id, label, gesture);
    edit->rides_from = rider.rides_from;
    edit->rides_until = rider.rides_until;
    edit->later_rides = rider.later_rides;
    edit->seat_body.from = rider.seat_body.from;
    edit->seat_body_at = rider.seat_body_at;
    carried.push_back(rider.id);
    PutShifted(edit, std::move(rider));
  }
  return carried;
}

int CarriedEnd(const Document& doc, int vehicle, const char* gesture, const PlanFor& plan_for) {
  const int fps = std::max(1, doc.film().fps);
  const Shot& before = doc.ShotBefore(gesture);
  const Item *was = ItemOf(before, vehicle, ItemKind::Vehicle), *is = ItemOf(doc.shot(), vehicle, ItemKind::Vehicle);
  const Drive *had = was ? RecordedOf(was->drives) : nullptr, *has = is ? RecordedOf(is->drives) : nullptr;
  if (!had || !has || has->start == had->start) return 0;
  const auto end_of = [&](const Item& actor) {
    const std::shared_ptr<const ActorPlan> plan = plan_for ? plan_for(actor) : nullptr;
    return std::max(ClipsEnd(actor.clips), WalksEnd(WalkBlocksOf(actor, fps, MeasuredGaits(), plan ? &plan->restart : nullptr)));
  };
  const int shown = static_cast<int>(before.SceneAt(before.length));
  int end = 0;
  for (const Item& rider : RidersThen(before, *was, has->start - had->start, fps)) {
    const Item *then = ItemOf(before, rider.id, ItemKind::Actor), *now = ItemOf(doc.shot(), rider.id, ItemKind::Actor);
    if (then && now) end = std::max(end, end_of(*now) - std::max(0, end_of(*then) - shown));
  }
  return end;
}

}  // namespace gta6d
