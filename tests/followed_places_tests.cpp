// Who of those a recording follows gives a place to one much nearer (core/followed_places.h).
#include "core/followed_places.h"

#include "check.h"

using namespace gta6d;

int main() {
  // The farthest goes, for one much nearer only.
  CHECK(PlaceGiven({{100, false}, {240, false}, {30, false}}, 60) == 1);
  CHECK(PlaceGiven({{100, false}, {240, false}, {30, false}}, 119) == 1);
  CHECK(PlaceGiven({{100, false}, {240, false}, {30, false}}, 121) == -1);
  // Close by, half as far is not much.
  CHECK(PlaceGiven({{30, false}}, 12) == -1);
  CHECK(PlaceGiven({{30, false}}, 9) == 0);
  // Who goes with the person keeps theirs, however far.
  CHECK(PlaceGiven({{100, false}, {240, true}}, 40) == 0);
  CHECK(PlaceGiven({{300, true}, {240, true}}, 1) == -1);
  CHECK(PlaceGiven({}, 1) == -1);
  // The one that went does not come back for the other at once.
  CHECK(PlaceGiven({{60, false}}, 240) == -1);
  return test::Finish("followed_places_tests");
}
