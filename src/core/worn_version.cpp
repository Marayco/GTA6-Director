#include "core/worn_version.h"

#include <algorithm>
#include <string_view>

#include "core/model_key.h"
#include "core/vehicle_shop.h"

namespace gta6d {
namespace {

constexpr uint32_t kSirenSound = 0x6BB95519u, kEmergencyNumber = 0x0DE015EAu, kTaxiNumber = 0x2F888063u;
constexpr uint32_t kLivery = 0x805D8F10u, kLiveryLayer = 0x46268FEEu, kRoof = 0xBC96A7E5u;
constexpr uint32_t kRoofLightBar = 0x3B15E7E2u, kAuxSirens = 0x1B69FD33u, kEmergencyLights = 0x2964C66Au;
constexpr uint32_t kBullBars = 0x7057084Cu, kSearchlight = 0xA3F3538Au, kOuterSirens = 0x290F4879u;
constexpr uint32_t kMontagneSlicktop = 0xB6213FB3u;
constexpr std::string_view kPolice = "Police", kTaxi = "Taxi";
constexpr uint32_t kMinivanTaxi = 0x1E3584FFu, kStanierTaxi = 0x56C55834u;   // minivan and stanierg2, "Taxi"

bool IsRoofSirenSlot(uint32_t slot) {
  return slot == kRoofLightBar || slot == kAuxSirens || slot == kEmergencyLights;
}

bool HasAnyRoofSirenSlot(const std::vector<VehiclePart>& parts) {
  return PartIn(parts, kRoofLightBar) != 0 || PartIn(parts, kAuxSirens) != 0 || PartIn(parts, kEmergencyLights) != 0;
}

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
  if (!CityVehicle(kit, &model, &preset)) return {};
  // Older builds only listed Montagne's slicktop preset (0xB6213FB3), so recorded marked
  // Montagne police SUVs (with bull bars, searchlight, or sirens) fell back to 0xB6213FB3
  // and lost their roof lightbar. Upgrade those legacy items to the marked lightbar preset.
  const bool legacy_montagne = preset == kMontagneSlicktop && ModelKey(model) == ModelKey("montagne") &&
                               !HasAnyRoofSirenSlot(parts) &&
                               (PartIn(parts, kBullBars) != 0 || PartIn(parts, kSearchlight) != 0 || PartIn(parts, kOuterSirens) != 0);
  if (preset != 0 && !legacy_montagne) return {};
  const VehicleKind* police = FirstVersion(kinds, ModelKey(model), [](const VehicleKind& kind, uint32_t) { return Begins(kind.version, kPolice); });
  return police ? police->path : std::string();
}

PoliceCar IsThePoliceCar(const std::vector<VehiclePart>& parts, const std::vector<VehiclePart>& on, bool came, bool whole) {
  if (!whole) return PoliceCar::NotYet;
  return came || WithEmergencyOf(parts, on) != parts ? PoliceCar::Yes : PoliceCar::No;
}

std::vector<VehiclePart> WithEmergencyOf(const std::vector<VehiclePart>& parts, const std::vector<VehiclePart>& on) {
  std::vector<VehiclePart> out = parts;
  for (const VehiclePart& part : on) {
    const LookSlot* slot = FindLookSlot(part.slot);
    if (slot && slot->group == LookGroup::Emergency && PartIn(parts, part.slot) == 0) out = WithPart(out, part.slot, part.item);
  }
  return out;
}

bool ChangesPictures(uint32_t preset) { return preset == kMinivanTaxi || preset == kStanierTaxi; }

uint32_t RecordedVersion(uint32_t version) { return ChangesPictures(version) ? 0 : version; }

uint32_t LivingTaxi(uint64_t model, uint32_t version, const std::vector<VehiclePart>& look) {
  if (version != 0) return ChangesPictures(version) ? version : 0;
  if (PartIn(look, kTaxiNumber) == 0) return 0;
  model = ModelToMake(model);
  return model == ModelKey("minivan") ? kMinivanTaxi : model == ModelKey("stanierg2") ? kStanierTaxi : 0;
}

bool StaysAsItCame(uint32_t preset, uint32_t slot) {
  return ChangesPictures(preset) && (slot == kLivery || slot == kLiveryLayer || slot == kRoof);
}

std::vector<PartChange> ChangesFor(uint32_t preset, const std::vector<VehiclePart>& wanted, const std::vector<VehiclePart>& now) {
  std::vector<PartChange> changes = PartChanges(wanted, now);
  // Films recorded before Roof Light Bar / Aux Sirens / Emergency Lights were tracked leave those
  // three slots empty in `wanted`; keep the police preset's built-in lightbar instead of stripping it.
  const bool keep_preset_roofbar = preset != 0 && !HasAnyRoofSirenSlot(wanted);
  changes.erase(std::remove_if(changes.begin(), changes.end(), [&](const PartChange& one) {
                  return StaysAsItCame(preset, one.slot) || (keep_preset_roofbar && one.fit == 0 && IsRoofSirenSlot(one.slot));
                }),
                changes.end());
  return changes;
}

void VersionComesOn::Begin(const std::vector<uint32_t>* had, uint64_t now) {
  *this = {};
  if (had) See(*had, now);
  began_ = from_ = changed_ = now;
  looks_ = still_ = 0;
  begun_ = waits_ = true;
}

void VersionComesOn::See(std::vector<uint32_t> on, uint64_t now) {
  std::sort(on.begin(), on.end());
  if (!had_known_) {
    had_known_ = true;
    had_ = last_ = std::move(on);
    return;
  }
  if (on != last_) {
    still_ = 0;
    changed_ = now;
    last_ = std::move(on);
  }
  came_ = came_ || std::any_of(last_.begin(), last_.end(), [&](uint32_t item) { return !std::binary_search(had_.begin(), had_.end(), item); });
}

bool VersionComesOn::Waits(const std::vector<uint32_t>* on, uint64_t now) {
  if (!waits_) return false;
  if (on) See(*on, now);
  ++still_;
  ++looks_;
  took_ = now - began_;
  const uint64_t waited = now - from_;
  const bool rests = came_ && still_ >= kStill && now - changed_ >= kQuiet;
  waits_ = !rests && !(waited >= kMost && looks_ >= kLooks) && waited < kInAll;
  return waits_;
}

bool VersionComesOn::Late(const std::vector<uint32_t>& on, uint64_t now) {
  if (!MayComeYet(now)) return false;
  See(on, now);
  if (!came_) return false;
  from_ = now;
  looks_ = 0;
  waits_ = true;
  return true;
}

}  // namespace gta6d
