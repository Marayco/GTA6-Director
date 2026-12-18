#pragma once

// What an actor holds in its hands, and cash on the floor around it.
//
// A prop is one of the game's own objects (Kerosene's data/objects.txt, each confirmed in GTA VI 1.0.2.1 with
// IS_MODEL_VALID), made by the host and fastened to a bone of the actor's hand at a fit measured in the game.
// Nothing here touches the game.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

class Document;

struct HandProp {
  const char* key;     // what the film keeps: "cash-stack"
  const char* name;    // what the editor shows: "Cash stack"
  const char* group;   // "Money", "Smoking"
  const char* model;   // the game's model name
};

// Every prop a hand can hold, in the order the editor lists them.
const std::vector<HandProp>& HandProps();
const HandProp* FindHandProp(std::string_view key);

// Where a prop sits: the bone it is fastened to, and its place and turn from that bone (metres and degrees, the
// bone's own axes, as ATTACH_ENTITY_TO_ENTITY takes them).
struct HandFit {
  const char* bone;
  float offset[3];
  float rotation[3];
};
HandFit FitFor(const HandProp& prop, bool left);

// A bill or a stack on the floor: across and along the actor's mark (metres, the mark's heading), turned on its own
// (radians), and its model. The same count always gives the same spread.
struct FloorCash {
  float across = 0, along = 0, turn = 0;
  const char* model = "";
};
inline constexpr int kMostFloorCash = 40;
std::vector<FloorCash> SpreadCash(int count);

struct Item;

// The weapon that has an actor's hand, by its label ("Kozlov KZ-59"); empty when the hand is free. A weapon's grip is
// in the right hand, and a long gun (anything but a pistol, a revolver, a melee weapon or a thrown one) has the left
// on its front too. A prop in a hand a weapon has is kept in the film but not
// made, and comes back with the weapon gone.
std::string WeaponInHand(const Item& actor, bool left);

// Puts a prop in an actor's hand (an empty key empties it), or sets how much cash lies around it: one undo step each.
// False when nothing changed, and for a prop in a hand a weapon has (WeaponInHand).
bool HoldInHand(Document* doc, int actor, bool left, const std::string& key, std::string_view gesture = {});
bool CashOnTheFloor(Document* doc, int actor, int count, std::string_view gesture = {});

}  // namespace gta6d
