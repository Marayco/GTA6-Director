#pragma once

// The game, in the director's terms.
//
// The film and the editor work in one space whatever the game: Y up, right-handed, a heading of 0
// looking along -z and growing to the left, angles in radians (core/fly_camera.h). GTA VI's world
// is Z up with +y north, so a place goes across as
//
//     game (x, y, z) = ours (x, -z, y)          ours (x, y, z) = game (x, z, -y)
//
// which is a turn of the axes and no mirror: a heading about the up axis is the same number in
// both, and so are a pitch and a roll. An entity's heading is radians in the game, and on build
// 1.0.2.1 so is a camera's rotation (seen in the running game; LearnCameraUnits can check it against
// the game's own camera, the way Kerosene learns it). A ped is put by its feet and read by its
// middle (plugin/actors.h).
//
// Everything here calls natives: on the game's script thread only (plugin/script_tick.h).

#include <string>
#include <vector>

#include "core/game_timer.h"
#include "core/recorded_sky.h"
#include "core/gun_place.h"
#include "plugin/natives.h"

namespace gta6d::game {

using natives::Entity;

// A camera's view, in the director's space.
struct View {
  float position[3] = {};
  float yaw = 0;      // radians
  float pitch = 0;
  float roll = 0;     // positive tips the camera to the right
  float fov = 50;     // degrees, vertical
};

natives::Vec3 ToGame(const float position[3]);
void FromGame(const natives::Vec3& game, float position[3]);

// The camera natives' unit of rotation.
enum class Units { kUnknown, kDegrees, kRadians };
Units CameraUnits();
void SetCameraUnits(Units units);
// While the unit is unknown: compares the gameplay camera's rotation with the way from it to the
// player; after a dozen frames that agree the unit is known. Until then degrees are assumed.
void LearnCameraUnits();

// The player's ped; none while there is none (a load, a cutscene of the game's own).
Entity Player();
bool Exists(const Entity& entity);
bool Wreck(const Entity& vehicle);      // burnt out, or its engine has drowned
bool BurntOut(const Entity& vehicle);   // burnt out only: a drowned one is whole again once it is out of the water
// Where an entity stands and its heading (radians).
bool Where(const Entity& entity, float position[3], float* heading);
// Puts it there, exactly (no settling on the ground).
void Put(const Entity& entity, const float position[3], float heading);
// Puts its origin there: no offset of the game's own (a ped's Put goes by its feet).
void PutOrigin(const Entity& entity, const float position[3], float heading);
// Asks the game to load the ground and buildings' collision there (REQUEST_COLLISION_AT_COORD, as Kerosene's teleport
// does): a ped or vehicle asked for far from the camera waits for it (a car 140 m away took 33 s, 2026-12-17).
void LoadCollisionAt(const float place[3]);
// How far a person's middle (Where) is above their feet, from the ground under them; 0 when they are not on their feet, or
// stand over an edge, below 0 while no line may be begun (natives::RoomToMake). AnimalMiddleOverFeet allows smaller/taller animal capsules (0.02..2.2 m).
float MiddleOverFeet(const Entity& ped);
float AnimalMiddleOverFeet(const Entity& ped);
// Moves an entity's origin there, its heading and what it is doing left as they are (a walker kept on its plan).
void Shift(const Entity& entity, const float origin[3], bool keep_motion = false);
// Turns it to face `heading` (radians) where it stands.
void Face(const Entity& entity, float heading);
void Freeze(const Entity& entity, bool frozen);
bool Leans(const Entity& ped);   // off the upright, to the front, the back or a side
// Before somebody is taken out of the seat of a vehicle that leans, or has while they sat in it (`leaned`): neither turned nor
// frozen until the game has them upright, whoever asks for it, and then as they were last asked to be (core/seat_exit.h).
// They stood on their head beside a car on its roof.
void LetGoFromSeat(const Entity& ped, bool leaned);
void HoldThoseLetGo();   // each tick
// The vehicle a ped sits in or is getting into; not valid for one on foot.
Entity VehicleOf(const Entity& ped);
// Puts a ped on a seat of a vehicle at once: -1 the driver's, 0 the one beside it, and so on.
void Seat(const Entity& ped, const Entity& vehicle, int seat);
// The ped on a seat of a vehicle (the same numbers); not valid for an empty one.
Entity InSeat(const Entity& vehicle, int seat);
// What the game's own list for `ped` holds of what is around it (its AI's: GET_PED_NEARBY_VEHICLES, or
// GET_PED_NEARBY_PEDS for people), each once. False when the list could not be read. Kerosene found that
// these natives hand back the game's own array instead of filling the buffer they are given. While they are not asked, as too few
// references are left, it is those around it in the game's stores.
bool Nearby(const Entity& ped, bool vehicles, std::vector<Entity>* out);
// The mod items on a vehicle, as the game's own list has them (Kerosene's src/vehpresets.cpp items(): its paint,
// livery, body, wheels and tuning alike), none 0. False when it could not be read.
bool ItemsOn(const Entity& vehicle, std::vector<uint32_t>* out);
// The kit the vehicle has, a hash (0: none, or the game did not say), and every preset the game has for that kit, whichever
// of them the vehicle was made with.
uint32_t ModKitOf(const Entity& vehicle);
bool PresetsOfKit(const Entity& vehicle, std::vector<uint32_t>* out);
// The slot a mod item goes in (Kerosene's src/vehshop.cpp); 0 when the game does not say.
uint32_t SlotOfItem(uint32_t item);
// How the game counts an entity among its population (GET_ENTITY_POPULATION_TYPE, as Kerosene's
// src/world.cpp reads it; GTA V's numbers: 1 to 5 the street's own random kinds, 7 a mission's); 0 unknown.
uint32_t PopulationOf(const Entity& entity);
// Whether a ped is a player's.
bool IsPlayer(const Entity& ped);
// The vehicle the person's character was in last (GET_PLAYERS_LAST_VEHICLE); not valid for none.
Entity LastVehicle();
// The game's people and traffic made this frame, as a share of its own (1): 0 makes none. The natives hold
// only for the frame they are called in (Kerosene's src/world.cpp). `parked_too`: the parked cars as the traffic.
void PopulationThisFrame(float people, float traffic, bool parked_too);
// The lasting limit of the game's traffic, which that is kept under too, 1 as the game starts (core/traffic_cap.h). False where
// it is not found in the game's code. The second puts it back to 1. On the script thread.
bool TrafficCap(float* cap);
void ClearTrafficCap();
// Whether one of the game's controls can be held off (HoldControl): any thread, once the natives are bound.
bool CanHoldControls();
// One of the game's controls does nothing for this frame, nor does any other on the same button or stick: whose it is (0
// the player's, 1 the camera's, 2 the menus') and the hash of its name. It is the game's again in the next frame. False
// when the call did not work.
bool HoldControl(int type, uint32_t action);
// Has a ped go to a vehicle's door and get in with the game's own moves, giving up after `ms`: `pace` 1
// walks there, 2 runs. It walked 1.3 m and sat at the wheel within four seconds (2026-12-16).
void GetIn(const Entity& ped, const Entity& vehicle, int seat, int ms, float pace);
// Has a ped get out of the vehicle it sits in with the game's own moves (TASK_LEAVE_ANY_VEHICLE, as
// Kerosene calls it): the door, the step down. It stands beside the door afterwards.
void GetOut(const Entity& ped);
// How many places for people the game counts on a vehicle model (by its key): the cabin's seats and, in
// this game, places on its roof, its bonnet and its boot (a Banshee has 6, an Asterope 7). 0 unknown.
int PlacesOn(uint64_t model);
// An entity's turn as the game has it, in radians: about its side (nose up), about its length
// (leaning), and its heading.
bool Turn(const Entity& entity, float turn[3]);
void SetTurn(const Entity& entity, const float turn[3]);
// Its origin, as PutOrigin puts it.
bool Origin(const Entity& entity, float position[3]);
// How fast it goes from now on, in metres a second along the director's axes, and how fast it turns,
// in radians a second about the game's axes (the third is its heading's).
void SetVelocity(const Entity& entity, const float velocity[3]);
void SetSpin(const Entity& entity, const float spin[3]);
// How it goes now, as SetVelocity takes it.
bool Velocity(const Entity& entity, float velocity[3]);
// How it turns now, about axes that need not be SetSpin's (the entity's own, or the world's). SpinAsRead has it turn as Spin
// said it did: what Spin says of a turn about each of the world's axes is asked first, which nothing sees within a tick.
bool Spin(const Entity& entity, float spin[3]);
void SpinAsRead(const Entity& entity, const float spin[3]);
void Show(const Entity& entity, bool visible);
void SetAlpha(const Entity& entity, int alpha);
void ResetAlpha(const Entity& entity);
// Whether the game's scripts have it drawn (IS_ENTITY_VISIBLE), and whether anything can run into it
// (GET_ENTITY_COLLISION_DISABLED); true as well when the game does not say, for both are so of nearly everything.
bool Shown(const Entity& entity);
bool Solid(const Entity& entity);
// Whether anything can run into it (SET_ENTITY_COLLISION).
void Collides(const Entity& entity, bool solid);
// Out of the scene without leaving it, as Kerosene hides the player's character: not drawn, met by
// nothing, held where it stands and not to be hurt; and back. Only hidden, the person's character was
// still a body in the scene: a film vehicle driven over it killed it and the game took the person to
// a hospital, with its fades and its mission's start (2026-12-16).
void Ghost(const Entity& entity, bool gone);
// A vehicle's engine at once: off, its driver does not start it again; on, it is the driver's.
void Engine(const Entity& vehicle, bool on);
// Whether a ped is dead or dying (IS_PED_DEAD_OR_DYING, as Kerosene's src calls it).
bool Down(const Entity& ped);
// A person, not an animal (IS_PED_HUMAN; Kerosene's src/peds.cpp asks it the same way).
bool Human(const Entity& ped);
// An animal ped (GET_IS_ANIMAL, falling back to !Human if unavailable).
bool IsAnimal(const Entity& ped);
// Whether it is held where it is (_IS_ENTITY_FROZEN); false as well when the game does not say.
bool IsFrozen(const Entity& entity);
// A man (1) or a woman (0) as the game says (IS_PED_MALE); -1 when it cannot be asked. Not the body the MetaPed keys
// are built for (plugin/wardrobe.h Gender): a man of the city answered 0 there on 2026-12-17.
int Male(const Entity& ped);
// Whether a ped is in a jump (IS_PED_JUMPING, as Kerosene's player.cpp asks it), and the game's own jump for
// one (TASK_JUMP, as its npc.cpp gives it): from where it stands, or on along where it goes.
bool Jumping(const Entity& ped);
// Whether a vehicle's engine runs: the bit SET_VEHICLE_ENGINE_ON sets and clears, read from the game's own handler
// (2026-12-26). True when the game does not say.
bool EngineRuns(const Entity& vehicle);
bool SurelyRuns(const Entity& vehicle);   // the same, but false when the game does not say
bool SirenOn(const Entity& vehicle);
bool RadioOn(const Entity& vehicle);
void SetRadio(const Entity& vehicle, bool on);
// Whether a vehicle's horn sounds, whoever sounds it (core/horn_told.h): no native says it, so the game's own routine for it is asked.
// False as well where that is not where it is known. Script thread.
bool HornOn(const Entity& vehicle);
bool Limp(const Entity& ped);        // the game's ragdoll has it: its physics move the body
bool OnFoot(const Entity& ped);      // in no vehicle; false of somebody the game has not wholly there yet
bool SittingIn(const Entity& ped, const Entity& vehicle);   // IS_PED_SITTING_IN_VEHICLE: actually seated, not still climbing in
bool GettingIntoVehicle(const Entity& ped);                 // IS_PED_GETTING_INTO_A_VEHICLE: during door-open / climb-in task
bool InAir(const Entity& ped);       // false as well of somebody the game cannot be asked about
bool OnItsFeet(const Entity& ped);   // on foot on the ground: not in a jump, a fall or the game's ragdoll
void Jump(const Entity& ped);
// Climbing or vaulting (IS_PED_CLIMBING, IS_PED_VAULTING): over the whole of a climb onto a car's roof, never jumping
// (measured 2026-12-18).
bool Climbing(const Entity& ped);
// The gun, each native called as Kerosene's src calls it: the weapon in a
// ped's right hand (GET_CURRENT_PED_WEAPON; the game's Unarmed or 0 for nothing, 0 too while its object is not there); whether a shot
// left its weapon in this frame (IS_PED_SHOOTING); whether the person aims (IS_PLAYER_FREE_AIMING), and at whom
// (GET_ENTITY_PLAYER_IS_FREE_AIMING_AT; none: invalid); a bullet of `weapon` from one place to another, fired by
// `owner`, with its sound and its hit (SHOOT_SINGLE_BULLET_BETWEEN_COORDS); a ped shot dead by `by`, as
// Kerosene's one-hit gun does it (it can be hurt from then: SET_ENTITY_HEALTH 0); a thing that cannot be hurt.
uint32_t HeldWeapon(const Entity& ped);
// What is where on them (core/gun_place.h, whose InTheRightHand is the question for all): in the hands, the left and the back only
// with nothing in the right one, and how far what is on the back hangs from the hands; and besides, with nothing in either, what
// is wanted there and what else hangs on the body. The object a weapon at a place is, and how far that is from the hands.
GunAnswers HandsOf(const Entity& ped);
GunAnswers GunsOf(const Entity& ped);
Entity WeaponAtPlace(const Entity& ped, int place);
uint32_t WeaponOn(const Entity& ped, int place);   // which that is
FromTheHands HowItHangs(const Entity& ped, int place);
// The game's setup that comes nearest to `weapon` as they have it at `place` (suppressed or non-suppressed modded
// attachments/furniture, core/gun_setups.h); 0 when plain, or the game has no matching setup, or did not say. Script thread.
uint32_t SilencedSetup(const Entity& ped, int place, uint32_t weapon);
// Exact attached CWeaponComponentInfo hashes on the weapon object at `place` (GET_PARTS_OF_WEAPON_OBJECT). Script thread.
bool WeaponParts(const Entity& ped, int place, std::vector<uint32_t>* out);
// Diffs current vs wanted component hashes on the weapon object at `place` and applies exact REMOVE/ADD calls
// (verified 1.0.2.1 natives 0x6F96CA1470CDD36D & 0x7EB4D8252084C7E1). Script thread.
bool SyncWeaponParts(const Entity& ped, int place, const std::vector<uint32_t>& wanted);
// The hash of the ammunition `weapon` takes, as the game says it of somebody who carries one; else 0. Script thread.
uint32_t AmmoOf(const Entity& ped, uint32_t weapon);
// The first of the game's setups of `weapon` with a suppressor, 0 for none. Script thread.
uint32_t FirstSilencedSetup(uint32_t weapon);
// Weapon object paintjob / tint index at `place` (GET_OBJECT_TINT_INDEX / SET_OBJECT_TINT_INDEX). Script thread.
int WeaponTint(const Entity& ped, int place);
void SetWeaponTint(const Entity& ped, int place, int tint);
// Takes `weapon` from them, out of the hand or off the body: it goes within some frames, and nothing falls. False when it is at no
// place. Script thread.
bool TakeOffWeapon(const Entity& ped, uint32_t weapon);
bool Shooting(const Entity& ped);
bool Reloading(const Entity& ped);
bool Reload(const Entity& ped);
bool FreeAiming();
Entity AimedAt();
void Bullet(const float from[3], const float to[3], int damage, uint32_t weapon, const Entity& owner);
// The gun in the ped's hand fires at `at`, with its flash, its sound and its recoil.
void Fire(const natives::Entity& ped, const float at[3], int damage);
void Kill(const Entity& ped, const Entity& by);
void Invincible(const Entity& entity, bool safe);
// Whether a blow can throw it off a motorbike, a bicycle or a jet ski it rides.
void Unseatable(const Entity& ped, bool stays);
// A weapon the ped has put in its hands, or the game's Unarmed to put it away (SET_CURRENT_PED_WEAPON).
void HoldWeapon(const Entity& ped, uint32_t weapon);
// The model's 64-bit key (core/model_key.h).
uint64_t ModelOf(const Entity& entity);
// Takes a ped this director made out of the world. The reference is none afterwards.
void DeletePed(Entity* ped);
void DeleteVehicle(Entity* vehicle);
void DeleteObject(Entity* object);

// The game's own camera (the one behind the player), and the view the frame is drawn from.
bool GameplayView(View* out);
bool RenderedView(View* out);
// The height of the ground under a place (the highest ground below 1,000 m). False for none.
bool Ground(const float position[3], float* height, float from_height = 1000.0f);
// Ground height and game-space surface normal (nx, ny, nz with nz up) under a place. False for none.
bool GroundSurface(const float position[3], float* height, float normal_game[3], float from_height = 1000.0f);

// The height of the water's surface over a place whose ground is at `ground` (GET_WATER_HEIGHT_NO_WAVES, as
// Kerosene's src/teleport.cpp asks it). False when there is none there, or it is not over that ground.
bool Water(const float position[3], float ground, float* height);

// Where a line from `from` to `to` first meets the world, leaving `ignore` out. `what` says which
// things stop it (kProbe...). False when it meets nothing, or the game ran no test. `struck`,
// when given, gets the two cells of the entity met (zero for the map); `normal`, the face's normal there.
// The mask, as measured in this build (2026-12-15, a line straight down through a spawned ped
// standing on a floor): 1 met the floor, 4 and 8 met the ped (at its top; 8 a little lower, the
// body rather than the capsule), 2, 16, 32, 64, 128 and 256 met nothing there. The same layout as
// the series has had: 1 the map, 2 vehicles, 4 and 8 peds, 16 props.
constexpr int kProbeAll = -1;
constexpr int kProbeStanding = 1 | 2 | 16;   // what a person can stand on: the map, vehicles, props
constexpr int kProbeFixed = 1 | 16;          // and what of that does not drive off
bool Probe(const float from[3], const float to[3], float hit[3], const Entity& ignore = Entity{}, int what = kProbeAll,
           uint64_t struck_entity[2] = nullptr, float normal[3] = nullptr);
// Whether an entity is a vehicle (IS_ENTITY_A_VEHICLE, as Kerosene's src/spooner.cpp asks it).
bool IsVehicle(const Entity& entity);

// The world streams around this place instead of the player (the camera is far from him).
void Focus(const float position[3]);
void ClearFocus();
// The world's speed: 1 its own. The game takes it for one frame: asked every frame while not 1.
void TimeScale(float scale);
float TimeScaleTold();   // the last one set (1 before that)
// The game's timers (core/game_timer.h): the one the world moves by, and the same without the world's speed. Both are
// updated once a frame, before the scripts run. False if this build's are not where they were read.
bool Timers(GameTimer* plain, GameTimer* scaled);
// The first of the two where it lies, for who asks in the midst of a frame. Null where Timers is false.
const GameTimer* WorldTimer();
// The least the world moves in a frame, in seconds; under a ten-millionth (never 0: the timer keeps the step's
// inverse) the game's own (1/3000 s). The game's
// timer puts a scaled step under it up to it, so a time scale of 0 still runs the world about 1%: a held fight fired
// again after a minute and a half. False if
// this build's timer is not as it was read (then nothing is written). With the game's own back its physics have every frame again
// (plugin/physics_rest.h).
bool SmallestStep(float seconds);
// What the timer has now (0 when it could not be read), and the game's own (1/3000 s).
float SmallestStepNow();
float GamesSmallestStep();

// The game's clock: its time of day, in hours (13.5 is half past one). It runs about 18 times as
// fast as a real one; stopped, the time of day stands.
float ClockHours();
void SetClockHours(float hours);
void StopClock(bool stopped);
// The weather, by the hash of the game's name for it (core/weather_kinds.h): set at once and kept,
// the game's own cycle of weathers stopped. WeatherNow is the hash of the one the sky is going to.
void KeepWeather(uint32_t name);
uint32_t WeatherNow();
// The weather back to the game: its cycle goes on, from `before` (the weather it had) where it can.
void FreeWeather(uint32_t before);
// The one the game is kept on, the director's or a script's of its own; 0 for none.
uint32_t WeatherKept();
// The hour, the two weathers the sky is between, how far, and how much it rains. What could not be read, or cannot be, is not in it.
SkyNow Sky();
// The sky between two weathers, as Sky has it, at once. Nothing is kept: told no more it goes over into the second within a minute
// of the world's time and on from there, or to the one the game is kept on. Hashes the game has no weather for do nothing.
void TellWeather(const SkyNow& sky);
// The real milliseconds a minute of the game's day has before what the hour and the weather make of them. For the log; 0: not read.
int GameMinuteMs();
// Road wetness and puddles (0..1), or negative to return to weather-driven default.
void SetWetness(float level);

// The director's own camera: a script camera of the game's, placed every frame.
namespace camera {
// Makes it at `view` and has the game draw from it. False, with the reason, when the game made none.
bool On(const View& view, std::string* error);
// `cut`: the view does not go on from the one before, and the game begins its light and what it keeps of the pictures
// before anew (core/cut_told.h). For the one tick in which it is put there.
void Set(const View& view, bool cut = false);
// Its lens: the aperture as an f-number (1.4 wide open, a shallow picture; 16 nearly all of it
// sharp; core/lens.h for one that blurs nothing) and the distance in metres that is in focus. A
// camera that was never given a lens has none: the game draws all of its picture sharp.
void Lens(float f_number, float focus);
// Native engine per-pixel velocity-buffer motion blur strength (0..1) on the script camera.
void MotionBlur(float strength);
// The game draws from its own camera again.
void Off();
bool IsOn();
int Handle();
// The game says it draws from it.
bool Rendering();
// Each frame the camera is on: once a second, the camera is made again when the game has destroyed it, and
// rendered again when the game has gone back to its own (a far trip has the game load the place, and after the
// load it renders its own camera: seen 2026-12-16, the script camera there but not rendered).
void KeepUp(const View& view);
// Where Set last had it, in the director's space.
const float* At();
// A camera of a plugin that has gone, last told to be at `at`: taken out if the game still draws from it there, and it
// draws from its own again. False for one that is not that camera any more.
bool TakeOut(int handle, const float at[3]);

}  // namespace camera

}  // namespace gta6d::game
