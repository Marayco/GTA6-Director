#pragma once

// Trimming the film to a stretch of it. After Effects' Trim Comp
// to Work Area: the shot keeps its frames `first` to `last`, and `first` becomes its frame 0. Everything on the film's
// clock goes with it: walks and takes, drives, the Player view, keys of cameras, lights and the look, the speed ramp,
// clips, rides, a gun's weapons, aims and shots, deaths and explosions. A person or a vehicle that moved before
// `first` stands at frame 0 where the film had it at `first`; a passer-by of a recording that is nowhere in the
// stretch left goes from the film. A camera's or a value's keys cut away on one side leave a key at the cut with what
// they made there, so the stretch kept looks as it did.

#include "core/film.h"
#include "core/performance_carry.h"
#include "core/walk_plan.h"

namespace gta6d {

// Whether the shot can be trimmed to frames `first` to `last`: 0 <= first < last < length, and not the whole shot.
bool CanTrimShot(const Shot& shot, int first, int last);
// Trims the shot to frames `first` to `last` (both kept) at `fps`. False, and nothing changes, when CanTrimShot is
// false. `plan_for`: the actors' plans in the shot as it is before (asked for each before anything changes), where the host
// has them: someone whom a performance or a vehicle has taken somewhere by `first` stands there.
bool TrimShot(Shot* shot, int first, int last, int fps, const GaitTable& gaits, const PlanFor& plan_for = {});

// Leaves of a take what it has from `from` to `to` seconds into it, `from` its second 0 then, with the jumps, the climbs, the
// parachute and the recorded movement of that time. Its place on the timeline and in the world are the caller's to say.
void CutWalk(Walk* walk, double from, double to);
// Leaves of an actor's performances what they have in the frames from `first` up to `end`, `first` their frame 0 then.
void TrimClips(std::vector<Clip>* clips, int first, int end, int fps);

// Keys of a value (a look channel, a light's brightness or reach, how much of an overlay shows): those in [first, end)
// moved to the trimmed clock; a side cut away leaves a key at the cut with what the curve made there.
void TrimValueKeys(std::vector<LookKey>* keys, int first, int end, bool optical = false);

}  // namespace gta6d
