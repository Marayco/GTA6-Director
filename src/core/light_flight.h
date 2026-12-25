#pragma once

// A light flown with the camera's own controls while the camera stands still: what the mouse, the keys, the wheel and a
// controller ask for in a step, turned into a move of the light seen from the camera, and whose turn it is. The flight
// (plugin/fly.cpp) hands its controls over only as long as the editor goes on asking for them, so that whatever becomes of
// the editor the camera can be flown again half a second later.

#include "core/film.h"
#include "core/fly_camera.h"
#include "core/gamepad.h"
#include "core/light_place.h"

namespace gta6d {

struct LightMove {
  float metres[3] = {0, 0, 0};   // the world's axes
  float turn = 0;                // radians added to the light's yaw and pitch, and its sheet turned
  float tilt = 0;
  float roll = 0;

  bool any() const;
  void Add(const LightMove& more);
};

// One step of the controls. The keys and the left stick go in and out, sideways and straight up as the camera sees it; the
// mouse and the right stick turn the light; a controller's triggers go in and out and its left stick up and down, as in the
// game's photo mode; the wheel goes in and out. `tuning` has the flight's speed and what a count of the mouse turns.
LightMove LightMoveOf(const FlyInput& input, const PadFlight& pad, bool drone, float wheel, float seconds, const FlyPose& camera,
                      const FlyTuning& tuning);

// The light moved, from where it is and how it shines now. One that shines at someone goes on doing so and is only moved.
void FlyLight(Item* light, const LightAim& now, const LightMove& move, const SubjectAt& at);

class LightHands {
 public:
  static constexpr float kKept = 0.5f;   // seconds of flight without a word of the editor until the camera has them back

  // The editor, each of its frames while the light is flown: what was asked for since the last time.
  LightMove Take();
  void Let();   // back to the camera at once
  // The flight, each step: whether the controls are the light's.
  bool Step(float seconds);
  void Move(const LightMove& move) { moved_.Add(move); }
  bool on() const { return on_; }

 private:
  bool on_ = false;
  float silent_ = 0;
  LightMove moved_;
};

}  // namespace gta6d
