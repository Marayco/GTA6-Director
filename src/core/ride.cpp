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

bool RidesAt(const Shot& shot, const Item& actor, int frame, Riding* out) {
  const Item* vehicle = VehicleRidden(shot, actor);
  if (!vehicle || frame < actor.rides_from || (actor.rides_until >= 0 && frame >= actor.rides_until)) return false;
  if (out) {
    out->vehicle = vehicle->id;
    out->seat = std::min(kMostSeats - 1, std::max(0, actor.seat));
  }
  return true;
}

int RiderOn(const Shot& shot, int vehicle, int seat, int except) {
  if (vehicle == 0) return 0;
  for (const Item& item : shot.items) {
    if (item.kind == ItemKind::Actor && item.id != except && item.rides == vehicle && item.seat == seat) return item.id;
  }
  return 0;
}

std::string RideLabel(const Shot& shot, const Item& actor) {
  const Item* vehicle = VehicleRidden(shot, actor);
  if (!vehicle) return "On foot";
  std::string seat = SeatName(actor.seat);
  if (!seat.empty() && seat[0] >= 'A' && seat[0] <= 'Z') seat[0] = static_cast<char>(seat[0] - 'A' + 'a');
  return vehicle->name + ", " + seat;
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
    }
    return true;
  }
  const Item* car = ItemOf(doc->shot(), vehicle, ItemKind::Vehicle);
  if (!car || seat < 0 || seat >= kMostSeats) return false;
  if (who->rides == vehicle && who->seat == seat) return false;
  const std::string label = "Seat " + who->name + " in the " + car->name;
  const int had = RiderOn(doc->shot(), vehicle, seat, actor);
  if (had != 0) {
    if (Item* other = doc->EditItem(had, label, kGesture)) {
      other->rides = other->seat = other->rides_from = 0;
      other->rides_until = -1;
    }
  }
  if (Item* edit = doc->EditItem(actor, label, kGesture)) {
    // From the frame he rode from before, and until he got out, when he only changes seats or vehicles.
    if (edit->rides == 0) {
      edit->rides_from = 0;
      edit->rides_until = -1;
    }
    edit->rides = vehicle;
    edit->seat = seat;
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
    if (edit->rides_until >= 0 && edit->rides_until <= frame) edit->rides_until = -1;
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
  }
  if (who->rides_until == frame) return false;
  if (Item* edit = doc->EditItem(actor, frame < 0 ? "In the vehicle to the end" : "Out of the vehicle here")) edit->rides_until = frame;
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

WalkRestart RideRestart(const Shot& shot, const Item& actor, const DriveTracks* tracks) {
  WalkRestart restart;
  const Item* vehicle = VehicleRidden(shot, actor);
  if (!vehicle || actor.rides_until < 0) return restart;
  restart.frame = actor.rides_until;
  float floor[3] = {vehicle->position[0], vehicle->position[1], vehicle->position[2]};
  float heading = vehicle->heading * 3.14159265f / 180.0f;
  const std::shared_ptr<const DriveTrack> track = tracks ? TrackOf(*tracks, vehicle->id) : nullptr;
  if (track && !track->poses.empty()) {
    const VehiclePose pose = TrackAt(*track, restart.frame);
    floor[0] = pose.position[0];
    floor[1] = pose.position[1] - kVehicleRest;
    floor[2] = pose.position[2];
    heading = pose.heading;
  }
  const OnPath out = OutBeside(floor, heading, VehicleSizeOf(vehicle->kit), actor.seat);
  restart.placed = true;
  restart.place = out.position;
  restart.heading = out.heading;
  return restart;
}

}  // namespace gta6d
