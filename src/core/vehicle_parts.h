#pragma once

// A vehicle's look in GTA VI: its paint, livery, roof, wheels, lights, plates and the rest are mod items of the
// game's item database, one in each of the slots its model has, which the game picks when it makes a vehicle
// (Kerosene's research, src/vehcustom.cpp and src/vehshop.cpp; GTA VI has no GTA V colour setter). So a vehicle
// made again comes in other colours, and a recorded one in others than it was driven in: the film keeps the
// items a vehicle had (Item::parts) and fits them each time it is made. Nothing here knows the game.

#include <cstdint>
#include <vector>

#include "core/film.h"

namespace gta6d {

// A slot of a vehicle's look and its name (the slot's hash is the joaat of that name in the game's
// _common/modtypes; the list is Kerosene's data/vehicle_parts.txt for build 1.0.2.1, MIT): every slot but its
// Performance ones (engine, brakes, gearbox, suspension...: how it drives, not how it looks) and its Advanced ones
// but Dirt and Wear (damage scale, spec level, rental, wear lock...: a state, not a look, and not tried in the game).
// The groups a mod shop puts its slots in (Kerosene's, from the game files), in the order the Vehicle page's
// Customise shows them. Condition is the Advanced group's Dirt and Wear.
enum class LookGroup : uint8_t { Paint, Wheels, Body, Lights, Interior, Plates, Emergency, Condition };
constexpr int kLookGroups = 8;
const char* LookGroupName(LookGroup group);

struct LookSlot {
  uint32_t slot = 0;
  const char* name = "";
  LookGroup group = LookGroup::Body;
};
const std::vector<LookSlot>& LookSlots();
// Its name, or null for a slot that is no slot of a look.
const char* LookSlotName(uint32_t slot);
// The slot of a look with that hash, or null.
const LookSlot* FindLookSlot(uint32_t slot);
// Whether the game says what is in the slot when asked. The factory paint, the interior's colours and the rims' colours
// always read back empty, whatever was put on: what was fitted there has to be remembered.
bool SlotReadsBack(uint32_t slot);

// What the game answers for a slot: the item in it, 0 for none, the slot's own hash back when it cannot say,
// and all bits for a vehicle that is not there any more. Whether that is an item.
inline bool KnownPart(uint32_t slot, uint32_t answer) { return answer != 0 && answer != slot && answer != 0xFFFFFFFFu; }

// A vehicle's look as read, slot by slot (its slots that hold an item; the others are empty), in the order of
// LookSlots: the parts of `answers` (one answer a slot of LookSlots, in that order).
std::vector<VehiclePart> LookOf(const std::vector<uint32_t>& answers);

// What to do to a vehicle whose look is `now` for it to be `wanted`: in each slot that differs, what is there
// comes off and the wanted item goes on (the game's mod shop does it so); a part in a slot `wanted` leaves
// empty comes off. Nothing for the same look.
struct PartChange {
  uint32_t slot = 0;
  uint32_t remove = 0;   // 0: nothing to take off
  uint32_t fit = 0;      // 0: nothing to put on
};
std::vector<PartChange> PartChanges(const std::vector<VehiclePart>& wanted, const std::vector<VehiclePart>& now);

}  // namespace gta6d
