#pragma once

// A cue on a film vehicle's timeline. An Explode cue wrecks the
// vehicle at its frame: the game's own Destroy event, so the explosion plays as the game plays it. From
// that frame on the vehicle is a wreck; with the playhead back before the frame it is whole again, made
// afresh (no reverse of the explosion: the wreck goes and a new vehicle stands where it was).

#include <cstdint>
#include <vector>

namespace gta6d {

enum class VehicleCueKind { Explode };

struct VehicleCue {
  int frame = 0;
  VehicleCueKind kind = VehicleCueKind::Explode;
  bool operator==(const VehicleCue& other) const { return frame == other.frame && kind == other.kind; }
};

const char* VehicleCueName(VehicleCueKind kind);   // "explode": as a film saves it
bool VehicleCueFromName(const char* name, VehicleCueKind* out);

// In the order of their frames, none before frame 0, one of a kind at a frame (a second at the same
// frame is the same cue said twice).
void SettleVehicleCues(std::vector<VehicleCue>* cues);

// Whether the vehicle is a wreck at `frame`: an Explode cue at or before it.
bool WreckedAt(const std::vector<VehicleCue>& cues, double frame);

// How long the playhead has to rest on one side of a cue before a film that stands acts on it: not
// while it is dragged across the cue, where the vehicle would be wrecked and made again at every pixel.
inline constexpr int64_t kCueRestNs = 85'000'000;

// Whether the vehicle is to be a wreck now, given whether it was wished one. A film that plays (or a
// video being made, which steps it) wrecks it at the cue's frame and not before; one that stands wrecks
// it once the playhead rested past the cue (at once under a drag of the ruler) and makes it whole again
// only after the longer rest before it, never in the middle of a drag (kCueRewindRestNs). One that is
// `hidden` does not blow up; one that is a wreck already stays it.
bool WreckWanted(const std::vector<VehicleCue>& cues, double frame, bool playing, bool was_wrecked,
                 int64_t rested_ns, bool dragging = false, bool hidden = false);

// Whether that film plays: however fast its world goes, but not while that stands.
inline bool CuesPlay(bool film_runs, bool world_stands) { return film_runs && !world_stands; }

// How long the playhead rests before a film that stands takes a blast BACK (a wreck is a vehicle
// again, or a blast is at an earlier moment of itself). Either costs seconds: the wreck is taken
// away, the vehicle made again and blown up anew. So a row of steps backwards is one of them.
inline constexpr int64_t kCueRewindRestNs = 350'000'000;

// The frame of the first Explode cue in `cues`, or -1 when there is none.
int FirstExplodeFrame(const std::vector<VehicleCue>& cues);

// Seconds elapsed since the first Explode cue at `frame` (`fps` frames per second), or -1.0 when `frame`
// is before the first Explode cue (or there is none).
double ExplosionAgeSeconds(const std::vector<VehicleCue>& cues, double frame, int fps);

}  // namespace gta6d
