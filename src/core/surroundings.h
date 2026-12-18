#pragma once

// What stands around an actor that a scene can use: a wall, a vehicle, a railing, a table or counter, a ledge
// to sit on, a curb or steps, a post (a pole, a sign's, a tree's trunk). Found by lines from the actor's feet out to the sides at several heights and a look
// down past each face for its top; then the scenes that fit one (core/scene_list.h's names), and where the actor
// stands and faces to play one against it. Nothing here knows the game: the lines are asked of a function.
//
// Headings are degrees as the film keeps them: facing h one looks along (-sin h, 0, -cos h).

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace gta6d {

enum class SurroundKind : uint8_t { Wall, Vehicle, Railing, Table, Ledge, Curb, Post };
inline constexpr int kSurroundKinds = 7;
inline constexpr uint8_t SurroundBit(SurroundKind kind) { return static_cast<uint8_t>(1u << static_cast<int>(kind)); }
// As the picture's chip names it: "Wall", "Car", "Railing", "Table", "Ledge", "Curb", "Post".
const char* SurroundName(SurroundKind kind);

// What one line met: where, the face's normal there (pointing back at the line), whether it was a vehicle, and which
// thing it was (any number the same for one thing; 0 for the map, which is not told apart).
struct RayHit {
  bool hit = false;
  float point[3] = {};
  float normal[3] = {};
  bool vehicle = false;
  uint64_t entity = 0;
};
using RayFn = std::function<RayHit(const float from[3], const float to[3])>;

struct Surround {
  SurroundKind kind = SurroundKind::Wall;
  float bearing = 0;      // the heading that looks at it from the feet, degrees 0..360
  float distance = 0;     // from the feet to its face along the ground, metres
  float top = 0;          // its top over the feet, metres (a wall or a tall vehicle: the highest height tried, or more)
  float point[3] = {};    // where the nearest line met its face, at the feet's height
  float facing = 0;       // the heading its face looks out along (toward the feet), degrees 0..360
  float width = 0;        // degrees of the circle round the feet it fills
};

// How far the lines reach from the feet, and how many go round.
inline constexpr float kSurroundReach = 1.6f;
inline constexpr int kSurroundDirections = 16;
inline constexpr float kNarrowSide = 0.3f;

// Everything around `feet` (on the ground the actor stands on), nearest first. Lines are asked at 7 heights in each
// of 16 directions, two down past a face that has a top within reach, and two beside a wall or a railing for how wide
// it is: one narrower than kNarrowSide each way (a pole, a sign's, a trunk) is a post when it is as tall as a person's
// shoulder, and nothing when lower (a bollard, a hydrant).
std::vector<Surround> ScanSurroundings(const float feet[3], const RayFn& ray);

// Which of the actor's sides a scene plays against its thing with.
enum class SceneSide : uint8_t { Back, Front, Left, Right };

// What a scene needs, by the words of its name ("Scenes/Lean/Wall Back (Female, Male)"): the things it can be
// played against, the side, how far from the thing's face the actor stands, and how well it fits (0 best).
struct SceneUse {
  bool fits = false;
  uint8_t kinds = 0;          // SurroundBit of each
  SceneSide side = SceneSide::Back;
  float standoff = 0.3f;      // metres from the face to the actor's feet
  int rank = 0;
  bool rests = false;         // the arms or an elbow rest on its top (a railing's or a bar's, facing it or beside it)
};
SceneUse SceneUseOf(const std::string& path);

// Where the actor stands and the way it faces for a scene used against `s` with its `side`, `standoff` from the
// face, on the ground at `feet`'s height.
void PlaceAgainst(const Surround& s, SceneSide side, float standoff, const float feet[3], float place[3], float* heading);

// The kinds of thing a scene may take `s` for: its own, and a wall's too for a vehicle as tall as a van.
uint8_t KindsOf(const Surround& s);

// Whether a scene's use fits a thing of `kinds` (KindsOf).
inline bool Fits(const SceneUse& use, uint8_t kinds) { return use.fits && (use.kinds & kinds) != 0; }

// The heights of a top the arms or an elbow rest on (SceneUse::rests): a railing's or a bar's. A car's side has none: at
// those heights it has its door and window, and its top is the roof.
inline constexpr float kRestLeast = 0.85f;
inline constexpr float kRestMost = 1.3f;
inline bool TopToRestOn(const Surround& s) { return s.top >= kRestLeast && s.top <= kRestMost; }

// The scenes of `paths` that fit `s`, best first (by rank, then as listed). Against a vehicle, those played with the
// back to it come first (a car is leaned on with the back); a drunk's or a sick one's come last. One that rests the arms
// on its thing only where the thing's top is at a railing's height (TopToRestOn).
std::vector<std::string> ScenesFor(const Surround& s, const std::vector<std::string>& paths);
// The same for a thing of `kinds` (KindsOf), with or without a top to rest the arms on.
std::vector<std::string> ScenesForKinds(uint8_t kinds, const std::vector<std::string>& paths, bool top_to_rest_on = true);

// How the list of a thing is headed: "Against the wall", "On the car", "At the railing", "At the table", "On the
// ledge", "On the curb", "Against the post".
const char* SurroundHeading(SurroundKind kind);

// The words for a side, as a chip's list says it: "back to it", "facing it", "with it on the left", "with it on the
// right".
const char* SideWords(SceneSide side);

}  // namespace gta6d
