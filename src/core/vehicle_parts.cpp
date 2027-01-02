#include "core/vehicle_parts.h"

#include <algorithm>

namespace gta6d {

const std::vector<LookSlot>& LookSlots() {
  static const std::vector<LookSlot> slots = {
    {0x975AC445u, "Rims", LookGroup::Wheels},
    {0x70CC453Cu, "Wheel Size", LookGroup::Wheels},
    {0x011A656Du, "Wheel Size (Front)", LookGroup::Wheels},
    {0xF58F0E57u, "Wheel Size (Rear)", LookGroup::Wheels},
    {0x39D5E253u, "Rim Size", LookGroup::Wheels},
    {0xC603838Cu, "Rim Size (Front)", LookGroup::Wheels},
    {0x8CBB1281u, "Rim Size (Rear)", LookGroup::Wheels},
    {0xAFF34718u, "Wheel Width", LookGroup::Wheels},
    {0x5B3D6626u, "Wheel Width (Front)", LookGroup::Wheels},
    {0x3E67C803u, "Wheel Width (Rear)", LookGroup::Wheels},
    {0x22102152u, "Camber", LookGroup::Wheels},
    {0xF75A745Au, "Camber (Front)", LookGroup::Wheels},
    {0x96C92330u, "Camber (Rear)", LookGroup::Wheels},
    {0x2709D15Cu, "Track Width", LookGroup::Wheels},
    {0x45331854u, "Track Width (Front)", LookGroup::Wheels},
    {0x7C20A488u, "Track Width (Rear)", LookGroup::Wheels},
    {0x6132676Bu, "Rim Offset", LookGroup::Wheels},
    {0x53C722E4u, "Rim Offset (Front)", LookGroup::Wheels},
    {0x3DB98196u, "Rim Offset (Rear)", LookGroup::Wheels},
    {0x8B99C9BCu, "Wheel Spacing", LookGroup::Wheels},
    {0xE2CC7268u, "Wheel Spacing (Front)", LookGroup::Wheels},
    {0x79259AC6u, "Wheel Spacing (Rear)", LookGroup::Wheels},
    {0x5DABD1FEu, "Ride Height (Front)", LookGroup::Wheels},
    {0xD2BA6A19u, "Ride Height (Rear)", LookGroup::Wheels},
    {0x90C4FF07u, "Tires", LookGroup::Wheels},
    {0x113E14BBu, "Tires (Rear)", LookGroup::Wheels},
    {0x17937B6Au, "Tire Sidewall", LookGroup::Wheels},
    {0x892F1B11u, "Tire Tread", LookGroup::Wheels},
    {0x40665BB5u, "Tire Grip", LookGroup::Wheels},
    {0xBCBDA116u, "Tire Removal", LookGroup::Wheels},
    {0x1E262ED5u, "Tire Lettering", LookGroup::Wheels},
    {0x07BE9004u, "Center Caps", LookGroup::Wheels},
    {0x9A861297u, "Rim Cap Stickers", LookGroup::Wheels},
    {0x607F6345u, "Rim Livery", LookGroup::Wheels},
    {0xE3BFB1ACu, "Rim Colorway", LookGroup::Wheels},
    {0x9377C44Bu, "Factory Rims", LookGroup::Wheels},
    {0x69916BD7u, "Rim Paint Type", LookGroup::Wheels},
    {0x814A6407u, "Brake Discs", LookGroup::Wheels},
    {0xE2F7859Bu, "Calipers", LookGroup::Wheels},
    {0xDDB76582u, "Caliper Stickers", LookGroup::Wheels},
    {0xEC1EC086u, "Caliper Angle (Front)", LookGroup::Wheels},
    {0x13A1A102u, "Caliper Angle (Rear)", LookGroup::Wheels},
    {0x7280F71Fu, "Brake Sets", LookGroup::Wheels},
    {0xFDB508CBu, "Primary Paint", LookGroup::Paint},
    {0x96853611u, "Secondary Paint", LookGroup::Paint},
    {0x5A3D8325u, "Pearlescent / Third Paint", LookGroup::Paint},
    {0xE2A9482Fu, "Fourth Paint", LookGroup::Paint},
    {0xCA4430C4u, "Fifth Paint", LookGroup::Paint},
    {0x6111A819u, "Primary Premix", LookGroup::Paint},
    {0x0EE0D415u, "Secondary Premix", LookGroup::Paint},
    {0xAF7C31ECu, "Third Premix", LookGroup::Paint},
    {0x6B7CD98Du, "Fourth Premix", LookGroup::Paint},
    {0xFCC27E2Bu, "Fifth Premix", LookGroup::Paint},
    {0x45080836u, "Factory Paint", LookGroup::Paint},
    {0x1B060A0Cu, "Paint Type", LookGroup::Paint},
    {0x805D8F10u, "Livery / Wrap", LookGroup::Paint},
    {0x46268FEEu, "Livery Layer 2", LookGroup::Paint},
    {0xD2D6ADDCu, "Trim", LookGroup::Paint},
    {0xCA4AD6F8u, "Stickers", LookGroup::Paint},
    {0x22C10B34u, "Sticker", LookGroup::Paint},
    {0xFA976E8Fu, "Partner Tags", LookGroup::Paint},
    {0x316CE5E1u, "Boat Name", LookGroup::Paint},
    {0x1A98695Du, "Boat Number", LookGroup::Paint},
    {0xCBA0B672u, "Boat Number Removal", LookGroup::Paint},
    {0x578DE5E6u, "Sign Colour", LookGroup::Paint},
    {0x0DE015EAu, "Emergency Number", LookGroup::Paint},
    {0xD73595A6u, "Flight Number", LookGroup::Paint},
    {0x2F888063u, "Taxi Number", LookGroup::Paint},
    {0x9DC13F7Cu, "Train Number", LookGroup::Paint},
    {0x62193769u, "Bus Route Signs", LookGroup::Paint},
    {0x87367F06u, "Dealer Window Banner", LookGroup::Paint},
    {0x6C5A65DFu, "Dealer Price Sticker", LookGroup::Paint},
    {0x0E13A5CBu, "Dealer Window Sticker", LookGroup::Paint},
    {0xA8729566u, "Headlight Stickers", LookGroup::Paint},
    {0x39352203u, "Outboard Stickers", LookGroup::Paint},
    {0x7FB0F9CCu, "Train Route Signs", LookGroup::Paint},
    {0x655AFDAEu, "Truck Back Stickers", LookGroup::Paint},
    {0x573F2FF0u, "Warning Stickers", LookGroup::Paint},
    {0x5D86BFB4u, "L Plate", LookGroup::Paint},
    {0xB341236Fu, "Side Window Stickers", LookGroup::Paint},
    {0xAE6293FDu, "Windscreen Stickers", LookGroup::Paint},
    {0x574AC2CDu, "Rear Window Stickers", LookGroup::Paint},
    {0x6AE72F96u, "Sun Strip", LookGroup::Paint},
    {0x9128A436u, "Rear Window Decal (Pickup)", LookGroup::Paint},
    {0x12E67559u, "Rear Window Decal (Small)", LookGroup::Paint},
    {0x9D8534A4u, "Rear Window Decal (Medium)", LookGroup::Paint},
    {0x90F3C780u, "Rear Window Decal (Large)", LookGroup::Paint},
    {0x24976C6Bu, "Rear Window Decal (Full)", LookGroup::Paint},
    {0x129C95B7u, "Bike Colorway", LookGroup::Paint},
    {0xF7BA2819u, "Bike Engine Colorway", LookGroup::Paint},
    {0xA111027Au, "Bike Exhaust Colorway", LookGroup::Paint},
    {0x19B52CA7u, "Bike Trim Colorway", LookGroup::Paint},
    {0xEE4632B2u, "Boat Paint Layout", LookGroup::Paint},
    {0x32E44EFBu, "Aero Cover Stickers", LookGroup::Paint},
    {0x2B768E01u, "Badge Stickers", LookGroup::Paint},
    {0x97B2584Cu, "Spoiler Stickers", LookGroup::Paint},
    {0xD1588A4Au, "Sticker Pack", LookGroup::Paint},
    {0x659DA09Bu, "Hood", LookGroup::Body},
    {0xB55E9119u, "Trunk", LookGroup::Body},
    {0xE7A4B1F5u, "Front Bumper", LookGroup::Body},
    {0x8D48FD33u, "Rear Bumper", LookGroup::Body},
    {0xA0E3AB7Fu, "Side Skirts", LookGroup::Body},
    {0x8CB81681u, "Spoiler", LookGroup::Body},
    {0xEF9F3DC2u, "Fenders", LookGroup::Body},
    {0xBC96A7E5u, "Roof", LookGroup::Body},
    {0x87C4912Bu, "Doors", LookGroup::Body},
    {0xF6A0EA1Cu, "Aero", LookGroup::Body},
    {0xEE6777A4u, "Aerials", LookGroup::Body},
    {0x7057084Cu, "Bull Bars", LookGroup::Body},
    {0x661831ADu, "Snorkel", LookGroup::Body},
    {0x8D608FF1u, "Towing", LookGroup::Body},
    {0x1C9DD6FEu, "Truck Bed", LookGroup::Body},
    {0xD450D996u, "Cargo", LookGroup::Body},
    {0x6A3DB192u, "Curb Feelers", LookGroup::Body},
    {0x3F7F3587u, "Badges", LookGroup::Body},
    {0xA49E0F7Du, "Plaques", LookGroup::Body},
    {0x80116E55u, "Exhaust", LookGroup::Body},
    {0x2A1B3FE0u, "Exhaust Flames", LookGroup::Body},
    {0x232D2B5Fu, "Exterior Props", LookGroup::Body},
    {0x63E56DDFu, "Bodywork", LookGroup::Body},
    {0xA657751Cu, "Chassis", LookGroup::Body},
    {0x11AF89BAu, "Styling", LookGroup::Body},
    {0xBF7DCC43u, "Windows", LookGroup::Body},
    {0xE03DFE17u, "Factory Suspension", LookGroup::Body},
    {0x5A6D7716u, "Factory Truck Bed", LookGroup::Body},
    {0x1E614435u, "Headlights", LookGroup::Lights},
    {0x439FDDACu, "Rim Lights", LookGroup::Lights},
    {0x253270ABu, "Roof Lights", LookGroup::Lights},
    {0x4149E54Fu, "Bed Lights", LookGroup::Lights},
    {0x1EAD7C99u, "Headlight Tint", LookGroup::Lights},
    {0x95786AEBu, "Tail Light Tint", LookGroup::Lights},
    {0xA3F3538Au, "Searchlight", LookGroup::Lights},
    {0x75139CD6u, "Window Tint (Front)", LookGroup::Interior},
    {0x1466F110u, "Windscreen Tint", LookGroup::Interior},
    {0x312AAB15u, "Window Tint (Rear)", LookGroup::Interior},
    {0x40C38113u, "Rear Windscreen Tint", LookGroup::Interior},
    {0x8148C386u, "Window Tint Layout", LookGroup::Interior},
    {0xA008B82Cu, "Window Tint 1", LookGroup::Interior},
    {0x8ECA95B0u, "Window Tint 2", LookGroup::Interior},
    {0xA6C3459Du, "Window Tint 3", LookGroup::Interior},
    {0x8FA5BFC6u, "Factory Window Tint", LookGroup::Interior},
    {0x216993EAu, "Interior", LookGroup::Interior},
    {0xF977AF0Du, "Seats", LookGroup::Interior},
    {0x74D5E091u, "Steering Wheel", LookGroup::Interior},
    {0x6EFC5677u, "Steering Wheel Stickers", LookGroup::Interior},
    {0x4C41A65Eu, "Steering Rack", LookGroup::Interior},
    {0x172FEB5Au, "Speakers", LookGroup::Interior},
    {0x6E24E5B7u, "Radio", LookGroup::Interior},
    {0xAC89920Du, "Interior Props", LookGroup::Interior},
    {0xFC3062ECu, "Door Props", LookGroup::Interior},
    {0x3C382D35u, "Engine Bay Colorway", LookGroup::Interior},
    {0xFB653F49u, "Engine Bay Layout", LookGroup::Interior},
    {0x7E462AECu, "Interior Colorway", LookGroup::Interior},
    {0x3957BE3Fu, "Interior Layout", LookGroup::Interior},
    {0x8C570222u, "Tracker", LookGroup::Emergency},
    {0x290F4879u, "Sirens", LookGroup::Emergency},
    {0x89FF4ACFu, "Interior Sirens", LookGroup::Emergency},
    {0x3DF45510u, "Light Bar", LookGroup::Emergency},
    {0x3B15E7E2u, "Roof Light Bar", LookGroup::Emergency},
    {0x1B69FD33u, "Aux Sirens", LookGroup::Emergency},
    {0x2964C66Au, "Emergency Lights", LookGroup::Emergency},
    {0x6BB95519u, "Siren Sound", LookGroup::Emergency},
    {0xA622A940u, "Plate Text", LookGroup::Plates},
    {0x5F2AC772u, "Plate Style", LookGroup::Plates},
    // Of its Advanced group only these: how worn, rusted and dirty it looks (a Wear item fitted live, 2026-12-16;
    // Paint Wear 1/2 hold the rust/clearcoat degradation slots rolled on spawned street vehicles).
    {0x18824E6Bu, "Dirt", LookGroup::Condition},
    {0x75939B79u, "Wear", LookGroup::Condition},
    {0x4240F27Eu, "Paint Wear", LookGroup::Condition},
    {0x6333473Du, "Paint Wear 2", LookGroup::Condition},
  };
  return slots;
}

const char* LookGroupName(LookGroup group) {
  switch (group) {
    case LookGroup::Paint: return "Paint and wraps";
    case LookGroup::Wheels: return "Wheels and tyres";
    case LookGroup::Body: return "Body";
    case LookGroup::Lights: return "Lights";
    case LookGroup::Interior: return "Windows and interior";
    case LookGroup::Plates: return "Plates";
    case LookGroup::Emergency: return "Police and emergency";
    case LookGroup::Condition: return "Wear and dirt";
  }
  return "";
}

bool SlotReadsBack(uint32_t slot) {
  return slot != 0x45080836u && slot != 0x7E462AECu && slot != 0xE3BFB1ACu && slot != 0x9377C44Bu;
}

const LookSlot* FindLookSlot(uint32_t slot) {
  for (const LookSlot& one : LookSlots()) {
    if (one.slot == slot) return &one;
  }
  return nullptr;
}

const char* LookSlotName(uint32_t slot) {
  const LookSlot* one = FindLookSlot(slot);
  return one ? one->name : nullptr;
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
