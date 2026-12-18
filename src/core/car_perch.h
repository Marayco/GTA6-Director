#pragma once

// An actor on one of the film's vehicles: a spot of the vehicle (its hood, its trunk, its roof, beside it), the
// game's own pose for it
// (data/performances.txt, "On a car"), and where on the vehicle the actor is fastened for it.
//
// The game's poses for a vehicle are made for a ped that stands on the ground in front of the spot: the clip's origin
// is on the ground and the body sits (or leans, or stands) at a height over it that is the clip's own (`made_for`, the
// height of what it sits or stands on). So an actor is fastened to the vehicle with its origin where the clip's origin
// would be, raised by as much as the vehicle's surface there is higher than the clip was made for. Measured in the game
// on a Cavalcade XL (hood 1.26 m, roof 1.84 m) and a Tailgater S (trunk 1.07 m), 2026-12-18. Nothing here knows the
// game: the vehicle's shape comes from lines the host casts down onto it.
//
// A vehicle's own frame: `along` its length (forward +), `across` (right +), `up` from the ground under it.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

struct Item;
struct Shot;
class Document;

// Where on the vehicle a kind of spot is.
enum class PerchWhere : uint8_t { Front, Back, Roof, RoofEdge, Side };

struct PerchKind {
  const char* key;        // as the film keeps it: "hood"
  const char* name;       // "Sit on the hood"
  const char* chip;       // the picture's label of its spot: "Hood"
  const char* man;        // the performance for a man
  const char* woman;      // for a woman; empty: the man's
  PerchWhere where;
  bool on_top;            // on the vehicle (raised to its surface there), or on the ground beside it
  float in;               // metres from the edge into the vehicle (below 0: out from it)
  float shift;            // metres along from the roof's middle (Roof, RoofEdge, Side)
  float made_for;        // the height of what the pose sits or stands on, over the clip's origin
  float turn;             // radians from the vehicle's forward, turning left seen from above
  float lowest, highest;  // the heights of the vehicle's surface there it is offered for
  int side;               // +1 the vehicle's right, -1 its left, 0 neither
};

const std::vector<PerchKind>& PerchKinds();
const PerchKind* FindPerch(const std::string& key);

// A vehicle's shape as lines down onto it tell.
struct VehicleShape {
  bool known = false;
  float front = 0;        // its front edge, along
  float back = 0;         // its back edge, along (below 0)
  float side = 0;         // its body's half width, at a door's height
  float hood = 0;         // the hood's top, kPerchIn in from the front edge (0: none there)
  float trunk = 0;        // a trunk's top, kPerchIn in from the back edge (0: none: a hatch or a van's back)
  float roof = 0;         // the roof's top
  float roof_along = 0;   // the roof's middle, along
  float roof_length = 0;  // how long its top is, along
  float roof_side = 0;    // its top's half width
  float origin_up = 0;    // the vehicle's origin over the ground under it
};

// How far in from an edge the hood and the trunk are read: where a pose that sits there sits.
inline constexpr float kPerchIn = 0.35f;

// The shape from lines straight down along the vehicle's middle and across its roof. `along[i]` is the height the line
// at `along_from + i * along_step` met the vehicle at (below 0: it met nothing of it); `across[i]` the height at
// `i * across_step` to the right of the middle, at the roof's middle. `side` is the body's half width (lines from the
// sides), `origin_up` its origin over the ground.
VehicleShape ShapeFromLines(const std::vector<float>& along, float along_from, float along_step, const std::vector<float>& across,
                            float across_step, float side, float origin_up);

// The height of the vehicle's surface where a kind's pose sits or stands (its hood, its trunk, its roof), or of the
// thing it leans on; 0 when the vehicle has none there.
float PerchSurface(const PerchKind& kind, const VehicleShape& shape);
// Whether a vehicle of that shape has the spot.
bool PerchFits(const PerchKind& kind, const VehicleShape& shape);

// Where the actor is fastened for it: its ped's origin in the vehicle's frame, from the vehicle's origin (across,
// along, up), given how far a ped's origin is over its feet, and how it is turned (radians, as PerchKind::turn).
struct PerchPlace {
  float across = 0;
  float along = 0;
  float up = 0;
  float turn = 0;
};
PerchPlace PlaceOn(const PerchKind& kind, const VehicleShape& shape, float feet_below);

// Where the spot is shown in the picture: on the vehicle's surface where the pose sits, or on the ground where it
// stands; in the vehicle's frame (across, along, up over the ground).
void PerchMarker(const PerchKind& kind, const VehicleShape& shape, float out[3]);

// The pose of a kind for an actor: the woman's for a woman, when it has one.
std::string PerchPose(const PerchKind& kind, bool woman);

// A point of the vehicle's frame (across, along, up over the ground) in the world, for a vehicle whose ground under
// its origin is `ground` and that faces `heading` (radians, the film's: facing h it looks along (-sin h, 0, -cos h)).
void PerchToWorld(const float local[3], const float ground[3], float heading, float out[3]);

// The film's vehicle an actor is on (Item::perch), or null: none, or one no longer in the shot.
const Item* VehiclePerchedOn(const Shot& shot, const Item& actor);
// The actor on a spot of a vehicle (an item), other than `except`; 0: nobody.
int PercherOn(const Shot& shot, int vehicle, const std::string& spot, int except = 0);
// Puts an actor on a spot of the film's vehicle (vehicle 0: off it, back on its mark), one undo step, or a part of
// `gesture`. One already on that spot goes back to its mark; a ride the actor had ends. False when nothing changed.
bool PerchActor(Document* doc, int actor, int vehicle, const std::string& spot, std::string_view gesture = {});
// "On foot", or "Banshee, sit on the hood".
std::string PerchLabel(const Shot& shot, const Item& actor);

}  // namespace gta6d
