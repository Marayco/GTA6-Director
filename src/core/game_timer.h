#pragma once

// The game's own timers, and the seconds a tick of the director takes from them.
//
// The game does not move its world by the seconds a frame took. Its timers' update (game+0x2226040 in 1.0.2.1, read
// from its code on 2026-12-22) takes the frame's seconds, never more than a fifteenth and never less than its own
// least step, times the world's speed, and never less than a floor. So in a frame of half a second the world moves
// 0.067 s, and at a steady 30 frames a second it moves a little more than the clock on the wall, for each frame that
// came early counts as a whole one.
//
// The director counted wall-clock seconds, up to a quarter of a second a frame. Each slow frame put the film ahead of
// its own people and vehicles by the difference, and what they had been told (a speed, a clip's rate) was then wrong
// until they were pulled or put back: Now the film
// goes by the game's timers: a slow frame holds up the film and its world alike, and neither gains on the other.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gta6d {

// One of the game's timers as it lies in its memory.
struct GameTimer {
  uint32_t ms = 0;          // whole milliseconds since the game began (what GET_GAME_TIMER answers)
  uint32_t frames = 0;
  uint32_t before_ms = 0;   // `ms` a frame ago (only some of the timers keep it)
  float step = 0;           // this frame's seconds
  uint32_t step_ms = 0;
  float rate = 0;           // 1 / step
  float part = 0;           // of a millisecond, carried on: no time is lost by the whole ones
};
static_assert(sizeof(GameTimer) == 0x1C);

constexpr float kLongestGameStep = 1.0f / 15.0f;
constexpr float kLeastGameStep = 1.0f / 30.0f;   // what the game set its least to in the sessions measured

// The step the game makes of a frame (its update, as read): `least` its own least step, `floor` the one the director
// sets (game::SmallestStep). At a speed of exactly 1 the floor is not looked at.
inline float GameStepOf(float seconds, float speed, float least, float floor) {
  float step = std::min(seconds, kLongestGameStep);
  if (seconds < least) step = least;
  step *= speed;
  if (speed == 1.0f) return step;
  return step < floor ? floor : std::min(step, kLongestGameStep);
}

// The speed to tell the world beside a step that is told it outright (the floor): the most at which no frame, however
// long, takes it past the step. Any speed above 0 will do for the world. But at 0 the game holds back a part of its
// sounds: they piled up with every pass of a film with shots in it, and all came at once when the world next had a speed
// (2026-12-26).
inline float SpeedUnder(float step) {
  return std::isfinite(step) ? std::clamp(step / kLongestGameStep, 0.0f, 1.0f) * 0.999f : 0.0f;
}

// How long the game's next frame will be, before the world's speed, going by the last (`frame`): nothing says it. What is
// told for it is speeds, so a frame of another length is off by how much they change in it, not by the way.
inline double LikelyStep(double frame) {
  return std::clamp(frame, static_cast<double>(kLeastGameStep), static_cast<double>(kLongestGameStep));
}

// How far the game's next frame takes the world while a film plays: decided in the tick before it and told outright
// (game_clock::StepOnce), not left to how long that frame turns out to be. What is told ahead (the speed of a vehicle, the
// pace of a walk) used to be told for a frame as long as the last: over frames of uneven length a car was off its plan by
// how much its speed changed in the difference, and was put back on it a dozen times in twenty seconds (sync_tests).
//
// The frames' lengths evened out: a long one is made up for over the next few instead of in one leap, and in all the film
// goes by the wall's clock all the same, for what is held back is never lost.
class StepPlan {
 public:
  // `wall`: the seconds on the wall since the last tick. `alone`: how many frames of the game there were since then that no
  // script ran in. The next frame's, before the world's speed.
  //
  // Each of those makes the step it was told over again, for nobody puts it back in between. Told the seconds since the last
  // tick, the world made them twice where one such frame had passed: with nine of thirty frames a second like that, a film
  // ran 1.3 times as fast as the clock on the wall (2026-12-27).
  double Next(double wall, unsigned alone = 0) {
    step_ = Towards(step_, wall / (1.0 + alone));
    tick_ = Towards(tick_, wall);
    return step_;
  }
  double step() const { return step_ > 0 ? step_ : kLeastGameStep; }
  // From one tick to the next, those frames and all: for what goes on by the tick while the world stands.
  double tick() const { return tick_ > 0 ? tick_ : kLeastGameStep; }
  void Forget() { step_ = tick_ = 0; }

  static constexpr double kFollows = 0.2;       // of a change in the frames' length, taken in each
  static constexpr double kLeast = 1.0 / 240;   // no game draws faster here; two ticks that near are one frame's

 private:
  static double Towards(double was, double seconds) {
    const double frame = std::isfinite(seconds) ? std::clamp(seconds, kLeast, static_cast<double>(kLongestGameStep)) : kLeastGameStep;
    return was > 0 ? was + kFollows * (frame - was) : frame;
  }

  double step_ = 0, tick_ = 0;
};

// The step to tell a world that is to stand in `left` of its seconds (a freeze of the shot, the film's end; below 0: none),
// where `usual` is the one its frames make: all of the way when that is about one, so that it neither goes past nor
// creeps up to it.
inline double StepToAStand(double left, double usual) { return left > 0 && left <= 1.5 * usual ? left : usual; }


// Whether what was read can be a timer: a step the game makes, its inverse, and a part of a millisecond.
inline bool LooksLikeATimer(const GameTimer& timer) {
  if (!std::isfinite(timer.step) || timer.step < 0 || timer.step > 1.0f) return false;
  if (!std::isfinite(timer.part) || timer.part < 0 || timer.part > 1.001f) return false;
  return timer.step < 1e-5f || (std::isfinite(timer.rate) && std::fabs(timer.rate * timer.step - 1.0f) < 0.01f);
}

// What a timer moved since it was last asked, in seconds: over every frame since, also those no tick of the director
// ran in (its lock was taken, the game's flow script skipped a frame). The first ask says nothing.
class TimerReader {
 public:
  double Read(const GameTimer& now) {
    double moved = 0;
    if (known_) {
      // The game's milliseconds go round after 49 days: the difference is right all the same.
      moved = (static_cast<double>(static_cast<int32_t>(now.ms - last_.ms)) + (static_cast<double>(now.part) - last_.part)) / 1000.0;
      if (!(moved > 0) || moved > kNotAPlay) moved = 0;   // a load began it anew
    }
    known_ = true;
    last_ = now;
    return moved;
  }
  void Forget() { known_ = false; }

  static constexpr double kNotAPlay = 60.0;   // seconds in one tick: no run of frames without one is as long

 private:
  GameTimer last_;
  bool known_ = false;
};

// The seconds of a tick, or of many.
struct TickSeconds {
  double real = 0;    // on the wall: for what follows the person's hand (the camera's flight)
  double frame = 0;   // as the game counted its frames, before the world's speed: what the film goes by
  double world = 0;   // what the world moved
};

// The director's clock: read once at the start of each of its ticks. The game counts a frame, moves its people and vehicles
// by it and then runs its scripts (measured 2026-12-22, `tick order`: a car thrown at 15 m/s had gone the way of just the
// frames counted so far at every tick, 17 to 110 ms long). So the world is where `total()` has it, and what is told in a tick
// (a speed, a clip's rate, the world's own speed) acts in the next frame, whose length nobody knows yet (LikelyStep).
class GameClock {
 public:
  // `wall`: seconds on the wall since the last tick. `plain` and `scaled`: the game's timers without and with the world's
  // speed; null when they are not to be read (another build), and then what they would say is worked out from the speed
  // and the floor the world was told.
  void Step(double wall, const GameTimer* plain, const GameTimer* scaled, float told_speed, float told_floor) {
    TickSeconds last;
    last.real = wall > 0 ? std::min(wall, kLongestReal) : 0;
    if (plain && scaled) {
      last.frame = plain_.Read(*plain);
      last.world = scaled_.Read(*scaled);
      frame_ = {last.real, last.frame > 0 ? static_cast<double>(plain->step) : 0, last.world > 0 ? static_cast<double>(scaled->step) : 0};
    } else {
      plain_.Forget();
      scaled_.Forget();
      if (wall > 0) {
        const float seconds = static_cast<float>(std::min(wall, 1.0));
        last.frame = GameStepOf(seconds, 1.0f, kLeastGameStep, 0);
        last.world = GameStepOf(seconds, std::clamp(told_speed, 0.0f, 1.0f), kLeastGameStep, std::max(0.0f, told_floor));
      }
      frame_ = last;
    }
    last_ = last;
    total_.real += last.real;
    total_.frame += last.frame;
    total_.world += last.world;
  }
  // What the game moved everything by since the tick before, the frames between that had none with it.
  const TickSeconds& last() const { return last_; }
  const TickSeconds& frame() const { return frame_; }   // the last frame alone
  const TickSeconds& total() const { return total_; }

  static constexpr double kLongestReal = 0.25;   // a long stall is not flown through in one step

 private:
  TimerReader plain_, scaled_;
  TickSeconds last_, frame_, total_;
};

// What passed since one of the director's parts last asked (one that found its lock taken has it all the next time).
class SincePart {
 public:
  TickSeconds Take(const TickSeconds& total) {
    TickSeconds passed;
    if (known_) passed = {total.real - last_.real, total.frame - last_.frame, total.world - last_.world};
    known_ = true;
    last_ = total;
    return passed;
  }
  void Forget() { known_ = false; }

 private:
  TickSeconds last_;
  bool known_ = false;
};

// How fast the film goes, and its world with it. The world moved in a frame at the speed it was told a tick before, so
// the film moves by it at the rate it was told then. Moved at the rate of the moment, the film set off a frame before
// its world and stayed that much ahead, and each change of a ramp left them further apart.
class FilmTold {
 public:
  // Told at the end of a tick, with the world's speed: the film's seconds in a second of the frames' (0: it stands), and
  // the world's in one (0: it stands, as in a freeze of the shot the camera moves on through).
  // `ahead`: the frame's seconds the film goes on by where its world stands (StepPlan); below 0: by the frame's own.
  void Tell(float film, float world, double ahead = -1) {
    film_ = std::isfinite(film) && film > 0 ? film : 0;
    world_ = std::isfinite(world) && world > 0 ? world : 0;
    ahead_ = ahead;
  }
  // The film's seconds in what passed. By the world's own steps where it runs: the game may cut one short of what it was
  // told (its longest step, its floor), and the film is cut short with it.
  double Film(const TickSeconds& passed) const {
    if (film_ == 0) return 0;
    const double seconds = world_ > 0 ? passed.world / world_ * film_ : (ahead_ >= 0 ? ahead_ : passed.frame) * film_;
    return seconds > 0 ? seconds : 0;
  }
  float film() const { return film_; }
  float world() const { return world_; }

 private:
  float film_ = 0, world_ = 0;
  double ahead_ = -1;
};

}  // namespace gta6d
