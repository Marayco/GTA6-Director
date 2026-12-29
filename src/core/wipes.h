#pragma once

// When the game cleared the scene while a recording ran: everybody around was taken away in one go. It does so when a mission is tried
// again from a checkpoint, and at some cuts of its own scenes. Seen in a recording: 20 of the 21 people last seen within 0.26 s and
// a lead set 605 m back, to where they had been 69 s before. So the dead, whoever stood there and the leads' vehicles of the first try
// were in the second as well (core/recorded_scene.h, core/vehicle_there.h).

#include <vector>

#include "core/walk_plan.h"

namespace gta6d {

struct OtherTrack;

// So many people at the least, and half of those followed at the time, were last seen within so long. Three times it was seen: 20 of
// 21, 7 of 8, and 4.
inline constexpr int kLeastWiped = 4;
inline constexpr double kWipedWithin = 0.35;      // seconds
// The recording goes on for this long after it: at its end everybody is seen last.
inline constexpr double kGoesOnAfterIt = 0.5;     // seconds, in which somebody or something is seen still
// It is another try when a lead was set back so far in one step by then, to where they had been before; seen 0.9 and 1.1 m from there.
// A scene's own cut clears the street too, but takes them to a new place.
inline constexpr double kSetBackWithin = 0.5;     // seconds
inline constexpr float kSetBackAtLeast = 20.0f;   // metres
inline constexpr float kSetBackTo = 10.0f;        // metres
inline constexpr float kNoneSoFast = 150.0f;      // metres a second: more than that is no driving or flying

struct Wipe {
  double from = 0, until = 0;   // the recording's seconds of the first and the last of those last looks
  int ended = 0, of = 0;        // how many people, of how many followed then
  float back = -1;              // metres a lead was set back; below 0: they were not
  bool restart() const { return back >= 0; }
};

// Those of a recording of `seconds`, in their order: by its people (`tracks`), and the leads among them, and by where the person went
// (`way`, in any order).
std::vector<Wipe> WipesOf(const std::vector<OtherTrack>& tracks, const std::vector<BodySample>& way, double seconds);
// Up to which second whoever, or whatever, was last seen at `last` can have stayed where it was then: no longer than that when it was
// a wipe, and up to the next try when they were gone from sight before. Below 0: to the end.
double ClearedAt(const std::vector<Wipe>& wipes, double last);
// The same of one who died, in a recording of `seconds`: nor longer than the game had them, when it took them alone
// (OtherTrack::taken) and the recording went on for kGoesOnAfterIt after that.
double LayUntil(const OtherTrack& dead, const std::vector<Wipe>& wipes, double seconds);
// Since which second whoever was first seen at `first` can have been there: the try they are of, or 0.
double NewSince(const std::vector<Wipe>& wipes, double first);

}  // namespace gta6d
