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
  if (!vehicle || frame < actor.rides_from) return false;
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
    if (Item* edit = doc->EditItem(actor, "Take " + who->name + " out of the vehicle")) edit->rides = edit->seat = edit->rides_from = 0;
    return true;
  }
  const Item* car = ItemOf(doc->shot(), vehicle, ItemKind::Vehicle);
  if (!car || seat < 0 || seat >= kMostSeats) return false;
  if (who->rides == vehicle && who->seat == seat) return false;
  const std::string label = "Seat " + who->name + " in the " + car->name;
  const int had = RiderOn(doc->shot(), vehicle, seat, actor);
  if (had != 0) {
    if (Item* other = doc->EditItem(had, label, kGesture)) other->rides = other->seat = other->rides_from = 0;
  }
  if (Item* edit = doc->EditItem(actor, label, kGesture)) {
    // From the frame he rode from before, when he only changes seats or vehicles.
    if (edit->rides == 0) edit->rides_from = 0;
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
  if (Item* edit = doc->EditItem(actor, frame == 0 ? "In the vehicle from the start" : "In the vehicle from here")) edit->rides_from = frame;
  return true;
}

}  // namespace gta6d
