#pragma once

// The props of a scene: objects of the game that stand where the film puts them (ItemKind::Prop). The film keeps the
// model's name in Item::kit, where the prop's foot is, the way it faces and how it is tilted; the plugin makes the object
// (plugin/scene_props.h). Nothing here touches the game.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/film.h"
#include "core/vehicle_kinds.h"

namespace gta6d {

// As many as one scene may have: each is an object the game keeps for the film whether it is seen or not.
inline constexpr int kMostSceneProps = 60;

int PropsIn(const Shot& shot);

// A model's box around its origin, metres, along the game's axes: across, along (its front), up.
struct PropBox {
  float low[3] = {0, 0, 0};
  float high[3] = {0, 0, 0};
};
// Whether a box the game gave can be a thing's: finite, not turned inside out, not without a size and not huge.
bool UsableBox(const PropBox& box);

// How far a prop's origin is above its lowest point, tilted as it is (degrees, as Item::tilt has them): what its origin
// is to be put above the ground for it to stand on it.
float FootBelowOrigin(const PropBox& box, const float tilt[2]);

// The eight corners of a prop's box in the director's space, for its foot at `position`: the four below in turn, then the
// four above them. `heading` and `tilt` in degrees.
void PropCorners(const PropBox& box, const float position[3], float heading, const float tilt[2], float corners[8][3]);

// The nearest crossing of the line from `from` along `along` (of length 1) with a prop's box, `grown` metres wider on
// every side; below 0 for none.
float PropHit(const PropBox& box, const float position[3], float heading, const float tilt[2], const float from[3],
              const float along[3], float grown);

// Whether a press that means a vehicle (core/vehicle_kinds.h VehicleHit: `vehicle` metres along the line of sight) and
// meets a prop's box too, `prop` metres along it, is the vehicle's: only where the vehicle stands before the prop. A press
// means a vehicle well beside it as well, and what is seen there is the prop.
bool VehicleBeforeProp(VehicleSize size, const float position[3], float heading, const float origin[3],
                       const float direction[3], float vehicle, float prop);

// A tilt as the film keeps it: within a half turn either way.
float ClampTilt(float degrees);
// How bright a video is on a screen: 0.0x to 100.0x.
float ClampScreenBrightness(float brightness);
// The light of a screen that shows a video, by the light its model has and the brightness set for it. 1x is as strong as the
// lit signs of the game, which carry 500 to 1500 where the models of the LED walls carry 1: far too dim to be seen.
inline constexpr float kScreenLight = 1000.0f;
float ScreenLight(float model, float brightness);

// How a model has to stand for its front to be where a new prop's is and its foot down, in degrees (as Item::tilt and
// Item::heading have them; `turn` is added to the heading). All 0 for nearly every model.
struct PropStand {
  float tilt = 0;
  float lean = 0;
  float turn = 0;
};
PropStand PropStandOf(std::string_view model);
// Gives it to a prop that has just been put into the film, its heading set. One a film has already stays as it is.
void StandNewProp(Item* item);

// "Chair wood 2", then "Chair wood 2 (2)"...: the first such name no prop of the shot has.
std::string FreePropName(const Shot& shot, const std::string& title);
// Whether a name is one of those, not one somebody typed.
bool IsGivenPropName(const std::string& name, const std::string& title);

// "0.95 x 1.2 m, 2.1 m high".
std::string PropSizeText(const PropBox& box);

// A copy of a prop, moved by `offset`: shown even when the first is hidden, and free to be moved. The caller gives the
// name (Document::AddCopy the rest).
Item CopyOfProp(const Item& prop, const float offset[3]);

// Light-emitter club and stage LED walls. The game's list of render targets has none of them: they show a video through a
// dynamic target (rtHash 0), as its own linked LED screens do. Only these are bound that way, since it changes what every
// object of the model shares.
bool IsLedScreenModel(std::string_view model);

// Whether a video is really seen on this model: the LED walls above, and the screens tried one by one in the game. Many
// others take a video as well, but stay black, or show it on their keys or their back.
bool ShowsVideo(std::string_view model);

// Curated in-game Bink (.bk2) screen movies from common.rpf (ccs_core_binks.meta). `key` is the normalized path under
// `movies/` without `.bk2`, which the game's Bink table indexes by lowercase JOAAT32 hash.
struct ScreenMoviePreset {
  const char* key;
  const char* title;
  const char* detail;
};
const std::vector<ScreenMoviePreset>& ScreenMoviePresets();

// Normalizes a typed or saved Bink movie name ("set_dressing/DN02B_CLB_1_LOOP", "$(common)/movies/set_dressing/...",
// "0x12345678", "my_visual.bk2" or "file:my_visual.bk2") to the canonical form stored in Item::screen_movie. A file of the
// person's own is only its name, looked for in the Screens folder: a path is refused, also one in a film. False with the
// reason if blank or refused.
bool ScreenMovieFromText(std::string_view text, std::string* out, std::string* error = nullptr);
// True when `normalized` is a file in the Screens folder ("file:...").
bool IsCustomScreenMovie(std::string_view normalized);
// That file's name, or empty for in-game movies.
std::string CustomScreenMovieFile(std::string_view normalized);
// The 32-bit hash passed to GRAPHICS::_SET_BINK_MOVIE_FROM_HASH (0 if empty or invalid).
uint32_t ScreenMovieHash(std::string_view normalized);
// Human-readable label for a preset, custom .bk2 file, or in-game movie path.
std::string ScreenMovieTitle(std::string_view normalized);

// A screen's video in an export. The game plays it by the clock on the wall, and a picture of an export takes much longer
// than its part of the film: so it is held, and let run until its own frame is the one of the film's moment.
class VideoPace {
 public:
  // Asked on each tick with the frame the video is at (from 1 to `frames`, then 1 again), its frames a second, and the
  // seconds of the film's scene: whether it is to run on. It goes on from where it is at the first one, and again from
  // there when the film goes back.
  bool Runs(uint32_t frame, uint32_t frames, float rate, double seconds);

 private:
  bool begun_ = false;
  uint32_t last_ = 0;
  double from_ = 0, seen_ = 0;
  double gone_ = 0;   // frames since then
};

}  // namespace gta6d
