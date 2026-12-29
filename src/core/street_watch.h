#pragma once

// Which of the vehicles and people within reach a recording asks the game about (plugin/record.cpp), and where each was before
// it was followed.
//
// The lists the game has of what is around a ped end with the nearest 32, parked cars among them: a car that came down an empty
// street was in the film from 74 m on, and three others not at all (2026-12-28). Its stores have everybody with their place, by a
// number and without a native (plugin/pools.h Places). So the places of one look are held against those of the look before: what
// moves is asked for, and what stands with somebody where its seats are. The hundreds that are parked cost nothing.
// Nothing here knows the game.

#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gta6d {

// One of a store at a look.
struct Placed {
  uint32_t number = 0;      // names it as long as it is there
  float at[3] = {};         // the film's axes
  float away = 0;           // metres from the person, or from the picture
  bool somebody = false;    // a vehicle: somebody is where its seats may be (SomebodyIn)
  bool police = false;      // one of the people: goes before the others
};
// Says of the vehicles of `all` within `within` metres whether one of `people` is by their middle. Where the driver of a lorry sits is
// farther off: it is asked for once it moves, and comes with all the places it was at until then.
void SomebodyIn(std::vector<Placed>* all, const std::vector<Placed>& people, float within);

// Where one was before it was followed.
struct WasThere {
  double seconds = 0;
  float at[3] = {};
  float heading = 0;     // radians: the way it went, or as it faced where it was pushed
  bool stands = false;
  float away = 0;        // Placed::away
  float pitch = 0;       // radians, its nose up: these two are TiltOnTheWay's
  float lean = 0;
};
// Where one was read, and how it was turned there.
struct WasRead {
  double seconds = 0;
  float at[3] = {};
  float turn[3] = {};    // radians: its nose up, its lean, its heading
};
// How a vehicle on wheels was tilted at those places, in their order, one that is followed from `now` on: its nose as far up or down as
// the way goes that way from there, whether it drove it forwards or backwards, and level across. Over the last of the way it comes to
// be as it is now, and where it has hardly gone from it was so all the time. One that was followed before, until it gave its place
// away (`left`; null: it was not), goes on from how it was then in the same way.
void TiltOnTheWay(std::vector<WasThere>* places, const WasRead& now, const WasRead* left);
// How one faced at those places that stood as `stood` has it and was pushed from there to where it is `now`: turned by as much of the whole
// turn, the short way round, as it had gone of the way. Before TiltOnTheWay, which goes by how it faces.
void TurnOnTheWay(std::vector<WasThere>* places, const WasRead& stood, const WasRead& now);

inline constexpr float kWentOff = 0.25f;     // metres from where it stood: a parked one shakes when somebody bumps into it
inline constexpr double kStandsAfter = 2.0;  // seconds: one that stopped at a light drives until then
inline constexpr size_t kMostPlaces = 512;   // of one: half a minute of driving at the least, and any time of standing
inline constexpr double kPlaceEvery = 0.5;   // seconds, while it stands: no gap that ends a track (core/recorded_scene.h kOtherMostGap)
// One that had stood for so long and is no farther from there was hit, if nobody is at its wheel: a parked car's own rules have it
// (core/police_car.h ParkedDisturbed).
inline constexpr double kParkedFor = 1.0;    // seconds
inline constexpr float kPushedUpTo = 4.0f;   // metres
// One that is there at a look and was not at the one before, so long ago at most, came into being when its place was so near then. The
// game makes what is parked farther off as the person comes near: that tells nothing of a place nobody could see before.
inline constexpr float kCameWithin = 80.0f;    // metres
inline constexpr double kCameBetween = 1.0;    // seconds

class StreetWatch {
 public:
  using Name = std::pair<uint64_t, uint64_t>;   // the game's reference, {0, 0}: not asked for yet
  struct Due {
    uint32_t number = 0;
    Name name;
    float at[3] = {};
    bool drives = false;
    bool hit = false;   // kParkedFor, kPushedUpTo
  };
  enum class Which {
    Driving,    // what drives, the nearest first
    Occupied,   // what stands with somebody in it, the one asked for longest ago first
    All,        // the police first, then the nearest
  };

  // Since when one is there.
  struct Since {
    double seconds = -1;   // of the first look with it, however often it left the reach; below 0: there was none
    bool came = false;     // kCameWithin
  };
  // A look: `all` within reach now, of the places `from`. Who is there no more is forgotten, so that there are never more than the game
  // has.
  void Look(double seconds, const std::vector<Placed>& all, const std::vector<std::array<float, 3>>& from = {});
  Since SinceWhen(uint32_t number) const;
  // Whom to ask the game about now, at most `most` within `within` metres: none that is `followed` (sorted), and none again before
  // `again` ticks.
  std::vector<Due> Whom(Which which, uint64_t tick, uint64_t again, const std::vector<Name>& followed, float within, size_t most);
  void Named(uint32_t number, const Name& name);
  void Soon(uint32_t number);     // it was not its turn yet: asked about again at the next look
  void Never(uint32_t number);    // the person's own, a trailer: not asked about any more, counted nowhere, and it was nowhere Before
  void Follows(uint32_t number, float from);   // `from`: metres off, where its samples begin
  void NoRoom(uint32_t number);
  // What stands at that place at this look is hidden, and nobody saw it there: it begins at the first look at which this is not said.
  void OutOfSight(const float at[3]);
  // Whether one of those that drive is at that place now, hit ones and those of Never not among them.
  bool DrivesAt(const float at[3]) const;
  // The number of the one at that place, 0 when there is none.
  uint32_t At(const float at[3]) const;
  // When one that stood where it was first seen, for kParkedFor at the least, went off from there: the last look it was there at, and the
  // first it was not. Below 0: it did not, as one that came down the road to a light; or it was so long ago that its first places are gone.
  struct Off {
    double stood = -1, gone = -1;
  };
  Off WentOff(uint32_t number) const;
  // Where it was at the looks before `seconds`, when it faces `heading`, in their order. `nobody`: there is nobody at its wheel then.
  std::vector<WasThere> Before(uint32_t number, double seconds, float heading, bool nobody = false) const;
  void Clear();

  // Of all since Clear, for the log. One that left the reach and came back is two.
  struct Told {
    size_t drove = 0, followed = 0, no_room = 0;   // of `drove`: the followed, and those there was never room for
    size_t late = 0;                               // of the followed: waited for room for longer than kMostPlaces have it, and begin later
    float nearest = 0, farthest = 0;               // metres: how far off the followed begin
  };
  Told told() const;
  size_t size() const { return all_.size(); }

 private:
  struct Stay {
    double from = 0, until = 0;
    float at[3] = {};
    float away = 0;
  };
  struct One {
    float at[3] = {};
    float away = 0;
    bool somebody = false, police = false;
    double seconds = 0;           // of its last look
    bool here = false;
    std::vector<Stay> was;        // up to and with the last look
    bool cut = false;             // there were more of them before it was followed
    float from_away = 0;          // Follows
    float stood[3] = {};          // where it stood last
    double still_since = 0, moved = 0, stood_for = 0;
    bool moves = false, drives = false;
    Name name;
    uint64_t next = 0;
    bool never = false, out_of_sight = false, drove = false, followed = false, no_room = false;
    bool Hit() const;
  };
  static void Begin(One* one, double seconds, const Placed& placed);
  static void Follow(One* one, float from);
  static void Count(const One& one, Told* to);
  std::unordered_map<uint32_t, One> all_;
  std::unordered_map<uint32_t, Since> since_;   // of whoever was there at some look
  std::vector<std::array<float, 3>> looked_from_;   // the last look
  double looked_ = 0;
  std::vector<uint32_t> driving_;   // that DrivesAt goes through
  Told told_;                       // of those that are forgotten
};

}  // namespace gta6d
