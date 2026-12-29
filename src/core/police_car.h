#pragma once

// A police car nobody sits in, with its people out of it and standing by. Parked cars are the world's and stay out of a
// recording (plugin/record.h); this one is of the scene, and the game takes it away when the character goes. It is known by
// its engine, which its people leave running, and by them.
// Nothing here knows the game.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

namespace gta6d {

// The police by the group of their model in data/peds.txt.
inline bool IsPoliceGroup(std::string_view group) { return group == "Police & Law" || group == "SWAT & Tactical"; }

// Whether a vehicle drives, somebody at its wheel or nobody: the game takes the people out of the traffic nobody looks at and drives it
// on. What stands may shake, and settles on its springs.
inline bool Moves(float metres_a_second) { return metres_a_second > 0.5f; }

inline constexpr float kLeftCarWithin = 80.0f;    // metres from the person's character, or from the picture
inline constexpr float kOfficerWithin = 15.0f;    // metres from the car
// A road block has a dozen: so many are followed at a time beside those somebody drove, each at what a vehicle costs a tick.
inline constexpr size_t kMostLeftCars = 10;

inline bool StandsBy(const float car[3], const float officer[3]) {
  return std::hypot(officer[0] - car[0], officer[1] - car[1], officer[2] - car[2]) <= kOfficerWithin;
}

// What there is to say of a vehicle with nobody at its wheel. `runs`: the game said that its engine does; not when it did not
// answer. `disturbed`: it was damaged, moved from its parked place, or blew up during the take.
struct LeftCar {
  float away = 0;
  bool officer = false;     // one of the police who are followed stands by it (StandsBy)
  bool runs = false;
  bool disturbed = false;   // a parked car that was shot, pushed, damaged, or blown up
  bool hit = false;         // ... and the person's own vehicle was knocked beside it just then (core/ran_into.h KnockWatch)
};
// Whether one with nobody at its wheel that is followed from now on stood where it was first seen all the time before (OtherTrack::stood),
// at `metres_a_second` now. `watched`: it stood when it was first seen, some time ago. A trailer came there behind something.
inline bool StoodAllAlong(bool watched, float metres_a_second, bool train_or_trailer) {
  return !train_or_trailer && (watched || !Moves(metres_a_second));
}
// The cars with nobody in them that are followed: those left or disturbed, and those the person only aimed at. An aim goes over a
// whole street of them: they have places of their own, or there was none for the one that is hit.
struct EmptyCars {
  size_t left = 0, aimed = 0;
};
inline constexpr size_t kMostAimedCars = 10;
inline constexpr float kParkedMoved = 0.35f;         // metres from its initial parked position
inline constexpr float kParkedDamageDelta = 0.02f;   // increase in damage or deformation (0..1)
inline constexpr size_t kMostParkedWatched = 64;     // nearby parked cars tracked for disturbance

// A parked car as it was when it was first seen, or is now.
struct ParkedLook {
  float at[3] = {};
  bool damage_known = false;   // the game said how damaged it is: it does not always
  float damage = 0, dents = 0;
  bool glass = false;          // a window is broken
  bool wreck = false;
};
// Whether something happened to it since. Where the first look had no damage of it, the first that has one says how it was.
inline bool ParkedDisturbed(ParkedLook* was, const ParkedLook& now) {
  if (!was->wreck && now.wreck) return true;
  if (now.damage_known && was->damage_known) {
    if (now.damage > was->damage + kParkedDamageDelta || now.dents > was->dents + kParkedDamageDelta || (now.glass && !was->glass)) return true;
  } else if (now.damage_known) {
    was->damage_known = true;
    was->damage = now.damage;
    was->dents = now.dents;
    was->glass = now.glass;
  }
  return std::hypot(now.at[0] - was->at[0], now.at[1] - was->at[1], now.at[2] - was->at[2]) > kParkedMoved;
}

inline bool FollowsLeftCar(const LeftCar& car, const EmptyCars& followed) {
  return car.away <= kLeftCarWithin && ((car.officer && car.runs) || car.disturbed) &&
         (followed.left < kMostLeftCars || (car.disturbed && car.hit));
}
// Whether one of the street that moves with nobody at its wheel is left to that rule: it was `hit` where it stood
// (core/street_watch.h kPushedUpTo), it is `watched`, as the rule goes by how it was, and there is room. Else it is followed at once, as
// the traffic is.
inline bool LeftToTheParked(bool hit, bool watched, float away, const EmptyCars& followed) {
  return hit && watched && away <= kLeftCarWithin && followed.left < kMostLeftCars;
}
// `vehicles`: how many are followed at all, of `most`.
inline bool FollowsAimedCar(float away, const EmptyCars& followed, size_t vehicles, size_t most) {
  return away <= kLeftCarWithin && followed.aimed < kMostAimedCars && vehicles < most;
}

// So that a recording does not fill the memory, nobody new is followed once everybody in it has so many `samples` together. A chase may
// begin only after that: the police, who sits in their cars and who fights the person (`of_the_chase`) come in until there are twice
// as many.
inline bool RoomInTheRecording(size_t samples, size_t most, bool of_the_chase) { return samples < (of_the_chase ? 2 * most : most); }
// Of the traffic one that is far off (core/followed_places.h kCameNear) comes in only until it is half full: there are always some down
// the street, for as long as they are within reach, and who drives by the person later had no room for them.
inline bool RoomForAFarOne(size_t samples, size_t most) { return samples < most / 2; }
// Whether who is on `seat` of a followed vehicle (core/ride.h) is followed too. Far off nobody sees them: that somebody drives it is told
// by what model they are alone (core/recorded_scene.h OtherTrack::driver_kit). The police get out of theirs there, and come on foot.
inline bool FollowsWhoIsIn(bool far_off, bool police, int seat) { return !far_off || (police && seat == 0); }

// One of the parked cars that are watched, kMostParkedWatched of them.
struct WatchedParked {
  bool there = true;       // the game has it yet
  bool followed = false;   // it is in the recording by now
  float away = 0;
};
// Which of them go, by their place in the list, so that one `away` metres off is watched too: those there is nothing to watch of
// any more, or that were left behind; else the farthest one, for a nearer one. None: there is no place for it.
inline std::vector<size_t> ParkedGivesWay(const std::vector<WatchedParked>& watched, float away) {
  constexpr float kLeftBehind = kLeftCarWithin + 20.0f;   // metres; one at the edge is not dropped and seen anew in turn
  std::vector<size_t> out;
  size_t farthest = 0;
  for (size_t i = 0; i < watched.size(); ++i) {
    if (!watched[i].there || watched[i].followed || watched[i].away > kLeftBehind) out.push_back(i);
    if (watched[i].away > watched[farthest].away) farthest = i;
  }
  if (out.empty() && !watched.empty() && watched[farthest].away > away) out.push_back(farthest);
  return out;
}

// One so near is looked at each time: the window somebody breaks to get in is to break in the film when they do.
inline constexpr float kParkedAtHand = 4.0f;   // metres
// Of `size` cars so many are looked at for damage at a time, one after the other: whether the one of `rank` is this time.
struct ParkedTurn {
  static constexpr size_t kEach = 8;
  size_t from = 0;
  bool Has(size_t rank, size_t size) const { return size <= kEach || (rank + size - from % size) % size < kEach; }
  void Next(size_t size) { from = size <= kEach ? 0 : (from + kEach) % size; }
};

// The explosions of the last moments, for the parked cars beside them. What one did to a car that neither moved nor burnt shows in its
// damage alone, and in a full street its turn for that came up to a second later: its tyres burst long after the blast. So one beside
// an explosion is looked at in the tick after it, and at each look for a while.
class BlastsBeside {
 public:
  static constexpr double kShowsWithin = 1.0;   // seconds
  static constexpr float kReaches = 20.0f;      // metres

  void Add(double now, const float at[3]) {
    blasts_.push_back({now, {at[0], at[1], at[2]}});
    fresh_ = true;
  }
  // Whether there was one since this was asked last. Forgets those that are over.
  bool Fresh(double now) {
    const auto over = [now](const Blast& blast) { return now - blast.seconds > kShowsWithin; };
    blasts_.erase(std::remove_if(blasts_.begin(), blasts_.end(), over), blasts_.end());
    return std::exchange(fresh_, false);
  }
  // Whether the damage of a car at `at` is asked for now, whatever its turn.
  bool Beside(const float at[3], double now) const {
    return std::any_of(blasts_.begin(), blasts_.end(), [&](const Blast& blast) {
      return now - blast.seconds <= kShowsWithin && std::hypot(at[0] - blast.at[0], at[1] - blast.at[1], at[2] - blast.at[2]) <= kReaches;
    });
  }

 private:
  struct Blast {
    double seconds = 0;
    float at[3] = {};
  };
  std::vector<Blast> blasts_;
  bool fresh_ = false;
};

}  // namespace gta6d
