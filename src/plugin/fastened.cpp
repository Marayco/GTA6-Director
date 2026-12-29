#include "plugin/fastened.h"

#include <windows.h>

#include <cmath>

#include "plugin/game.h"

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
