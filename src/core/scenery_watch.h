#pragma once

// What a film does to the world's own things, and when: a petrol pump that burst, the parts that flew off it, a bin that was
// knocked over. With the playhead before that moment each is to be as it was: at the start of every play, of a loop and of an
// export, and after stepping back. What broke before the playhead stays broken, as the film has it there. Frames of the film.
// Pure logic; nothing here touches the game (plugin/scenery.h does).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace gta6d {

// How far one of the world's things may shift (metres) or tilt (about that many radians) before it counts as moved, and how far
// one that was knocked away is brought back: farther off the game itself has put it elsewhere.
inline constexpr float kSceneryMoved = 0.15f;
inline constexpr float kSceneryTilted = 0.10f;
inline constexpr float kSceneryFarthest = 150.0f;

// A thing as the game has it now, by the game's own axes.
struct SceneryThing {
  uint32_t number = 0;     // its place in the game's store in the low 17 bits, and above them which of those that had the place
  bool broken = false;     // a part came off it, or it is such a part
  bool of_the_map = false;
  float at[3] = {};
  float axes[9] = {};      // its own right, forward and up
};

inline bool SceneryMoved(const SceneryThing& was, const SceneryThing& is) {
  float square = 0;
  for (int k = 0; k < 3; ++k) square += (is.at[k] - was.at[k]) * (is.at[k] - was.at[k]);
  if (!(square <= kSceneryFarthest * kSceneryFarthest)) return false;
  if (square > kSceneryMoved * kSceneryMoved) return true;
  for (int k = 0; k < 9; ++k) {
    if (std::fabs(is.axes[k] - was.axes[k]) > kSceneryTilted) return true;
  }
  return false;
}

// The turn of a thing by its axes, as the game's natives have it (order 2): x about its right, y about its forward, z the heading.
inline void TurnOfAxes(const float axes[9], float turn[3]) {
  turn[0] = std::asin(std::clamp(axes[5], -1.0f, 1.0f));
  turn[1] = std::atan2(-axes[2], axes[8]);
  turn[2] = std::atan2(-axes[3], axes[4]);
}

// Something the film does at a place: a blast, a shot that landed, a vehicle that goes up.
struct SceneryMark {
  double frame = 0;
  float at[3] = {};
};

class SceneryKeeper {
 public:
  static constexpr double kUnknown = 1e18;   // of a change: nobody saw when, or whose doing it was
  static constexpr double kUndone = 1e17;    // ... it was done by a film or a take that is no longer there
  static constexpr double kNearMark = 60.0;  // metres from a mark that what changed around then came of it
  static constexpr int kMostTries = 4;       // so often one thing is put right while the film stands: some will not stay whole

  struct Change {
    uint32_t number = 0;
    bool broken = false, moved = false, of_the_map = false;
    double at = kUnknown;      // the thing is as it was until this frame
    SceneryThing was, is;      // `was` only of one that was seen whole
    bool was_seen = false;
  };

  // One look at all the things there are. `now` is the film's frame, or a take's seconds with `take`. `follows`: the film or the
  // take was looked after ever since the last look, so what changed since is its doing.
  void Look(const std::vector<SceneryThing>& things, double now, bool take, bool follows, const std::vector<SceneryMark>& marks = {}) {
    ++look_;
    follows = follows && look_ > 1 && take == last_take_ && dated_;
    if (!follows || now > last_) {
      ++ran_;
      went_back_ = false;
    }
    if (follows && now < last_) went_back_ = true;
    for (const SceneryThing& thing : things) {
      const size_t place = thing.number & kPlace;
      if (place >= known_.size()) known_.resize(place + 1024);
      Known& known = known_[place];
      if (known.number != thing.number) {
        const bool again = known.changed;   // the place is on the list already
        known = Known{};
        known.number = thing.number;
        known.was = thing;
        known.seen = look_;
        if (thing.broken) {
          known.changed = known.broken = true;
          known.was_seen = false;
          Date(&known, thing, follows, now, take, marks);
          if (!again) changed_.push_back(static_cast<uint32_t>(place));
        } else if (again) {
          Unlist(place);
        }
        known.is = thing;
        continue;
      }
      known.seen = look_;
      const bool broke = thing.broken && !known.broken;
      const bool moved = !known.moved && thing.of_the_map && known.was_seen && !known.left && SceneryMoved(known.was, thing);
      if (broke || moved) {
        known.broken = known.broken || thing.broken;
        known.moved = known.moved || moved;
        if (!known.changed) {
          known.changed = true;
          Date(&known, thing, follows, now, take, marks);
          changed_.push_back(static_cast<uint32_t>(place));
        }
      }
      if (known.changed) known.is = thing;
    }
    // What is no longer there is forgotten: made again by the game it is whole.
    changed_.erase(std::remove_if(changed_.begin(), changed_.end(),
                                  [&](uint32_t place) {
                                    if (known_[place].seen == look_) return false;
                                    known_[place] = Known{};
                                    return true;
                                  }),
                   changed_.end());
    last_ = now;
    last_take_ = take;
    dated_ = true;
  }

  // The things that are not yet to be as they are now, with the film at `frame`; of a take that is still being recorded none.
  std::vector<Change> Due(double frame) const {
    std::vector<Change> due;
    for (const uint32_t place : changed_) {
      const Known& known = known_[place];
      if (known.take || !(frame < known.at) || (known.tried_in == ran_ && known.tries >= kMostTries)) continue;
      due.push_back(Told(known));
    }
    return due;
  }

  // It is as it was again, or gone; should it not be, the next look finds it changed anew.
  void PutRight(uint32_t number) {
    Known* known = Find(number);
    if (!known || !known->changed) return;
    known->tries = known->tried_in == ran_ ? known->tries + 1 : 1;
    known->tried_in = ran_;
    known->changed = known->broken = known->moved = false;
    if (!known->was_seen) {   // a part, or one whose whole state nobody saw: it is looked at anew
      *known = Known{};
    }
    Unlist(number & kPlace);
  }
  // It stays as it is now, for good: that is how it belongs.
  void Leave(uint32_t number) {
    Known* known = Find(number);
    if (!known || !known->changed) return;
    known->was = known->is;
    known->changed = known->moved = false;   // `broken` stays known
    known->left = true;
    Unlist(number & kPlace);
  }

  // A take begins: whatever is broken by then and not by the film's doing is how the person has the place.
  void TakeBegins() {
    for (const Change& change : All()) {
      if (change.at == kUnknown) Leave(change.number);
    }
  }
  // The take is in the film: its second 0 is the film's frame `start`. What it broke is what the film does from now on.
  void TakeAdded(double start, double frames_a_second) {
    for (const uint32_t place : changed_) {
      Known& known = known_[place];
      if (!known.take) continue;
      known.take = false;
      known.at = known.at == kUnknown ? kUndone : start + known.at * frames_a_second;
    }
    dated_ = false;
  }
  // The take is not kept: what it did is undone.
  void TakeLost() {
    for (const uint32_t place : changed_) {
      Known& known = known_[place];
      if (known.take) known.at = kUndone;
      known.take = false;
    }
    dated_ = false;
  }
  // Another film: nothing that was done belongs to it.
  void AnotherFilm() {
    for (const uint32_t place : changed_) {
      if (!known_[place].take && known_[place].at != kUnknown) known_[place].at = kUndone;
    }
    dated_ = false;
  }

  std::vector<Change> All() const {
    std::vector<Change> all;
    for (const uint32_t place : changed_) all.push_back(Told(known_[place]));
    return all;
  }
  void Clear() { *this = SceneryKeeper{}; }

 private:
  static constexpr uint32_t kPlace = (1u << 17) - 1;

  struct Known {
    uint32_t number = 0;
    uint64_t seen = 0;
    bool was_seen = true;    // whole
    bool broken = false, moved = false, changed = false, take = false, left = false;
    double at = kUnknown;
    int tries = 0;           // it was put right so often ...
    uint64_t tried_in = 0;   // ... since the film last went on
    SceneryThing was, is;
  };

  Known* Find(uint32_t number) {
    const size_t place = number & kPlace;
    return place < known_.size() && known_[place].number == number ? &known_[place] : nullptr;
  }
  static Change Told(const Known& known) {
    return {known.number, known.broken, known.moved, known.is.of_the_map, known.at, known.was, known.is, known.was_seen};
  }
  void Unlist(size_t place) { changed_.erase(std::remove(changed_.begin(), changed_.end(), static_cast<uint32_t>(place)), changed_.end()); }

  // When it changed: with the last thing the film did near it between the two looks, else right after the look before.
  void Date(Known* known, const SceneryThing& is, bool follows, double now, bool take, const std::vector<SceneryMark>& marks) const {
    known->take = take;
    known->at = kUnknown;
    if (!follows) return;
    // Where the film went back and stands since, the last of what it did later comes down: nothing it does at this frame. At its
    // very start it did nothing yet.
    const bool not_yet = !take && (went_back_ || !(now > 0));
    const double since = now < last_ ? now - kLooped : last_;
    double at = not_yet ? kUndone : std::min(last_ + kJustAfter, now);
    bool by_a_mark = false;
    for (const SceneryMark& mark : marks) {
      if (!(mark.frame > since && mark.frame <= now) || (by_a_mark && mark.frame <= at)) continue;
      double square = 0;
      for (int k = 0; k < 3; ++k) square += (mark.at[k] - is.at[k]) * (mark.at[k] - is.at[k]);
      if (square > kNearMark * kNearMark) continue;
      at = mark.frame;
      by_a_mark = true;
    }
    known->at = at;
  }

  static constexpr double kJustAfter = 0.01;
  static constexpr double kLooped = 30;   // frames a playing film may be past its start at the first look after a loop

  std::vector<Known> known_;        // by their place in the store
  std::vector<uint32_t> changed_;   // the places of those that changed
  uint64_t look_ = 0;
  double last_ = 0;
  uint64_t ran_ = 0;                // grows whenever the film goes on
  bool last_take_ = false, dated_ = false, went_back_ = false;
};

// Whether the world's own things around the camera have their bodies: seen, but not yet met by anything. After a jump to another
// place the game shows them after some seconds and gives them their bodies in steps, the last of them ten to thirty seconds later, or minutes with little memory free
// (measured 2026-12-28); a blast before that breaks nothing. It gives them to those within about 80 m of the camera.
class PlaceBodies {
 public:
  static constexpr float kReach = 50.0f;    // metres from the camera
  static constexpr int kFew = 8;            // with fewer things around nothing can be told
  static constexpr double kStill = 3.0;     // seconds without one more: with half of them there those are all that come
  static constexpr double kMost = 45.0;     // ... and with fewer that place never has them

  // `things` of the map's around the camera, `solid` of them with a body, at `now` in seconds.
  void Look(double now, int things, int solid) {
    const bool half = solid * 2 >= things;
    // One or two are always coming by, or going: no news.
    const bool more = things > things_ + things_ / 50 || solid > solid_ + solid_ / 50;
    if (more || things * 2 < things_ || (seen_ && !half)) {
      things_ = things;
      solid_ = solid;
      news_ = now;
    }
    // Once they are there they stay so while the camera goes through the place.
    here_ = things < kFew || (half && seen_) || now - news_ >= (half ? kStill : kMost);
    seen_ = here_ && half && things >= kFew;
  }
  bool here() const { return here_; }

 private:
  bool here_ = true, seen_ = false;   // seen: with enough things there to tell
  int things_ = 0, solid_ = 0;        // the most of them since the camera came here
  double news_ = 0;                   // when it was last more
};

// When fires and marks on the ground go: the film went back over something it did. Told each tick.
class SceneryRewind {
 public:
  // The marks between where the film is now and how far it had come, once it went back over any; nothing while it goes on.
  std::vector<SceneryMark> Step(uint64_t film, double frame, bool settled, const std::vector<SceneryMark>& marks) {
    std::vector<SceneryMark> undone;
    if (film != film_) {
      film_ = film;
      furthest_ = frame;
      return undone;
    }
    if (frame >= furthest_) {
      furthest_ = frame;
      return undone;
    }
    if (!settled) return undone;   // the playhead is being dragged
    for (const SceneryMark& mark : marks) {
      if (mark.frame > frame && mark.frame <= furthest_) undone.push_back(mark);
    }
    furthest_ = frame;
    return undone;
  }

 private:
  uint64_t film_ = 0;
  double furthest_ = -1;
};

}  // namespace gta6d
