#pragma once

// How long the game's frames are to the world while it stands (paused, scrubbed, frozen; between a video's pictures
// core/exact_step.h StepOrder has it from here).
//
// The game's physics set right what is in one another by a speed of about the overlap over the frame's length. With frames
// of a millionth of a second, loose things that touched as the world came to stand (a cone on a barrel, what a car had just
// hit) were given up to 150 m/s, and flew off with the next step. With a ten-thousandth they keep to what a frame of the
// game's own gives them (1 to 2 m/s). For that a standing world goes on by 3 ms a second: after two minutes somebody
// walking had taken half a step. So it does that only until what touches has come apart, and creeps from there.

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace gta6d {

inline constexpr float kStandStep = 1e-4f;   // seconds of the world's a frame, as it has come to stand
inline constexpr float kCreepStep = 1e-6f;   // and after a while of that

// What the world went by in a frame or a few, and whether one of them was a step it was told outright
// (plugin/game_clock.h StepOnce). Seconds alone are ones nobody told. `rests`: while it stands the game's physics do not run
// (core/physics_rest.h).
struct WorldRan {
  WorldRan(double ran, bool was_told = false, bool at_rest = false) : seconds(ran), told(was_told), rests(at_rest) {}
  double seconds;
  bool told;
  bool rests;
};

// Whether the world went on, or stood: in one frame, or a few that no tick of the director's ran in. A step that was told is
// one however short it is: those of a film at a tenth of its speed, 240 pictures a second, are as long as a standing frame or four.
inline bool WorldWentOn(const WorldRan& ran) {
  if (ran.told) return ran.seconds > 0;
  if (!(ran.seconds >= 1e-5)) return false;   // a creeping frame, or none
  for (int frames = 1; frames <= 4; ++frames) {
    // And creeping ones with them: where the physics rest, one now and then is as long as a stand's first (core/physics_rest.h).
    const double more = ran.seconds - frames * static_cast<double>(kStandStep);
    if (more > -1e-7 && more < (4 - frames) * static_cast<double>(kCreepStep) + 1e-7) return false;
  }
  return true;
}

class StandStep {
 public:
  static constexpr double kMost = 0.05;      // seconds of the world's: a frame or two of a film
  static constexpr double kMoment = 0.002;   // seconds: what runs no longer (the lens told anew) begins no new stand

  // Once a tick: `moved`, how far the world went since the last; `runs`, whether it is told to go on now; `creeps`, whether
  // it may only creep, whatever it stands from: between a still's views nothing may move. The next standing frame's length.
  float Next(double moved, bool runs, bool creeps = false) {
    if (runs || moved > kMoment) {
      stood_ = 0;
    } else if (moved > 0) {
      stood_ += moved;
      crept_ += moved;
    }
    return stood_ < kMost && !creeps ? kStandStep : kCreepStep;
  }
  // So many standing frames until what touched as the world came to stand has come apart, 0 when it has.
  static constexpr int kApartFrames = 60;
  int ApartIn() const {
    const double frames = kApartFrames - stood_ / static_cast<double>(kStandStep);
    return frames < 0.5 ? 0 : static_cast<int>(frames + 0.5);
  }
  // The world's seconds that went by in standing frames in all.
  double crept() const { return crept_; }

 private:
  double stood_ = 0, crept_ = 0;
};

// Hair and loose clothes after a jump of the film while its world stands. The game works them out only in the frames the world
// runs in, and there they are flung by the way the body went from one moment to the other; the 0.15 s the world runs for the new
// pose are over long before they hang again, so a strand stayed up in the air for as long as the film stood. The game can put
// them on the body anew, and gives them no speed by how far the body went in that frame, but one that is reported to them (read in
// its code, game+0x0429E205: at +0x178 of the cloth's, and a turn at +0x184). Who reports it was not found, nor that it is nil once
// the body stands: a guess, and `movement` has the largest seen. So they are put there once the body has stood at its moment for
// a frame (plugin/body_cloth.h Anew).
//
// Read, not seen: off until it was tried in the game, where `movement hair on` has it.
inline constexpr bool kHairAnew = true;

class HairAnew {
 public:
  static constexpr double kJump = 0.1;   // seconds of the film: less is a step by a frame or two, and hair keeps its sway
  static constexpr int kStill = 2;       // ticks the film has not moved: while it is dragged nothing is done, nor asked for
  static constexpr int kLeast = 2;       // such frames: what it is fastened to may be the skeleton of the frame before
  static constexpr int kMost = 4;        // after that it hangs by itself, however long the world still runs: 0.15 s are over then

  // Once a tick, before the world is told its next frame. `moment`: the film's, in seconds; `stands`: its world does.
  void Tick(double moment, bool stands) {
    still_ = moment == last_ ? still_ + 1 : 0;
    last_ = moment;
    if (!stands) {
      jumped_ = false;
    } else if (std::fabs(moment - rested_) > kJump) {
      jumped_ = true;
      ran_ = false;
      given_ = 0;
    } else {
      return;
    }
    rested_ = moment;
  }
  // Somebody's body was thrown, however little the film moved: into a take that begins elsewhere, or it came only now.
  void Thrown() {
    ran_ = ran_ && jumped_;
    jumped_ = true;
    still_ = given_ = 0;
  }
  // The world ran since a jump, but too little: a scrub's last move fell into the end of a run.
  bool Due() const { return jumped_ && ran_ && given_ < kLeast; }
  // ... and is to run a frame more now.
  bool Owes() const { return Due() && still_ >= kStill; }
  // The frame the world is told now: whether it runs in it. True when hair is put anew in it.
  bool Frame(bool runs) {
    if (!runs) {
      if (given_ >= kLeast) jumped_ = false;
      if (!jumped_) rested_ = last_;
      return false;
    }
    if (!jumped_) return false;
    ran_ = true;
    if (still_ < kStill) return false;
    if (++given_ >= kMost) jumped_ = false;
    return true;
  }

 private:
  double last_ = 0, rested_ = 0;   // the film's moment a tick ago, and as its people last stood there
  bool jumped_ = false, ran_ = false;
  int still_ = 0, given_ = 0;
};

// The same in a film that runs, or of which a video is made: somebody's track leaps, as a scene does where it cuts, and their hair is
// flung by the way there. Put anew on everybody it would snap in the middle of its sway on all who did not leap, so it is for those alone,
// by the address of their skeleton. Told and counted on the script thread; asked by the game's threads as they work out what hangs on whom.
class HairOfOne {
 public:
  static constexpr int kFrames = 3;        // HairAnew::kLeast, and one more: the game works it out before its scripts run or after
  static constexpr size_t kAtOnce = 32;    // a whole street leaps with its scene
  static constexpr double kRan = 5e-4;     // seconds: a frame the world stands in is a ten-thousandth, and nothing is worked out in it

  // They were put elsewhere just now.
  void Thrown(uintptr_t skeleton) {
    if (!skeleton) return;
    One* free = nullptr;
    for (One& one : all_) {
      const uintptr_t is = one.skeleton.load(std::memory_order_relaxed);
      if (is == skeleton) {
        one.left = kFrames;
        return;
      }
      if (!is && !free) free = &one;
    }
    if (!free) return;   // it hangs by itself in a while
    free->left = kFrames;
    free->skeleton.store(skeleton, std::memory_order_release);
  }
  // Once a tick, before anybody is put: `world`, the seconds the world went on since the last.
  void Tick(double world) {
    if (world < kRan) return;
    for (One& one : all_) {
      if (one.skeleton.load(std::memory_order_relaxed) && --one.left <= 0) one.skeleton.store(0, std::memory_order_release);
    }
  }
  void Clear() {
    for (One& one : all_) one.skeleton.store(0, std::memory_order_release);
  }
  bool Has(uintptr_t skeleton) const {
    for (const One& one : all_) {
      if (skeleton && one.skeleton.load(std::memory_order_acquire) == skeleton) return true;
    }
    return false;
  }

 private:
  struct One {
    std::atomic<uintptr_t> skeleton{0};
    int left = 0;   // the script thread's
  };
  std::array<One, kAtOnce> all_;
};

}  // namespace gta6d
