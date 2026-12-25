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

}  // namespace

int main() {
  TestTheNearestGetThePlaces();
  TestAPlaceIsKept();
  return test::Finish("body_follow_tests");
}
