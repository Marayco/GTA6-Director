#pragma once

// Whom a recording follows when more people are near than there are places: the nearest, but nobody loses a place to one
// who is only a little nearer, for every change is a gap in how someone moved. Who still is as the room for it runs out, and
// how long that lasts. And when the next pose of one is due.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace gta6d {

inline constexpr float kFollowNearer = 1.5f;    // so many times nearer ...
inline constexpr float kFollowMetres = 2.0f;    // ... and so much more takes another's place

// Metres added to the distance of those who come last: any of them loses a place to anybody else, however near it is.
inline constexpr float kFollowLast = 1000.0f;

// `distance`: metres of each, below 0 for one who cannot be followed. `has`: the place each has had up to now, or -1.
// Gives the place each has from now on, or -1. `at_once`: how many of the places may be taken now, below 0 all of them; the
// farthest go when more have one.
std::vector<int> PlacesOfTheNearest(const std::vector<float>& distance, const std::vector<int>& has, int places, int at_once = -1);

// How far somebody is for that. One of the street is not followed while they sit in a vehicle (the game poses them there);
// one who goes with the person (core/recorded_scene.h OtherTrack::with) is always the nearest, on a seat too. Animals come
// after all people, but for one that falls or lies dead: a dozen birds at the person's feet were followed and nobody around.
inline float DistanceToFollow(bool seated, bool with, float distance, bool animal = false, bool limp_or_dead = false) {
  return with ? 0.0f : seated ? -1.0f : animal && !limp_or_dead ? distance + kFollowLast : distance;
}

// How many may be followed at once with `bytes` taken of the `limit` there is room for. A recording that is full has no
// movement of anybody from there on, the person's own neither, so there are fewer as it fills up: those over kFollowCrowd give
// way early, one after the other, but nobody of these before the room is nearly gone. Whoever loses their place in the middle
// of a scene goes on in the film with a walk that is not theirs.
inline constexpr int kFollowCrowd = 12, kFollowAtLeast = 4;
inline constexpr double kFollowAllUntil = 0.35, kFollowCrowdFrom = 0.45, kFollowCrowdUntil = 0.85;   // of the room
int FollowedAtOnce(uint64_t bytes, uint64_t limit, int most);   // `bytes`: of TakenByTheCrowd

// The last part of the room is not for them. In a full street it was gone after some ten minutes, on a PC with little memory
// after three, and with it how the person themselves moved. So the movement of the street ends first, as that of anybody who is
// followed no longer, and the person and the other lead go on alone until nothing is left. Who goes with them takes as much
// room as they do, and may be a bus full: those have half of the last part.
inline constexpr double kFollowLeadsFrom = 0.9, kFollowWithUntil = 0.95;   // of the room
enum class RoomFor { Everybody, WhoIsWith, Leads };
// `had`: for whom it was up to now. It never goes back, though a track that is given up leaves some room: people would be
// followed for a moment and lost again.
RoomFor RoomIsFor(uint64_t bytes, uint64_t limit, RoomFor had);
// Who somebody is for it: until when they are followed.
inline RoomFor FollowedUntil(bool with, bool lead) { return lead ? RoomFor::Leads : with ? RoomFor::WhoIsWith : RoomFor::Everybody; }
// How far one beside the person is for a place then, of their DistanceToFollow: below 0 for one whose movement ends. With fewer
// places than there are people who go with the person a lead takes that of any of them.
inline constexpr float kBehindTheLeads = 3;   // metres
inline float DistanceWhile(RoomFor room, bool with, bool lead, float distance) {
  if (room > FollowedUntil(with, lead)) return -1.0f;
  return room == RoomFor::Everybody || lead ? distance : kBehindTheLeads;
}

// How fast a count of bytes grew lately. It grows when a block of poses is whole, twice a second or less for each who is followed,
// and is taken from one of those moments to another: up to now it would fall until the next one and jump back with it.
class Pace {
 public:
  // In each tick; `now`: seconds.
  void Add(double now, uint64_t bytes) {
    const bool paused = seen_ - last_.at > kLeast;
    seen_ = now;
    if (last_.at >= 0 && bytes == last_.bytes) return;
    last_ = {now, bytes};
    if (from_.at < 0 || paused) from_ = next_ = last_;
    else if (now - next_.at >= kOver) from_ = std::exchange(next_, last_);
  }
  // Bytes; 0 when it grows no more, below 0: not known yet.
  double ASecond() const {
    if (seen_ - last_.at > kLeast) return 0;
    if (last_.at - from_.at < kLeast) return -1;
    return last_.bytes > from_.bytes ? static_cast<double>(last_.bytes - from_.bytes) / (last_.at - from_.at) : 0;
  }

  static constexpr double kOver = 60, kLeast = 5;   // seconds; the first is longer than a fight, in which a pose takes four times as much

 private:
  struct Mark {
    double at = -1;
    uint64_t bytes = 0;
  };
  Mark from_, next_, last_;
  double seen_ = -1;
};

// What the tracks of a recording have taken: all there are, and since it began those of who goes with the person and the leads'.
struct RoomTaken {
  uint64_t all = 0, with = 0, leads = 0;
};
// How long the room lasts for the leads: until its last part everybody takes of it, then those who go with them, then they alone.
class RoomLasts {
 public:
  void Add(double now, const RoomTaken& taken) {   // in each tick
    all_.Add(now, taken.all);
    with_.Add(now, taken.with);
    leads_.Add(now, taken.leads);
  }
  // Seconds; below 0: not known, for want of poses of the leads or yet.
  double Left(uint64_t bytes, uint64_t limit, RoomFor room) const;

 private:
  Pace all_, with_, leads_;
};
// What the person is told of that while they record, in tens of seconds, a minute and a half before the end. Once it is said it
// stays: with what is left a little more or less from one block of poses to the next it would come and go.
class LeftSaid {
 public:
  // `left`: of RoomLasts::Left. Seconds; 0: nothing is said.
  int Of(double left);

  static constexpr double kBefore = 90, kTakenBack = 120;   // seconds left: it is said from the one, and no more from the other on
  static constexpr int kStep = 10;                          // ... and a number goes up when it is wrong by more than this

 private:
  int said_ = 0;
};
// What they are told when it is recorded: until when the people around had a movement and until when the leads, seconds, below 0
// for one that did not end. Empty when none did.
std::string HowLongTheyMoved(double others_until, double leads_until);

// Whether a pose is read off the skeleton itself, the game not having handed one over: always of a limp body, and after a few
// ticks without a pose of one the person plays and of one who is dead or down (OtherSample::down), whom the game leaves
// lying without posing them any more.
inline constexpr int kFollowWithout = 3;
inline bool ReadOffTheSkeleton(bool limp, bool played, bool dead_or_down, int without) {
  return limp || ((played || dead_or_down) && without > kFollowWithout);
}

// When the next pose of somebody is due, for as many a second as there are to be whatever the game's frames last. What they
// are apart is counted from when one was due and not from when it came: with frames of 27.5 ms and poses 27.8 ms apart, each
// second one was left out for the third of a millisecond it came early.
class PoseDue {
 public:
  // `at`: the moment of the pose there is, `tick`: how long a frame lasts, `apart`: from one pose to the next, all seconds.
  bool Wants(double at, double tick, double apart) const {
    return last_ < 0 || (at > last_ && due_ - at <= kEarly * std::clamp(tick, 0.0, apart));
  }
  void Took(double at, double tick, double apart) {
    const double late = at - due_;
    // A little late is no reason to have the next one sooner: at twice the poses' frames each second frame has one.
    const bool afresh = last_ < 0 || late > apart || (late > 0 && late < kLittle * std::clamp(tick, 0.0, apart));
    due_ = (afresh ? at : due_) + apart;
    last_ = at;
  }
  double last() const { return last_; }   // below 0: none yet

  static constexpr double kEarly = 0.5, kLittle = 0.4;   // of a frame

 private:
  double last_ = -1, due_ = 0;
};

// How many have a track while the recording runs, with `bytes` of the room taken; for one more the shortest goes. A film keeps
// that of fewer (core/body_file.h kBodyMostTracks), but whom it has is known at the end, and 366 and 581 people were counted in
// two recordings: with 128 tracks some of those who are in the film had lost theirs. So many may have one while there is room.
// All along they would fill it in ten minutes in a crowd that changes, where fewer have not after twenty.
inline constexpr size_t kTracksWithRoom = 384, kTracksWithoutRoom = 128;
inline constexpr double kTracksWithRoomUntil = 0.5;   // of the room, and kTracksWithoutRoom from kFollowCrowdUntil on
size_t TracksAtMost(uint64_t bytes, uint64_t limit);
// How much of the room counts for how many are followed at once (FollowedAtOnce), of the bytes each track has: that of the
// kTracksWithoutRoom largest. The others are given up as it fills up, and are no reason to follow fewer until then.
uint64_t TakenByTheCrowd(std::vector<size_t> tracks);

// A film keeps the movement of a limited number of people, and on a long way through a busy street more than that get a
// place for a while.
struct TrackWorth {
  bool cast = false;     // the person's character, one who goes with them or who matters to the scene: never given up for one of the street
  bool free = true;      // has no place now and nothing on its way to it: may be given up at once
  size_t samples = 0;
  int in_film = -1;      // of one who comes into the film: how soon they are to have it, the smallest first; -1: they do not
  bool rides = false;    // was in a vehicle: a film has the people of those it has, and a driver is on foot for a few seconds
};
// Which of them to give up for a new one: of those that are free, not of the cast, the one with the fewest samples, and none who
// was in a vehicle before all others. -1: none.
int TrackToGiveUp(const std::vector<TrackWorth>& tracks);
// Which of them a film keeps, in their order: those who are in it first, then the cast, then those with the most samples.
std::vector<size_t> TracksToKeep(const std::vector<TrackWorth>& tracks, size_t most);

}  // namespace gta6d
