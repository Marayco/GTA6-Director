#pragma once

// Someone held where a recording had them who goes limp all the same: when the game is asked to end that, and whether they
// are out of it some ticks later (plugin/director.cpp HoldUp).

namespace gta6d {

class LimpWatch {
 public:
  static constexpr int kLookAfter = 5;    // ticks from an ask until it is looked at whether it helped
  static constexpr int kAskAgain = 30;    // ticks between two asks

  struct Step {
    bool began = false;    // they went limp in this tick
    bool ask = false;      // the game is to be asked now
    bool looked = false;   // kLookAfter ticks have gone by since an ask: limp() says whether they are out
  };
  // Each tick someone is held, `limp`: they are now.
  Step Tick(bool limp) {
    Step step;
    step.began = limp && !limp_;
    limp_ = limp;
    if (step.began) ++times_;
    if (since_ >= 0) ++since_;
    out_ = out_ || !limp;
    step.looked = since_ == kLookAfter;
    // Once more for one who was out of it in between as soon as the last ask was looked at, else only now and then.
    step.ask = limp && (since_ < 0 || since_ >= kAskAgain || (out_ && since_ >= kLookAfter));
    if (step.ask) {
      ++asks_;
      since_ = 0;
      out_ = false;
    }
    return step;
  }
  // They are held no more; what was counted stays.
  void LetGo() {
    limp_ = out_ = false;
    since_ = -1;
  }

  bool limp() const { return limp_; }
  int times() const { return times_; }   // they went limp
  int asks() const { return asks_; }     // the game was asked

 private:
  bool limp_ = false;
  bool out_ = false;    // they were out of it since the last ask
  int since_ = -1;      // ticks since that; below 0: none yet
  int times_ = 0, asks_ = 0;
};

}  // namespace gta6d
