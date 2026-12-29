#pragma once

// An actor in a vehicle's seat. A film's actor can ride in one of the film's vehicles (Item::rides, the
// vehicle's item; Item::seat; Item::rides_from, Item::rides_until): from that frame on he is in the seat and
// goes where the vehicle goes, before it he is where his mark and his walks have him, and from the frame he
// gets out at he stands beside the seat's door, his walks after it setting off from there (WalkRestart).
//
// Seats are counted from 0, the driver's; 1 is the one beside it, 2 behind the driver, 3 behind that one's
// neighbour, and on from there for what has more (a van, a bus). The game counts its own from -1.

#include <cstdint>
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
// Whether somebody may be put on `seat` of a vehicle whose cabin has `known` seats (CabinSeats; 0: not counted yet). One they
// were `recorded` on is there, whatever was counted: the count comes out lower for a vehicle on a slope, and the places in the
// bed of a pickup or in the back of a van are none of its cabin's. By hand only the cabin's seats are given.
bool MaySit(int known, int seat, bool recorded);
// Whether that ride of the actor's comes from a recording, and not from a seat given by hand. Films say it since the first
// recordings: of the people around and of who stands in for the person's character by themselves (Item::passing, stands_in),
// of an actor a take was recorded for by the movement on the seat or by the name it has in common with the vehicle's drive.
bool RideIsRecorded(const Shot& shot, const Item& actor, const Ride& ride);

// Whether the game took somebody onto a seat it was told to put them on. The ones in a cabin it always does. One that they were
// recorded on and that the cabin's count does not have, it may not: then they are fastened to the vehicle where they sat
// (core/vehicle_place.h), and never left behind on their feet.
class SeatLook {
 public:
  static constexpr int kTellAgain = 3, kGiveUp = 10;   // ticks after it was told
  static constexpr int kLooksEvery = 30;               // ... and once they sat
  enum class Do { Nothing, Tell, Fasten };
  static bool MayBeRefused(int known, int seat) { return seat >= 4 || (known > 0 && seat >= known); }

  // With each tick somebody is to be on `seat` of `vehicle` (any number of it), from the tick after the game was told.
  // `sits`: it has them there; `taken`: it has somebody else there; `refused`: it did not take the last one it was told to put
  // on that seat of such a vehicle.
  Do Tick(uint64_t vehicle, int seat, bool sits, bool taken, bool refused) {
    if (vehicle != vehicle_ || seat != seat_) *this = SeatLook(vehicle, seat);
    if (sits) {
      sat_ = true;
      ticks_ = 0;
      return Do::Nothing;
    }
    ++ticks_;
    // Put out of it again, they are told onto it as long as that may help.
    if (taken || (sat_ && ticks_ <= 2 * kLooksEvery)) return ticks_ % kLooksEvery == 0 ? Do::Tell : Do::Nothing;
    if (refused || ticks_ >= kGiveUp) return Do::Fasten;
    return ticks_ == kTellAgain ? Do::Tell : Do::Nothing;
  }
  SeatLook() = default;

 private:
  SeatLook(uint64_t vehicle, int seat) : vehicle_(vehicle), seat_(seat) {}
  uint64_t vehicle_ = 0;
  int seat_ = -1;
  int ticks_ = 0;
  bool sat_ = false;
};

// "Driver's seat", "Passenger seat", "Back seat, left", "Back seat, right", "Seat 5"...
std::string SeatName(int seat);

// The vehicle an actor rides in (his first ride): the item of his shot, or null when he rides in none (or
// in what is no vehicle of the shot any more: it was removed).
const Item* VehicleRidden(const Shot& shot, const Item& actor);

// Each time he rides, the first (Item::rides) and the later ones (Item::later_rides), in order; none when he
// is on foot all along. In it from the film's second frame is in it from the start: nobody sees the vehicle go without him for one
// frame when the bar of its drive was let go at the start (core/ride_carry.h).
std::vector<Ride> RidesOf(const Item& actor);
// Whether two would sit on one seat at one time; one after the other they can have the same.
bool SameSeatAtOnce(const Ride& a, const Ride& b);
// The ride that matters at `frame`: the one he is in then, else the last he got out of by then, else the
// first. False when he rides in none of the shot's vehicles.
bool RideNear(const Shot& shot, const Item& actor, int frame, Ride* out);
// Whether he rides in the vehicle at any time of the film.
bool RidesIn(const Item& actor, int vehicle);
// Brings an actor's rides in order (Item::later_rides): a later ride needs one before it that ends before
// it begins, and an end after its own start or none (the last only); one that is not so is left out, with
// those after it. A first ride left empty takes the first later one's place.
void SettleRides(Item* actor);
// Some of the rides he had (`before`) are not his any more, or end at another time: a recorded walk that was where it was
// recorded for having come after one stays there (Walk::apart), and does not go on from the end of the walk before that ride. For
// everything that takes a ride away or changes its end, in the same step.
// A walk that had a place of its own before goes back to that with a ride somebody gave the actor by hand, and stays where it was
// recorded only for a ride of its own recording, as the walks and the drives in `shot` tell; without a shot for any ride.
// `own_places`: whether such walks are looked at at all. And one that was only set apart for this is no more once it is the first
// after a ride again.
void KeepWalksInPlace(Item* actor, const std::vector<Ride>& before, const Shot* shot = nullptr, bool own_places = true);
// For a vehicle that leaves the shot, before it does and in the same step: everyone's rides in it go, and who is on it is
// so no more. Each keeps their other rides. A ride left in what is gone would take those after it along when the film is read.
void TakeEveryoneOff(Shot* shot, int vehicle);
// One of a recording's street (Item::passing) whom the person took off their seat or copied, in the same step: with no walk and no
// ride left nothing tells when they were there, so from now on they are in the scene all along, as anybody put into the film is,
// and no recording's any more. Who has one left is there while it plays, as before.
void ThereAllAlong(Item* actor);

struct Riding {
  int vehicle = 0;   // the vehicle's item
  int seat = 0;
};
// Whether the actor is in a seat at `frame`, and where.
bool RidesAt(const Shot& shot, const Item& actor, int frame, Riding* out = nullptr);

// The actor that has a seat of a vehicle (at any time of the film), `except` left out: its item, or 0.
int RiderOn(const Shot& shot, int vehicle, int seat, int except = 0);

// One who made room for another on a seat (the calls below): out of it from the frame `out` now, or in it only from
// `in`; -1 for both: their ride there is over altogether.
struct MadeRoom {
  int actor = 0;
  int out = -1;
  int in = -1;
};
// It in words: "Ann and Bob are on foot again. Cem gets out at 00:00:02:00." Empty for nobody.
std::string MadeRoomText(const Shot& shot, const std::vector<MadeRoom>& others, int fps);

// Puts the actor on a seat of a vehicle of his shot, in one undo step: for the whole film, or for the time of
// his (first) ride when he rides already. Everybody who would be on it at that time too (SameSeatAtOnce) loses
// that ride and keeps their others. A vehicle of 0 puts him on foot. His later rides (Item::later_rides) are
// over either way. False, and no step, when nothing changes or there is no such actor, vehicle or seat.
// `others`, here and below: gets who made room.
bool SeatActor(Document* doc, int actor, int vehicle, int seat, std::vector<MadeRoom>* others = nullptr);
// The same from the frame `from` until `until` (below 0: to the end), both kept inside the film. On the seat he
// has, it changes when he is on it, as the two below do. False, too, for an end that is not after the start.
bool SeatActorDuring(Document* doc, int actor, int vehicle, int seat, int from, int until, std::vector<MadeRoom>* others = nullptr);
// The frame he is in the seat from (his first ride). False when he rides in nothing or it is that frame
// already. A start at or after the frame he got out at has him ride to the end, and rides no more after.
// Whoever else has the seat then makes room, in the same step: they keep what is before his ride, or after it.
bool SetRideStart(Document* doc, int actor, int frame, std::vector<MadeRoom>* others = nullptr);
// The frame he is out of the seat from (his first ride); below 0, he rides to the film's end, and rides no
// more after. Never at or before the frame he gets in at, nor past the film's last frame, nor at or after the
// frame his next ride begins. False when he rides in nothing or it is that frame already. The others make room
// as for SetRideStart.
bool SetRideEnd(Document* doc, int actor, int frame, std::vector<MadeRoom>* others = nullptr);

// One more ride after his last (Item::later_rides), in one undo step: in `vehicle`'s `seat` from `from` until
// `until` (-1: to the end). False, and no step, when he rides in nothing yet, his last ride does not end by
// `from`, the end is not after the start, or there is no such vehicle or seat; who has the seat then is out of
// it (SeatActor).
bool RideAgain(Document* doc, int actor, int vehicle, int seat, int from, int until, std::vector<MadeRoom>* others = nullptr);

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
// The restart an actor's rides give his walks (core/walk_plan.h WalkRestart): from each frame he gets out
// at, beside the door of his seat where the vehicle is then, by its track in `tracks` (null, or none of
// it: on its mark). None (frame -1) when he rides to the end or in nothing.
WalkRestart RideRestart(const Shot& shot, const Item& actor, const DriveTracks* tracks);
// Somebody gets in and out by themselves no further than this from the vehicle, metres.
inline constexpr float kGetsInFrom = 15.0f;
// Whether they can be seen to get out as `ride` ends: the vehicle is in the scene up to then, and the film has them no further than
// kGetsInFrom from its door from then on. One lost sight of in a car that drove on rides in it until they are seen again, wherever
// that is: they did not get out there. `restart`: the actor's (RideRestart).
bool GetsOutThere(const Shot& shot, const Item& actor, const Ride& ride, int fps, const GaitTable& gaits, const WalkRestart& restart);

}  // namespace gta6d
