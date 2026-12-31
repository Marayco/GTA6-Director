#pragma once

// How the game had the insides of buildings while a film was recorded. A mission or a robbery switches whole groups of map pieces
// on and off (the money and the open door of a vault are such a group), and has an inside stand with another set of its furniture;
// played back later the film stands in whatever is switched by then. So a recording keeps which groups were on, what changed
// meanwhile, and which inside the camera and the leads were in and how, and which of its lamps were off. Of that the lamps and the
// furniture can be as recorded in the film (core/film_rooms.h); the rest is only kept and said.
// Nothing here touches the game (plugin/place_state.h does).
//
// The game's table of the groups, of Xbox Series 1.0.2.1: a power of two of blocks of 0x210 bytes with room for 16 groups each. A
// block begins with a byte for each of them: the low 7 bits of its key, or the top bit where none is. After those come the 16,
// 0x20 bytes each: from the block's start +0x10 its key, 8 bytes, +0x1C how many pieces it holds, +0x20 where their numbers are,
// 4 bytes each, +0x28 how it is: 3 off, 0 on, 1 on until another takes its place, 2 loaded and hidden. One that is not in the table is off.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/film.h"
#include "core/json.h"
#include "core/walk_plan.h"

namespace gta6d {

inline constexpr uint8_t kGroupOff = 3, kGroupHidden = 2;
struct MapGroup {
  uint64_t key = 0;
  uint8_t state = kGroupOff;
  bool on() const { return key != 0 && state != kGroupOff; }
  // To be seen. When a mission is about to swap one group for another it loads the new one first and keeps it hidden, state 2, for
  // up to 47 seconds, while the old one is still there, state 1; then the old one is 3 and the new one 0 (every swap in the testers'
  // recordings, 2026-12-31: a bank's broken entrance stood in its whole one, and a vault's open door in its shut one).
  bool shown() const { return on() && state != kGroupHidden; }
};

inline constexpr uint32_t kMostGroupBlocks = 1024;
inline constexpr size_t kGroupsInABlock = 16, kGroupBlockBytes = 0x210;
// Whether the game can have so many blocks of them.
bool CanBeGroupBlocks(uint32_t blocks);
// The groups as the game's table has them, one for each place in it: without a key where none is. False, and nothing, for a table
// that cannot be.
bool MapGroupsOf(const uint8_t* table, uint32_t blocks, std::vector<MapGroup>* places);
// Where the game has the pieces of the group at a place of the table, and how many.
struct GroupPieces {
  uint64_t at = 0;
  uint32_t count = 0;
};
GroupPieces PiecesOfGroup(const uint8_t* table, size_t place);
// What is another between two looks, by key: how it is now. Between two tables of one size only what lies elsewhere is compared.
std::vector<MapGroup> GroupChanges(const std::vector<MapGroup>& was, const std::vector<MapGroup>& now);

// An inside of a building as it stood.
struct InsideSeen {
  uint64_t name = 0;            // its name's hash; 0: in none
  float middle[3] = {};
  float reach = 0;              // metres round its middle: a sphere, which goes out into the street and into its neighbours
  float asked_at[3] = {};       // where somebody was as the game said that this one is there
  int piece = -1;               // of the map, the one that brings it; -1: not known
  int state = 0;                // how much of it was there: 4 all
  bool off = false;             // switched off, or refused by the game
  std::vector<uint32_t> sets;   // the hashes of its sets of furniture that were on, in their order
  bool furniture_read = false;  // they are all of them; else nobody knows, or the game has not built it and put its own among them yet
};
// The same one, and with the same furniture. How much of it is there is the PC's affair.
bool SameInside(const InsideSeen& a, const InsideSeen& b);
bool StandsAlike(const InsideSeen& a, const InsideSeen& b);
// "furniture 0x1a2b3c4d 0x5e6f7081", or "no furniture of its own".
std::string FurnitureText(const std::vector<uint32_t>& sets);

// The lamps of one kind in one place, by the hashes of their names (core/lamp_state.h). Kept as a group is: on, or kGroupOff.
inline constexpr uint64_t LampKey(uint32_t place, uint32_t kind) { return static_cast<uint64_t>(place) << 32 | kind; }

// What a recording keeps of it, seconds from its start.
struct PlaceRecord {
  struct Change {
    double seconds = 0;
    MapGroup now;
  };
  struct Inside {
    double seconds = 0;   // from here on, until the next of the same one
    std::string who;      // "camera", "Lucia", "Jason", or "person" for anybody else who was played
    InsideSeen inside;
  };
  struct TimecyclePoint {
    double seconds = 0;
    uint32_t hash = 0;      // 0 = none/cleared
    float strength = 1.0f;
  };
  struct LampPresetPoint {
    double seconds = 0;
    uint32_t target = 0;    // subkind hash
    uint32_t preset = 0;    // 0 = restored/TOD
  };
  double seconds = 0;           // how long it is
  std::vector<MapGroup> on;     // the groups that were on as it began, by their keys
  std::vector<Change> changes;
  std::vector<Inside> insides;
  std::vector<Change> lamps;    // of the insides somebody was in, LampKey each: as they were first seen, and each change
  std::vector<TimecyclePoint> timecycles;
  std::vector<LampPresetPoint> lamp_presets;
  size_t unread = 0;            // insides its file has besides that could not be read; not written
};
// What it has from second `from` up to `to`, on a clock that begins there: with what was switched before that as it begins. None of
// none. And the same up to its end.
std::shared_ptr<const PlaceRecord> PartOf(const std::shared_ptr<const PlaceRecord>& record, double from, double to);
std::shared_ptr<const PlaceRecord> BegunLater(const std::shared_ptr<const PlaceRecord>& record, double seconds);

// What a recorder sees of it.
class PlaceLog {
 public:
  static constexpr size_t kMostChanges = 2000, kMostInsides = 500, kMostLamps = 2000;
  static constexpr size_t kMostTimecycles = 2000, kMostLampPresets = 2000;
  // A look at the groups, and at the inside somebody is in: `seconds` on the recorder's clock.
  void Groups(double seconds, std::vector<MapGroup> places);
  void Inside(double seconds, const std::string& who, const InsideSeen& inside);
  void Lamps(double seconds, const std::vector<MapGroup>& lamps);
  void Timecycle(double seconds, uint32_t hash, float strength);
  void LampPresets(double seconds, const std::vector<std::pair<uint32_t, uint32_t>>& active);
  // What it was until `seconds`.
  PlaceRecord Kept(double seconds) const;
  bool saw_groups() const { return looked_; }
  size_t left_out() const { return left_out_; }   // changes there was no room for
  void Clear() { *this = PlaceLog(); }

 private:
  bool looked_ = false;
  std::vector<MapGroup> first_, last_;   // the looks; no last while there was but one
  std::map<std::string, InsideSeen> in_;
  std::map<uint64_t, uint8_t> lamps_;
  bool tc_seen_ = false;
  uint32_t tc_hash_ = 0;
  float tc_strength_ = 1.0f;
  bool lamp_presets_seen_ = false;
  double lamp_presets_first_ = 0;
  std::map<uint32_t, uint32_t> lamp_presets_;
  PlaceRecord kept_;
  size_t left_out_ = 0;
};

// --- in the film (WorldPlace) -----------------------------------------------------------------------------------------------------------

// Whether the shot has it, by the rule of the sky it was recorded with (core/recorded_sky.h HasSky).
bool HasPlace(const Shot& shot, const WorldPlace& place);
// Those the shot has.
std::vector<WorldPlace> PlacesOf(const Shot& shot);
// The same for a picture of it. Where something drives through doors (core/world_doors.h DoorBreaks), the game has the whole front stand
// round it until its scene cuts, up to a second later, and puts the wreck of it there in that cut. What it switched of the map so soon
// after is switched as the doors break.
inline constexpr double kFrontStands = 1.0, kFrontGoes = 0.0;   // seconds after the doors
struct DoorBreak;
std::vector<WorldPlace> PlacesAsTheyBreak(std::vector<WorldPlace> places, const std::vector<DoorBreak>& doors, int fps);
// Whether somebody of these recordings was in an inside that reaches as far as this place, and where they were in it. It reaches out
// into the street too.
bool InsideRecordedAt(const std::vector<WorldPlace>& places, const float place[3], float was_at[3]);
// Whether the two have a frame of the scene in common.
bool PlacesMeet(const WorldPlace& a, const WorldPlace& b, int fps);
// Takes out those that are over and puts `its` in, if it has anything. False when nothing changed.
bool PutPlace(std::vector<WorldPlace>* places, const WorldPlace& its, const std::function<bool(const WorldPlace&)>& over);

// That of a take on an actor's track (WorldPlace::take) begins and ends with it, and goes along with it, as its sky does: moved by
// hand, by frames, and as another take is put on the track, `kept` with it, which may be none and may run on after the take. Where
// the film is cut it is cut too.
void CarryPlaces(Document* doc, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, const char* label, const char* gesture);
void ShiftPlaces(Document* doc, int by, int frames, const char* label, const char* gesture);
void AddPlaceOfTake(Document* doc, int actor, Walk take, int start, std::shared_ptr<const PlaceRecord> kept, const GaitTable& gaits,
                    const WalkRestart& restart, const char* label, const char* gesture);
void TrimPlaces(Shot* shot, int first, int end, int fps);

// In the film's file. What is broken of it is not read, and a film without it is as it was.
json::Value PlaceValue(const Shot& shot, const WorldPlace& place);
bool ReadPlace(const json::Value& value, const Shot& shot, WorldPlace* place);

// --- against the game as it is now -----------------------------------------------------------------------------------------------------

// The groups that were on at some time in the recordings and are off now, and those that were never on in them and are now.
struct GroupsApart {
  std::vector<uint64_t> off_now, on_now;
};
// One recording after the other: each has thousands of them, and a film may have many recordings.
class GroupsCompared {
 public:
  explicit GroupsCompared(const std::vector<MapGroup>& now);
  void Add(const PlaceRecord& recorded);
  GroupsApart Apart() const;

 private:
  std::vector<uint64_t> here_, off_now_;   // by their keys
  std::vector<char> was_on_;               // of each in here_
};
// All of them at once.
GroupsApart GroupsApartFrom(const std::vector<WorldPlace>& places, const std::vector<MapGroup>& now);
// The map's pieces the insides in the recordings came with, each once.
std::vector<uint32_t> PiecesIn(const std::vector<WorldPlace>& places);
// For the log: how many of either, how many of them hold such a piece (`holders`, in order), and the first 40, those before the
// others: "-" for off now, "+" for on now, and "*" behind one that holds a piece.
std::string GroupsApartText(const GroupsApart& apart, const std::vector<uint64_t>& holders);

// How the recordings have the inside at a place against how it stands now (`here`; without a name: there is none). An inside they
// were in near it that is not the one here is looked at where they were in it, by `stands`, which asks the game, for a few at most:
// it is told only when it is gone from there, or stands otherwise. Nothing where all is as it was, or none of them was near.
std::string AsRecordedText(const std::vector<WorldPlace>& places, const float place[3], const InsideSeen& here,
                           const std::function<InsideSeen(const float place[3])>& stands);

}  // namespace gta6d
