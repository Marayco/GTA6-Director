#pragma once

// What is done with a vehicle on a drive in one tick of the game (src/plugin/vehicles.cpp TakeAlong):
// the decisions alone, apart from the game, so that they can be tested. The game's physics carry a
// vehicle along its drive (its wheels turn, its springs work); between the times it goes it is held.

#include <cmath>

#include "core/stand_step.h"
#include "core/turn_quat.h"
#include "core/vehicle_kinds.h"

namespace gta6d {

// How hard a vehicle that is off its drive is pulled back to it: a metre off along the ground adds this
// many metres a second (more once it is some centimetres off: a frame the scripts did not run in, a bump), a metre too
// high or low this many (little: its springs settle its height, and where the drive has it may be some centimetres off
// what they give), a radian off this many radians a second.
constexpr float kDrivePull = 4.0f;
constexpr float kDrivePullFar = 10.0f;
constexpr float kDriveFar = 0.1f;   // metres
constexpr float kDrivePullUp = 1.0f;
constexpr float kDriveTurnPull = 6.0f;

struct DriveTold {
  float velocity[3] = {0, 0, 0};
  float spin[3] = {0, 0, 0};   // about the world's axes
};
// What a vehicle on its drive is told in a frame: the drive's own speed through it (core/drive_plan.h StepAlong), and
// more toward where the drive has it now. `at` and `turn` (rise, lean, heading): where the game has it now, the last frame's
// step made. What is told moves it in the next. `turning`: how the whole of it turns on the drive (DriveStep), without which
// its nose and its lean came after the drive's by a sixth of a second.
inline DriveTold DriveTell(const float at[3], const float turn[3], const float from[3], const float from_turn[3],
                           const float velocity[3], float spin, const float* turning = nullptr) {
  constexpr float kTurn = 6.28318531f;
  DriveTold told;
  const float off = std::hypot(from[0] - at[0], from[2] - at[2]);
  const float pull = off >= kDriveFar ? kDrivePullFar : kDrivePull + (kDrivePullFar - kDrivePull) * off / kDriveFar;
  told.velocity[0] = velocity[0] + pull * (from[0] - at[0]);
  told.velocity[1] = velocity[1] + kDrivePullUp * (from[1] - at[1]);
  told.velocity[2] = velocity[2] + pull * (from[2] - at[2]);
  if (turning && (Tumbles(turn) || Tumbles(from_turn))) {
    // It rolls over: its angles jump, and none of them is one of the axes any more.
    TurnBetween(turn, from_turn, told.spin);
    for (int i = 0; i < 3; ++i) told.spin[i] = turning[i] + kDriveTurnPull * told.spin[i];
    return told;
  }
  // The game takes a spin about the world's axes: the nose's rise and the lean are about the vehicle's
  // own, which its heading turns (a spin about the vehicle's axes given as the world's turned one that
  // faced the other way onto its roof, 2026-12-15).
  const float rise = kDriveTurnPull * std::remainder(from_turn[0] - turn[0], kTurn);
  const float lean = kDriveTurnPull * std::remainder(from_turn[1] - turn[1], kTurn);
  const float c = std::cos(turn[2]), n = std::sin(turn[2]);
  told.spin[0] = rise * c - lean * n;
  told.spin[1] = rise * n + lean * c;
  if (turning) {
    told.spin[0] += turning[0];
    told.spin[1] += turning[1];
  }
  told.spin[2] = spin + kDriveTurnPull * std::remainder(from_turn[2] - turn[2], kTurn);
  return told;
}

// On along a drive as it was last told, `seconds` of the world's, round its bend: where a vehicle should be by now, and how
// fast it goes there, when the film could not be asked (the editor had its lock).
inline void DriveGoesOn(float place[3], float* heading, float velocity[3], float spin, float seconds) {
  const auto turn = [velocity](float by) {
    const float c = std::cos(by), n = std::sin(by), x = velocity[0], z = velocity[2];
    velocity[0] = x * c + z * n;
    velocity[2] = z * c - x * n;
  };
  turn(spin * seconds / 2);
  for (int i = 0; i < 3; ++i) place[i] += velocity[i] * seconds;
  turn(spin * seconds / 2);
  *heading = std::remainder(*heading + spin * seconds, 6.28318531f);
}

// What the game takes of the speeds a vehicle is told. Its tyres hold one back that slides, spins its wheels on the spot or
// creeps: a recorded drift stayed 7 cm from its drive for seconds and 11 cm in its fast bends (2026-12-22), for the pull alone
// makes up for no more than the vehicle is off. So what was told and not made is learnt from tick to tick, in the
// vehicle's own directions (it turns, and what its tyres take turns with it), and told on top.
class DriveLoss {
 public:
  // `told`, with the vehicle at `at`, facing `heading`: for the game's next frames.
  // `whole`: its rise, lean and heading, for one that is told the spin of its whole attitude (core/whole_turn.h): the part
  // of that about the upright is no change of its heading while its nose is up or down and it rolls.
  void Told(const DriveTold& told, const float at[3], float heading, const float* whole = nullptr) {
    told_ = told;
    if (seconds_ > 0) return;   // the ticks before were too short to see anything in: they are looked at together
    for (int i = 0; i < 3; ++i) from_[i] = at[i];
    heading_ = heading;
    whole_ = whole != nullptr;
    for (int i = 0; whole && i < 3; ++i) turn_[i] = whole[i];
    waits_ = true;
  }
  // Where it is as the world went on by `ran`. Under a slow film a tick is 2 to 3 ms, in which a place 7 km from the world's
  // middle is right to a sixth of what is looked for: such ticks are taken together until there are kLeastSeconds of them,
  // the frames between them with it in which a video's world stands: it goes on in those too, by what it was told.
  void Learn(const float at[3], float heading, const WorldRan& ran, const float* whole = nullptr) {
    if (!waits_ || (seconds_ == 0 && !WorldWentOn(ran))) return;
    float seconds = static_cast<float>(ran.seconds);
    seconds_ += seconds;
    way_[0] += told_.velocity[0] * seconds;
    way_[1] += told_.velocity[2] * seconds;
    turned_ += told_.spin[2] * seconds;
    if (seconds_ < kLeastSeconds) return;
    seconds = seconds_;
    const float x = (way_[0] - (at[0] - from_[0])) / seconds, z = (way_[1] - (at[2] - from_[2])) / seconds;
    float made[3] = {0, 0, std::remainder(heading - heading_, 6.28318531f)};
    if (whole && whole_) TurnBetween(turn_, whole, made);
    const float turns = (turned_ - made[2]) / seconds;
    Put();
    const float c = std::cos(heading_), n = std::sin(heading_);
    const auto learn = [](float* lost, float seen, float most) {
      *lost += kShare * (seen - *lost);
      *lost = *lost > most ? most : *lost < -most ? -most : *lost;
    };
    learn(&along_, -n * x - c * z, kMostSpeed);
    learn(&aside_, c * x - n * z, kMostSpeed);
    learn(&spin_, turns, kMostSpin);
  }
  // It is put a little further along its drive: what it did since it was told says nothing, what was learnt before holds.
  void Put() {
    waits_ = false;
    seconds_ = way_[0] = way_[1] = turned_ = 0;
  }
  void AddTo(DriveTold* told, float heading) const {
    const float c = std::cos(heading), n = std::sin(heading);
    told->velocity[0] += c * aside_ - n * along_;
    told->velocity[2] += -n * aside_ - c * along_;
    told->spin[2] += spin_;
  }
  // It was put somewhere else, or on another drive.
  void Forget() { *this = DriveLoss{}; }

  static constexpr float kShare = 0.5f;          // of what a tick shows: a bump alone is not taken for the tyres
  static constexpr float kMostSpeed = 2.5f;      // metres a second: one against a wall is not pushed ever harder
  static constexpr float kMostSpin = 1.5f;       // radians a second
  static constexpr float kLeastSeconds = 0.012f;

 private:
  DriveTold told_;
  float from_[3] = {0, 0, 0}, heading_ = 0, turn_[3] = {0, 0, 0};
  float seconds_ = 0, way_[2] = {0, 0}, turned_ = 0;   // since then, and what it was told for them
  bool waits_ = false, whole_ = false;
  float along_ = 0, aside_ = 0, spin_ = 0;
};

// Nobody tells a drive any more (the camera was left, a recording began): it goes on by itself no longer than this, the
// world's seconds, and is held where it is then.
constexpr float kDriveUntoldAtMost = 0.5f;

// A drive goes at this moment when it has this much speed (metres a second, the three parts added) or
// turn (radians a second).
constexpr float kDriveRollsSpeed = 0.02f;
constexpr float kDriveRollsSpin = 0.01f;
// A vehicle further than this from where its drive has it is put there, with the drive's speed.
constexpr float kDrivePutBackBeyond = 3.0f;
// A drive that has just stopped under a film that plays on: the vehicle is given this many ticks to come
// as near as this (over the ground) to where the drive ends, before it is held.
constexpr float kDriveArrived = 0.03f;
constexpr int kDriveArriveTicks = 45;
// A vehicle that stops out of a drive this near to where the drive has it (over the ground, and in
// height) is held with the height and the lean it came to rest with.
constexpr float kDriveAsIsAcross = 0.25f;
constexpr float kDriveAsIsUp = 0.3f;
// And no further than this (radians) from how the drive has it lie: one that rolled over ends on the side the drive has it on.
constexpr float kDriveAsIsLeans = 0.35f;
// In a video's picture the world stands (core/exact_step.h) and a vehicle that goes is where the game's physics left it:
// further than this from its drive (over the ground; the way it faces, radians) it is put on it, as high and as leaning
// as they have it. Nearer it is left: a put is not free for its springs. A standing frame takes it on all the same, 5 mm at
// 50 m/s: that is counted before it is made, so it is this near in each of the frames the picture is taken from. In one that
// had no tick nobody puts it back, and it goes on by as much again.
constexpr float kDriveShownWithin = 0.005f;
constexpr float kDriveShownTurn = 0.002f;
// While the film is played one further than this is put on it in the same way, in that very picture. Its speed was told for a
// frame like the last; one that lasts twice as long takes it on at the speed it had, and through a hit it was 16 cm off its drive
// and back within five frames (2026-12-22). Under this the pull alone brings it back.
constexpr float kDriveLateBy = 0.03f;
constexpr float kDriveLateTurn = 0.013f;
// Put so within kDriveAsIsAcross it is as high and as leaning as it rides; further on the road is another (a film that goes
// round on a hill), and it is put as the drive has it.
// One that was not taken along stays where it stands when it is this near (metres, all three ways).
constexpr float kDriveStands = 0.005f;
// ... and lies as the drive has it, but for this much (radians). One that did not land on its mark is stood there upright
// (src/plugin/vehicles.cpp Hold): a truck recorded on its nose hung there level for a whole play (2026-12-29). Put so many times for
// one attitude and lying otherwise all the same, it is left: another put would be no different.
constexpr float kDriveLies = 0.03f;
constexpr int kDriveLiesPuts = 3;
// A vehicle the game leaves standing: it takes a speed and has lost it a tick later, as one did that stood
// inside another the eye could not see (src/plugin/vehicles.cpp, Sink). Left to the other rules it fell 3 m
// behind, was put after its drive, and fell behind again. One that has no more speed than this a tick after
// it was given one, under a drive that goes this fast and has left it this far behind, is put along its
// drive tick by tick: it is where the film has it, though its wheels do not turn while that lasts.
constexpr float kDriveStandsSpeed = 0.02f;
constexpr float kDriveLeftSpeed = 0.5f;
constexpr float kDriveLeftBehind = 0.05f;
// Under a drive slower than that (it creeps, or its wheels spin on the spot) one left standing fell behind until it was
// 5 cm off and the drive fast enough: 27 cm and 6 degrees in the seconds of a recorded burnout (2026-12-22). It is moved to
// where the drive has it over the ground from the first millimetres, as high and as leaning as it stands.
constexpr float kDriveCreepsOff = 0.002f;    // metres
constexpr float kDriveCreepsTurn = 0.002f;   // radians
// The game anchors a boat that has no one aboard and is more than some 40 m from the camera: it takes no
// speed (a Como given 5 m/s every tick was at 0.2 a tick later, and slowing, with the camera 40 m away; at
// 13 m it was at 5.0 every tick, 2026-12-16), though it is left the little it had. A boat that has less
// than this share of the speed it was given a tick ago is left standing.
constexpr float kDriveAnchoredShare = 0.5f;

// Whether the game left a vehicle standing: its speed a tick after it was given `given` (metres a second).
inline bool DriveLeftStanding(float speed, float given, bool afloat) {
  return speed < kDriveStandsSpeed || (afloat && speed < kDriveAnchoredShare * given);
}

// Whether a vehicle that goes is put on its drive for the picture that is made now. `stands`: a video's, whose world stands;
// `goes_on`: how far (metres) the next of its frames takes the vehicle.
inline bool DriveShownOff(float across, float turned, bool stands, float goes_on = 0) {
  return across + goes_on > (stands ? kDriveShownWithin : kDriveLateBy) || std::fabs(turned) > (stands ? kDriveShownTurn : kDriveLateTurn);
}

inline bool DriveRolls(const float velocity[3], float spin) {
  return std::fabs(velocity[0]) + std::fabs(velocity[1]) + std::fabs(velocity[2]) > kDriveRollsSpeed || std::fabs(spin) > kDriveRollsSpin;
}

// Whether a vehicle on a drive that was recorded was pushed off its height: its springs settle that by centimetres, and one that
// rises or falls by itself (`rises`, metres a second) does so in its recording too, but for a late frame of it.
inline bool DrivePushedUp(float up, float rises) { return up > kDriveAsIsUp + 0.1f * std::fabs(rises); }

// While pieces of the map come into the world round a recorded vehicle it is held on its drive, for the game's physics push it out
// of them: a truck stood in a bank's front as its broken one came, and was 80 cm over the floor in the next picture (2026-12-31).
// Put back a tick later it had been seen there. Held, its wheels go on (plugin/wheel_feed.h) and its springs do not: so only one that
// hardly goes is held for the pieces, and any other only once it was pushed. In the film's seconds: a video's world waits for the pieces, and its film stands meanwhile.
class DriveClear {
 public:
  static constexpr double kPieces = 1.0;
  static constexpr double kPushed = 2.0;
  static constexpr float kSlow = 3.0f;   // metres a second

  // Each tick of a drive. `pieces`: how often pieces of the map were shown so far.
  bool Holds(double now, unsigned long long pieces, float speed, bool pushed) {
    const bool came = known_ && pieces != pieces_;
    pieces_ = pieces;
    known_ = true;
    if (now < from_ || now >= until_) from_ = until_ = now;
    if (came && speed < kSlow) until_ = std::fmax(until_, now + kPieces);
    if (pushed) until_ = std::fmax(until_, now + kPushed);
    return now < until_;
  }

 private:
  double from_ = 0, until_ = 0;
  unsigned long long pieces_ = 0;
  bool known_ = false;
};

struct DriveTick {
  bool film_moves = false;    // the film plays, or a video of it is made
  bool drive_rolls = false;   // the drive itself goes at this moment (DriveRolls)
  bool was_taken = false;     // the vehicle was taken along a tick ago
  bool read = false;          // where the vehicle is is known
  float across = 0;           // how far it is from where the drive has it, over the ground
  float up = 0;               // and in height, without a sign
  float turned = 0;           // and how far it faces from the drive's way (radians)
  float leans = 0;            // and how far it lies from how the drive has it lie, all in all (radians)
  int arriving = 0;           // ticks it has been let arrive so far
  int put_so = 0;             // how often it was put in the attitude the drive has now, since it was last taken along
  bool as_is = false;         // it is held as it came to rest out of a drive...
  bool same_pose = false;     // ...for the very place and turn the drive has now
  bool stands = false;        // the game's own speed for it is none, a tick after it was given one
  float drive_speed = 0;      // how fast the drive goes over the ground at this moment
};

enum class DriveHold {
  Start,      // put where the drive has it, with the drive's speed: it sets off, it was left behind, or
              // the game takes no speed from it
  Nudge,      // moved over the ground to where the drive has it, with its speed: it creeps, and the game leaves it standing
  Along,      // given the drive's speed and more toward where it should be by now
  Arrive,     // the same while the drive stands: it comes to where the drive ended
  HoldAsIs,   // held as it came to rest, over the very place the drive has it
  StayAsIs,   // already held so, for this pose: nothing
  Put,        // put exactly where the drive has it, and held
  Stay,       // already there and held: nothing
};

struct DriveHeld {
  DriveHold what = DriveHold::Stay;
  int arriving = 0;   // for the next tick
};

inline DriveHeld DriveHoldOf(const DriveTick& tick) {
  DriveHeld out;
  const float off = std::sqrt(tick.across * tick.across + tick.up * tick.up);
  bool stands = !tick.film_moves;
  if (tick.film_moves && !tick.drive_rolls) {
    // The film plays and the drive stands (before it sets off, between two drives, after its end).
    // Left to the game here a vehicle comes to rest, and one at rest takes no velocity: a car that had
    // stood a second under a playing film stayed where it was when its drive set off, and was put
    // after it three metres on, again and again (2026-12-16).
    // Farther off it is no vehicle that arrives: the film was put, or went round, to where the drive stands.
    if (tick.was_taken && tick.read && tick.across > kDriveArrived && off <= kDrivePutBackBeyond && tick.arriving < kDriveArriveTicks) {
      out.what = DriveHold::Arrive;
      out.arriving = tick.arriving + 1;
      return out;
    }
    stands = true;
  }
  if (stands) {
    // Out of a drive it is held as it came to rest: how high it rides and how it leans on the road are
    // the game's physics', and the drive's own figures for them are only near (a car put on them at the
    // end of its drive stood up 7 cm, 2026-12-16). So it stays until the film has it somewhere else.
    const bool close_by = tick.read && tick.up < kDriveAsIsUp && tick.across < kDriveAsIsAcross && tick.leans < kDriveAsIsLeans;
    if (tick.was_taken && close_by) out.what = DriveHold::HoldAsIs;
    else if (tick.as_is && tick.same_pose) out.what = DriveHold::StayAsIs;
    else if (tick.leans > kDriveLies && tick.put_so < kDriveLiesPuts) out.what = DriveHold::Put;
    else out.what = tick.was_taken || !tick.read || off > kDriveStands ? DriveHold::Put : DriveHold::Stay;
    return out;
  }
  const bool left_standing = tick.stands && tick.drive_speed > kDriveLeftSpeed && off > kDriveLeftBehind;
  // Held as it came to rest under a paused film that goes on: from there, as high and as leaning as the game has it.
  const bool goes_on = tick.was_taken || (tick.as_is && tick.across < kDriveArrived && tick.up < kDriveAsIsUp);
  const bool creeps = tick.stands && (tick.across > kDriveCreepsOff || std::fabs(tick.turned) > kDriveCreepsTurn);
  out.what = !tick.read || off > kDrivePutBackBeyond || !goes_on || left_standing ? DriveHold::Start
             : creeps                                                             ? DriveHold::Nudge
                                                                                  : DriveHold::Along;
  return out;
}

}  // namespace gta6d
