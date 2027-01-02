#pragma once

// The world's own doors, gates, shutters and barriers in a film. The game keeps each with a number of its own and how far it is
// open: 0 shut, 1 wide open, below 0 to the other side for one that swings both ways. A recording keeps how those around it moved,
// and of one that somebody only passed how it stood: so a shutter goes up with the hands that lift it, and a door that stands open
// today is shut in a scene where it was. The film puts each where it was at that moment, and back as the person's game had it once
// the film is gone. Nothing here touches the game (plugin/world_doors.h does).

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/film.h"
#include "core/left_behind.h"
#include "core/walk_plan.h"

namespace gta6d {

inline constexpr float kDoorIsShut = 0.005f;      // as the game takes it
inline constexpr float kWorldDoorStep = 0.02f;    // a smaller move is none
inline constexpr float kDoorsSeenWithin = 60.0f;  // metres around the person and the picture
inline constexpr float kDoorPassedWithin = 3.0f;  // ... from somebody of the recording to a door they pass

// The game's number of a door as a film's text has it: 16 hex digits, for a number there keeps 53 bits only.
std::string DoorIdText(uint64_t id);
bool DoorIdOf(std::string_view text, uint64_t* id);

// One as the game has it at one look.
struct WorldDoorLook {
  uint64_t id = 0;
  int type = 0;      // the game's own: swings, slides, a barrier; for the log
  float at[3] = {};
  float open = 0;
  bool broken = false;   // off its joint, and no more moved by anybody
};

// One of a recording, seconds from its start.
struct RecordedDoor {
  struct Sample {
    double seconds = 0;
    float open = 0;
  };
  uint64_t id = 0;
  int type = 0;
  float at[3] = {};
  bool stood = false;            // it was only passed: one sample, of then
  bool broke = false;            // it broke off at its last sample
  std::vector<Sample> samples;   // where it moved, and how it stood before and after
};

// Somebody of a recording, who passes doors.
struct DoorPasser {
  float at[3] = {};
  bool lead = false;   // the person's character, or the other lead
};

// What a recorder sees of them.
class WorldDoorLog {
 public:
  static constexpr size_t kMostSeen = 4096, kMostSamples = 6000;
  static constexpr size_t kMostKept = 400;   // of a recording: those that moved first, then those a lead passed
  // Of all the game has there those to look at in this tick: near the person or the picture (null: not known), and, wherever it is,
  // every one that has moved already, for a gate shuts behind the car.
  std::vector<WorldDoorLook> ToLookAt(const std::vector<WorldDoorLook>& all, const float* person, const float* picture) const;
  // Each tick, `seconds` since the recording began, those near enough, and where the people of the recording are. With kMostSeen of
  // them those that did nothing and have not been near for longest make room.
  void Look(double seconds, const std::vector<WorldDoorLook>& doors, const std::vector<DoorPasser>& people);
  // Those that moved or were passed.
  std::vector<RecordedDoor> Kept() const;
  size_t seen() const { return seen_.size(); }
  // What the limits left out: whether doors came for which there was no room, how many that moved or were passed are not among Kept,
  // and of how many the movement ends before the recording does.
  struct LeftOut {
    bool came = false;
    size_t kept = 0, moves = 0;
  };
  LeftOut left_out() const;
  void Clear() { *this = WorldDoorLog{}; }

 private:
  struct Seen {
    RecordedDoor door;
    RecordedDoor::Sample last;
    bool moved = false;
    bool whole = false;  // it was seen unbroken
    bool full = false;   // it moved more often than kMostSamples have room for: from the last of them on it stands
    double passed = -1;
    float passed_open = 0;
    bool by_lead = false;
    bool kept() const { return moved || passed >= 0; }
  };
  void MakeRoom(double seconds);
  std::map<uint64_t, Seen> seen_;
  bool came_ = false;
};

// The doors of a recording in the film, frame 0 at the recording's start: whole frames, each where the door was then, from the
// first at which it moves to the last. One that rests in between has an entry for each of its movements, in their order: another take
// may have the door meanwhile. One that does not move at all has a single one, of one frame, and stood.
std::vector<WorldDoor> DoorsOfTake(const std::vector<RecordedDoor>& doors, int fps, int by);
// Those of an actor who has `rides`: what one did in a ride apart from what it did before and after it (WorldDoor::ride), each part
// with a key at the seam.
std::vector<WorldDoor> DoorsByRide(const std::vector<WorldDoor>& doors, const std::vector<Ride>& rides);

// Whether the shot has it: what the take of an actor brought goes with that actor, and what was done in a vehicle with that. Hidden,
// they are there yet.
bool HasDoor(const Shot& shot, const WorldDoor& door);

struct DoorWanted {
  uint64_t id = 0;
  float at[3] = {};
  float open = 0;
  bool breaks = false;    // it breaks off somewhere in the shot
  bool off = false;       // it has broken off by then: it is broken, and not held where it was
  float push[3] = {};     // ... by what drove through it so fast, in metres a second; nothing where that is not known
};
// The doors that break in a shot, and when: those of a recording that kept it (WorldDoor::broke), and in one of before those that a
// vehicle drove off their joints. Such a door swings away from the vehicle and is gone from one look to the next, while it still swung:
// whatever is shut by hand or by its own weight comes to rest, and what a script puts elsewhere is there at once. With it break the
// doors beside it that the vehicle goes through right after and that only stood in the recording.
struct DoorBreak {
  uint64_t id = 0;
  double frame = 0;
  float push[3] = {};
  int vehicle = 0;   // Item::id of the vehicle that drove through it; 0 when none
};
std::vector<DoorBreak> DoorBreaks(const Shot& shot, int fps);
// How the film has its doors at a frame, each once, in the order of their numbers. Of several takes with the same door one in which it
// moves counts before one in which it was only passed; of those the one that is under way there, else the last before, else the first
// to come.
std::vector<DoorWanted> DoorsWanted(const Shot& shot, double frame, int fps = 60);
// A time, in frames of the scene, in which a script of the game had a door out of the way and something else stood in the doorway: the
// player saw it shut, and so it is in the film.
struct DoorAside {
  uint64_t id = 0;
  int from = 0, until = 0;
};
// The same of the shot a film stands in, tick after tick: which entries each door has is worked out once, and anew when the film is
// another, stands in another shot or was changed.
class FilmsDoors {
 public:
  // Until the next call.
  const std::vector<DoorWanted>& Wanted(const Document& doc, double frame);
  const std::vector<DoorBreak>& breaks() const { return breaks_; }
  uint64_t made() const { return made_; }   // how often it was worked out (for tests)

 private:
  std::vector<size_t> by_door_;   // places in Shot::doors: an edit may have moved the entries themselves
  std::vector<DoorAside> aside_;
  std::vector<DoorBreak> breaks_;
  std::vector<DoorWanted> wanted_;
  double frame_ = 0;
  uint64_t serial_ = 0, revision_ = 0, made_ = 0;
  int shot_ = -1;
};

// The walks of the actor `by` were `was` and are `now` (core/take_marks.h). What belongs to a ride stays, here and in the two below:
// the vehicle drives on as it did.
void CarryDoors(std::vector<WorldDoor>* doors, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps);
// A take was put on the track of `actor`, which was `before`, by PlaceTake: `taken`, its doors, come with it, their frames counted
// from its first.
void PlaceDoors(std::vector<WorldDoor>* doors, const Item& before, const Walk& take, const std::vector<WorldDoor>& taken, int fps, const GaitTable& gaits,
                const WalkRestart* restart = nullptr);
void ShiftDoors(std::vector<WorldDoor>* doors, int by, int frames);
// The drives of `vehicle` were `was` and are `now`: what doors did in a ride there goes along with its recorded drive, or away with it.
void CarryRideDoors(std::vector<WorldDoor>* doors, int vehicle, const std::vector<Drive>& was, const std::vector<Drive>& now);
// Those as a part of the film's undo step `gesture`, before the walks or the drives are changed; nothing when there is nothing to
// change.
void CarryDoors(Document* doc, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, const char* label, const char* gesture);
void ShiftDoors(Document* doc, int by, int frames, const char* label, const char* gesture);
void CarryRideDoors(Document* doc, int vehicle, const std::vector<Drive>& was, const std::vector<Drive>& now, const char* label, const char* gesture);
// The shot is cut to begin at `first` and to end before `end`: a door is left as it was there by what was before.
void TrimDoors(Shot* shot, int first, int end);

// What the game's record of one says of how it is, and of who may move and lock it (plugin/world_doors.h has where it stands). What it
// is now comes of what is said in several places, one over the other: which of the bits one says something of, and what.
struct WorldDoorRecord {
  struct Said {
    uint32_t which = 0, what = 0;
  };
  uint32_t is = 0;
  Said scripts;            // what scripts said, among them we,
  Said over[3];            // and the places over that, the highest last, which the game wipes as a script says something
  uint32_t script = 0;     // the first that did
  uint16_t open = 0;
  uint8_t use = 0;         // 0: another door may have the record. Bit 0: its object is there; bit 1: a script has told it something
  bool object = false;
};

// One as the game has it now.
struct WorldDoorNow {
  bool there = false;       // the game has it, and its object
  bool kept = false;        // it has it still, its object or not: what it is told then counts when the object comes
  bool locked = false;
  bool held = false;        // something holds it just now: nobody moves it until that lets go
  bool broken = false;      // nor ever
  bool off = false;         // ... for it is off its joint
  bool told = false;        // a script has told it something: one word more takes no place of the game's (DoorRoom)
  float open = 0;
  // What scripts have said of its lock, and the number of the one that said it: 0 for none.
  bool script_says = false, script_locks = false;
  uint32_t script = 0;
  bool over_says = false, over_locks = false;   // the same over that: gone once a script says something of the lock
};
WorldDoorNow NowOf(const WorldDoorRecord& record);

// The game's doors are read once in a tick for all who ask, and once more after one of them was told something.
template <typename Doors>
class DoorsReadLast {
 public:
  // What was read last while that holds, else what `read` fills in now, which says whether it could. Null when it could not: for
  // whoever asks next it is tried again. Good until the next call.
  template <typename Read>
  const Doors* Get(uint64_t tick, const Read& read) {
    if (tick_ != tick) {
      tick_ = kNever;
      if (!read(&doors_)) return nullptr;
      tick_ = tick;
    }
    return &doors_;
  }
  void Told() { tick_ = kNever; }

 private:
  static constexpr uint64_t kNever = ~uint64_t{0};
  Doors doors_;
  uint64_t tick_ = kNever;
};

// What the game has room for. A door that a script tells something keeps its record and a place among what scripts have until that
// script ends, which ours does with the session; with no record or no place left for one that comes the game ends itself.
struct DoorRoom {
  static constexpr int kLeftForTheGame = 200;
  int records = 0;   // that another door may have
  int places = 0;
  // Each record, or none in its slot (`use` 0). One that was told something and has its object yet will be missing once that goes: it
  // is taken off already, or each tick would count anew as if none had been told.
  void Count(uint8_t use) { records += use == 0 ? 1 : (use & 3) == 3 ? -1 : 0; }
  // Whether one more is told something; `told`: a script has before.
  bool Take(bool told);
};

// How the film has one of the world's doors, and gives it back.
class HeldWorldDoor {
 public:
  static constexpr int kRefusedTellEvery = 30;   // ticks
  enum class Lock { Leave, NobodySays, Unsaid, Says };
  struct Tell {
    bool unlock = false;   // first
    bool open = false;     // then the game is told how far
    float to = 0;
    Lock lock = Lock::Leave;   // then no script says anything of the door any more, or only nothing of its lock, or that it is locked
    bool any() const { return unlock || open || lock != Lock::Leave; }
  };
  // Each tick, with where the film has it. One that is so by itself is not touched; from the first touch on it is told in every
  // tick, for a world that runs shuts a shutter by itself. `may` is asked before the first touch alone, which takes room of the game's.
  Tell Film(float wanted, const WorldDoorNow& now, const std::function<bool()>& may);
  // The film is done with it: as it was before the first touch, open so far and then locked. Told twice it does nothing. Something may
  // hold it just now: it stays touched and is told nothing, to be asked for once more. A broken one only has its lock back.
  Tell Back(const WorldDoorNow& now);
  // Right after that, looked at again: whether it is to be locked, for the lock was said where our word wiped it.
  bool LockAgain(const WorldDoorNow& now) const { return lock_again_ && now.kept && !now.locked && !now.over_says; }
  bool touched() const { return touched_; }
  const WorldDoorNow& before() const { return before_; }
  // As the next plugin has to know it, and one that a plugin before this one touched (core/left_behind.h).
  LeftDoor Leave(uint64_t id) const;
  static HeldWorldDoor Left(const LeftDoor& door);

 private:
  void Unlocks(const WorldDoorNow& now);

  bool touched_ = false, unlocked_ = false, lock_again_ = false;
  bool wiped_ = false;   // our word took a lock away that was said over it
  int refused_ = 0;
  WorldDoorNow before_;  // at the first touch; what the scripts said of its lock, before our last word that it is open
};

// When those that something held as they were to be given back are asked for once more, for some seconds: whoever walks through a
// door lets go of it.
class DoorsAskedAgain {
 public:
  static constexpr double kFor = 10, kEvery = 0.2;   // seconds
  void Begin(double now);
  void Stop() { until_ = -1; }
  bool on() const { return until_ >= 0; }
  // Whether it is time to; the last time it is off with that.
  bool Due(double now);

 private:
  double until_ = -1, next_ = 0;
};

// A number of the game's with 16 bits.
float HalfFloat(uint16_t bits);

}  // namespace gta6d
