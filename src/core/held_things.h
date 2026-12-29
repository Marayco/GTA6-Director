#pragma once

// What somebody held in a recording that is no weapon: a cigarette, a phone, a tool, and what hung on their body. The game
// fastens such a thing to one of their bones, and their movement alone does not say it. A track of recorded movement keeps each
// with the time it was there (BodyTrack::held), on foot and in a seat; the plugin makes the same object and fastens it to the
// actor the same way. Which of all that is on somebody is kept, and what of it an actor has when, is core/worn_things.h's.
// Nothing here touches the game.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace gta6d {

struct HeldThing {
  uint64_t model = 0;      // core/model_key.h
  uint32_t bone = 0;       // the id it has in the skeleton: joaat of its name, where it has one
  bool left = false;       // of the left hand's
  bool body = false;       // of neither hand's: it hangs on the body
  uint32_t weapon = 0;     // one of the game's weapons, held in a vehicle: the actor is given that, and the rest says nothing
  float offset[3] = {};    // from the bone, along its own axes: metres, and radians as ATTACH_ENTITY_TO_ENTITY takes them
  float rotation[3] = {};
};
// The same thing held the same way, as near as can be seen.
bool SameHold(const HeldThing& a, const HeldThing& b);
bool UsableHold(const HeldThing& thing);   // a weapon, or a model, a bone and numbers near it

// A thing that was there from `from` to `until`, in seconds of the track.
struct HeldSpan {
  HeldThing thing;
  double from = 0, until = 0;
};
inline constexpr size_t kMostHeld = 256;   // of one track
inline constexpr size_t kMostWornHeld = 64;   // ... of which on the body
// Shorter breaks are the game's (it fastens a thing anew) or a look that failed; what was there for less than kHeldLeast was
// only passing by the hand.
inline constexpr double kHeldBreak = 1.0, kHeldLeast = 0.4;   // seconds
// A thing is shown for so many seconds after the last look that had it (HeldAt). Directors before 0.3.0 have the same number, and
// where one span has to go over into another without a gap `until` counts on it: it stays as it is.
inline constexpr double kHeldLastLook = 0.05;

// Leaves no more of them than a track has room for. Before one is left out, a thing that was held in several ways one after the
// other (HeldLog) has fewer of them, one in the hands also to leave the body's things their room. What hung on the body goes before
// anything a hand held, and of that what was there the shortest: a bag that swings makes many, and one that is on the back all along
// makes one.
void CutToRoom(std::vector<HeldSpan>* spans);

// Makes the spans out of what was seen in somebody's hands at one look after the other. The same thing sits in another way when
// somebody takes it otherwise, into the other hand or on the back: seen in one way at one look and in another at the next, it was
// there all the while. That makes a span each, and the one ends as the next begins, for whoever plays them. Not where a look
// between saw it nowhere: it was put down, and this may be another one. A thing that sits in another way again and again is not
// held: it only swings or passes by. One that swings before it is held, or after, is there all along: as it is held, or where it
// swings elsewhere on them, there.
class HeldLog {
 public:
  void Add(double seconds, const std::vector<HeldThing>& now);
  // Of those there were for long enough, in the order they began. What was there at the first look was there from `from`
  // on, and what was at the last one up to `until`: the track may begin before the one and go on after the other.
  std::vector<HeldSpan> Spans(double from, double until) const;

 private:
  struct Way {
    HeldSpan span;   // with the mean of how it was seen to sit
    int looks = 1;
  };
  struct Open : Way {
    std::vector<Way> before;   // the ways it sat until then, without a look between that did not have it
  };
  static std::vector<HeldSpan> Made(const Open& one);
  void Close(const Open& one);
  std::vector<HeldSpan> done_;
  std::vector<Open> open_;
  double first_ = 0, last_ = 0;   // looks
  bool any_ = false;
};

// What there is at a second of the track, and what there will be within `ahead` seconds: that is made before it is seen.
struct HeldShown {
  int index = 0;   // of the spans: the same from tick to tick
  bool now = false;
  double in = 0;   // seconds until it begins, 0 or less from then on
};
std::vector<HeldShown> HeldAt(const std::vector<HeldSpan>& spans, double seconds, double ahead);

}  // namespace gta6d
