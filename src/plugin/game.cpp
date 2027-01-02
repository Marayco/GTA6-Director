#include "plugin/game.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <vector>

#include "core/day_time.h"
#include "core/gun_setups.h"
#include "core/gunplay.h"
#include "core/horn_told.h"
#include "core/model_key.h"
#include "core/reference_room.h"
#include "core/script_array.h"
#include "core/seat_exit.h"
#include "core/traffic_cap.h"
#include "kinhook/core/memory.hpp"
#include "plugin/bones.h"
#include "plugin/game_image.h"
#include "plugin/game_lock.h"
#include "plugin/log.h"
#include "plugin/physics_rest.h"
#include "plugin/pools.h"

namespace gta6d::game {
namespace {

using natives::Args;
using natives::Call;
using natives::Vec3;

namespace id {
constexpr uint64_t kPlayerPedId = 0x6471F11FF69D8A77ull;
constexpr uint64_t kDoesEntityExist = 0xD1F0E9882BD42914ull;
constexpr uint64_t kIsEntityDead = 0x18AFB44582A4E077ull;             // (entity): Kerosene's sandbox.cpp, of a wreck
constexpr uint64_t kIsBurntOut = 0xB2170824FAB89C21ull;               // (vehicle): the same without a drowned engine
constexpr uint64_t kGetEntityCoords = 0x6C660BB25792A0F9ull;
constexpr uint64_t kGetEntityHeading = 0x91D0AAF83DCF226Aull;
constexpr uint64_t kGetEntityModel = 0x6DEF2C9A2589560Cull;
constexpr uint64_t kSetEntityCoords = 0xF9F5FD94F97BC258ull;
constexpr uint64_t kSetEntityHeading = 0xBA3B9AE430D463F9ull;
constexpr uint64_t kFreezeEntityPosition = 0x294E68AB82610485ull;
constexpr uint64_t kGetVehiclePedIsUsing = 0xE5D157829F6B52FEull;   // (ped, bool)
constexpr uint64_t kSetPedIntoVehicle = 0x61E3F9C208A4F29Dull;      // (ped, vehicle, seat)
// Kerosene's sdk/vicehook/inc/natives.h names these three for this build.
constexpr uint64_t kGetPedInVehicleSeat = 0x8F49AC9944BF22DDull;    // (vehicle, seat)
constexpr uint64_t kTaskEnterVehicle = 0xB92F63573DF1AF55ull;       // (ped, vehicle, ms, seat, pace, flag)
// As Kerosene's src/engine_vicehook.cpp leaveVehicle calls it.
constexpr uint64_t kTaskLeaveAnyVehicle = 0xC090DDB8AFB2AB20ull;    // (ped, 0, 0)
constexpr uint64_t kTaskJump = 0xFB1F984EF51BF79Eull;               // (ped, TRUE), as Kerosene's npc.cpp calls it
constexpr uint64_t kGetIsVehicleEngineRunning = 0xD33613CFE552CF8Aull;   // (vehicle)
constexpr uint64_t kIsVehicleSirenOn = 0x2BD8340A7E0612F6ull;            // (vehicle)
constexpr uint64_t kIsVehicleRadioOn = 0x2D6C7D8A73506B74ull;            // (vehicle, false)
constexpr uint64_t kTurnVehicleRadioOff = 0xE762788D92177600ull;         // (vehicle, false)
constexpr uint64_t kTurnVehicleRadioOn = 0x31B01D2DA84EFE7Bull;          // (vehicle, false)
constexpr uint64_t kIsPedJumping = 0xFF5F4068312543A6ull;           // (ped)
constexpr uint64_t kIsEntityInAir = 0xB68DFF497791C813ull;          // (ped)
constexpr uint64_t kIsPedRagdoll = 0xA7E3A4AAB81B1688ull;           // (ped)
constexpr uint64_t kIsPedOnFoot = 0x4C80A64DFE011982ull;            // (ped)
constexpr uint64_t kIsPedSittingInVehicle = 0x86DCF03D57F755E2ull;  // (ped, vehicle)
constexpr uint64_t kIsPedGettingIntoAVehicle = 0xA8DDB87144F9D4D4ull;  // (ped)
constexpr uint64_t kIsPedClimbing = 0xB74019DCAC1734B0ull;          // (ped): Kerosene's player.cpp
constexpr uint64_t kIsPedVaulting = 0x0A8CF4A1EE838F2Eull;          // (ped): Kerosene's player.cpp
// The gun, each as Kerosene's src calls it.
constexpr uint64_t kGetCurrentPedWeapon = 0x465FE2ABC5781BB4ull;    // (ped, out*, 0, false): weapons.cpp
constexpr uint64_t kGetPedCurrentHeldWeapon = 0xA8FED2547BDA3A0Full;   // (ped): the weapon wanted in the hand, 0 for none
constexpr uint64_t kGetWeaponObjectFromPed = 0x650F4A03C4C6F56Cull;    // (ped, place) -> the object
constexpr uint64_t kGetPartsOfWeaponObject = 0xA090BB4E508ADB54ull;    // (the object, out) -> its parts' hashes
constexpr uint64_t kAddWeaponComponentsToWeaponObject = 0x7EB4D8252084C7E1ull;     // (weaponObj, ScriptArray<u32>*) -> bool
constexpr uint64_t kRemoveWeaponComponentsFromWeaponObject = 0x6F96CA1470CDD36Dull;// (weaponObj, ScriptArray<u32>*) -> bool
constexpr uint64_t kGetAmmoTypeOfWeapon = 0xCD94608B80152C74ull;       // (the person, weapon) -> its ammunition, 0 while they have not got it
constexpr uint64_t kGetObjectTintIndex = 0x04745BDC452B1AF1ull;        // (object) -> int tint index
constexpr uint64_t kSetObjectTintIndex = 0xACDB2FCC68E25FFAull;        // (object, int tint)
// These two as the game's image has them (1.0.2.1), the first at game+0x4A853E0, the second at game+0x4A8D3D0.
constexpr uint64_t kGetGuidOfWeaponAtPlace = 0xA71ADD9A96D61DDEull;    // (ped, out, place, false) -> bool: four numbers of 32 bits
constexpr uint64_t kRemoveWeaponByGuid = 0x6E7EEB7AAE3C48EAull;        // (ped, those, why)
constexpr uint64_t kIsPedShooting = 0x32F80E5ECB9E97D7ull;          // (ped): engine_vicehook.cpp
constexpr uint64_t kIsPedReloading = 0x739BA6AEDB4EFF39ull;         // (ped)
constexpr uint64_t kMakePedReload = 0x008104EC861E1AEEull;          // (ped) -> bool
constexpr uint64_t kGetPlayerIndex = 0x26A8372BB81C7A4Full;         // (): game.cpp
constexpr uint64_t kIsPlayerFreeAiming = 0xB41E31626C906982ull;     // (player): engine_vicehook.cpp
constexpr uint64_t kGetEntityPlayerIsFreeAimingAt = 0xF47CF152597E83EEull;   // (player, out*): game.cpp
constexpr uint64_t kShootSingleBulletBetweenCoords = 0x389F90D37989AB34ull;  // (from, to, damage, true, weapon, owner, true, 300, false)
// Not with a thrown weapon, nor for a launcher (core/gunplay.h HowToShoot): it makes a weapon for the one shot (its handler,
// game+0x3E844A0, 1.0.2.1), and only what a hand or a launcher has can fly off. None did in 23 tries, and the game keeps that weapon.
// Fires the weapon in a ped's hand at a place: (ped, at, true, a thrown one's speed: -1 its own, 0 the right hand, the
// damage) -> what was thrown. Not called by Kerosene: read from its handler (game+0x4BDBE60, 1.0.2.1), which asks for a
// gun in that hand and hands the weapon the shot, its flash, smoke, sound and shell with it.
constexpr uint64_t kShootTriggerAtCoords = 0xEAAB194FB3A80D82ull;
constexpr uint64_t kSetEntityHealth = 0x742054EA53D89812ull;        // (entity, value, source, false, false): weapons.cpp
constexpr uint64_t kSetCurrentPedWeapon = 0xAB6883F352096D4Dull;    // (ped, weapon, true, 0, false, false, 0), as plugin/arms.cpp
// The water's surface over a place, as Kerosene's src/teleport.cpp (waterAt) reads it: (place, out*) -> found.
constexpr uint64_t kGetWaterHeightNoWaves = 0x5D9D3FC0230C96F5ull;
// A vehicle's mod items: Kerosene's src/vehpresets.cpp (_GET_MOD_ITEMS_ON_VEHICLE) and src/vehshop.cpp.
constexpr uint64_t kGetModItemsOnVehicle = 0xA94B764BC661FD57ull;   // (vehicle, out*) -> a managed array in out[0]
constexpr uint64_t kGetPresetsOfVehicleKit = 0xC16C62D9131B10A7ull; // (vehicle, out*), the same: all of the kit it has
constexpr uint64_t kGetVehicleModKit = 0xDE8970004F3DF5DEull;       // (vehicle) -> its hash
constexpr uint64_t kModItemSlot = 0xAC7E989CA0303B7Aull;            // (item) -> the slot it goes in
// The game's own lists of what a ped knows is around it, as Kerosene's src/game.cpp reads them (Nearby).
constexpr uint64_t kGetPedNearbyPeds = 0x8173B594DC070A03ull;       // (ped, buffer, -1)
constexpr uint64_t kGetPedNearbyVehicles = 0x05DEF27D30079634ull;   // (ped, buffer)
// The street's population, as Kerosene's src/world.cpp calls them.
constexpr uint64_t kGetEntityPopulationType = 0x492847A4521D779Dull;   // (entity)
constexpr uint64_t kIsPedAPlayer = 0x73934974EDACB3CBull;             // (ped)
constexpr uint64_t kIsPedDeadOrDying = 0x7736AFC7CCE82124ull;         // (ped, bool)
constexpr uint64_t kIsPedHuman = 0x566D8862467FF9E2ull;              // (ped)
constexpr uint64_t kGetIsAnimal = 0x0BAB99D665EFF0E3ull;             // (ped)
constexpr uint64_t kIsEntityFrozen = 0xA848BFF0F7C2B682ull;          // (entity)
constexpr uint64_t kIsPedMale = 0x8B7745B99260A055ull;               // (ped): Kerosene's src/wardrobe.cpp asks it so
constexpr uint64_t kGetPlayersLastVehicle = 0xF4F4E615D069188Dull;    // ()
constexpr uint64_t kSetPedDensityThisFrame = 0x20E10293D13ADD21ull;
constexpr uint64_t kSetScenarioPedDensityThisFrame = 0x5E3FC76785AA9EBCull;
constexpr uint64_t kSetAmbientPedDensityThisFrame = 0x1DF591DA54F2AAC0ull;
constexpr uint64_t kSetVehicleDensityThisFrame = 0x03D84ECC9F9C8B14ull;
constexpr uint64_t kSetRandomVehicleDensityThisFrame = 0x6F1E15F3E06E2BBBull;
constexpr uint64_t kClearTrafficCap = 0x3210EACB106ACAB4ull;          // (): the lasting limit is 1 again (core/traffic_cap.h)
constexpr uint64_t kGetVehicleModelNumberOfSeats = 0x00C5E83C65A878C9ull;   // (model's key)
constexpr uint64_t kGetEntityRotation = 0x3CD34B701F635079ull;      // (entity, order)
constexpr uint64_t kSetEntityRotation = 0x0121BBE16337CEB2ull;      // (entity, turn, order, bool)
constexpr uint64_t kSetEntityVelocity = 0x91692E90E3664484ull;      // (entity, velocity)
constexpr uint64_t kSetEntityAngularVelocity = 0x6C024422F1CAC1EAull;   // (entity, spin)
constexpr uint64_t kGetEntitySpeedVector = 0x95BE623A0D24F67Eull;        // (entity, along its own axes): metres a second
constexpr uint64_t kGetEntityRotationVelocity = 0x9749C5EA51F1FB46ull;   // (entity): radians a second
constexpr uint64_t kSetEntityVisible = 0x37B27ED0E86B4B03ull;
constexpr uint64_t kSetEntityAlpha = 0xE2618458F20896D4ull;           // (entity, alpha 0..255, skin)
constexpr uint64_t kResetEntityAlpha = 0xB88626548BB4610Bull;         // (entity)
constexpr uint64_t kSetEntityCollision = 0xF6BAC47309907DF6ull;
constexpr uint64_t kIsEntityVisible = 0x805BFB3500369134ull;             // (entity): the bit SET_ENTITY_VISIBLE sets, of all who may set it
constexpr uint64_t kGetEntityCollisionDisabled = 0xF0BA562555D0522Cull;  // (entity)
constexpr uint64_t kSetVehicleEngineOn = 0x3465D18749B305EBull;          // (vehicle, on, at once, no start by itself): as in vehicles.cpp
constexpr uint64_t kSetEntityInvincible = 0x3BD903475A3C78C9ull;
constexpr uint64_t kSetPedCanBeKnockedOffVehicle = 0xE4B883B7859ACA96ull;   // (ped, 0 as the game has it, 1 never): Kerosene's player.cpp
constexpr uint64_t kSetEntityAsMissionEntity = 0xF7D1A79123E63D77ull;
constexpr uint64_t kDeletePed = 0x066C9A3A33F10EBFull;
constexpr uint64_t kDeleteVehicle = 0x73B58F071DF56F62ull;
constexpr uint64_t kDeleteEntity = 0x42E65B68B32C7387ull;   // Kerosene's src/game.cpp deleteEntity, for an object
constexpr uint64_t kSetEntityCoordsNoOffset = 0x53E25C7ADC65CCAEull;
constexpr uint64_t kGetGameplayCamCoord = 0xF467A691A6ACDFDFull;
constexpr uint64_t kGetGameplayCamRot = 0xA7D6A859FDAD2D4Aull;
constexpr uint64_t kGetGameplayCamFov = 0x311391AF095691A5ull;
constexpr uint64_t kGetFinalRenderedCamCoord = 0x13D4BE90ACAD1FDAull;
constexpr uint64_t kGetFinalRenderedCamRot = 0x7A22D9359FD97A42ull;
constexpr uint64_t kGetFinalRenderedCamFov = 0xE1AF7095FB508868ull;
constexpr uint64_t kGetGroundZAndNormal = 0x9CE61954D5D63565ull;
constexpr uint64_t kStartSyncLosProbe = 0x5CE1AA79C886F927ull;
constexpr uint64_t kIsEntityAVehicle = 0xA03313B33C26950Bull;   // (entity) -> bool
constexpr uint64_t kGetShapeTestResult = 0xAEF704E212175383ull;
constexpr uint64_t kSetFocusPosAndVel = 0x99BABF1DDA091077ull;
constexpr uint64_t kClearFocus = 0x1B6C104179335083ull;
constexpr uint64_t kSetTimeScale = 0xAF7AB7A9697D509Full;
constexpr uint64_t kCreateCamera = 0x15B993B9A8320786ull;
constexpr uint64_t kDestroyCam = 0x2802AEBAB1981F49ull;
constexpr uint64_t kDoesCamExist = 0x89B028FBEAC52BA8ull;
constexpr uint64_t kIsCamRendering = 0x3AC92C60BBEA0759ull;
constexpr uint64_t kRenderScriptCams = 0x1B6BD1B0CCD7EE98ull;
constexpr uint64_t kSetCamActive = 0x9EC7FF3778D6A435ull;
constexpr uint64_t kSetCamCoord = 0x611B6219061182BEull;
constexpr uint64_t kSetCamRot = 0xF52878E69C20597Eull;
constexpr uint64_t kSetCamFov = 0x77262BD6D89991A6ull;
constexpr uint64_t kGetClockHours = 0x3D4E6E6637D30DF7ull;
constexpr uint64_t kGetClockMinutes = 0x47DC2440B1E9DDCEull;
constexpr uint64_t kGetClockSeconds = 0x9D4A0F7F49EFE541ull;
constexpr uint64_t kSetClockTime = 0x04D21127C5AD3A60ull;
constexpr uint64_t kPauseClock = 0x6D40C881B2E5A6F3ull;
constexpr uint64_t kSetWeatherType = 0x01F6A4A5A6E8B0E5ull;
constexpr uint64_t kGetNextWeatherType = 0x09D5557CAEFDE2C9ull;
constexpr uint64_t kClearOverrideWeather = 0x9001C33C7F5C670Eull;
constexpr uint64_t kClearWeatherTypePersist = 0xECE1B51627A201A3ull;
constexpr uint64_t kGetForcedWeather = 0x0A2C87B322A9F541ull;
constexpr uint64_t kSetRandomWeatherType = 0x1354C38D91A58041ull;
constexpr uint64_t kSetWetness = 0xA0A82DD5D52BBF6Eull;      // (float level): road/surface wetness without rain (game+0x0AB46410)
constexpr uint64_t kClearWetness = 0x3A56D3FE817FF82Full;    // (): clears wetness override
constexpr uint64_t kSetPuddles = 0x6A9F030D8D984D25ull;      // (float level): standing road puddles (game+0x0AB46414)
constexpr uint64_t kGetCurrWeatherState = 0xCBD0EB0DF539864Dull;   // (hash, hash, float: where each is put)
constexpr uint64_t kSetCurrWeatherState = 0x5E2192A205C1C357ull;   // (hash, hash, how far, whether the cycle stands)
constexpr uint64_t kGetRainLevel = 0x3ECFDDB46CE4A0B3ull;
constexpr uint64_t kGetMillisecondsPerGameMinute = 0x9AFE13AD1B3472EDull;
constexpr uint64_t kSetCamDofParams = 0x0B0E404D1B486BA1ull;
constexpr uint64_t kSetCamFocusDistance = 0xE48A98CDEE0CD449ull;
constexpr uint64_t kSetCamMotionBlurStrength = 0x9BE7E061BA0276ECull;
constexpr uint64_t kAllowMotionBlurDecay = 0xD1FA2EF6BD12A94Full;
constexpr uint64_t kDisableControlAction = 0xF863094301664992ull;   // (whose control, action, those on the same input too)
}  // namespace id

constexpr float kDegrees = 57.29577951f;
constexpr int kRotationOrder = 2;

// Radians on build 1.0.2.1, seen in the running game (2026-12-15): a script camera's heading set
// to 6.2832 drew the same picture as 0, 360 drew another (and read back as 1.858), and the learner
// below agreed over twelve frames. `game units unknown` has the learner look again.
std::atomic<int> g_units{static_cast<int>(Units::kRadians)};
int g_degree_votes = 0;
int g_radian_votes = 0;
int g_camera = -1;
float g_camera_at[3] = {};   // where it was last told to be, in the director's space

float ToRadians(float value) { return CameraUnits() == Units::kRadians ? value : value / kDegrees; }
float FromRadians(float radians) { return CameraUnits() == Units::kRadians ? radians : radians * kDegrees; }

bool Finite(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// The rotation the camera natives take: pitch about x, roll about y, heading about z.
Vec3 RotationOf(const View& view) {
  Vec3 rotation;
  rotation.x = FromRadians(view.pitch);
  rotation.y = FromRadians(view.roll);
  rotation.z = FromRadians(view.yaw);
  return rotation;
}

bool ViewFrom(uint64_t coord, uint64_t rot, uint64_t fov, View* out) {
  const natives::Result place = Call(coord);
  const natives::Result turn = Call(rot, Args().I(kRotationOrder));
  const natives::Result lens = Call(fov);
  if (!place.ok || !turn.ok || !lens.ok) return false;
  const Vec3 at = place.Vector();
  const Vec3 angles = turn.Vector();
  if (!Finite(at) || !Finite(angles)) return false;
  FromGame(at, out->position);
  out->pitch = ToRadians(angles.x);
  out->roll = ToRadians(angles.y);
  out->yaw = ToRadians(angles.z);
  out->fov = lens.Float();
  return true;
}

// The way a camera with this rotation looks, in the game's space.
void Facing(const Vec3& rotation, bool degrees, float out[3]) {
  const float k = degrees ? 1.0f / kDegrees : 1.0f;
  const float pitch = rotation.x * k;
  const float heading = rotation.z * k;
  out[0] = -std::sin(heading) * std::cos(pitch);
  out[1] = std::cos(heading) * std::cos(pitch);
  out[2] = std::sin(pitch);
}

// Whether `bytes` from `address` can be read: committed, readable, no guard page.
bool Readable(uint64_t address, size_t bytes) {
  // (Not by VirtualQuery: it goes over the whole region, milliseconds in the game's heaps.)
  return address >= 0x10000 && kinhook::memory::IsReadableAddress(address, bytes);
}

}  // namespace

// ... and while those would leave the game too few references (core/reference_room.h): the nearest in its own stores, of whom it has one.
static bool NearbyInTheStores(const Entity& ped, bool vehicles, std::vector<Entity>* out) {
  constexpr float kWithin = 100.0f;   // metres
  float at[3] = {};
  std::vector<pools::Near> near_it;
  if (!pools::Known(Player()) || !Where(ped, at, nullptr) ||
      !pools::Around(vehicles ? pools::Kind::Vehicles : pools::Kind::People, at, kWithin, &near_it)) {
    return false;
  }
  for (const pools::Near& one : near_it) {
    if (one.entity.valid() && !(one.entity == ped)) out->push_back(one.entity);
  }
  return true;
}

bool Nearby(const Entity& ped, bool vehicles, std::vector<Entity>* out) {
  out->clear();
  if (!ped.valid()) return false;
  alignas(16) uint64_t buffer[8] = {};
  Args args;
  args.E(ped).U(reinterpret_cast<uint64_t>(buffer));
  if (!vehicles) args.I(-1);
  const natives::Result listed = Call(vehicles ? id::kGetPedNearbyVehicles : id::kGetPedNearbyPeds, args);
  if (listed.left_out) return NearbyInTheStores(ped, vehicles, out);
  if (!listed.ok) return false;
  // Not the buffer filled: a pointer to the game's own array in its first cell (seen 2026-12-02;
  // core/script_array.h), of 16-byte entity references.
  const uint64_t array = buffer[0];
  if (!Readable(array, kScriptArrayHead)) return false;
  const int count = ScriptArrayCount(reinterpret_cast<const void*>(array), 16, 512);
  if (count < 0) return false;
  if (count > 0 && !Readable(array + kScriptArrayHead, static_cast<size_t>(count) * 16)) return false;
  const uint64_t* cells = reinterpret_cast<const uint64_t*>(array + kScriptArrayHead);
  for (int i = 0; i < count; ++i) {
    const Entity entity{cells[i * 2], cells[i * 2 + 1]};
    if (entity.valid() && std::find(out->begin(), out->end(), entity) == out->end()) out->push_back(entity);
  }
  return true;
}

// What such a native lists of a vehicle, none 0.
static bool HashesOf(uint64_t native, const Entity& vehicle, std::vector<uint32_t>* out, bool* whole = nullptr) {
  out->clear();
  if (!vehicle.valid()) return false;
  alignas(16) uint64_t buffer[8] = {};
  if (!Call(native, Args().E(vehicle).U(reinterpret_cast<uint64_t>(buffer))).ok) return false;
  // As Nearby's, of 4-byte hashes (seen 2026-12-06).
  const uint64_t array = buffer[0];
  if (!Readable(array, kScriptArrayHead)) return false;
  const int count = ScriptArrayCount(reinterpret_cast<const void*>(array), 4, 1024);
  if (count < 0) return false;
  if (count > 0 && !Readable(array + kScriptArrayHead, static_cast<size_t>(count) * 4)) return false;
  const uint32_t* items = reinterpret_cast<const uint32_t*>(array + kScriptArrayHead);
  for (int i = 0; i < count; ++i) {
    if (items[i]) out->push_back(items[i]);
  }
  if (whole) *whole = out->size() == static_cast<size_t>(count);
  return true;
}
bool ItemsOn(const Entity& vehicle, std::vector<uint32_t>* out) { return HashesOf(id::kGetModItemsOnVehicle, vehicle, out); }
bool PresetsOfKit(const Entity& vehicle, std::vector<uint32_t>* out) { return HashesOf(id::kGetPresetsOfVehicleKit, vehicle, out); }
uint32_t ModKitOf(const Entity& vehicle) {
  if (!vehicle.valid()) return 0;
  const natives::Result kit = Call(id::kGetVehicleModKit, Args().E(vehicle));
  return kit.ok ? static_cast<uint32_t>(kit.cells[0] & 0xFFFFFFFFu) : 0;
}

uint32_t SlotOfItem(uint32_t item) {
  if (item == 0) return 0;
  const natives::Result result = Call(id::kModItemSlot, Args().U(item));
  return result.ok ? static_cast<uint32_t>(result.cells[0] & 0xFFFFFFFFu) : 0;
}

Vec3 ToGame(const float position[3]) {
  Vec3 game;
  game.x = position[0];
  game.y = -position[2];
  game.z = position[1];
  return game;
}

void FromGame(const Vec3& game, float position[3]) {
  position[0] = game.x;
  position[1] = game.z;
  position[2] = -game.y;
}

Units CameraUnits() { return static_cast<Units>(g_units.load(std::memory_order_acquire)); }

void SetCameraUnits(Units units) { g_units.store(static_cast<int>(units), std::memory_order_release); }

void LearnCameraUnits() {
  if (CameraUnits() != Units::kUnknown) return;
  const Entity player = Player();
  if (!player.valid()) return;
  const natives::Result place = Call(id::kGetGameplayCamCoord);
  const natives::Result turn = Call(id::kGetGameplayCamRot, Args().I(kRotationOrder));
  const natives::Result stands = Call(id::kGetEntityCoords, Args().E(player).B(true));
  if (!place.ok || !turn.ok || !stands.ok) return;
  const Vec3 eye = place.Vector();
  const Vec3 rotation = turn.Vector();
  Vec3 target = stands.Vector();
  target.z += 0.4f;
  float way[3] = {target.x - eye.x, target.y - eye.y, target.z - eye.z};
  const float length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
  if (!(length > 0.5f) || !std::isfinite(length)) return;
  for (float& part : way) part /= length;
  float as_degrees[3];
  float as_radians[3];
  Facing(rotation, true, as_degrees);
  Facing(rotation, false, as_radians);
  const float degrees = as_degrees[0] * way[0] + as_degrees[1] * way[1] + as_degrees[2] * way[2];
  const float radians = as_radians[0] * way[0] + as_radians[1] * way[1] + as_radians[2] * way[2];
  if (std::fabs(degrees - radians) < 0.4f) return;   // this angle cannot tell them apart
  if (degrees > 0.8f && degrees > radians) ++g_degree_votes;
  if (radians > 0.8f && radians > degrees) ++g_radian_votes;
  if (g_degree_votes >= 12 && g_degree_votes > g_radian_votes * 4) {
    SetCameraUnits(Units::kDegrees);
    log::Line("game: camera rotations are degrees (%d frames against %d)", g_degree_votes, g_radian_votes);
  } else if (g_radian_votes >= 12 && g_radian_votes > g_degree_votes * 4) {
    SetCameraUnits(Units::kRadians);
    log::Line("game: camera rotations are radians (%d frames against %d)", g_radian_votes, g_degree_votes);
  }
}

Entity Player() {
  const natives::Result result = Call(id::kPlayerPedId);
  return result.ok ? result.Ent() : Entity{};
}

bool Exists(const Entity& entity) {
  return entity.valid() && Call(id::kDoesEntityExist, Args().E(entity)).Bool();
}

bool BurntOut(const Entity& vehicle) { return vehicle.valid() && Call(id::kIsBurntOut, Args().E(vehicle)).Bool(); }
bool Wreck(const Entity& vehicle) { return vehicle.valid() && Call(id::kIsEntityDead, Args().E(vehicle)).Bool(); }

bool Where(const Entity& entity, float position[3], float* heading) {
  if (!entity.valid()) return false;
  const natives::Result place = Call(id::kGetEntityCoords, Args().E(entity).B(true));
  if (!place.ok || !Finite(place.Vector())) return false;
  FromGame(place.Vector(), position);
  if (heading) *heading = Call(id::kGetEntityHeading, Args().E(entity)).Float();
  return true;
}

void Put(const Entity& entity, const float position[3], float heading) {
  if (!entity.valid()) return;
  // As Kerosene teleports: no flags, and -1 for the last value.
  Call(id::kSetEntityCoords, Args().E(entity).V(ToGame(position)).B(false).B(false).B(false).B(false).F(-1.0f));
  physics_rest::Put();
  Face(entity, heading);
}

void PutOrigin(const Entity& entity, const float position[3], float heading) {
  if (!entity.valid()) return;
  Call(id::kSetEntityCoordsNoOffset, Args().E(entity).V(ToGame(position)).B(false).B(false).B(false).F(-1.0f));
  physics_rest::Put();
  Face(entity, heading);
}

void LoadCollisionAt(const float place[3]) {
  constexpr uint64_t kRequestCollisionAtCoord = 0x9D5FCC36F5C8DF0Eull;   // (place): Kerosene's teleport.cpp
  Call(kRequestCollisionAtCoord, Args().V(ToGame(place)));
}

namespace {
struct LetGo {
  Entity ped;
  SeatExit exit;
};
std::vector<LetGo> g_let_go;   // out of a seat that leaned, no two of the same; the script thread's
constexpr float kLeans = 0.1f;   // radians
}  // namespace

void Shift(const Entity& entity, const float origin[3], bool keep_motion) {
  if (!entity.valid()) return;
  for (LetGo& one : g_let_go) {
    if (one.ped == entity) one.exit.Moved(origin);
  }
  Call(id::kSetEntityCoordsNoOffset, Args().E(entity).V(ToGame(origin)).B(keep_motion).B(keep_motion).B(false).F(-1.0f));
  physics_rest::Put();
}

bool Leans(const Entity& ped) {
  float turn[3] = {};
  return Turn(ped, turn) && std::max(std::fabs(turn[0]), std::fabs(turn[1])) >= kLeans;
}

void Face(const Entity& entity, float heading) {
  if (!entity.valid()) return;
  for (LetGo& one : g_let_go) {
    if (one.ped == entity && one.exit.Turn(heading, Leans(entity))) return;
  }
  Call(id::kSetEntityHeading, Args().E(entity).F(heading));
  physics_rest::Put();
}

void LetGoFromSeat(const Entity& ped, bool leaned) {
  if (!leaned && !Leans(ped)) return;
  Freeze(ped, false);
  const auto had = std::find_if(g_let_go.begin(), g_let_go.end(), [&](const LetGo& one) { return one.ped == ped; });
  if (had != g_let_go.end()) had->exit = SeatExit{};
  else g_let_go.push_back({ped, SeatExit{}});
}

void HoldThoseLetGo() {
  for (size_t i = 0; i < g_let_go.size();) {
    LetGo& one = g_let_go[i];
    const Entity ped = one.ped;
    if (!Exists(ped)) {
      g_let_go.erase(g_let_go.begin() + static_cast<ptrdiff_t>(i));
      continue;
    }
    const SeatExit::Now now = one.exit.Tick(VehicleOf(ped).valid(), Leans(ped), Down(ped));
    const SeatExit exit = one.exit;
    if (now.over) g_let_go.erase(g_let_go.begin() + static_cast<ptrdiff_t>(i));   // Shift and Freeze ask it first
    else ++i;
    if (now.turn) Call(id::kSetEntityHeading, Args().E(ped).F(exit.heading()));
    if (!now.hold) continue;
    Shift(ped, exit.place(), true);
    Freeze(ped, true);
  }
}

void Freeze(const Entity& entity, bool frozen) {
  for (LetGo& one : g_let_go) {
    if (!(one.ped == entity)) continue;
    float at[3] = {};
    if (frozen && Where(entity, at, nullptr)) {
      one.exit.Hold(at);
      return;
    }
    one.exit.Loose();
  }
  if (entity.valid()) Call(id::kFreezeEntityPosition, Args().E(entity).B(frozen));
}

namespace {
// What those said of `of` that make a reference of their answer. No longer called, as too few are left (core/reference_room.h), it is what
// they last said, while that is there and whoever sat has not got up. The script thread's.
LastAnswers g_answers;
Entity Answer(uint64_t native, const Entity& of, int seat, const Args& args) {
  const natives::Result result = Call(native, args);
  const LastAnswers::Key asked{native, of.a, of.b, seat};
  if (!result.left_out) {
    const Entity it = result.ok ? result.Ent() : Entity{};
    g_answers.Tell(asked, {it.a, it.b}, natives::FewReferences());
    return it;
  }
  const auto [a, b] = g_answers.Of(asked);
  const Entity it{a, b}, sat = native == id::kGetPedInVehicleSeat ? it : of;
  return it.valid() && Exists(it) && !OnFoot(sat) ? it : Entity{};
}
}  // namespace

Entity VehicleOf(const Entity& ped) {
  if (!ped.valid()) return Entity{};
  // With false it does not read part 0x46 (plugin/game_lock.h): somebody seated without one is still found.
  return Answer(id::kGetVehiclePedIsUsing, ped, 0, Args().E(ped).B(false));
}

void Seat(const Entity& ped, const Entity& vehicle, int seat) {
  if (!ped.valid() || !vehicle.valid()) return;
  Call(id::kSetPedIntoVehicle, Args().E(ped).E(vehicle).I(seat));
  // Were nothing asked of it any more, the last answer would be from before they were put there: this is, as long as they are not on foot.
  const bool few = natives::FewReferences();
  g_answers.Tell({id::kGetPedInVehicleSeat, vehicle.a, vehicle.b, seat}, {ped.a, ped.b}, few);
  g_answers.Tell({id::kGetVehiclePedIsUsing, ped.a, ped.b, 0}, {vehicle.a, vehicle.b}, few);
}

Entity InSeat(const Entity& vehicle, int seat) {
  if (!vehicle.valid()) return Entity{};
  return Answer(id::kGetPedInVehicleSeat, vehicle, seat, Args().E(vehicle).I(seat));
}

uint32_t PopulationOf(const Entity& entity) {
  if (!entity.valid()) return 0;
  const natives::Result result = Call(id::kGetEntityPopulationType, Args().E(entity));
  return result.ok ? static_cast<uint32_t>(result.cells[0] & 0xFFFFFFFFu) : 0;
}

bool IsPlayer(const Entity& ped) { return ped.valid() && Call(id::kIsPedAPlayer, Args().E(ped)).Bool(); }

Entity LastVehicle() {
  return Answer(id::kGetPlayersLastVehicle, Entity{}, 0, Args());
}

bool CanHoldControls() { return natives::HandlerOf(id::kDisableControlAction) != 0; }

bool HoldControl(int type, uint32_t action) {
  return Call(id::kDisableControlAction, Args().I(type).U(action).B(true)).ok;
}

void PopulationThisFrame(float people, float traffic, bool parked_too) {
  Call(id::kSetPedDensityThisFrame, Args().F(people));
  Call(id::kSetScenarioPedDensityThisFrame, Args().F(people));
  Call(id::kSetAmbientPedDensityThisFrame, Args().F(people));
  if (parked_too) Call(id::kSetVehicleDensityThisFrame, Args().F(traffic));
  Call(id::kSetRandomVehicleDensityThisFrame, Args().F(traffic));
}

bool TrafficCap(float* cap) {
  static const uintptr_t at = [] {
    const uintptr_t lies = TrafficCapFrom(natives::HandlerOf(id::kClearTrafficCap), [](uintptr_t from, void* out, size_t bytes) {
      if (!Readable(from, bytes)) return false;
      std::memcpy(out, reinterpret_cast<const void*>(from), bytes);
      return true;
    });
    const bool there = lies != 0 && Readable(lies, sizeof(float));
    if (!there) log::Line("population: the game's traffic limit is not where it was read: it is left alone");
    return there ? lies : 0;
  }();
  if (!at) return false;
  std::memcpy(cap, reinterpret_cast<const void*>(at), sizeof *cap);
  return true;
}

void ClearTrafficCap() { Call(id::kClearTrafficCap); }

void GetIn(const Entity& ped, const Entity& vehicle, int seat, int ms, float pace) {
  if (ped.valid() && vehicle.valid()) Call(id::kTaskEnterVehicle, Args().E(ped).E(vehicle).I(ms).I(seat).F(pace).I(1));
}

void GetOut(const Entity& ped) {
  if (ped.valid()) Call(id::kTaskLeaveAnyVehicle, Args().E(ped).I(0).I(0));
}

int PlacesOn(uint64_t model) {
  if (model == 0) return 0;
  const natives::Result result = Call(id::kGetVehicleModelNumberOfSeats, Args().U(model));
  return result.ok ? std::max(0, std::min(16, result.Int())) : 0;
}

bool Turn(const Entity& entity, float turn[3]) {
  if (!entity.valid()) return false;
  const natives::Result result = Call(id::kGetEntityRotation, Args().E(entity).I(2));
  if (!result.ok || !Finite(result.Vector())) return false;
  const Vec3 v = result.Vector();
  turn[0] = v.x;
  turn[1] = v.y;
  turn[2] = v.z;
  return true;
}

void SetTurn(const Entity& entity, const float turn[3]) {
  if (!entity.valid()) return;
  Vec3 v;
  v.x = turn[0];
  v.y = turn[1];
  v.z = turn[2];
  Call(id::kSetEntityRotation, Args().E(entity).V(v).I(2).B(true));
  physics_rest::Put();
}

bool Origin(const Entity& entity, float position[3]) {
  if (!entity.valid()) return false;
  const natives::Result place = Call(id::kGetEntityCoords, Args().E(entity).B(true));
  if (!place.ok || !Finite(place.Vector())) return false;
  FromGame(place.Vector(), position);
  return true;
}

void SetVelocity(const Entity& entity, const float velocity[3]) {
  if (entity.valid()) Call(id::kSetEntityVelocity, Args().E(entity).V(ToGame(velocity)));
}

void SetSpin(const Entity& entity, const float spin[3]) {
  if (!entity.valid()) return;
  Vec3 v;
  v.x = spin[0];
  v.y = spin[1];
  v.z = spin[2];
  Call(id::kSetEntityAngularVelocity, Args().E(entity).V(v));
}

bool Velocity(const Entity& entity, float velocity[3]) {
  if (!entity.valid()) return false;
  const natives::Result result = Call(id::kGetEntitySpeedVector, Args().E(entity).B(false));
  if (!result.ok || !Finite(result.Vector())) return false;
  FromGame(result.Vector(), velocity);
  return true;
}

bool Spin(const Entity& entity, float spin[3]) {
  if (!entity.valid()) return false;
  const natives::Result result = Call(id::kGetEntityRotationVelocity, Args().E(entity));
  if (!result.ok || !Finite(result.Vector())) return false;
  const Vec3 v = result.Vector();
  spin[0] = v.x;
  spin[1] = v.y;
  spin[2] = v.z;
  return true;
}

void SpinAsRead(const Entity& entity, const float spin[3]) {
  float told[3] = {}, now[3] = {};
  for (int i = 0; i < 3; ++i) {
    float one[3] = {};
    one[i] = 1;
    SetSpin(entity, one);
    if (!Spin(entity, now)) break;
    told[i] = now[0] * spin[0] + now[1] * spin[1] + now[2] * spin[2];
  }
  SetSpin(entity, told);
  const bool there = Spin(entity, now) && std::fabs(now[0] - spin[0]) + std::fabs(now[1] - spin[1]) + std::fabs(now[2] - spin[2]) < 0.1f;
  if (!there) SetSpin(entity, spin);
}

void Show(const Entity& entity, bool visible) {
  if (entity.valid()) Call(id::kSetEntityVisible, Args().E(entity).B(visible));
}

void SetAlpha(const Entity& entity, int alpha) {
  if (entity.valid()) Call(id::kSetEntityAlpha, Args().E(entity).I(std::clamp(alpha, 0, 255)).B(false));
}

void ResetAlpha(const Entity& entity) {
  if (entity.valid()) Call(id::kResetEntityAlpha, Args().E(entity));
}

void Collides(const Entity& entity, bool solid) {
  if (entity.valid()) Call(id::kSetEntityCollision, Args().E(entity).B(solid).B(solid).B(false));
}

bool Shown(const Entity& entity) {
  const natives::Result result = Call(id::kIsEntityVisible, Args().E(entity));
  return !result.ok || result.Bool();
}

bool Solid(const Entity& entity) {
  const natives::Result result = Call(id::kGetEntityCollisionDisabled, Args().E(entity));
  return !result.ok || !result.Bool();
}

void Engine(const Entity& vehicle, bool on) {
  if (vehicle.valid()) Call(id::kSetVehicleEngineOn, Args().E(vehicle).B(on).B(true).B(!on));
}

void Ghost(const Entity& entity, bool gone) {
  if (!entity.valid()) return;
  Call(id::kSetEntityVisible, Args().E(entity).B(!gone));
  // As Kerosene calls it: both on or both off, the last value false.
  Call(id::kSetEntityCollision, Args().E(entity).B(!gone).B(!gone).B(false));
  Call(id::kFreezeEntityPosition, Args().E(entity).B(gone));
  Call(id::kSetEntityInvincible, Args().E(entity).B(gone));
}

bool Down(const Entity& ped) { return ped.valid() && Call(id::kIsPedDeadOrDying, Args().E(ped).B(true)).Bool(); }
bool IsFrozen(const Entity& entity) { return Call(id::kIsEntityFrozen, Args().E(entity)).Bool(); }
bool Human(const Entity& ped) { return ped.valid() && Call(id::kIsPedHuman, Args().E(ped)).Bool(); }
bool IsAnimal(const Entity& ped) {
  if (!ped.valid()) return false;
  const natives::Result res = Call(id::kGetIsAnimal, Args().E(ped));
  return res.ok ? res.Bool() : !Human(ped);
}
int Male(const Entity& ped) {
  if (!ped.valid()) return -1;
  const natives::Result male = Call(id::kIsPedMale, Args().E(ped));
  return male.ok ? (male.Bool() ? 1 : 0) : -1;
}
bool EngineRuns(const Entity& vehicle) {
  const natives::Result runs = Call(id::kGetIsVehicleEngineRunning, Args().E(vehicle));
  return !runs.ok || runs.Bool();
}
bool SurelyRuns(const Entity& vehicle) {
  const natives::Result runs = Call(id::kGetIsVehicleEngineRunning, Args().E(vehicle));
  return runs.ok && runs.Bool();
}
bool SirenOn(const Entity& vehicle) {
  if (!vehicle.valid()) return false;
  const natives::Result on = Call(id::kIsVehicleSirenOn, Args().E(vehicle));
  return on.ok && on.Bool();
}
bool RadioOn(const Entity& vehicle) {
  if (!vehicle.valid()) return false;
  const natives::Result on = Call(id::kIsVehicleRadioOn, Args().E(vehicle).B(false));
  return on.ok && on.Bool();
}
void SetRadio(const Entity& vehicle, bool on) {
  if (!vehicle.valid()) return;
  Call(on ? id::kTurnVehicleRadioOn : id::kTurnVehicleRadioOff, Args().E(vehicle).B(false));
}
namespace {
// Two routines of 1.0.2.1 that only look: the vehicle a reference is to, null for anything else; and whether its horn sounds or
// is about to (its horn part has a sound that lives, or one asked for). Each with how it starts, looked at before it is called.
constexpr uint32_t kVehicleOfRva = 0xD35050, kHornSoundsRva = 0xFE6E70;
constexpr uint8_t kVehicleOfStarts[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x76, 0x22, 0x70, 0xFF, 0x48, 0x85, 0xC0, 0x74, 0x1E, 0x48};
constexpr uint8_t kHornSoundsStarts[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x85, 0xC9, 0x74, 0x4E, 0x8B, 0x89, 0x9C, 0x00, 0x00, 0x00};
bool HornsKnown() {
  static const bool known = [] {
    const uintptr_t base = game_image::Get().base;
    uint8_t vehicle_of[sizeof kVehicleOfStarts] = {}, sounds[sizeof kHornSoundsStarts] = {};
    const bool there = game_lock::Known() && kinhook::memory::ReadSafe(base + kVehicleOfRva, vehicle_of, sizeof vehicle_of) &&
                       kinhook::memory::ReadSafe(base + kHornSoundsRva, sounds, sizeof sounds) &&
                       std::memcmp(vehicle_of, kVehicleOfStarts, sizeof vehicle_of) == 0 && std::memcmp(sounds, kHornSoundsStarts, sizeof sounds) == 0;
    log::Line("horns: the game's routines are %s", there ? "where they are known" : "not where 1.0.2.1 has them: no horn is recorded");
    return there;
  }();
  return known;
}
struct HornAsked {
  Entity vehicle;
  uintptr_t base = 0;
  bool sounds = false;
};
void AskTheHorn(void* with) {
  HornAsked& ask = *static_cast<HornAsked*>(with);
  const uintptr_t vehicle = reinterpret_cast<uintptr_t (*)(Entity*)>(ask.base + kVehicleOfRva)(&ask.vehicle);
  ask.sounds = vehicle && reinterpret_cast<bool (*)(uintptr_t)>(ask.base + kHornSoundsRva)(vehicle);
}
}  // namespace
bool HornOn(const Entity& vehicle) {
  if (!kHorns || !vehicle.valid() || !HornsKnown()) return false;
  HornAsked ask{vehicle, game_image::Get().base};
  return game_lock::Under(&AskTheHorn, &ask) && ask.sounds;
}
bool Jumping(const Entity& ped) { return ped.valid() && Call(id::kIsPedJumping, Args().E(ped)).Bool(); }

bool Limp(const Entity& ped) { return ped.valid() && Call(id::kIsPedRagdoll, Args().E(ped)).Bool(); }

bool OnFoot(const Entity& ped) { return game_lock::HasFooting(ped) && Call(id::kIsPedOnFoot, Args().E(ped)).Bool(); }

bool SittingIn(const Entity& ped, const Entity& vehicle) {
  return ped.valid() && vehicle.valid() && Call(id::kIsPedSittingInVehicle, Args().E(ped).E(vehicle)).Bool();
}

bool GettingIntoVehicle(const Entity& ped) {
  return ped.valid() && Call(id::kIsPedGettingIntoAVehicle, Args().E(ped)).Bool();
}

bool InAir(const Entity& ped) { return game_lock::MayAskInAir(ped) && Call(id::kIsEntityInAir, Args().E(ped)).Bool(); }

bool OnItsFeet(const Entity& ped) {
  return ped.valid() && !Jumping(ped) && !InAir(ped) &&
         !Call(id::kIsPedRagdoll, Args().E(ped)).Bool() && OnFoot(ped);
}

float MiddleOverFeet(const Entity& ped) {
  // Where a ped's parts cannot be looked at, only the player is sure to have them all.
  if (!game_lock::Known() && !(ped == Player())) return 0;
  if (!natives::RoomToMake()) return -1;   // no line is begun: it cannot be told now
  float at[3] = {}, hit[3] = {};
  if (!OnItsFeet(ped) || !Where(ped, at, nullptr)) return 0;
  const float down[3] = {at[0], at[1] - 2.0f, at[2]};
  if (!Probe(at, down, hit, ped, kProbeStanding)) return 0;
  const float up = at[1] - hit[1];
  return up > 0.85f && up < 1.15f ? up : 0;   // more or less is a step or a kerb's edge under them
}

float AnimalMiddleOverFeet(const Entity& ped) {
  if (!game_lock::Known() && !(ped == Player())) return 0;
  if (!natives::RoomToMake()) return -1;
  float at[3] = {}, hit[3] = {};
  if (!OnItsFeet(ped) || !Where(ped, at, nullptr)) return 0;
  const float down[3] = {at[0], at[1] - 3.0f, at[2]};
  if (!Probe(at, down, hit, ped, kProbeStanding)) return 0;
  const float up = at[1] - hit[1];
  return up > 0.02f && up < 2.2f ? up : 0;
}

bool Climbing(const Entity& ped) {
  return ped.valid() && (Call(id::kIsPedClimbing, Args().E(ped)).Bool() || Call(id::kIsPedVaulting, Args().E(ped)).Bool());
}

void Jump(const Entity& ped) {
  if (ped.valid()) Call(id::kTaskJump, Args().E(ped).B(true));
}

namespace {

// `place`: where on the ped GET_CURRENT_PED_WEAPON looks (core/gun_place.h).
uint32_t WeaponAt(const Entity& ped, int place) {
  alignas(16) uint64_t out[2] = {};
  Call(id::kGetCurrentPedWeapon, Args().E(ped).U(reinterpret_cast<uint64_t>(out)).I(place).B(false));
  return static_cast<uint32_t>(out[0]);
}

// The same of a hand: it has the weapon once the object is there. Where the game says nothing of the object the place counts.
uint32_t WeaponInAHand(const Entity& ped, int place) {
  const uint32_t weapon = WeaponAt(ped, place);
  if (!IsAWeapon(weapon)) return weapon;
  const natives::Result it = Call(id::kGetWeaponObjectFromPed, Args().E(ped).I(place));
  return it.ok && !it.Ent().valid() ? 0 : weapon;
}

// The weapon the game wants in the right hand: that has it on its way up or down, when it is at no place, and all the time
// where it never gets there.
uint32_t WantedWeapon(const Entity& ped) {
  const natives::Result wanted = Call(id::kGetPedCurrentHeldWeapon, Args().E(ped));
  return wanted.ok ? static_cast<uint32_t>(wanted.cells[0]) : 0;
}

}  // namespace

uint32_t HeldWeapon(const Entity& ped) { return ped.valid() ? WeaponInAHand(ped, kAtTheRightHand) : 0; }

GunAnswers HandsOf(const Entity& ped) {
  GunAnswers has;
  if (!ped.valid()) return has;
  has.right = WeaponInAHand(ped, kAtTheRightHand);
  if (IsAWeapon(has.right)) return has;
  has.left = WeaponInAHand(ped, kAtTheLeftHand);
  has.body[kBack] = WeaponAt(ped, kOnTheBack);
  if (IsAWeapon(has.body[kBack])) has.hangs = HowItHangs(ped, kOnTheBack);
  return has;
}

GunAnswers GunsOf(const Entity& ped) {
  GunAnswers has = HandsOf(ped);
  if (!ped.valid() || InTheHands(has) != 0) return has;
  has.wanted = WantedWeapon(ped);
  for (size_t i = 0; IsAWeapon(has.wanted) && i < std::size(kOnTheBody); ++i) {
    if (i != kBack) has.body[i] = WeaponAt(ped, kOnTheBody[i]);
  }
  return has;
}

uint32_t WeaponOn(const Entity& ped, int place) { return ped.valid() ? WeaponAt(ped, place) : 0; }

Entity WeaponAtPlace(const Entity& ped, int place) {
  if (!ped.valid()) return {};
  const natives::Result res = Call(id::kGetWeaponObjectFromPed, Args().E(ped).I(place));
  return res.ok ? res.Ent() : Entity{};
}

namespace {
// All of the game's ready weapon setups (suppressed AND non-suppressed modded setups: optics, grips, tactical stocks,
// extended mags, lights, preset finishes) out of its own table (1.0.2.1), read once.
const std::vector<ReadySetup>& AllWeaponSetups() {
  static std::vector<ReadySetup> all;
  if (!all.empty() || !game_lock::Known()) return all;
  constexpr uint32_t kTableRva = 0xAAE38B8, kStartRva = 0xAB83EC0;
  const uintptr_t image = game_image::Get().base;
  const auto get = [](uint64_t at, auto* out) { return at >= 0x10000 && kinhook::memory::ReadSafe(at, out, sizeof *out); };
  uint64_t table = 0, start = 0, places = 0;
  uint32_t count = 0;
  if (!get(image + kTableRva, &table) || !get(image + kStartRva, &start) || !get(table + 0x14, &count) || !get(table + 0x18, &places)) return all;
  size_t silenced = 0;
  for (uint32_t i = 0; i < std::min(count, 4096u); ++i) {
    uint32_t place = 0, parts = 0;
    uint8_t valid = 0;
    uint64_t list = 0, weapon = 0, at = 0;
    ReadySetup one;
    if (!get(places + uint64_t{i} * 4, &place) || place == 0 || !get(start + place + 0x19, &valid) || valid != 1) continue;
    if (!get(start + place + 0x20, &one.setup) || !get(start + place + 0x28, &weapon) || !get(weapon + 0x20, &one.weapon)) continue;
    if (!get(start + place + 0x10, &list) || !get(list + 0x1C, &parts) || !get(list + 0x20, &at) || parts > 64) continue;
    one.parts.resize(parts);
    for (uint32_t k = 0; k < parts; ++k) get(at + uint64_t{k} * 4, &one.parts[k]);
    if (one.setup != 0 && !one.parts.empty()) {
      if (SuppressorOf(one.parts) != 0) ++silenced;
      all.push_back(std::move(one));
    }
  }
  log::Line("weapon setups: %zu of the game's %u ready setups kept (%zu silenced, %zu modded non-silenced)", all.size(), count, silenced,
            all.size() - silenced);
  return all;
}
}  // namespace

uint32_t FirstSilencedSetup(uint32_t weapon) {
  for (const ReadySetup& one : AllWeaponSetups()) {
    if (one.weapon == weapon && SuppressorOf(one.parts) != 0) return one.setup;
  }
  return 0;
}

uint32_t SilencedSetup(const Entity& ped, int place, uint32_t weapon) {
  std::vector<uint32_t> parts;
  bool whole = false;   // the game overwrites the list soon after
  if (!HashesOf(id::kGetPartsOfWeaponObject, WeaponAtPlace(ped, place), &parts, &whole) || !whole || parts.empty()) return 0;
  const uint32_t setup = SetupFor(weapon, parts, AllWeaponSetups());
  const uint32_t suppressor = SuppressorOf(parts);
  if (setup != 0 || suppressor != 0) {
    static std::vector<std::pair<uint32_t, uint32_t>> told;   // once per (weapon, setup)
    const std::pair<uint32_t, uint32_t> key{weapon, setup};
    if (std::find(told.begin(), told.end(), key) == told.end()) {
      told.push_back(key);
      log::Line("weapon setups: weapon 0x%08X with %zu parts%s -> setup 0x%08X", weapon, parts.size(),
                suppressor ? " (silenced)" : " (attachments)", setup);
    }
  }
  if (setup == 0) {
    constexpr size_t kMostNotes = 64;
    static std::vector<std::pair<uint32_t, std::vector<uint32_t>>> plain;   // once for each weapon with these parts
    std::sort(parts.begin(), parts.end());
    const std::pair<uint32_t, std::vector<uint32_t>> key{weapon, parts};
    if (plain.size() < kMostNotes && std::find(plain.begin(), plain.end(), key) == plain.end()) {
      plain.push_back(key);
      log::Line("weapon setups: no setup fits 0x%08X, and an actor is given it plain: %s", weapon, NoSetupFits(weapon, parts, AllWeaponSetups()).c_str());
    }
  }
  return setup;
}

bool WeaponParts(const Entity& ped, int place, std::vector<uint32_t>* out) {
  if (!out) return false;
  out->clear();
  const Entity obj = WeaponAtPlace(ped, place);
  if (!obj.valid()) return false;
  std::vector<uint32_t> parts;
  bool whole = false;
  if (!HashesOf(id::kGetPartsOfWeaponObject, obj, &parts, &whole) || !whole) return false;
  parts.erase(std::remove(parts.begin(), parts.end(), 0u), parts.end());
  std::sort(parts.begin(), parts.end());
  parts.erase(std::unique(parts.begin(), parts.end()), parts.end());
  if (parts.size() > 40) parts.resize(40);
  *out = std::move(parts);
  return true;
}

bool SyncWeaponParts(const Entity& ped, int place, const std::vector<uint32_t>& wanted) {
  const Entity obj = WeaponAtPlace(ped, place);
  if (!obj.valid()) return false;
  std::vector<uint32_t> cur;
  bool whole = false;
  if (!HashesOf(id::kGetPartsOfWeaponObject, obj, &cur, &whole)) return false;
  std::sort(cur.begin(), cur.end());
  cur.erase(std::unique(cur.begin(), cur.end()), cur.end());

  std::vector<uint32_t> target = wanted;
  target.erase(std::remove(target.begin(), target.end(), 0u), target.end());
  std::sort(target.begin(), target.end());
  target.erase(std::unique(target.begin(), target.end()), target.end());
  if (target.size() > 40) target.resize(40);

  struct WeaponPartsArray {
    uint64_t head = 0;       // +0x00
    uint32_t count = 0;      // +0x08
    uint32_t capacity = 40;  // +0x0C
    uint32_t stride = 4;     // +0x10
    uint32_t pad[5] = {};    // +0x14..+0x27
    uint32_t items[40] = {}; // +0x28
  };
  static_assert(offsetof(WeaponPartsArray, count) == 0x08);
  static_assert(offsetof(WeaponPartsArray, capacity) == 0x0C);
  static_assert(offsetof(WeaponPartsArray, stride) == 0x10);
  static_assert(offsetof(WeaponPartsArray, items) == kScriptArrayHead);

  std::vector<uint32_t> to_remove;
  for (const uint32_t p : cur) {
    if (p != 0 && !std::binary_search(target.begin(), target.end(), p) && to_remove.size() < 40) to_remove.push_back(p);
  }
  std::vector<uint32_t> to_add;
  for (const uint32_t p : target) {
    if (p != 0 && !std::binary_search(cur.begin(), cur.end(), p) && to_add.size() < 40) to_add.push_back(p);
  }

  if (!to_remove.empty()) {
    alignas(16) WeaponPartsArray arr;
    arr.count = static_cast<uint32_t>(to_remove.size());
    std::memcpy(arr.items, to_remove.data(), to_remove.size() * sizeof(uint32_t));
    Call(id::kRemoveWeaponComponentsFromWeaponObject, Args().E(obj).U(reinterpret_cast<uint64_t>(&arr)));
  }
  if (!to_add.empty()) {
    alignas(16) WeaponPartsArray arr;
    arr.count = static_cast<uint32_t>(to_add.size());
    std::memcpy(arr.items, to_add.data(), to_add.size() * sizeof(uint32_t));
    Call(id::kAddWeaponComponentsToWeaponObject, Args().E(obj).U(reinterpret_cast<uint64_t>(&arr)));
  }
  if (!to_remove.empty() || !to_add.empty()) {
    log::Line("weapon parts: synced place %d (-%zu / +%zu components, %zu total)", place, to_remove.size(), to_add.size(),
              target.size());
  }
  return true;
}

uint32_t AmmoOf(const Entity& ped, uint32_t weapon) {
  if (!ped.valid() || !IsAWeapon(weapon)) return 0;
  const natives::Result is = Call(id::kGetAmmoTypeOfWeapon, Args().E(ped).U(weapon));
  return is.ok ? static_cast<uint32_t>(is.cells[0] & 0xFFFFFFFFu) : 0;
}

int WeaponTint(const Entity& ped, int place) {
  const Entity obj = WeaponAtPlace(ped, place);
  if (!obj.valid()) return 0;
  const natives::Result res = Call(id::kGetObjectTintIndex, Args().E(obj));
  const int tint = res.ok ? res.Int() : 0;
  return tint > 0 && tint < 64 ? tint : 0;
}

void SetWeaponTint(const Entity& ped, int place, int tint) {
  if (tint <= 0 || tint >= 64) return;
  const Entity obj = WeaponAtPlace(ped, place);
  if (!obj.valid()) return;
  Call(id::kSetObjectTintIndex, Args().E(obj).I(tint));
}

bool TakeOffWeapon(const Entity& ped, uint32_t weapon) {
  constexpr uint32_t kTakenOff = 0x8F86DE4Fu;   // the reason the game gives where it takes one away itself
  constexpr int kPlaces = 18;
  if (!ped.valid() || !IsAWeapon(weapon)) return false;
  for (int place = 0; place < kPlaces; ++place) {
    if (WeaponAt(ped, place) != weapon) continue;
    alignas(16) uint64_t guid[4] = {};
    if (!Call(id::kGetGuidOfWeaponAtPlace, Args().E(ped).U(reinterpret_cast<uint64_t>(guid)).I(place).B(false)).Bool() || guid[0] == 0) continue;
    return Call(id::kRemoveWeaponByGuid, Args().E(ped).U(reinterpret_cast<uint64_t>(guid)).U(kTakenOff)).ok;
  }
  return false;
}

FromTheHands HowItHangs(const Entity& ped, int place) {
  FromTheHands off;
  float at[3], hand[3];
  const Entity it = WeaponAtPlace(ped, place);
  if (!it.valid() || !Origin(it, at)) return off;
  if (bones::Place(ped, "wh_r_hand", hand)) off.right = std::hypot(at[0] - hand[0], at[1] - hand[1], at[2] - hand[2]);
  if (bones::Place(ped, "wh_l_hand", hand)) off.left = std::hypot(at[0] - hand[0], at[1] - hand[1], at[2] - hand[2]);
  return off;
}

bool Shooting(const Entity& ped) { return ped.valid() && Call(id::kIsPedShooting, Args().E(ped)).Bool(); }

bool Reloading(const Entity& ped) {
  if (!ped.valid()) return false;
  const natives::Result res = Call(id::kIsPedReloading, Args().E(ped));
  return res.ok && res.Bool();
}

bool Reload(const Entity& ped) {
  if (!ped.valid()) return false;
  const natives::Result res = Call(id::kMakePedReload, Args().E(ped));
  return res.ok && res.Bool();
}

bool FreeAiming() {
  const int player = Call(id::kGetPlayerIndex).Int();
  return Call(id::kIsPlayerFreeAiming, Args().I(player)).Bool();
}

Entity AimedAt() {
  const int player = Call(id::kGetPlayerIndex).Int();
  alignas(16) uint64_t out[2] = {};
  if (!Call(id::kGetEntityPlayerIsFreeAimingAt, Args().I(player).U(reinterpret_cast<uint64_t>(out))).Bool()) return Entity{};
  return Entity{out[0], out[1]};
}

void Bullet(const float from[3], const float to[3], int damage, uint32_t weapon, const Entity& owner) {
  Call(id::kShootSingleBulletBetweenCoords,
       Args().V(ToGame(from)).V(ToGame(to)).I(damage).B(true).U(weapon).E(owner).B(true).F(300.0f).B(false));
}

void Fire(const Entity& ped, const float at[3], int damage) {
  Call(id::kShootTriggerAtCoords, Args().E(ped).V(ToGame(at)).B(true).F(-1.0f).I(0).F(static_cast<float>(damage)));
}

void Kill(const Entity& ped, const Entity& by) {
  if (!ped.valid()) return;
  Call(id::kSetEntityInvincible, Args().E(ped).B(false));
  Unseatable(ped, false);
  Call(id::kSetEntityHealth, Args().E(ped).I(0).E(by).B(false).B(false));
}

void HoldWeapon(const Entity& ped, uint32_t weapon) {
  if (ped.valid()) Call(id::kSetCurrentPedWeapon, Args().E(ped).U(weapon).B(true).I(0).B(false).B(false).I(0));
}

void Unseatable(const Entity& ped, bool stays) {
  if (ped.valid()) Call(id::kSetPedCanBeKnockedOffVehicle, Args().E(ped).I(stays ? 1 : 0));
}

void Invincible(const Entity& entity, bool safe) {
  if (entity.valid()) Call(id::kSetEntityInvincible, Args().E(entity).B(safe));
}

uint64_t ModelOf(const Entity& entity) {
  if (!entity.valid()) return 0;
  return Call(id::kGetEntityModel, Args().E(entity)).cells[0];
}

void DeletePed(Entity* ped) {
  if (!ped->valid()) return;
  Call(id::kSetEntityAsMissionEntity, Args().E(*ped).B(true).B(true));
  // The native takes the reference by address and clears it.
  alignas(16) uint64_t reference[2] = {ped->a, ped->b};
  Call(id::kDeletePed, Args().U(reinterpret_cast<uint64_t>(reference)));
  *ped = Entity{};
}

void DeleteVehicle(Entity* vehicle) {
  if (!vehicle->valid()) return;
  Call(id::kSetEntityAsMissionEntity, Args().E(*vehicle).B(true).B(true));
  alignas(16) uint64_t reference[2] = {vehicle->a, vehicle->b};
  Call(id::kDeleteVehicle, Args().U(reinterpret_cast<uint64_t>(reference)));
  *vehicle = Entity{};
}

void DeleteObject(Entity* object) {
  if (!object->valid()) return;
  Call(id::kSetEntityAsMissionEntity, Args().E(*object).B(true).B(true));
  alignas(16) uint64_t reference[2] = {object->a, object->b};
  Call(id::kDeleteEntity, Args().U(reinterpret_cast<uint64_t>(reference)));
  *object = Entity{};
}

bool GameplayView(View* out) {
  return ViewFrom(id::kGetGameplayCamCoord, id::kGetGameplayCamRot, id::kGetGameplayCamFov, out);
}

bool RenderedView(View* out) {
  return ViewFrom(id::kGetFinalRenderedCamCoord, id::kGetFinalRenderedCamRot, id::kGetFinalRenderedCamFov, out);
}

bool GroundSurface(const float position[3], float* height, float normal_game[3], float from_height) {
  Vec3 from = ToGame(position);
  from.z = from_height;
  alignas(16) float found[4] = {};
  alignas(16) float normal[4] = {};
  const natives::Result result = Call(id::kGetGroundZAndNormal, Args()
                                                                   .V(from)
                                                                   .U(reinterpret_cast<uint64_t>(found))
                                                                   .U(reinterpret_cast<uint64_t>(normal)));
  if (!result.ok || !result.Bool() || !std::isfinite(found[0])) return false;
  if (height) *height = found[0];
  if (normal_game) {
    if (std::isfinite(normal[0]) && std::isfinite(normal[1]) && std::isfinite(normal[2]) && normal[2] > 0.01f) {
      normal_game[0] = normal[0];
      normal_game[1] = normal[1];
      normal_game[2] = normal[2];
    } else {
      normal_game[0] = 0.0f;
      normal_game[1] = 0.0f;
      normal_game[2] = 1.0f;
    }
  }
  return true;
}

bool Ground(const float position[3], float* height, float from_height) {
  return GroundSurface(position, height, nullptr, from_height);
}

bool Water(const float position[3], float ground, float* height) {
  // The place's own height chooses which water the game looks at: Kerosene asks just over the ground first,
  // then higher up, and takes a surface only over the ground and not far over it.
  const float refs[2] = {ground + 3.0f, std::max(ground, 0.0f) + 40.0f};
  for (const float ref : refs) {
    Vec3 at = ToGame(position);
    at.z = ref;
    alignas(16) float found[4] = {};
    const natives::Result result = Call(id::kGetWaterHeightNoWaves, Args().V(at).U(reinterpret_cast<uint64_t>(found)));
    if (!result.ok || !result.Bool()) continue;
    const float w = found[0];
    if (std::isfinite(w) && w > ground + 0.3f && w < ground + 80.0f && w > -20.0f && w < 300.0f) {
      *height = w;
      return true;
    }
  }
  return false;
}

bool Probe(const float from[3], const float to[3], float hit[3], const Entity& ignore, int what,
           uint64_t struck_entity[2], float hit_normal[3]) {
  // The pair Kerosene uses for its probes, as checked there in the game: everything (-1), one
  // entity left out, options 7; the result's status is 2 when the test ran.
  const natives::Result test =
      Call(id::kStartSyncLosProbe, Args().V(ToGame(from)).V(ToGame(to)).I(what).E(ignore).I(7));
  if (!test.ok) return false;
  alignas(16) uint64_t struck[2] = {}, end[2] = {}, normal[2] = {}, entity[2] = {};
  const natives::Result result = Call(id::kGetShapeTestResult, Args()
                                                                   .I(test.Int())
                                                                   .U(reinterpret_cast<uint64_t>(struck))
                                                                   .U(reinterpret_cast<uint64_t>(end))
                                                                   .U(reinterpret_cast<uint64_t>(normal))
                                                                   .U(reinterpret_cast<uint64_t>(entity))
                                                                   .B(false));
  if (struck_entity) {
    struck_entity[0] = entity[0];
    struck_entity[1] = entity[1];
  }
  if (!result.ok || result.Int() != 2 || (struck[0] & 0xFF) == 0) return false;
  Vec3 at;
  std::memcpy(&at, end, sizeof(float) * 3);
  if (!Finite(at)) return false;
  FromGame(at, hit);
  if (hit_normal) {
    Vec3 n;
    std::memcpy(&n, normal, sizeof(float) * 3);
    if (Finite(n)) {
      FromGame(n, hit_normal);   // a direction turns as a place does
    } else {
      hit_normal[0] = hit_normal[1] = hit_normal[2] = 0;
    }
  }
  return true;
}

bool IsVehicle(const Entity& entity) {
  if (!entity.valid()) return false;
  const natives::Result result = Call(id::kIsEntityAVehicle, Args().E(entity));
  return result.ok && result.Bool();
}

void Focus(const float position[3]) { Call(id::kSetFocusPosAndVel, Args().V(ToGame(position)).V(Vec3{})); }

void ClearFocus() { Call(id::kClearFocus); }

namespace {
std::atomic<float> g_time_scale{1.0f};
}

void TimeScale(float scale) {
  Call(id::kSetTimeScale, Args().F(scale));
  g_time_scale.store(scale, std::memory_order_relaxed);
}
float TimeScaleTold() { return g_time_scale.load(std::memory_order_relaxed); }

namespace {

// The game's timer (1.0.2.1): its per-frame update (game+0x2226040) takes the frame's seconds (at least 1/30,
// at most 1/15), multiplies them by the time scale and puts a step under the float at game+0x6847660 up to it.
// The timer's start (game+0x2226130) sets that float once, with `mov dword [rip+disp], 0x39AEC33E` (1/3000 s)
// at game+0x2226190: those ten bytes are checked before the float is touched.
constexpr uintptr_t kSmallestStepRva = 0x6847660;
constexpr uintptr_t kSmallestStepSetRva = 0x2226190;
constexpr uint32_t kGamesSmallestStep = 0x39AEC33Eu;

// The float, once the instruction that sets it is as it was read; null otherwise.
float* SmallestStepCell() {
  static std::atomic<int> checked{0};   // 0 not yet, 1 as read, -1 not
  const game_image::Image& image = game_image::Get();
  if (!image.base) return nullptr;
  float* const cell = reinterpret_cast<float*>(image.base + kSmallestStepRva);
  int state = checked.load(std::memory_order_acquire);
  if (state == 0) {
    const uintptr_t at = image.base + kSmallestStepSetRva;
    state = -1;
    if (Readable(at, 10) && Readable(reinterpret_cast<uint64_t>(cell), 4)) {
      const auto* code = reinterpret_cast<const uint8_t*>(at);
      int32_t disp = 0;
      uint32_t value = 0;
      std::memcpy(&disp, code + 2, 4);
      std::memcpy(&value, code + 6, 4);
      if (code[0] == 0xC7 && code[1] == 0x05 && value == kGamesSmallestStep &&
          at + 10 + static_cast<intptr_t>(disp) == reinterpret_cast<uintptr_t>(cell)) {
        state = 1;
      }
    }
    if (state < 0) log::Line("world: the game's timer is not as read; FAF and a pause run the world at 1%%");
    checked.store(state, std::memory_order_release);
  }
  return state > 0 ? cell : nullptr;
}

// The timers the frame's update (game+0x22266f0 on, 1.0.2.1) counts for the world: the one with the world's speed, and
// one the same call for call but for a speed of 1. Their addresses are in the instructions that load them for it.
struct TimerCode {
  uintptr_t at;           // lea rcx, [rip + disp]
  int32_t disp;
  uint8_t after[11];      // the rest of the call's arguments
};
constexpr TimerCode kScaledTimer = {0x2226741, 0x089987F8, {0xC5, 0xF8, 0x28, 0xCF, 0xC5, 0x78, 0x29, 0xC2, 0x41, 0xB1, 0x01}};
constexpr TimerCode kPlainTimer = {0x222678A, 0x0871CFD7, {0xC5, 0xF8, 0x28, 0xCF, 0x41, 0xB1, 0x01, 0xC5, 0x78, 0x29, 0xCA}};

const void* TimerOf(const TimerCode& code) {
  const uintptr_t base = game_image::Get().base;
  const uintptr_t at = base + code.at;
  if (!Readable(at, 7 + sizeof(code.after))) return nullptr;
  const auto* bytes = reinterpret_cast<const uint8_t*>(at);
  if (bytes[0] != 0x48 || bytes[1] != 0x8D || bytes[2] != 0x0D || std::memcmp(bytes + 3, &code.disp, 4) != 0 ||
      std::memcmp(bytes + 7, code.after, sizeof(code.after)) != 0) {
    return nullptr;
  }
  const uintptr_t timer = at + 7 + static_cast<intptr_t>(code.disp);
  return Readable(timer, sizeof(GameTimer)) ? reinterpret_cast<const void*>(timer) : nullptr;
}

bool CopyTimers(const void* plain, const void* scaled, GameTimer* to_plain, GameTimer* to_scaled) {
  __try {
    std::memcpy(to_plain, plain, sizeof(GameTimer));
    std::memcpy(to_scaled, scaled, sizeof(GameTimer));
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

bool WriteFloat(float* cell, float value) {
  __try {
    *reinterpret_cast<volatile float*>(cell) = value;
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

}  // namespace

bool Timers(GameTimer* plain, GameTimer* scaled) {
  static const void* plain_at = nullptr;
  static const void* scaled_at = nullptr;
  static int checked = 0;   // 0 not yet, 1 as read, -1 not (the script thread's)
  if (!game_image::Get().base) return false;
  if (checked == 0) {
    plain_at = TimerOf(kPlainTimer);
    scaled_at = TimerOf(kScaledTimer);
    checked = plain_at && scaled_at ? 1 : -1;
  }
  return checked > 0 && CopyTimers(plain_at, scaled_at, plain, scaled);
}

const GameTimer* WorldTimer() {
  GameTimer plain, scaled;
  return Timers(&plain, &scaled) ? static_cast<const GameTimer*>(TimerOf(kScaledTimer)) : nullptr;
}

float GamesSmallestStep() {
  float games = 0.0f;
  std::memcpy(&games, &kGamesSmallestStep, 4);
  return games;
}

bool SmallestStep(float seconds) {
  float* const cell = SmallestStepCell();
  if (!cell) return false;
  // Never 0 (nor a denormal): the timer keeps the step's inverse.
  const bool ours = seconds >= 1e-7f && std::isfinite(seconds);
  if (!ours) physics_rest::GivenBack();
  return WriteFloat(cell, ours ? seconds : GamesSmallestStep());
}

float SmallestStepNow() {
  float* const cell = SmallestStepCell();
  return cell ? *reinterpret_cast<volatile float*>(cell) : 0.0f;
}

float ClockHours() {
  const int hours = Call(id::kGetClockHours).Int();
  const int minutes = Call(id::kGetClockMinutes).Int();
  const int seconds = Call(id::kGetClockSeconds).Int();
  return static_cast<float>(hours) + static_cast<float>(minutes) / 60.0f + static_cast<float>(seconds) / 3600.0f;
}

void SetClockHours(float hours) {
  if (!std::isfinite(hours)) return;
  const int seconds = ClockSecond(hours);
  Call(id::kSetClockTime, Args().I(seconds / 3600).I(seconds / 60 % 60).I(seconds % 60).B(false));
}

void StopClock(bool stopped) { Call(id::kPauseClock, Args().B(stopped).B(false)); }

namespace {

// The weather the game is kept on, 0 for none.
uint32_t KeptWeather() {
  uint64_t kept[2] = {};
  uint64_t other[2] = {};
  Call(id::kGetForcedWeather, Args().U(reinterpret_cast<uint64_t>(kept)).U(reinterpret_cast<uint64_t>(other)));
  return static_cast<uint32_t>(kept[0]);
}

// The game's way of setting a weather (Kerosene's reading of its handler, research/weather): the
// name's hash, now, kept, over a time, that time, flags (2: the clouds change at once), and one
// more cell.
void SetWeather(uint32_t name, bool kept) {
  Call(id::kSetWeatherType, Args().U(name).B(true).B(kept).B(false).F(0.0f).I(kept ? 2 : 0).B(false));
}

}  // namespace

void KeepWeather(uint32_t name) { SetWeather(name, true); }

uint32_t WeatherNow() { return static_cast<uint32_t>(Call(id::kGetNextWeatherType).cells[0]); }

void FreeWeather(uint32_t before) {
  Call(id::kClearOverrideWeather);
  Call(id::kClearWeatherTypePersist);
  // A kept weather that is not one of the cycle's stays kept after that. Setting one of the cycle's
  // the cycle's way ends it: the weather from before, or the one the game just moved to.
  if (KeptWeather() && before) SetWeather(before, false);
  if (KeptWeather()) SetWeather(WeatherNow(), false);
  if (KeptWeather()) {
    Call(id::kSetRandomWeatherType, Args().B(false).B(false));
    SetWeather(WeatherNow(), false);
  }
}

uint32_t WeatherKept() { return KeptWeather(); }

SkyNow Sky() {
  SkyNow sky;
  const natives::Result hours = Call(id::kGetClockHours), minutes = Call(id::kGetClockMinutes), seconds = Call(id::kGetClockSeconds);
  const auto among = [](const natives::Result& read, int count) { return read.ok && read.Int() >= 0 && read.Int() < count; };
  if (among(hours, 24) && among(minutes, 60) && among(seconds, 60)) {
    sky.hour = static_cast<float>(hours.Int()) + static_cast<float>(minutes.Int()) / 60.0f + static_cast<float>(seconds.Int()) / 3600.0f;
  }
  uint64_t from[2] = {}, to[2] = {}, blend[2] = {};
  const auto at = [](uint64_t* cells) { return reinterpret_cast<uint64_t>(cells); };
  const natives::Result state = Call(id::kGetCurrWeatherState, Args().U(at(from)).U(at(to)).U(at(blend)));
  float part = -1;
  std::memcpy(&part, blend, sizeof(part));
  if (state.ok && part >= -0.01f && part <= 1.01f && static_cast<uint32_t>(from[0]) != 0 && static_cast<uint32_t>(to[0]) != 0) {
    sky.from = static_cast<uint32_t>(from[0]);
    sky.to = static_cast<uint32_t>(to[0]);
    sky.blend = std::clamp(part, 0.0f, 1.0f);
  }
  const natives::Result rain = Call(id::kGetRainLevel);
  if (rain.ok && rain.Float() >= 0 && rain.Float() <= 1.01f) sky.rain = std::min(rain.Float(), 1.0f);
  return sky;
}

void TellWeather(const SkyNow& sky) {
  if (!sky.weather() || !(sky.blend >= 0 && sky.blend <= 1)) return;
  Call(id::kSetCurrWeatherState, Args().U(sky.from).U(sky.to).F(sky.blend).B(false));
}

int GameMinuteMs() {
  const natives::Result ms = Call(id::kGetMillisecondsPerGameMinute);
  return ms.ok && ms.Int() > 0 && ms.Int() < 10000000 ? ms.Int() : 0;
}

void SetWetness(float level) {
  if (level > 0.001f) {
    const float value = std::clamp(level, 0.0f, 1.0f);
    Call(id::kSetWetness, Args().F(value));
    Call(id::kSetPuddles, Args().F(value * 0.85f));
  } else {
    Call(id::kClearWetness);
    Call(id::kSetPuddles, Args().F(-1.0f));
  }
}

namespace camera {

bool On(const View& view, std::string* error) {
  if (g_camera >= 0 && Call(id::kDoesCamExist, Args().I(g_camera)).Bool()) {
    Set(view);
    Call(id::kSetCamActive, Args().I(g_camera).B(true));
    Call(id::kRenderScriptCams, Args().B(true).B(false).I(0).B(true).B(false).I(0));
    return true;
  }
  g_camera = -1;
  for (const char* kind : {"DEFAULT_SCRIPTED_CAMERA", "DEFAULT_SCRIPTED_FLY_CAMERA"}) {
    const natives::Result made = Call(id::kCreateCamera, Args().U(Joaat(kind)).B(false));
    if (!made.ok) {
      *error = "CREATE_CAMERA is not in this build, or faulted";
      return false;
    }
    if (made.Int() < 0) continue;
    g_camera = made.Int();
    log::Line("game: made a %s, handle %d", kind, g_camera);
    break;
  }
  if (g_camera < 0) {
    *error = "the game made no script camera";
    return false;
  }
  Call(id::kSetCamActive, Args().I(g_camera).B(true));
  Set(view);
  Call(id::kRenderScriptCams, Args().B(true).B(false).I(0).B(true).B(false).I(0));
  return true;
}

void Set(const View& view, bool cut) {
  if (g_camera < 0) return;
  for (int i = 0; i < 3; ++i) g_camera_at[i] = view.position[i];
  Call(id::kSetCamCoord, Args().I(g_camera).V(ToGame(view.position)).B(cut));
  Call(id::kSetCamRot, Args().I(g_camera).V(RotationOf(view)).I(kRotationOrder).B(cut));
  if (view.fov > 0) Call(id::kSetCamFov, Args().I(g_camera).F(view.fov));
}

void Off() {
  if (g_camera >= 0) {
    Call(id::kSetCamActive, Args().I(g_camera).B(false));
    Call(id::kDestroyCam, Args().I(g_camera).B(false));
    log::Line("game: the script camera %d is gone", g_camera);
  }
  g_camera = -1;
  Call(id::kRenderScriptCams, Args().B(false).B(false).I(0).B(true).B(false).I(0));
}

bool TakeOut(int handle, const float at[3]) {
  if (handle == g_camera || !Call(id::kDoesCamExist, Args().I(handle)).Bool() || !Call(id::kIsCamRendering, Args().I(handle)).Bool()) return false;
  float seen[3] = {};
  FromGame(Call(id::kGetFinalRenderedCamCoord).Vector(), seen);
  if (std::hypot(seen[0] - at[0], seen[1] - at[1], seen[2] - at[2]) > 0.5f) return false;
  Call(id::kSetCamActive, Args().I(handle).B(false));
  Call(id::kDestroyCam, Args().I(handle).B(false));
  if (g_camera < 0) Call(id::kRenderScriptCams, Args().B(false).B(false).I(0).B(true).B(false).I(0));
  return true;
}

void Lens(float f_number, float focus) {
  if (g_camera < 0) return;
  // What _SET_CAM_DOF_PARAMS reads behind its pointer (its code in build 1.0.2.1):
  // floats packed four bytes each, then five switches of a byte each.
  struct Params {
    float f_number;
    float f_number_range[2];     // the game's own: 0.5 to 256
    float focal_length;          // mm, on a frame 24 mm high; used only under its switch
    float focal_length_range[2]; // the game's own: 35 to 50
    uint8_t use_f_number;
    uint8_t use_f_number_range;
    uint8_t use_focal_length;    // the field of view comes from the focal length, not SET_CAM_FOV
    uint8_t use_focal_length_range;
    uint8_t other;
    uint8_t unused[3];
  };
  static_assert(sizeof(Params) == 0x20, "the game reads this structure by its offsets");
  Params params{};
  params.f_number = f_number;
  params.f_number_range[0] = 0.5f;
  params.f_number_range[1] = 256.0f;
  params.focal_length = 35.0f;
  params.focal_length_range[0] = 35.0f;
  params.focal_length_range[1] = 50.0f;
  params.use_f_number = 1;
  Call(id::kSetCamDofParams, Args().I(g_camera).U(reinterpret_cast<uint64_t>(&params)));
  Call(id::kSetCamFocusDistance, Args().I(g_camera).F(focus));
}

void MotionBlur(float strength) {
  if (g_camera < 0) return;
  const float clamped = std::clamp(strength, 0.0f, 1.0f);
  Call(id::kAllowMotionBlurDecay, Args().I(g_camera).B(false));
  Call(id::kSetCamMotionBlurStrength, Args().I(g_camera).F(clamped));
}

bool IsOn() { return g_camera >= 0; }
int Handle() { return g_camera; }
const float* At() { return g_camera_at; }

bool Rendering() { return g_camera >= 0 && Call(id::kIsCamRendering, Args().I(g_camera)).Bool(); }

void KeepUp(const View& view) {
  constexpr int kEveryFrames = 30;
  static int countdown = kEveryFrames;
  if (g_camera < 0 || --countdown > 0) return;
  countdown = kEveryFrames;
  if (!Call(id::kDoesCamExist, Args().I(g_camera)).Bool()) {
    log::Line("game: the script camera %d is lost; making it again", g_camera);
    g_camera = -1;
    std::string error;
    if (!On(view, &error)) log::Line("game: the script camera could not be made again: %s", error.c_str());
    return;
  }
  if (!Call(id::kIsCamRendering, Args().I(g_camera)).Bool()) {
    log::Line("game: the script camera %d is not rendered; rendering it again", g_camera);
    Call(id::kSetCamActive, Args().I(g_camera).B(true));
    Call(id::kRenderScriptCams, Args().B(true).B(false).I(0).B(true).B(false).I(0));
  }
}

}  // namespace camera

}  // namespace gta6d::game
