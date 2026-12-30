#include "core/car_paint.h"

#include <algorithm>
#include <iterator>
#include <string_view>

#include "core/vehicle_kinds.h"
#include "core/vehicle_shop.h"

namespace gta6d {
namespace {

struct Paint {
  uint32_t body;
  uint32_t interior;
};

// The first paints the game's own factory paints of these names set, which every model takes, about as often as they
// are seen on a street: mostly white, black, grey and silver, then blue and red, and a few of the city's own colours.
// The interiors are quiet ones.
constexpr uint32_t kBlackInside = kPlainInterior;
constexpr uint32_t kGreyInside = 0x53393E82u;    // Graphite
constexpr uint32_t kTanInside = 0x810D6CCBu;     // Tan
constexpr uint32_t kSaddleInside = 0x06AECE60u;  // Saddle
constexpr Paint kPaints[] = {
    {0x0EA55BBCu, kBlackInside},   // Frost
    {0x7607D92Bu, kTanInside},     // Pearl
    {0xD25216A1u, kGreyInside},    // Cloud
    {0x311C7357u, kBlackInside},   // Onyx
    {0xB05F898Eu, kTanInside},     // Ebony
    {0x5D8E1A9Bu, kGreyInside},    // Raven
    {0xAA45A056u, kBlackInside},   // Graphite
    {0x3942E5EDu, kGreyInside},    // Gunmetal
    {0x2F0DE63Eu, kBlackInside},   // Slate
    {0x0CE57BBBu, kBlackInside},   // Mercury
    {0x40E07CACu, kGreyInside},    // Blade
    {0x4101FED5u, kTanInside},     // Navy
    {0x0A5CB938u, kBlackInside},   // True Blue
    {0xFE1049AFu, kGreyInside},    // Sapphire
    {0x19530607u, kBlackInside},   // Ruby
    {0xA50A3F46u, kBlackInside},   // Crimson
    {0xF0C0647Bu, kTanInside},     // Burgundy
    {0xC46C1698u, kSaddleInside},  // Racing Green
    {0x67465A79u, kSaddleInside},  // Champagne
    {0x7D045893u, kBlackInside},   // Canary
    {0x9C98A383u, kGreyInside},    // Seafoam
};

constexpr uint32_t kTaxiNumber = 0x2F888063u;
constexpr std::string_view kPainted[] = {"Super", "Sports", "Sports Classics", "Muscle", "Coupes & Sedans",
                                         "SUVs & Pickups", "Off-Road", "Motorcycles & Bicycles"};

}  // namespace

bool SetByCoat(uint32_t slot) { return slot == kFirstPaintSlot || slot == 0x96853611u || slot == 0x5A3D8325u; }

bool PaintOnNone(const PartChange& change) { return change.fit != 0 && change.remove == 0 && SetByCoat(change.slot); }

uint32_t CoatOf(const std::vector<VehiclePart>& look, bool plain) {
  if (PartIn(look, kFirstPaintSlot)) return plain ? kBlackCoat : 0;
  return PartIn(look, kFactoryPaintSlot);
}

uint32_t CoatToOpenPaint(uint32_t preset, bool changes_pictures, const std::vector<VehiclePart>& look,
                         const std::vector<PartChange>& changes, uint32_t coat_tried) {
  if (preset == 0 || changes_pictures || coat_tried != 0 || PartIn(look, kFactoryPaintSlot) != 0) return 0;
  return std::any_of(changes.begin(), changes.end(), PaintOnNone) ? kBlackCoat : 0;
}

std::vector<VehiclePart> WithChosenPart(const std::vector<VehiclePart>& look, uint32_t slot, uint32_t item) {
  std::vector<VehiclePart> out = WithPart(look, slot, item);
  if (item == 0) return out;
  const auto replaced = [&](const VehiclePart& part) {
    return slot == kFactoryPaintSlot ? SetByCoat(part.slot) : slot == kFirstPaintSlot && part.slot == kFactoryPaintSlot;
  };
  out.erase(std::remove_if(out.begin(), out.end(), replaced), out.end());
  return out;
}

bool TakesFirstPaint(const std::string& kit) {
  std::string model;
  uint32_t preset = 0;
  if (!CityVehicle(kit, &model, &preset) || preset != 0) return false;
  // "Vehicles/<category>/<model>/<title>"
  const std::string_view path = kit;
  const size_t from = path.find('/');
  const size_t to = from == path.npos ? from : path.find('/', from + 1);
  if (to == path.npos) return false;
  const std::string_view category = path.substr(from + 1, to - from - 1);
  return std::find(std::begin(kPainted), std::end(kPainted), category) != std::end(kPainted);
}

bool ColoursAreItsPaints(const std::string& kit, const std::vector<VehiclePart>& look) {
  uint32_t preset = 0;
  return TakesFirstPaint(kit) || (PartIn(look, kTaxiNumber) != 0 && CityVehicle(kit, nullptr, &preset) && preset == 0);
}

std::vector<VehiclePart> FirstPaint(const std::string& kit, uint32_t roll) {
  if (!TakesFirstPaint(kit)) return {};
  const Paint& paint = kPaints[roll % std::size(kPaints)];
  return {{kFirstPaintSlot, paint.body}, {kInteriorSlot, paint.interior}};
}

size_t FirstPaints() { return std::size(kPaints); }

}  // namespace gta6d
