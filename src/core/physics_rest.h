#pragma once

// The game's physics at rest while the film's world stands (plugin/physics_rest.h).
//
// A world that stands goes on in frames of next to no time (core/stand_step.h), and in each of them the physics set right what
// touches by a speed of about the overlap over the frame's length. What lies loose has that speed in the next step: it flies out
// of the picture, and how far hangs on how many such frames there were, so on the PC. At rest the physics run once for each step
// the world is told, and for what is meant to move besides, and in no other frame.

#include <atomic>
#include <cstdint>

namespace gta6d {

// How one frame of the game was told, before it began.
enum class FrameTold : uint8_t {
  Runs,     // the world runs: a play, what needs a moment of its time, or the game's own
  Step,     // it makes one step of exactly the film's (plugin/game_clock.h StepOnce)
  Once,     // it stands, and what was put into it has one frame of the physics (LetOnce)
  Stands,   // it stands, and nothing in it is to move
};

// Said on the script thread, asked in the game's own frame, on whichever thread that is.
class PhysicsRest {
 public:
  // Seconds of the world's: the longest frame that may rest. Over the longest one it stands in (kStandStep), and under the
  // least the game itself makes of a frame (1/3000 s). The word alone is not enough: one that nobody took back would keep the
  // physics from a game that runs. Nor is the length: a step of a slowed film is as short as a standing frame.
  static constexpr float kRestsBelow = 2e-4f;
  // Frames a word is good for where no script runs: the game then does something of its own that is long (it loads, it saves), and
  // nobody is there to take the word back. A script that runs renews it (Made).
  static constexpr uint32_t kHolds = 30;
  static constexpr uint32_t kFull = 32;   // of the 64 pieces of work the game keeps for its next physics, and drops what is more

  void Allow(bool on) { allowed_.store(on, std::memory_order_release); }
  bool allowed() const { return allowed_.load(std::memory_order_acquire); }

  // In the game's frame `frame` (its count): how the next one is told. Of two words in one frame the last counts.
  void Tell(FrameTold next, uint32_t frame) {
    uint64_t was = word_.load(std::memory_order_relaxed), now = 0;
    do {
      now = FrameOf(was) == frame ? (was & ~kNext) | static_cast<uint64_t>(next)
                                  : Word(frame, frame - FrameOf(was), NextOf(was), next);
    } while (!word_.compare_exchange_weak(was, now, std::memory_order_acq_rel, std::memory_order_relaxed));
  }
  // At the first script of each frame, which this one is: the step, or the one frame, has been made, and those after it stand. Any
  // other word is said anew: not every frame with a script has a tick of the director's.
  void Made(uint32_t frame) {
    const FrameTold next = Next();
    Tell(next == FrameTold::Step || next == FrameTold::Once ? FrameTold::Stands : next, frame);
  }
  FrameTold Next() const { return NextOf(word_.load(std::memory_order_acquire)); }

  struct Said {
    FrameTold told = FrameTold::Runs;
    bool again = false;   // the frame before was told by the same word: no script has run in between
    bool old = false;     // nor in the last kHolds
  };
  // How the frame `frame` was told. Its own scripts may have run before it is asked or not: their word is of the one after.
  Said Of(uint32_t frame) const {
    const uint64_t word = word_.load(std::memory_order_acquire);
    const bool own = FrameOf(word) == frame;
    const uint32_t since = own ? static_cast<uint32_t>((word >> 16) & 0xFF) : frame - FrameOf(word);
    return {own ? static_cast<FrameTold>((word >> 8) & 0xFF) : NextOf(word), since > 1, since > kHolds};
  }
  // Whether the physics rest in a frame told so, whose step is `step` seconds of the world's, with `waits` pieces of work put off by
  // now. Where no script runs nobody lets a frame through for those (LetOnce): then the frame that finds them full has the physics.
  bool Rests(const Said& said, float step, uint32_t waits = 0) const {
    return allowed() && said.told == FrameTold::Stands && step > 0 && step <= kRestsBelow && !said.old && !(said.again && waits >= kFull);
  }

 private:
  static constexpr uint64_t kNext = 0xFF;
  static uint32_t FrameOf(uint64_t word) { return static_cast<uint32_t>(word >> 32); }
  static FrameTold NextOf(uint64_t word) { return static_cast<FrameTold>(word & kNext); }
  // The frame it was said in, how many frames after the word before, that word (it is that frame's own), and the next one's.
  static uint64_t Word(uint32_t frame, uint32_t after, FrameTold own, FrameTold next) {
    return static_cast<uint64_t>(frame) << 32 | static_cast<uint64_t>(after > 0xFF ? 0xFF : after) << 16 | static_cast<uint64_t>(own) << 8 |
           static_cast<uint64_t>(next);
  }

  std::atomic<uint64_t> word_{0};
  std::atomic<bool> allowed_{false};
};

// Whether the frames in which this world stands may rest. Not while the place around the camera still comes: nobody has shown that it
// does without the physics. A video has waited for that before its first step, and from there on (`by_steps`) they may. In a pause it is
// looked at as the camera goes: `solid`, the things around it have their bodies (plugin/scenery.h PlaceIsSolid).
inline bool RestsWhileItStands(bool stands, bool exporting, bool by_steps, bool solid) { return exporting ? by_steps : stands && solid; }

// Whether the next frame is one of those (`rests`), and not the step a video makes in it (`coming`), nor a longer one: the world
// runs a moment for what was just made (`revealed`), or the lens is told anew.
inline bool StandsNext(bool rests, bool coming, float revealed, float step, float still_step) {
  return rests && !coming && revealed == 0 && step == still_step;
}

// After a tick in which something was put into a world that rests, or told to it, one frame has the physics: what the game only
// finishes in them (a broken thing made whole) would wait for the next step.
class LetOnce {
 public:
  static constexpr int kSeldom = 20;       // frames, where one was let through again and again

  void Ask() { asked_ = true; }
  void Forget() { asked_ = false; }   // the physics run anyway
  // At the end of each tick after which the world would rest: whether the next frame has the physics. `room`: such frames may
  // still be many, as the longer standing ones are (StandStep::kMost, StepOrder::kMostStands). `waits`: work put off so far. `views`: a
  // still's are being read, and nothing is to move from one to the next. Only work that would be dropped is not put off for that.
  bool Next(bool room, uint32_t waits, bool views = false) {
    if (since_ < kSeldom) ++since_;
    const bool full = waits >= PhysicsRest::kFull && since_ > 1;   // not emptied yet in the frame after the one it was let
    if (!full && (views || !asked_ || !(room || since_ == kSeldom))) return false;
    asked_ = false;
    since_ = 0;
    return true;
  }

 private:
  bool asked_ = false;
  int since_ = kSeldom;
};

// The game's frames, by how they were told and what the physics did in them.
struct PhysicsCounts {
  uint32_t solver = 0;       // how often the physics ran, by the game's own count (SolverRuns)
  uint64_t steps = 0, once = 0, on_purpose = 0;   // told to have them: a step, one frame for what was put, the world runs
  uint64_t repeated = 0;     // the same over again: no script ran before it that could tell it another
  uint64_t against = 0;      // told to stand, and they ran all the same
  uint64_t rested = 0;

  void Count(const PhysicsRest::Said& said, bool rests) {
    if (rests) ++rested;
    else if (said.again) ++repeated;
    else if (said.told == FrameTold::Stands) ++against;
    else ++(said.told == FrameTold::Step ? steps : said.told == FrameTold::Once ? once : on_purpose);
  }
  uint64_t told() const { return steps + once + on_purpose; }
};

// Between two readings of the game's count, which goes round after 31 bits.
inline uint32_t SolverRuns(uint32_t before, uint32_t now) { return (now - before) & 0x7FFFFFFFu; }

// Whether the physics ran as often as the world was told to have them, and more often only where no script ran in between.
inline bool PhysicsAsTold(uint64_t ran, uint64_t told, uint64_t repeated) { return ran >= told && ran <= told + repeated; }

}  // namespace gta6d
