#pragma once

// Which of the parked cars around are cleared away (World > Parked cars, plugin/population.cpp).
//
// Only what the street put there, and each only once. A car the person's character has sat in is the character's to the
// game, which makes it again some seconds after it is deleted, with another handle: three such deletes in a row were the
// last thing before the game hung. So those are remembered and left alone, and any other car
// that comes back where it was taken from is taken for one of them: it is hidden at most, never deleted.
//
// What stands in one of the film's vehicles goes whatever it is, but a mission's. An airfield puts aircraft of its own on
// its tarmac the first time it is seen: an airliner stood in a film's helicopter, and the two knocked against each other for
// as long as the world stood.
//
// Nothing here asks the game: plugin/population.cpp reads the cars, plugin/vehicles.cpp what the character sat in.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace gta6d {

// The vehicles the person's character has sat in. The game may make one again with a new handle at its place, so its
// model and where it was last seen are kept too.
class CarsSatIn {
 public:
  // `a` and `b`: the game's two cells for it, both 0 for a car that is known by its model and place alone. One noted
  // before is the same car, seen somewhere else now.
  void Note(uint64_t a, uint64_t b, uint64_t model, const float place[3]);
  bool Has(uint64_t a, uint64_t b, uint64_t model, const float place[3]) const;
  size_t size() const { return cars_.size(); }

 private:
  struct Car {
    uint64_t a = 0, b = 0, model = 0;
    float place[3] = {};
  };
  std::vector<Car> cars_;   // the oldest first
};

// An empty-looking car near the person or the camera, as the sweep reads it.
struct ParkedCar {
  uint64_t model = 0;       // 0: the game did not say
  float place[3] = {};      // metres
  uint32_t population = 0;  // how the game counts it: 4 to 6 the street's own, 7 a mission's, 8 the character's and a script's
  bool someone = false;     // somebody sits in it
  bool belongs = false;     // a boat, an aircraft, a train or a trailer: it belongs to the place
  bool sat_in = false;      // the person's character has sat in it (CarsSatIn)
  bool in_the_way = false;  // it stands in one of the film's vehicles
  float under = 0;          // how far it is under the lower of the character and the camera, metres
};

enum class ParkedStays {
  kGoes,           // it is taken out now
  kNotTheStreets,
  kOccupied,
  kBelongs,
  kSatIn,
  kFarUnder,       // where the director hides a car the game keeps
  kCameBack,       // one like it was taken from this very place before: at most hidden
  kEnough,         // as many went in this sweep as go in one: its turn comes
};

// The sweeps' memory of what they took.
class ParkedCars {
 public:
  void BeginSweep();
  // What becomes of this car. One that goes is remembered as taken from its place.
  ParkedStays Ask(const ParkedCar& car);
  // One that was only hidden is there again by the director's doing: it is as if it had never gone.
  void PutBack(uint64_t model, const float place[3]);
  // How many of those taken came back since.
  int came_back() const { return came_back_; }

 private:
  struct Gone {
    uint64_t model = 0;
    float place[3] = {};
    uint64_t sweep = 0;
    bool back = false;
  };
  std::vector<Gone> gone_;
  uint64_t sweep_ = 0;
  int taken_ = 0;       // in this sweep
  int came_back_ = 0;
};

// As many go in one sweep: a full car park is empty some seconds later, and the game is never asked to take out all of it
// in one frame.
inline constexpr int kParkedASweep = 12;

// Whether the parked cars the person left there go on coming while the game's traffic is held. False is as it was: by the code
// none is made then where a film's camera moves on. Read in the game's code (1.0.2.1): 0x03D84ECC9F9C8B14 sets the frame's share of the
// traffic (game+0xA4A7D14) and of the parked cars (+0xA4A7D20) at once, 0x6F1E15F3E06E2BBB that of the traffic alone.
// To be measured before it is true: record a drive that ends 500 m or more from its start in a street with parked cars, play its
// start with the camera there, and count the parked cars within 100 m while it is recorded and while it is played, with false and
// with true. As many with false: leave it. With true also look whether one comes to stand in the way of the film's cars.
inline constexpr bool kParkedCarsKeepComing = false;

// Whether the game is told to make no parked car in this frame either, as it is told to make no traffic.
inline bool NoParkedCarsEither(bool cleared, bool keep_coming = kParkedCarsKeepComing) { return cleared || !keep_coming; }

}  // namespace gta6d
