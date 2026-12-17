#pragma once

// Customising a film vehicle (the Vehicle page's Customise): what the game offers a vehicle, slot by slot, as its
// mod shop lists it, with the parts named and
// the paints in the order of the colour wheel; and a look with one part changed. The look itself is the film's
// (Item::parts, core/vehicle_parts.h), fitted on the vehicle whenever it is made. Nothing here knows the game.

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/film.h"
#include "core/vehicle_parts.h"

namespace gta6d {

// A part the game offers in a slot.
struct ShopPart {
  uint32_t item = 0;
  std::string name;          // the game's English name for it, cleaned (CleanPartName); empty when it has none
  bool colour = false;       // a paint: r, g and b are its colour as the game gives it
  uint8_t r = 0, g = 0, b = 0;
};

// One of the vehicle's slots and what the game offers in it.
struct ShopSlot {
  uint32_t slot = 0;
  std::vector<ShopPart> parts;   // the game's order; a slot of colours in the colour wheel's (SortByColour)
};

// What the game offers a vehicle: its slots of a look (LookSlots' order), each with what goes in it.
struct VehicleShop {
  bool ready = false;        // read from the game
  std::string note;          // while not ready: why (not made yet, reading, not this build)
  std::string kit;           // the film item's kit it was read for: another model or version is read anew
  std::vector<ShopSlot> slots;
  const ShopSlot* Find(uint32_t slot) const;
};
using VehicleShopPtr = std::shared_ptr<const VehicleShop>;

// The game's English names of parts: the P lines of data/vehicle_parts.txt (P|item hash, hex|name; Kerosene's, from
// the game's files). Other lines are passed over.
class PartNames {
 public:
  void Load(std::string_view text);
  const std::string* Find(uint32_t item) const;
  size_t size() const { return names_.size(); }

 private:
  std::unordered_map<uint32_t, std::string> names_;
};

// A name as the game files have it, without their markup: "Multispoke 10~case_lower~s~case_end~ SUV Rims" is
// "Multispoke 10s SUV Rims".
std::string CleanPartName(std::string_view raw);

// A colour in words, as a person would say it: "Dark Red", "Pale Blue", "Silver", "Muted Green".
std::string ColourWords(uint8_t r, uint8_t g, uint8_t b);
// "#8B1E1E".
std::string ColourHex(uint8_t r, uint8_t g, uint8_t b);

// What a part is called on the page: its name; a paint whose name is a number in a list ("Paint 57") by its colour
// ("Dark Red"); a part with no name by its slot and its place in the slot's list ("Spoiler 3"). `index` is its place
// in the slot's list from 0.
std::string PartLabel(const ShopPart& part, uint32_t slot, size_t index);
// What the part `item` of a slot is called: "None" for an empty slot, "Its own" for one the slot does not offer (the
// game's pick when it made the vehicle).
std::string PartLabelIn(const ShopSlot* slot, uint32_t item);

// The item a look has in a slot; 0 for none.
uint32_t PartIn(const std::vector<VehiclePart>& look, uint32_t slot);
// The look with `item` in `slot` (0: the slot empty), the parts in LookSlots' order.
std::vector<VehiclePart> WithPart(const std::vector<VehiclePart>& look, uint32_t slot, uint32_t item);

// Whether every part offered in the slot is a colour (a paint slot): such a slot is never left empty.
bool ColourSlot(const ShopSlot& slot);
// The parts in the order of the colour wheel: the greys from black to white first, then the hues from red round to
// pink, each from dark to light. Parts that are no colour keep their order, after the colours.
void SortByColour(std::vector<ShopPart>* parts);
// The colour part nearest a colour (by a distance that weighs green most, as the eye does), or null with none.
const ShopPart* NearestColour(const std::vector<ShopPart>& parts, uint8_t r, uint8_t g, uint8_t b);

// Whether a part's label, its slot's name or its colour words hold every word of `query` (case not counted); an
// empty query holds for every part.
bool PartMatches(const ShopPart& part, uint32_t slot, size_t index, std::string_view query);

}  // namespace gta6d
