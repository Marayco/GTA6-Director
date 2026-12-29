#pragma once

// Performances: the game's own animation clips, played on an actor as clips of its track, the way BF6 Director's
// performances are (core/performance.h): chosen from a list in the animation browser, previewed on the actor, put on
// the timeline, moved and trimmed there, with their speed, direction, start and a freeze frame on the Actor page.
//
// A scene (core/scene_list.h) is a scenario the game plays as it likes, at its pace, from its way in; a performance is
// one clip of one of the game's animation dictionaries, played by the director at the moment of it the playhead is at
// (PLAY_ENTITY_SCRIPTED_ANIM, plugin/clip_player.h): the same frame each time the film is played, on the actor's mark.
//
// The list is data/performances.txt (tools/gen_performances.py made it from the clips read out of the game), one
// clip a line:
//
//     <folder>|<title>|<dictionary>|<clip>|<seconds>|<tags>
//
// The folder may have folders inside it ("Guns/Pistol"); the tags are words: "loop" (the clip starts over when it is
// played past its end), and the kinds of weapon it is made for (core/weapon_names.h: pistol, revolver, smg, rifle,
// sniper, shotgun, heavy, melee, thrown; "gun" for any firearm). A clip's name in the film is
// "Performances/<folder>/<title>".

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/film.h"
#include "core/performance_ways.h"

namespace gta6d {

inline constexpr const char* kPerformanceRoot = "Performances/";

// How a clip comes in over what the ped did (the clip player's blend in, plugin/clip_player.h): the seconds it takes, and 0
// at once. Not GTA V's speed, where 1000 was at once: told with 1000 a clip was never seen (the actor stood
// upright on the hood it was to sit on, 2026-12-18).
inline constexpr float kClipBlendIn = 0.12f;   // 8 swallowed short gestures on this build
inline constexpr float kClipBlendInMost = 0.3f;
// Into a clip of so many seconds: a gesture keeps its first moment, a dance is not snapped into (a hand went 40 cm in a
// thirtieth of a second at 0.12 s, 2026-12-22).
inline constexpr float ClipBlendFor(float seconds) {
  const float blend = seconds * 0.08f;
  return blend < kClipBlendIn ? kClipBlendIn : blend > kClipBlendInMost ? kClipBlendInMost : blend;
}
inline constexpr float kClipAtOnce = 0.0f;      // a moment posed, a correction, a pose held on a vehicle
// The clip player's first flag set (plugin/clip_player.h): bit 0 loops, bit 1 holds the last moment. A clip told with
// neither is over at once, whatever its rate (its task gone in under 0.15 s, 2026-12-18): a
// performance is told with one of them, never none.
inline constexpr uint64_t kClipLoops = 1, kClipHoldsLast = 2;
inline constexpr uint64_t ClipFlagsFor(bool loops) { return loops ? kClipLoops : kClipHoldsLast; }
// Bit 8: the body stands where the clip has it at its moment, reckoned from the place it was told at, not moved on by what
// each frame of the game brings. Without it a turn of 147 degrees on the way ended 21 cm off at frames three times as long
// and 47 cm and 18 degrees at eight times, a clip told from its middle began at the mark again (up to 1.3 m off), and
// gravity had it; with it the end was the same to 0.1 cm at any rate (2026-12-22).
inline constexpr uint64_t kClipPlaces = 0x100;
// What the game takes a body's middle to be over its feet for such a clip (metres), whatever this body's own is: told
// with a body's own 1.055 the feet were 5.5 cm up at the end.
inline constexpr float kClipMiddle = 1.0f;

struct GamePerformance {
  std::string path;                   // "Performances/Guns/Pistol/Inspect it, turning it over"
  std::string folder;                 // "Guns/Pistol"
  std::string title;                  // "Inspect it, turning it over"
  std::string dict;                   // the game's animation dictionary
  std::string clip;                   // the clip in it
  float seconds = 0;                  // how long it plays once at its own speed
  bool loops = false;                 // made to start over
  std::vector<std::string> weapons;   // the kinds of weapon it is made for; empty: any hands
  PerformanceWay way;                 // where it carries the body over the ground (data/performance_ways.txt); mostly nowhere
};
// The performance a clip of an actor's plays, by its label; null for none (a scene, a clip that is not in the list).
using PerformanceFor = std::function<const GamePerformance*(const Item& actor, const Clip& clip)>;

// Reads the list. Lines that are empty, begin with '#', lack a part, or have no length are left out, and so is a
// clip whose path the list already has.
// `root` begins their paths: the game's faces are such a list too (core/face_track.h).
std::vector<GamePerformance> ParsePerformances(std::string_view text, const char* root = kPerformanceRoot);

// The kind of weapon a weapon's path names ("Weapons/pistol/Hawk & Little/0x1B06D571" -> "pistol"); empty for none.
std::string WeaponKindOf(const std::string& weapon_path);
// Whether a performance is made for what an actor holds: `kind` as WeaponKindOf gives it, empty for empty hands. One
// made for no weapon suits any hands; "gun" suits every firearm (not a melee or thrown weapon).
bool PerformanceSuits(const GamePerformance& performance, const std::string& kind);
// The folder of the list with the performances for a kind of weapon ("Guns/Pistol"); empty for none.
std::string PerformanceFolderFor(const std::vector<GamePerformance>& list, const std::string& kind);

// Lower ranks come first in the weapon shortcut. Zero keeps a clip in the full library only.
int WeaponPick(const GamePerformance& one, const std::string& kind);
struct InspectionTime {
  bool other = false;
  double phase = 0;
};
InspectionTime InspectionTurn(double seconds, double first, double other);
bool RepeatPerformance(const GamePerformance& one, const Clip& clip, int fps);

// Where in its clip (0 to 1) a performance on the timeline is at the film's `frame` (at `fps`), with its speed,
// direction, start and freeze frame (core/performance.h ClipMoment): one that loops starts over past its end, one that
// does not stays on its last moment.
double PerformancePhase(const Clip& clip, double frame, int fps, float seconds, bool loops);
// Whether, at `frame`, the clip is past the end of a performance that does not loop: it holds its last moment.
bool PerformanceOver(const Clip& clip, double frame, int fps, float seconds, bool loops);

// What the game was told to play on an actor, and when.
struct PerformanceTell {
  std::string path;        // empty: nothing told
  int clip_start = -1;     // the film's clip (its start), -1 for one played by hand
  double phase = 0;        // where in the clip it was told to start
  float rate = 0;          // how fast the game plays it, of the world's time: 0 holds that moment
  double world_ms = 0;     // the world's time when it was told (core/world_time.h WorldClock)
  float place[3] = {};     // the mark it was told at, and its heading (radians)
  float heading = 0;
};

// The moment of the clip the game shows at `world_ms`, from what it was told: the game plays it by the world's time.
// Looked for by the film's time, a film that had left its world behind saw nothing wrong with its clips.
double TellPhaseAt(const PerformanceTell& told, double world_ms, float seconds, bool loops);

// Whether what the game plays must be told again for what the film wants now: another clip, played or held where
// the other was not, another speed, the mark moved or turned, or the moment the game shows `tolerance` seconds of
// the clip or more from the film's (the playhead moved, a clip that does not loop at its end, a reversed clip).
// `stood_ms`: how far the world went on in the frames it only stood in, which a video's next step is shorter by
// (core/exact_step.h StepOrder::stood). The clip did too, and is right again with that step: told anew for it, it began
// again in the middle of a picture, and once more after the step.
bool TellAgain(const PerformanceTell& told, const PerformanceTell& wanted, float seconds, bool loops, float tolerance, double stood_ms = 0);
inline constexpr float kPerformanceTolerance = 0.06f;   // seconds of the clip
inline constexpr float kPictureTolerance = 0.0009f;     // the same for a video's picture, the world standing for it

}  // namespace gta6d
