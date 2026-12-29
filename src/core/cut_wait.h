#pragma once

// The one wait of a video at a cut, before the first picture of the new view: for the inside of the building its camera is in
// (core/film_insides.h RoomWait) and for a place far away, both in the same time. Its light comes after that (core/light_rest.h).
// Nothing here touches the game.
//
// The game loads around its camera. After a leap of 3 km the street there is grey for seconds, trees are blobs and the ground is
// bare. A video waited for the place of its first picture alone, and had that in the first pictures of every other shot.

#include <algorithm>
#include <utility>

#include "core/film_insides.h"

namespace gta6d {

class CutWait : public RoomWait {
 public:
  static constexpr double kFar = 80.0;           // metres: what is nearer was loaded before the cut
  static constexpr double kGameBrings = 55.0;    // the game itself has the insides within this of its camera, and none further off
  static constexpr double kPeopleWithin = 50.0;  // metres from the camera: those of the film who may stand in one
  static constexpr double kLands = 3.0;          // seconds: a place's reads begin a moment after the camera is there
  static constexpr double kStirred = 0.5;        // seconds longer than that: something came in, and the light was that of a bare place
  static constexpr double kMostFar = 60.0;       // seconds, of one place ...
  static constexpr int kInVain = 2;              // ... and after so many on end that never came none is waited for in that video

  void Begin(bool goes_on) {
    RoomWait::Begin(goes_on);
    asked_ = -1;
    in_vain_ = 0;
    far_ = came_ = lit_ = false;
  }
  // The view has cut to a place `metres` from where it was, in this tick.
  void Cuts(double metres) {
    asked_ = in_vain_ < kInVain ? metres : -1;
    since_ = 0;
    far_ = false;
  }
  // Each tick of an export, `seconds` after the last. `room` and `comes` are RoomWait's. `there`: the game has read nothing much for
  // some seconds. `due`: a picture would be taken now. `people`: whether any of the film's are within kPeopleWithin of the camera,
  // asked once at a cut. Where they are and there is no inside at all yet, one may be on its way with its piece of the map, from
  // kGameBrings on: such a place is waited for as a far one is, until all of it is read and no longer, for most people stand in a
  // street. Whether the picture waits. `light` as RoomWait's: once, when all of it is over, if anything came in meanwhile.
  template <typename People, typename Light>
  bool Waits(const InsideNow& room, bool comes, bool there, double seconds, bool due, const People& people, const Light& light) {
    since_ += std::clamp(seconds, 0.0, kLongestTick);
    if (due && asked_ >= 0) {
      const double metres = std::exchange(asked_, -1.0);
      far_ = metres >= kFar || (metres >= kGameBrings && room.number == 0 && people());
    }
    const bool in_a_room = RoomWait::Waits(room, comes, seconds, due, [this] {
      came_ = true;
      return true;
    });
    if (!due) return false;
    if (far_ && since_ >= kLands && (there || since_ >= kMostFar)) {
      far_ = false;
      came_ = came_ || since_ >= kLands + kStirred;
      in_vain_ = there ? 0 : in_vain_ + 1;
    }
    if (in_a_room || far_) return true;
    if (std::exchange(came_, false)) lit_ = light();
    return false;
  }
  // A picture asked for now would wait.
  bool owes() const { return RoomWait::owes() || far_; }
  // It waits for a far place, and for longer than for any: the place loads.
  bool loads() const { return far_ && since_ >= kLands + kStirred; }
  bool far_off() const { return far_; }
  // How many far places on end were not there after the longest time.
  int in_vain() const { return in_vain_; }
  // The last wait that ended had the light begun anew.
  bool lit() const { return lit_; }

 private:
  double asked_ = -1;   // how far a cut went that no picture was due after yet; below 0 for none
  double since_ = 0;    // seconds since the last cut
  int in_vain_ = 0;
  bool far_ = false;    // the place is waited for
  bool came_ = false;   // something came in while a picture waited
  bool lit_ = false;
};

}  // namespace gta6d
