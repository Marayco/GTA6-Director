#include "core/ride.h"

#include <algorithm>
#include <cmath>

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

const Item* VehicleRidden(const Shot& shot, const Item& actor) {
  if (actor.kind != ItemKind::Actor) return nullptr;
  return ItemOf(shot, actor.rides, ItemKind::Vehicle);
}

std::vector<Ride> RidesOf(const Item& actor) {
  std::vector<Ride> rides;
  if (actor.kind != ItemKind::Actor || actor.rides == 0) return rides;
  rides.push_back(Ride{actor.rides, actor.seat, actor.rides_from, actor.rides_until});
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

bool SeatActor(Document* doc, int actor, int vehicle, int seat) {
  constexpr char kGesture[] = "seat";
  const Item* who = ItemOf(doc->shot(), actor, ItemKind::Actor);
  if (!who) return false;
  if (vehicle == 0) {
    if (who->rides == 0) return false;
    if (Item* edit = doc->EditItem(actor, "Take " + who->name + " out of the vehicle")) {
      edit->rides = edit->seat = edit->rides_from = 0;
      edit->rides_until = -1;
      edit->later_rides.clear();
      edit->seat_body = {};
      edit->seat_body_at = 0;
    }
    return true;
  }
  const Item* car = ItemOf(doc->shot(), vehicle, ItemKind::Vehicle);
  if (!car || seat < 0 || seat >= kMostSeats) return false;
  if (who->rides == vehicle && who->seat == seat && who->later_rides.empty()) return false;
  const std::string label = "Seat " + who->name + " in the " + car->name;
  const int had = RiderOn(doc->shot(), vehicle, seat, actor);
  if (had != 0) {
    if (Item* other = doc->EditItem(had, label, kGesture)) {
      // Out of every ride on that seat; his others are kept.
      std::vector<Ride> rides = RidesOf(*other);
      rides.erase(std::remove_if(rides.begin(), rides.end(), [&](const Ride& ride) { return ride.vehicle == vehicle && ride.seat == seat; }),
                  rides.end());
      other->rides = other->seat = other->rides_from = 0;
      other->rides_until = -1;
      other->later_rides = rides;
      SettleRides(other);
    }
  }
  if (Item* edit = doc->EditItem(actor, label, kGesture)) {
    // From the frame he rode from before, and until he got out, when he only changes seats or vehicles.
    if (edit->rides == 0) {
      edit->rides_from = 0;
      edit->rides_until = -1;
    }
    if (edit->rides != vehicle || edit->seat != seat) {
      edit->seat_body = {};   // recorded in another seat
      edit->seat_body_at = 0;
    }
    edit->rides = vehicle;
    edit->seat = seat;
    edit->later_rides.clear();
    // In a seat, not on the vehicle's hood or roof (core/car_perch.h).
    edit->perch = 0;
    edit->perch_spot.clear();
  }
  doc->EndGesture();
  return true;
}

bool SetRideStart(Document* doc, int actor, int frame) {
  const Item* who = ItemOf(doc->shot(), actor, ItemKind::Actor);
  frame = std::max(0, std::min(frame, std::max(0, doc->shot().length - 1)));
  if (!who || !VehicleRidden(doc->shot(), *who) || who->rides_from == frame) return false;
  if (Item* edit = doc->EditItem(actor, frame == 0 ? "In the vehicle from the start" : "In the vehicle from here")) {
    edit->rides_from = frame;
    if (edit->rides_until >= 0 && edit->rides_until <= frame) {
      edit->rides_until = -1;
      edit->later_rides.clear();
    }
  }
  return true;
}

bool SetRideEnd(Document* doc, int actor, int frame) {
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
  if (Item* edit = doc->EditItem(actor, frame < 0 ? "In the vehicle to the end" : "Out of the vehicle here")) {
    edit->rides_until = frame;
    if (frame < 0) edit->later_rides.clear();
  }
  return true;
}

bool RideAgain(Document* doc, int actor, int vehicle, int seat, int from, int until) {
  constexpr char kGesture[] = "ride-again";
  const Item* who = ItemOf(doc->shot(), actor, ItemKind::Actor);
  const Item* car = ItemOf(doc->shot(), vehicle, ItemKind::Vehicle);
  if (!who || !car || seat < 0 || seat >= kMostSeats || from < 0 || (until >= 0 && until <= from)) return false;
  const std::vector<Ride> rides = RidesOf(*who);
  if (rides.empty() || rides.back().until < 0 || rides.back().until > from) return false;
  const std::string label = who->name + " gets in the " + car->name + " again";
  while (const int had = RiderOn(doc->shot(), vehicle, seat, actor)) {
    Item* other = doc->EditItem(had, label, kGesture);
    if (!other) return false;
    std::vector<Ride> theirs = RidesOf(*other);
    theirs.erase(std::remove_if(theirs.begin(), theirs.end(), [&](const Ride& ride) { return ride.vehicle == vehicle && ride.seat == seat; }),
                 theirs.end());
    other->rides = other->seat = other->rides_from = 0;
    other->rides_until = -1;
    other->later_rides = theirs;
    SettleRides(other);
  }
  if (Item* edit = doc->EditItem(actor, label, kGesture)) {
    edit->later_rides.push_back(Ride{vehicle, seat, from, until});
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

}  // namespace gta6d
