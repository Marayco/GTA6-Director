#pragma once

// The world's own doors, gates, shutters and barriers in a film. The game keeps each with a number of its own and how far it is
// open: 0 shut, 1 wide open, below 0 to the other side for one that swings both ways. A recording keeps how those around it moved,
// and of one that somebody only passed how it stood: so a shutter goes up with the hands that lift it, and a door that stands open
// today is shut in a scene where it was. The film puts each where it was at that moment, and back as the person's game had it once
// the film is gone. Nothing here touches the game (plugin/world_doors.h does).

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/film.h"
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
  std::vector<Sample> samples;   // where it moved, and how it stood before and after
};

// What a recorder sees of them.
class WorldDoorLog {
 public:
  static constexpr size_t kMostSeen = 4096, kMostSamples = 6000;
  static constexpr size_t kMostKept = 400;   // of a recording: those that moved first
  // Each tick, `seconds` since the recording began, those near enough, and where the people of the recording are.
  void Look(double seconds, const std::vector<WorldDoorLook>& doors, const std::vector<std::array<float, 3>>& people);
  // Those that moved or were passed.
  std::vector<RecordedDoor> Kept() const;
  size_t seen() const { return seen_.size(); }
  void Clear() { seen_.clear(); }

 private:
  struct Seen {
    RecordedDoor door;
    RecordedDoor::Sample last;
    bool moved = false;
    double passed = -1;
    float passed_open = 0;
  };
  std::map<uint64_t, Seen> seen_;
};

// The doors of a recording in the film, frame 0 at the recording's start: whole frames, each where the door was then.
std::vector<WorldDoor> DoorsOfTake(const std::vector<RecordedDoor>& doors, int fps, int by);

// Whether the shot has it: what the take of an actor brought goes with that actor. Hidden, the actor is there yet.
bool HasDoor(const Shot& shot, const WorldDoor& door);

struct DoorWanted {
  uint64_t id = 0;
  float at[3] = {};
  float open = 0;
};
// How the film has its doors at a frame, each once. Of several takes with the same door one in which it moves counts before one in
// which it was only passed; of those the one that is under way there, else the last before, else the first to come.
std::vector<DoorWanted> DoorsWanted(const Shot& shot, double frame);

// The walks of the actor `by` were `was` and are `now` (core/take_marks.h).
void CarryDoors(std::vector<WorldDoor>* doors, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps);
// A take was put on the track of `actor`, which was `before`, by PlaceTake: `taken`, its doors, come with it, their frames counted
// from its first.
void PlaceDoors(std::vector<WorldDoor>* doors, const Item& before, const Walk& take, const std::vector<WorldDoor>& taken, int fps, const GaitTable& gaits,
                const WalkRestart* restart = nullptr);
void ShiftDoors(std::vector<WorldDoor>* doors, int by, int frames);
// Those two as a part of the film's undo step `gesture`, before the walks are changed; nothing when there is nothing to change.
void CarryDoors(Document* doc, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, const char* label, const char* gesture);
void ShiftDoors(Document* doc, int by, int frames, const char* label, const char* gesture);
// The shot is cut to begin at `first` and to end before `end`: a door is left as it was there by what was before.
void TrimDoors(Shot* shot, int first, int end);

// One as the game has it now.
struct WorldDoorNow {
  bool there = false;       // the game has it, and its object
  bool kept = false;        // it has it still, its object or not: what it is told then counts when the object comes
  bool locked = false;
  bool refuses = false;     // it is broken, or something holds it just now
  float open = 0;
  // What scripts have said of its lock, and the number of the one that said it: 0 for none.
  bool script_says = false, script_locks = false;
  uint32_t script = 0;
};

// How the film has one of the world's doors, and gives it back.
class HeldWorldDoor {
 public:
  static constexpr int kRefusedTellEvery = 30;   // ticks
  enum class Lock { Leave, Open, NobodySays, Unsaid, Says, SaysOpen };
  struct Tell {
    bool open = false;   // the game is told how far
    float to = 0;
    // Before that: Open. After it: no script says anything of the door any more, or only nothing of its lock, or that it is locked,
    // or that it is not.
    Lock lock = Lock::Leave;
    bool any() const { return open || lock != Lock::Leave; }
  };
  // Each tick, with where the film has it. One that is so by itself is not touched; from the first touch on it is told in every
  // tick, for a world that runs shuts a shutter by itself. `may`: a first touch takes a place of the game's.
  Tell Film(float wanted, const WorldDoorNow& now, bool may);
  // The film is done with it: as it was before the first touch. Told twice it does nothing.
  Tell Back(const WorldDoorNow& now);
  // Right after that, looked at again: whether it is to be locked, for the lock was said elsewhere and is gone.
  bool LockAgain(const WorldDoorNow& now) const { return ours_was_locked_ && now.kept && !now.locked; }
  bool touched() const { return touched_; }
  const WorldDoorNow& before() const { return before_; }
  bool unlocked() const { return unlocked_; }
  // One a plugin before this one touched (core/left_behind.h).
  static HeldWorldDoor Left(const WorldDoorNow& before, bool unlocked);

 private:
  bool touched_ = false, unlocked_ = false, ours_was_locked_ = false;
  int refused_ = 0;
  WorldDoorNow before_;
};

// A number of the game's with 16 bits.
float HalfFloat(uint16_t bits);

}  // namespace gta6d
