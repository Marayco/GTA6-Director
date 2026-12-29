#pragma once

// A fly camera: where it is, which way it looks, and how a step of input moves it.
//
// The matrix is the engine's: four rows of four floats, the rows being right, up and back,
// then the position. The camera looks along the NEGATIVE of the third row; the axes are
// right-handed with Y up (right x up = back). The fourth float of each row is the engine's
// own and is never written.
//
// The pose is a heading, a pitch and a roll about the view. Flying is level whatever the
// roll: sideways keys move along the level right axis and the up keys straight up.

namespace gta6d {

struct FlyPose {
  float position[3] = {0, 0, 0};
  float yaw = 0;     // radians; 0 looks along -z, turning right makes it smaller
  float pitch = 0;   // radians; positive looks up
  float roll = 0;    // radians; positive tips the camera to the right (its right side down)
};

struct FlyInput {
  float forward = 0;       // -1..1
  float right = 0;         // -1..1
  float up = 0;            // -1..1, straight up whatever the camera looks at
  float turn = 0;          // mouse counts to the right since the last step
  float look_up = 0;       // mouse counts away from the user since the last step
  float speed_scale = 1;   // held modifier: faster or slower
  float roll = 0;          // -1..1: rolling to the left or to the right
  bool level = false;      // put the roll back to none
  float ahead = 0;         // -1..1, as forward but along the ground, whatever the camera looks at
};

struct FlyTuning {
  float speed = 6.0f;                // metres a second
  float radians_per_count = 0.0022f;
  float pitch_limit = 1.553f;        // 89 degrees
  float roll_rate = 0.7853981634f;   // radians a second: 45 degrees
};

// Smooth, weighted camera roll for Z/C keys and level-out: eases into speed on press,
// coasts softly to rest on release, reverses through zero without a snap, and eases
// back to level when requested.
struct RollMotion {
  float velocity = 0;
  bool leveling = false;

  float Step(float roll, float input_roll, bool level, float seconds, float rate = 0.7853981634f);
  void Reset() {
    velocity = 0;
    leveling = false;
  }
};

// Smooth, weighted mouse look (yaw & pitch): turns raw mouse flicks and polling steps into
// continuous human wrist/head motion via a framerate-independent critically damped spring.
struct LookMotion {
  bool active = false;
  float target_yaw = 0, target_pitch = 0;
  float vel_yaw = 0, vel_pitch = 0;

  void Step(float* yaw, float* pitch, float turn_counts, float look_up_counts, float seconds,
            float radians_per_count, float pitch_limit, float rate);
  void Reset() {
    active = false;
    vel_yaw = 0;
    vel_pitch = 0;
  }
};

// Smooth, weighted WASD stepping for Phone mode: eases up to stride speed on press
// and plants softly on release, returning the horizontal speed fraction (0..1) for gait.
struct WalkMotion {
  float vx = 0, vy = 0, vz = 0;

  float Step(FlyPose* pose, const FlyInput& input, float seconds, float speed);
  void Reset() { vx = vy = vz = 0; }
};

// Gentle flight: the camera's own way eases up to speed and comes to rest softly, instead of starting and stopping with
// the key. It takes the place of the step StepFly made.
struct GlideMotion {
  float velocity[3] = {0, 0, 0};   // metres a second

  // `before`: where the camera was; `pose`: where StepFly put it, `seconds` later. The pose is moved to where the glide
  // has it; how it looks is left alone.
  void Step(const FlyPose& before, FlyPose* pose, float seconds);
  void Reset() { velocity[0] = velocity[1] = velocity[2] = 0; }
};

FlyPose ReadFlyMatrix(const float matrix[16]);
void WriteFlyMatrix(const FlyPose& pose, float matrix[16]);
FlyPose StepFly(const FlyPose& pose, const FlyInput& input, float seconds, const FlyTuning& tuning);

// The flight speed after `steps` presses of the faster key (negative: of the slower key).
float StepFlySpeed(float metres_per_second, int steps);
// The field of view, in degrees, after the wheel turned `notches` away from the user
// (negative: towards the user). Away zooms in.
float StepFlyFov(float degrees, float notches);
// The longest lens and the widest, in degrees. The game's own camera goes no wider: from there on its picture stayed as it was, and
// all that is drawn over it went by a lens it did not have.
inline constexpr float kLongestLens = 5.0f;
inline constexpr float kWidestLens = 130.0f;
// A field of view as the game shows it. A camera's key can say more: one of a film from before that was known, or one put on a curve
// that goes past it.
float ShownLens(float degrees);
// How much slower the mouse turns the view at this field of view than at the usual one.
float FlyLookScale(float degrees);

// Who a step's mouse and keys are for, as in MGSV Director: the camera flies while the right
// mouse button is held; otherwise, while the editor is up, the mouse and the wheel are its
// own (its pointer is the system cursor).
struct FlyRoute {
  bool steer = false;   // the keys and the mouse fly the camera, and the cursor is held still
  bool lens = false;    // the wheel zooms and plus and minus change the speed
};
FlyRoute RouteFlyInput(bool in_front, bool right_held, bool editor);

// What was asked of the camera since its last step: a move by command (a place, and the angles
// too when it gave them) and a placement by the film (a whole pose and a field of view, 0 for
// none). Each carries the order it was asked in.
struct FlyAsked {
  bool move = false;
  bool move_angles = false;
  FlyPose move_pose;
  unsigned long long move_order = 0;
  bool place = false;
  FlyPose place_pose;
  float place_fov = 0;
  bool place_cuts = false;   // the view was put there, and does not go on from where it was (core/cut_told.h)
  unsigned long long place_order = 0;
};
struct FlyTaken {
  FlyPose pose;
  bool placed = false;   // a placement was among them: the step is the film's
  float fov = 0;         // the placement's field of view (0: none)
  bool cuts = false;     // the view cuts to it: a move by command always does
};
// The pose after a step takes what was asked, in the order it was asked: the later word wins
// (2026-12-08: a scrub's placement, asked first, undid a `fly to` asked after it).
FlyTaken TakeAsked(const FlyPose& pose, const FlyAsked& asked);

}  // namespace gta6d
