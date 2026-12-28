#pragma once

// A vehicle looked at now and then while a recording is made: when it blew up.
//
// The game calls one dead that burnt out, and also one whose engine has drowned: it sank, or stood in the shallows. A drowned
// one can still be blown up, or drive out of the water and be blown up there, so it is looked at until it has burnt out.

namespace gta6d {

class WreckLook {
 public:
  static constexpr double kWholeWithin = 2.0;   // seconds: one not looked at for longer blew up while it was away, nobody knows when

  enum class Found {
    Nothing,
    Drowned,   // its engine has, now or before it was first looked at
    BlewUp,    // just now
    Burnt,     // it was burnt out when it came, or while nobody looked
  };

  // It is known to have been whole then: looked at by somebody else before.
  void WholeAt(double now) { whole_ = now; }
  // `dead`, `burnt`: what the game calls it now. Each of the others than Nothing comes once.
  Found Look(double now, bool dead, bool burnt) {
    if (burnt_) return Found::Nothing;
    if (burnt) {
      burnt_ = true;
      return whole_ >= 0 && now - whole_ <= kWholeWithin ? Found::BlewUp : Found::Burnt;
    }
    whole_ = now;   // but for its engine
    if (!dead || drowned_) return Found::Nothing;
    drowned_ = true;
    return Found::Drowned;
  }
  bool burnt() const { return burnt_; }   // nothing more to look for

 private:
  double whole_ = -1;   // when it was last seen not burnt out; below 0: never
  bool drowned_ = false, burnt_ = false;
};

}  // namespace gta6d
