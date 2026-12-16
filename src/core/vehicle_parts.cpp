#include "core/vehicle_parts.h"

#include <algorithm>

namespace gta6d {

const std::vector<LookSlot>& LookSlots() {
  static const std::vector<LookSlot> slots = {
    {0x975AC445u, "Rims"},
    {0x70CC453Cu, "Wheel Size"},
    {0x011A656Du, "Wheel Size (Front)"},
    {0xF58F0E57u, "Wheel Size (Rear)"},
    {0x39D5E253u, "Rim Size"},
    {0xC603838Cu, "Rim Size (Front)"},
    {0x8CBB1281u, "Rim Size (Rear)"},
    {0xAFF34718u, "Wheel Width"},
    {0x5B3D6626u, "Wheel Width (Front)"},
    {0x3E67C803u, "Wheel Width (Rear)"},
    {0x22102152u, "Camber"},
    {0xF75A745Au, "Camber (Front)"},
    {0x96C92330u, "Camber (Rear)"},
    {0x2709D15Cu, "Track Width"},
    {0x45331854u, "Track Width (Front)"},
    {0x7C20A488u, "Track Width (Rear)"},
    {0x6132676Bu, "Rim Offset"},
    {0x53C722E4u, "Rim Offset (Front)"},
    {0x3DB98196u, "Rim Offset (Rear)"},
    {0x8B99C9BCu, "Wheel Spacing"},
    {0xE2CC7268u, "Wheel Spacing (Front)"},
    {0x79259AC6u, "Wheel Spacing (Rear)"},
    {0x5DABD1FEu, "Ride Height (Front)"},
    {0xD2BA6A19u, "Ride Height (Rear)"},
    {0x90C4FF07u, "Tires"},
    {0x113E14BBu, "Tires (Rear)"},
    {0x17937B6Au, "Tire Sidewall"},
    {0x892F1B11u, "Tire Tread"},
    {0x40665BB5u, "Tire Grip"},
    {0xBCBDA116u, "Tire Removal"},
    {0x1E262ED5u, "Tire Lettering"},
    {0x07BE9004u, "Center Caps"},
    {0x9A861297u, "Rim Cap Stickers"},
    {0x607F6345u, "Rim Livery"},
    {0xE3BFB1ACu, "Rim Colorway"},
    {0x9377C44Bu, "Factory Rims"},
    {0x69916BD7u, "Rim Paint Type"},
    {0x814A6407u, "Brake Discs"},
    {0xE2F7859Bu, "Calipers"},
    {0xDDB76582u, "Caliper Stickers"},
    {0xEC1EC086u, "Caliper Angle (Front)"},
    {0x13A1A102u, "Caliper Angle (Rear)"},
    {0x7280F71Fu, "Brake Sets"},
    {0xFDB508CBu, "Primary Paint"},
    {0x96853611u, "Secondary Paint"},
    {0x5A3D8325u, "Pearlescent / Third Paint"},
    {0xE2A9482Fu, "Fourth Paint"},
    {0xCA4430C4u, "Fifth Paint"},
    {0x6111A819u, "Primary Premix"},
    {0x0EE0D415u, "Secondary Premix"},
    {0xAF7C31ECu, "Third Premix"},
    {0x6B7CD98Du, "Fourth Premix"},
    {0xFCC27E2Bu, "Fifth Premix"},
    {0x45080836u, "Factory Paint"},
    {0x1B060A0Cu, "Paint Type"},
    {0x805D8F10u, "Livery / Wrap"},
    {0x46268FEEu, "Livery Layer 2"},
    {0xD2D6ADDCu, "Trim"},
    {0xCA4AD6F8u, "Stickers"},
    {0x22C10B34u, "Sticker"},
    {0xFA976E8Fu, "Partner Tags"},
    {0x316CE5E1u, "Boat Name"},
    {0x1A98695Du, "Boat Number"},
    {0xCBA0B672u, "Boat Number Removal"},
    {0x578DE5E6u, "Sign Colour"},
    {0x0DE015EAu, "Emergency Number"},
    {0xD73595A6u, "Flight Number"},
    {0x2F888063u, "Taxi Number"},
    {0x9DC13F7Cu, "Train Number"},
    {0x62193769u, "Bus Route Signs"},
    {0x87367F06u, "Dealer Window Banner"},
    {0x6C5A65DFu, "Dealer Price Sticker"},
    {0x0E13A5CBu, "Dealer Window Sticker"},
    {0xA8729566u, "Headlight Stickers"},
    {0x39352203u, "Outboard Stickers"},
    {0x7FB0F9CCu, "Train Route Signs"},
    {0x655AFDAEu, "Truck Back Stickers"},
    {0x573F2FF0u, "Warning Stickers"},
    {0x5D86BFB4u, "L Plate"},
    {0xB341236Fu, "Side Window Stickers"},
    {0xAE6293FDu, "Windscreen Stickers"},
    {0x574AC2CDu, "Rear Window Stickers"},
    {0x6AE72F96u, "Sun Strip"},
    {0x9128A436u, "Rear Window Decal (Pickup)"},
    {0x12E67559u, "Rear Window Decal (Small)"},
    {0x9D8534A4u, "Rear Window Decal (Medium)"},
    {0x90F3C780u, "Rear Window Decal (Large)"},
    {0x24976C6Bu, "Rear Window Decal (Full)"},
    {0x129C95B7u, "Bike Colorway"},
    {0xF7BA2819u, "Bike Engine Colorway"},
    {0xA111027Au, "Bike Exhaust Colorway"},
    {0x19B52CA7u, "Bike Trim Colorway"},
    {0xEE4632B2u, "Boat Paint Layout"},
    {0x32E44EFBu, "Aero Cover Stickers"},
    {0x2B768E01u, "Badge Stickers"},
    {0x97B2584Cu, "Spoiler Stickers"},
    {0xD1588A4Au, "Sticker Pack"},
    {0x659DA09Bu, "Hood"},
    {0xB55E9119u, "Trunk"},
    {0xE7A4B1F5u, "Front Bumper"},
    {0x8D48FD33u, "Rear Bumper"},
    {0xA0E3AB7Fu, "Side Skirts"},
    {0x8CB81681u, "Spoiler"},
    {0xEF9F3DC2u, "Fenders"},
    {0xBC96A7E5u, "Roof"},
    {0x87C4912Bu, "Doors"},
    {0xF6A0EA1Cu, "Aero"},
    {0xEE6777A4u, "Aerials"},
    {0x7057084Cu, "Bull Bars"},
    {0x661831ADu, "Snorkel"},
    {0x8D608FF1u, "Towing"},
    {0x1C9DD6FEu, "Truck Bed"},
    {0xD450D996u, "Cargo"},
    {0x6A3DB192u, "Curb Feelers"},
    {0x3F7F3587u, "Badges"},
    {0xA49E0F7Du, "Plaques"},
    {0x80116E55u, "Exhaust"},
    {0x2A1B3FE0u, "Exhaust Flames"},
    {0x232D2B5Fu, "Exterior Props"},
    {0x63E56DDFu, "Bodywork"},
    {0xA657751Cu, "Chassis"},
    {0x11AF89BAu, "Styling"},
    {0xBF7DCC43u, "Windows"},
    {0xE03DFE17u, "Factory Suspension"},
    {0x5A6D7716u, "Factory Truck Bed"},
    {0x1E614435u, "Headlights"},
    {0x439FDDACu, "Rim Lights"},
    {0x253270ABu, "Roof Lights"},
    {0x4149E54Fu, "Bed Lights"},
    {0x1EAD7C99u, "Headlight Tint"},
    {0x95786AEBu, "Tail Light Tint"},
    {0xA3F3538Au, "Searchlight"},
    {0x75139CD6u, "Window Tint (Front)"},
    {0x1466F110u, "Windscreen Tint"},
    {0x312AAB15u, "Window Tint (Rear)"},
    {0x40C38113u, "Rear Windscreen Tint"},
    {0x8148C386u, "Window Tint Layout"},
    {0xA008B82Cu, "Window Tint 1"},
    {0x8ECA95B0u, "Window Tint 2"},
    {0xA6C3459Du, "Window Tint 3"},
    {0x8FA5BFC6u, "Factory Window Tint"},
    {0x216993EAu, "Interior"},
    {0xF977AF0Du, "Seats"},
    {0x74D5E091u, "Steering Wheel"},
    {0x6EFC5677u, "Steering Wheel Stickers"},
    {0x4C41A65Eu, "Steering Rack"},
    {0x172FEB5Au, "Speakers"},
    {0x6E24E5B7u, "Radio"},
    {0xAC89920Du, "Interior Props"},
    {0xFC3062ECu, "Door Props"},
    {0x3C382D35u, "Engine Bay Colorway"},
    {0xFB653F49u, "Engine Bay Layout"},
    {0x7E462AECu, "Interior Colorway"},
    {0x3957BE3Fu, "Interior Layout"},
    {0x8C570222u, "Tracker"},
    {0x290F4879u, "Sirens"},
    {0x89FF4ACFu, "Interior Sirens"},
    {0x3DF45510u, "Light Bar"},
    {0x6BB95519u, "Siren Sound"},
    {0xA622A940u, "Plate Text"},
    {0x5F2AC772u, "Plate Style"},
    // Of its Advanced group only these two: how worn and how dirty it looks (a Wear item fitted live, 2026-12-16).
    {0x18824E6Bu, "Dirt"},
    {0x75939B79u, "Wear"},
  };
  return slots;
}

const char* LookSlotName(uint32_t slot) {
  for (const LookSlot& one : LookSlots()) {
    if (one.slot == slot) return one.name;
  }
  return nullptr;
}

std::vector<VehiclePart> LookOf(const std::vector<uint32_t>& answers) {
  std::vector<VehiclePart> look;
  const std::vector<LookSlot>& slots = LookSlots();
  for (size_t i = 0; i < slots.size() && i < answers.size(); ++i) {
    if (KnownPart(slots[i].slot, answers[i])) look.push_back({slots[i].slot, answers[i]});
  }
  return look;
}

std::vector<PartChange> PartChanges(const std::vector<VehiclePart>& wanted, const std::vector<VehiclePart>& now) {
  const auto in = [](const std::vector<VehiclePart>& look, uint32_t slot) {
    for (const VehiclePart& part : look) {
      if (part.slot == slot) return part.item;
    }
    return uint32_t{0};
  };
  std::vector<PartChange> changes;
  for (const LookSlot& one : LookSlots()) {
    const uint32_t want = in(wanted, one.slot);
    const uint32_t has = in(now, one.slot);
    if (want == has) continue;
    changes.push_back({one.slot, has, want});
  }
  return changes;
}

}  // namespace gta6d
