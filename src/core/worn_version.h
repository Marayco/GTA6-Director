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
#include "core/vehicle_parts.h"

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
// Whether the film is told so of the vehicle that was made for it, with what is `on` it now: `came`, its version was seen to come
// on. Never before it is `whole`, and nothing more of it is to come: its outer lights may be on it some time before its light bar.
// One that has nothing of it, or not its light bar yet, would be a police car without one in the film for good.
enum class PoliceCar { No, NotYet, Yes };
PoliceCar IsThePoliceCar(const std::vector<VehiclePart>& parts, const std::vector<VehiclePart>& on, bool came, bool whole);
// `parts` with what `on` has in the slots of an emergency vehicle that `parts` leaves empty: what its version brought.
std::vector<VehiclePart> WithEmergencyOf(const std::vector<VehiclePart>& parts, const std::vector<VehiclePart>& on);

// Two of the game's versions, both taxis, come with an advertisement on the roof whose pictures the game changes every few
// seconds. It looks these pictures up once and goes on with them after the part is gone: it crashes at one of the next changes.
// A livery or a roof can shut the place of that part, and the part goes with it. So on such a vehicle neither goes on or off,
// nor the second layer of its livery: it keeps the ones it came with, whatever the film has.
bool ChangesPictures(uint32_t preset);
// What a film notes of a vehicle of this version: the plain one (0) for such a taxi. That one takes all of its look, the version
// would keep its own livery and paint.
uint32_t RecordedVersion(uint32_t version);
// The game's own vehicle a film takes over is what it is, whatever the film notes: the preset of the version whose pictures change
// on it, else 0. `version`: VersionOf; most of the street's have no preset and only their kit says it. Where nothing could be read,
// one of these two models with a taxi's number counts as one.
uint32_t LivingTaxi(uint64_t model, uint32_t version, const std::vector<VehiclePart>& look);
bool StaysAsItCame(uint32_t preset, uint32_t slot);
// PartChanges (core/vehicle_parts.h) for a vehicle of this version, without those.
std::vector<PartChange> ChangesFor(uint32_t preset, const std::vector<VehiclePart>& wanted, const std::vector<VehiclePart>& now);

// A version is put on by the game over the next moments, not at once: first off with what the plain one has and the version
// has not, then on with the rest, as soon as that is loaded. A look fitted or read before that is over would be half of each.
// So it has come once something is on the vehicle that was not there before; what is only taken off says nothing.
class VersionComesOn {
 public:
  static constexpr int kEvery = 4;           // frames between two looks at what is on it
  static constexpr int kStill = 4;           // looks in a row that find the same ...
  static constexpr uint64_t kQuiet = 500;    // ... for so many milliseconds: one part is loaded some time after another
  static constexpr uint64_t kMost = 2000;    // milliseconds it is waited for at the most ...
  static constexpr int kLooks = 15;          // ... with so many looks in them, as the game may stand while it loads a place ...
  static constexpr uint64_t kInAll = 5000;   // ... and never longer than this
  // One of which nothing has come by then may come yet: so long it is looked at every so often (milliseconds).
  static constexpr uint64_t kLate = 20000, kLateEvery = 500;

  // The version was asked for just now; `had`: what was on the vehicle, null when the game did not say: what the first look finds.
  void Begin(const std::vector<uint32_t>* had, uint64_t now);
  bool waits() const { return waits_; }
  // What is on it now, null when the game does not say. False once the wait is over: the version has come and then nothing changed
  // for a while, or it takes too long.
  bool Waits(const std::vector<uint32_t>* on, uint64_t now);
  // Whether nothing more of it is to come: some of its parts are loaded after a wait that ended with the first.
  bool Whole(uint64_t now) const { return !waits_ && (!begun_ || now - from_ >= kMost); }
  // The wait is over, nothing came, and it may yet. `Late`: what is on it now; true when it comes, and it is waited for anew.
  bool MayComeYet(uint64_t now) const { return begun_ && !waits_ && !came_ && now - began_ < kLate; }
  bool Late(const std::vector<uint32_t>& on, uint64_t now);
  // How long it took, and whether it came.
  uint64_t took() const { return took_; }
  bool came() const { return came_; }

 private:
  void See(std::vector<uint32_t> on, uint64_t now);
  std::vector<uint32_t> had_, last_;
  uint64_t began_ = 0, from_ = 0, changed_ = 0, took_ = 0;   // asked for; waited for since; anything changed last
  int still_ = 0, looks_ = 0;
  bool begun_ = false, had_known_ = false, waits_ = false, came_ = false;
};

}  // namespace gta6d
