#pragma once

// A camera that works with one of the film's actors:
//
//   Own     it flies its keys as they are (core/camera_track.h PathOf), the path the person keyed.
//   Watch   its keys place it as they are; its aim turns to keep the actor framed: as each key framed
//           him (a key that had him left of centre keeps him there), between keys as the keys blend.
//   Follow  its keys ride with him: each is kept in his terms (how far ahead of him, to his side, above,
//           and how it looks against his facing), so the shot moves and turns with him as he walks or
//           a cue carries him.
//   Eyes    it sees about where his eyes are: head height over where he stands, a little ahead, turned
//           with his facing. His head is not read from the game (no head bone of the soldier is known
//           to the director), so a cue that bows or turns his head is not followed. Its keys, if any,
//           turn the look against his facing and set its pitch, roll and lens; without any it looks
//           straight ahead.
//
// Where the actor is at a moment comes from the film's own plan of him (PlannedSubject): his mark,
// where his walks have him then (core/walk_plan.h StandAt), and how far his clips' cues have carried
// him by then (core/root_motion.h TravelAlong). So scrubbing, a cinematic and a video export (which
// steps the film frame by frame) see the same shot. What the plan does not say (where an actor without
// a mark is, the way one without a facing of his own faces) is the host's to fill from elsewhere, and
// the host says so (PlanSource).
//
// Every mode is the camera path of its keys, each turned into the mode's terms first, so a key's ease
// (core/key_ease.h) goes as it goes on its own camera: a hold holds the framing, a linear key keeps a
// steady speed. At a key the camera sees as that key saw while the actor is where the key had him
// (CameraView::anchor).

#include <functional>
#include <memory>
#include <string>

#include "core/film.h"
#include "core/performance_carry.h"
#include "core/root_motion.h"
#include "core/walk_plan.h"

namespace gta6d {

// Its name in the film's file and the commands: "own", "watch", "follow", "eyes", "track", "orbit".
const char* CameraRigName(CameraRig rig);
// The rig of a name; false for none.
bool CameraRigFromName(const std::string& name, CameraRig* rig);
// Whether a camera's rig uses its actor (Watch, Follow, Eyes) and has one.
bool RigsSubject(const Item& camera);

// Where on him the director looks: his chest, what the editor frames (kChest of core/cast.cpp).
inline constexpr float kChestHeight = 1.2f;
// His eyes, approximated: the player's camera rides 1.62 m over the person's soldier (measured), so
// that height over where he stands, and this far ahead of his feet so that his head stays behind the
// lens (a guess: his head is not read from the game).
inline constexpr float kEyeHeight = 1.62f;
inline constexpr float kEyeAhead = 0.15f;
// Nearer than this to his chest a watching camera stops turning to him (the aim of a point inside it
// is no aim): it looks as its own path does.
inline constexpr float kNearestWatch = 0.05f;
// The steepest the camera looks up or down (the fly camera's own limit, core/fly_camera.h).
inline constexpr float kRigPitchLimit = 1.553f;

// Where the film has an actor at a moment.
struct SubjectAt {
  bool known = false;   // false: no actor, or nothing says where he is
  // All of it from the film itself; false when something the host gave filled in (PlanSource).
  bool planned = false;
  Placement place;      // his feet, and his heading (radians, core/cast.h)
};

// What the plan of an actor is read with.
struct PlanSource {
  int fps = 24;
  GaitTable gaits = MeasuredGaits();
  // A cue's travel by its label (core/root_motion.h TravelOf); empty: clips carry him nowhere.
  TravelOf travel_of;
  std::function<void(const Clip&, double, float*)> blast;
  // What the film does not say, from elsewhere (in the game: his soldier as the game has him). Each
  // returns false when it does not know either. `unmarked`: where an actor without a mark stands.
  // `facing`: the way an actor without a facing of his own (Item::faced) faces at his mark.
  std::function<bool(int item, Placement* out)> unmarked;
  std::function<bool(int item, float* heading)> facing;
  // Then moves him on by what is not the film's (in the game: a cue played by hand from the Actor
  // page). Returns true when it moved him.
  std::function<bool(int item, Placement* place)> carried;
  // Where a vehicle is at `time` (frames at `fps`), from its baked DriveTrack (core/drive_plan.h).
  // Returns true when a drive track places the vehicle at `time`; false falls back to its mark.
  std::function<bool(int item, double time, Placement* out)> vehicle_at;
  // The actor's plan (core/performance_carry.h): where getting out of a vehicle and what carried them leaves them. Asked for
  // once by PlanOf, which then has it as `plan`. Without, an actor is on their mark and their walks alone.
  PlanFor plan_for;
  std::shared_ptr<const ActorPlan> plan;
};

// Where the film has `actor` (or a vehicle) at `time` (frames at source.fps): for an actor, his mark
// (or `unmarked`), turned by his facing (or `facing`), then along his walks (StandAt), then on by his
// clips (TravelAlong), then by `carried`; for a vehicle, `vehicle_at` (its DriveTrack) or its mark.
// Unknown for an item that is neither actor nor vehicle, or one that nothing places.
SubjectAt PlannedSubject(const Item& actor, double time, const PlanSource& source);

// Where the subject is at a time (frames).
using SubjectPlan = std::function<SubjectAt(double time)>;
// The plan of the actor or vehicle `subject` of `shot` (none when it is neither). An actor in a vehicle's seat is where the
// vehicle is.
SubjectPlan PlanOf(const Shot& shot, int subject, const PlanSource& source);

// A camera's actor or vehicle in its shot: the subject its rig uses, or null when it has no rig, no
// subject, or the subject is neither an actor nor a vehicle of the shot.
const Item* RigSubject(const Shot& shot, const Item& camera);

// What `camera` sees at `time` (frames at `fps`): its own path for Own, or for a rig whose subject the
// plan does not know; the rig's view otherwise. False when there is nothing to see: no keys and no
// eyes to see from.
bool CameraViewAt(const Item& camera, double time, int fps, const SubjectPlan& subject, CameraView* out);

// The view a camera keys at `time` with what is seen there (the fly camera's view): marked with where
// its actor (Item::subject) is then, when it has one the plan places; also while it is its own, so that
// the key keeps its framing of him when it works with him again.
CameraView AnchoredView(const Item& camera, const CameraView& seen, double time, const SubjectPlan& subject);

// Anchors a live 0-key rig view to `subject` at `time` (for Look and Orbit, aims straight at the
// subject; for Orbit, ensures a safe minimum radius so the camera never orbits inside).
CameraView PrepareRigView(CameraRig rig, const CameraView& seen, double time, const SubjectPlan& subject);

// Makes a camera watch, attach to, follow, orbit, see through the eyes of, or leave `subject` (an
// actor or vehicle of the shot; 0 for none, which is Own whatever `rig` says). Its keys are marked
// with where the film has the subject at each (AnchoredView) when the subject changes. When
// `current_view` is given, also captures a live 0-key rig mount at `current_time` so the mode works
// immediately without requiring manual keyframes.
bool SetCameraRig(Document* doc, int camera, CameraRig rig, int subject, const PlanSource& source,
                  const CameraView* current_view = nullptr, double current_time = 0.0);

// The short line the outliner gives it: "watches Actor 1", "rides Actor 1", "eyes of Actor 1"; empty
// for Own.
std::string RigCaption(CameraRig rig, const std::string& actor);

}  // namespace gta6d
