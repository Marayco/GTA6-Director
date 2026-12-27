#pragma once

// Climbs and vaults in a recording.
//
// Measured that day: the character climbing onto a car's roof is IS_PED_CLIMBING
// and IS_PED_VAULTING for the whole climb (about 1.8 s, feet 1.3 m higher at its end), never IS_PED_JUMPING; the game
// plays one of its traversal clips for it (gameplay@traversal@generic@climb_up / climb_over, an "enter" dictionary by
// how high and how fast). A ped the film walks does not climb: the game's go-to walks round what is in its way, and a
// jump at a car rose 0.43 m and fell back. What does play it: the actor fastened (ATTACH_ENTITY_TO_ENTITY) to a hidden
// stand-in, carried along the places the person went, playing the same clip where it is; the clip's own rise is not
// the game's to apply to a fastened ped, so the places give it.
//
// A recording notes, per tick, whether the person climbed (BodySample::climbing); which clip the character played is not
// to be read (IS_ENTITY_PLAYING_ANIM, any filter, saw none of these 825 through a climb), so a take's climb gets the
// clip for how high and how fast it went (PickClimbClip) and keeps it as a WalkClimb.

#include <string>
#include <string_view>
#include <vector>

#include "core/walk.h"
#include "core/walk_plan.h"

namespace gta6d {

// One of the game's climb or vault clips (src/core/climb_clips.inc, made by tools/gen_climb_clips.py): its dictionary
// after kClimbDictPrefix, the clip, its length.
struct ClimbClip {
  const char* dict = "";
  const char* clip = "";
  float seconds = 0;
};
inline constexpr char kClimbDictPrefix[] = "gameplay@traversal@generic@";
const std::vector<ClimbClip>& ClimbClips();
// The dictionary's whole name.
std::string ClimbDictName(const ClimbClip& clip);
// The clip of that (whole) dictionary name and clip name; -1 for none.
int FindClimbClip(std::string_view dict, std::string_view clip);

// A clip for a climb whose own was not seen: by how far the feet rose (metres), how fast the person came to it (metres a
// second, along the ground) and whether they went over and down again (a vault). -1 for none (no rise: nothing to
// play).
inline constexpr float kClimbLowest = 0.5f;     // metres: less is a step, the game's walk takes it
inline constexpr float kClimbHighFrom = 1.25f;  // metres: from here the high clips (1.5 m and up), below the 1 m one
inline constexpr float kClimbOverWithin = 0.4f; // metres: ending this near the height it began, it went over
int PickClimbClip(float rise, float speed, bool over);

// The climbs in a recording's samples: each run of samples with `climbing`, from its first sample's seconds until the
// first after it without (or the last sample), both from the samples' first (as KeysOfBody's keys); its clip the first
// one a sample of it saw, else PickClimbClip's. A climb already under way at the first sample is none, nor one no clip
// fits; nothing when they are no take.
std::vector<WalkClimb> ClimbsOfBody(const std::vector<BodySample>& samples);
// The climb `seconds` into a take is in (from it begins, up to its end); -1 for none.
int ClimbAt(const std::vector<WalkClimb>& climbs, double seconds);
// Whether the film was put elsewhere in a take since the last tick, from the second `was` of it to `now`: back, or farther on
// than a film that plays goes in a tick. The clip of a climb it plays through is told anew then.
bool ClimbPutElsewhere(double was, double now);
// A take cut to `from`..`to` seconds (core/trim.h): the climbs that begin inside it, their seconds from `from`, ending
// at `to` at the latest.
std::vector<WalkClimb> CutClimbs(const std::vector<WalkClimb>& climbs, double from, double to);

}  // namespace gta6d
