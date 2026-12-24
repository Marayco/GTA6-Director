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

// How a hand closes round a prop. The game has a clip of each of these holds (GripFor): it bends the fingers round the
// thing and moves the hand's prop bone to where the thing goes.
enum class Grip { None, Bills, Cigarette, Joint, Cigar, Vape, Phone, Camera, Top, Rod, Microphone, WaterBottle, Bottle, Neck, Cup };

struct HandProp {
  const char* key;     // what the film keeps: "cash-stack"
  const char* name;    // what the editor shows: "Cash stack"
  const char* group;   // "Money", "Smoking"
  const char* model;   // the game's model name
  Grip grip = Grip::None;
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
// The same for a hand no grip has (the other hand has the one layer there is for it, or a gesture has it): fastened to the
// hand's own bone, where the grip would have the prop. The prop bone is no place for it then: the game's clips leave it
// anywhere, 0.6 m from the hand in some that people stand by.
HandFit FitWithoutGrip(const HandProp& prop, bool left);

// The game's clip that holds a prop, its first moment held still and only the hand's fingers and prop bone taken from it, so
// that the arm goes on with what it does. An empty dictionary for a prop that has none.
struct GripClip {
  std::string dict;
  const char* clip = "";
  float phase = 0;     // the moment of it, 0..1
};
GripClip GripFor(const HandProp& prop, bool left, bool woman);
// Whether a grip the game says is gone may be told to it once more, `since_ms` of the world's time after the last tell. Its
// word is not to be trusted on someone who walks. A tell in a film that stands lets the world run a moment, longer than
// this waits: asked without end, the world never stood again (the water ran, the actor ran on the spot). So twice there.
bool GripMayBeToldAgain(bool runs, double since_ms, int told_again);
// Whether a performance is one with such a thing in the hand (a drink's, a phone's), and not in the
// other hand by its name: its own fingers hold it then.
bool HoldsItself(const HandProp& prop, bool left, std::string_view performance);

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
