// What plugin/game.cpp says while the game has so few script references left that its natives are not asked (core/reference_room.h):
// who is near somebody, who sits where, and how far over their feet somebody's middle is.

#include "plugin/game.cpp"

#include <map>
#include <utility>

#include "check.h"
#include "plugin/pools.h"

using namespace gta6d;

namespace {

const game::Entity kPlayer{1, 1}, kPed{2, 1}, kOther{3, 1}, kCar{4, 1};

// The game: what it has, and how few references it has left.
bool g_few = false, g_left_out = false, g_faults = false, g_stores = true, g_afoot = false;
int g_lines = 0;
std::map<std::pair<uint64_t, int>, game::Entity> g_seats;   // by vehicle and seat

}  // namespace

namespace kinhook::memory {
bool IsReadableAddress(uintptr_t, size_t) noexcept { return false; }
bool ReadSafe(uintptr_t, void*, size_t) noexcept { return false; }
}  // namespace kinhook::memory
namespace gta6d {
namespace natives {
bool FewReferences() { return g_few; }
bool RoomToMake() { return !g_left_out; }
uintptr_t HandlerOf(uint64_t) { return 0; }
Result Call(uint64_t native, const Args& given) {
  Args args = given;
  const uint64_t* const cells = args.cells();
  Result result;
  const bool needs_one = StepOf(native) != RoomStep::Always;
  result.left_out = needs_one && g_left_out;
  result.ok = !result.left_out && !(needs_one && g_faults);
  if (!result.ok) return result;
  const auto gives = [&](const Entity& it) {
    result.cells[0] = it.a;
    result.cells[1] = it.b;
  };
  if (native == game::id::kPlayerPedId) gives(kPlayer);
  else if (native == game::id::kDoesEntityExist) result.cells[0] = 1;
  else if (native == game::id::kIsPedOnFoot) result.cells[0] = g_afoot;
  else if (native == game::id::kGetPedInVehicleSeat) gives(g_seats[{cells[0], static_cast<int>(static_cast<int32_t>(cells[2]))}]);
  else if (native == game::id::kStartSyncLosProbe) ++g_lines;
  return result;
}
}  // namespace natives
namespace log {
void Line(const char*, ...) {}
}  // namespace log
namespace game_image {
const Image& Get() {
  static const Image image;
  return image;
}
}  // namespace game_image
namespace game_lock {
bool Known() { return true; }
bool Under(void (*)(void*), void*) { return false; }
bool HasFooting(const natives::Entity&) { return true; }
bool MayAskInAir(const natives::Entity&) { return true; }
}  // namespace game_lock
namespace bones {
bool Place(const natives::Entity&, const std::string&, float[3]) { return false; }
}  // namespace bones
namespace physics_rest {
void GivenBack() {}
void Put() {}
}  // namespace physics_rest
namespace pools {
bool Known(const natives::Entity& player) { return g_stores && player == kPlayer; }
bool Around(Kind kind, const float*, float, std::vector<Near>* out, size_t*, size_t) {
  out->clear();
  for (const game::Entity& one : {kPlayer, kPed, kOther, kCar}) {
    if ((kind == Kind::Vehicles) != (one == kCar)) continue;
    out->emplace_back().entity = one;
  }
  return true;
}
}  // namespace pools
}  // namespace gta6d

int main() {
  // The lists are not asked: those near are the ones in the game's stores, without whom it is about.
  std::vector<game::Entity> near_by;
  g_few = g_left_out = true;
  CHECK(game::Nearby(kPlayer, false, &near_by) && near_by == (std::vector<game::Entity>{kPed, kOther}));
  CHECK(game::Nearby(kPed, false, &near_by) && near_by == (std::vector<game::Entity>{kPlayer, kOther}));
  CHECK(game::Nearby(kPlayer, true, &near_by) && near_by == std::vector<game::Entity>{kCar});
  g_stores = false;
  CHECK(!game::Nearby(kPlayer, false, &near_by) && near_by.empty());
  g_stores = true;
  // One that faulted gives nothing, as ever.
  g_left_out = false;
  g_faults = true;
  CHECK(!game::Nearby(kPlayer, false, &near_by) && near_by.empty());
  g_faults = false;

  // Nobody sat there when it was last asked. Whoever is put there since is there, but not when the game left them on foot.
  CHECK(!game::InSeat(kCar, 4).valid() && !game::VehicleOf(kPed).valid());
  g_left_out = true;
  game::Seat(kPed, kCar, 4);
  CHECK(game::InSeat(kCar, 4) == kPed && game::VehicleOf(kPed) == kCar && !game::InSeat(kCar, 3).valid());
  g_afoot = true;
  CHECK(!game::InSeat(kCar, 4).valid() && !game::VehicleOf(kPed).valid());
  // Asked again, it is what the game says.
  g_afoot = g_left_out = false;
  g_seats[{kCar.a, 4}] = kOther;
  CHECK(game::InSeat(kCar, 4) == kOther);
  g_left_out = true;
  CHECK(game::InSeat(kCar, 4) == kOther);

  // No line may be begun: how far a middle is over the feet is not told, which is something else than that it does not show.
  g_afoot = true;
  CHECK(game::MiddleOverFeet(kPed) < 0 && game::AnimalMiddleOverFeet(kPed) < 0 && g_lines == 0);
  g_left_out = false;
  CHECK(game::MiddleOverFeet(kPed) == 0 && g_lines == 1);
  return test::Finish("few_references_tests");
}
