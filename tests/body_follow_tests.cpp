#include <vector>

#include "check.h"
#include "core/body_follow.h"

using namespace gta6d;

namespace {

using Places = std::vector<int>;

void TestTheNearestGetThePlaces() {
  CHECK((PlacesOfTheNearest({5, 1, 3}, {-1, -1, -1}, 2) == Places{-1, 0, 1}));
  CHECK((PlacesOfTheNearest({5, 1, 3}, {-1, -1, -1}, 5) == Places{2, 0, 1}));
  CHECK((PlacesOfTheNearest({5, -1, 3}, {-1, -1, -1}, 2) == Places{1, -1, 0}));   // one who cannot be followed
  CHECK((PlacesOfTheNearest({}, {}, 2) == Places{}));
  CHECK((PlacesOfTheNearest({1}, {-1}, 0) == Places{-1}));
}

void TestAPlaceIsKept() {
  // A little nearer is no reason to change; much nearer is.
  CHECK((PlacesOfTheNearest({10, 9}, {0, -1}, 1) == Places{0, -1}));
  CHECK((PlacesOfTheNearest({10, 5}, {0, -1}, 1) == Places{-1, 0}));
  // The farthest goes first.
  CHECK((PlacesOfTheNearest({20, 30, 4}, {1, 0, -1}, 2) == Places{1, -1, 0}));
  // One who went away leaves theirs to the next.
  CHECK((PlacesOfTheNearest({-1, 9, 30}, {0, 1, -1}, 2) == Places{-1, 1, 0}));
  // Two with the same place, and places that are none.
  CHECK((PlacesOfTheNearest({3, 4, 5}, {0, 0, 7}, 3) == Places{0, 1, 2}));
}

TrackWorth Worth(bool cast, bool free, size_t samples) { return {cast, free, samples}; }

void TestAShortTrackGoesForANewOne() {
  CHECK(TrackToGiveUp({}) == -1);
  CHECK(TrackToGiveUp({Worth(false, true, 90), Worth(false, true, 30), Worth(false, true, 60)}) == 1);
  // Not one who is followed now, and nobody of the cast.
  CHECK(TrackToGiveUp({Worth(false, true, 90), Worth(false, false, 30), Worth(true, true, 5)}) == 0);
  CHECK(TrackToGiveUp({Worth(false, false, 30), Worth(true, true, 5)}) == -1);
}

void TestAFilmKeepsTheCastAndTheLongest() {
  using Kept = std::vector<size_t>;
  CHECK((TracksToKeep({Worth(false, true, 9), Worth(false, true, 1), Worth(true, true, 2)}, 5) == Kept{0, 1, 2}));
  // One without a sample is no track.
  CHECK((TracksToKeep({Worth(false, true, 9), Worth(true, true, 0), Worth(false, true, 2)}, 5) == Kept{0, 2}));
  // In their order, whoever comes last: the lead the person changed to late in the take.
  CHECK((TracksToKeep({Worth(false, true, 9), Worth(false, true, 1), Worth(false, true, 5), Worth(true, true, 2)}, 2) == Kept{0, 3}));
  CHECK((TracksToKeep({Worth(true, true, 3), Worth(true, true, 9)}, 1) == Kept{1}));
  CHECK(TracksToKeep({Worth(true, true, 3)}, 0).empty());
}

}  // namespace

int main() {
  TestTheNearestGetThePlaces();
  TestAPlaceIsKept();
  TestAShortTrackGoesForANewOne();
  TestAFilmKeepsTheCastAndTheLongest();
  return test::Finish("body_follow_tests");
}
