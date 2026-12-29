#pragma once

// What the log says of the things near the leads while a recording runs: which there are that are not of the map, who takes them up and
// lets go of them, what they hang on, and whether the game keeps one or makes another when a hand gets it or gives it away. For the log
// alone: nothing of it goes into a film.
// Pure logic; nothing here touches the game (plugin/thing_notes.h does).

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace gta6d {

enum class ThingDoes { SeenFirst, TakenUp, LetGo, Goes, Lies, Hidden, Gone };
enum class ThingWho { Person, OtherLead, Somebody };
enum class ThingHand { None, Right, Left };   // None: on the body

// What one hangs on, and how.
struct ThingHangs {
  enum class On { Nothing, Person, Vehicle, Object, NoStore, Loose };
  On on = On::Nothing;
  uint32_t number = 0;   // of what it hangs on; Loose: of the vehicle it is at
  uint64_t model = 0;
  ThingWho who = ThingWho::Somebody;
  ThingHand hand = ThingHand::None;
  int bone = -1;
  uint32_t bone_id = 0;
  float off[3] = {};              // along the bone's axes; Loose: from the vehicle's middle, to its right, ahead and up
  float turn[4] = {0, 0, 0, 1};
};
// By the number of what it hangs on, which has the kind of its store in it; 0: it is in none of them.
ThingHangs::On HangsOn(bool fastened, uint32_t on_number);

// One as it is at a moment.
struct ThingThere {
  uint32_t number = 0, state = 0, population = 0;
  uint64_t model = 0;
  bool of_the_map = false;
  bool shown = true;
  float at[3] = {};
  float away = 0;            // from the nearest lead, which is
  bool other_lead = false;   // ... not the person
  ThingHangs hangs;
};

struct ThingOwner {
  enum class Is { NotAsked, Nobody, Ours, Script };
  Is is = Is::NotAsked;
  uint32_t script = 0;
};

// Who had one, where, and for how long.
struct ThingHold {
  ThingWho who = ThingWho::Somebody;
  ThingHand hand = ThingHand::None;
  double since = 0, until = 0;
};

// One thing from look to look.
class ThingStory {
 public:
  static constexpr float kGoes = 0.03f;     // metres between two looks
  static constexpr float kLies = 0.005f;    // ... and within this for kLiesFor seconds it has come to lie
  static constexpr double kLiesFor = 1.0;

  // What it did since it was looked at before, in its order. `counts`: it is one of those there are lines for now; what hands do is told
  // of each. `whole`: a look over all things, whose places are measured against each other. `without`: whoever has it now was looked at
  // shortly before and did not have it, of one that was never seen itself.
  std::vector<ThingDoes> Look(const ThingThere& is, double now, bool counts, bool whole, bool without = false);
  // It is in the game's store no more.
  std::vector<ThingDoes> Gone(double now, bool counts);

  const ThingThere& is() const { return is_; }
  bool known() const { return known_; }
  bool gone() const { return gone_ >= 0; }
  double gone_at() const { return gone_; }
  bool held() const { return known_ && !gone() && is_.hangs.on == ThingHangs::On::Person; }
  bool was_held() const { return was_held_; }      // ever
  const ThingHold& hold() const { return hold_; }  // the one it is in
  const ThingHold& last_hold() const { return last_hold_; }   // ... and the last that ended

 private:
  bool LetGo(double now);

  ThingThere is_;
  bool known_ = false, was_held_ = false, hidden_ = false;
  bool goes_ = false;        // since it went or was let go of, and has not come to lie
  double gone_ = -1;
  ThingHold hold_, last_hold_;
  bool measured_ = false;
  float look_at_[3] = {};    // where it was at the last whole look
  float still_at_[3] = {};   // ... and where it has been since still_since_
  double still_since_ = 0;
};

// Another one of the same model near the place in question.
struct ThingBeside {
  uint32_t number = 0, population = 0;
  float off = 0;      // metres
  double first = 0;   // the second it was first seen in
};

// What became of one that a hand let go of, or which one it was that a hand got.
struct ThingAnswer {
  enum class Is { Same, SameLater, Another, None };
  Is is = Is::Same;
  uint32_t number = 0, population = 0;   // of Another
  double later = 0;       // seconds from when the one was gone until the other was there; below 0: so long both were
  float off = 0;
  int of_its_model = 0;   // within kThingAround, the one that is gone not among them
};
inline constexpr double kThingWatched = 3.0;      // seconds
inline constexpr float kThingAround = 1.5f;       // metres
inline constexpr double kThingMadeBefore = 0.5;   // so many seconds before the one is gone the other may have come

// The 3 s after one was let go of.
class ThingAfter {
 public:
  ThingAfter(uint32_t number, double let_go) : number_(number), let_go_(let_go) {}
  // Each tick in which the game's store could be read. `there`: the old number is, `off` metres from where it was let go of; `beside`:
  // those of its model around that place. True with the answer.
  bool Tick(double now, bool there, float off, const std::vector<ThingBeside>& beside, ThingAnswer* answer);
  // Where the recording ends first: whether it was there until then.
  bool there() const { return gone_ < 0; }

 private:
  uint32_t number_;
  double let_go_;
  double gone_ = -1;
  std::vector<ThingBeside> seen_;   // each as it was first seen
};

// The 3 s after a hand got one that is new: which one of its model lay there and went.
class ThingBefore {
 public:
  struct Lay {
    uint32_t number = 0;
    float off = 0;       // from where the new one is
    double gone = -1;    // the second it went in, below 0: it is there
  };
  ThingBefore(double taken, std::vector<Lay> lay) : taken_(taken), lay_(std::move(lay)) {}
  std::vector<uint32_t> ToAsk() const;   // whether they are there yet
  void Gone(uint32_t number, double now);
  // True with the answer: Another, and which one `lay` there, or None. The number and the population in it are the caller's to say.
  bool Tick(double now, ThingAnswer* answer, uint32_t* lay) const;

 private:
  double taken_;
  std::vector<Lay> lay_;
};

// How many lines a recording may have. Crates are the question, and there are several of one model: only what is told of any thing is
// counted by its model, never what hands do.
class ThingLines {
 public:
  static constexpr int kMost = 200;
  static constexpr int kForHands = 120;   // of those: nothing else takes them
  static constexpr int kForLeads = 60;    // of those for hands: the hands of others leave so many
  static constexpr int kOfAModel = 6;     // of SeenFirst, Goes and Lies together

  // Whether it may be said. What may not is counted.
  bool Say(ThingDoes does, uint64_t model);
  bool SayOfAHand(ThingWho who);   // that it got one or let go of it, and the answer with it: two lines
  bool SayOther();
  size_t left_out() const { return left_out_; }

 private:
  bool Room() const { return any_ + hands_ < kMost && any_ < kMost - kForHands; }

  int any_ = 0, hands_ = 0, hands_of_others_ = 0;
  size_t left_out_ = 0;
  std::vector<std::pair<uint64_t, int>> of_a_model_;
};

struct ThingCounts {
  size_t near_a_lead = 0, taken_up = 0, let_go = 0;
  size_t kept = 0, another = 0, not_again = 0;   // of those let go of
  size_t on_a_vehicle = 0, at_a_vehicle = 0;
  size_t of_the_map = 0;                         // that moved
  double most_ms = 0;
  uint32_t references = 0;
};

// A way by the game's axes, along the axes of something that is turned so: its rise, lean and heading, radians.
void AlongItsAxes(const float way[3], const float turn[3], float out[3]);
// How many of `before` are not in `after`, and how many of `after` were not in `before`. Both are in order.
void ThingsApart(const std::vector<uint32_t>& before, const std::vector<uint32_t>& after, size_t* gone, size_t* came);

// The lines. Places are along the director's axes, seconds the recording's.
std::string ThingText(double seconds, ThingDoes does, const ThingThere& is, const ThingOwner& owner);
std::string ThingHangsText(const ThingHangs& hangs);
// `seconds`: when it was let go of, and the `number` it had then.
std::string ThingLetGoText(double seconds, uint32_t number, const ThingHold& hold, const ThingAnswer& answer, const ThingOwner& owner);
// `seconds`: when a hand got one. `number`: which one lay there; where none is known to have, the one in the hand.
std::string ThingTakenUpText(double seconds, uint32_t number, const ThingHold& hold, const ThingAnswer& answer, const ThingOwner& owner);
std::string ThingsSetBackText(double seconds, float metres, size_t gone, size_t came);
std::string ThingWeaponText(double seconds, uint32_t number, uint64_t model, uint32_t weapon);
std::string ThingsEndText(const ThingCounts& counts, size_t left_out);

// Whether one of what is near is the object of a weapon, and of which, 0 where that is not known. None is where nobody tells: `One` has
// no is_weapon then.
template <typename One>
auto ThingIsWeapon(const One& one, uint32_t* weapon, int) -> decltype(static_cast<bool>(one.is_weapon)) {
  *weapon = one.weapon;
  return one.is_weapon;
}
template <typename One>
bool ThingIsWeapon(const One&, uint32_t* weapon, long) {
  *weapon = 0;
  return false;
}

}  // namespace gta6d
