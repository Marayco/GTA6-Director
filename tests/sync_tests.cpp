// The film and its people, vehicles, clips and recordings at any frame rate (core/game_timer.h).
//
// The film went by the clock on the wall and the game
// by its own timer, which counts no more than a fifteenth of a second a frame: so each slow frame left everything
// behind the film. Here the game is played as its timer's code has it (GameStepOf): steady, slow and uneven frames, a
// single long one, frames the director has no tick in; each counted, then its world moved by it, then its scripts run (as
// measured in it, core/game_timer.h GameClock); and the director as its tick goes (plugin/director.cpp Tick,
// plugin/vehicles.cpp TakeAlong). What is off is measured as each frame ends, when the picture is made.
//
// The limits, for every one of them, at every speed the film is played at: 5 cm, 1 degree, a sixtieth of a second of a clip.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/drive_hold.h"
#include "core/drive_plan.h"
#include "core/exact_step.h"
#include "core/film.h"
#include "core/game_performances.h"
#include "core/game_timer.h"
#include "core/game_walk.h"
#include "core/held_moment.h"
#include "core/look_track.h"
#include "core/physics_rest.h"
#include "core/render_samples.h"
#include "core/sound_way.h"
#include "core/stand_step.h"
#include "core/sync_watch.h"
#include "core/world_time.h"

namespace gta6d {
namespace {

// A frame passes, as the game counts it.
void PassFrame(GameTimer* timer, float step) {
  const float part = timer->part + step * 1000.0f;
  const float whole = std::trunc(part);
  timer->before_ms = timer->ms;
  timer->ms += static_cast<uint32_t>(whole);
  timer->part = part - whole;
  timer->step = step;
  timer->step_ms = static_cast<uint32_t>(step * 1000.0f);
  timer->rate = step > 0 ? 1.0f / step : 0.0f;
  timer->frames += 1;
}

constexpr double kMostMetres = 0.05;
constexpr double kMostDegrees = 1.0;
constexpr double kMostClipSeconds = 1.0 / 60;
constexpr double kMostFilmMs = 0.1;   // the film's time from the world's

constexpr double kDegrees = 57.29577951308232;
constexpr int kFps = 60;

// Numbers that are uneven and the same each time.
struct Uneven {
  uint32_t state = 2463534242u;
  double Next() {   // 0 to 1
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state / 4294967296.0;
  }
};

struct Frames {
  std::string name;
  std::vector<double> seconds;   // each frame's on the wall
  int no_tick_every = 0;         // frames the game's flow script runs no tick of the director in
  int locked_every = 0;          // ticks the editor has the film's lock in
};

Frames Steady(const char* name, double seconds, double lasts) { return {name, std::vector<double>(static_cast<size_t>(lasts / seconds), seconds)}; }

Frames WithAHitch(const char* name, double hitch) {
  Frames frames = Steady(name, 1.0 / 30, 12);
  frames.seconds[100] = hitch;
  frames.seconds[230] = hitch;
  return frames;
}

std::vector<Frames> EveryKind() {
  std::vector<Frames> all;
  all.push_back(Steady("30 fps", 1.0 / 30, 12));
  all.push_back(Steady("60 fps", 1.0 / 60, 6));
  all.push_back(Steady("20 fps", 1.0 / 20, 12));
  all.push_back(Steady("10 fps", 1.0 / 10, 18));
  Uneven uneven;
  Frames rough{"uneven, 17 to 120 ms", {}};
  for (int i = 0; i < 300; ++i) rough.seconds.push_back(0.017 + 0.103 * uneven.Next() * uneven.Next());
  all.push_back(rough);
  rough.name = "uneven, ticks missed";
  rough.no_tick_every = 23;
  rough.locked_every = 9;
  all.push_back(rough);
  all.push_back(WithAHitch("a hitch of 100 ms", 0.1));
  all.push_back(WithAHitch("a hitch of 500 ms", 0.5));
  all.push_back(WithAHitch("a hitch of 2 s", 2.0));
  return all;
}

// A drive as a recording has one: off from a stand to 16 m/s, through a bend at 8 m/s across, and to a stand. `hit`: it runs
// into something at kHitAt and is left half its speed.
constexpr double kHitAt = 8.8;
std::shared_ptr<DriveTrack> ADrive(bool hit = false) {
  auto track = std::make_shared<DriveTrack>();
  track->fps = kFps;
  double at[2] = {40, -12}, heading = 0.4, speed = 0;
  constexpr double kPart = 1.0 / 600;
  for (int step = 0; step <= 600 * 13; ++step) {
    const double t = step * kPart;
    if (step % 10 == 0) {
      VehiclePose pose;
      pose.position[0] = static_cast<float>(at[0]);
      pose.position[1] = 1.5f;
      pose.position[2] = static_cast<float>(at[1]);
      pose.heading = static_cast<float>(std::remainder(heading, 2 * 3.14159265358979));
      track->poses.push_back(pose);
    }
    const double push = hit && t >= kHitAt && t < kHitAt + 1.0 / 30 ? -240.0 : t < 0.5 ? 0 : t < 4.5 ? 4.0 : t < 9 ? 0 : speed > 0 ? -6.0 : 0;
    speed = std::max(0.0, speed + push * kPart);
    const double across = t > 4.8 && t < 8.6 ? 8.0 * std::sin((t - 4.8) / 3.8 * 3.14159265358979) : 0;
    if (speed > 1) heading += across / speed * kPart;
    at[0] -= std::sin(heading) * speed * kPart;
    at[1] -= std::cos(heading) * speed * kPart;
  }
  return track;
}

struct Off {
  double film_ms = 0, metres = 0, degrees = 0, clip = 0, walk = 0, turned = 0;
  int puts = 0;
  void Most(const Off& other) {
    film_ms = std::max(film_ms, other.film_ms);
    metres = std::max(metres, other.metres);
    degrees = std::max(degrees, other.degrees);
    clip = std::max(clip, other.clip);
    walk = std::max(walk, other.walk);
    turned = std::max(turned, other.turned);
    puts = std::max(puts, other.puts);
  }
};

enum class By { Wall, Game };   // how the director counts: as it did until 2026-12-22, and as it does

// Where a take has someone who sprints off, stands and goes on: metres along a straight line, `t` seconds in.
double TakeMetresAt(double t) {
  // 0.6 s to come to its speed, and as long to stand again.
  const auto leg = [](double from, double speed, double until, double at) {
    const auto away = [](double x) { return x <= 0 ? 0.0 : x < 0.6 ? x * x / 1.2 : x - 0.3; };
    return speed * (away(at - from) - away(at - until));
  };
  return leg(1.0, 6.4, 4.0, t) + leg(5.4, 1.6, 11.0, t);
}

// And the way they face: they look about as they go, at up to 2 radians a second.
double TakeHeadingAt(double t) { return 2.6 + 0.9 * std::sin(2.2 * t); }

struct Told {
  float scale = 0, floor = 1e-6f;
};

// The game's physics move a vehicle by what it was told, `seconds` of the world's: the tyres take 0.6 m/s of it (measured
// on a recorded drift, 2026-12-22) and part of its spin, and the road shakes it.
void CarGoes(double car[3], double* heading, const float velocity[3], float spin, double seconds, Uneven* bumps) {
  const double goes = std::hypot(velocity[0], velocity[2]), kept = goes > 0 ? std::max(0.0, 1 - 0.6 / goes) : 0;
  for (int i = 0; i < 3; i += 2) car[i] += (velocity[i] * kept + (goes > 0 ? (bumps->Next() - 0.5) * 0.1 : 0)) * seconds;
  *heading += std::copysign(std::max(0.0, std::fabs(spin) - 0.1), spin) * seconds;
}

// Plays the film through once and gives the most each thing was off. `pause_at`: the pause is pressed before this frame of
// the game, and what is off is measured from then on, the film standing. `freezes`: the shot's scene stands twice on the
// way, in the bend and at a sprint, while the film goes on.
Off Play(const Frames& frames, By by, float film_speed, bool ramp, bool print, size_t pause_at = 0, bool freezes = false, bool hit = false) {
  Film made;
  made.fps = kFps;
  made.shots.resize(1);
  made.shots[0].id = 1;
  made.shots[0].length = 13 * kFps;
  if (ramp) {
    SetSpeedKey(&made.shots[0].speed_keys, 60, 1.0f);
    SetSpeedKey(&made.shots[0].speed_keys, 200, 0.25f);
    SetSpeedKey(&made.shots[0].speed_keys, 320, 1.0f);
  }
  if (freezes) {
    made.shots[0].HoldSpan(171, 215);
    made.shots[0].HoldSpan(386, 405);
    made.shots[0].length += 65;
  }
  Document doc(made);
  doc.SetSpeed(film_speed);
  const std::shared_ptr<DriveTrack> track = ADrive(hit);
  constexpr float kClipSeconds = 3.7f;   // a clip of the game's that loops
  constexpr int kSecondClip = 137;       // another begins here, the film under way

  // The game.
  GameTimer plain, scaled;
  plain.ms = scaled.ms = 3000000000u;   // 34 days in: the counts are large, and the parts of a millisecond still right
  Told told;                            // what its frame goes by: told in a tick of the frame before
  double car[3] = {track->poses[0].position[0], 1.5, track->poses[0].position[2]}, car_heading = track->poses[0].heading;
  float car_velocity[3] = {}, car_spin = 0;
  double walker = 0, legs = 0, legs_told = 0;   // legs: metres a second
  double faces = TakeHeadingAt(0);              // which its go-to turns as it likes, up to 25 radians a second
  float faces_told = static_cast<float>(faces);
  Uneven bumps;
  double phase = 0;
  float clip_rate = 0;
  double world_seconds = 0;

  // The director.
  GameClock clock;
  SincePart since;
  FilmTold pace;
  WorldClock world_clock;
  PerformanceTell clip_told;
  DriveStep going;             // the last told
  DriveLoss loss;
  bool was_taken = false;
  double owed = 0, wall_since = 0;
  HeldMoment held_moment;
  FloorTold floor;
  StepPlan frame_plan;
  double played_to = -1;
  const auto game_plays = [&] { return doc.playing() && !doc.shot().FrozenAt(doc.time()); };
  doc.Play();
  int tick = 0, tells = 0, late = 0;
  size_t stood = 0;
  double film_began = 0, world_began = 0;
  bool runs = false;
  Off most;
  int puts = 0;   // times the vehicle was put on its drive on its way

  for (size_t f = 0; f < frames.seconds.size(); ++f) {
    const float wall = static_cast<float>(frames.seconds[f]);
    // The frame begins: the timers count it.
    const float step = GameStepOf(wall, told.scale, kLeastGameStep, told.floor);
    PassFrame(&plain, GameStepOf(wall, 1.0f, kLeastGameStep, 0));
    PassFrame(&scaled, step);
    wall_since += wall;
    world_seconds += step;
    // And it moves its people and vehicles.
    CarGoes(car, &car_heading, car_velocity, car_spin, step, &bumps);
    legs += (legs_told - legs) * std::min(1.0, step * 3.0);
    walker += legs * step;
    if (told.scale > 0) faces += (bumps.Next() < 0.1 ? 25.0 : 1.5) * (bumps.Next() - 0.5) * 2 * step;
    phase = std::fmod(phase + clip_rate * step / kClipSeconds, 1.0);
    if (pause_at != 0 && f == pause_at) doc.TogglePlay();
    // The scripts run: the director's tick.
    if (floor.TakeBack(static_cast<int64_t>(f))) told = Told{0, 1e-6f};
    const bool ticks = frames.no_tick_every == 0 || f % static_cast<size_t>(frames.no_tick_every) != 7;
    if (ticks) {
      ++tick;
      clock.Step(wall_since, &plain, &scaled, told.scale, told.floor);
      const float seconds = static_cast<float>(std::min(wall_since, 0.25));
      wall_since = 0;
      const bool locked = frames.locked_every != 0 && tick % frames.locked_every == 4;
      const auto take_along = [&](const DriveStep& step_told, bool moves = true) {
        float at[3] = {static_cast<float>(car[0]), static_cast<float>(car[1]), static_cast<float>(car[2])};
        float turn[3] = {0, 0, static_cast<float>(car_heading)};
        const VehiclePose& from = by == By::Game ? step_told.from : step_told.to;
        const float from_turn[3] = {0, 0, from.heading};
        DriveTick on;
        on.film_moves = moves;
        on.drive_rolls = moves && DriveRolls(step_told.velocity, step_told.spin);
        on.was_taken = was_taken;
        on.read = true;
        on.across = std::hypot(at[0] - from.position[0], at[2] - from.position[2]);
        on.drive_speed = std::hypot(step_told.velocity[0], step_told.velocity[2]);
        if (by == By::Game && was_taken) loss.Learn(at, turn[2], static_cast<float>(clock.last().world));
        const DriveHeld held = DriveHoldOf(on);
        // A pause holds it as it rides: put at the drive's own height and lean it was seen to stand up.
        if (!moves) CHECK(held.what == DriveHold::HoldAsIs || held.what == DriveHold::Stay);
        if (held.what == DriveHold::Start || held.what == DriveHold::Put || held.what == DriveHold::HoldAsIs) {
          for (int i = 0; i < 3; i += 2) car[i] = from.position[i];
          car_heading = from.heading;
        }
        const bool goes = held.what == DriveHold::Start || held.what == DriveHold::Along || held.what == DriveHold::Arrive;
        if (by == By::Game && goes && held.what != DriveHold::Start && DriveShownOff(on.across, std::remainder(turn[2] - from.heading, 6.28318531f), false)) {
          loss.Put();
          ++puts;
          car[0] = at[0] = from.position[0];
          car[2] = at[2] = from.position[2];
          car_heading = turn[2] = from.heading;
        }
        DriveTold drive = DriveTell(at, turn, from.position, from_turn, step_told.velocity, step_told.spin);
        if (held.what == DriveHold::Start) {
          drive = DriveTold{};
          std::copy(step_told.velocity, step_told.velocity + 3, drive.velocity);
          drive.spin[2] = step_told.spin;
          loss.Forget();
          loss.Told(drive, from.position, from.heading);
        } else if (by == By::Game && goes) {
          loss.AddTo(&drive, turn[2]);
          loss.Told(drive, at, turn[2]);
        }
        for (int i = 0; i < 3; ++i) car_velocity[i] = goes ? drive.velocity[i] : 0;
        car_spin = goes ? drive.spin[2] : 0;
        was_taken = goes;
      };
      // By the wall the vehicles' step came before the film's, with what the last tick had told.
      if (by == By::Wall && tick > 1) take_along(going);
      if (locked) {
        owed += seconds;
        if (by == By::Game) {
          // On along the drive at the speed it had (vehicles.cpp TakeAlong).
          DriveGoesOn(going.from.position, &going.from.heading, going.velocity, going.spin, static_cast<float>(clock.last().world));
          take_along(going);
        }
      } else {
        const TickSeconds passed = since.Take(clock.total());
        const double coming_frame = by == By::Game ? frame_plan.Next(passed.real) : 0;
        const double film_seconds = pace.world() > 0 ? pace.Film(passed) : doc.ToThaw(pace.Film(passed));
        double film_ran = 0;
        if (played_to >= 0 && doc.paused() && doc.time() == played_to) {
          // The world made the step it was told before the pause, and the film goes with it.
          doc.RunOn(film_seconds);
          held_moment.RanOn(doc.scene_time());
          film_ran = doc.time() - played_to;
        }
        const bool played = game_plays();
        bool held = held_moment.Holds(played, doc.scene_time(), doc.paused() || doc.shot().FrozenAt(doc.time()), 1);
        if (by == By::Wall) {
          doc.Advance(seconds + static_cast<float>(owed));
          owed = 0;
          world_clock.Ran(std::min(0.25f, seconds) * told.scale);
        } else if (doc.playing()) {
          const double before = doc.time();
          doc.AdvanceFilm(film_seconds);
          film_ran = doc.time() - before;
          // Run into a freeze: everyone is held where it begins, in the tick that finds it there.
          if (played && !game_plays()) held = held_moment.Holds(false, doc.scene_time(), doc.shot().FrozenAt(doc.time()), 1, film_ran + 1e-6);
        }
        if (by == By::Game) world_clock.Ran(passed.world);
        // Everything is where the scene is: it stands in a freeze of the shot, the film going on.
        const double now = doc.scene_time();
        const bool goes_on = game_plays();
        if (goes_on) held_moment.Played(now, 1);
        played_to = doc.playing() ? doc.time() : -1;
        const float rate = doc.PlaybackRate(by == By::Wall ? seconds : static_cast<float>(coming_frame));
        const float speed = std::clamp(rate, 0.05f, 1.0f);
        const float per_film = speed / rate;
        told = game_plays() ? Told{speed, 1.0f / 3000} : Told{0, 1e-6f};
        const double step_told = by == By::Game && game_plays() ? StepToAStand(doc.ToAStand() / rate * speed, coming_frame * speed) : 0;
        if (step_told > 0) {
          told = Told{SpeedUnder(static_cast<float>(step_told)), static_cast<float>(step_told)};
          floor.Tell(static_cast<int64_t>(f));
        }
        pace.Tell(doc.playing() ? rate : 0, game_plays() ? speed : 0, by == By::Game ? coming_frame : -1);
        // The vehicle, through the frame that comes: the step it was told.
        const double coming = step_told > 0 ? step_told : LikelyStep(clock.frame().frame) * speed;
        const double scene_step = goes_on && by == By::Game ? doc.shot().SceneAt(doc.time() + coming / speed * rate * kFps) - now : 0;
        going = StepAlong(*track, now + scene_step, scene_step, coming, kFps);
        if (by == By::Game) take_along(going, goes_on);
        if (!goes_on) CHECK(held);
        CHECK(!goes_on || !held_moment.holding());   // they are told to go in the tick the world is
        if (!goes_on) legs = legs_told = 0;   // frozen where it is (walker::Hold)
        // The walker: a take whose person outruns the game's legs.
        const double plan = TakeMetresAt(now / kFps), goes = (TakeMetresAt(now / kFps + 0.01) - plan) / 0.01;
        const double off = plan - walker;
        if (by == By::Game && film_ran > 0) {
          walker += std::copysign(WalkShift(static_cast<float>(std::fabs(off)), false, static_cast<float>(goes), static_cast<float>(film_ran / kFps)), off);
          faces = faces_told = TurnWithThePlan(faces_told, static_cast<float>(TakeHeadingAt(now / kFps)), static_cast<float>(film_ran / kFps));
        }
        if (goes_on) legs_told = std::min(5.5, (TakeMetresAt(now / kFps + 0.46) - TakeMetresAt(now / kFps + 0.45)) / 0.01);
        // The clips: one from the film's start, another that begins while it plays, over and over.
        Clip clip;
        clip.start = now < kSecondClip ? 0 : kSecondClip;
        clip.length = 100000;
        PerformanceTell want;
        want.path = "Performances/Money/Count it";
        want.clip_start = clip.start;
        want.world_ms = world_clock.ms();
        want.phase = PerformancePhase(clip, now, kFps, kClipSeconds, true);
        want.rate = goes_on ? 1.0f / per_film : 0.0f;
        PerformanceTell as_told = clip_told;
        if (by == By::Wall) as_told.world_ms = want.world_ms - (now - clip_told.world_ms) / kFps * 1000.0 * per_film;   // by the film's own time
        if (TellAgain(as_told, want, kClipSeconds, true, want.rate == 0 ? 0.001f : kPerformanceTolerance)) {
          clip_told = want;
          if (by == By::Wall) clip_told.world_ms = now;
          phase = want.phase;
          clip_rate = want.rate;
          ++tells;
        }
      }
    }
    // The picture is made. In a frame with no tick the camera stands, as the film does, till the next.
    const bool shown = ticks && !(frames.locked_every != 0 && tick % frames.locked_every == 4);
    if (pause_at != 0 && shown && f < pause_at) {   // from the last picture before the pause: the step made with it counts
      runs = true;
      film_began = doc.scene_time();
      world_began = world_seconds;
    }
    if (!shown || (!doc.playing() && pause_at == 0) || f < pause_at) continue;
    if (pause_at != 0 && f > pause_at + 8) break;
    if (!runs) {
      runs = true;
      film_began = doc.scene_time();
      world_began = world_seconds;
      if (pause_at == 0) continue;
    }
    ++stood;
    const double film = doc.scene_time();
    if (film > static_cast<double>(track->poses.size()) - 30) break;
    Off off;
    if (film_speed <= 1 && !ramp) off.film_ms = std::fabs((film - film_began) / kFps - (world_seconds - world_began)) * 1000.0;
    const VehiclePose should = TrackAt(*track, film);
    off.metres = std::hypot(car[0] - should.position[0], car[2] - should.position[2]);
    off.degrees = std::fabs(std::remainder(car_heading - should.heading, 2 * 3.14159265358979)) * kDegrees;
    const int clip_from = film < kSecondClip ? 0 : kSecondClip;
    if (clip_told.clip_start == clip_from) {
      const double apart = std::fabs(phase - std::fmod((film - clip_from) / kFps / kClipSeconds, 1.0));
      off.clip = std::min(apart, 1.0 - apart) * kClipSeconds;
    } else {
      ++late;   // it began within this frame's step: told in the next
    }
    off.walk = std::fabs(walker - TakeMetresAt(film / kFps));
    off.turned = std::fabs(std::remainder(faces - TakeHeadingAt(film / kFps), 2 * 3.14159265358979)) * kDegrees;
    most.Most(off);
  }
  CHECK(late <= 1 && stood > 0);
  most.puts = puts;
  if (print) {
    std::printf("  %-24s x%-4.2f%s  film %8.2f ms  vehicle %6.1f cm %6.2f deg  clip %6.1f ms (%d tells)  walker %6.1f cm  put %d times\n", frames.name.c_str(),
                film_speed, ramp ? " ramp" : freezes ? " held" : "     ", most.film_ms, most.metres * 100, most.degrees, most.clip * 1000, tells, most.walk * 100, puts);
  }
  return most;
}

void TestEverythingKeepsToTheFilm(bool print) {
  for (const Frames& frames : EveryKind()) {
    for (const float speed : {1.0f, 0.25f, 2.0f}) {
      const Off off = Play(frames, By::Game, speed, false, print);
      CHECK(off.film_ms <= kMostFilmMs);
      CHECK(off.metres <= kMostMetres);
      CHECK(off.degrees <= kMostDegrees);
      CHECK(off.clip <= kMostClipSeconds);
      CHECK(off.walk <= kMostMetres);
      CHECK(off.turned <= kMostDegrees);
    }
    const Off off = Play(frames, By::Game, 1.0f, true, print);
    CHECK(off.metres <= kMostMetres && off.degrees <= kMostDegrees && off.clip <= kMostClipSeconds && off.walk <= kMostMetres);
    CHECK(off.turned <= kMostDegrees);
    // Into a freeze of the shot and out of it, twice.
    const Off held = Play(frames, By::Game, 1.0f, false, print, 0, true);
    CHECK(held.film_ms <= kMostFilmMs);
    CHECK(held.metres <= kMostMetres && held.degrees <= kMostDegrees && held.clip <= kMostClipSeconds && held.walk <= kMostMetres);
    CHECK(held.turned <= kMostDegrees);
  }
}

// A long frame just as the car runs into something: nobody could tell that the frame would last, the car goes on at the speed
// it had, and is where the film has it in that very picture. 16 cm off, and back within five frames, was seen in the game.
void TestAHitchAtTheWorstMoment(bool print) {
  Off most;
  const size_t about = static_cast<size_t>(kHitAt * 30);
  for (size_t at = about - 8; at < about + 8; ++at) {
    Frames frames = Steady("a hitch at a hit", 1.0 / 30, 12);
    frames.seconds[at] = 0.5;
    most.Most(Play(frames, By::Game, 1.0f, false, false, 0, false, true));
  }
  if (print) std::printf("a hitch as it hits something: vehicle %.1f cm %.2f deg\n", most.metres * 100, most.degrees);
  CHECK(most.metres <= kMostMetres && most.degrees <= kMostDegrees);
}

// At a tenth of its speed a frame moves the world 3 ms. What the tyres take is made up for there too: the car goes by itself,
// and is not put back on its drive again and again.
void TestASlowFilmGoesSmoothly(bool print) {
  for (const double frame : {1.0 / 30, 1.0 / 60}) {
    const Off off = Play(Steady("slow", frame, 110), By::Game, 0.1f, false, print);
    CHECK(off.metres <= kMostMetres && off.degrees <= kMostDegrees && off.clip <= kMostClipSeconds && off.walk <= kMostMetres);
    CHECK(off.puts <= 2);
    if (print) std::printf("a tenth of the speed: put %d times\n", off.puts);
  }
}

// Paused at any moment, in the bend, at a sprint, between two clips: the step under way is made, and then everything
// stands where the film does.
void TestAPauseLeavesEverythingInItsPlace(bool print) {
  Off most;
  for (const Frames& frames : EveryKind()) {
    for (const float speed : {1.0f, 0.25f}) {
      // Within the film's 13 seconds: the slow kinds come to them in fewer frames.
      for (const size_t at : {40, 67, 88, 101, 121, 150}) most.Most(Play(frames, By::Game, speed, false, false, at));
    }
  }
  CHECK(most.metres <= kMostMetres && most.degrees <= kMostDegrees && most.clip <= kMostClipSeconds && most.walk <= kMostMetres);
  CHECK(most.film_ms <= kMostFilmMs);
  if (print) {
    std::printf("paused: vehicle %.1f cm %.2f deg, clip %.1f ms, walker %.1f cm\n", most.metres * 100, most.degrees, most.clip * 1000,
                most.walk * 100);
  }
}

// Counted by the wall, as it was, the same film is off by what was seen in the game: the test sees what it is for.
void TestByTheWallItDoesNot(bool print) {
  double metres = 0, clip = 0;
  for (const Frames& frames : EveryKind()) {
    const Off off = Play(frames, By::Wall, 1.0f, false, print);
    metres = std::max(metres, off.metres);
    clip = std::max(clip, off.clip);
  }
  CHECK(metres > 0.3 && clip > 0.15);
}

// A recording made at an uneven frame rate, with hitches in it: what is stamped is where the person was at that moment
// of their own time, whatever the frames took.
void TestARecordingIsEvenWhateverTheFramesWere(bool print) {
  double slow = 0;
  for (const Frames& frames : EveryKind()) {
    double most[2] = {0, 0};
    GameTimer plain, scaled;
    GameClock clock;
    // Off from a stand to 20 m/s, by the game's own time.
    const auto driven = [](double t) { return t < 5 ? 2.0 * t * t : 50 + 20 * (t - 5); };
    double world = 0, wall = 0, wall_since = 0, place = 0;
    std::vector<std::array<double, 3>> samples;   // by the wall, by the game, the place
    // The clock has run before the recording begins: its first read of a timer says nothing.
    clock.Step(0, &plain, &scaled, 1, 0);
    for (size_t f = 0; f < frames.seconds.size(); ++f) {
      const float step = GameStepOf(static_cast<float>(frames.seconds[f]), 1.0f, kLeastGameStep, 0);
      PassFrame(&plain, step);
      PassFrame(&scaled, step);
      wall += frames.seconds[f];
      wall_since += frames.seconds[f];
      world += step;
      place = driven(world);
      if (frames.no_tick_every == 0 || f % static_cast<size_t>(frames.no_tick_every) != 7) {
        clock.Step(wall_since, &plain, &scaled, 1, 0);
        wall_since = 0;
        samples.push_back({wall, clock.total().frame, place});
      }
    }
    for (size_t i = 0; i < samples.size(); ++i) {
      for (int by = 0; by < 2; ++by) {
        most[by] = std::max(most[by], std::fabs(samples[i][2] - driven(samples[i][static_cast<size_t>(by)])));
      }
    }
    CHECK(most[1] <= kMostMetres);
    slow = std::max(slow, most[0]);
    if (print) std::printf("  %-24s recorded: by the wall %7.2f m off, by the game %5.2f m\n", frames.name.c_str(), most[0], most[1]);
  }
  CHECK(slow > 1);   // by the wall, a hitch is in the recording as a car that stood
}

// --- a video's pictures (core/exact_step.h) --------------------------------------------------------

// What a picture shows: where the vehicle, the one on foot and the clip are, and the moment of the film.
struct Shown {
  double film = 0, x = 0, z = 0, heading = 0, walk = 0, phase = 0;
  int missed = 0;   // frames just before it in which nobody could put the vehicle back: no tick, or the editor had the film
};

constexpr double kSameMetres = 0.001;          // a video and its film: a millimetre for someone on foot,
constexpr double kSameCarMetres = 0.0051;      // five for a vehicle, which its springs carry (core/drive_hold.h DriveShownOff),
constexpr double kMissedCarMetres = 0.0016;    // and what it goes on by in a standing frame at 16 m/s, the most of ADrive,
constexpr double kSameDegrees = 0.12;          // a tenth of a degree,
constexpr double kSameClipSeconds = 0.001;     // a thousandth of a second of a clip

// Makes a video of the film, `video_fps` pictures a second, on a PC whose frames come as `frames` has them (over and
// over). `lost`: no script at all runs in every so many of the game's frames, so nothing puts the floor back in them.
std::vector<Shown> MakeAVideo(const Frames& frames, double video_fps, double film_speed, int lost, int* ticks_taken) {
  const std::shared_ptr<DriveTrack> track = ADrive();
  constexpr float kClipSeconds = 3.7f;
  const double first = 30, last = 620;   // the drive under way from the first picture on, to after its end
  const double each = film_speed * kFps / video_fps;
  const int pictures = static_cast<int>((last - first) / each);

  // The game.
  GameTimer plain, scaled;
  Told told;   // at a speed of 0: it stands
  const VehiclePose begins = TrackAt(*track, first);
  double car[3] = {begins.position[0], 1.5, begins.position[2]}, car_heading = begins.heading;
  float car_velocity[3] = {}, car_spin = 0;
  double walker = TakeMetresAt(first / kFps), legs = 0, legs_told = 0;
  double phase = 0;
  float clip_rate = 0;
  Uneven bumps;
  bumps.state += static_cast<uint32_t>(frames.seconds.size());

  // The director's tick, and the video's thread.
  GameClock clock;
  StepOrder order;
  FloorTold floor;
  WorldClock world_clock;
  PerformanceTell clip_told;
  order.Begin(each / kFps);
  told.floor = order.Stands();
  float stands = told.floor;   // the floor put back after a step
  double film = first, to = first;
  int picture = 0, part = 0, shown_for = -1;
  bool asked = false;
  std::vector<Shown> shown;
  double wall_since = 0;
  int tick = 0, missed = 0;
  int f = 0;
  for (; picture < pictures && f < 200000; ++f) {
    const float wall = static_cast<float>(frames.seconds[static_cast<size_t>(f) % frames.seconds.size()]);
    const float step = GameStepOf(wall, told.scale, kLeastGameStep, told.floor);
    PassFrame(&plain, GameStepOf(wall, 1.0f, kLeastGameStep, 0));
    PassFrame(&scaled, step);
    wall_since += wall;
    // The game moves its people and vehicles.
    CarGoes(car, &car_heading, car_velocity, car_spin, step, &bumps);
    legs += (legs_told - legs) * std::min(1.0, step * 3.0);
    if (told.scale > 0) walker += legs * step;   // held between the steps (walker::BetweenSteps)
    phase = std::fmod(phase + clip_rate * step / kClipSeconds, 1.0);
    // The video's thread, whenever it comes: asks for the next moment, or reads the picture.
    if (!asked) {
      const double from = picture == 0 ? first : first + (picture - 1) * each, end = first + picture * each;
      const int parts = StepsFor((end - from) / kFps, kLongestGameStep);
      to = from + (end - from) * (part + 1) / parts;
      order.Ask((end - from) / parts / kFps, part + 1 == parts ? each / kFps : -1);
      asked = true;
      shown_for = -1;
      if (++part == parts) part = 0;
    } else if (order.done()) {
      if (part != 0) {
        asked = false;   // one of several steps on the way to the picture
      } else if (++shown_for >= 3) {
        shown.push_back({film, car[0], car[2], car_heading, walker, phase, missed});
        ++picture;
        asked = false;
      }
    }
    ++missed;
    if (lost == 0 || f % lost != 11) {
      // The first script in this frame.
      if (floor.TakeBack(f)) told = Told{0, stands};
      const bool ticks = frames.no_tick_every == 0 || f % frames.no_tick_every != 7;
      if (ticks) {
        ++tick;
        clock.Step(wall_since, &plain, &scaled, told.scale, told.floor);
        wall_since = 0;
        const bool locked = frames.locked_every != 0 && tick % frames.locked_every == 4;
        world_clock.Ran(clock.last().world);
        if (!locked) {
          missed = 0;
          const StepOrder::Now now = order.Tick(clock.total().world, false);
          if (now == StepOrder::Now::Make) film = to;
          const bool tells = now == StepOrder::Now::Tell;
          stands = order.Stands();
          if (!tells) told.floor = stands;
          // The vehicle's speeds through the step; between two of them it has the drive's own, and is kept where that is.
          const DriveStep along = StepAlong(*track, tells ? to : film, tells ? to - film : 0, tells ? order.through() : 0, kFps);
          if (!tells && DriveShownOff(static_cast<float>(std::hypot(car[0] - along.from.position[0], car[2] - along.from.position[2])),
                                      static_cast<float>(std::remainder(car_heading - along.from.heading, 2 * 3.14159265358979)), true,
                                      std::hypot(along.velocity[0], along.velocity[2]) * stands)) {
            car[0] = along.from.position[0];
            car[2] = along.from.position[2];
            car_heading = along.from.heading;
          }
          const float at[3] = {static_cast<float>(car[0]), 1.5f, static_cast<float>(car[2])};
          const float turn[3] = {0, 0, static_cast<float>(car_heading)}, from_turn[3] = {0, 0, along.from.heading};
          const DriveTold drive = DriveTell(at, turn, along.from.position, from_turn, along.velocity, along.spin);
          for (int i = 0; i < 3; ++i) car_velocity[i] = drive.velocity[i];
          car_spin = drive.spin[2];
          if (now == StepOrder::Now::Make) {
            walker = TakeMetresAt(to / kFps);
            legs_told = std::min(5.5, (TakeMetresAt(to / kFps + 0.46) - TakeMetresAt(to / kFps + 0.45)) / 0.01);
          }
          if (!tells) {
            // What the game's own legs left a little off is put (KeepWalks).
            const double off = TakeMetresAt(film / kFps) - walker;
            walker += std::copysign(WalkShift(static_cast<float>(std::fabs(off)), true, 0, 0, kTakeShownWithin), off);
            // A clip is told while the world stands: whatever the game makes of its first frame, nothing passes in it.
            Clip clip;
            clip.start = 0;
            clip.length = 100000;
            PerformanceTell want;
            want.path = "Performances/Money/Count it";
            want.world_ms = world_clock.ms();
            want.phase = PerformancePhase(clip, film, kFps, kClipSeconds, true);
            want.rate = 1.0f;
            if (TellAgain(clip_told, want, kClipSeconds, true, kPictureTolerance, order.stood() * 1000)) {
              clip_told = want;
              phase = want.phase;
              clip_rate = want.rate;
            }
          }
          if (tells) {
            told = Told{SpeedUnder(static_cast<float>(order.step())), static_cast<float>(order.step())};
            floor.Tell(f);
          }
        }
      }
    }
  }
  if (ticks_taken) *ticks_taken = f;
  return shown;
}

double PhaseApart(double a, double b) {
  const double apart = std::fabs(a - b);
  return std::min(apart, 1.0 - apart);
}

// "The same film exported twice should give the same positions and poses on every frame": on a PC that is quick, slow,
// uneven and stalls, with ticks missed, every picture has everything where the film does, and so the same twice.
void TestAVideoIsTheSameTwice(bool print) {
  constexpr float kClipSeconds = 3.7f;
  const std::shared_ptr<DriveTrack> track = ADrive();
  for (const auto& [video_fps, speed] : {std::pair<double, double>{30, 1}, {60, 1}, {24, 0.25}, {24, 2}}) {
    std::vector<Shown> before;
    for (const Frames& frames : EveryKind()) {
      for (const int lost : {0, 41}) {
        int took = 0;
        const std::vector<Shown> video = MakeAVideo(frames, video_fps, speed, lost, &took);
        double plan_metres = 0, plan_degrees = 0, plan_clip = 0, metres = 0, degrees = 0, clip = 0, plan_walk = 0, walk = 0;
        double put_metres = 0;   // off its drive, without what it went on by in the frames nobody could put it back in
        for (size_t i = 0; i < video.size(); ++i) {
          const Shown& one = video[i];
          const VehiclePose should = TrackAt(*track, one.film);
          CHECK(std::fabs(one.film - (30 + static_cast<double>(i) * speed * kFps / video_fps)) < 1e-6);
          const double off = std::hypot(one.x - should.position[0], one.z - should.position[2]);
          plan_metres = std::max(plan_metres, off);
          put_metres = std::max(put_metres, off - one.missed * kMissedCarMetres);
          plan_walk = std::max(plan_walk, std::fabs(one.walk - TakeMetresAt(one.film / kFps)));
          plan_degrees = std::max(plan_degrees, std::fabs(std::remainder(one.heading - should.heading, 2 * 3.14159265358979)) * kDegrees);
          plan_clip = std::max(plan_clip, PhaseApart(one.phase, std::fmod(one.film / kFps / kClipSeconds, 1.0)) * kClipSeconds);
          if (i < before.size()) {
            metres = std::max(metres, std::hypot(one.x - before[i].x, one.z - before[i].z));
            walk = std::max(walk, std::fabs(one.walk - before[i].walk));
            degrees = std::max(degrees, std::fabs(std::remainder(one.heading - before[i].heading, 2 * 3.14159265358979)) * kDegrees);
            clip = std::max(clip, PhaseApart(one.phase, before[i].phase) * kClipSeconds);
          }
        }
        if (print) {
          std::printf("  %-24s%s %2.0f fps x%-4.2f %3zu pictures, %.1f frames each: from the film %.2f mm %.4f deg, on foot %.2f mm, clip %.3f ms, from the first video %.2f mm %.4f deg, %.2f mm, %.3f ms\n",
                      frames.name.c_str(), lost ? " lost" : "     ", video_fps, speed, video.size(), static_cast<double>(took) / static_cast<double>(video.size()),
                      plan_metres * 1000, plan_degrees, plan_walk * 1000, plan_clip * 1000, metres * 1000, degrees, walk * 1000, clip * 1000);
        }
        CHECK(!video.empty() && (before.empty() || before.size() == video.size()));
        CHECK(put_metres <= kSameCarMetres && metres <= 2 * kSameCarMetres);
        if (lost == 0 && frames.no_tick_every == 0) CHECK(plan_metres <= kSameCarMetres);
        CHECK(plan_walk <= kSameMetres && walk <= kSameMetres);
        CHECK(plan_degrees <= kSameDegrees && degrees <= 2 * kSameDegrees);
        // A frame no script ran in has the world a step too far for one picture, made up for in the next: the clips are
        // told anew in both.
        CHECK(plan_clip <= kSameClipSeconds && clip <= kSameClipSeconds);
        if (before.empty()) before = video;   // the first is of a PC at a steady 30 frames a second
      }
    }
  }
}

// --- what lies loose while a video is made (core/physics_rest.h) ------------------------------------

struct LooseVideo {
  double fps, speed;
  int samples;
};

// A thing that lies on another: each step of the world presses it into that by kPressed metres a second, and the next frame of the
// physics sets it right by a speed of the overlap over that frame's length. A whole step of rubbing takes that away again, a standing
// frame does not.
struct LooseThing {
  static constexpr double kPressed = 1.3e-4 * 30, kRubs = 40.0;
  double overlap = 0, speed = 0, way = 0;
  void Goes(double step) {
    speed = std::max(speed, overlap / step);
    way += speed * step;
    speed = std::max(0.0, speed - kRubs * step);
    overlap = kPressed * step;
  }
};

struct LooseWay {
  std::vector<double> at;   // where the thing is, at each picture
  uint32_t ran = 0;         // how often the physics did
  int steps = 0;            // told to the world
  PhysicsCounts counts;
};

// Makes 377 pictures as MakeAVideo does, each of `samples` moments. `scripts_first`: the game asks whether its physics run after the
// frame's scripts have; else before. `rests`: the physics rest between the steps, and the world creeps there.
LooseWay ALooseThing(const Frames& frames, const LooseVideo& video, int lost, bool scripts_first, bool rests) {
  constexpr int kPictures = 377;
  const double each = video.speed / video.fps;   // of the world's, from picture to picture
  const float shutter = video.samples > 1 ? 0.5f : 0.0f;
  GameTimer plain, scaled;
  GameClock clock;
  StepOrder order;
  FloorTold floor;
  PhysicsRest rest;
  rest.Allow(rests);
  LooseThing thing;
  LooseWay made;
  order.Begin(each);
  float stands = rests ? kCreepStep : order.Stands();
  Told told{0, stands};
  double at = 0, wall_since = 0;
  struct Leg {
    double seconds, on, open;
  };
  std::vector<Leg> legs;   // still to be asked for (StepOrder::Ask)
  const auto moment = [&](int i, int j) {
    return (i + (i == 0 ? FirstShutterOffset(j, video.samples, shutter) : ShutterOffset(j, video.samples, shutter))) * each;
  };
  int picture = 0, sample = 0, shown_for = 0, tick = 0;
  bool asked = false;
  for (int f = 0; picture < kPictures && f < 400000; ++f) {
    const float wall = static_cast<float>(frames.seconds[static_cast<size_t>(f) % frames.seconds.size()]);
    const float step = GameStepOf(wall, told.scale, kLeastGameStep, told.floor);
    PassFrame(&plain, GameStepOf(wall, 1.0f, kLeastGameStep, 0));
    PassFrame(&scaled, step);
    wall_since += wall;
    const auto physics = [&] {
      const PhysicsRest::Said said = rest.Of(scaled.frames);
      const bool still = rest.Rests(said, step);
      made.counts.Count(said, still);
      if (still) return;
      ++made.ran;
      thing.Goes(step);
    };
    if (!scripts_first) physics();
    // The video's thread: the next moment, or three frames later the picture of it.
    if (!asked) {
      if (legs.empty()) {
        const double comes = moment(picture, sample);
        const double open = video.samples > 1 ? each - std::min(each, moment(picture + 1, 0) - moment(picture, video.samples - 1)) : -1;
        const int parts = StepsFor(comes - at, kLongestGameStep);
        for (int k = 1; k <= parts; ++k) legs.push_back({(comes - at) / parts, k == parts && sample == 0 ? each : -1, open});
        at = comes;
      }
      order.Ask(legs.front().seconds, legs.front().on, legs.front().open);
      legs.erase(legs.begin());
      asked = true;
      shown_for = 0;
    } else if (order.done()) {
      if (!legs.empty()) {
        asked = false;
      } else if (++shown_for >= 3) {
        asked = false;
        if (++sample == video.samples) {
          sample = 0;
          ++picture;
          made.at.push_back(thing.way);
        }
      }
    }
    if (lost == 0 || f % lost != 11) {
      rest.Made(scaled.frames);
      if (floor.TakeBack(f)) told = Told{0, stands};
      if (frames.no_tick_every == 0 || f % frames.no_tick_every != 7) {
        clock.Step(wall_since, &plain, &scaled, told.scale, told.floor);
        wall_since = 0;
        if (frames.locked_every == 0 || ++tick % frames.locked_every != 4) {
          const bool tells = order.Tick(clock.total().world, false) == StepOrder::Now::Tell;
          stands = rests ? kCreepStep : order.Stands();
          const bool still = StandsNext(RestsWhileItStands(false, true, true, true), tells, 0, stands, stands);
          rest.Tell(still ? FrameTold::Stands : FrameTold::Runs, scaled.frames);
          if (tells) {
            told = Told{SpeedUnder(static_cast<float>(order.step())), static_cast<float>(order.step())};
            floor.Tell(f);
            rest.Tell(FrameTold::Step, scaled.frames);
            ++made.steps;
          } else {
            told.floor = stands;
          }
        }
      }
    }
    if (scripts_first) physics();
  }
  return made;
}

// On every PC what lies loose lies at each picture where it does on a steady one: the physics run once for each step the world was
// told, and once more only where no script came to take it back. Fails if they run in the frames between two steps too: the thing is
// thrown on in each step, by metres in all.
void TestLooseThingsLieStill(bool print) {
  for (const LooseVideo& video : {LooseVideo{30, 1, 1}, {60, 1, 1}, {24, 0.25, 1}, {24, 2, 1}, {60, 0.1, 1}, {30, 1, 8}, {240, 0.1, 8}}) {
    const std::vector<double> steady = ALooseThing(EveryKind().front(), video, 0, false, true).at;
    const auto apart = [&](const LooseWay& way) {
      double most = 0;
      for (size_t i = 0; i < std::min(way.at.size(), steady.size()); ++i) most = std::max(most, std::fabs(way.at[i] - steady[i]));
      return most;
    };
    double most = 0, least = 1e9;
    for (const Frames& frames : EveryKind()) {
      for (const int lost : {0, 41}) {
        for (const bool scripts_first : {false, true}) {
          const LooseWay on = ALooseThing(frames, video, lost, scripts_first, true);
          const LooseWay off = ALooseThing(frames, video, lost, scripts_first, false);
          CHECK(on.at.size() == steady.size() && on.at.size() == off.at.size());
          CHECK(PhysicsAsTold(on.ran, on.counts.told(), on.counts.repeated) && on.counts.against == 0 && on.counts.on_purpose <= 1);
          CHECK(on.ran == static_cast<uint32_t>(on.steps) + on.counts.repeated + on.counts.on_purpose);
          if (lost == 0) CHECK(on.counts.repeated == 0);
          CHECK(!PhysicsAsTold(off.ran, off.counts.told(), off.counts.repeated));
          most = std::max(most, apart(on));
          least = std::min(least, apart(off));
        }
      }
    }
    if (print) {
      std::printf("  %3.0f fps x%-4.2f, %d samples: a loose thing %.3f mm off at most; without the rest at least %.0f mm\n", video.fps,
                  video.speed, video.samples, most * 1000, least * 1000);
    }
    CHECK(steady.size() == 377 && most <= 0.001);
    CHECK(least > (video.speed < 0.25 ? 0.01 : 1.0));
  }
}

// The sound of a video, recorded on a PC that hitches: each picture takes the sound that was heard as the film was at it.
// To a few milliseconds where the frames are even, and exactly at both ends of a stall; never off by more than 50 ms.
void TestAPictureHasTheSoundOfItsMoment() {
  for (const Frames& frames : EveryKind()) {
    SoundWay way;
    double wall = 100, film = 0;
    std::vector<std::pair<double, double>> heard;
    for (const double seconds : frames.seconds) {
      way.Add(wall, film);
      heard.push_back({film, wall});
      wall += seconds;
      film += GameStepOf(static_cast<float>(seconds), 1, kLeastGameStep, 0) * kFps;
    }
    way.Thin();
    CHECK(way.size() < heard.size() / 4);
    const auto off = [&](size_t i) { return std::fabs(way.SecondsAt(heard[i].first, kFps) - heard[i].second); };
    double most = 0;
    for (size_t i = 0; i < heard.size(); ++i) {
      most = std::max(most, off(i));
      const bool stall = i + 1 < heard.size() && frames.seconds[i] > kLongestGameStep + 0.051f;
      if (stall) CHECK(off(i) < 1e-9 && off(i + 1) < 1e-9);
    }
    const bool even = *std::max_element(frames.seconds.begin(), frames.seconds.end()) ==
                      *std::min_element(frames.seconds.begin(), frames.seconds.end());
    CHECK(most <= (even ? 0.003 : 0.051));
    CHECK(off(0) < 1e-9 && off(heard.size() - 1) < 1e-9);
    CHECK(std::fabs(way.SecondsAt(heard.back().first + kFps, kFps) - heard.back().second - 1) < 1e-9);
    for (double at = 0, last = -1; at < heard.back().first; at += 0.37) {
      const double seconds = way.SecondsAt(at, kFps);
      CHECK(seconds >= last);
      last = seconds;
    }
  }
  SoundWay way;
  CHECK(way.SecondsAt(5, kFps) == 0);
  way.Add(1, 10);
  way.Add(2, 10);    // it stood at its first frame
  way.Add(3, 70);
  way.Add(3, 90);    // a mark of a moment that is taken
  CHECK(way.SecondsAt(3, kFps) == 2);
  CHECK(way.SecondsAt(40, kFps) == 2.5);
}

// A game that is too slow for the film's sound costs the sound, and never the pictures.
void TestASlowGameCostsTheSoundAlone() {
  const auto follows = [](std::vector<bool> slow, int stopped_at) {
    int tries = 1;
    for (;; ++tries) {
      const AfterSoundPass then = FollowsSoundPass(tries == stopped_at, slow[static_cast<size_t>(tries - 1)], tries, 2);
      if (then != AfterSoundPass::Again) return std::make_pair(then, tries);
    }
  };
  CHECK(follows({false}, 0) == std::make_pair(AfterSoundPass::Pictures, 1));
  CHECK(follows({true, false}, 0) == std::make_pair(AfterSoundPass::Pictures, 2));
  CHECK(follows({true, true}, 0) == std::make_pair(AfterSoundPass::Silent, 2));
  CHECK(follows({true}, 1) == std::make_pair(AfterSoundPass::Nothing, 1));
  CHECK(follows({true, true}, 2) == std::make_pair(AfterSoundPass::Nothing, 2));
}

// Marks a little early and late, as every tick's are: fitted to each, a sound goes up and down by several percent from one
// picture to the next. On the thinned way it keeps its pitch, in slow motion too, and beside a stall.
void TestASoundKeepsItsPitch() {
  for (const double speed : {1.0, 0.25}) {
    for (const double stall : {0.0, 0.8}) {
      Uneven uneven;
      SoundWay raw;
      for (int i = 0; i < 720; ++i) {
        const double late = 0.002 * (uneven.Next() - 0.5);
        raw.Add(50 + i / 60.0 + (i > 300 ? stall : 0) + late, i / 60.0 * speed * kFps);
      }
      SoundWay thin = raw;
      thin.Thin();
      // The most a picture's piece is longer or shorter than it should be, in parts of its length; without the stall's own.
      const auto wobble = [&](const SoundWay& way) {
        double most = 0;
        for (int i = 1; i < 11 * 60; ++i) {
          if (i >= 299 && i <= 302) continue;
          const double from = i / 60.0 * speed * kFps, to = (i + 1) / 60.0 * speed * kFps;
          most = std::max(most, std::fabs((way.SecondsAt(to, kFps) - way.SecondsAt(from, kFps)) * 60 - 1));
        }
        return most;
      };
      CHECK(wobble(raw) > 0.05);
      CHECK(wobble(thin) < 0.01);
    }
  }
}

// What is too short to thin stays, and one that stands without a long frame is not smoothed over.
void TestAThinnedWayKeepsWhatItNeeds() {
  SoundWay none;
  none.Thin();
  CHECK(none.empty() && none.SecondsAt(5, kFps) == 0);
  SoundWay two;
  two.Add(1, 0);
  two.Add(1.2, 6);
  two.Thin();
  CHECK(two.size() == 2 && std::fabs(two.SecondsAt(3, kFps) - 1.1) < 1e-9);
  SoundWay stands;   // the film waits 0.4 s in ticks of 1/60 s
  for (int i = 0; i < 600; ++i) stands.Add(i / 60.0, (i < 200 ? i : std::max(200, i - 24)) / 60.0 * kFps);
  stands.Thin();
  for (int i = 0; i < 600; i += 5) {
    if (i >= 200 && i <= 224) continue;
    CHECK(std::fabs(stands.SecondsAt((i < 200 ? i : i - 24) / 60.0 * kFps, kFps) - i / 60.0) <= 0.051);
  }
}

// What `sync` says of the game: the most of each thing, and a video's pictures as a table that is the same for the same.
void TestTheWatchKeepsTheMostOfEach() {
  SyncWatch watch;
  SyncRow row;
  row.item = 3;
  row.kind = 'v';
  watch.Add(row);
  CHECK(watch.rows() == 0);   // not asked for
  watch.Begin();
  for (int i = 0; i < 4; ++i) {
    row.tick = static_cast<uint64_t>(i);
    row.metres = 0.02f * static_cast<float>(i);
    row.picture = i == 2;
    watch.Add(row);
  }
  row.kind = 'c';
  row.clip_ms = 20;
  row.metres = 0;
  row.picture = false;
  watch.Add(row);
  CHECK(watch.rows() == 5);
  CHECK(watch.offs().size() == 2);
  const SyncOff& car = watch.offs().at({3, 'v'});
  CHECK(car.rows == 4 && car.over == 1);
  CHECK(std::fabs(car.metres - 0.06f) < 1e-6f && std::fabs(car.sum - 0.12) < 1e-6);
  CHECK(watch.offs().at({3, 'c'}).over == 1);
  const std::string pictures = watch.Csv(true), all = watch.Csv(false);
  CHECK(std::count(pictures.begin(), pictures.end(), '\n') == 2);
  CHECK(std::count(all.begin(), all.end(), '\n') == 6);
  const auto commas = [](const std::string& text, size_t line) {
    size_t at = 0;
    for (size_t i = 0; i < line; ++i) at = text.find('\n', at) + 1;
    const std::string one = text.substr(at, text.find('\n', at) - at);
    return std::count(one.begin(), one.end(), ',');
  };
  CHECK(commas(pictures, 0) == commas(pictures, 1));
  CHECK(commas(all, 0) == commas(all, 1));
  watch.End();
  watch.Add(row);
  CHECK(watch.rows() == 5);
}

void TestAStepIsMadeOnceAndItsRestMadeUpFor() {
  using Now = StepOrder::Now;
  StepOrder order;
  order.Begin();
  double world = 100;
  CHECK(order.Tick(world, false) == Now::Nothing);
  order.Ask(0.04);
  CHECK(order.Tick(world += 1e-6, false) == Now::Tell);
  CHECK(std::fabs(order.step() - 0.04) < 2e-6);
  CHECK(order.Tick(world, false) == Now::Tell);            // the game counted no time in that frame: again
  CHECK(order.Tick(world += order.step(), false) == Now::Make);
  CHECK(!order.done());
  CHECK(order.Tick(world += 1e-6, true) == Now::Nothing);  // something else is under way
  CHECK(order.Tick(world += 1.0 / 30, true, true) == Now::Nothing);
  CHECK(order.Tick(world += 1.0 / 30, false, true) == Now::Stand);   // the last frame of that was told a tick ago
  CHECK(order.done());
  CHECK(order.ahead() < 3e-6 && std::fabs(order.aside() - 2.0 / 30) < 1e-9);
  CHECK(order.Tick(world += 1e-6, false) == Now::Nothing);
  // A step made twice over: the next is as much shorter, and one it covers whole is not made.
  order.Ask(0.04);
  CHECK(order.Tick(world, false) == Now::Tell);
  CHECK(order.Tick(world += 0.08, false) == Now::Make);
  CHECK(order.Tick(world, false) == Now::Stand);
  CHECK(std::fabs(order.ahead() - 0.04) < 1e-5);
  order.Ask(0.03);
  CHECK(order.Tick(world, false) == Now::Make);
  CHECK(order.step() == 0);
  CHECK(order.Tick(world, false) == Now::Stand);
  order.Ask(0.03);
  CHECK(order.Tick(world, false) == Now::Tell);
  CHECK(std::fabs(order.step() - 0.02) < 1e-5);
  // In a freeze: no step, and the picture comes all the same.
  CHECK(order.Tick(world += order.step(), false) == Now::Make);
  CHECK(order.Tick(world, false) == Now::Stand);
  order.Ask(0);
  CHECK(order.Tick(world, false) == Now::Make);
  CHECK(order.Tick(world, false) == Now::Stand);

  FloorTold floor;
  CHECK(!floor.TakeBack(5));
  floor.Tell(5);
  CHECK(!floor.TakeBack(5));   // the step is not counted before the next frame
  CHECK(!floor.Made() && floor.TakeBack(6));
  CHECK(!floor.TakeBack(6) && !floor.told());
  CHECK(!floor.TakeBack(7) && floor.Made() && !floor.Made());   // asked a frame late, and told once

  CHECK(StepsFor(0, kLongestGameStep) == 1);
  CHECK(StepsFor(1.0 / 24, kLongestGameStep) == 1);
  CHECK(StepsFor(1.0 / 15, kLongestGameStep) == 1);
  CHECK(StepsFor(2.0 / 24, kLongestGameStep) == 2);
  CHECK(StepsFor(4.0 / 24, kLongestGameStep) == 3);
}

// The game's world while a video is made, a tick of the director's in each of its frames.
struct AVideosWorld {
  GameTimer plain, scaled;
  GameClock clock;
  StepOrder order;
  Told told;
  int longer = 0, longs = 0;   // since the last picture's moment: frames that stood longer than the one before, and the long ones
  std::function<void(StepOrder::Now)> each;   // what else the director does in its tick

  explicit AVideosWorld(double on) {
    order.Begin(on);
    clock.Step(0, &plain, &scaled, 0, 0);
    order.Tick(0, false);
    told = Told{0, order.Stands()};
  }
  StepOrder::Now Frame(bool waits = false, bool aside = false) {
    const float step = GameStepOf(1.0f / 60, told.scale, kLeastGameStep, told.floor);
    PassFrame(&plain, GameStepOf(1.0f / 60, 1, kLeastGameStep, 0));
    PassFrame(&scaled, step);
    clock.Step(1.0 / 60, &plain, &scaled, told.scale, told.floor);
    const StepOrder::Now now = order.Tick(clock.total().world, waits, aside);
    const float before = told.scale > 0 ? kStandStep : told.floor;   // after a step they may be long again
    const float goes = static_cast<float>(order.step());
    told = now == StepOrder::Now::Tell ? Told{SpeedUnder(goes), goes} : Told{0, order.Stands()};
    if (told.scale == 0 && told.floor > before) ++longer;
    if (told.scale == 0 && told.floor == kStandStep) ++longs;
    if (each) each(now);
    return now;
  }
  // On by `seconds` of the world's, `on` and `open` as StepOrder::Ask has them: until it stands there.
  void To(double seconds, double on, double open = -1) {
    const int parts = StepsFor(seconds, kLongestGameStep);
    for (int k = 1; k <= parts; ++k) {
      order.Ask(seconds / parts, k == parts ? on : -1, open);
      while (!order.done()) {
        if (Frame() != StepOrder::Now::Make || k < parts || on < 0) continue;
        longer = 0;
        longs = told.floor == kStandStep ? 1 : 0;
      }
    }
  }
};

// A film of `fps` pictures a second at `speed`, each picture of `samples` moments over `shutter` of its time and of `frames` of the game's
// in all. `goes`: to each sample's moment, in the world's seconds from the first picture; `seen`: once it is there.
struct AFilm {
  double fps = 30, speed = 1;
  int samples = 1;
  float shutter = 0;
  int frames = 7;

  double step() const { return speed / fps; }   // of the world's, from picture to picture
  double Moment(int i, int j) const {
    return (i + (i == 0 ? FirstShutterOffset(j, samples, shutter) : ShutterOffset(j, samples, shutter))) * step();
  }
  double Open(int i) const { return samples > 1 ? step() - std::min(step(), Moment(i + 1, 0) - Moment(i, samples - 1)) : -1; }
  template <class Goes, class Seen>
  void Make(AVideosWorld* world, int pictures, Goes&& goes, Seen&& seen) const {
    double at = 0;
    for (int i = 0; i < pictures; ++i) {
      for (int j = 0; j < samples; ++j) {
        const double comes = Moment(i, j);
        goes(i, j, comes);
        world->To(comes - at, j == 0 ? step() : -1, Open(i));
        at = comes;
        seen(i, j, comes);
        // It took three of them to come: the step is told, made, and all is put there.
        for (int k = 3; k < std::max(4, frames / samples); ++k) world->Frame();
      }
    }
  }
};

// A video of 377 pictures, each taken from 5 to 200 of the game's frames: what the world goes on by in those is taken off the
// steps, so it is where the film is at each picture, to 0.02 ms. A frame of a ten-thousandth of a second was counted as one
// that stands or not as its rounding fell, and the world was up to seconds further at the end.
//
// The later samples of a picture are off by no more than the world may stand in it (StepOrder::Room), and with a film camera's shutter by
// nothing on a PC that takes as many frames as measured. Fails if all the frames of a picture count against that, also those a step to a
// sample has taken off since: at 60 pictures a second with eight samples the world crept in each one. And if the way after the last sample
// is not looked at: the first picture's shutter opens on its frame and closes later, and the second one came 0.15 ms late.
void TestAVideosWorldIsWhereItsFilmIs(bool print) {
  for (const double fps : {24.0, 30.0, 60.0, 240.0}) {
    for (const auto& [samples, shutter] : {std::pair<int, float>{1, 0.0f}, {2, 0.0f}, {8, 0.0f}, {8, 0.5f}, {8, 1.0f}}) {
      for (const double speed : {4.0, 1.0, 0.25, 0.1}) {
        for (const int frames : {5, 20, 76, 200}) {
          const AFilm film{fps, speed, samples, shutter, frames};
          AVideosWorld world(film.step());
          double most = 0, later = 0, began = 0;
          constexpr double kCreeps = 3e-4;   // what 200 creeping frames come to, and more
          int longs = 0, longer = 0;
          film.Make(
              &world, 377,
              [&](int i, int j, double) {
                if (j > 0 || i == 0) return;
                longs = std::max(longs, world.longs);
                longer += world.longer;
              },
              [&](int i, int j, double at) {
                // By the world's own clock, from where it stood as the first step was told.
                const double goes = world.clock.total().world - world.order.ahead() - at;
                if (i == 0 && j == 0) began = goes;
                CHECK(std::fabs(goes - began) <= 2e-5);
                CHECK(world.order.missed() <= (j == 0 ? 2e-5 : StepOrder::Room(film.step(), film.Open(i)) + kCreeps));
                double& off = j == 0 ? most : later;
                off = std::max(off, std::fabs(world.order.missed()));
              });
          if (print) {
            std::printf("  %3.0f fps, %d samples over %.1f, x%-4.2f, %3d frames each: %.4f ms off, the later samples %.3f of %.3f ms, %d "
                        "long frames to a picture, %d short of them\n",
                        fps, samples, shutter, speed, frames, most * 1000, later * 1000,
                        StepOrder::Room(film.step(), film.Open(1)) * 1000, longs, world.order.crept());
          }
          CHECK(most <= 2e-5);
          CHECK(std::fabs(world.order.most_missed() - std::max(most, later)) < 1e-6);
          CHECK(longer == 0);
          // Of a film at its own speed none has to creep, but at 60 pictures a second and more or on a slow PC.
          if (speed >= 1 && fps <= 30 && samples < 8 && frames <= 20) CHECK(world.order.crept() == 0);
          // The presets Best and For editing: 60 to 75 frames to a picture.
          if (speed >= 1 && fps <= 60 && shutter > 0 && frames <= 76) CHECK(world.order.crept() == 0 && later <= 2e-5);
        }
      }
    }
  }
  CHECK(StepOrder::Room(1.0 / 30, -1) == StepOrder::kMostStands / 30);
  CHECK(StepOrder::Room(1.0 / 30, 0) == StepOrder::kMostApart && StepOrder::Room(0.003, 0) == StepOrder::kMostStands * 0.003);
  CHECK(StepOrder::Room(1.0 / 60, 0.9 / 60) < 0.1 / 60 && StepOrder::Room(0, 0) == 0);   // a shutter that is hardly shut; to the end
}

// A vehicle on its drive in a video: while the world stands it is held where the film is, and the step after that is as much shorter, but
// not the way it has to go in it. Fails if its speed is worked out over the step alone: with eight samples at 60 pictures a
// second it was told up to four times its own, and was thrown with that by whatever it met, or blew up, in the step.
void TestAVehicleKeepsItsSpeedInAVideo(bool print) {
  constexpr double kSpeed = 20;   // metres a second
  DriveTrack track;
  track.fps = kFps;
  for (int i = 0; i <= 400; ++i) {
    VehiclePose pose;
    pose.position[2] = static_cast<float>(-kSpeed * i / kFps);
    track.poses.push_back(pose);
  }
  for (const AFilm& film : {AFilm{30, 1, 1, 0.0f, 7}, AFilm{60, 1, 1, 0.0f, 7}, AFilm{30, 1, 1, 0.0f, 100}, AFilm{30, 1, 2, 0.0f, 20},
                            AFilm{30, 1, 8, 0.5f, 64}, AFilm{60, 1, 8, 0.5f, 64}, AFilm{60, 1, 8, 0.5f, 76}}) {
    AVideosWorld world(film.step());
    double shows = 0, to = 0, car = 0, most = 0, least = 1e9, off = 0;   // the film's frames, and how far the vehicle came
    float velocity = 0;
    int puts = 0;
    const auto apart = [&] { return std::fabs(car - shows * kSpeed / kFps); };   // metres
    world.each = [&](StepOrder::Now now) {
      car += velocity * world.clock.last().world;
      if (now == StepOrder::Now::Make) shows = to;
      const bool tells = now == StepOrder::Now::Tell;
      const DriveStep along = StepAlong(track, tells ? to : shows, tells ? to - shows : 0, tells ? world.order.through() : 0, kFps);
      if (!tells && DriveShownOff(static_cast<float>(apart()), 0, true, static_cast<float>(kSpeed) * world.order.Stands())) {
        car = shows * kSpeed / kFps;
        ++puts;
      }
      const float at[3] = {0, 0, static_cast<float>(-car)}, turn[3] = {};
      velocity = -DriveTell(at, turn, along.from.position, turn, along.velocity, along.spin).velocity[2];
      if (!tells) return;
      most = std::max(most, static_cast<double>(velocity));
      least = std::min(least, static_cast<double>(velocity));
    };
    film.Make(
        &world, 100, [&](int, int, double comes) { to = comes * kFps; }, [&](int, int, double) { off = std::max(off, apart()); });
    if (print) {
      std::printf("  %2.0f fps, %d samples, %3d frames each: told %.2f to %.2f of its speed for a step, %.1f mm off, put %.1f times a "
                  "picture\n",
                  film.fps, film.samples, film.frames, least / kSpeed, most / kSpeed, off * 1000, puts / 100.0);
    }
    CHECK(least >= 0.99 * kSpeed && most <= 1.055 * kSpeed);
    CHECK(off <= kSameCarMetres);
  }
}

// A clip that plays through a video is told once. The world goes on a little in the frames a picture is taken from, and the clip with it,
// but the next step is as much shorter. Fails if those count against it: past 0.9 ms of them it began anew in the middle of a picture,
// and again after the step. `ready`: the frame it can be told in for the first time, which may be one the world stands in; that is
// told once more after the next step, for it had not gone on by what the world had.
void TestAClipIsToldOnceInAVideo() {
  constexpr float kClipSeconds = 90;
  for (const AFilm& film : {AFilm{30, 1, 1, 0.0f, 30}, AFilm{30, 1, 2, 0.0f, 20}, AFilm{30, 1, 8, 0.0f, 64}, AFilm{60, 1, 8, 0.5f, 76}}) {
    for (const int ready : {0, 110}) {
      AVideosWorld world(film.step());
      double shows = 0, to = 0, plays = 0, ms = 0, off = 0;
      int tells = 0, ticks = 0;
      PerformanceTell told;
      world.each = [&](StepOrder::Now now) {
        ms += world.clock.last().world * 1000;
        plays += world.clock.last().world;
        if (now == StepOrder::Now::Make) shows = to;
        if (now == StepOrder::Now::Tell || ++ticks <= ready) return;
        PerformanceTell want;
        want.path = "Performances/Money/Count it";
        want.phase = shows / kClipSeconds;
        want.rate = 1;
        want.world_ms = ms;
        if (!TellAgain(told, want, kClipSeconds, false, kPictureTolerance, world.order.stood() * 1000)) return;
        told = want;
        plays = shows;
        ++tells;
      };
      film.Make(
          &world, 100, [&](int, int, double comes) { to = comes; },
          [&](int i, int j, double) {
            if (j == 0 && i > 5) off = std::max(off, std::fabs(plays - shows));
          });
      CHECK(tells >= 1 && tells <= (ready ? 2 : 1));
      CHECK(off <= kSameClipSeconds);
    }
  }
}

// A freeze of the shot is one stand before one step: a third of that is all its frames may take, whatever number of pictures
// is made of it. One to the end of the film has no step after it, and creeps.
void TestAFreezeIsOneStand() {
  constexpr double kStep = 1.0 / 30;
  AVideosWorld world(kStep);
  world.To(0, kStep);
  for (int k = 0; k < 20; ++k) world.Frame();
  world.To(kStep, kStep);
  for (int i = 0; i < 150; ++i) {
    for (int k = 0; k < 17; ++k) world.Frame();
    world.To(0, -1);
  }
  CHECK(world.longs > StandStep::kApartFrames && world.longs * static_cast<double>(kStandStep) <= kStep / 3 + 1e-6);
  CHECK(world.longer == 0 && world.told.floor == kCreepStep);
  // Something was made in it: the world ran for that, which is not the film's.
  world.told = Told{SpeedUnder(1.0f / 30), 1.0f / 30};
  world.Frame(true, true);
  world.To(kStep, 0);
  CHECK(std::fabs(world.order.missed()) < 1e-6 && world.order.crept() == 1);
  CHECK(std::fabs(world.clock.total().world - world.order.aside() - 2 * kStep) < 2e-4 && world.order.aside() > 0.033);
  CHECK(world.told.floor == kCreepStep);
}

// A step that never comes: the world goes on in the frames it stands in, by over a millisecond every few of them, and that is
// no sign of life. Only what it runs for something else is.
void TestAStepThatNeverComesIsAStall() {
  AVideosWorld world(1.0 / 30);
  for (int i = 0; i < 45 * 60; ++i) world.Frame(true);
  CHECK(world.clock.total().world > 0.001 && world.order.aside() == 0);
  world.told = Told{SpeedUnder(1.0f / 30), 1.0f / 30};
  world.Frame(true, true);
  CHECK(world.order.aside() > 0.03);
}

void TestTheTimersStep() {
  constexpr float kFloor = 1.0f / 3000;
  auto near = [](float a, float b) { return std::fabs(a - b) < 1e-7f; };
  CHECK(near(GameStepOf(0.04f, 1, kLeastGameStep, kFloor), 0.04f));
  CHECK(near(GameStepOf(0.5f, 1, kLeastGameStep, kFloor), kLongestGameStep));   // a slow frame is a short one to the world
  CHECK(near(GameStepOf(0.01f, 1, kLeastGameStep, kFloor), kLeastGameStep));
  CHECK(near(GameStepOf(0.04f, 0.5f, kLeastGameStep, kFloor), 0.02f));
  CHECK(near(GameStepOf(0.04f, 0, kLeastGameStep, kFloor), kFloor));            // a speed of 0 is not a stand
  CHECK(near(GameStepOf(0.04f, 0, kLeastGameStep, 0.05f), 0.05f));              // and a floor is a step of any length
  CHECK(near(GameStepOf(0.04f, 1, kLeastGameStep, 0.05f), 0.04f));              // which a speed of exactly 1 does not look at
}

// Beside a step told outright the world has a speed, or the game holds its sounds: no frame may go past the step by it.
void TestASpeedBesideAStep() {
  for (const float step : {1e-4f, 1.0f / 144, 1.0f / 60, 1.0f / 30, 0.05f, kLongestGameStep}) {
    CHECK(SpeedUnder(step) > 0 && SpeedUnder(step) < 1);
    for (const float wall : {0.001f, 1.0f / 60, 1.0f / 30, 0.05f, 0.5f}) CHECK(GameStepOf(wall, SpeedUnder(step), kLeastGameStep, step) == step);
  }
  CHECK(SpeedUnder(0) == 0 && SpeedUnder(-1) == 0 && SpeedUnder(1) < 1);
}

void TestTheClockLosesNothing() {
  GameTimer plain, scaled;
  plain.ms = scaled.ms = 0xFFFFFFFFu - 400;   // the count goes round on the way
  GameClock clock;
  Uneven uneven;
  double world = 0, frame = 0, made = 0;
  float scale = 1;
  for (int i = 0; i < 20000; ++i) {
    const float wall = static_cast<float>(0.005 + 0.2 * uneven.Next());
    PassFrame(&plain, GameStepOf(wall, 1, kLeastGameStep, 0));
    PassFrame(&scaled, GameStepOf(wall, scale, kLeastGameStep, 1.0f / 3000));
    if (i % 7 != 3) {   // a frame without a tick is in the next one
      clock.Step(wall, &plain, &scaled, scale, 0);
      made += clock.last().world;
    }
    if (i == 0) continue;   // the first says where the count stands
    frame += plain.step;
    world += scaled.step;
    if (i % 50 == 0) scale = static_cast<float>(uneven.Next());
  }
  CHECK(std::fabs(clock.total().frame - frame) < 0.002);
  CHECK(std::fabs(clock.total().world - world) < 0.002);
  // What was moved from tick to tick is all of it, the frames without one with it.
  CHECK(std::fabs(made - world) < 0.002);
  CHECK(LooksLikeATimer(plain) && LooksLikeATimer(scaled) && LooksLikeATimer(GameTimer{}));
  GameTimer other = plain;
  other.step = 40000.0f;
  CHECK(!LooksLikeATimer(other));
  other = plain;
  other.rate = 7;
  CHECK(!LooksLikeATimer(other));

  // A load begins the count anew: no time passed in it. Nor does any while the game's own menu stands the timers.
  const double before = clock.total().world;
  scaled.ms = plain.ms = 12;
  clock.Step(0.03, &plain, &scaled, 1, 0);
  CHECK(clock.total().world == before && clock.frame().world == 0);
  clock.Step(0.03, &plain, &scaled, 1, 0);
  CHECK(clock.total().world == before && clock.last().frame == 0 && clock.frame().frame == 0);
}

// Another build of the game, whose timers are not where they were read: what they would say is worked out.
void TestWithoutTheTimersItIsWorkedOut() {
  GameClock clock;
  clock.Step(0, nullptr, nullptr, 1, 0);
  CHECK(clock.total().frame == 0);
  clock.Step(0.5, nullptr, nullptr, 0.5f, 1.0f / 3000);
  CHECK(std::fabs(clock.last().frame - 1.0 / 15) < 1e-6 && std::fabs(clock.last().world - 1.0 / 30) < 1e-6);
  CHECK(clock.last().real == GameClock::kLongestReal);
  clock.Step(0.04, nullptr, nullptr, 0, 1e-6f);
  CHECK(std::fabs(clock.last().frame - 0.04) < 1e-6 && clock.last().world < 1e-5);
}

void TestTheFilmGoesByWhatItWasTold() {
  FilmTold pace;
  const TickSeconds passed{0.04, 0.04, 0.02};
  CHECK(pace.Film(passed) == 0);                             // told nothing yet
  pace.Tell(0.5f, 0.5f);
  CHECK(std::fabs(pace.Film(passed) - 0.02) < 1e-9);         // half speed, its world with it
  pace.Tell(2, 1);
  CHECK(std::fabs(pace.Film({0.04, 0.04, 0.04}) - 0.08) < 1e-9);
  pace.Tell(1, 0);                                           // a freeze of the shot: the camera goes on, the world stands
  CHECK(std::fabs(pace.Film({0.04, 0.04, 1e-6}) - 0.04) < 1e-9);
  pace.Tell(0, 1);                                           // the film stands, the world runs for a preview
  CHECK(pace.Film(passed) == 0);
  pace.Tell(NAN, 1);
  CHECK(pace.Film(passed) == 0);

  SincePart since;
  CHECK(since.Take({1, 2, 3}).frame == 0);
  CHECK(std::fabs(since.Take({2, 4, 6}).world - 3) < 1e-12);
  since.Forget();
  CHECK(since.Take({9, 9, 9}).real == 0);
}

// The step the game still makes after the pause is pressed, and no other: then the film stands.
void TestAPauseEndsWithTheStepUnderWay() {
  Film film;
  film.fps = 24;
  film.shots.resize(1);
  film.shots[0].id = 1;
  film.shots[0].length = 100;
  Document doc(film);
  doc.Play();
  doc.AdvanceFilm(1.0);
  CHECK(std::fabs(doc.time() - doc.film().fps) < 1e-9);
  const double at = doc.time();
  doc.RunOn(0.1);
  CHECK(doc.time() == at);   // not while it plays: Advance has it
  doc.TogglePlay();
  doc.AdvanceFilm(1.0);
  CHECK(doc.time() == at);
  doc.RunOn(0.05);
  CHECK(std::fabs(doc.time() - at - 0.05 * doc.film().fps) < 1e-9);
  doc.RunOn(1e9);
  CHECK(doc.time() <= doc.shot().length - 1);
  doc.Stop();
  const double stopped = doc.time();
  doc.RunOn(0.05);
  CHECK(doc.time() == stopped);
  // Not past the end of a stretch that is played over and over.
  doc.SetLoopRange(10, 40);
  doc.SetTime(39.5);
  doc.Play();
  doc.TogglePlay();
  doc.RunOn(1.0);
  CHECK(std::fabs(doc.time() - 40) < 1e-9);
}

// The film goes on through a freeze of its shot while its world stands: to its end and no further, for the world is told
// to go only then.
void TestAFreezeEndsWhereItsWorldGoesOn() {
  Film film;
  film.fps = 24;
  film.shots.resize(1);
  film.shots[0].id = 1;
  film.shots[0].length = 100;
  film.shots[0].HoldSpan(30, 48);
  CHECK(film.shots[0].ThawsAt(29.9) < 0 && film.shots[0].ThawsAt(30) == 48 && film.shots[0].ThawsAt(47.99) == 48 && film.shots[0].ThawsAt(48) < 0);
  Document doc(film);
  CHECK(doc.ToThaw(5) == 5);
  CHECK(std::fabs(doc.ToFreeze() - 30.0 / 24) < 1e-12);
  doc.Play();
  doc.AdvanceFilm(29.9995 / 24);
  CHECK(doc.time() == 30 && doc.shot().FrozenAt(doc.time()) && doc.ToFreeze() < 0);   // there, but for the last digits
  doc.AdvanceFilm(10.0 / 24);
  CHECK(doc.shot().FrozenAt(doc.time()));
  CHECK(doc.ToThaw(0.05) == 0.05);
  doc.AdvanceFilm(doc.ToThaw(2.0));
  CHECK(!doc.shot().FrozenAt(doc.time()) && std::fabs(doc.time() - 48) < 1e-6);
  CHECK(std::fabs(doc.scene_time() - 30) < 1e-6);
  CHECK(doc.ToThaw(2.0) == 2.0 && doc.ToFreeze() < 0);

  // The world's last steps before it: never past, never a hair of one.
  for (const double usual : {1.0 / 60, 1.0 / 30, 0.05, 1.0 / 15, 0.25 / 30}) {
    double left = 0.5;
    int steps = 0;
    for (; left > 1e-9 && steps < 100; ++steps) {
      const double told = StepToAStand(left, usual);
      CHECK(told <= left && told <= 1.5 * usual && told >= 0.499 * usual);
      left -= told;
    }
    CHECK(std::fabs(left) < 1e-9 && steps < 70);
  }
  CHECK(StepToAStand(-1, 0.03) == 0.03 && StepToAStand(0, 0.03) == 0.03 && StepToAStand(0.01, 0.03) == 0.01);
}

// The steps told a playing film: near the frames' own lengths, evened out, and in all as long as they were (but for what
// the game leaves out of a frame over a fifteenth of a second, as it always did).
void TestTheStepsKeepUpWithTheFrames(bool print) {
  for (const Frames& frames : EveryKind()) {
    StepPlan plan;
    double told = 0, wall = 0, worst = 0, rough = 0, last = plan.Next(frames.seconds[0]);
    for (size_t f = 1; f < frames.seconds.size(); ++f) {
      const double one = std::min(frames.seconds[f], static_cast<double>(kLongestGameStep));
      told += last;   // the frame makes the step it was told a frame before
      wall += one;
      worst = std::max(worst, std::fabs(told - wall));
      const double next = plan.Next(frames.seconds[f]);
      CHECK(next > 0 && next <= kLongestGameStep + 1e-9);
      rough = std::max(rough, std::fabs(next - last));
      last = next;
    }
    if (print) std::printf("  %-24s steps from the frames: %5.1f ms at most, one to the next %5.1f ms\n", frames.name.c_str(), worst * 1000, rough * 1000);
    CHECK(worst < 0.15);
    CHECK(rough <= StepPlan::kFollows * (kLongestGameStep - StepPlan::kLeast) + 1e-9);
  }
  StepPlan plan;
  CHECK(plan.step() == kLeastGameStep);
  CHECK(std::fabs(plan.Next(0.02) - 0.02) < 1e-12 && plan.Next(NAN) > 0);
  plan.Forget();
  CHECK(std::fabs(plan.Next(5.0) - kLongestGameStep) < 1e-9);
}

// The game leaves its scripts out of a frame now and then, of three in ten in a busy place. Such a frame makes the step it
// was told once more: the film goes by the wall's clock all the same.
void TestFramesWithoutScripts(bool print) {
  Uneven dice;
  for (const double frame : {1.0 / 30, 1.0 / 24, 1.0 / 60}) {
    for (const double share : {0.0, 0.1, 0.2, 0.3, 0.5}) {
      StepPlan plan;
      double last = plan.Next(frame), world = 0, wall = 0, since = 0, by_ticks = 0;
      unsigned alone = 0;
      for (int f = 0; f < 3000; ++f) {
        world += last;
        wall += frame;
        since += frame;
        if (dice.Next() < share) {
          ++alone;
          continue;
        }
        last = plan.Next(since, alone);
        by_ticks += plan.tick();
        since = 0;
        alone = 0;
      }
      if (print) std::printf("  %2.0f frames a second, %2.0f%% without scripts: the world at %.3f of the wall's clock\n", 1 / frame, share * 100, world / wall);
      CHECK(std::fabs(world / wall - 1) < 0.01);
      if (share <= 0.2 && frame < 0.034) CHECK(std::fabs(by_ticks / wall - 1) < 0.05);
    }
  }
}

// The film's end is a stand like a freeze: the world's last step ends on it. A car went 14 to 32 cm past it (2026-12-22).
void TestTheFilmEndsWhereItsWorldDoes() {
  Document doc{Film{}};
  doc.EditShot("Length")->length = 61;
  doc.EditShot("Freeze")->freezes.clear();
  const int fps = std::max(1, doc.film().fps);
  doc.SetPlayhead(50);
  CHECK(std::fabs(doc.ToAStand() - 10.0 / fps) < 1e-12);
  doc.Play();
  const double left = doc.ToAStand();
  doc.AdvanceFilm(left - 1e-9);   // the timer's last digits short of it
  CHECK(!doc.playing() && doc.playhead() == 60);
  // One that goes round does not stand at its end.
  doc.SetLoopRange(10, 40);
  doc.SetPlayhead(20);
  CHECK(doc.ToAStand() < 0);
  doc.ClearLoopRange();
  // Nor past it already.
  doc.SetPlayhead(60);
  CHECK(doc.ToAStand() < 0);
}

void TestAStepAlongADrive() {
  const std::shared_ptr<DriveTrack> track = ADrive();
  // From where it is as the frame begins to where it is as it ends, at any step of the world.
  for (const double world : {1.0 / 30, 1.0 / 15, 0.004}) {
    const DriveStep step = StepAlong(*track, 330.25, 2.5, world, kFps);
    const VehiclePose from = TrackAt(*track, 327.75), to = TrackAt(*track, 330.25);
    for (int i = 0; i < 3; ++i) CHECK(std::fabs(from.position[i] + step.velocity[i] * world - to.position[i]) < 1e-4);
    CHECK(std::fabs(from.heading + step.spin * world - to.heading) < 1e-4);
    CHECK(step.from.position[0] == from.position[0] && step.to.position[2] == to.position[2]);
  }
  // The film does not move in it: where it is, at the speed it goes with there.
  const DriveStep set_off = StepAlong(*track, 330.25, 0, 1e-6, kFps);
  CHECK(set_off.from.position[0] == set_off.to.position[0]);
  CHECK(std::hypot(set_off.velocity[0], set_off.velocity[2]) > 14);
  // Nor is a frame's way made in a step the world hardly makes: at the speed it goes with, not a thousand times that.
  const DriveStep hair = StepAlong(*track, 330.25, 2.5, 5e-5, kFps);
  CHECK(std::hypot(hair.velocity[0], hair.velocity[2]) < 17);
  const DriveStep none = StepAlong(DriveTrack{}, 10, 1, 0.03, kFps);
  CHECK(none.velocity[0] == 0 && none.spin == 0);
  // The turn over half a turn round, the short way.
  DriveTrack round;
  for (int f = 0; f < 4; ++f) {
    VehiclePose pose;
    pose.heading = f < 2 ? 3.1f : -3.1f;
    round.poses.push_back(pose);
  }
  CHECK(std::fabs(StepAlong(round, 2, 1, 0.1, kFps).spin - (2 * 3.14159265f - 6.2f) / 0.1f) < 1e-2f);
}

void TestATakesShift() {
  CHECK(WalkShift(0.005f, true, 0, 0) == 0);
  CHECK(WalkShift(0.4f, true, 0, 0) == 0.4f);                       // a drawn walk: all of it
  CHECK(std::fabs(WalkShift(1.0f, false, 6.0f, 0.03f) - 0.27f) < 1e-6f);   // a take: its own way and a little more
  CHECK(WalkShift(0.1f, false, 6.0f, 0.03f) == 0.1f);
  CHECK(WalkShift(5.0f, false, 1.0f, 0.03f) == 5.0f);               // too far to walk: put
  CHECK(WalkShift(NAN, true, 1.0f, 0.03f) == 0);
}

}  // namespace
}  // namespace gta6d

int main(int argc, char** argv) {
  const bool print = argc > 1 && std::strcmp(argv[1], "--print") == 0;
  gta6d::TestTheTimersStep();
  gta6d::TestASpeedBesideAStep();
  gta6d::TestTheClockLosesNothing();
  gta6d::TestWithoutTheTimersItIsWorkedOut();
  gta6d::TestTheFilmGoesByWhatItWasTold();
  gta6d::TestAPauseEndsWithTheStepUnderWay();
  gta6d::TestAFreezeEndsWhereItsWorldGoesOn();
  gta6d::TestTheFilmEndsWhereItsWorldDoes();
  gta6d::TestTheStepsKeepUpWithTheFrames(print);
  gta6d::TestFramesWithoutScripts(print);
  gta6d::TestAStepAlongADrive();
  gta6d::TestATakesShift();
  if (print) std::printf("by the game's timers:\n");
  gta6d::TestEverythingKeepsToTheFilm(print);
  gta6d::TestAHitchAtTheWorstMoment(print);
  gta6d::TestASlowFilmGoesSmoothly(print);
  gta6d::TestAPauseLeavesEverythingInItsPlace(print);
  if (print) std::printf("by the clock on the wall, as it was:\n");
  gta6d::TestByTheWallItDoesNot(print);
  gta6d::TestARecordingIsEvenWhateverTheFramesWere(print);
  gta6d::TestAPictureHasTheSoundOfItsMoment();
  gta6d::TestASlowGameCostsTheSoundAlone();
  gta6d::TestASoundKeepsItsPitch();
  gta6d::TestAThinnedWayKeepsWhatItNeeds();
  gta6d::TestTheWatchKeepsTheMostOfEach();
  gta6d::TestAStepIsMadeOnceAndItsRestMadeUpFor();
  gta6d::TestAVideosWorldIsWhereItsFilmIs(print);
  gta6d::TestAVehicleKeepsItsSpeedInAVideo(print);
  gta6d::TestAClipIsToldOnceInAVideo();
  gta6d::TestAFreezeIsOneStand();
  gta6d::TestAStepThatNeverComesIsAStall();
  gta6d::TestAVideoIsTheSameTwice(print);
  gta6d::TestLooseThingsLieStill(print);
  return test::Finish("sync_tests");
}
