#pragma once

// Where one of the film's own lights is at a moment of the film, and which way it shines: at its place, or with an actor or
// a vehicle it goes with (Item::light_follow), turning with it or not, and in its own direction or at an actor or a vehicle
// (Item::light_target). Read from the film's own plan of them (core/camera_rig.h PlanOf), as a camera that rides with
// someone is, so the light is in step with the picture while the film plays, is scrubbed or made into a video.

#include "core/camera_rig.h"
#include "core/film.h"

namespace gta6d {

struct LightAim {
  float position[3] = {0, 0, 0};
  float yaw = 0;       // radians, as a camera's
  float pitch = 0;
  bool with = false;   // it goes with someone the film has a place for now
};

// What the angles look along: the unit vector of a camera's yaw and pitch.
void DirectionOf(float yaw, float pitch, float out[3]);

LightAim LightAimAt(const Shot& shot, const Item& light, double time, const PlanSource& source);

// Its place in the world and its own direction, kept in the terms it is held in: nothing it goes with, one it only keeps its
// distance from, or one it turns with. `at` is where that one is at the moment.
void PutLight(Item* light, const float position[3], float yaw, float pitch, const SubjectAt& at);
void MoveLight(Item* light, const float position[3], const SubjectAt& at);

// The light goes with `subject` (0: with nothing) from now on, turning with it or not, and stays where it is and shines as
// it does at `time`. False when nothing changes or the film has no place for the subject then.
bool FollowWith(Item* light, const Shot& shot, int subject, bool turns, double time, const PlanSource& source);

}  // namespace gta6d
