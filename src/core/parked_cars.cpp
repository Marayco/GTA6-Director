#include "core/parked_cars.h"

#include <cmath>

namespace gta6d {
namespace {

// The street's own cars, parked or driving, were 4 to 6.
constexpr uint32_t kStreetFirst = 4, kStreetLast = 6;
constexpr uint32_t kMission = 7;
// A car is back at its place within this. Less than the width of a parking space: the same car beside it is another.
constexpr float kSamePlace = 1.5f;
constexpr float kSameHeight = 3.0f;
// One the character sat in may have rolled on after it was last looked at.
constexpr float kNearWhereItWas = 6.0f;
// A film's vehicle the game keeps is hidden 80 m under its place (plugin/vehicles.cpp).
constexpr float kFarUnder = 55.0f;
constexpr size_t kMostSatIn = 256;
// Past this many nothing more is taken out: a car could no longer be known when it comes back.
constexpr size_t kMostGone = 4096;

bool Near(const float a[3], const float b[3], float along) {
  return std::hypot(a[0] - b[0], a[2] - b[2]) <= along && std::fabs(a[1] - b[1]) <= kSameHeight;
}

}  // namespace

void CarsSatIn::Note(uint64_t a, uint64_t b, uint64_t model, const float place[3]) {
  const bool handle = a != 0 || b != 0;
  for (Car& car : cars_) {
    const bool same = handle ? car.a == a && car.b == b
                             : car.a == 0 && car.b == 0 && car.model == model && Near(car.place, place, kNearWhereItWas);
    if (!same) continue;
    car.model = model;
    for (int i = 0; i < 3; ++i) car.place[i] = place[i];
    return;
  }
  if (cars_.size() >= kMostSatIn) cars_.erase(cars_.begin());
  Car car;
  car.a = a;
  car.b = b;
  car.model = model;
  for (int i = 0; i < 3; ++i) car.place[i] = place[i];
  cars_.push_back(car);
}

bool CarsSatIn::Has(uint64_t a, uint64_t b, uint64_t model, const float place[3]) const {
  for (const Car& car : cars_) {
    if ((a != 0 || b != 0) && car.a == a && car.b == b) return true;
    if (model != 0 && car.model == model && Near(car.place, place, kNearWhereItWas)) return true;
  }
  return false;
}

void ParkedCars::BeginSweep() {
  ++sweep_;
  taken_ = 0;
}

ParkedStays ParkedCars::Ask(const ParkedCar& car) {
  const bool streets = car.population >= kStreetFirst && car.population <= kStreetLast;
  // An aircraft or boat of the place is counted in other ways too; a car that is not the street's is the character's or a script's.
  const bool the_places = car.in_the_way && car.belongs && car.population != kMission;
  if (car.model == 0 || !(streets || the_places)) return ParkedStays::kNotTheStreets;
  if (car.someone) return ParkedStays::kOccupied;
  if (car.belongs && !car.in_the_way) return ParkedStays::kBelongs;
  if (car.sat_in) return ParkedStays::kSatIn;
  if (car.under > kFarUnder) return ParkedStays::kFarUnder;
  for (Gone& gone : gone_) {
    // Two alike side by side in one sweep are two cars; one that is there in a later sweep has come back.
    if (gone.model != car.model || gone.sweep == sweep_ || !Near(gone.place, car.place, kSamePlace)) continue;
    if (!gone.back) ++came_back_;
    gone.back = true;
    return ParkedStays::kCameBack;
  }
  if (taken_ >= kParkedASweep || gone_.size() >= kMostGone) return ParkedStays::kEnough;
  Gone gone;
  gone.model = car.model;
  for (int i = 0; i < 3; ++i) gone.place[i] = car.place[i];
  gone.sweep = sweep_;
  gone_.push_back(gone);
  ++taken_;
  return ParkedStays::kGoes;
}

void ParkedCars::PutBack(uint64_t model, const float place[3]) {
  for (size_t i = gone_.size(); i-- > 0;) {
    if (gone_[i].model != model || gone_[i].back || !Near(gone_[i].place, place, kSamePlace)) continue;
    if (gone_[i].sweep == sweep_ && taken_ > 0) --taken_;   // its turn goes to another
    gone_.erase(gone_.begin() + static_cast<std::ptrdiff_t>(i));
    return;
  }
}

}  // namespace gta6d
