#pragma once

// An actor who sits, half sits or leans on something, and the limbs of a body that go through what stands around it. The
// top under the hips and its front edge are found by lines; the actor is moved, and turned where it faces no free edge, so
// that its seat rests on the top with the knees just past the edge, and the legs are bent clear of the front with the feet
// on the floor where it is within reach. The answer is a turn and a move of the whole actor and a turn for every joint that
// is bent, for the film's own mark and pose to hold. Nothing here knows the game: the lines are asked of a function
// (core/surroundings.h), which may answer a few at a time (LineBook). Sizes go by the length of the body's own thigh.

#include <array>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/pose_track.h"
#include "core/surroundings.h"

namespace gta6d {

// Lines answered a few at a time. What is worked out of them is worked out anew every turn, until no line it asks is missing.
class LineBook {
 public:
  void Clear() { known_.clear(); }
  // Runs `work` with at most `lines` new lines asked of `ray`. True when every line it wanted was there.
  template <class Work>
  bool Turn(const RayFn& ray, int lines, Work&& work) {
    bool whole = true;
    const RayFn known = [&](const float from[3], const float to[3]) {
      for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(from[i]) || !std::isfinite(to[i])) return RayHit{};
      }
      const std::array<float, 6> key = {from[0], from[1], from[2], to[0], to[1], to[2]};
      const auto it = known_.find(key);
      if (it != known_.end()) return it->second;
      if (lines <= 0 || !whole) {
        whole = false;
        return RayHit{};
      }
      --lines;
      return known_[key] = ray(from, to);
    };
    work(known);
    return whole;
  }

 private:
  std::map<std::array<float, 6>, RayHit> known_;
};

// A limb whose middle goes through something. One that only touches a thing or rests on it is none.
struct LimbIn {
  const char* name = "";   // "Right shin"
  int joint = -1;          // the joint it begins at, as PoseJoints() has them
  float depth = 0;         // metres it has to go to be out
  float at[3] = {};        // where on it that is
  RayHit into;
};
// All of them, the deepest first.
std::vector<LimbIn> LimbsThrough(const PosedBody& body, const RayFn& ray);
// The same as a sentence, of what the deepest goes into: "Right shin goes into the crate", "Both shins go into the crate".
// Empty for none.
std::string LimbsSaid(const std::vector<LimbIn>& limbs, const std::string& into);
bool IsLimb(std::string_view name);   // one of LimbIn::name

enum class FitKind : uint8_t {
  None,
  Seat,   // on a top, the legs over its edge
  Rest,   // on a top with the whole body: lying, or the legs up
  Lean,   // against a side
  Limb,   // one limb brought out
};
struct BodyFit {
  FitKind kind = FitKind::None;
  std::string why;                 // when none, in a person's words
  // The whole actor: turned by `turn` degrees about the up axis through `about`, then moved.
  float about[3] = {};
  float turn = 0;
  float move[3] = {};
  std::vector<JointTurn> joints;   // what the joints that are bent are turned to
  PosedBody body;                  // as it stands then
  RayHit on;                       // the thing
  float top = 0;                   // its height where the actor sits
  bool floor = false;              // a foot stands on the floor
};
// `pose` is the one `body` stands in at `frame`; without `may_turn` the actor keeps its heading.
BodyFit FitToSeat(const PosedBody& body, const std::vector<PoseTrack>& pose, double frame, bool may_turn, const RayFn& ray);
// One limb brought to the nearest side where it is free: an arm or a leg bent, the whole actor moved for the body and the
// head (only with `may_move`).
BodyFit BringOut(const PosedBody& body, const std::vector<PoseTrack>& pose, double frame, const LimbIn& limb, bool may_move,
                 const RayFn& ray);

// The fit put into an actor of a shot `length` frames long: its mark, which is `mark` now, the way it faces, `heading` now
// (degrees), and its pose at `frame` (BendAt).
void PutFit(const BodyFit& fit, int frame, int length, const float mark[3], float heading, Item* actor);
// Joints turned for what the actor does at `frame`: over the whole film where one clip or none lasts all through, else only
// from where that clip begins to where it ends, so that nobody stands with the legs of one who sits. A pose with keys of the
// person's own is changed as TurnJoints does.
void BendAt(Item* actor, int frame, int length, const std::vector<JointTurn>& turns);

}  // namespace gta6d
