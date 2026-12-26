#pragma once

// Whom the person played during a recording. The game has two leads and lets the person go from the one to the other at
// any time: the one they leave goes on by themselves, the one they get was there before. So the ticks of the person's
// character belong to one or the other (PlayedBy), and what the recorder saw of the same one while they were not played
// goes with them (JoinedWay): each is one person from the recording's start to its end.

#include <vector>

#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/walk_plan.h"

namespace gta6d {

// From this second on the person played this one (a number of the recorder's), until the next.
struct PlayedSpell {
  double from = 0;
  int who = 0;
};
// Whom at that second: the first before it began, 0 when nothing is known.
int PlayedAt(const std::vector<PlayedSpell>& spells, double seconds);

// Of samples with a clock (`seconds`), those of the moments the person played `who`.
template <typename Sample>
std::vector<Sample> PlayedBy(const std::vector<Sample>& samples, const std::vector<PlayedSpell>& spells, int who) {
  std::vector<Sample> out;
  for (const Sample& sample : samples) {
    if (PlayedAt(spells, sample.seconds) == who) out.push_back(sample);
  }
  return out;
}

// The person's ticks as the others' are: in a seat at those moments that `rode` has (RecordedSeat::car is then the
// vehicle's key), else on foot. Both in the order of time, on one clock.
std::vector<OtherSample> PlayedWay(const std::vector<BodySample>& body, const std::vector<RecordedSeat>& rode);
// Somebody's ticks while they were played and while they were not, in the order of time. At a moment that both have it is
// the played one.
std::vector<OtherSample> JoinedWay(const std::vector<OtherSample>& played, const std::vector<OtherSample>& followed);

}  // namespace gta6d
