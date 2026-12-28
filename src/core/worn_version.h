#pragma once

// Which of its model's versions (a police car, a taxi, a wrapped one: core/vehicle_kinds.h) one of the game's own vehicles
// is, so that a recorded police car is made again as one and not as the plain car in its colours, without a light bar.
//
// The vehicle's record has the number of the preset it was made with. Where that cannot be read, or is one the list has not,
// the game still lists every preset of the kit the vehicle has; one kit may be the plain car's too, so that only counts for a
// police car or a taxi, and only when the look of the vehicle says it is one.

#include <cstdint>
#include <string>
#include <vector>

#include "core/film.h"
#include "core/vehicle_kinds.h"

namespace gta6d {

struct WornVersion {
  uint32_t preset = 0;             // the one it was made with; 0: not read
  std::vector<uint32_t> of_kit;    // every one of the kit it has
};

// Whether `kinds` has a version of the model (core/model_key.h) at all: else nothing is asked of the game.
bool HasVersions(const std::vector<VehicleKind>& kinds, uint64_t model);
// The version's preset; 0 for the plain one, and when nothing says for certain. `look` was read in the same tick.
uint32_t VersionOf(const std::vector<VehicleKind>& kinds, uint64_t model, const WornVersion& worn, const std::vector<VehiclePart>& look);

// The kind (its path) of the model's first police version, for a vehicle of a film that has it as the plain one while its look
// has both a siren and an emergency number, as those recorded before the version was read have; empty for any other.
std::string PoliceVersionOf(const std::vector<VehicleKind>& kinds, const std::string& kit, const std::vector<VehiclePart>& parts);
// `parts` with what `on` has in the slots of an emergency vehicle that `parts` leaves empty: what its version brought.
std::vector<VehiclePart> WithEmergencyOf(const std::vector<VehiclePart>& parts, const std::vector<VehiclePart>& on);

// A version is put on by the game over the next moments, not at once: first off with what the plain one has and the version
// has not, then on with the rest, as soon as that is loaded. A look fitted or read before that is over would be half of each.
class VersionComesOn {
 public:
  static constexpr int kEvery = 4;         // frames between two looks at what is on it
  static constexpr int kStill = 4;         // looks in a row that find the same
  static constexpr uint64_t kMost = 2000;  // milliseconds it is waited for at the most

  // The version was asked for just now; `had`: what was on the vehicle.
  void Begin(std::vector<uint32_t> had, uint64_t now);
  bool waits() const { return waits_; }
  // What is on it now. False once the wait is over: something changed and then stood still, or it takes too long.
  bool Waits(std::vector<uint32_t> on, uint64_t now);
  // How long it took, and whether it was seen to come.
  uint64_t took() const { return took_; }
  bool came() const { return changed_; }

 private:
  std::vector<uint32_t> last_;
  uint64_t began_ = 0, took_ = 0;
  int still_ = 0;
  bool waits_ = false, changed_ = false;
};

}  // namespace gta6d
