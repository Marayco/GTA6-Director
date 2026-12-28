#include "core/worn_version.h"

#include <algorithm>
#include <string_view>

#include "core/model_key.h"
#include "core/vehicle_parts.h"
#include "core/vehicle_shop.h"

namespace gta6d {
namespace {

constexpr uint32_t kSirenSound = 0x6BB95519u, kEmergencyNumber = 0x0DE015EAu, kTaxiNumber = 0x2F888063u;
constexpr std::string_view kPolice = "Police", kTaxi = "Taxi";

// The presets and names of the model's versions, in the list's order.
template <typename Fn>
const VehicleKind* FirstVersion(const std::vector<VehicleKind>& kinds, uint64_t model, Fn&& is) {
  model = ModelToMake(model);
  for (const VehicleKind& kind : kinds) {
    std::string name;
    uint32_t preset = 0;
    if (CityVehicle(kind.path, &name, &preset) && preset != 0 && ModelKey(name) == model && is(kind, preset)) return &kind;
  }
  return nullptr;
}

uint32_t PresetOf(const VehicleKind* kind) {
  uint32_t preset = 0;
  if (kind) CityVehicle(kind->path, nullptr, &preset);
  return preset;
}

bool Begins(const std::string& name, std::string_view with) { return name.compare(0, with.size(), with) == 0; }

}  // namespace

bool HasVersions(const std::vector<VehicleKind>& kinds, uint64_t model) {
  return FirstVersion(kinds, model, [](const VehicleKind&, uint32_t) { return true; }) != nullptr;
}

uint32_t VersionOf(const std::vector<VehicleKind>& kinds, uint64_t model, const WornVersion& worn, const std::vector<VehiclePart>& look) {
  const VehicleKind* own = worn.preset == 0 ? nullptr : FirstVersion(kinds, model, [&](const VehicleKind&, uint32_t preset) { return preset == worn.preset; });
  if (own) return worn.preset;
  const bool police = PartIn(look, kSirenSound) != 0, taxi = PartIn(look, kTaxiNumber) != 0;
  return PresetOf(FirstVersion(kinds, model, [&](const VehicleKind& kind, uint32_t preset) {
    if (!(police && Begins(kind.version, kPolice)) && !(taxi && Begins(kind.version, kTaxi))) return false;
    return std::find(worn.of_kit.begin(), worn.of_kit.end(), preset) != worn.of_kit.end();
  }));
}

std::string PoliceVersionOf(const std::vector<VehicleKind>& kinds, const std::string& kit, const std::vector<VehiclePart>& parts) {
  std::string model;
  uint32_t preset = 0;
  if (PartIn(parts, kSirenSound) == 0 || PartIn(parts, kEmergencyNumber) == 0) return {};
  if (!CityVehicle(kit, &model, &preset) || preset != 0) return {};
  const VehicleKind* police = FirstVersion(kinds, ModelKey(model), [](const VehicleKind& kind, uint32_t) { return Begins(kind.version, kPolice); });
  return police ? police->path : std::string();
}

bool IsThePoliceCar(const std::vector<VehiclePart>& parts, const std::vector<VehiclePart>& on, bool came) {
  return came || WithEmergencyOf(parts, on) != parts;
}

std::vector<VehiclePart> WithEmergencyOf(const std::vector<VehiclePart>& parts, const std::vector<VehiclePart>& on) {
  std::vector<VehiclePart> out = parts;
  for (const VehiclePart& part : on) {
    const LookSlot* slot = FindLookSlot(part.slot);
    if (slot && slot->group == LookGroup::Emergency && PartIn(parts, part.slot) == 0) out = WithPart(out, part.slot, part.item);
  }
  return out;
}

void VersionComesOn::Begin(std::vector<uint32_t> had, uint64_t now) {
  *this = {};
  std::sort(had.begin(), had.end());
  last_ = had;
  had_ = std::move(had);
  began_ = now;
  waits_ = true;
}

bool VersionComesOn::Waits(std::vector<uint32_t> on, uint64_t now) {
  if (!waits_) return false;
  std::sort(on.begin(), on.end());
  if (on != last_) {
    still_ = 0;
    last_ = std::move(on);
  }
  came_ = came_ || std::any_of(last_.begin(), last_.end(), [&](uint32_t item) { return !std::binary_search(had_.begin(), had_.end(), item); });
  ++still_;
  took_ = now - began_;
  waits_ = !(came_ && still_ >= kStill) && took_ < kMost;
  return waits_;
}

}  // namespace gta6d
