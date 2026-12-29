// The ground under a drawn drive, read where the game has it and looked at again where it had none.

#include <cmath>
#include <limits>
#include <set>
#include <vector>

#include "check.h"
#include "core/drive_ground.h"

using namespace gta6d;

namespace {

// A straight path along x, a place every metre, at height 0; the ground is a hill of `kHill` metres everywhere.
constexpr float kHill = 4.0f;
ProfileWant Path(int item, float from, int metres) {
  ProfileWant want;
  want.key = ProfileKey{item, 0, 77};
  for (int i = 0; i < metres; ++i) want.probes.push_back({from + static_cast<float>(i), 0.0f, 0.0f});
  return want;
}

// The game has its ground this far round the character, but over the water from `wet` to `dry`.
struct World {
  DriveGround::Around around{{0, 0, 0}};
  float has = 100, wet = 0, dry = 0;
  int casts = 0;
  bool loaded = true;
  bool Under(float x, float* y) {
    ++casts;
    *y = kHill;
    return std::fabs(x - around.front()[0]) <= has && !(x >= wet && x < dry);
  }
};

// One round: the next path is read to its end. True when anything was read; `found` when the tracks would be baked anew.
bool Round(DriveGround& ground, const std::vector<ProfileWant>& paths, World& world, uint64_t now, GroundProfile* profile, bool* found, bool again = true) {
  const std::unique_ptr<ProfileReader> reader = ground.Next(paths, world.around, now, again);
  *found = false;
  if (!reader) return false;
  ProfileReader::Cast cast;
  while (reader->NextCast(&cast)) {
    float y = 0;
    const bool hit = world.Under(cast.x, &y);
    reader->Took(hit, y);
  }
  *found = ground.Read(*reader, world.around, world.loaded, now, profile);
  return true;
}

int Known(const GroundProfile& profile) {
  int known = 0;
  for (const float height : profile.heights) known += std::isfinite(height) ? 1 : 0;
  return known;
}

// The film was opened several km from its drive. Fails if what was not found the first time is taken for no ground for good, or if a
// person who takes his time to get there has used up its looks.
void OpenedFarAway() {
  const std::vector<ProfileWant> paths = {Path(1, 5000, 60)};
  DriveGround ground;
  World world;
  GroundProfile profile;
  bool found = false;
  CHECK(Round(ground, paths, world, 1000, &profile, &found) && !found);
  const int casts = world.casts;
  for (uint64_t now = 2000; now < 600000; now += 1000) CHECK(!Round(ground, paths, world, now, &profile, &found));
  CHECK(world.casts == casts);   // far away it costs nothing
  world.around = {{4990, 0, 0}};
  CHECK(Round(ground, paths, world, 600000, &profile, &found) && found && Known(profile) == 60 && profile.heights[30] == kHill);
  for (uint64_t now = 601000; now < 700000; now += 1000) CHECK(!Round(ground, paths, world, now, &profile, &found));   // all is known
}

// A path that reaches on past what is loaded: what is missing is read as the camera comes along it, the rest is not read twice, and the
// one after it in the film does not wait for it.
void ReachesBeyond() {
  const std::vector<ProfileWant> paths = {Path(1, 0, 1000), Path(2, 5, 20)};
  DriveGround ground;
  World world;
  GroundProfile profile;
  bool found = false;
  CHECK(Round(ground, paths, world, 0, &profile, &found) && found && Known(profile) == 101);
  world.casts = 0;
  CHECK(Round(ground, paths, world, 16, &profile, &found) && found && Known(profile) == 20 && world.casts == 20);
  world.casts = 0;
  CHECK(!Round(ground, paths, world, 32, &profile, &found));   // not at once
  uint64_t now = 0;
  int rounds = 0;
  for (float x = 0; x <= 1000; x += 25) {
    world.around = {{x, 30, 0}};
    now += DriveGround::kAskAgainMs;
    rounds += Round(ground, paths, world, now, &profile, &found) && found ? 1 : 0;
  }
  CHECK(Known(profile) == 1000 && rounds > 5);
  CHECK(world.casts < 8000);
}

// Over water nothing is ever found: that is looked at a few times by somebody who is there, and no more. From farther away, or while
// the place still loads, a look that finds nothing says nothing.
void OverWater() {
  const std::vector<ProfileWant> paths = {Path(1, 0, 30)};
  DriveGround ground;
  World world;
  world.wet = 10;
  world.dry = 20;
  GroundProfile profile;
  bool found = false;
  uint64_t now = 0;
  const auto rounds = [&](int count) {
    int read = 0;
    for (int i = 0; i < count; ++i) {
      now += DriveGround::kAskAgainMs;
      read += Round(ground, paths, world, now, &profile, &found) ? 1 : 0;
    }
    return read;
  };
  world.around = {{-90, 0, 0}};
  world.has = 150;
  CHECK(rounds(20) == 20 && Known(profile) == 20);
  world.around = {{0, 0, 0}};
  world.loaded = false;
  CHECK(rounds(20) == 20);
  world.loaded = true;
  CHECK(rounds(20) == DriveGround::kLooks);
  world.dry = world.wet;
  CHECK(rounds(5) == 0);
}

// While a video is made nothing changes under its cars, but a path that was never read is.
void NotInAVideo() {
  const std::vector<ProfileWant> paths = {Path(1, 5000, 10)};
  DriveGround ground;
  World world;
  GroundProfile profile;
  bool found = false;
  CHECK(Round(ground, paths, world, 0, &profile, &found, false) && !found);
  world.around = {{5000, 0, 0}};
  CHECK(!Round(ground, paths, world, 60000, &profile, &found, false));
  CHECK(Round(ground, paths, world, 60000, &profile, &found, true) && found);
  // Another path under the same number is another one, and one the film has no more is forgotten.
  ground.Keep({});
  CHECK(ground.size() == 0 && ground.Next(paths, world.around, 60000, false) != nullptr);
}

// Read on, a place is looked for from over the ground that was found last before it, as it would have been the first time.
void LookedForFromTheLast() {
  const float none = std::numeric_limits<float>::quiet_NaN();
  ProfileReader reader(Path(1, 0, 5), {8.0f, none, 9.0f, none, none}, {1, 3, 4, 9});
  ProfileReader::Cast cast;
  CHECK(reader.looked().size() == 3 && reader.NextCast(&cast) && cast.x == 1 && cast.from_y == 8.0f + kProfileOver);
  reader.Took(false, 0);
  CHECK(reader.NextCast(&cast) && cast.x == 1 && cast.from_y == 8.0f + kProfileRetry);
  reader.Took(false, 0);
  CHECK(reader.NextCast(&cast) && cast.x == 3 && cast.from_y == 9.0f + kProfileOver);
  reader.Took(true, 12.0f);
  CHECK(!reader.Done() && reader.NextCast(&cast) && cast.x == 4 && cast.from_y == 12.0f + kProfileOver);
  reader.Took(true, 13.0f);
  CHECK(reader.Done() && !reader.NextCast(&cast));
  const GroundProfile profile = reader.Profile();
  CHECK(profile.heights == (std::vector<float>{8.0f, 8.5f, 9.0f, 12.0f, 13.0f}));   // one between two is their mean
  CHECK(std::isnan(reader.heights()[1]));                                           // and still looked for
}

}  // namespace

int main() {
  OpenedFarAway();
  ReachesBeyond();
  OverWater();
  NotInAVideo();
  LookedForFromTheLast();
  return test::Finish("drive_ground_tests");
}
