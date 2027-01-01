#pragma once

// Who and what the game has near any place, from its own stores of all peds, vehicles and objects, of Xbox Series 1.0.2.1. The
// lists of what is around a ped (game::Nearby) are that ped's: with the picture elsewhere, or their ped put aside, nobody
// who is seen is on them.
//
//   game+0xABBE7C0   a store's address by its kind, 8 bytes each: 2 the vehicles, 3 the peds, 4 the objects
//     store +0x00 the first, +0x08 the size of one, +0x0C how many there is room for, +0x10 how many there are,
//           +0x28 a state each, 4 bytes: in use when all bits of the mask at +0x30 are set
//   each     +0x30 its kind, +0x34 bit 0 that nothing hides it, +0x70 where it is within its cell of the map, 32 m
//            across, +0x7C and +0x7E which cell that is, x and y (read in the running game, 2026-12-27: 0.00 m from
//            what the native says), +0x9C its number: bits 0 to 16 its place in the store, 17 to 21 its kind; +0xE8
//            bits 18 to 21 its population, not yet as the native has it (game::PopulationOf)
//     an object besides +0x28 its body, none while its place is only seen, +0x40, +0x50 and +0x60 its own right, forward and up along the game's axes, +0xB0 its state: bit 1
//           that it is broken, bits 8 and 9 that it is one of the map's (read in the running game, 2026-12-28), bit 6 that it is
//           none of those that move their parts by themselves
//     its body +0x1B0 where its parts are that hang together by joints, 48 bytes each as core/scenery_watch.h JointsOf has them,
//           +0x1B8 how many, +0x1BC the place of the first in the store of all of them, +0x1C0 the same three for the frame before,
//           and +0x1D0 the number of the frame they were made for: each frame has a third of that store, and three frames later its
//           parts are written over (read of a lamp post in the running game, 2026-12-28: standing, knocked over by a car, and whole
//           again)
//   game+0x1FBBAC0   the reference scripts have of it (it, out, how): how 2 makes one where there is none, 0 does not
//   game+0x98F84A0   the store of those references: +0x0C how many there is room for, 1850, +0x10 how many there are. One goes
//                    only with what it is of, and with none left the game ends itself (game+0xD3BBEF; seen 2026-12-28)
//   game+0x4E929D0   what the game knows of a model by its number, which one's description has at +0x5C: +0x60 its key
//   game+0x4DD11E0   what it keeps of an object by the object's number: +0x27C the number of what it is a broken off part of
//   game+0x4DE6250   how the one with a number is fastened, null when it is not: +0x10 what it is fastened to, null for
//                    nothing, +0x50 where on the bone, 3 numbers, metres, +0x60 its turn on it, x y z w, +0xC0 the bone
//                    (read of four things fastened in the running game, 2026-12-27: just what they were fastened with)
//   game+0x4EAA5A0   the weapon an object is, by the object's number, null when it is none: this is how the game itself asks
//                    whether an object is a weapon (game+0x1F88880). Its item entry is at +0x28 of it, and there at +0x20 the
//                    canonical base weapon hash (as game+0x1345970 and GET_CURRENT_PED_WEAPON read it).
//   game+0x52CAC70   an entity's 16-byte persistent map GUID (entity, out_guid16) -> out_guid16
//   game+0x5258970   folds a 16-byte aligned map GUID into a 64-bit persistent map id (out_id, aligned_guid16) -> id
//
// The natives that give a ped's lists look an entry up in the same stores by the same state and mask, and make its
// reference with the same call, with the natives' lock held as here.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/scenery_watch.h"
#include "plugin/natives.h"

namespace gta6d::pools {

enum class Kind : uint32_t { Vehicles = 2, People = 3, Objects = 4 };

struct Near {
  // An object has one here only when it was made for somebody before: ReferenceTo makes one.
  natives::Entity entity;
  uint32_t number = 0;       // as Kept's
  uint64_t model = 0;
  float away = 0;            // metres from the place
  bool shown = false;        // nothing hides it, as the game keeps it; not tried in the running game yet
  uint32_t population = 0;   // game::PopulationOf
  // Of an object that is fastened to something: to what and how, along the bone's own axes, the turn x, y, z, w. `on` as
  // `entity`: of a thing nobody has asked for it is none, and `fastened` says it all the same.
  bool fastened = false;
  natives::Entity on;
  // What that is, also when nobody has a reference of it: its number (as Kept's, of its own kind) and its model, 0 where that is not
  // known. All of it nothing when it is in none of the game's stores any more: it may be gone while the thing still hangs on it.
  uint32_t on_number = 0;
  uint64_t on_model = 0;
  int bone = -1;
  float offset[3] = {}, turn[4] = {};
  // Of such a one too, where Weapons() is true: whether it is the object of a weapon, and of which; 0: that could not be read.
  bool is_weapon = false;
  uint32_t weapon = 0;
};

// On the script thread. Whether the stores can be read: `player`, the person's character, is found in the peds' where the
// game says it is. Until it once was, nothing else is read of them; after a fault never again. Not for the objects.
bool Known(const natives::Entity& player);

// On the script thread, once Known: the nearest within `within` metres of `place`, at most kMostNear, the nearest first.
// `all`: how many the game has. `most`: more than kMostNear, where more are wanted, up to kMostAtAll. False when nothing
// could be read. How objects are fastened is told only where the game's routine for it is known (Fastenings).
bool Fastenings();
// Whether the object of a weapon can be told from any other: only where the game's code for it is known.
bool Weapons();
// Whether persistent map ids can be read for objects: only where the game's routines for them are known and have not faulted.
bool MapIds();
inline constexpr size_t kMostNear = 48, kMostAtAll = 1024;
bool Around(Kind kind, const float place[3], float within, std::vector<Near>* out, size_t* all = nullptr, size_t most = kMostNear);

// Single-lock snapshot of an object from Store 4 (Kind::Objects), for moving map objects (world_things) and mission props
// (thing_ways): zero script native calls, and no new script references are created.
struct ThingSample {
  uint32_t number = 0;        // as Kept's: place, kind, and generation
  uint64_t id = 0;            // persistent 64-bit map id (0 for dynamic/non-map objects, or when MapIds() is false)
  uint64_t model = 0;         // 64-bit model key
  float at[3] = {};           // in the game's axes (+0x70/+0x7C/+0x7E)
  float axes[9] = {};         // right, forward, up along the game's axes (+0x40/+0x50/+0x60)
  uint32_t state = 0;         // +0xB0 raw state bits (kBroken, kRests, kOfTheMap)
  bool of_the_map = false;    // (+0xB0 & 0x300) != 0
  bool broken = false;        // (+0xB0 & 0x02) != 0
  bool body = false;          // (+0x28) != 0
  bool shown = false;         // (+0x34 & 0x01) != 0
  bool fixed = false;         // (+0x34 & 0x20000) != 0
  bool solid = false;         // (+0x31 & 0x02) != 0
  bool part = false;          // (+0x100 & 0x20) != 0 (or part_of != 0 when detail is read)
  bool mission = false;       // (+0xE8 & 0x380000) == 0x180000
  uint32_t population = 0;    // game::PopulationOf
  uint32_t part_of = 0;       // number of what it broke off from, 0 for none (populated when detail is read)
  bool fastened = false;
  uint32_t on_number = 0;
  uint64_t on_model = 0;
  natives::Entity on;         // known reference of what it is fastened to, without making a new one
  int bone = -1;
  float offset[3] = {};
  float turn[4] = {};
  bool is_weapon = false;
  uint32_t weapon = 0;
  natives::Entity entity;     // known reference without making a new one
};
// On the script thread: walks Store 4 (Kind::Objects) in one game_lock::Under call with zero native calls. `at` is in director
// axes (as Around); when `at` is null or `within <= 0`, every active object in Store 4 is returned. When `detail` is true, also
// reads part_of, fastening, and weapon fields. False when the store could not be read.
bool ObjectsAround(const float at[3], float within, std::vector<ThingSample>* out, bool detail = false);
// On the script thread: reads the listed object numbers (with full detail) from Store 4 in one game_lock::Under lock; objects that
// are gone are omitted from `out`. False when the store could not be read.
bool ObjectsByNumber(const std::vector<uint32_t>& numbers, std::vector<ThingSample>* out);
// On the script thread: gets the known script reference for an entity/object number, or creates one when `make` is true and enough
// references remain for the game (kLeftForTheGame). False when the entity is gone or no reference is available.
bool ReferenceOfNumber(uint32_t number, bool make, natives::Entity* out);

// One as its store has it: nothing is asked of the game for it and nothing made.
inline constexpr uint32_t kBroken = 0x2, kRests = 0x40, kOfTheMap = 0x300;   // of `state`
inline constexpr uint32_t kPlaceBits = 0x1FFFF;   // of `number`: its place in the store
struct Kept {
  uint32_t number = 0;     // names it as long as it is there: its place in the store, its kind, and which of those that had the place
  uint32_t flags = 0;      // bit 0: nothing hides it
  uint32_t state = 0;
  bool body = false;       // it has one: things run into it, and a blast breaks it
  float at[3] = {};        // the game's axes
  float axes[9] = {};      // its own right, forward and up, along the game's
};
// On the script thread: every object the game has, wherever it is. False when they could not be read.
bool Objects(std::vector<Kept>* out);
struct Jointed {
  uint32_t number = 0;     // as Kept's
  uint32_t known = 0;      // the frame its parts were made for as they were last read (SceneryKeeper::JointsMade), 0 for none
};
// On the script thread: how the parts of these objects stand that hang together by joints, one each and in their order; not `read`
// where an object is gone, has no body or its parts make no sense, nor where they are those that are known. False when they could not
// be read: after a fault never again, of the joints alone.
bool Joints(const std::vector<Jointed>& things, std::vector<SceneryJoints>* out);

// Active articulated vegetation object snapshot from Store 4 (zero script references created).
struct VegObject {
  uint32_t number = 0;
  uint64_t id = 0;          // persistent 64-bit map id when available, else 0
  uint64_t model = 0;       // 64-bit model hash
  float at[3] = {};         // world position in director axes
  uint32_t state = 0;       // +0xB0 raw state (kBroken, kRests, 0x10 articulated)
  uintptr_t body = 0;       // +0x28 physics/joint body (0 while dormant)
  uintptr_t frag = 0;       // +0x38 fragInst
  uintptr_t joints_ptr = 0; // body + 0x1B0 current 3x4 joint delta array
  uintptr_t joints_prev = 0;// body + 0x1C0 previous 3x4 joint delta array
  uint32_t joint_count = 0; // body + 0x1B8 joint count
  uint32_t joint_made = 0;  // body + 0x1D0 frame number
  natives::Entity entity;   // known reference without making a new one
};
// On the script thread: walks Store 4 once and returns ONLY active articulated vegetation objects
// (body != 0, state & 0x10, !(state & kRests), joints in [2..64], unfastened) within `radius` metres
// of any passer position in `passers_xyz` (director axes, 3 floats per passer). Skips dormant plants at 0 cost.
bool ActiveVegetationNear(const float* passers_xyz, size_t passer_count, float radius, std::vector<VegObject>* out);
// On the script thread: locates a single plant in Store 4 by persistent `map_id` (when non-zero) or
// by `model` + nearest world position within `radius` metres (director axes). Includes dormant plants (body == 0).
bool FindVegetation(uint64_t map_id, uint64_t model, const float director_at[3], float radius, VegObject* out);
// On the script thread: reads one Store 4 object's VegObject fields by object `number`.
bool ReadVegetationByNumber(uint32_t number, VegObject* out);

// Where a vehicle or one of the people is, as its store has it: nothing is asked of the game for it and nothing made. Around makes a
// reference for each it gives, and of those the game has only so many.
struct Place {
  uint32_t number = 0;     // as Kept's
  float at[3] = {};        // the film's axes, what game::Where gives
  uint64_t model = 0;      // with `models`
};
// On the script thread, once Known: all the vehicles or all the people the game has, wherever they are. False when they could not be read.
bool Places(Kind kind, std::vector<Place>* out, bool models = false);

struct More {
  uint64_t model = 0;
  uint32_t part_of = 0;    // the number of what it broke off from, 0 for none
  bool fastened = false;
  natives::Entity known;   // the reference somebody has of it already
  uint32_t on_number = 0;  // as Near's
  uint32_t flags = 0, state = 0;   // as Kept's, and so
  float at[3] = {};                // ... by the game's axes
  int bone = -1;                   // as Near's
};
// On the script thread: false when it is gone. Of another `kind` than an object, `part_of` and `state` say nothing.
bool Ask(uint32_t number, More* out, Kind kind = Kind::Objects);
// On the script thread: the reference of an object, or of one of another `kind`, the natives want, made where there is none yet. None
// when it is gone, or when the game has too few of them left.
natives::Entity ReferenceTo(uint32_t number, Kind kind = Kind::Objects);

// On the script thread: how often the whole store of objects was walked through so far, by Around and by Objects. Whoever can wait for a
// tick in which nobody does looks here.
uint32_t Walks();

// The game's store of references, for the log and the diagnostic. For any thread; all 0 where it is not known.
struct References {
  uint32_t used = 0, room = 0, most = 0;   // `most`: at one time, as far as was looked
};
References Count();
// How many of each the game has, for the log. For any thread; false where that is not known.
bool HowMany(uint32_t* vehicles, uint32_t* people, uint32_t* objects);

}  // namespace gta6d::pools
