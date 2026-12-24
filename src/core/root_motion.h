#pragma once

// Where a cue takes an actor: the travel and the turn of its clip's root.
//
// A cue's clip moves the whole body as it goes (a stumble a metre forward, a turn about), but the
// game plays a cue on an AI soldier in place: his steps go nowhere and he never turns (measured live
// 2026-12-08 in the Prologue: through Explosion_From_R090_01, 90 degrees and 0.3 m, his heading and
// position did not change by a thousandth). Nothing in the engine carries a clip's root to an AI. The clip itself
// has it: its trajectory, the
// first rotation channel and the first vector channel of its data. So the director reads it and
// moves the actor along it, from the moment of the cue the film is at: a scrubbed timeline puts him
// where the cue would have taken him by then.
//
// Space: the clip's own, of a soldier who stands at its start with +z ahead of him, +x to his left
// and +y up (a blast from the front pushes him to -z; the turns are about +y, positive to his left).
// A soldier at heading h (core/cast.h) is turned by h + pi from that space into the world's.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/film.h"

namespace gta6d {

// One key of a clip's trajectory: the frame of the clip it stands for, its rotation (x y z w) and
// its position, in the clip's own space.
struct TrajectoryKey {
  float frame = 0;
  float rotation[4] = {0, 0, 0, 1};
  float position[3] = {0, 0, 0};
};

struct Trajectory {
  float rate = 60;   // the clip's frames a second
  std::vector<TrajectoryKey> keys;   // in the order of their frames
};

// Whether a trajectory moves him along the ground only, turning about the up axis: one that climbs
// or tilts by more than a little (a vignette's, which puts its root on a seat or a crate) is not
// carried to the actor.
bool Grounded(const Trajectory& trajectory);

// How far a cue has taken him from where he stood at its start, in that start's own terms.
struct Travel {
  float side = 0;    // metres to his left
  float ahead = 0;   // metres ahead
  float turn = 0;    // radians, positive to his left (as core/cast.h counts a heading)
};
// `b` after `a`: b counted from where a left him.
Travel Then(const Travel& a, const Travel& b);
// The travel that takes him back to where `travel` began, counted from where it left him:
// Then(t, Undone(t)) goes nowhere.
Travel Undone(const Travel& travel);
// After `seconds` of the clip, from its first key; held at its last key after it.
Travel TravelAt(const Trajectory& trajectory, double seconds);

// A cue as the travel goes: its trajectory, and its clock (core/performance.h CueClock).
struct CueTravel {
  Trajectory trajectory;
  int length = 0;      // 60ths of a second it plays once through
  bool loops = false;  // it starts over (each time from where the last left him)
};
// After `seconds` of the cue: a cue that loops travels on through each round, one that plays once
// stays where it ended.
Travel TravelInto(const CueTravel& cue, double seconds);
// From `from` seconds of the cue to `to`, counted from where he stood at `from`; backward when `to`
// comes first.
Travel TravelBetween(const CueTravel& cue, double from, double to);
// Whether the cue takes him anywhere at all: a centimetre or half a degree, at any moment.
bool Moves(const CueTravel& cue);
bool KeepFallHeight(Trajectory* trajectory);
float FallHeight(const CueTravel* cue, const Clip& clip, double time, int fps);

// What the director keeps of each cue's travel, by the cue's name: one that moves, and one that goes
// nowhere, for good; a reading that failed (a clip not among the level's clips at that reading, or not
// in memory then) is asked again once the level or its clips were read anew (`era`: a count that goes
// up with every such reading). Not on a clock: asking for a clip that is not found starts a reading of
// the clips (stage ClipOfPath). Regression, 2026-12-09: every failure was kept as "goes nowhere", and a
// clip found later played in place for the plugin's life.
class TravelKeeper {
 public:
  enum class Read {
    Moves,     // read, and it takes him somewhere (`out` filled)
    Nowhere,   // read, and it does not
    Failed,    // not read this time
    NotYet,    // not to be read yet (the level not read): nothing kept, asked again at the next call
  };
  using Reader = std::function<Read(CueTravel* out)>;
  // The cue's travel; nullptr for one that goes nowhere or is not known (yet). `era` is asked only for a
  // cue with no answer kept (it is called many times a frame).
  const CueTravel* Of(const std::string& cue, const std::function<uint64_t()>& era, const Reader& read);

 private:
  struct Known {
    std::unique_ptr<CueTravel> travel;
    bool kept = false;   // an answer, kept for good
    uint64_t failed_in = 0;
  };
  std::map<std::string, Known> known_;
};

// Where an actor stands: his feet and his heading (radians, core/cast.h).
struct Placement {
  float position[3] = {0, 0, 0};
  float heading = 0;
};
// From `from` by `travel`; the height stays (the floor under him is the game's to say).
Placement Moved(const Placement& from, const Travel& travel);
// Where he stood if `travel` brought him to `to`: Moved(Before(to, t), t) is `to`.
Placement Before(const Placement& to, const Travel& travel);

// How far his clips have taken an actor by the film's `time` (frames at `fps`): every clip before
// the time to its end (a clip cut short ends its cue there), and the one the time is inside of to
// that moment. Clips in the order of their starts (core/performance.h PlaceClip). `travel_of`
// gives a clip's cue by its label, nullptr for one that goes nowhere.
using TravelOf = std::function<const CueTravel*(const std::string& cue)>;
Travel TravelAlong(const std::vector<Clip>& clips, double time, int fps, const TravelOf& travel_of);
// Where that leaves an actor whose mark is `mark`.
Placement PlacementAt(const std::vector<Clip>& clips, double time, int fps, const Placement& mark,
                      const TravelOf& travel_of);

}  // namespace gta6d
