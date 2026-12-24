#pragma once

// What an actor does under their clips, for the whole film: one of the game's performances played over and over (Item::under),
// or, on one of the film's vehicles, the pose of their spot (core/car_perch.h). Their gestures are played on the upper body
// over it, so someone leans on a car and makes their point at the same time.

#include <string>
#include <vector>

#include "core/pose_track.h"

namespace gta6d {

struct Item;
struct Shot;
class Document;

// The performance's path of its own, or empty: none, and a vehicle's spot (if any) has its pose.
bool PutUnderneath(Document* doc, int actor, const std::string& path);   // empty: nothing. One undo step; false: as it was
// Whether an actor's gestures belong over something: they have a performance underneath, or sit or lean on a vehicle. Who stands
// on a roof has their whole body to dance with.
bool GesturesGoOver(const Item& actor);
// Whether a clip can be played on the upper body over that: a performance, but not one that is itself a way to be on a vehicle.
bool PlaysOver(const std::string& path);
// Every clip of the actor's that can be, is. Returns how many were not before.
int LayGesturesOver(Item* actor);
// What the lane underneath says: the performance's path, or the spot's name ("Lean back on the hood"); empty for neither.
std::string UnderneathOf(const Shot& shot, const Item& actor);
// Where in it the actor is at the film's `seconds`, 0 to 1. On a vehicle, two actors in one pose are at other moments of it.
double UnderneathPhase(const Item& actor, double seconds, float clip_seconds);

// Some of the game's own poses put one arm into the other: leaning back on a hood a man's hand is inside his elbow. The
// joints turned a little for it, over the pose; none for a pose that needs nothing.
const std::vector<JointTurn>& RoomForTheArms(const std::string& path);
// How much of that shows at a frame, 0 to 1: nothing in a gesture, which has the arms to itself. With `goes_over` (the film
// plays) it follows the game's own blend at a gesture's beginning and after its end; one that stands is posed whole.
float UnderneathShows(const Item& actor, double frame, int fps, bool goes_over);
// A pose with that under it: the person's own turns come after it, so a joint dragged by hand stays where it was put.
std::vector<JointTurn> WithRoom(const std::vector<JointTurn>& pose, const std::vector<JointTurn>& room, float shows);

}  // namespace gta6d
