#pragma once

// Reads how the game has the insides of buildings switched, for the film of a recording and for the log (core/place_state.h), and its
// lamps (core/lamp_state.h), of Xbox Series 1.0.2.1. Nothing is switched here.
//
//   game+0x9DF7928   how many blocks the table of the groups of map pieces has, game+0x9DF7930 where it is
//   game+0xA024230   the store of the map's pieces: +0x108 their boxes, six int16 each (off the place, half the size, for x, y and z),
//                    +0x118, +0x128 and +0x138 their places as floats, each with how many there is room for behind it, +0x40 how many there are
//   game+0x7528990   where the places with lamps are, game+0x752898C how many
//   game+0x75289A0   where the lamp kinds are, game+0x752899C how many (stride 0x20, +0x08 subkinds ptr)
//   game+0x75289B0   where the lamps are, game+0x75289AC how many
//   game+0xAB468C0   CTimeCycle (+0x70 modifier ptrs, +0x78 count, +0x88 sorted hash->ptr table, +0x90 count);
//                    game+0xAB4BB04 primary script modifier index (-1 none), game+0xAB4BB08 strength
//   game+0xABBE7E0   the store of the objects, as plugin/pools.h has it. Each +0xBC the number of its lamp, 0 for none
//
// They are only read where the code round them is as known, and one never again once three looks in a row met what cannot be in it
// (core/table_looks.h). What a tick does of it stays under a tenth of a millisecond, or about that once a film is open whose
// recording has as many changes of the groups as one can keep.

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/film_insides.h"
#include "core/film_rooms.h"
#include "core/lamp_state.h"
#include "core/place_state.h"
#include "plugin/body_capture.h"
#include "plugin/natives.h"

namespace gta6d::place_state {

// Its step of every frame. Before script_tick::Install.
void Init();

// A recording begins, and is over: what was kept of it until then, null when nothing could be read. From any thread; `now` and
// below on the recorder's clock.
void Begin();
std::shared_ptr<const PlaceRecord> Snapshot(double now);
std::shared_ptr<const PlaceRecord> End(double now);
// Each tick of it, on the script thread: where the picture is taken from (null: not known), and the people of it.
void WhileRecording(double now, const float* picture, const std::vector<body_capture::Seen>& people);

// A film is open and its place has come: the log says how the game stands against its recordings. On the script thread.
void FilmIsOpen(std::vector<WorldPlace> places);

// The game's table of map groups as it stands right now. False when not readable or changing. On the script thread.
bool ReadGroupsNow(std::vector<MapGroup>* out);

// Where the pieces of these groups stand (core/film_rooms.h), and of each how far they reach: a group stays where it is, so each is read
// once, all together in about 5 ms. One that could not be read, or has none, has no boxes. Null: the store is not as known. On the script thread.
const std::unordered_map<uint64_t, std::vector<PieceBox>>* BoxesOf(const std::vector<uint64_t>& keys);

// The primary script timecycle modifier as it stands right now (hash 0 when none). False when not readable. On the script thread.
bool ReadTimecycleNow(uint32_t* hash, float* strength);

// Active lamp presets as they stand right now (subkind hash -> preset hash). False when not readable. On the script thread.
bool ReadLampPresetsNow(std::map<uint32_t, uint32_t>* out);

// The camera rests at a place: the log says how the inside there is, and how the film's recordings had it. On the script thread.
void SayTheInside(const InsideNow& now, const float place[3], const std::vector<WorldPlace>& recorded);

// The answer to `insides state`: all of this for where the picture is taken from now. It takes a second or so, a part in each tick.
// Not on the script thread. Empty, with the reason, when the game's scripts stand.
std::string StateReply(std::string* error);

// One look at all of it, a part after the other over several ticks. On the script thread.
class Look {
 public:
  // `pieces`: those of the map whose groups are wanted, in order.
  explicit Look(std::vector<uint32_t> pieces) : pieces_(std::move(pieces)) {}
  // One at nothing but the lamps in an inside, for the film of a recording.
  explicit Look(const InsideSeen& inside);
  // As many parts as fit into `ms`, one at least. True once it has been through.
  bool Step(double ms);
  bool done() const { return part_ == Part::Done; }

  std::vector<MapGroup> groups;    // as MapGroupsOf has them; empty: not read
  std::vector<uint64_t> holders;   // the keys of those that hold one of the pieces, in order
  std::optional<LampsSeen> lamps;  // none: not read
  std::optional<int> modifier;     // the number of the timecycle modifier that is on, below 0 none; no number: not read
  double hour = -1;                // below 0: not read
  std::vector<MapGroup> of_inside;   // of the inside's lamps those that are all on or all off, by LampKey; empty: not read
  double longest_ms = 0;           // the longest of its ticks

  size_t on() const;               // of the groups
  size_t off() const;              // ... those the game has in the table all the same

 private:
  enum class Part { Table, Pieces, Moment, Places, Things, Lamps, Done };
  void Next();
  void ReadTheTable();
  void ReadPieces();
  void ReadTheMoment();
  void ReadLampPlaces();
  void ReadThings();
  void ReadLamps();
  void ReadTheInsides();
  void LeaveTheLamps();
  bool ReadLampTable(uintptr_t from, size_t bytes);

  Part part_ = Part::Table;
  std::vector<uint32_t> pieces_;
  std::vector<uint8_t> table_;
  size_t at_ = 0;   // how far the part is
  std::optional<natives::Vec3> camera_;   // of the picture, by the game's axes; or the inside's middle
  float within_ = kLampsWithin;           // metres from there
  bool inside_ = false;                   // only its lamps are looked at
  uintptr_t places_at_ = 0, lamps_at_ = 0, things_at_ = 0;
  uint32_t places_ = 0, lamps_ = 0, things_ = 0, thing_size_ = 0, thing_mask_ = 0;
  std::vector<uint32_t> thing_states_;
  std::map<uint64_t, uint8_t> seen_;   // the inside's
  std::map<std::pair<uint32_t, uint32_t>, uint64_t> keys_;   // ... by the numbers of place and kind
  std::set<uint64_t> mixed_;           // ... of which some are on and some off
};

}  // namespace gta6d::place_state
