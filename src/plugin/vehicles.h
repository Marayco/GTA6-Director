#pragma once

// The film's vehicles in the game: the ones this director made.
//
// A vehicle is asked for from any thread and made on the game's script thread over some frames
// (plugin/spawn.h). Once it is there it is made the director's own, put over its mark, let down
// on its wheels and then held where it came to rest. Places are in the director's space
// (plugin/game.h), headings in radians; a mark is the ground under the vehicle's middle.

#include <cstdint>
#include <string>
#include <vector>

#include "core/vehicle_kinds.h"
#include "plugin/natives.h"

namespace gta6d::vehicles {

struct Vehicle {
  uint64_t id = 0;            // the director's own number for it, never used twice
  uint64_t tag = 0;           // what the asker gave with it (the film's item)
  std::string model;          // the model's name, such as "banshee"
  uint32_t preset = 0;        // the version put on it; 0 for the model as it comes
  natives::Entity entity;
  float mark[3] = {};         // the ground under its middle, where the director keeps it
  float heading = 0;
  float position[3] = {};     // where the game has its origin now
  float lift = 0;             // how far its origin rests above its mark, measured when it landed
  float length = 0, width = 0;   // the model's box, metres; 0 when the game did not say
  float floor = 0;            // how far its origin is over its box's floor; 0 when the game did not say
  bool settled = false;       // it is held now (not falling onto its mark)
  bool landed = false;        // it came to rest on its wheels there; false: it was stood there exactly
  bool visible = true;
  bool engine = false;        // its engine runs
  bool there = false;         // the game still has it
};

// How the asks went.
struct Making {
  bool can = false;           // the game's scripts run and this build can make vehicles
  size_t waiting = 0;         // asked for and not made yet
  uint64_t serial = 0;        // counts finished asks
  bool failed = false;        // the last one failed
  std::string note;
  uint64_t tag = 0;           // the last one's
};

// Adds the vehicles' step to the script tick. Before script_tick::Install, and after actors::Init
// (which steps the spawner). Reads the list of kinds the plugin carries (data/vehicles.txt).
void Init();
// The kinds the picker offers (core/vehicle_kinds.h ParseVehicleList).
const std::vector<VehicleKind>& Kinds();
// Asks for a vehicle of this model with the ground under its middle at `mark`. Returns at once;
// asks are made in turn, one at a time. `tag` comes back with it (List, State).
bool Make(const std::string& model, uint32_t preset, const float mark[3], float heading, uint64_t tag, std::string* error);
Making State();
std::vector<Vehicle> List();
bool Find(uint64_t id, Vehicle* out);
// Whether this entity of the game's is one of the director's vehicles.
bool Owns(const natives::Entity& entity);
// Why the last ask with this tag made no vehicle; false when it did, or is still to be made.
bool Failed(uint64_t tag, std::string* note);
// The box of a model as the game has it, in metres (its length, its width, how far its origin is
// over its floor), without making one. On the script thread, waiting for it; false with the reason.
bool Size(const std::string& model, float* length, float* width, float* floor, std::string* error);
// A new mark: it is carried there and, once the mark stays, let down on its wheels and held again.
bool Move(uint64_t id, const float mark[3], float heading);
bool SetVisible(uint64_t id, bool visible);
bool SetEngine(uint64_t id, bool on);
// Takes it out of the game. Done on a later tick: one made less than two seconds ago waits.
bool Remove(uint64_t id);
// An ask not yet made is dropped. False when there is none with this tag.
bool Forget(uint64_t tag);
// Takes every vehicle out, on the script thread, waiting for it (the plugin is leaving).
void RemoveAllNow();

}  // namespace gta6d::vehicles
