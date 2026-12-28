#pragma once

// A police car nobody sits in, with its people out of it and standing by. Parked cars are the world's and stay out of a
// recording (plugin/record.h); this one is of the scene, and the game takes it away when the character goes. It is known by
// its engine, which its people leave running, and by them.
// Nothing here knows the game.

#include <cmath>
#include <cstddef>
#include <string_view>

namespace gta6d {

// The police by the group of their model in data/peds.txt.
inline bool IsPoliceGroup(std::string_view group) { return group == "Police & Law" || group == "SWAT & Tactical"; }

inline constexpr float kLeftCarWithin = 80.0f;    // metres from the person's character, or from the picture
inline constexpr float kOfficerWithin = 15.0f;    // metres from the car
// A road block has a dozen: so many are followed at a time beside those somebody drove, each at what a vehicle costs a tick.
inline constexpr size_t kMostLeftCars = 10;

inline bool StandsBy(const float car[3], const float officer[3]) {
  return std::hypot(officer[0] - car[0], officer[1] - car[1], officer[2] - car[2]) <= kOfficerWithin;
}

// What there is to say of a vehicle with nobody at its wheel. `runs`: the game said that its engine does; not when it did not
// answer. `disturbed`: it was aimed at, damaged, moved from its parked place, or blew up during the take.
struct LeftCar {
  float away = 0;
  bool officer = false;     // one of the police who are followed stands by it (StandsBy)
  bool runs = false;
  bool disturbed = false;   // a parked car that was shot, aimed at, pushed, damaged, or blown up
};
inline constexpr float kParkedMoved = 0.35f;         // metres from its initial parked position
inline constexpr float kParkedDamageDelta = 0.02f;   // increase in damage or deformation (0..1)
inline constexpr size_t kMostParkedWatched = 64;     // nearby parked cars tracked for disturbance

inline bool ParkedDisturbed(const float was_at[3], const float now_at[3], float was_damage, float now_damage, float was_dents, float now_dents,
                            bool was_glass, bool now_glass, bool was_wreck, bool now_wreck, bool aimed) {
  if (aimed) return true;
  if (!was_wreck && now_wreck) return true;
  if (now_damage > was_damage + kParkedDamageDelta || now_dents > was_dents + kParkedDamageDelta) return true;
  if (!was_glass && now_glass) return true;
  return std::hypot(now_at[0] - was_at[0], now_at[1] - was_at[1], now_at[2] - was_at[2]) > kParkedMoved;
}

inline bool FollowsLeftCar(const LeftCar& car, size_t followed) {
  return car.away <= kLeftCarWithin && ((car.officer && car.runs) || car.disturbed) && followed < kMostLeftCars;
}

}  // namespace gta6d
