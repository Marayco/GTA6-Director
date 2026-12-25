#pragma once

// An actor posed by hand: its joints turned as the person likes, over whatever clip it plays, with keys on the timeline.
// A key holds one joint's turn as an axis times an angle, in degrees, in the joint's own directions (one number alone is
// a plain turn about that axis, and a whole turn is 360), and for the hips how far the body is moved as well. Between two
// keys the three numbers run along the same curves a look's do (core/look_track.h). What an actor's pose is follows from
// the film's time alone, so a film played, scrubbed or exported twice shows the same one at the same frame. Only turns
// and the hips' place: a body never changes its size.

#include <string>
#include <string_view>
#include <vector>

#include "core/film.h"

namespace gta6d {

class Document;

// One joint a person can turn: what a film calls it, what the editor calls it, the joint it hangs on (-1: none), the one
// on the body's other side (its own number in the middle), and the bones of the game's skeleton it turns. A turn is shared
// out evenly among them: a back bends along its whole length.
struct PoseJointKind {
  const char* key;
  const char* label;
  int parent;
  int mirror;
  const char* bones[4];
};
const std::vector<PoseJointKind>& PoseJoints();
int PoseJointOf(std::string_view key);   // its number, or -1

inline constexpr float kPoseMostTurn = 1080.0f;   // degrees
inline constexpr float kPoseMostMove = 10.0f;     // metres

// Turns as the game's skeleton has them: x, y, z, w.
struct Quat { float x = 0, y = 0, z = 0, w = 1; };
Quat QuatOfTurn(const float turn[3]);                       // degrees
void TurnOfQuat(const Quat& q, float turn[3]);              // the short way round
Quat Times(const Quat& a, const Quat& b);                   // b first, then a
Quat Back(const Quat& q);
void Turned(const Quat& q, const float v[3], float out[3]);
Quat Between(const float from[3], const float to[3]);       // the shortest turn that takes one direction to the other
// The turn that takes the world's directions to those of three points: from `a` to `b`, and `c` beside that line.
Quat FrameOf(const float a[3], const float b[3], const float c[3]);
// The same turn, written as near as can be to `near`: a key set by hand never goes the long way round.
void NearestTurn(const float near[3], float turn[3]);

// One joint's turn (and the hips' move) at a frame; false, and nothing, for a joint without keys.
bool PoseAt(const PoseTrack& track, double frame, float turn[3], float move[3]);
const PoseTrack* TrackOf(const Item& actor, std::string_view joint);

// In the order of the joints and of their frames, one key at a frame, numbers within their bounds, no empty joint. A joint
// that is not in the list is a bone of the skeleton by its own name ("fb_jaw").
void SettlePose(std::vector<PoseTrack>* pose);
// Cuts the keys to the frames [first, end), counted from `first`: the pose at `first` is where it begins.
void TrimPose(std::vector<PoseTrack>* pose, int first, int end);
void ShiftPose(std::vector<PoseTrack>* pose, int frames);
// A key put into a joint's track at `frame`, as it is turned there; numbers with handles run on as they did. False between
// no two keys and where there is a key, and with `bent_only` where nothing has handles.
bool InsertPoseKey(PoseTrack* track, int frame, bool bent_only = false);
// The keys of one of its numbers (the three turns, then the three moves) as a curve.
std::vector<LookKey> NumberKeys(const PoseTrack& track, int number);

// One joint's turn as it is on the body's other side. `joint` is the one it was on.
void MirrorTurn(int joint, float turn[3], float move[3]);

// Two bones and what hangs at their end brought to a place: a hand by its upper arm and forearm, a foot by thigh and calf.
// Everything in one space. `a`, `b`, `c` are where the three joints are; the two answers turn the first and the second
// bone (in that space, the second's after the first's) so that `c` comes to `target`, or as near as the limb reaches. The
// elbow stays on the side it is on.
void ReachWith(const float a[3], const float b[3], const float c[3], const float target[3], Quat* first, Quat* second);

// A joint as it stands in the game: where it is and how its (first) bone is turned, from the bone's own directions into the
// world's.
struct JointPlace {
  bool there = false;
  float at[3] = {0, 0, 0};
  Quat turn;
};
struct PosedBody {
  Quat root;                        // the directions the hips' move is told in
  std::vector<JointPlace> joints;   // as PoseJoints() has them
};
struct JointTurn {
  std::string joint;
  float turn[3] = {0, 0, 0};
  float move[3] = {0, 0, 0};
};
// The pose at a frame, joint by joint.
std::vector<JointTurn> PoseNow(const std::vector<PoseTrack>& pose, double frame);
// A joint taken to a place in the world: a hand or a foot by its whole limb, the hips by moving the body, any other by
// turning the joint it hangs on. `body` and `pose` are as they were when it was taken hold of, so a long drag never adds up
// its own errors. What the joints it turns are then; empty when it cannot be.
std::vector<JointTurn> DragJoint(const PosedBody& body, const std::vector<PoseTrack>& pose, double frame, int joint,
                                 const float target[3]);
// A body with one joint turned by `by` (in the world), what hangs on it taken along; and the whole of it turned by `degrees`
// about the up axis through `about`, then moved.
void TurnAt(PosedBody* body, int joint, const Quat& by);
void MoveWhole(PosedBody* body, const float about[3], float degrees, const float move[3]);
// What the joints that stand otherwise in `to` than in `from` are turned to, for a body that has `pose` in `from`.
std::vector<JointTurn> TurnsTo(const PosedBody& from, const PosedBody& to, const std::vector<PoseTrack>& pose, double frame);
// The frames at which any joint has a key.
std::vector<int> PoseFrames(const std::vector<PoseTrack>& pose);

// Edits, one step of Undo each (a drag's `gesture` makes one of all its steps). False when nothing changed.
bool SetPose(Document* doc, int actor, std::string_view joint, int frame, const float turn[3], const float move[3],
             std::string_view gesture = {});
// Joints turned by hand with the playhead at `frame`. A pose with keys at one frame only stands over the whole film, and is
// changed where that key is; once it has keys at two, it moves, and a change is a key at the playhead. A joint turned for
// the first time in a pose that moves is as the clip has it at the pose's other keys.
bool TurnJoints(Document* doc, int actor, int frame, const std::vector<JointTurn>& turns, std::string_view gesture = {});
std::vector<PoseTrack> PoseWith(std::vector<PoseTrack> pose, int frame, const std::vector<JointTurn>& turns);   // the same, without the film
// A key at `frame` for every joint the pose turns, each as it is there.
bool KeyPose(Document* doc, int actor, int frame);
bool MovePoseKeys(Document* doc, int actor, int from, int to, std::string_view gesture = {});
// The pose at `frame` on the body's other side.
bool MirrorPose(Document* doc, int actor, int frame);
bool RemovePoseKey(Document* doc, int actor, std::string_view joint, int frame);
bool RemovePoseKeysAt(Document* doc, int actor, int frame);
bool ClearPose(Document* doc, int actor, std::string_view joint = {});   // empty: all of it

}  // namespace gta6d
