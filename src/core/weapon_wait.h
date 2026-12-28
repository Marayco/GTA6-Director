#pragma once

// A film's weapon on its way into somebody's hand: when the game is told of it again, when it is given up for this seat, and
// how often a standing world runs for it.
//
// Told to put a weapon in a hand the game does it, or does nothing and says nothing: a rifle on a driver's seat it never
// takes there (seen 2026-12-28; the grenade, the sticky bomb and the pistol it had there at once, with the world standing).
// So for one weapon asked for, a paused film's world runs once for somebody on a seat and a few times for one on foot, and
// then stands, whatever came of it. Only while a place is still read in, or for a picture that is being made, is one on
// foot waited for as long as it takes (kStillComesMs).

#include <cstdint>

namespace gta6d {

class WeaponWait {
 public:
  static constexpr int kNoSeat = -1000;               // on foot; else the number of the seat
  static constexpr int kRunsOnASeat = 1, kRunsOnFoot = 3;
  // The game puts a weapon in the hand once it has read the weapon and its moves in: 0.3 to 1 s, and 3 to 18 s while it is
  // still reading the place in around the camera, however often it is told (12 films opened, 2026-12-22).
  static constexpr uint64_t kTellAgainMs = 5000;
  static constexpr uint64_t kFirstTellAgainMs = 400;   // once, for one that was dropped with what they did as it was told
  // For so long it is waited for all the time, and then for a moment each time it is told again.
  static constexpr uint64_t kComesWithinMs = 25000;
  static constexpr uint64_t kStillComesMs = 120000;
  static constexpr uint64_t kLooksAgainMs = 600;
  // What the game takes on a vehicle's seat is in the hand at once. What is not by then it does not take there: it does
  // nothing and leaves in the hand what was in it.
  static constexpr uint64_t kSeatTakesMs = 1500;

  enum class Do {
    Nothing,
    Tell,    // the game is told to put it in the hand
    Empty,   // it does not take it on this seat: the hand is emptied, for what is in it is of another moment of the film
  };

  // Each tick, before the others: what the hand is to hold, 0 for nothing, and the seat they are on. Another weapon, another
  // seat, or getting in or out, is a new wait: what one seat refused the next may take, and on foot the game takes it.
  // True when it is one.
  bool Asks(unsigned weapon, int seat) {
    if (known_ && weapon == weapon_ && seat == seat_) return false;
    known_ = true;
    weapon_ = weapon;
    seat_ = seat;
    ran_ = 0;
    told_at_ = again_at_ = 0;
    told_twice_ = refused_ = false;
    return true;
  }
  // The game was told of it now, for the first time.
  void Told(uint64_t now) {
    told_at_ = again_at_ = now;
    told_twice_ = false;
  }
  // Something else has their hands: looked at once they are free again.
  void HandsTaken() { told_at_ = 0; }
  // Now and then, with the hands free: whether the weapon is in the hand, and whether they have it on them.
  Do Look(uint64_t now, bool in_the_hand, bool on_them) {
    if (in_the_hand) {
      told_at_ = 0;
      refused_ = false;
      return Do::Nothing;
    }
    if (seat_ != kNoSeat && !refused_ && told_at_ && now - told_at_ >= kSeatTakesMs) {
      refused_ = true;   // told again all the same, now and then
      again_at_ = now;
      return Do::Empty;
    }
    if (!on_them || now - again_at_ < (told_at_ && !told_twice_ ? kFirstTellAgainMs : kTellAgainMs)) return Do::Nothing;
    again_at_ = now;
    told_twice_ = told_at_ != 0;
    if (!told_at_) told_at_ = now;
    return Do::Tell;
  }
  // The world stands: whether it is to run now for the weapon, which counts as one time. `being_given`: it is not on them
  // yet. `awaited`: a place is read in, or a picture waits for it.
  bool Runs(uint64_t now, bool being_given, bool awaited) {
    if (!being_given) {
      if (!told_at_) return false;
      const uint64_t waited = now - told_at_;
      if (waited >= kComesWithinMs && (waited >= kStillComesMs || now - again_at_ >= kLooksAgainMs)) return false;
    }
    const bool sits = seat_ != kNoSeat;
    if (awaited && (being_given || !sits)) return true;
    if (ran_ >= (sits ? kRunsOnASeat : kRunsOnFoot)) return false;
    ++ran_;
    return true;
  }
  // When the game was first told, 0 once it was seen in the hand.
  uint64_t told_at() const { return told_at_; }
  bool told_twice() const { return told_twice_; }
  int ran() const { return ran_; }

 private:
  bool known_ = false;
  unsigned weapon_ = 0;
  int seat_ = kNoSeat;
  int ran_ = 0;
  uint64_t told_at_ = 0, again_at_ = 0;
  bool told_twice_ = false;   // ... again so soon after the first time (kFirstTellAgainMs)
  bool refused_ = false;      // the game does not take it on this seat
};

}  // namespace gta6d
