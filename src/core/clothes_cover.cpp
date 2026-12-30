#include "core/clothes_cover.h"

#include <algorithm>
#include <string>

#include "core/model_key.h"

namespace gta6d {
namespace {

// Beside the wardrobe's places (kPlace*), for what takes none of them there and covers all the same.
enum : unsigned {
  kHands = 1u << 8,
  kArmourTorso = 1u << 9,
  kArmourArms = 1u << 10,
  kArmourLegs = 1u << 11,
};
constexpr unsigned kEveryPlace = ~0u;

// The covering categories (IsCoveringCategory), each with the places of the wardrobe's lists it is on.
constexpr struct {
  const char* name;
  unsigned places;
} kCovers[] = {
    {"undies", kPlaceLegs}, {"bras", kPlaceBra}, {"lingerie", kPlaceTop | kPlaceLegs | kPlaceBra},
    {"swimsuit", kPlaceTop | kPlaceLegs | kPlaceBra}, {"shirts", kPlaceTop}, {"tshirts", kPlaceTop}, {"tanktops", kPlaceTop},
    {"undershirts", kPlaceTop}, {"tops", kPlaceTop}, {"blouses", kPlaceTop}, {"sweaters", kPlaceTop},
    {"sweatshirts", kPlaceTop}, {"hoodies", kPlaceTop}, {"jackets", kPlaceOuter}, {"coats", kPlaceOuter}, {"vests", kPlaceVest},
    {"gilets", kPlaceVest}, {"dress", kPlaceTop | kPlaceLegs}, {"costume", kPlaceTop | kPlaceLegs},
    {"cycling", kPlaceTop | kPlaceLegs}, {"bodysuits", kPlaceTop | kPlaceLegs | kPlaceBra},
    {"jumpsuits", kPlaceTop | kPlaceLegs}, {"coveralls", kPlaceTop | kPlaceLegs}, {"overalls", kPlaceTop | kPlaceLegs},
    {"outfits", kPlaceTop | kPlaceLegs}, {"uniforms", kPlaceTop | kPlaceLegs}, {"suits", kPlaceTop | kPlaceLegs},
    {"workwear", kPlaceTop | kPlaceLegs}, {"pants", kPlaceLegs}, {"shorts", kPlaceLegs}, {"skirts", kPlaceLegs},
    {"shoes", kPlaceFeet}, {"boots", kPlaceFeet}, {"socks", kPlaceSocks}, {"gloves", kHands}, {"armortorso", kArmourTorso},
    {"armorarm", kArmourArms}, {"armorleg", kArmourLegs},
};

const std::map<uint32_t, unsigned>& Covers() {
  static const std::map<uint32_t, unsigned> covers = [] {
    std::map<uint32_t, unsigned> made;
    for (const auto& one : kCovers) {
      for (const char* copy : {"", "alt", "proxy"}) made[Joaat(std::string(copy) + one.name)] = one.places;
    }
    return made;
  }();
  return covers;
}

}  // namespace

unsigned CoversOf(const std::vector<uint32_t>& categories) {
  unsigned covers = 0;
  for (const uint32_t category : categories) {
    const auto found = Covers().find(category);
    if (found != Covers().end()) covers |= found->second;
  }
  return covers;
}

std::vector<DressPart> PartsNobodyLists(const WardrobeData& data, const std::vector<DressPiece>& dress, const std::vector<DressPart>& parts) {
  std::vector<DressPart> out;
  for (const DressPart& part : parts) {
    const bool kept = std::any_of(dress.begin(), dress.end(), [&](const DressPiece& piece) { return piece.item == part.item && !FindPiece(data, piece); });
    if (kept && std::find(out.begin(), out.end(), part) == out.end()) out.push_back(part);
  }
  return out;
}

std::map<uint32_t, unsigned> CoversByItem(const std::vector<DressPart>& parts) {
  std::map<uint32_t, unsigned> covers;
  for (const DressPart& part : parts) covers[part.item] |= CoversOf({part.category});
  return covers;
}

unsigned HeldPlaces(const WardrobeData& data, const std::vector<DressPiece>& dress, const std::vector<DressPart>& parts,
                    const std::vector<uint32_t>& worn) {
  const std::map<uint32_t, unsigned> covers = CoversByItem(parts);
  unsigned held = 0;
  for (const DressPiece& piece : dress) {
    if (FindPiece(data, piece)) continue;
    const auto known = covers.find(piece.item);
    if (known == covers.end()) return kEveryPlace;
    if (std::find(worn.begin(), worn.end(), piece.item) == worn.end()) held |= known->second;
  }
  return held;
}

bool StaysOn(const std::vector<uint32_t>& categories, bool body, unsigned held) {
  const unsigned covers = CoversOf(categories);
  return covers != 0 && (!body || (covers & held) != 0);
}

}  // namespace gta6d
