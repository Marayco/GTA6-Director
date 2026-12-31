#pragma once

// Where a place of the world shows in the camera's picture, and what of the world a point of that
// picture is on; an actor's facing; and when a person the game did not make is asked for again.

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/film.h"

namespace gta6d {

// An actor whose person the game did not make. The game may only have been slow (a jump across the map, a load), so they are
// asked for again, some seconds later and a few times; the same actor number in another film, or played by another person,
// has not been asked for at all.
struct PersonNotMade {
  std::string kit;        // who was asked for
  uint64_t film = 0;      // Document::serial
  uint64_t at_ms = 0;     // when the last ask failed
  int times = 0;          // how many have, one after another
};
enum class NotMade {
  kAsk,       // ask now
  kLater,     // the last ask failed a moment ago
  kGivenUp,   // as often as it is tried
};
inline constexpr int kPersonAsks = 3;
inline constexpr uint64_t kPersonAskAgainMs = 10000;
NotMade AfterNotMade(const PersonNotMade& failed, const std::string& kit, uint64_t film, uint64_t now_ms);
// The book after an ask failed now; `before`: the actor's as it was (a new one for none).
PersonNotMade NotMadeAgain(const PersonNotMade& before, const std::string& kit, uint64_t film, uint64_t now_ms);
// Whether the cover over a scene just opened (core/scene_arrival.h) stays for one that is not there: for one that is being made, or
// is asked for now. One that waits for its next ask comes into the open picture.
inline bool CoverWaitsFor(bool being_made, NotMade now) { return being_made || now == NotMade::kAsk; }
// ... and whether a film that somebody plays waits for one (core/gun_waits.h PlayWaitsForTheScene): also for one that waits for its next ask.
// The asks for six people ended unanswered within a second, and all six came fifteen seconds later (2026-12-29).
inline bool PlayWaitsFor(bool being_made, NotMade now) { return being_made || now != NotMade::kGivenUp; }
// Those of all the film's actors, or of its vehicles, by item.
class NotMadeBook {
 public:
  // While `pictures` are taken of the film nobody is asked for anew: its frames would wait for an ask that takes as long as the last
  // one did, or a car would come into the middle of the video.
  NotMade Now(int item, const std::string& kit, uint64_t film, uint64_t now_ms, bool pictures) const;
  // The ask for it failed. True when it is asked for again later. `late`: it was given up while the game was still at it, under this
  // number (0: the game refused it). What was asked for then would be made into the late one, and take as long: it is given up until
  // that has ended (Ended). `may_give_up`: false for lead models that must never be permanently blacklisted across a film.
  bool Failed(int item, const std::string& kit, uint64_t film, uint64_t now_ms, std::string why, uint32_t late = 0,
              bool may_give_up = true);
  // Each tick: `runs` says of such a number whether the game is still at it, or what it made has yet to go.
  void Ended(const std::function<bool(uint32_t)>& runs);
  // It is there: its failures count one after another. Also for one that is let go, or played by another.
  // When `kit` is given, that model is known creatable in `film` and will not be given up across other items.
  void Made(int item, const std::string& kit = {}, uint64_t film = 0);
  // True once at least one item of `kit` has been made in `film`.
  bool KnownGood(const std::string& kit, uint64_t film) const {
    return !kit.empty() && kit_made_.count({film, kit}) != 0;
  }
  void Clear() {
    failed_.clear();
    kit_failures_.clear();
    kit_given_up_.clear();
    kit_late_.clear();
    kit_made_.clear();
  }
  // The game is still at an ask for it that was given up: it is asked for again once that has ended.
  bool Late(int item, const std::string& kit, uint64_t film) const;
  // Why the last ask for it as this failed; null when none did.
  const std::string* Why(int item, const std::string& kit, uint64_t film) const;

 private:
  struct One {
    PersonNotMade asks;
    std::string why;
    uint32_t late = 0;
  };
  using KitKey = std::pair<uint64_t, std::string>;
  struct KitLate {
    uint32_t late = 0;
    std::string why;
  };
  std::map<int, One> failed_;
  std::map<KitKey, int> kit_failures_;
  std::map<KitKey, std::string> kit_given_up_;
  std::map<KitKey, KitLate> kit_late_;
  std::set<KitKey> kit_made_;
};

// A soldier + may take: one of the level's, not the person's own and not an actor already.
struct Candidate {
  uint64_t id = 0;
  float position[3] = {0, 0, 0};   // its feet
};

// The picture seen through `view` (`view.fov` up and down, `aspect` times as wide, its roll
// included) as the editor's monitor shows it: (u, v) from its top left corner, 0 to 1 across and
// down. Where a point of the world shows in it; false when the point is not in front of the camera.
// With a fisheye in the view (CameraView::fisheye) that is where the bent picture shows it, here and in all below.
// Clip a whole segment before perspective division. Both endpoints may be outside the picture.
bool PictureSegment(const CameraView& view, float aspect, const float a[3], const float b[3], float uv[4]);
bool PictureOf(const CameraView& view, float aspect, const float world[3], float* u, float* v);
// A straight line of the world is a curve in a bent picture: PictureSegment of such a view gives its two ends as the
// straight lens has them, and this where the bent one shows a place on the line between them.
void BendInPicture(const CameraView& view, float aspect, float* u, float* v);
// Distance along the lens axis. Zero means outside the frame or lens range.
float FocusDepth(const CameraView& view, float aspect, const float world[3]);

// The point of the level plane `height` metres up that shows at (u, v) in the picture: where a
// click there puts an actor's feet. False when the line from the camera through (u, v) does not
// meet the plane in front of it, or meets it farther than `farthest` metres away (near the
// horizon a pixel spans kilometres).
bool GroundAt(const CameraView& view, float aspect, float u, float v, float height, float farthest, float out[3]);

// The floor an actor stands on is the first thing met going straight down from this far over his
// mark: high enough to find the floor when the mark lies a little under it or a step rises, low
// enough not to take a table or a truck bed over a crouching soldier for it (measured live
// 2026-12-07: of the Prologue's 35 soldiers, 32 stood within 4 mm of the floor the game's ray cast
// gave; one sat 1.3 m under something).
constexpr float kFloorReach = 0.6f;
constexpr float kFloorDepth = 60.0f;   // and this far under it

// The line of sight through (u, v) of the picture: from the camera's place (`origin`) along
// `direction`, a unit vector. The game's ray cast follows it to what the pointer is on.
void RayThrough(const CameraView& view, float aspect, float u, float v, float origin[3], float direction[3]);

// The outline of a soldier standing at `feet`, flat towards the camera: where a new actor will be.
struct Figure {
  std::vector<float> body;      // (u, v) pairs, a closed outline from his feet to his shoulders
  float head[2] = {0, 0};       // the middle of his head
  float head_radius = 0;        // in picture heights
};
bool FigureInPicture(const CameraView& view, float aspect, const float feet[3], Figure* out);

// The soldier a click at (u, v) is on: of those whose figure (a soldier's width, from the feet to
// his height) covers the point in the picture, or comes within `reach` of it (a share of the
// picture's height), the nearest to the camera. 0 when the click is on none.
uint64_t SoldierAt(const CameraView& view, float aspect, float u, float v, const std::vector<Candidate>& soldiers,
                   float reach);

// An actor's facing. A heading is in radians about the vertical axis, as actors::Actor::heading and
// the free camera count it: a soldier at heading h looks along (-sin h, 0, -cos h).
// The game keeps a soldier's facing as a turn about the vertical axis in his motion machine's
// stored transform (x, y, z, w); HeadingRotation gives that turn for a heading, and
// HeadingOfRotation reads one back (q and -q alike).
void HeadingRotation(float heading, float q[4]);
float HeadingOfRotation(const float q[4]);
// The heading that faces `to` from `from` (the heights are ignored).
float FacingToward(const float from[3], const float to[3]);
// How far apart two headings are, the short way round: 0 to pi.
float HeadingApart(float a, float b);

// Whether an actor lets go of his soldier because he is to be of another kind now: `actor_kit` is his kind
// (Item::kit), `made` whether the director made his soldier, `made_kit` the kind it was made as
// (empty when not known). Only a soldier known to be of another kind is let go: the keeper then
// gives him a spare of his kind or makes one, and an undo of the recast does the same the
// other way. An actor of no kind, or one played by a soldier of the level's, keeps whoever he has.
bool LetGoOfSoldier(std::string_view actor_kit, bool made, std::string_view made_kit);

}  // namespace gta6d
