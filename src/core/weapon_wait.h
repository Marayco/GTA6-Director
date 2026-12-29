#pragma once

// A film's weapon on its way into somebody's hand: when the game is told of it again, when it is given up for this seat, and
// how often a standing world runs for it.
//
// Told to put a weapon in a hand the game does it, or does nothing and says nothing: a rifle on a driver's seat it did not
// take there with a grenade in the hand (seen 2026-12-28; the grenade, the sticky bomb and the pistol it had there at once,
// with the world standing), and in another ride it took it in 0.2 to 0.9 s. So for one coming of a weapon a paused film's
// world runs twice at the most for somebody on a seat and a few times for one on foot, and then stands, whatever came of it.
// Only while a place is still read in, or for a picture that is being made, is one on foot waited for as long as it takes
// (kStillComesMs). For a picture somebody on a seat is waited for until both times are over (Owes).
//
// Whether it is in the hand is asked of core/gun_place.h HasCome. The game only wants it there from the moment it was told: a rifle
// was there 38 s after a film had been opened (2026-12-28), and every shot until then had gone out of an empty hand.

#include <cstdint>
#include <string>
#include <utility>

namespace gta6d {

class WeaponWait {
 public:
  static constexpr int kNoSeat = -1000;               // on foot; else the number of the seat
  static constexpr int kRunsOnASeat = 1, kRunsOnFoot = 3;
  // Seconds of the world's time for each, and on a seat for the one after the hand was emptied: the last there is.
  static constexpr float kRunSeconds = 0.5f, kLastOnASeatSeconds = 1.0f;
  // The game puts a weapon in the hand once it has read the weapon and its moves in: 0.3 to 1 s, and 3 to 18 s while it is
  // still reading the place in around the camera, however often it is told (12 films opened, 2026-12-22).
  static constexpr uint64_t kTellAgainMs = 5000;
  static constexpr uint64_t kFirstTellAgainMs = 400;   // once, for one that was dropped with what they did as it was told
  // For so long it is waited for all the time, and then for a moment each time it is told again.
  static constexpr uint64_t kComesWithinMs = 25000;
  static constexpr uint64_t kStillComesMs = 120000;
  static constexpr uint64_t kLooksAgainMs = 600;
  // What the game takes on a vehicle's seat is in the hand within a second. What is not by then it does not take there, or
  // not with that in the hand: it does nothing and leaves in it what was in it. A second of the world's time too: in a video
  // that second of the clock is a few pictures. Where the world stands for good the clock alone counts (Runs).
  static constexpr uint64_t kSeatTakesMs = 1500;
  static constexpr double kSeatTakesSeconds = 1.0;

  enum class Do {
    Nothing,
    Tell,    // the game is told to put it in the hand
    Empty,   // it does not take it on this seat: the hand is emptied, for what is in it is of another moment of the film,
             // and the game is told once more soon after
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
    told_at_ = first_told_ = again_at_ = 0;
    told_twice_ = refused_ = empty_told_ = seen_ = on_them_ = waited_out_ = false;
    stood_at_ = -1;
    return true;
  }
  // The game was told of it now, for the first time. `world`: the seconds the world has run so far.
  void Told(uint64_t now, double world) {
    told_at_ = again_at_ = now;
    if (first_told_ == 0) first_told_ = now;
    told_world_ = world;
    told_twice_ = false;
    stood_at_ = -1;
    on_them_ = true;
  }
  // One that has not come yet is waited for from now on, as if it was told now: a picture is about to be made, they come into
  // the picture, or the moment is held no longer in which the world was not to run for it. The time before does not count, for
  // the world may have stood in it. Once for each such time.
  void Anew(uint64_t now, double world) {
    if (told_at_) Told(now, world);
  }
  // Something else has their hands: looked at once they are free again. One that was in the hand is a new coming then, told
  // at once and with its times of the world. One the game itself put away is not: with that a paused world would run again
  // and again.
  void HandsTaken() {
    told_at_ = first_told_ = 0;
    if (!std::exchange(seen_, false)) return;
    ran_ = 0;
    again_at_ = 0;
    empty_told_ = false;
  }
  // Now and then, with the hands free: whether the weapon is in the hand, and whether they have it on them.
  Do Look(uint64_t now, double world, bool in_the_hand, bool on_them) {
    on_them_ = in_the_hand || on_them;
    if (in_the_hand) {
      told_at_ = first_told_ = 0;
      refused_ = waited_out_ = false;
      seen_ = true;
      return Do::Nothing;
    }
    // It stood when it was last asked to run, and has not run since: played on, it is by the world's time again.
    const bool stands = stood_at_ >= 0 && world <= stood_at_ + kSameWorld;
    if (seat_ != kNoSeat && !refused_ && told_at_ && now - told_at_ >= kSeatTakesMs && (stands || world - told_world_ >= kSeatTakesSeconds)) {
      refused_ = told_twice_ = true;
      // Told again soon, and then now and then. Below 0 on a PC just started it goes round, and so does what is taken from it.
      again_at_ = now - (kTellAgainMs - kFirstTellAgainMs);
      return Do::Empty;
    }
    if (!on_them || now - again_at_ < (told_at_ && !told_twice_ ? kFirstTellAgainMs : kTellAgainMs)) return Do::Nothing;
    again_at_ = now;
    told_twice_ = told_at_ != 0;
    if (refused_) empty_told_ = true;
    if (!told_at_) {
      told_at_ = first_told_ = now;
      told_world_ = world;
      stood_at_ = -1;
    }
    return Do::Tell;
  }
  // The world stands: for how many seconds it is to run now for the weapon, which counts as one time; 0: it is not.
  // `being_given`: it is not on them yet. `awaited`: a place is read in, or a picture waits for it. `for_good`: it stands until
  // something asks it to run, and not between two pictures of a video or while a place is read in.
  float Runs(uint64_t now, double world, bool being_given, bool awaited, bool for_good) {
    if (!being_given) {
      if (!told_at_) return 0;
      const uint64_t waited = now - told_at_;
      if (waited >= kComesWithinMs && (waited >= kStillComesMs || now - again_at_ >= kLooksAgainMs)) return 0;
    }
    const bool sits = seat_ != kNoSeat;
    if (awaited && (being_given || !sits)) return kRunSeconds;
    const bool last_on_the_seat = sits && empty_told_;
    if (ran_ >= (last_on_the_seat ? kRunsOnASeat + 1 : sits ? kRunsOnASeat : kRunsOnFoot)) {
      if (for_good) stood_at_ = world;
      return 0;
    }
    // The last on foot is for the second time it is told: on a fast PC the ones before it are over by then.
    if (!sits && !being_given && !told_twice_ && ran_ == kRunsOnFoot - 1) return 0;
    ++ran_;
    return last_on_the_seat ? kLastOnASeatSeconds : kRunSeconds;
  }
  // For a picture that is about to be made, in a world that stands for good: somebody on a seat has the weapon on them and
  // not in the hand, and what there is to try for it is not over: some three seconds. One the seat refused before is not
  // waited for again, nor one that was told so long ago that the world runs for it no more (Runs).
  bool Owes(uint64_t now) const {
    return seat_ != kNoSeat && told_at_ != 0 && now - told_at_ < kStillComesMs && on_them_ && !(empty_told_ && ran_ > kRunsOnASeat);
  }
  // Whether what is about to begin waits for it: it was told and is not in the hand, or is still being given to them. On a seat
  // for as long as Owes says. For a `picture` kStillComesMs at the most: one that has not come by then is not waited for again,
  // by the next picture nor by a film that is played, until it was in the hand.
  bool Awaited(uint64_t now, bool being_given, bool picture) {
    if (weapon_ == 0 || waited_out_) return false;
    if (being_given) return true;
    if (seat_ != kNoSeat) return Owes(now);
    if (picture && told_at_ && now - told_at_ >= kStillComesMs) waited_out_ = true;
    return told_at_ != 0 && !waited_out_;
  }
  unsigned asked() const { return weapon_; }                  // what the hand is to hold
  bool in_the_hand() const { return seen_ && told_at_ == 0; }   // at the last look
  // When the game was told, or it was waited for anew; 0 once it was seen in the hand. And when it was told first (Anew).
  uint64_t told_at() const { return told_at_; }
  uint64_t first_told() const { return first_told_; }
  bool told_twice() const { return told_twice_; }
  int ran() const { return ran_; }

 private:
  static constexpr double kSameWorld = 0.01;   // seconds
  bool known_ = false;
  unsigned weapon_ = 0;
  int seat_ = kNoSeat;
  int ran_ = 0;
  uint64_t told_at_ = 0, first_told_ = 0, again_at_ = 0;
  double told_world_ = 0;     // the world's seconds at told_at_
  bool told_twice_ = false;   // ... again so soon after the first time (kFirstTellAgainMs)
  bool refused_ = false;      // the game does not take it on this seat, or did not with what was in the hand
  bool empty_told_ = false;   // ... and was told again since the hand was emptied
  bool seen_ = false;         // it was in the hand since something else last had them
  bool on_them_ = false;      // they have it, in the hand or not
  bool waited_out_ = false;   // a picture waited for it as long as it does, and it did not come
  double stood_at_ = -1;      // the world's seconds when it stood last and did not run for it any more; below 0: it has not
};

// How often the game is asked for a weapon somebody is to have on them. One it does not put there is asked for a few times and
// then given up. One that was on them and was lost again, by a fall, a scene or in each round of a loop, is given anew each time.
class WeaponGives {
 public:
  static constexpr int kMost = 4;
  static constexpr uint64_t kOnThemForMs = 1000;   // so long on them: it has come, and what is asked for after that is another giving
  static constexpr uint64_t kLostForMs = 500;      // and so long not: they have lost it
  int count() const { return count_; }
  bool May() const { return count_ < kMost; }
  void Given() {
    ++count_;
    on_since_ = off_since_ = 0;
  }
  // Now and then, once it was found on them: whether it is on them. True when they have lost it.
  bool Look(uint64_t now, bool on_them) {
    if (on_them) {
      off_since_ = 0;
      if (on_since_ == 0) on_since_ = now;
      if (now - on_since_ >= kOnThemForMs) count_ = 0;
      return false;
    }
    on_since_ = 0;
    if (off_since_ == 0) off_since_ = now;
    return now - off_since_ >= kLostForMs;
  }

 private:
  int count_ = 0;
  uint64_t on_since_ = 0, off_since_ = 0;
};

// A film paused as it played is held as the game had it, and its world does not run for a weapon of that moment: whoever is
// in mid stride would walk on. One the person has chosen for an actor since is what they want to see now.
class ChosenWeapon {
 public:
  // Each tick, with the weapon chosen for the actor (Item::weapon), empty for none: whether it is held, and was chosen in the
  // hold. The one it had before too, once another was chosen: that other is in the hand.
  bool InTheHold(bool holding, const std::string& weapon) {
    if (!holding) {
      before_ = weapon;
      changed_ = false;
    } else if (weapon != before_) {
      changed_ = true;
    }
    return holding && changed_ && !weapon.empty();
  }

 private:
  std::string before_;     // the one it had as the hold began; none for an actor put in the film since
  bool changed_ = false;   // it had another in the hold
};

}  // namespace gta6d
