#pragma once

// Which of the movements captured in a recording its film keeps. A movement file has kBodyMostTracks at the most, and on a
// long way through a busy street many more people are followed for a while. Who comes into the film is known once the
// recording is put into it: those have theirs before anybody else, or they would walk while the movement of people the film
// does not have is kept.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/body_file.h"
#include "core/recording.h"

namespace gta6d {

// Leaves `file` with `most` of its tracks when it has more: those of `film` first, in that order, then those that are `cast`
// (one a track), then the ones with the most samples. Gives the number each has from now on, -1 for one that is gone.
std::vector<int> KeepTracks(BodyFile* file, const std::vector<int>& film, const std::vector<uint8_t>& cast, size_t most = kBodyMostTracks);

// The same for a recording that is about to be put into `shot`: its person first, then the people the shot is going to have, in
// the order they are kept in (core/recorded_scene.h KeptOthers). The recording's numbers go with their tracks. `again`: the
// items it is put into (PeopleForTheFilm).
void KeepTheFilmsTracks(Recording* recording, BodyFile* file, const std::vector<uint8_t>& cast, const Shot& shot,
                        const std::vector<int>& again, size_t most = kBodyMostTracks);

// How the people of a recording that is in the film move there.
struct HowTheyMove {
  int people = 0;
  int as_recorded = 0;
  int only_sit = 0;    // in vehicles all along, without a movement
  int walk = 0;        // on foot and never followed
  int given_up = 0;    // on foot, and theirs was given up for somebody else's while the recording ran
  int no_room = 0;     // on foot, and theirs is not among those the film keeps
  int armed = 0;       // of the last three: those who aim or shoot
};
HowTheyMove HowTheyMoveIn(const Shot& shot, const Recording& recording, const Recorded& made);

}  // namespace gta6d
