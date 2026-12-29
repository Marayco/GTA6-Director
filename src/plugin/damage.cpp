#include "plugin/damage.h"

#include "core/model_key.h"

namespace gta6d::damage {
namespace {

using natives::Args;
using natives::Call;

// Each id was read back from its handler in the image of 1.0.2.1, and what it does from the code behind it.
// The wheel of the tyre natives indexes six bone ids without a bound: never more than kTyres.
constexpr uint64_t kIsVehicleTyreBurst = 0x0522993D57192214ull;      // (vehicle, wheel, completely) -> bool
constexpr uint64_t kSetVehicleTyreBurst = 0x7EBEF0D1E7E88C8Dull;     // (vehicle, wheel, on its rim, damage)
constexpr uint64_t kSetVehicleTyreFixed = 0xE96DF8FD94B93678ull;     // (vehicle, wheel)
constexpr uint64_t kSetVehicleTyresCanBurst = 0xCAEF901A142F5B16ull; // (vehicle, can): the bit the tyre's own damage asks
constexpr uint64_t kGetVehicleTyresCanBurst = 0x04A118052839F2CCull; // (vehicle) -> bool: reads that bit
constexpr uint64_t kGetVehicleWheelCount = 0x3FFEBA819F9FD60Aull;    // (vehicle) -> int
constexpr uint64_t kGetVehiclePartDamage = 0x3AF90116C7183177ull;    // (vehicle, part) -> points, 0 for a part it has not
constexpr uint64_t kGetVehicleDamage = 0xC26C7E69CF94CBB1ull;        // (vehicle) -> 0..1
constexpr uint64_t kGetVehicleDeformation = 0x67DBA2EBEC606795ull;   // (vehicle) -> 0..1
constexpr uint64_t kAreAllWindowsIntact = 0x21198AC5880B28ACull;     // (vehicle) -> bool
// The window of these three indexes twelve bone ids without a bound: never more than kWindows. No native that mends one was found.
constexpr uint64_t kIsVehicleWindowIntact = 0xC1FA4ED3F186EF59ull;   // (vehicle, window) -> bool; false also when it is down or has none
constexpr uint64_t kSmashVehicleWindow = 0x6E20D1C36CF323AEull;      // (vehicle, window): nothing for one that is not intact
constexpr uint64_t kRemoveVehicleWindow = 0xEA0D220E8BA0EA5Dull;     // (vehicle, window)
constexpr uint64_t kSetVehicleFixed = 0x562E51A9867EED7Dull;         // (vehicle): puts it into the game's repair queues
constexpr uint64_t kSetVehicleEngineHealth = 0x74B9AB107423A466ull;  // (vehicle, share): 1 is whole
constexpr uint64_t kSetVehicleBodyHealth = 0x0D73985FAA33551Bull;
constexpr uint64_t kSetVehicleTankHealth = 0x1C4136B3954D6E71ull;
constexpr uint64_t kRemoveDecalsFromVehicle = 0x28D1EA2EEAD34512ull; // (vehicle): its dirt is not a decal
constexpr uint64_t kStoreCondition = 0x22F74E670A7452D6ull;          // (vehicle) -> the note's id
constexpr uint64_t kRestoreCondition = 0x14E5F2782BB15189ull;        // (vehicle, id, what to leave out) -> bool

// A tyre has 1000 points and is flat from 100 points of damage on (the game's own two marks), but kIsVehicleTyreBurst says
// so from the first point on. The parts of each wheel in the game's list, by name: whichever carry the damage say how much.
constexpr float kFlatFrom = 100.0f;
constexpr float kAllOfATyre = 1000.0f;
const uint32_t kWheelParts[kTyres][2] = {{Joaat("wheel_lf"), Joaat("hub_lf")},   {Joaat("wheel_rf"), Joaat("hub_rf")},
                                         {Joaat("wheel_lm1"), Joaat("hub_lm1")}, {Joaat("wheel_rm1"), Joaat("hub_rm1")},
                                         {Joaat("wheel_lr"), Joaat("hub_lr")},   {Joaat("wheel_rr"), Joaat("hub_rr")}};

// Whether the parts say that the tyre was only grazed. Nothing said is no.
bool OnlyGrazed(const natives::Entity& vehicle, int wheel) {
  float most = 0;
  for (const uint32_t part : kWheelParts[wheel]) {
    const natives::Result damage = Call(kGetVehiclePartDamage, Args().E(vehicle).U(part));
    if (damage.ok && damage.Float() > most) most = damage.Float();
  }
  return most > 0 && most < kFlatFrom;
}

}  // namespace

uint8_t TyresOn(const natives::Entity& vehicle) {
  const natives::Result count = Call(kGetVehicleWheelCount, Args().E(vehicle));
  if (count.ok && count.Int() <= 0) return 0;
  return TyresOf(count.ok ? count.Int() : 0);
}

bool ReadTyres(const natives::Entity& vehicle, uint8_t on, const TyresBurst& had, TyresBurst* out) {
  int flat = 0, gone = 0;
  for (int wheel = 0; wheel < kTyres; ++wheel) {
    const int bit = 1 << wheel;
    if (!(on & bit)) continue;
    const natives::Result burst = Call(kIsVehicleTyreBurst, Args().E(vehicle).I(wheel).B(false));
    if (!burst.ok) return false;
    if (!burst.Bool()) continue;
    if ((had.gone & bit) || Call(kIsVehicleTyreBurst, Args().E(vehicle).I(wheel).B(true)).Bool()) gone |= bit;
    if (((had.flat | gone) & bit) || !OnlyGrazed(vehicle, wheel)) flat |= bit;
  }
  *out = Sound(flat, gone);
  return true;
}

void BurstTyre(const natives::Entity& vehicle, int wheel, bool to_the_rim) {
  if (wheel < 0 || wheel >= kTyres) return;
  Call(kSetVehicleTyreBurst, Args().E(vehicle).I(wheel).B(to_the_rim).F(kAllOfATyre));
}

void MendTyre(const natives::Entity& vehicle, int wheel) {
  if (wheel < 0 || wheel >= kTyres) return;
  Call(kSetVehicleTyreFixed, Args().E(vehicle).I(wheel));
}

void TyresCanBurst(const natives::Entity& vehicle, bool can) { Call(kSetVehicleTyresCanBurst, Args().E(vehicle).B(can)); }

bool TyresCanBurst(const natives::Entity& vehicle) {
  const natives::Result can = Call(kGetVehicleTyresCanBurst, Args().E(vehicle));
  return !can.ok || can.Bool();
}

bool WindowsWhole(const natives::Entity& vehicle, bool* whole) {
  const natives::Result all = Call(kAreAllWindowsIntact, Args().E(vehicle));
  if (all.ok) *whole = all.Bool();
  return all.ok;
}

bool WindowsUp(const natives::Entity& vehicle, uint16_t of, uint16_t* up) {
  int found = 0;
  for (int window = 0; window < kWindows; ++window) {
    if (!((of >> window) & 1)) continue;
    const natives::Result intact = Call(kIsVehicleWindowIntact, Args().E(vehicle).I(window));
    if (!intact.ok) return false;
    if (intact.Bool()) found |= 1 << window;
  }
  *up = static_cast<uint16_t>(found);
  return true;
}

void SmashWindow(const natives::Entity& vehicle, int window) {
  if (window < 0 || window >= kWindows) return;
  Call(kSmashVehicleWindow, Args().E(vehicle).I(window));
}

void TakeWindowOut(const natives::Entity& vehicle, int window) {
  if (window < 0 || window >= kWindows) return;
  Call(kRemoveVehicleWindow, Args().E(vehicle).I(window));
}

bool Look(const natives::Entity& vehicle, DamageLook* look) {
  const natives::Result damage = Call(kGetVehicleDamage, Args().E(vehicle));
  const natives::Result dents = Call(kGetVehicleDeformation, Args().E(vehicle));
  const natives::Result glass = Call(kAreAllWindowsIntact, Args().E(vehicle));
  if (!damage.ok || !dents.ok) return false;
  look->damage = damage.Float();
  look->dents = dents.Float();
  look->glass = glass.ok && !glass.Bool();
  return look->damage >= 0 && look->dents >= 0;   // no number is no look
}

void Mend(const natives::Entity& vehicle) {
  Call(kSetVehicleFixed, Args().E(vehicle));
  for (const uint64_t health : {kSetVehicleEngineHealth, kSetVehicleBodyHealth, kSetVehicleTankHealth}) {
    Call(health, Args().E(vehicle).F(1.0f));
  }
  Wash(vehicle);
}

void Wash(const natives::Entity& vehicle) { Call(kRemoveDecalsFromVehicle, Args().E(vehicle)); }

int Note(const natives::Entity& vehicle) {
  const natives::Result note = Call(kStoreCondition, Args().E(vehicle));
  return note.ok ? note.Int() : 0;
}

bool Restore(const natives::Entity& vehicle, int note) {
  if (note == 0) return false;
  const natives::Result done = Call(kRestoreCondition, Args().E(vehicle).I(note).I(0));
  return done.ok && done.Bool();
}

}  // namespace gta6d::damage
