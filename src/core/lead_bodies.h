#pragma once

// The bodies of one of the two leads (core/leads.h) in a recording. The game takes a lead nobody plays away and makes them
// anew, in other clothes too: one after the other they are the lead, each with what it had on. A scene of the game has a
// second one beside the first for some seconds: somebody else, who is there while they were seen and no longer.

#include <limits>
#include <vector>

#include "core/recorded_scene.h"

namespace gta6d {

// One of them as the recorder saw it.
struct SeenBody {
  std::vector<OtherSample> up;   // while it was there to be seen: not dead, and not put away (core/leads.h LeadIsPutAway)
  bool died = false;
};
// What it is to the film. Seconds of the samples' clock.
struct LeadBody {
  bool goes_on = true;    // the lead themselves; else one beside them
  bool kept = false;      // one beside them who was there long enough to be seen
  double from = std::numeric_limits<double>::lowest();
  double until = -1;      // it is there no more from then on; below 0: nothing says so
  bool There(double second) const { return second >= from && (until < 0 || second < until); }
};
// Of all the bodies of a lead, each one's. The longest is the lead, and so is each that was not there together with one of
// those already: it ends where the next begins. `played`: the person played that lead, and these were beside them. One body alone
// is what it was seen to be.
std::vector<LeadBody> BodiesOfALead(const std::vector<SeenBody>& bodies, bool played);
// When the body `there` is there, on the clock of a recording that begins at the second `first` (OtherTrack::since, until).
void SetThere(const LeadBody& there, double first, OtherTrack* track);

// Of `company`, the people of a recording that another was made in place of, the bodies of a lead who is in that one too, as `person`
// or among `made`, and not as them: one lead would be there twice. Not one the person gave something to do since; nor a lead who
// is not in the new recording: they stay, as the street does.
std::vector<int> LeadsLeftOver(const Shot& shot, const std::vector<int>& company, int person, const std::vector<int>& made);

}  // namespace gta6d
