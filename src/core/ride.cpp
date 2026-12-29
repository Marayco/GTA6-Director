#include "core/ride.h"

#include <algorithm>
#include <cmath>

#include "core/recorded_scene.h"
#include "core/timecode.h"

namespace gta6d {
namespace {

const Item* ItemOf(const Shot& shot, int id, ItemKind kind) {
  if (id == 0) return nullptr;
  for (const Item& item : shot.items) {
    if (item.id == id && item.kind == kind) return &item;
  }
  return nullptr;
}

}  // namespace

std::string SeatName(int seat) {
  switch (seat) {
    case 0: return "Driver's seat";
    case 1: return "Passenger seat";
    case 2: return "Back seat, left";
    case 3: return "Back seat, right";
    default: return "Seat " + std::to_string(std::max(0, seat) + 1);
  }
}

int CabinSeats(const std::vector<float>& heights) {
  int seats = 0;
  for (const float height : heights) {
    if (seats >= kMostSeats || !(std::fabs(height - heights.front()) < kCabinWithin)) break;
    ++seats;
  }
  return seats;
}

bool MaySit(int known, int seat, bool recorded) { return recorded || known <= 0 || seat < known; }

bool RideIsRecorded(const Shot& shot, const Item& actor, const Ride& ride) {
  if (actor.passing || actor.stands_in || actor.seat_body.has()) return true;
  const Item* vehicle = ItemOf(shot, ride.vehicle, ItemKind::Vehicle);
  return vehicle && std::any_of(vehicle->drives.begin(), vehicle->drives.end(), [&](const Drive& drive) {
           return !drive.take.empty() && !drive.name.empty() &&
                  std::any_of(actor.walks.begin(), actor.walks.end(), [&](const Walk& walk) { return IsTake(walk) && walk.name == drive.name; });
         });
}

const Item* VehicleRidden(const Shot& shot, const Item& actor) {
  if (actor.kind != ItemKind::Actor) return nullptr;
  return ItemOf(shot, actor.rides, ItemKind::Vehicle);
}

std::vector<Ride> RidesOf(const Item& actor) {
  std::vector<Ride> rides;
  if (actor.kind != ItemKind::Actor || actor.rides == 0) return rides;
  rides.push_back(Ride{actor.rides, actor.seat, actor.rides_from == 1 ? 0 : actor.rides_from, actor.rides_until});
  for (const Ride& ride : actor.later_rides) {
    if (rides.back().until < 0) break;
    rides.push_back(ride);
  }
  return rides;
}

bool SameSeatAtOnce(const Ride& a, const Ride& b) {
  if (a.vehicle != b.vehicle || a.seat != b.seat) return false;
  return !((a.until >= 0 && a.until <= b.from) || (b.until >= 0 && b.until <= a.from));
}

bool RidesAt(const Shot& shot, const Item& actor, int frame, Riding* out) {
  for (const Ride& ride : RidesOf(actor)) {
    if (frame < ride.from || (ride.until >= 0 && frame >= ride.until)) continue;
    const Item* vehicle = ItemOf(shot, ride.vehicle, ItemKind::Vehicle);
    if (!vehicle) return false;
    if (out) {
      out->vehicle = vehicle->id;
      out->seat = std::min(kMostSeats - 1, std::max(0, ride.seat));
    }
    return true;
  }
  return false;
}

bool RideNear(const Shot& shot, const Item& actor, int frame, Ride* out) {
  const std::vector<Ride> rides = RidesOf(actor);
  const Ride* chosen = nullptr;
  for (const Ride& ride : rides) {
    if (!ItemOf(shot, ride.vehicle, ItemKind::Vehicle)) continue;
    if (!chosen) chosen = &ride;   // the first, when he is in none and out of none by then
    if (frame >= ride.from) chosen = &ride;
  }
  if (!chosen) return false;
  if (out) *out = *chosen;
  return true;
}

bool RidesIn(const Item& actor, int vehicle) {
  if (vehicle == 0) return false;
  for (const Ride& ride : RidesOf(actor)) {
    if (ride.vehicle == vehicle) return true;
  }
  return false;
}

void SettleRides(Item* actor) {
  if (!actor) return;
  if (actor->rides == 0 && !actor->later_rides.empty()) {
    const Ride first = actor->later_rides.front();
    actor->later_rides.erase(actor->later_rides.begin());
    actor->rides = first.vehicle;
    actor->seat = first.seat;
    actor->rides_from = first.from;
    actor->rides_until = first.until;
  }
  if (actor->rides == 0) {
    actor->seat = actor->rides_from = 0;
    actor->rides_until = -1;
    actor->later_rides.clear();
    actor->seat_body = {};
    actor->seat_body_at = 0;
    return;
  }
  if (actor->rides_until >= 0 && actor->rides_until <= actor->rides_from) actor->rides_until = -1;
  int ends = actor->rides_until;
  size_t kept = 0;
  for (const Ride& ride : actor->later_rides) {
    if (ends < 0 || ride.vehicle <= 0 || ride.from < ends || (ride.until >= 0 && ride.until <= ride.from)) break;
    actor->later_rides[kept] = ride;
    actor->later_rides[kept].seat = std::min(kMostSeats - 1, std::max(0, ride.seat));
    ++kept;
    ends = ride.until;
  }
  actor->later_rides.resize(kept);
}

void KeepWalksInPlace(Item* actor, const std::vector<Ride>& before, const Shot* shot, bool own_places) {
  const std::vector<Ride> now = RidesOf(*actor);
  // Where it was recorded a take is played by WalkBlocks when it is the first walk after he got out of any vehicle, and, set apart
  // before, after every other time too.
  const auto as_recorded = [](const std::vector<Ride>& rides, const Walk& walk, const Walk* walk_before, bool apart) {
    return std::any_of(rides.begin(), rides.end(), [&](const Ride& ride) {
      return ride.until >= 0 && ride.until <= walk.start && (apart || !walk_before || ride.until > walk_before->start);
    });
  };
  // One recording gives a walk and the drive before it one name, and the walk begins as they get out, or another of that recording
  // does. None of its walks begins while they ride: over one they were put into the vehicle by hand.
  const auto one_begins = [&](const std::string& name, int from, int until) {
    return !name.empty() && std::any_of(actor->walks.begin(), actor->walks.end(), [&](const Walk& walk) {
      return IsTake(walk) && walk.name == name && walk.start >= from && walk.start < until;
    });
  };
  const auto of_its_recording = [&](const Walk& walk) {
    if (!shot) return true;
    return std::any_of(before.begin(), before.end(), [&](const Ride& ride) {
      if (ride.until < 0 || ride.until > walk.start) return false;
      if (ride.until == walk.start || one_begins(walk.name, ride.until, ride.until + 1)) return true;
      const Item* vehicle = ItemOf(*shot, ride.vehicle, ItemKind::Vehicle);
      return vehicle && !walk.name.empty() && !one_begins(walk.name, ride.from, ride.until) &&
             std::any_of(vehicle->drives.begin(), vehicle->drives.end(), [&](const Drive& drive) { return drive.name == walk.name; });
    });
  };
  for (size_t i = 0; i < actor->walks.size(); ++i) {
    Walk& walk = actor->walks[i];
    const Walk* walk_before = i > 0 ? &actor->walks[i - 1] : nullptr;
    if (!IsTake(walk) || walk.take.empty()) continue;
    const BodyKey& recorded = walk.take.front();
    const bool was = as_recorded(before, walk, walk_before, walk.apart);
    if (was && !as_recorded(now, walk, walk_before, walk.apart)) {
      if (walk.apart && (!own_places || !of_its_recording(walk))) continue;
      SetApart(&walk, MarkOf(*actor), MarkHeading(*actor), recorded.place, recorded.heading);
    } else if (!was && walk.apart && !actor->passing && as_recorded(now, walk, walk_before, false)) {
      // It begins there anyway, but for a performance after the ride: from where that leaves him, as before the ride went. Not of
      // somebody who went along: the recording itself gave their walks places of their own.
      WalkPoint place;
      float heading = 0;
      ApartFrom(walk, MarkOf(*actor), MarkHeading(*actor), &place, &heading);
      const float off = std::hypot(place[0] - recorded.place[0], place[1] - recorded.place[1], place[2] - recorded.place[2]);
      const double turned = std::remainder(static_cast<double>(heading) - recorded.heading, 6.283185307179586);
      if (off < 0.01f && std::fabs(turned) < 0.01) walk.apart = false;
    }
  }
}

void TakeEveryoneOff(Shot* shot, int vehicle) {
  if (vehicle == 0) return;
  for (Item& item : shot->items) {
    if (item.kind != ItemKind::Actor) continue;
    if (item.perch == vehicle) {
      item.perch = 0;
      item.perch_spot.clear();
    }
    const std::vector<Ride> before = RidesOf(item);
    std::vector<Ride> rides = before;
    const auto others = std::remove_if(rides.begin(), rides.end(), [&](const Ride& ride) { return ride.vehicle == vehicle; });
    if (others == rides.end()) continue;
    rides.erase(others, rides.end());
    item.rides = item.seat = item.rides_from = 0;
    item.rides_until = -1;
    item.later_rides = std::move(rides);
    SettleRides(&item);
    KeepWalksInPlace(&item, before, shot);
  }
}

void ThereAllAlong(Item* actor) {
  if (!actor->passing || !actor->walks.empty() || !RidesOf(*actor).empty()) return;
  actor->passing = false;
  actor->away.clear();
}

int RiderOn(const Shot& shot, int vehicle, int seat, int except) {
  if (vehicle == 0) return 0;
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Actor || item.id == except) continue;
    for (const Ride& ride : RidesOf(item)) {
      if (ride.vehicle == vehicle && ride.seat == seat) return item.id;
    }
  }
  return 0;
}

namespace {

// Everybody but `actor` who would be on the seat of `wants` at its time makes room, in the step under way: their ride there
// goes, or with `cut` only as much of it as is in the way.
void MakeRoom(Document* doc, int actor, const Ride& wants, bool cut, const std::string& label, const char* gesture, std::vector<MadeRoom>* others) {
  const auto in_the_way = [&](const Ride& ride) { return SameSeatAtOnce(ride, wants); };
  std::vector<int> on_it;
  for (const Item& item : doc->shot().items) {
    const std::vector<Ride> rides = RidesOf(item);
    if (item.id != actor && std::any_of(rides.begin(), rides.end(), in_the_way)) on_it.push_back(item.id);
  }
  for (const int id : on_it) {
    Item* other = doc->EditItem(id, label, gesture);
    if (!other) continue;
    MadeRoom room;
    room.actor = id;
    const std::vector<Ride> before = RidesOf(*other);
    std::vector<Ride> kept;
    for (Ride ride : before) {
      if (in_the_way(ride)) {
        if (cut && ride.from < wants.from) {
          ride.until = room.out = wants.from;
        } else if (cut && wants.until >= 0 && (ride.until < 0 || ride.until > wants.until)) {
          ride.from = room.in = wants.until;
        } else {
          continue;
        }
      }
      kept.push_back(ride);
    }
    other->rides = other->seat = other->rides_from = 0;
    other->rides_until = -1;
    other->later_rides = kept;
    SettleRides(other);
    KeepWalksInPlace(other, before, &doc->shot());
    ThereAllAlong(other);
    if (others) others->push_back(room);
  }
}

// The actor on the seat of `wants` at its time and no ride after, in one undo step.
bool TakeSeat(Document* doc, int actor, const Ride& wants, bool cut, std::vector<MadeRoom>* others) {
  constexpr char kGesture[] = "seat";
  const Item* who = ItemOf(doc->shot(), actor, ItemKind::Actor);
  const Item* car = ItemOf(doc->shot(), wants.vehicle, ItemKind::Vehicle);
  if (!who || !car || wants.seat < 0 || wants.seat >= kMostSeats) return false;
  const std::string label = "Seat " + who->name + " in the " + car->name;
  MakeRoom(doc, actor, wants, cut, label, kGesture, others);
  if (Item* edit = doc->EditItem(actor, label, kGesture)) {
    const std::vector<Ride> before = RidesOf(*edit);
    if (edit->rides != wants.vehicle || edit->seat != wants.seat) {
      edit->seat_body = {};   // recorded in another seat
      edit->seat_body_at = 0;
    }
    edit->rides = wants.vehicle;
    edit->seat = wants.seat;
    edit->rides_from = wants.from;
    edit->rides_until = wants.until;
    edit->later_rides.clear();
    KeepWalksInPlace(edit, before, &doc->shot());
    // In a seat, not on the vehicle's hood or roof (core/car_perch.h).
    edit->perch = 0;
    edit->perch_spot.clear();
  }
  doc->EndGesture();
  return true;
}

// When the actor is on the seat of his first ride, in one undo step; to the film's end, he rides no more after.
void TimeRide(Document* doc, int actor, int from, int until, const std::string& label, std::vector<MadeRoom>* others) {
  constexpr char kGesture[] = "ride-time";
  if (Item* edit = doc->EditItem(actor, label, kGesture)) {
    const std::vector<Ride> before = RidesOf(*edit);
    edit->rides_from = from;
    edit->rides_until = until;
    if (until < 0) edit->later_rides.clear();
    KeepWalksInPlace(edit, before, &doc->shot());
    const Ride wants{edit->rides, edit->seat, from, until};
    MakeRoom(doc, actor, wants, true, label, kGesture, others);
  }
  doc->EndGesture();
}

}  // namespace

std::string MadeRoomText(const Shot& shot, const std::vector<MadeRoom>& others, int fps) {
  std::vector<std::string> on_foot;
  std::string cut;
  for (const MadeRoom& one : others) {
    const Item* who = ItemOf(shot, one.actor, ItemKind::Actor);
    if (!who) continue;
    if (one.out < 0 && one.in < 0) on_foot.push_back(who->name);
    if (one.out >= 0) cut += " " + who->name + " gets out at " + FormatTimecode(one.out, fps) + ".";
    if (one.in >= 0) cut += " " + who->name + " gets in at " + FormatTimecode(one.in, fps) + ".";
  }
  std::string text;
  for (size_t i = 0; i < on_foot.size(); ++i) text += (i == 0 ? "" : i + 1 == on_foot.size() ? " and " : ", ") + on_foot[i];
  if (!text.empty()) text += on_foot.size() == 1 ? " is on foot again." : " are on foot again.";
  text += cut;
  return !text.empty() && text[0] == ' ' ? text.substr(1) : text;
}

bool SeatActor(Document* doc, int actor, int vehicle, int seat, std::vector<MadeRoom>* others) {
  const Item* who = ItemOf(doc->shot(), actor, ItemKind::Actor);
  if (!who) return false;
  if (vehicle == 0) {
    if (who->rides == 0) return false;
    if (Item* edit = doc->EditItem(actor, "Take " + who->name + " out of the vehicle")) {
      const std::vector<Ride> before = RidesOf(*edit);
      edit->rides = edit->seat = edit->rides_from = 0;
      edit->rides_until = -1;
      edit->later_rides.clear();
      edit->seat_body = {};
      edit->seat_body_at = 0;
      KeepWalksInPlace(edit, before, &doc->shot());
      ThereAllAlong(edit);
    }
    return true;
  }
  if (who->rides == vehicle && who->seat == seat && who->later_rides.empty()) return false;
  // From the frame he rode from before, and until he got out, when he only changes seats or vehicles.
  Ride wants{vehicle, seat, 0, -1};
  if (who->rides != 0) {
    wants.from = who->rides_from;
    wants.until = who->rides_until;
  }
  return TakeSeat(doc, actor, wants, false, others);
}

bool SeatActorDuring(Document* doc, int actor, int vehicle, int seat, int from, int until, std::vector<MadeRoom>* others) {
  const Item* who = ItemOf(doc->shot(), actor, ItemKind::Actor);
  if (!who || (until >= 0 && until <= from)) return false;
  const int last = std::max(0, doc->shot().length - 1);
  Ride wants{vehicle, seat, std::max(0, std::min(from, last)), until < 0 ? -1 : std::min(until, last)};
  if (wants.until <= wants.from) wants.until = -1;
  const bool has_it = who->rides == vehicle && who->seat == seat;
  if (has_it && who->later_rides.empty() && who->rides_from == wants.from && who->rides_until == wants.until) return false;
  return TakeSeat(doc, actor, wants, has_it, others);
}

bool SetRideStart(Document* doc, int actor, int frame, std::vector<MadeRoom>* others) {
  const Item* who = ItemOf(doc->shot(), actor, ItemKind::Actor);
  frame = std::max(0, std::min(frame, std::max(0, doc->shot().length - 1)));
  if (!who || !VehicleRidden(doc->shot(), *who) || who->rides_from == frame) return false;
  const int until = who->rides_until <= frame ? -1 : who->rides_until;
  TimeRide(doc, actor, frame, until, frame == 0 ? "In the vehicle from the start" : "In the vehicle from here", others);
  return true;
}

bool SetRideEnd(Document* doc, int actor, int frame, std::vector<MadeRoom>* others) {
  const Item* who = ItemOf(doc->shot(), actor, ItemKind::Actor);
  if (!who || !VehicleRidden(doc->shot(), *who)) return false;
  if (frame < 0) {
    frame = -1;
  } else {
    frame = std::min(frame, std::max(0, doc->shot().length - 1));
    if (frame <= who->rides_from) return false;
    if (!who->later_rides.empty() && frame >= who->later_rides.front().from) return false;
  }
  if (who->rides_until == frame) return false;
  TimeRide(doc, actor, who->rides_from, frame, frame < 0 ? "In the vehicle to the end" : "Out of the vehicle here", others);
  return true;
}

bool RideAgain(Document* doc, int actor, int vehicle, int seat, int from, int until, std::vector<MadeRoom>* others) {
  constexpr char kGesture[] = "ride-again";
  const Item* who = ItemOf(doc->shot(), actor, ItemKind::Actor);
  const Item* car = ItemOf(doc->shot(), vehicle, ItemKind::Vehicle);
  if (!who || !car || seat < 0 || seat >= kMostSeats || from < 0 || (until >= 0 && until <= from)) return false;
  const std::vector<Ride> rides = RidesOf(*who);
  if (rides.empty() || rides.back().until < 0 || rides.back().until > from) return false;
  const std::string label = who->name + " gets in the " + car->name + " again";
  const Ride wants{vehicle, seat, from, until};
  MakeRoom(doc, actor, wants, false, label, kGesture, others);
  if (Item* edit = doc->EditItem(actor, label, kGesture)) {
    edit->later_rides.push_back(wants);
    SettleRides(edit);
  }
  doc->EndGesture();
  return true;
}

OnPath OutBeside(const float floor[3], float heading, VehicleSize size, int seat) {
  seat = std::max(0, seat);
  const float width = size.width > 0 ? size.width : 1.9f;
  const float length = size.length > 0 ? size.length : 4.5f;
  // Its sides and its front: right (cos h, 0, -sin h), forward (-sin h, 0, -cos h).
  const float right[2] = {std::cos(heading), -std::sin(heading)};
  const float forward[2] = {-std::sin(heading), -std::cos(heading)};
  const bool left = seat % 2 == 0;
  const float out = (left ? -1.0f : 1.0f) * (width * 0.5f + kOutBeside);
  const float along = -(kFrontDoorBack + kRowBack * static_cast<float>(seat / 2)) * length;
  OnPath place;
  place.position = {floor[0] + right[0] * out + forward[0] * along, floor[1], floor[2] + right[1] * out + forward[1] * along};
  // Facing out of the door: a quarter turn to that side.
  constexpr float kQuarter = 1.5707963f;
  place.heading = heading + (left ? kQuarter : -kQuarter);
  return place;
}

namespace {

// Out of `vehicle`'s `seat` at `frame`: beside its door, where its track has it then.
WalkExit ExitOf(const Item& vehicle, int seat, int frame, const DriveTracks* tracks) {
  WalkExit exit;
  exit.frame = frame;
  float floor[3] = {vehicle.position[0], vehicle.position[1], vehicle.position[2]};
  float heading = vehicle.heading * 3.14159265f / 180.0f;
  const std::shared_ptr<const DriveTrack> track = tracks ? TrackOf(*tracks, vehicle.id) : nullptr;
  if (track && !track->poses.empty()) {
    const VehiclePose pose = TrackAt(*track, frame);
    floor[0] = pose.position[0];
    floor[1] = pose.position[1] - kVehicleRest;
    floor[2] = pose.position[2];
    heading = pose.heading;
  }
  const OnPath out = OutBeside(floor, heading, VehicleSizeOf(vehicle.kit), seat);
  exit.placed = true;
  exit.place = out.position;
  exit.heading = out.heading;
  return exit;
}

}  // namespace

WalkRestart RideRestart(const Shot& shot, const Item& actor, const DriveTracks* tracks) {
  WalkRestart restart;
  bool first = true;
  for (const Ride& ride : RidesOf(actor)) {
    if (ride.until < 0) break;
    WalkExit exit;
    exit.frame = ride.until;
    if (const Item* vehicle = ItemOf(shot, ride.vehicle, ItemKind::Vehicle)) exit = ExitOf(*vehicle, ride.seat, ride.until, tracks);
    if (first) {
      // The first ride's vehicle gone: no restart at all, as before there were later rides.
      if (!exit.placed) return restart;
      static_cast<WalkExit&>(restart) = exit;
      first = false;
    } else {
      restart.later.push_back(exit);
    }
  }
  return restart;
}

bool GetsOutThere(const Shot& shot, const Item& actor, const Ride& ride, int fps, const GaitTable& gaits, const WalkRestart& restart) {
  const Item* vehicle = ItemOf(shot, ride.vehicle, ItemKind::Vehicle);
  if (!vehicle || ride.until < 0 || !InScene(shot, *vehicle, ride.until - 1, fps, gaits)) return false;
  const auto door = [&](const WalkExit& exit) { return exit.frame == ride.until && exit.placed && !exit.stays; };
  const auto later = std::find_if(restart.later.begin(), restart.later.end(), door);
  if (!door(restart) && later == restart.later.end()) return true;
  const WalkPoint& out = door(restart) ? restart.place : later->place;
  const WalkPoint next = StandOf(actor, ride.until, fps, gaits, &restart).position;
  return std::hypot(next[0] - out[0], next[1] - out[1], next[2] - out[2]) <= kGetsInFrom;
}

}  // namespace gta6d
