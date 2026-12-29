#pragma once

// What a film does to the world's own things, and when: a petrol pump that burst, the parts that flew off it, a bin that was
// knocked over, a lamp post that fell in its joints. With the playhead before that moment each is to be as it was: at the start of
// every play, of a loop and of an export, and after stepping back. What broke before the playhead stays broken, as the film has it
// there. Frames of the film.
// Pure logic; nothing here touches the game (plugin/scenery.h does).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace gta6d {

// How far one of the world's things may shift (metres) or tilt (about that many radians) before it counts as moved, and how far
// one that was knocked away is brought back: farther off the game itself has put it elsewhere.
inline constexpr float kSceneryMoved = 0.15f;
inline constexpr float kSceneryTilted = 0.10f;
inline constexpr float kSceneryFarthest = 150.0f;

// How the parts of one stand that hang together by joints, as those of a lamp post or a traffic light do: a car that knocks it over
// turns some of them off their place, and the thing itself neither breaks nor moves.
struct SceneryJoints {
  bool read = false;       // in this look, and they made sense
  bool bent = false;       // a part is turned or shifted off the place it is made to have
  int gone = 0;            // parts that are not there: a post that stands has some of those too
  int parts = 0;           // how many it has with those: none where it has no joints, or the game has not made them yet
  uint32_t made = 0;       // the game's frame they were made for, 0 where that is not known
};

inline constexpr uint32_t kMostJointParts = 512;
inline constexpr float kJointReach = 15.0f;   // metres from a thing's own place to the farthest of its joints

// By the game's 12 numbers for each part: three rows of its turn, each with the shift along that axis in metres at its end. In its
// place it is neither turned nor shifted; of one that is not there the turn is all zeros. One that leans a little about a joint high
// up is shifted by that alone: only what is more counts. Where one is no turn at all, or none of them is there, nothing is known.
inline SceneryJoints JointsOf(const float* parts, uint32_t count) {
  if (count > kMostJointParts || (count != 0 && !parts)) return {};
  SceneryJoints joints;
  joints.parts = static_cast<int>(count);
  for (uint32_t i = 0; i < count; ++i) {
    const float* part = parts + i * 12;
    float size = 0, turned = 0;
    for (int k = 0; k < 12; ++k) {
      if (k % 4 == 3) continue;
      size += std::fabs(part[k]);
      turned = std::max(turned, std::fabs(part[k] - (k % 5 == 0 ? 1.0f : 0.0f)));
    }
    if (size < 0.5f) {
      ++joints.gone;
      continue;
    }
    // The nine numbers of a turn add up to 3 at the least and 5.2 at the most.
    const float shifted = std::hypot(part[3], part[7], part[11]);
    if (!(size > 2.7f && size < 5.5f && shifted < kSceneryFarthest)) return {};
    joints.bent = joints.bent || turned > kSceneryTilted || shifted > kSceneryMoved + turned * kJointReach;
  }
  joints.read = count == 0 || joints.gone < static_cast<int>(count);
  return joints.read ? joints : SceneryJoints{};
}

// The joints of one thing for a look: `count` parts, made for the game's frame `made`. `known` is the frame they were made for as the
// keeper last took them in (SceneryKeeper::JointsMade): made for no other since, they tell it nothing new, and are not read:
// it has parts then and is not `read`. Else `read` copies them out and says where they are, null where they cannot be.
template <typename Read>
SceneryJoints JointsNow(uint32_t count, uint32_t made, uint32_t known, Read read) {
  if (count > kMostJointParts) return {};
  SceneryJoints joints;
  if (count == 0) joints = JointsOf(nullptr, 0);
  else if (made != 0 && made == known) joints.parts = static_cast<int>(count);
  else if (const float* parts = read()) joints = JointsOf(parts, count);
  joints.made = made;
  return joints;
}

// A thing as the game has it now, by the game's own axes.
struct SceneryThing {
  uint32_t number = 0;     // its place in the game's store in the low 17 bits, and above them which of those that had the place
  bool broken = false;     // a part came off it, or it is such a part
  bool of_the_map = false;
  float at[3] = {};
  float axes[9] = {};      // its own right, forward and up
  bool body = false;       // it is more than seen: things run into it
  bool rests = false;      // none of what moves its parts by itself
  bool door = false;       // the game has it among its doors (core/world_doors.h)
  SceneryJoints joints;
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

// Something the film does at a place: a blast, a shot that landed, a vehicle that goes up. `burns`: it can leave fire and a mark on
// the ground, as no bullet does.
struct SceneryMark {
  double frame = 0;
  float at[3] = {};
  bool burns = false;
};

inline float SceneryAway(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

class SceneryKeeper {
 public:
  static constexpr double kUnknown = 1e18;   // of a change: nobody saw when, or whose doing it was
  static constexpr double kUndone = 1e17;    // ... it was done by a film or a take that is no longer there
  static constexpr double kNearMark = 60.0;  // metres from a mark that what changed around then came of it
  static constexpr int kMostTries = 4;       // so often one thing is put right while the film stands: some will not stay whole
  static constexpr uint64_t kJointsInLooks = 2;   // while the film goes on the joints of each thing are read once in so many looks

  struct Change {
    uint32_t number = 0;
    bool broken = false, moved = false, of_the_map = false;
    double at = kUnknown;      // the thing is as it was until this frame
    SceneryThing was, is;      // `was` only of one that was seen whole
    bool was_seen = false;
    bool by_film = false;      // seen to come of what the film or a take did, and not just while the film stood
    bool bent = false;         // it fell in its joints
  };

  // Whether the joints of a thing of the map with a body are to be read for the coming look: `all`, as the film sets off, stops or is
  // sent elsewhere, else those whose turn it is and those not yet read since they have that body. Never those of a door.
  bool WantsJoints(uint32_t number, bool all) const {
    const size_t place = number & kPlace;
    if (place >= known_.size() || known_[place].number != number) return true;
    const Known& known = known_[place];
    return !known.door && (all || !known.joints_read || (place + look_) % kJointsInLooks == 0);
  }
  // The game's frame the joints of this very thing were made for as they were last read since it has the body it has, 0 for none.
  uint32_t JointsMade(uint32_t number) const {
    const size_t place = number & kPlace;
    if (place >= known_.size() || known_[place].number != number) return 0;
    return known_[place].joints_read ? known_[place].made : 0;
  }

  // One look at all the things there are. `now` is the film's frame, or a take's seconds with `take`. `follows`: the film or the
  // take was looked after ever since the last look, so what changed since is its doing. `ran`: it went on since then, and was not
  // just put at another frame. `persons`: the person had the game to themselves since: what only moved is at home where it is now.
  void Look(const std::vector<SceneryThing>& things, double now, bool take, bool follows, const std::vector<SceneryMark>& marks = {}, bool ran = true,
            bool persons = false) {
    ++look_;
    follows = follows && look_ > 1 && take == last_take_ && dated_;
    if (!follows || now < last_) steady_ = look_;
    if (!follows || now > last_) {
      // One that would not stay whole while the film stood is taken as it is from here on, until the film goes back.
      for (const uint32_t place : changed_) {
        Known& known = known_[place];
        if (follows && known.at == kUndone && GivenUp(known)) known.at = known.by = now;
      }
      ++ran_;
      went_back_ = false;
    }
    if (follows && now < last_) went_back_ = true;
    if (take && !follows) {   // its first look
      take_began_ = now;
      began_in_ = look_;
    }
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
          Date(&known, thing, follows, now, take, marks, ran);
          if (!again) changed_.push_back(static_cast<uint32_t>(place));
        } else if (again) {
          Unlist(place);
        }
        known.is = thing;
        See(&known, thing, now);
        continue;
      }
      known.seen = look_;
      if (!known.was_seen && !known.changed && !thing.broken) {   // put right, and now seen whole for the first time
        known.was = thing;
        known.was_seen = true;
        known.broken = false;
      }
      const Joints joints = See(&known, thing, now);
      if (joints == Joints::kFallen) known.up_again = false;
      if (known.bent && joints == Joints::kStand) {
        // It stands again by itself, or as the game made it anew. Two looks running have to say so: one may have come upon the parts
        // of something else, where the game made none for this one any more.
        const bool stands = known.up_again || known.door;
        known.up_again = !stands;
        if (stands) {
          if (known.changed && OnlyBent(known)) {
            known.changed = false;
            Unlist(place);
          }
          known.bent = false;
        }
      }
      const bool broke = thing.broken && !known.broken;
      const bool fell = joints == Joints::kFallen && !known.bent && !known.left;
      bool moved = !known.moved && thing.of_the_map && known.was_seen && !known.left && SceneryMoved(known.was, thing);
      if (moved && persons && !broke && !fell && !known.changed) {
        known.was = thing;
        moved = false;
      }
      if (broke || moved || fell) {
        known.broken = known.broken || thing.broken;
        known.moved = known.moved || moved;
        known.bent = known.bent || fell;
        if (!known.changed) {
          known.changed = true;
          if (OnlyBent(known)) DateFallen(&known, thing, follows, now, take, marks, ran);
          else Date(&known, thing, follows, now, take, marks, ran);
          changed_.push_back(static_cast<uint32_t>(place));
        } else if (broke) {   // it lay there before and stays dated by that, but goes with the take that made it burst
          Known burst = known;
          Date(&burst, thing, follows, now, take, marks, ran);
          known.found = burst.found;
          known.found_in = burst.found_in;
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

  // The things that are not yet to be as they are now, with the scene `scene` of the film `film` at `frame`; of a take that is
  // still being recorded none.
  std::vector<Change> Due(double frame, uint64_t film = 0, uint64_t scene = 0) const {
    std::vector<Change> due;
    for (const uint32_t place : changed_) {
      const Known& known = known_[place];
      // Where the film just went back to a frame between the look that saw it whole and the one that did not, the middle of the two
      // tells. One that goes round begins each round some way past its start: what it did right after that is to be whole there.
      const double until = went_back_ && known.at < kUndone ? known.at + (known.by - known.at) / 2 : known.at;
      if (known.take || !(frame < until) || GivenUp(known) || KeptFor(known, film) || (scene != 0 && known.not_of == scene)) continue;
      if (OnlyBent(known) && !known.is.body) continue;   // nothing can be mended of it before it has one again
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
    known->changed = known->broken = known->moved = known->bent = false;
    known->parts = 0;   // which of them are gone as it stands is seen anew
    Stood(known, last_);
    Unlist(number & kPlace);
  }
  // It is far from this scene of a film, and stays as it is for as long as that is the one shown: another scene may be right
  // there. What only moved is at home there. `film`: the one the person has open, 0 for one the render queue shows: in theirs it
  // stays so for good, also with people put beside it, for a set is broken before anybody is in the film.
  void NotOf(uint32_t number, uint64_t scene, uint64_t film = 0) {
    Known* known = Find(number);
    if (!known || !known->changed) return;
    known->not_of = scene;
    KeepFor(known, film);
    AtHome(known);
  }
  // It stays as it is now, for good, whatever becomes of it: it is not ours to touch.
  void Leave(uint32_t number) {
    Known* known = Find(number);
    if (!known || !known->changed) return;
    known->was = known->is;
    known->changed = known->moved = false;   // `broken` and `bent` stay known
    known->left = true;
    Unlist(number & kPlace);
  }
  // The film has it by itself from here on (core/world_things.h), and gives it back to where it was when it was last at home: `was`.
  // `due`: it only moved since, and was on the list to be put back there; that is the film's now. False for one that is broken or was
  // never seen whole.
  bool FilmTakes(uint32_t number, SceneryThing* was, bool* due) {
    Known* known = Find(number);
    if (!known || known->broken || !known->was_seen) return false;
    *was = known->was;
    *due = known->changed;
    known->changed = known->moved = false;
    if (*due) Unlist(number & kPlace);
    return true;
  }
  // One the film had before the game took it away is there again, as the film left it maybe: `home` is where it is at home.
  void FilmHad(const SceneryThing& home) {
    Known* known = Find(home.number);
    if (!known || known->broken) return;
    std::copy_n(home.at, 3, known->was.at);
    std::copy_n(home.axes, 9, known->was.axes);
    if (known->changed) Unlist(home.number & kPlace);
    known->changed = known->moved = false;
  }

  // A take for the film `film` begins: whatever is broken by then and not by the film's doing is how the person has the place, in
  // that film for good, whatever other film is shown meanwhile.
  void TakeBegins(uint64_t film) {
    for (const Change& change : All()) {
      Known* known = change.at == kUnknown ? Find(change.number) : nullptr;
      if (!known) continue;
      KeepFor(known, film);
      AtHome(known);
    }
  }
  // The take is in the film: the second 0 of its clock, which ran long before it began, is the film's frame `start`. What it broke is
  // what the film does from now on.
  void TakeAdded(double start, double frames_a_second) {
    took_from_ = start + take_began_ * frames_a_second;
    for (const uint32_t place : changed_) {
      Known& known = known_[place];
      if (!known.take) continue;
      known.take = false;
      known.at = known.at == kUnknown ? kUndone : start + known.at * frames_a_second;
      known.by = start + known.by * frames_a_second;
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
  // The take that was just added is taken out of the film again, the playhead where it was before it: what it broke is whole at every
  // frame, for the film has nothing any more that broke it. What a look before the take found is none of its doing, and what the film
  // did before the take's first frame (which may be before the film's), as it was played with the take in it, is not either: a mark
  // says when that was, and without one the look that found it. What will not stay whole at once is still the take's doing, and not
  // how the person has the place: the next look finds the film gone back from its very end.
  void TakeTakenBack() {
    for (const uint32_t place : changed_) {
      Known& known = known_[place];
      if (known.take || known.at == kUnknown) continue;
      if (known.found_in >= began_in_ && known.found >= took_from_) known.at = kUndone;
    }
    last_ = kUnknown;
    last_take_ = false;
    dated_ = true;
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
  // Those that fell in their joints by the film's or a take's doing and lie there yet, for the plugin that goes: they stand again
  // before that. How the person has the place is theirs.
  std::vector<Change> LeftFallen() const {
    std::vector<Change> left;
    for (const Change& change : All()) {
      if (change.bent && change.at != kUnknown && change.is.body) left.push_back(change);
    }
    return left;
  }
  void Clear() { *this = SceneryKeeper{}; }

 private:
  static constexpr uint32_t kPlace = (1u << 17) - 1;
  // So many films one thing is kept for: the scenes that are made on one set. Past it the first is forgotten, and mended for it the
  // thing is whole for all of them, so nobody is to get there.
  static constexpr size_t kMostFilms = 64;

  struct Known {
    uint32_t number = 0;
    uint64_t seen = 0;
    bool was_seen = true;    // whole
    bool broken = false, moved = false, changed = false, take = false, left = false, by_film = false;
    double at = kUnknown;
    uint64_t found_in = 0;   // the look that found it changed, or burst after that ...
    double found = 0;        // ... and the frame of what the film did near it then, else that of the look; a take's own has none yet
    uint64_t not_of = 0;     // the scene of a film that has nothing to do with it
    std::vector<uint64_t> kept_for;   // the films the person has it like this in, the latest last
    int tries = 0;           // it was put right so often ...
    uint64_t tried_in = 0;   // ... since the film last went on
    SceneryThing was, is;
    double by = 0;             // it had changed by this frame: that of the look that found it, or of what the film did near it
    bool bent = false, door = false;
    bool stood = false;        // its joints were seen as they are made
    int parts = 0, gone = 0;   // so many it has as it stands, and so many of them are not there; none before that was seen
    bool up_again = false;     // it was bent, and stood at the last look that read it
    bool joints_read = false;  // since it has the body it has ...
    uint32_t made = 0;         // ... and for which of the game's frames they were made then
    uint64_t stood_look = 0;   // the last look at which it had not fallen ...
    double stood_at = 0;       // ... and the film's frame then
  };
  enum class Joints { kNotSeen, kStand, kFallen };

  Known* Find(uint32_t number) {
    const size_t place = number & kPlace;
    return place < known_.size() && known_[place].number == number ? &known_[place] : nullptr;
  }
  static Change Told(const Known& known) {
    return {known.number, known.broken, known.moved,    known.is.of_the_map, known.at,
            known.was,    known.is,     known.was_seen, known.by_film,       known.bent};
  }
  static bool OnlyBent(const Known& known) { return known.bent && !known.broken && !known.moved; }
  void Stood(Known* known, double now) const {
    known->stood_look = look_;
    known->stood_at = now;
  }
  // The joints of a thing in this look. Fallen is only what stood before our eyes: what lay there already is how the place is. What
  // moves its parts by itself is let be, and so is a door for good, also once the game has it among its doors no more.
  Joints See(Known* known, const SceneryThing& thing, double now) const {
    known->door = known->door || thing.door;
    if (known->door) return Joints::kStand;
    if (!thing.body) {
      known->joints_read = false;
      Stood(known, now);   // nothing runs into it
      return Joints::kNotSeen;
    }
    const SceneryJoints& joints = thing.joints;
    if (!thing.of_the_map || !thing.rests) return Joints::kNotSeen;
    // The game made them for no frame since they were last read: what is there may be another's by now, or make no sense, and nobody
    // has to read it (JointsNow).
    const bool as_last_read = known->joints_read && joints.made != 0 && joints.made == known->made;
    if (!joints.read && !as_last_read) return Joints::kNotSeen;
    // Or it has none, or not now. Either way it is as it was.
    const bool nothing_new = as_last_read || joints.parts == 0;
    known->joints_read = true;
    known->made = joints.made;
    if (nothing_new) {
      if (known->stood && !known->bent) Stood(known, now);
      return Joints::kNotSeen;
    }
    // How many are gone as it stands goes with how many it has: a body of another make, or one just mended, is seen anew.
    const bool as_known = joints.parts == known->parts;
    if (joints.bent || (as_known && joints.gone > known->gone)) return known->stood ? Joints::kFallen : Joints::kNotSeen;
    if (!as_known) {
      known->parts = joints.parts;
      known->gone = joints.gone;
    }
    known->stood = true;
    Stood(known, now);
    return Joints::kStand;
  }
  static bool KeptFor(const Known& known, uint64_t film) {
    return film != 0 && std::find(known.kept_for.begin(), known.kept_for.end(), film) != known.kept_for.end();
  }
  static void KeepFor(Known* known, uint64_t film) {
    if (film == 0 || KeptFor(*known, film)) return;
    if (known->kept_for.size() >= kMostFilms) known->kept_for.erase(known->kept_for.begin());
    known->kept_for.push_back(film);
  }
  void AtHome(Known* known) {
    if (known->broken || known->bent) return;
    known->was = known->is;
    known->changed = known->moved = false;
    Unlist(known->number & kPlace);
  }
  bool GivenUp(const Known& known) const { return known.tried_in == ran_ && known.tries >= kMostTries; }
  void Unlist(size_t place) { changed_.erase(std::remove(changed_.begin(), changed_.end(), static_cast<uint32_t>(place)), changed_.end()); }

  // When it changed: with the last thing the film did near it between the two looks, else right after the look before, or now when
  // the playhead was only put here.
  void Date(Known* known, const SceneryThing& is, bool follows, double now, bool take, const std::vector<SceneryMark>& marks, bool ran) const {
    known->take = take;
    known->at = kUnknown;
    known->found = take ? kUnknown : now;
    known->found_in = look_;
    known->by_film = false;
    known->not_of = 0;
    known->kept_for.clear();
    if (!follows) return;
    // Where the film went back and stands since, the last of what it did later comes down: nothing it does at this frame. At its
    // very start it did nothing yet.
    const bool not_yet = !take && (went_back_ || !(now > 0));
    // The first look after a take was thrown away finds what that left behind: nothing the film did before it, however near.
    const double since = last_ == kUnknown ? now : now < last_ ? now - kLooped : last_;
    double at = not_yet ? kUndone : ran ? std::min(last_ + kJustAfter, now) : now;
    bool by_a_mark = false;
    for (const SceneryMark& mark : marks) {
      if (!(mark.frame > since && mark.frame <= now) || (by_a_mark && mark.frame <= at) || SceneryAway(mark.at, is.at) > kNearMark) continue;
      at = mark.frame;
      by_a_mark = true;
    }
    known->by = by_a_mark ? at : now;
    known->at = at;
    if (by_a_mark) known->found = at;
    known->by_film = by_a_mark || !not_yet;
  }

  // The joints of a thing are not read at every look: as if the last at which it stood had been the last there was. One not seen to
  // stand since the film was sent back fell before that.
  void DateFallen(Known* known, const SceneryThing& is, bool follows, double now, bool take, const std::vector<SceneryMark>& marks,
                  bool ran) {
    const double last = last_;
    const bool back = went_back_;
    if (known->stood_look >= steady_) last_ = known->stood_at;
    else went_back_ = true;
    Date(known, is, follows, now, take, marks, ran);
    last_ = last;
    went_back_ = back;
  }

  static constexpr double kJustAfter = 0.01;
  static constexpr double kLooped = 30;   // frames a playing film may be past its start at the first look after a loop

  std::vector<Known> known_;        // by their place in the store
  std::vector<uint32_t> changed_;   // the places of those that changed
  uint64_t look_ = 0;
  double last_ = 0;
  double take_began_ = 0;           // when a take's first look was, by its clock ...
  uint64_t began_in_ = 0;           // ... which look that was ...
  double took_from_ = 0;            // ... and the film's frame of it, once the take is added
  uint64_t ran_ = 0;                // grows whenever the film goes on
  bool last_take_ = false, dated_ = false, went_back_ = false;
  uint64_t steady_ = 0;             // since this look the film was followed and never went back
};

// The frames a playing film goes on in a tick at the most; more, or back, it was put there.
inline constexpr double kFilmGoesOn = 30;

// Whether the film went on since the last look at the things, for SceneryKeeper::Look, and when a look is due at once: as the film
// sets off, as it stops, and as it is sent to another frame while it plays. A look that spans both the playhead's being put
// somewhere and the film's going on from there would take a thing that stands or lies there for one the film changed right after
// where the playhead was before.
class SceneryPace {
 public:
  // Each tick, before the look, with the film's frame. True: the things are looked at in this one.
  bool Turns(bool goes_on, double frame) {
    const bool sent = goes_on && goes_on_ && (frame < frame_ || frame - frame_ > kFilmGoesOn);
    const bool turns = goes_on != goes_on_ || sent;
    goes_on_ = goes_on;
    frame_ = frame;
    if (sent) ran_ = false;
    else if (goes_on && !turns) ran_ = true;   // as it sets off, what changed is still of the time it stood
    return turns;
  }
  void Looked() { ran_ = false; }
  bool ran() const { return ran_; }

 private:
  bool goes_on_ = false, ran_ = false;
  double frame_ = 0;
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

  static constexpr float kJump = 50.0f;     // metres of the camera's between two looks: it was put into another place

  // `things` of the map's around the camera, `solid` of them with a body, at `now` in seconds. `jumped`: into another place.
  void Look(double now, int things, int solid, bool jumped = false) {
    if (jumped) {
      seen_ = false;
      things_ = solid_ = 0;
      news_ = now;
    }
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

// When fires and marks on the ground go: the film went back over something that burnt, or what burnt is no longer in the film.
// Told each tick.
class SceneryRewind {
 public:
  static constexpr float kFlames = 15.0f;    // metres around a blast: so far lie what it sets on fire and its marks
  static constexpr size_t kMostBurnt = 256;

  // Those of the marks that burn between where the film is now and how far it had come, once it went back over any; nothing while it
  // goes on. Of a film just shown all that are still to come: another film was there, or the take it is made of. And what burnt as
  // the film played (`plays`: its frames go on by themselves), once no blast of the film there is behind the playhead: its cue was
  // moved or taken out, its take dropped, or another film or scene is shown.
  std::vector<SceneryMark> Step(uint64_t film, double frame, bool settled, const std::vector<SceneryMark>& marks, bool plays = false) {
    std::vector<SceneryMark> undone;
    const bool another = film != film_;
    if (another) {
      film_ = film;
      furthest_ = kEverything;
    } else if (plays) {
      // As it sets off, with the one at the frame it stood at: it goes up now (a cue at the first frame of a video).
      const double since = frame < last_ || frame - last_ > kFilmGoesOn ? frame - kFilmGoesOn : last_;
      for (const SceneryMark& mark : marks) {
        if (mark.burns && (mark.frame > since || (!played_ && mark.frame == since)) && mark.frame <= frame) Burnt(mark);
      }
    }
    played_ = plays && !another;
    last_ = frame;
    if (settled || frame >= furthest_) {   // else the playhead is being dragged
      for (const SceneryMark& mark : marks) {
        if (mark.burns && mark.frame > frame && mark.frame <= furthest_) undone.push_back(mark);
      }
      furthest_ = frame;
    }
    if (!settled) return undone;
    burnt_.erase(std::remove_if(burnt_.begin(), burnt_.end(),
                                [&](const SceneryMark& burnt) {
                                  const bool the_films = std::any_of(marks.begin(), marks.end(), [&](const SceneryMark& mark) {
                                    return mark.burns && mark.frame <= frame && SceneryAway(mark.at, burnt.at) < 2 * kFlames;
                                  });
                                  if (!the_films) undone.push_back(burnt);
                                  return !the_films;
                                }),
                 burnt_.end());
    return undone;
  }
  // A take is in the film: its fires and marks are there with the film at its start.
  void TakeAdded() { film_ = 0; }
  // The person had the game to themselves: what burns now may be theirs.
  void Persons() { burnt_.clear(); }

 private:
  static constexpr double kEverything = 1e18;
  void Burnt(const SceneryMark& mark) {
    const bool had = std::any_of(burnt_.begin(), burnt_.end(), [&](const SceneryMark& one) { return SceneryAway(one.at, mark.at) < 1.0f; });
    if (!had && burnt_.size() < kMostBurnt) burnt_.push_back(mark);
  }
  uint64_t film_ = 0;
  double furthest_ = kEverything, last_ = 0;
  bool played_ = false;              // at the last tick
  std::vector<SceneryMark> burnt_;   // as the film played, and not cleared since
};

// The places where fires and marks were cleared, and are again for as long as something burns there: the wreck of what the film went
// back over goes a moment after the playhead came to rest, and a blast does not end while the world stands.
class SceneryClearing {
 public:
  static constexpr float kReach = SceneryRewind::kFlames;   // metres around a place
  static constexpr float kApart = 5.0f;      // places closer than this are one
  static constexpr size_t kMost = 48;
  static constexpr double kQuiet = 3.0;      // seconds in which nothing burnt there: it is over

  // Those of the places that lie apart from each other, the first ones first.
  static std::vector<SceneryMark> Apart(const std::vector<SceneryMark>& places, float apart) {
    std::vector<SceneryMark> out;
    for (const SceneryMark& place : places) {
      if (out.size() >= kMost) break;
      if (!Near(out, place, apart)) out.push_back(place);
    }
    return out;
  }

  // They were just cleared, at `now` in seconds.
  void Cleared(const std::vector<SceneryMark>& places, double now) {
    for (const SceneryMark& place : places) {
      const auto had = std::find_if(places_.begin(), places_.end(), [&](const Place& one) { return SceneryAway(one.mark.at, place.at) < kApart; });
      if (had != places_.end()) had->burnt = now;
      else if (places_.size() < kMost) places_.push_back({place, now});
    }
  }
  // The places to clear once more. `there`: what the film has done by its frame, and what lies broken by then: near those the fires
  // and marks belong to it. `burns` tells of a place whether something burns there still.
  template <typename Burns>
  std::vector<SceneryMark> Again(double now, double frame, const std::vector<SceneryMark>& there, Burns burns) {
    std::vector<SceneryMark> again;
    for (size_t i = 0; i < places_.size();) {
      Place& place = places_[i];
      const bool the_films = std::any_of(there.begin(), there.end(), [&](const SceneryMark& mark) {
        return mark.burns && mark.frame <= frame && SceneryAway(mark.at, place.mark.at) < 2 * kReach;
      });
      if (!the_films && burns(place.mark)) place.burnt = now;
      if (the_films || now - place.burnt > kQuiet) {
        places_.erase(places_.begin() + static_cast<std::ptrdiff_t>(i));
        continue;
      }
      again.push_back(place.mark);
      ++i;
    }
    return again;
  }
  size_t size() const { return places_.size(); }

 private:
  struct Place {
    SceneryMark mark;
    double burnt = 0;   // when something last burnt there
  };
  static bool Near(const std::vector<SceneryMark>& places, const SceneryMark& place, float within) {
    return std::any_of(places.begin(), places.end(), [&](const SceneryMark& one) { return SceneryAway(one.at, place.at) < within; });
  }
  std::vector<Place> places_;
};

}  // namespace gta6d
