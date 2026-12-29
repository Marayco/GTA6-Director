#include "plugin/fastened.h"

#include <windows.h>

#include <array>
#include <cmath>

#include "core/vehicle_place.h"
#include "plugin/game.h"
#include "plugin/log.h"

namespace gta6d::fastened {
namespace {

// As KeepPerches in plugin/director.cpp has them.
constexpr uint64_t kAttachEntityToEntity = 0x54F86920946442C7ull;
constexpr uint64_t kDetachEntity = 0x4071352C9B321629ull;    // (entity, false, false)
constexpr uint64_t kIsEntityAttached = 0x40A63F48119529C5ull;   // (entity) -> bool
constexpr uint64_t kLooksEvery = 500;   // ms: whether the game still has them fastened

bool Attached(const natives::Entity& ped) { return natives::Call(kIsEntityAttached, natives::Args().E(ped)).Bool(); }

bool Same(const VehiclePlace& a, const VehiclePlace& b) {
  constexpr float kSame = 0.001f;
  return std::fabs(a.across - b.across) < kSame && std::fabs(a.along - b.along) < kSame && std::fabs(a.up - b.up) < kSame && std::fabs(a.turn - b.turn) < kSame;
}

// The game may have them on a seat still, the one they had until now: they are put out of it first, where they are fastened
// (`offset` from the vehicle's origin to their middle), or they would be on both. True when they had one.
bool OffTheSeat(const natives::Entity& ped, const natives::Entity& car, const natives::Vec3& offset, float turned, float middle) {
  float origin[3] = {}, turn[3] = {};
  if (!game::VehicleOf(ped).valid() || !game::Origin(car, origin) || !game::Turn(car, turn)) return false;
  const std::array<float, 3> at = OutOfVehicle(origin, turn, {offset.x, offset.y, offset.z});
  const float feet[3] = {at[0], at[1] - middle, at[2]};
  game::Put(ped, feet, turn[2] + turned);
  return true;
}

}  // namespace

bool Keep(Hold* hold, const natives::Entity& ped, const vehicles::Vehicle& car, const VehiclePlace& at, float middle, float rest) {
  const uint64_t now = GetTickCount64();
  if (hold->vehicle == car.id && Same(hold->at, at) && std::fabs(hold->middle - middle) + std::fabs(hold->rest - rest) < 0.001f) {
    if (now - hold->looked < kLooksEvery) return false;
    hold->looked = now;
    if (Attached(ped)) return false;
  }
  game::Freeze(ped, false);
  if (Attached(ped)) natives::Call(kDetachEntity, natives::Args().E(ped).B(false).B(false));
  natives::Vec3 offset;
  offset.x = at.across;
  offset.y = at.along;
  offset.z = at.up + middle - rest;   // from the vehicle's origin to their middle
  natives::Vec3 turn;
  turn.z = at.turn;   // radians, as this build's entities take them
  if (OffTheSeat(ped, car.entity, offset, at.turn, middle) && hold->vehicle != car.id) {
    log::Line("fastened: somebody was on a seat of the game's still, and is %s before they are fastened to the %s",
              game::VehicleOf(ped).valid() ? "NOT out of it" : "out of it", car.model.c_str());
  }
  natives::Call(kAttachEntityToEntity,
                natives::Args().E(ped).E(car.entity).I(0).V(offset).V(turn).B(false).B(false).B(false).B(false).I(2));
  hold->vehicle = car.id;
  hold->at = at;
  hold->middle = middle;
  hold->rest = rest;
  hold->looked = now;
  return true;
}

void LetGo(Hold* hold, const natives::Entity& ped) {
  if (hold->vehicle == 0) return;
  *hold = Hold{};
  if (ped.valid() && game::Exists(ped) && Attached(ped)) natives::Call(kDetachEntity, natives::Args().E(ped).B(false).B(false));
}

}  // namespace gta6d::fastened
