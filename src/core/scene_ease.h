#pragma once

// A scene clip's ease in and ease out.
//
// Off, as a clip is made: a cut. The actor is in the scene's pose from the clip's first frame to its last, and
// stands from the frame after. On: the game's own way into the scene (the lean found, the drink taken out) is
// played BEFORE the clip, timed to end where it starts, and its way out AFTER the clip's end; the timeline draws
// both as ramps on the bar. Ways in and out are played only while the film plays or is made into a video: the
// world stands otherwise, and a scene cannot be put at a moment of itself.
//
// How long a way in or out takes is the game's, per scene, in the world's seconds: measured each time one is
// played (from the tell to the scene, from the end to standing), remembered across sessions; a scene never played
// is guessed. The same way out took 2.0, 2.4 and 7.4 s (2026-12-17): the book errs long, as a way in that ends
// early has the actor in the scene a moment before the clip, and one that ends late is a cut into the pose.
// A way out is played to its end in any case: the ramp on the bar is how long it is expected to take.

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/film.h"

namespace gta6d {

// 2026-12-17, a film's three scenes by a car told with their way in: 4.4, 4.9 and 5.7 s of the world.
inline constexpr float kGuessWayInSeconds = 5.0f;
inline constexpr float kGuessWayOutSeconds = 3.0f;
// A way longer than this was the game loading, or waiting: not kept.
inline constexpr float kLongestWaySeconds = 20.0f;

// How many of the world's seconds pass in a second of the film as it plays: the world runs at the World page's
// speed times the film's, at most at its own pace (at 2x and 4x the film runs ahead of it).
inline float WorldPerFilmSecond(float world_told, float film_speed) {
  if (!(film_speed > 0) || !(world_told > 0)) return 1.0f;
  return world_told / film_speed;
}

// A scene told with a time to leave it (a clip's ease out) leaves by the game's own clock. Told again, its ped drops the
// pose and takes it anew in plain sight: so only when that time is no longer its clip's end as the film starts to run,
// or once the film was put elsewhere while it plays (a loop, a seek). A slow drift is left: under a speed ramp past the
// world's own pace it would be told twice a second.
inline constexpr double kLeaveSlackMs = 500;
struct SceneLeave {
  double at_ms = 0;    // the world's time it was told to leave at
  double off_ms = 0;   // how far that was from its clip's end at the last look
  bool ran = false;    // the film ran then
};
// Each tick the scene is on. `timed`: it was told with a time; `runs`: the film runs, or a video is about to; `plays`: it
// plays by itself (a video's frames only ever go on); `ends_ms`: the world's time at its clip's end, as the film is now.
inline bool LeaveAnew(SceneLeave* leave, bool timed, bool runs, bool plays, double ends_ms) {
  const double off = leave->at_ms - ends_ms;
  const bool began = !leave->ran;
  const bool jumped = plays && std::fabs(off - leave->off_ms) > kLeaveSlackMs;
  leave->off_ms = off;
  leave->ran = runs;
  if (!runs) return false;
  return !timed || ((began || jumped) && std::fabs(off) > kLeaveSlackMs);
}

// The frames of the film a scene's way in takes before its clip, and its way out after it, at `world_per_film`:
// no further than the actor's clip before it (or the film's first frame) and the one after (or the film's end).
struct EaseSpan {
  int before = 0;
  int after = 0;
};
EaseSpan EaseFrames(const std::vector<Clip>& clips, size_t index, float in_seconds, float out_seconds, float world_per_film,
                    int fps, int film_length);

enum class ScenePart { None, WayIn, Inside, WayOut };
struct SceneAt {
  int index = -1;   // the clip, in the actor's clips
  ScenePart part = ScenePart::None;
};
// The way in and out of each of an actor's clips, in the world's seconds (a clip that is no scene: none).
struct WaySeconds {
  float in = 0;
  float out = 0;
};
// Which scene clip has the actor at `frame`, and how: inside it, or in its way in or out (only while the film
// `runs`). `ways[i]` belongs to `clips[i]`. A clip that is no scene (IsScenePath) or has no ease of that end is
// passed over for its ease.
SceneAt SceneClipAt(const std::vector<Clip>& clips, const std::vector<WaySeconds>& ways, int frame, bool runs,
                    float world_per_film, int fps, int film_length);

// What was measured, per scene (its scenario's hash): the way in and out, in milliseconds; 0 not yet.
struct SceneWayTimes {
  uint32_t in_ms = 0;
  uint32_t out_ms = 0;
};
using SceneWayBook = std::map<uint32_t, SceneWayTimes>;
// A way measured (not past kLongestWaySeconds): a longer one is kept as it is, a shorter one brings the book a third
// of the way down to it. True when the book changed.
bool NoteWay(SceneWayBook* book, uint32_t scene, bool way_in, double ms);
// The book as kept in Documents\GTA6 Director\scene-ways.txt: a line "<hash hex> <in ms> <out ms>" each.
std::string FormatSceneWays(const SceneWayBook& book);
SceneWayBook ParseSceneWays(const std::string& text);
// The seconds a scene's way in and out take: as measured, or guessed.
WaySeconds WaysOf(const SceneWayBook& book, uint32_t scene);

}  // namespace gta6d
