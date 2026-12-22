#pragma once

// Who only stands: which of the game's own standing clips an actor shows, and which moment of it, by the film's time.
//
// Left to the game, someone who stands makes small moves when chance has it: a hand through the hair, a scratched arm,
// 55 to 80 cm of a hand's way for a second to four, every eight to ten seconds and at other moments in every play. The same
// film made into a video twice so showed other hands (2026-12-22: up to 59 cm apart, while who walked was within 0.05 cm).
// None of the game's switches stopped them. So the director plays the standing itself: the
// clips the game's own passers-by stand with (a loop, and two small moves on it that begin and end in the loop's pose), each
// at the moment the film's time gives. The same second of a film shows the same pose when it is played, scrubbed, held or
// exported, however the frames came.

#include <cstddef>
#include <string>
#include <vector>

namespace gta6d {

// A clip of the game: always called "idle", in a dictionary of its own.
struct StandingClip {
  const char* dict = nullptr;
  int thirtieths = 0;   // how long it is, in thirtieths of a second as the game made it
  double seconds() const { return thirtieths / 30.0; }
};
inline constexpr const char* kStandingClipName = "idle";

// A way to stand: the clips in the order they are shown, over and over. One clip twice in a row plays on.
struct StandingWay {
  std::vector<StandingClip> clips;
  double seconds() const;
};

// How an actor stands: by whether it is a man's body, the kind of weapon in its hand (core/game_performances.h WeaponKindOf;
// empty for none) and its number in the film, so that a crowd does not all stand the same way. Null for a weapon the game
// has no standing clip for (a blade, something to throw): that one stands as the game has it.
const StandingWay* StandingWayFor(bool male, const std::string& weapon_kind, int actor);

struct StandingMoment {
  const StandingClip* clip = nullptr;
  size_t part = 0;     // which of the way's clips
  double phase = 0;    // where in it, 0 to 1
};
// What it shows at the film's `seconds`. Two actors who stand the same way are at other moments of it.
StandingMoment StandingAt(const StandingWay& way, int actor, double seconds);

// How a standing that begins, or goes over into its next clip, comes in while the film plays (the clip player's blend in,
// core/game_performances.h kClipBlendIn); anywhere else it is there at once.
inline constexpr float kStandingBlend = 0.3f;
// Someone whose performance ended a step or a turn beside their mark is brought back onto it meanwhile: how much of the way
// is left, `seconds` of the film after it ended. All of it (1) as it does, none (0) once the pose is there, and before.
float StandingLeft(double seconds);

}  // namespace gta6d
