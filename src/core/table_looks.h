#pragma once

// Whether one of the game's tables is worth another look. A look is over with the first thing in it that cannot be, and is sound only
// once it went to its end: the count of a table may be as it should and what stands in it all wrong, look after look.

namespace gta6d {

class TableLooks {
 public:
  static constexpr int kMostWrong = 3;   // looks in a row
  bool another() const { return wrong_ < kMostWrong; }
  // Something in a look can be, or it cannot. Gives that back.
  bool Part(bool can_be) {
    if (!can_be) ++wrong_;
    return can_be;
  }
  // A look went to its end. Where it was given up it stays so.
  void Through() {
    if (another()) wrong_ = 0;
  }

 private:
  int wrong_ = 0;
};

}  // namespace gta6d
