#pragma once

// Recorded movement put on the film's actors (core/body_play.h): before the game hands a pose from its animation to a
// skeleton (plugin/poser.h's routine), the numbers of that pose are written over with the recording's, so that the game
// builds the body, what it wears and what it holds from them as from its own. Which pose that is follows from the film's
// time alone. The game makes a pose before its scripts run or after them: the script thread leaves both the pose of this
// moment and the one of the moment the film will be at with the game's next step, and the game's thread takes the one that
// belongs to its frame. It never waits and never allocates. Nothing stays behind: a frame that is not written over is the
// game's own.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/body_channels.h"
#include "core/body_file.h"
#include "plugin/natives.h"

namespace gta6d::body_player {

// Whether a track's movement is this body's: another person's skeleton has other bones. `fallen`: they are dead and fall or
// lie as recorded, `holds`: they only hold a pose (core/body_play.h RoomForABody), `unseen`: they go along out of the scene
// (RoomForOneUnseen).
enum class Fit { Yes, NotYet, No };
Fit FitOf(int item, const natives::Entity& ped, const std::shared_ptr<const BodyFile>& file, int track, bool fallen, bool holds,
          std::string* why, bool unseen = false);

struct Moment {
  std::shared_ptr<const BodyFile> file;
  int track = 0;
  double seconds = 0;          // of the track
  BodyShares shares{{0, 0, 0}};
  uint8_t closed = 0;          // the hands (core/body_channels.h HandBit) the game has closed round something: their fingers stay its own
  bool right_weapon = false;   // actor currently holds a weapon fastened to wh_r_hand (aligns left-shoulder aim onto wh_l_hand)
  bool aims = false;           // and aims it, by the film
  bool any() const { return shares.of[0] > 0 || shares.of[1] > 0 || shares.of[2] > 0; }
};
// On the script thread, in every tick for every actor that moves as recorded. `own`: where the recording had the body at
// `now`.
bool Put(int item, const natives::Entity& ped, const Moment& now, const Moment& ahead, BodyBone* own);
// On the script thread: replays a recorded rigged CObject skeleton (e.g. 186-bone duffel bag) onto `obj`
// from matching prop tracks in `files` at `seconds`. Returns true if a pose was applied. Before each write the object is looked at once
// more (body_rig::Still): one the game took away meanwhile is not written to.
//
// `movement things off` leaves them as the game made them. The objects are the film's own, made for it and deleted after it, so
// there is nothing to give back.
inline constexpr bool kObjectPoses = true;
void AllowObjects(bool on);
// For a trial: all of the film's things of a model in one shape, a row for each bone of its turn, its place and its size; none: no more.
void ShapeAs(uint64_t model, std::vector<BodyBone> bones);
bool AnyShapes();
bool ObjectsAllowed();
bool PutProp(const natives::Entity& obj, uint64_t model, const float at[3],
             const std::vector<std::shared_ptr<const BodyFile>>& files, double seconds);
// After all of them: who was not asked for again is the game's from here on. True when it let go of someone.
bool Tick();
// The same at once, for this one. True when they had a place.
bool Leave(int item);
// The skeleton of this one's body as it was last put, 0 for none. On the script thread.
uintptr_t SkeletonOf(int item);
// How far the pose the game last built the body from is from the one of `now`, in seconds; 0 for a body that has none.
double Late(int item);
void Clear();

// From the game's threads, as the game is about to pose a skeleton from `frame`.
void AtThePose(uintptr_t skeleton, float* frame, const BoneChannels* channels);
// ... and as it is about to work out that body's cloth from it (plugin/body_cloth.h), several at once perhaps. 1 written,
// 0 not a body that moves as recorded, -1 a fault, which is the cloth's alone.
int AtTheCloth(uintptr_t skeleton, float* frame, size_t frame_floats, const BoneChannels* channels);
bool Plays();   // anyone at all

// How it goes, for a look in the game.
struct Look {
  int item = 0;
  uint32_t bones = 0, groups = 0, matched = 0;   // of the body and what it wears; the groups the recording has too
  double seconds = -1;                           // the track's, as last written
  uint64_t written = 0;                          // poses
  uint32_t shared = 0, outside = 0;              // values of the last one that could not be written
  uint64_t changed = 0;                          // poses of a skeleton that had just changed
  uint64_t clothed = 0;                          // its cloth's jobs
  bool before_scripts = false;                   // the game poses it before its scripts run
  // The skeleton against the recording, the most since Measure(true): the bones that go by the recording alone.
  uint64_t compared = 0;
  float degrees = 0, centimetres = 0;
  int turned = -1, moved = -1;                   // those bones
  float mean_degrees = 0;                        // over every bone and pose compared
};
std::vector<Look> Looks();
void Measure(bool on);     // compares with every tick, which takes time
void Allow(bool on);       // for checks in the game
bool Allowed();

}  // namespace gta6d::body_player
