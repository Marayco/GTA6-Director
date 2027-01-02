#pragma once

// Making a ped, a vehicle or an object.
//
// GTA VI has no CREATE_PED: a script asks for a ped with an asynchronous native that hands back a
// task, and the ped is there when the task is done, some frames later. The call needs a token for
// the task's type in the calling script's own program, found through the game's thread block; the
// task is held with the engine's own strong handle while it runs. The whole sequence is ViceHook's
// (docs/SPAWNING.md) with Kerosene's search for the thread block's slot (src/spawn.cpp), both MIT,
// and its addresses are Xbox Series 1.0.2.1's: on another build nothing here is tried.
//
// A new ped is invisible until it is shown, and belongs to the script that made it.
//
// On the game's script thread only (plugin/script_tick.h).

#include <cstdint>
#include <string>
#include <vector>

#include "core/health.h"
#include "core/left_behind.h"
#include "plugin/natives.h"

namespace gta6d::spawn {

enum class Stage { kNone, kRunning, kDone, kFailed };

struct Ticket {
  Stage stage = Stage::kNone;
  natives::Entity entity;   // when done: the ped or the vehicle
  std::string error;        // when failed
  int frames = 0;           // the task ran for
  uint32_t state = 0;       // of the task, as the game last had it: 5 made, 6 and 7 not
  uint32_t late = 0;        // when failed: the game is at it all the same, under this number (StillAtIt); 0: it is not
};

// Asks the game for a ped of this model (core/model_key.h) at a place in the GAME's space, with a
// heading in radians. Returns a ticket's number, or 0 with the reason. A few at once: past them an ask is
// refused (Busy) until one has ended and its ticket was taken.
uint32_t AskPed(uint64_t model, const natives::Vec3& place, float heading, std::string* error);
// The same for a vehicle.
uint32_t AskVehicle(uint64_t model, const natives::Vec3& place, float heading, std::string* error);
// The same for an object (a prop): no heading, it comes as the model stands.
uint32_t AskObject(uint64_t model, const natives::Vec3& place, std::string* error);
// The same for a weapon or for what one throws or shoots, as a thing by itself with its own colours (core/weapon_thing.h): by the
// hash of the weapon or by that of the ammunition, the other 0. Refused, with nothing asked of the game, where the game's
// routines are not those of 1.0.2.1, where the game knows none with that hash, and for one that did not come before.
uint32_t AskWeaponThing(uint32_t weapon, uint32_t ammo, const natives::Vec3& place, std::string* error, uint32_t setup = 0,
                        const std::vector<uint32_t>& parts = {});
// Whether any can be asked for: those routines are there, looked at once, and nothing went wrong with one (WeaponThingsOff), after
// which none is asked for until the plugin is loaded anew.
bool KnowsWeaponThings(std::string* why);
void WeaponThingsOff(const std::string& why);
// This one is not asked for again until the plugin is loaded anew: what came was not what was wanted.
void NeverAgain(uint32_t hash);
// An inventory item (a weapon is one) for a ped. The ticket is done with no entity.
enum class Fit {
  kKeep,         // held or worn if there is room for it
  kSwapRemove,   // takes the place of one of its kind, which is removed (not dropped)
  kStore,        // into the inventory only
};
// `setup`: one of the game's ready setups of the weapon, which comes with its parts (core/gun_setups.h); 0 the plain one.
uint32_t AskItem(const natives::Entity& ped, uint32_t item, uint32_t count, Fit fit, std::string* error, uint32_t setup = 0);
// Whether an ask has to wait now: enough are under way, the studio lights are coming on, or the game has few references left.
bool Busy();
// The same for what hangs on somebody's body: it goes behind the people, the vehicles and what the hands have.
bool BusyForWorn();
// Raises concurrent spawn limits (core/asks_at_once.h ForSync) while hydrating a standing crowded scene.
void SetFastSync(bool fast);
bool FastSync();
// How many asks are running or not yet taken.
size_t InFlight();

// What was made and not yet taken by whoever asked, or too late for them: the city's sweep and a recording leave
// these alone.
std::vector<natives::Entity> Unclaimed();
// Whether the game is still at an ask that was given up (Ticket::late), or what it made of it has yet to go.
bool StillAtIt(uint32_t late);
// Every frame: looks whether the task is done. What was made and nobody took, or came after its ask was given up, is
// taken out of the game again, a vehicle being out of the way until then (core/made_ask.h).
void Step();
// The plugin is leaving (any thread): no ask is taken from now on, those under way have no askers any more, and what the
// game still makes of them goes out again.
void TakeNoMore();
// ... and that much of `most_ms` is waited for as it takes, no longer than the game's scripts run. What was made and could
// not be taken out is added to `left`. Not on the script thread.
void LeaveNow(std::vector<LeftEntity>* left, uint32_t most_ms);
// How the ask stands. A ticket that is done or failed is forgotten once read with `take`.
Ticket Look(uint32_t ticket, bool take);

// What the search found, for the log and the probe commands.
struct Facts {
  int tls_slot = -1;
  uint64_t program = 0;
  uint32_t ped_token = 0;
  uint32_t vehicle_token = 0;
  uint64_t token_program = 0;   // the program the tokens were last read in
  uint32_t asked = 0;
  uint32_t made = 0;
  uint32_t entities = 0;   // of those made, the ones that ended with a ped or a vehicle (not a give)
  uint32_t failed = 0;
  uint32_t left_pinned = 0;   // tasks that never finished and were left held
};
Facts Get();

// How it stands, for plugin/health.h: from any thread, and nothing is tried by it.
health::Part Health();

}  // namespace gta6d::spawn
