#pragma once

// An actor in a vehicle's seat. A film's actor can ride in one of the film's vehicles (Item::rides, the
// vehicle's item; Item::seat; Item::rides_from, Item::rides_until): from that frame on he is in the seat and
// goes where the vehicle goes, before it he is where his mark and his walks have him, and from the frame he
// gets out at he stands beside the seat's door, his walks after it setting off from there (WalkRestart).
//
// Seats are counted from 0, the driver's; 1 is the one beside it, 2 behind the driver, 3 behind that one's
// neighbour, and on from there for what has more (a van, a bus). The game counts its own from -1.

#include <string>
#include <vector>

#include "core/drive_plan.h"
#include "core/film.h"
#include "core/vehicle_kinds.h"
#include "core/walk_plan.h"

namespace gta6d {

// More seats than this no vehicle is offered with.
inline constexpr int kMostSeats = 8;

// The cabin's seats among the places the game counts on a vehicle. GTA VI counts places on the roof, the
// bonnet and the boot as seats (a Banshee has 6 "seats", an Asterope 7), and nothing but where a ped sits
// tells them from the cabin's: there it sits as high as the driver, within kCabinWithin (measured
// 2026-12-16: a Banshee's two within 0.06 m, its other places 0.41 to 0.9 m higher; an Asterope's four
// within 0.04 m, the others 0.35 to 0.84 m higher). `heights`: how high a ped sat on each place, the
// driver's first. The cabin's seats are the driver's and those after it that are as high; never more
// than kMostSeats, and 1 at least when there is a height at all.
inline constexpr float kCabinWithin = 0.25f;
int CabinSeats(const std::vector<float>& heights);

// "Driver's seat", "Passenger seat", "Back seat, left", "Back seat, right", "Seat 5"...
std::string SeatName(int seat);

// The vehicle an actor rides in: the item of his shot, or null when he rides in none (or in what is no
// vehicle of the shot any more: it was removed).
const Item* VehicleRidden(const Shot& shot, const Item& actor);

struct Riding {
  int vehicle = 0;   // the vehicle's item
  int seat = 0;
};
// Whether the actor is in a seat at `frame`, and where.
bool RidesAt(const Shot& shot, const Item& actor, int frame, Riding* out = nullptr);

// The actor that has a seat of a vehicle (at any time of the film), `except` left out: its item, or 0.
int RiderOn(const Shot& shot, int vehicle, int seat, int except = 0);

// "Banshee, driver's seat", or "On foot".
std::string RideLabel(const Shot& shot, const Item& actor);

// Puts the actor on a seat of a vehicle of his shot for the whole film, in one undo step; who had the
// seat is on foot again. A vehicle of 0 puts him on foot. False, and no step, when nothing changes or
// there is no such actor, vehicle or seat.
bool SeatActor(Document* doc, int actor, int vehicle, int seat);
// The frame he is in the seat from. False when he rides in nothing or it is that frame already. A start at
// or after the frame he got out at has him ride to the end.
bool SetRideStart(Document* doc, int actor, int frame);
// The frame he is out of the seat from; below 0, he rides to the film's end. Never at or before the frame
// he gets in at, nor past the film's last frame. False when he rides in nothing or it is that frame already.
bool SetRideEnd(Document* doc, int actor, int frame);

// Where he stands once out of `seat` of a vehicle whose floor is at `floor` and that faces `heading`
// (radians) and is `size` big: kOutBeside out from its side by the seat's door (the even seats on the
// left, the driver's side; the odd on the right; the front doors kFrontDoorBack of its length behind its
// middle, each row behind them kRowBack further), facing out of the door. The game's own move out ends
// about there: from a Banshee's driver's seat 1.48 m out from its middle and 0.87 m back, facing out and
// back (measured 2026-12-16).
inline constexpr float kOutBeside = 0.4f;
inline constexpr float kFrontDoorBack = 0.18f;
inline constexpr float kRowBack = 0.22f;
OnPath OutBeside(const float floor[3], float heading, VehicleSize size, int seat);
// The restart an actor's ride gives his walks (core/walk_plan.h WalkRestart): from the frame he gets out
// at, beside the door of his seat where the vehicle is then, by its track in `tracks` (null, or none of
// it: on its mark). None (frame -1) when he rides to the end or in nothing.
WalkRestart RideRestart(const Shot& shot, const Item& actor, const DriveTracks* tracks);

}  // namespace gta6d
