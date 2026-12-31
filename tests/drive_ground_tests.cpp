// The ground under a drawn drive, read where the game has it and looked at again where it had none.

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <vector>

#include "check.h"
#include "core/drive_ground.h"
#include "core/pictures_taken.h"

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
  const std::unique_ptr<ProfileReader> reader = ground.Next(paths, world.around, now, again, world.loaded);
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
  CHECK(Round(ground, paths, world, 1000, &profile, &found) && Known(profile) == 0);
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
  CHECK(Round(ground, paths, world, 0, &profile, &found, false) && Known(profile) == 0);
  world.around = {{5000, 0, 0}};
  CHECK(!Round(ground, paths, world, 60000, &profile, &found, false));
  CHECK(Round(ground, paths, world, 60000, &profile, &found, true) && found);
  // Another path under the same number is another one, and one the film has no more is forgotten.
  ground.Keep({});
  CHECK(ground.size() == 0 && ground.Next(paths, world.around, 60000, false, true) != nullptr);
}

// A place of more than one level that comes in piece by piece, for paths along x.
struct Levels {
  struct Level {
    float height = 0, from = -1e6f, to = 1e6f;
  };
  std::vector<Level> levels;
  DriveGround::Around around{{0, 0, 0}};
  bool there = true;
  bool video = false;   // one is on its way
  float has = 1e6f;     // this far round the camera there is anything
  int casts = 0;
  bool Down(const ProfileReader::Cast& cast, float* y) {
    ++casts;
    if (std::fabs(cast.x - around.front()[0]) > has) return false;
    bool hit = false;
    for (const Level& level : levels) {
      if (cast.x < level.from || cast.x > level.to || level.height > cast.from_y || level.height < cast.from_y - cast.depth) continue;
      *y = hit ? std::max(*y, level.height) : level.height;
      hit = true;
    }
    return hit;
  }
  bool Round(DriveGround& ground, const std::vector<ProfileWant>& paths, uint64_t now, GroundProfile* profile, bool* changed) {
    ground.Away(paths, around);
    const std::unique_ptr<ProfileReader> reader = ground.Next(paths, around, now, true, there, video);
    *changed = false;
    if (!reader) return false;
    ProfileReader::Cast cast;
    while (reader->NextCast(&cast)) {
      float y = 0;
      const bool hit = Down(cast, &y);
      reader->Took(hit, y);
    }
    *changed = ground.Read(*reader, around, there, now, profile, video);
    return true;
  }
  // The pass for a video's sound: the camera goes along the path once, at 15 m/s.
  void GoAlong(DriveGround& ground, const std::vector<ProfileWant>& paths, float from, float to, uint64_t* now, GroundProfile* profile) {
    bool changed = false;
    for (float x = from; x <= to; x += 60) {
      around = {{x, 2, 0}};
      Round(ground, paths, *now += DriveGround::kAskAgainMs, profile, &changed);
    }
  }
  // The camera comes there and stays a while.
  void Stay(DriveGround& ground, const std::vector<ProfileWant>& paths, float x, float y, uint64_t* now, GroundProfile* profile) {
    around = {{x, y, 0}};
    bool changed = false;
    for (int i = 0; i < 4; ++i) Round(ground, paths, *now += DriveGround::kAskAgainMs, profile, &changed);
  }
};
bool AllAt(const GroundProfile& profile, float height) {
  return std::all_of(profile.heights.begin(), profile.heights.end(), [&](float one) { return one == height; });
}
bool At(const GroundProfile& profile, size_t from, size_t to, float height) {
  for (size_t i = from; i < to; ++i) {
    if (i >= profile.heights.size() || profile.heights[i] != height) return false;
  }
  return true;
}

// The road under a bridge is there before the bridge, the street before the garage under it. Fails if the first height found is kept:
// the car then went under the bridge, or on the street, for good.
void TheBridgeComesAfterTheRoad() {
  for (const bool garage : {false, true}) {
    const std::vector<ProfileWant> paths = {Path(1, 0, 60)};
    const Levels::Level first{garage ? 4.0f : -6.0f}, later{0.0f};
    DriveGround ground;
    Levels place;
    place.levels = {first};
    place.around = {{30, 2, 0}};
    place.there = false;
    GroundProfile profile;
    bool changed = false;
    CHECK(place.Round(ground, paths, 0, &profile, &changed) && changed && AllAt(profile, first.height));
    place.levels.push_back(later);
    uint64_t now = 0;
    const auto rounds = [&](int count) {
      int read = 0;
      for (int i = 0; i < count; ++i) {
        now += DriveGround::kAskAgainMs;
        read += place.Round(ground, paths, now, &profile, &changed) ? 1 : 0;
      }
      return read;
    };
    CHECK(rounds(10) == 0);                                      // it comes in yet
    place.there = true;
    place.around = {{30, 100, 0}};
    CHECK(rounds(10) == 0);                                      // and from up there it has no bodies
    place.around = {{30, 2, 0}};
    place.casts = 0;
    CHECK(rounds(1) == 1 && changed && AllAt(profile, 0.0f));
    CHECK(place.casts == 60 && rounds(10) == 0);                 // once
  }
}

// The same garage, and the camera comes to be in its middle: what was found before the places near it is the street as well. Fails if a
// place is looked at again from over one as wrong as itself, or if one found from over such a one is known for good at once.
void TheGarageFromItsMiddle() {
  for (const bool there : {false, true}) {
    const std::vector<ProfileWant> paths = {Path(1, 0, 160)};
    DriveGround ground;
    Levels place;
    place.levels = {{4.0f}};
    if (there) place.levels.push_back({0.0f, 30, 130});   // its floor has a body around the camera only
    place.around = {{80, 2, 0}};
    place.there = there;
    GroundProfile profile;
    bool changed = false;
    uint64_t now = 0;
    CHECK(place.Round(ground, paths, now, &profile, &changed) && changed && AllAt(profile, 4.0f));
    if (!there) place.levels.push_back({0.0f});
    place.there = true;
    place.Stay(ground, paths, 80, 2, &now, &profile);
    CHECK(At(profile, 41, 120, 0.0f) && profile.heights[20] == 4.0f);
    place.levels = {{4.0f}, {0.0f}};
    for (float x = 100; x <= 160; x += 20) place.Stay(ground, paths, x, 2, &now, &profile);
    CHECK(At(profile, 41, 160, 0.0f));
    for (float x = 60; x >= 0; x -= 20) place.Stay(ground, paths, x, 2, &now, &profile);
    CHECK(AllAt(profile, 0.0f));
  }
}

// A flyover that climbs between the two points of a path, over a street at their height, all there at the first look. The camera is
// in its middle. Fails if a place is looked at again from the path's own height though the ground goes on from it: that is the street.
void TheFlyoverStays() {
  for (const bool there : {false, true}) {
    const std::vector<ProfileWant> paths = {Path(1, 0, 160)};
    DriveGround ground;
    Levels place;
    place.levels = {{0.0f}};
    std::vector<float> deck(160, 0.0f);
    for (size_t i = 10; i < 150; ++i) {
      deck[i] = 6.0f * std::sin(3.14159265f * static_cast<float>(i - 10) / 140.0f);
      place.levels.push_back({deck[i], static_cast<float>(i) - 0.5f, static_cast<float>(i) + 0.5f});
    }
    place.around = {{80, 8, 0}};
    place.there = there;
    GroundProfile profile;
    bool changed = false;
    uint64_t now = 0;
    CHECK(place.Round(ground, paths, now, &profile, &changed) && changed);
    place.there = true;
    place.Stay(ground, paths, 80, 8, &now, &profile);
    for (size_t x = 0; x < 160; x += 20) place.Stay(ground, paths, static_cast<float>(x), deck[x] + 2, &now, &profile);
    for (size_t i = 0; i < 160; ++i) CHECK(profile.heights[i] == deck[i]);
  }
}

// A street, and from 40 m on a ramp down to -4 m, where 60 m along a garage begins under it. Its floor comes last.
float RampAt(size_t i) { return i <= 40 ? 0.0f : std::max(-4.0f, -0.2f * static_cast<float>(i - 40)); }
Levels StreetAndRamp() {
  Levels place;
  place.levels = {{0.0f, -1e6f, 40.4f}, {0.0f, 58.0f, 1e6f}};
  for (size_t i = 41; i < 60; ++i) place.levels.push_back({RampAt(i), static_cast<float>(i) - 0.5f, static_cast<float>(i) + 0.5f});
  return place;
}

// The camera was where the drive begins, and the street is known for good there; then it is in the garage. Fails if a place is looked
// at again from over what goes on far before it.
void FromTheStreetIntoTheGarage() {
  std::vector<ProfileWant> paths = {Path(1, 0, 160)};
  for (size_t i = 0; i < 160; ++i) paths[0].probes[i][2] = RampAt(i);
  Levels place = StreetAndRamp();
  DriveGround ground;
  GroundProfile profile;
  uint64_t now = 0;
  place.Stay(ground, paths, 0, 2, &now, &profile);
  CHECK(At(profile, 0, 41, 0.0f) && profile.heights[50] == paths[0].probes[50][2] && At(profile, 60, 160, 0.0f));
  place.levels.push_back({-4.0f, 59.5f});
  place.Stay(ground, paths, 120, -2, &now, &profile);
  CHECK(At(profile, 81, 160, -4.0f));
  for (float x = 20; x <= 100; x += 20) place.Stay(ground, paths, x, 0, &now, &profile);
  for (size_t i = 0; i < 160; ++i) CHECK(profile.heights[i] == RampAt(i));
}

// The same way with a point at each end alone: where the ramp ends, the street is no step up from the path's own height, but one from
// the ramp. Fails if the first is what counts: the street then goes on from the path, and stays.
void TheStreetIsAStepFromTheRamp() {
  std::vector<ProfileWant> paths = {Path(1, 0, 160)};
  for (size_t i = 0; i < 160; ++i) paths[0].probes[i][2] = -4.0f * static_cast<float>(i) / 159.0f;
  Levels place = StreetAndRamp();
  place.around = {{100, -2, 0}};
  place.there = false;
  DriveGround ground;
  GroundProfile profile;
  bool changed = false;
  uint64_t now = 0;
  CHECK(place.Round(ground, paths, now, &profile, &changed) && profile.heights[50] == RampAt(50) && At(profile, 60, 160, 0.0f));
  place.levels.push_back({-4.0f, 59.5f});
  place.there = true;
  place.Stay(ground, paths, 100, -2, &now, &profile);
  CHECK(At(profile, 65, 136, -4.0f));
}

// A hill high over the path, and the road on it comes after it. Fails if a place where the path's own height finds nothing is not
// looked at from over the ground it has: the car then drives with its wheels in the road.
void TheRoadComesAfterTheHill() {
  const std::vector<ProfileWant> paths = {Path(1, 0, 160)};
  DriveGround ground;
  Levels place;
  place.levels = {{0.0f, -1e6f, 19.5f}, {4.0f, 19.5f, 39.5f}, {8.0f, 39.5f, 1e6f}};
  place.around = {{100, 9, 0}};
  place.there = false;
  GroundProfile profile;
  bool changed = false;
  uint64_t now = 0;
  CHECK(place.Round(ground, paths, now, &profile, &changed) && At(profile, 20, 40, 4.0f) && At(profile, 40, 160, 8.0f));
  place.levels.push_back({8.25f, 39.5f, 1e6f});
  place.there = true;
  place.Stay(ground, paths, 100, 9, &now, &profile);
  CHECK(At(profile, 65, 136, 8.25f) && profile.heights[50] == 8.0f);
}

// A long way over a bridge, the camera along it: each place is looked at once more, however long it is there.
void EachPlaceOnceMore() {
  const std::vector<ProfileWant> paths = {Path(1, 0, 400)};
  DriveGround ground;
  Levels place;
  place.levels = {{-6.0f}};
  GroundProfile profile;
  bool changed = false;
  CHECK(place.Round(ground, paths, 0, &profile, &changed) && AllAt(profile, -6.0f));   // the first 40 m are sure: the place is there
  place.levels.push_back({0.0f});
  place.casts = 0;
  uint64_t now = 0;
  for (float x = 0; x <= 400; x += 20) {
    place.around = {{x, 2, 0}};
    for (int i = 0; i < 3; ++i) place.Round(ground, paths, now += DriveGround::kAskAgainMs, &profile, &changed);
  }
  CHECK(profile.heights[20] == -6.0f && profile.heights[60] == 0.0f && profile.heights[399] == 0.0f);
  CHECK(place.casts > 300 && place.casts <= 400);
}

// Ground that is a hair off is the same, and where nothing is met any more the first height stays: no baking anew for that, and no
// third look. Nor is one believed that ended after the camera had gone somewhere else.
void SureWithoutAChange() {
  const std::vector<ProfileWant> paths = {Path(1, 0, 60)};
  DriveGround ground;
  Levels place;
  place.levels = {{1.0f}};
  place.around = {{30, 2, 0}};
  place.there = false;
  GroundProfile profile;
  bool changed = false;
  CHECK(place.Round(ground, paths, 0, &profile, &changed) && changed);
  const std::unique_ptr<ProfileReader> reader = ground.Next(paths, place.around, 5000, true, true);
  CHECK(reader != nullptr);
  ProfileReader::Cast cast;
  while (reader && reader->NextCast(&cast)) reader->Took(true, -20.0f);
  CHECK(reader && !ground.Read(*reader, place.around, false, 5000, &profile));
  place.levels = {{1.03f, 0, 29}};
  place.there = true;
  CHECK(place.Round(ground, paths, 10000, &profile, &changed) && !changed && AllAt(profile, 1.0f));
  CHECK(!place.Round(ground, paths, 20000, &profile, &changed));
}

// A film put straight into the queue, its drive over a bridge far from the first view: the camera is there in the pass for the sound
// alone, and the place still comes in all that time. Fails if the road under the bridge, which is there first, is taken: it was
// looked at again only once the place was there, and the car went under the bridge for the whole video.
void TheBridgeComesInThePassForTheSound() {
  for (const bool comes : {true, false}) {
    const std::vector<ProfileWant> paths = {Path(1, 0, 500)};
    DriveGround ground;
    Levels place;
    place.levels = {{0.0f, -1e6f, 219.5f}, {0.0f, 319.5f, 1e6f}, {-6.0f}};
    place.has = 150;
    place.there = false;
    place.video = true;
    GroundProfile profile;
    uint64_t now = 0;
    place.GoAlong(ground, paths, 0, 180, &now, &profile);
    CHECK(At(profile, 0, 220, 0.0f) && At(profile, 320, 331, 0.0f));
    if (comes) place.levels.push_back({0.0f, 219.0f, 320.0f});
    place.GoAlong(ground, paths, 240, 480, &now, &profile);
    CHECK(At(profile, 0, 220, 0.0f) && At(profile, 320, 500, 0.0f));
    if (comes) CHECK(AllAt(profile, 0.0f));
    for (size_t i = 220; !comes && i < 320; ++i) CHECK(std::isnan(profile.heights[i]));   // the path's own height
    // Back at the first view, whose place is there. The bridge is out of reach, and the pictures begin.
    place.there = true;
    for (int i = 0; i < 3; ++i) place.GoAlong(ground, paths, 0, 0, &now, &profile);
    CHECK(Known(profile) == (comes ? 500 : 400) && ground.Next(paths, place.around, now += 60000, false, true, true) == nullptr);
    if (comes) continue;
    // There is no bridge there: somebody who stays sees that, and in the editor it is what there is until one comes, as ever.
    DriveGround other = ground;
    place.Stay(ground, paths, 270, 2, &now, &profile);
    CHECK(At(profile, 231, 310, -6.0f));
    place.there = place.video = false;
    place.Stay(other, paths, 270, 2, &now, &profile);
    CHECK(At(profile, 220, 320, -6.0f));
  }
}

// The road under the bridge was found before the video was begun: in the editor a moment after the film was opened, or from too far
// away with the place there. Fails if the pass for the sound, which goes over the bridge, does not look at it again: also where a bank
// leads down to the road, step by step, so that it goes on from the path. The bridge is higher in its middle than its ends are.
void KnownBeforeTheVideo() {
  for (const bool there : {false, true}) {
    for (const bool bank : {false, true}) {
      for (const bool comes : {true, false}) {
        const std::vector<ProfileWant> paths = {Path(1, 0, 300)};
        DriveGround ground;
        Levels place;
        place.levels = {{0.0f, -1e6f, 79.5f}, {0.0f, 179.5f, 1e6f}, {-6.0f}};
        for (int i = 0; bank && i < 5; ++i) {
          const float x = 80.0f + static_cast<float>(i);
          place.levels.push_back({-1.0f - static_cast<float>(i), x - 0.5f, x + 0.5f});
        }
        place.there = there;
        GroundProfile profile;
        bool changed = false;
        uint64_t now = 0;
        CHECK(place.Round(ground, paths, now, &profile, &changed) && At(profile, 85, 180, -6.0f));
        const std::vector<float> before = profile.heights;
        place.there = false;
        place.video = true;
        const auto deck = [](size_t i) {
          return i < 80 || i >= 180 ? 0.0f : 2.5f * std::sin(3.14159265f * static_cast<float>(i - 80) / 100.0f);
        };
        for (size_t i = 80; comes && i < 180; ++i) {
          const float x = static_cast<float>(i);
          place.levels.push_back({deck(i), x - 0.5f, x + 0.5f});
        }
        const auto on_it = [&](size_t from) {
          for (size_t i = from; i < 300; ++i) {
            if (profile.heights[i] != deck(i)) return false;
          }
          return true;
        };
        // From behind it first: the first place in reach has the road before it, which leads there, and is on the bridge all the same.
        place.GoAlong(ground, paths, 240, 240, &now, &profile);
        if (comes) CHECK(on_it(90) && profile.heights[89] == -6.0f);
        place.GoAlong(ground, paths, 0, 300, &now, &profile);
        if (comes) CHECK(At(profile, 0, 80, 0.0f) && on_it(82) && profile.heights[80] >= -1.0f && profile.heights[81] >= -2.0f);
        else CHECK(profile.heights == before);   // as the person has seen it
      }
    }
  }
}

// What a video takes though its place still comes in. Fails if a car is lifted out of a valley, off a hill, or if ground over the path
// is given up for what is under it.
void AVideoKeepsToTheGround() {
  const std::vector<ProfileWant> paths = {Path(1, 0, 200)};
  DriveGround ground;
  Levels place;
  // Down to -8 m, over a wall of 2 m to -10 m, and up again. Then a hill that begins with a wall.
  std::vector<float> valley(200, 0.0f);
  for (size_t i = 0; i < 200; ++i) {
    const float x = static_cast<float>(i);
    if (i >= 10 && i < 50) valley[i] = std::max(-8.0f, -0.5f * (x - 10));
    if (i >= 50 && i < 100) valley[i] = std::clamp(-10.0f + 0.5f * (x - 75), -10.0f, 0.0f);
    if (i >= 120) valley[i] = 4.0f;
    place.levels.push_back({valley[i], x - 0.5f, x + 0.4f});
  }
  place.there = false;
  place.video = true;
  GroundProfile profile;
  uint64_t now = 0;
  place.GoAlong(ground, paths, 0, 0, &now, &profile);
  CHECK(profile.heights == valley);
  place.levels.push_back({0.0f, 150, 160});   // a tunnel under the hill, at the path's height
  place.casts = 0;
  place.GoAlong(ground, paths, 60, 240, &now, &profile);
  CHECK(profile.heights == valley && place.casts > 0);
  // Nothing is met any more but a roof over the path: that is nothing that goes on from it.
  place.levels = {{4.0f}};
  place.GoAlong(ground, paths, 60, 60, &now, &profile);
  CHECK(profile.heights == valley);
}

// A street under a climbing flyover, or the floor of an underpass: ground that leads there from the path. Whether what comes over it later
// is what the vehicle drives on is told by its ends.
struct Climb {
  std::vector<ProfileWant> paths = {Path(1, 0, 400)};
  Climb() {
    for (size_t i = 0; i < 400; ++i) paths[0].probes[i][2] = std::clamp(0.0625f * (static_cast<float>(i) - 100.0f), 0.0f, 6.0f);
  }
  float DeckAt(size_t i) const { return paths[0].probes[i][2]; }
  void Comes(Levels& place) const {
    for (size_t i = 100; i < 400; ++i) {
      if (i == 200) continue;   // a joint: the street is met through it
      place.levels.push_back({DeckAt(i), static_cast<float>(i) - 0.5f, static_cast<float>(i) + 0.5f});
    }
  }
};

// The film was open when the street was there and its flyover was not. Fails if the flyover is not taken in the pass for the sound,
// from the ramp on or from the drive's end, past the joint in it: the street goes on from the path without a step, and is far under it
// farther on.
void TheFlyoverComesOverItsStreet() {
  for (const bool from_the_end : {false, true}) {
    const Climb climb;
    DriveGround ground;
    Levels place;
    place.levels = {{0.0f}};
    place.around = {{200, 60, 0}};
    place.there = false;
    GroundProfile profile;
    bool changed = false;
    uint64_t now = 0;
    CHECK(place.Round(ground, climb.paths, now, &profile, &changed) && AllAt(profile, 0.0f));
    place.video = true;
    climb.Comes(place);
    const auto on_it = [&](size_t from, size_t to) {
      for (size_t i = from; i < to; ++i) {
        if (i != 200 && profile.heights[i] != climb.DeckAt(i)) return false;
      }
      return true;
    };
    if (from_the_end) place.GoAlong(ground, climb.paths, 400, 400, &now, &profile);
    else place.GoAlong(ground, climb.paths, 100, 100, &now, &profile);
    CHECK(from_the_end ? on_it(250, 400) : on_it(125, 251));   // one look is enough
    CHECK(At(profile, 0, from_the_end ? 250 : 125, 0.0f));   // less than 1.5 m under it, or out of reach
  }
}

// A drive with its points on the street on both sides of an underpass, and the street that crosses over it, a carriageway for each way,
// has its body last. Fails if that is taken for a bridge on the way to a video: the car jumped up onto it, and stayed there in the
// editor too.
void TheUnderpassStays() {
  std::vector<float> floor(500, 0.0f);
  Levels first;
  for (size_t i = 0; i < 500; ++i) {
    const float x = static_cast<float>(i);
    if (i >= 280 && i < 335) floor[i] = std::max(-5.0f, -0.2f * (x - 280));
    if (i >= 335 && i < 360) floor[i] = -5.0f + 0.2f * (x - 335);
    first.levels.push_back({floor[i], x - 0.5f, x + 0.4f});
  }
  const std::vector<ProfileWant> paths = {Path(1, 0, 500)};
  const auto street_comes = [](Levels& place) {
    place.levels.push_back({0.0f, 310, 317});
    place.levels.push_back({0.0f, 323, 330});
  };
  GroundProfile profile;
  bool changed = false;
  // Known from the editor, and exported by hand: from high over it, or with the camera along the drive.
  for (const bool there : {false, true}) {
    for (const bool along : {false, true}) {
      Levels place = first;
      DriveGround ground;
      uint64_t now = 0;
      place.around = {{320, 60, 0}};
      place.there = there;
      CHECK(place.Round(ground, paths, now, &profile, &changed) && profile.heights == floor);
      street_comes(place);
      place.Stay(ground, paths, 320, 60, &now, &profile);
      place.there = false;
      place.video = true;
      if (along) place.GoAlong(ground, paths, 0, 480, &now, &profile);
      else place.Stay(ground, paths, 320, 60, &now, &profile);
      CHECK(profile.heights == floor);
    }
  }
  // Straight from the queue, the camera behind the car. Or it comes from the other side, where nothing is known yet of the way down: the
  // far ramp comes into reach together with the street.
  for (const bool behind : {true, false}) {
    Levels place = first;
    DriveGround ground;
    uint64_t now = 0;
    place.has = 150;
    place.there = false;
    place.video = true;
    if (behind) place.GoAlong(ground, paths, 0, 240, &now, &profile);
    else place.GoAlong(ground, paths, 455, 455, &now, &profile);
    CHECK(profile.heights[320] == -5.0f && std::isnan(profile.heights[300]) == !behind);
    street_comes(place);
    if (behind) place.GoAlong(ground, paths, 300, 480, &now, &profile);
    else for (float x = 395; x >= 95; x -= 60) place.GoAlong(ground, paths, x, x, &now, &profile);
    CHECK(profile.heights == floor);
  }
}

// Ground that has no bridge over it, first met while its place comes in on the way to a video. Fails if it is left out: a plain dip
// that the camera comes to in its middle, or a whole valley for one steep metre at its rim. The car then hung in the air over it.
void NotEveryDipIsUnderABridge() {
  for (const bool rim : {false, true}) {
    const std::vector<ProfileWant> paths = {Path(1, 0, 600)};
    std::vector<float> dip(600, 0.0f);
    Levels place;
    for (size_t i = 0; i < 600; ++i) {
      const float x = static_cast<float>(i);
      if (i >= 100 && i < 500) dip[i] = std::min(rim ? -2.0f : 0.0f, -8.0f * std::sin(3.14159265f * (x - 100) / 400));
      place.levels.push_back({dip[i], x - 0.5f, x + 0.4f});
    }
    place.has = 150;
    place.there = false;
    place.video = true;
    DriveGround ground;
    GroundProfile profile;
    uint64_t now = 0;
    place.GoAlong(ground, paths, rim ? 0.0f : 300.0f, 420, &now, &profile);
    for (size_t i = rim ? 0 : 150; i < 570; ++i) CHECK(profile.heights[i] == dip[i]);
  }
  // But the road under a bridge is one road: left out as far as it is under the path, also where it comes up to it in the end.
  const std::vector<ProfileWant> paths = {Path(1, 0, 140)};
  Levels place;
  place.levels = {{0.0f, -1e6f, 39.5f}};
  for (size_t i = 40; i < 140; ++i) {
    const float x = static_cast<float>(i);
    place.levels.push_back({std::clamp(0.25f * (x - 120), -6.0f, 0.0f), x - 0.5f, x + 0.4f});
  }
  place.there = false;
  place.video = true;
  DriveGround ground;
  GroundProfile profile;
  uint64_t now = 0;
  place.GoAlong(ground, paths, 0, 0, &now, &profile);
  CHECK(At(profile, 0, 40, 0.0f) && profile.heights[114] == -1.5f && At(profile, 120, 140, 0.0f));
  for (size_t i = 40; i < 114; ++i) CHECK(std::isnan(profile.heights[i]));
}

// A place that is there: a video takes what is found there at once, as the editor does, and the queue waits for nothing it did not wait
// for before. Fails if what is left out while the camera has just come counts as ground that is missing.
void AVideoWaitsNoLonger() {
  const std::vector<ProfileWant> paths = {Path(1, 60, 80)};
  for (const bool video : {false, true}) {
    DriveGround ground;
    Levels place;
    place.levels = {{-6.0f}};
    place.video = video;
    GroundProfile profile;
    bool changed = false;
    CHECK(place.Round(ground, paths, 100, &profile, &changed) && changed && AllAt(profile, -6.0f) && place.casts == 80);
    CHECK(!ground.ToCome(paths, place.around, 50) && !ground.ToCome(paths, place.around, 200));

    DriveGround landed;
    place.there = false;
    CHECK(place.Round(landed, paths, 100, &profile, &changed) && changed && Known(profile) == (video ? 0 : 80));
    CHECK(!landed.ToCome(paths, place.around, 50));            // too far away to tell
    CHECK(landed.ToCome(paths, {{100, 0, 0}}, 50));            // beside it a look does
    place.there = true;
    CHECK(place.Round(landed, paths, 100 + DriveGround::kAskAgainMs, &profile, &changed) == video && AllAt(profile, -6.0f));
  }
  // The road is beside the first view too, and the place comes in after a while. The same wait for it, whatever was looked at meanwhile.
  const std::vector<ProfileWant> near = {Path(2, 20, 100)};
  for (const uint64_t comes : {3000, 5000, 7000}) {
    uint64_t waited[2] = {};
    for (const bool video : {false, true}) {
      DriveGround ground;
      Levels place;
      place.levels = {{-6.0f}};
      place.video = video;
      GroundProfile profile;
      bool changed = false;
      uint64_t now = 100;
      for (; now < 60000 && ground.ToCome(near, place.around, 50); now += 100) {
        place.there = now >= comes;
        place.Round(ground, near, now, &profile, &changed);
      }
      waited[video] = now;
      CHECK(AllAt(profile, -6.0f));
    }
    CHECK(waited[1] <= waited[0] && waited[0] < 8000);
  }
}

// The ground has its body long after everything was read in. Fails if the looks that found nothing until then count for good: the car
// then goes through the hill whoever comes back to it.
void ComesLate() {
  const std::vector<ProfileWant> paths = {Path(1, 0, 30)};
  DriveGround ground;
  Levels place;
  GroundProfile profile;
  bool changed = false;
  uint64_t now = 0;
  const auto rounds = [&](int count) {
    int read = 0;
    for (int i = 0; i < count; ++i) read += place.Round(ground, paths, now += DriveGround::kAskAgainMs, &profile, &changed) ? 1 : 0;
    return read;
  };
  place.around = {{0, 100, 0}};
  CHECK(rounds(30) == 30);                    // from up there nothing counts
  place.around = {{0, 2, 0}};
  CHECK(rounds(30) == DriveGround::kLooks);   // now it does
  place.levels = {{2.0f}};
  CHECK(rounds(5) == 0);
  place.around = {{0, 2, 0}, {900, 2, 0}};
  CHECK(rounds(5) == 0);                      // one of the two is still there
  place.around = {{700, 2, 0}, {900, 2, 0}};
  CHECK(rounds(5) == 0);
  place.around = {{20, 2, 0}, {900, 2, 0}};
  CHECK(rounds(1) == 1 && changed && AllAt(profile, 2.0f));
}

// Many drives over water around the camera, and the last of the film's gets its ground. Fails if the first that is due is always
// taken: the first ones are due again long before it is the last one's turn.
void NoneWaitsForGood() {
  std::vector<ProfileWant> paths;
  for (int i = 0; i < 40; ++i) paths.push_back(Path(i + 1, 100, 20));
  paths.push_back(Path(99, -120, 20));
  DriveGround ground;
  Levels place;
  GroundProfile profile;
  bool changed = false;
  uint64_t now = 0;
  constexpr uint64_t kReads = 250;   // ms for one of them
  for (size_t i = 0; i < paths.size(); ++i) CHECK(place.Round(ground, paths, now += kReads, &profile, &changed));
  place.levels = {{0.0f, -200, 0}};
  int rounds = 0;
  for (bool found = false; !found && rounds < 1000; ++rounds) {
    place.Round(ground, paths, now += kReads, &profile, &changed);
    found = changed;
  }
  CHECK(rounds <= static_cast<int>(paths.size()) && Known(profile) == 20);
}

// A flight finds nothing under it, ever: its path is read all the same, and the page does not say for good that it is being read.
void AFlightIsReadToo() {
  std::vector<ProfileWant> paths = {Path(1, 0, 30)};
  paths[0].over = 30.0f;
  paths[0].retry = 0;
  for (auto& probe : paths[0].probes) probe[2] = 60.0f;
  DriveGround ground;
  Levels place;
  place.levels = {{0.0f}};
  GroundProfile profile;
  bool changed = false;
  CHECK(place.Round(ground, paths, 0, &profile, &changed) && changed && profile.heights.size() == 30 && Known(profile) == 0);
  for (uint64_t now = 4000; now < 80000; now += 4000) CHECK(!(place.Round(ground, paths, now, &profile, &changed) && changed));
}

// The render queue: one look at the ground by its scene, once that is there, and a few seconds for it at most.
void TheQueueWaitsForOneLook() {
  const std::vector<ProfileWant> paths = {Path(1, 0, 30)};
  constexpr uint64_t kLanded = 1000;
  DriveGround ground;
  Levels place;
  GroundProfile profile;
  bool changed = false;
  CHECK(ground.ToCome(paths, place.around, kLanded));          // not read yet
  place.there = false;
  CHECK(place.Round(ground, paths, 1100, &profile, &changed));
  CHECK(ground.ToCome(paths, place.around, kLanded));          // nothing was there yet
  CHECK(!ground.ToCome(paths, {{900, 0, 0}}, kLanded));        // too far away for a look
  place.there = true;
  CHECK(place.Round(ground, paths, 9000, &profile, &changed));
  CHECK(!ground.ToCome(paths, place.around, kLanded));         // it was looked at: there is none
  CHECK(ground.ToCome(paths, place.around, 9500));             // the camera has been somewhere else since
  place.levels = {{0.0f}};
  CHECK(place.Round(ground, paths, 14000, &profile, &changed) && changed);
  CHECK(!ground.ToCome(paths, place.around, 14500) && !ground.ToCome({}, place.around, kLanded));

  GroundWait wait;
  CHECK(!wait.Waits(100.0, false));
  CHECK(wait.Waits(107.0, true) && wait.Waits(107.0 + GroundWait::kMost - 0.1, true));
  CHECK(!wait.Waits(107.0 + GroundWait::kMost, true) && !wait.Waits(107.0 + GroundWait::kMost, false));
  CHECK(!wait.Waits(200.0, true));                             // once a scene, whatever comes and goes meanwhile
}

// A film opened a moment ago and exported at once: until the first picture the ground is looked at, along the whole drive in the pass
// for the sound. From there it holds still until the video and its layers are done, and from a still's first view until it is saved.
// Fails if a video's or a still's start is taken for its pictures (its cars went through the hills to the end), or the gap between a
// video and its layers for their end.
void HoldsStillForPictures() {
  const std::vector<ProfileWant> paths = {Path(1, 5000, 10)};
  DriveGround ground;
  World world;
  GroundProfile profile;
  bool found = false;
  uint64_t now = 0;
  PicturesNow pictures;
  const auto looks = [&] {
    now += DriveGround::kAskAgainMs;
    return Round(ground, paths, world, now, &profile, &found, !PicturesAreTaken(pictures));
  };
  CHECK(looks() && Known(profile) == 0 && !CarsStay(pictures));
  world.around = {{5000, 0, 0}};
  world.has = -1;   // the place comes in yet
  pictures.video = true;
  pictures.readies = true;   // nothing of it was played yet: one the game did not make is asked for again
  CHECK(looks() && !CarsStay(pictures));
  pictures.readies = false;
  CHECK(looks() && CarsStay(pictures));
  pictures.begun = true;
  CHECK(!looks() && CarsStay(pictures));
  pictures.video = false;   // it is made, and its layers begin in a moment
  CHECK(!looks() && CarsStay(pictures));
  pictures.video = true;
  CHECK(!looks());
  pictures = {};
  pictures.still = true;   // it waits for the place
  CHECK(looks() && CarsStay(pictures));
  pictures.begun = true;
  CHECK(!looks() && CarsStay(pictures));
  pictures = {};
  world.has = 100;
  CHECK(looks() && found && Known(profile) == 10 && !CarsStay(pictures));
  // One that is looked at again is told from one that never was: only the first is dropped when the pictures come.
  CHECK(ground.Known(paths[0].key) && !ground.Known(ProfileKey{2, 0, 77}));
}

// Read on, a place is looked for from over the ground that was found last before it, as it would have been the first time.
void LookedForFromTheLast() {
  const float none = std::numeric_limits<float>::quiet_NaN();
  ProfileReader reader(Path(1, 0, 5), {8.0f, none, 9.0f, none, none}, {1, 3, 4, 9}, {1, 0, 1});
  ProfileReader::Cast cast;
  CHECK(reader.looked().size() == 3 && reader.NextCast(&cast) && cast.x == 1 && cast.from_y == 8.0f + kProfileOver);
  reader.Took(false, 0);
  CHECK(reader.NextCast(&cast) && cast.x == 1 && cast.from_y == 8.0f + kProfileRetry);
  reader.Took(false, 0);
  CHECK(reader.NextCast(&cast) && cast.x == 3 && cast.from_y == 9.0f + kProfileOver);
  reader.Took(true, 12.0f);
  CHECK(!reader.Done() && reader.NextCast(&cast) && cast.x == 4 && cast.from_y == 12.0f + kProfileOver);
  reader.Took(true, 13.0f);
  CHECK(reader.joined() == (std::vector<uint8_t>{1, 0, 1, 0, 0}));                   // the 3 m up to the fourth are a step
  CHECK(reader.Done() && !reader.NextCast(&cast));
  const GroundProfile profile = reader.Profile();
  CHECK(profile.heights == (std::vector<float>{8.0f, 8.5f, 9.0f, 12.0f, 13.0f}));   // one between two is their mean
  CHECK(std::isnan(reader.heights()[1]));                                           // and still looked for
}

// One that has a height is looked for from over the ground next to it only when that goes on from the path, else from over its own if
// that does, else from the path's own height, and from over what it has at the very last.
void LookedForAgain() {
  const float none = std::numeric_limits<float>::quiet_NaN();
  ProfileReader reader(Path(1, 0, 9), {8.0f, 8.0f, 8.0f, 8.0f, 7.0f, 9.0f, none, none, 5.0f}, {1, 2, 4, 5, 8}, {1});
  ProfileReader::Cast cast;
  CHECK(reader.NextCast(&cast) && cast.x == 1 && cast.from_y == 8.0f + kProfileOver);
  reader.Took(true, 8.5f);
  CHECK(reader.NextCast(&cast) && cast.x == 2 && cast.from_y == 8.5f + kProfileOver);
  reader.Took(true, 8.25f);
  CHECK(reader.NextCast(&cast) && cast.x == 4 && cast.from_y == kProfileOver);
  reader.Took(false, 0);
  CHECK(reader.NextCast(&cast) && cast.x == 4 && cast.from_y == kProfileRetry);
  reader.Took(false, 0);
  CHECK(reader.NextCast(&cast) && cast.x == 4 && cast.from_y == 7.0f + kProfileOver && cast.depth == 7.0f + kProfileDepth);
  reader.Took(false, 0);
  CHECK(reader.NextCast(&cast) && cast.x == 5 && cast.from_y == kProfileOver);
  reader.Took(true, 1.0f);
  CHECK(reader.NextCast(&cast) && cast.x == 8 && cast.from_y == 1.0f + kProfileOver);   // a joint between them ends nothing
  reader.Took(true, -4.0f);
  CHECK(reader.Done() && reader.joined() == (std::vector<uint8_t>{1, 1, 1, 0, 0, 1, 0, 0, 0}));
  CHECK(reader.heights()[1] == 8.5f && reader.heights()[4] == 7.0f && reader.heights()[8] == -4.0f);

  ProfileReader own(Path(1, 0, 10), {3.0f, none, none, none, 6.0f, 4.0f, 9.0f, none, none, 2.0f}, {4, 6}, {1, 0, 0, 0, 1});
  CHECK(own.NextCast(&cast) && cast.x == 4 && cast.from_y == 6.0f + kProfileOver);      // from its own: the other is too far off
  own.Took(true, 6.5f);
  CHECK(own.NextCast(&cast) && cast.x == 6 && cast.from_y == kProfileOver);             // the one before it does not go on
}

}  // namespace

int main() {
  OpenedFarAway();
  ReachesBeyond();
  OverWater();
  NotInAVideo();
  LookedForFromTheLast();
  LookedForAgain();
  TheBridgeComesAfterTheRoad();
  TheGarageFromItsMiddle();
  TheFlyoverStays();
  FromTheStreetIntoTheGarage();
  TheStreetIsAStepFromTheRamp();
  TheRoadComesAfterTheHill();
  EachPlaceOnceMore();
  SureWithoutAChange();
  TheBridgeComesInThePassForTheSound();
  KnownBeforeTheVideo();
  AVideoKeepsToTheGround();
  TheFlyoverComesOverItsStreet();
  TheUnderpassStays();
  NotEveryDipIsUnderABridge();
  AVideoWaitsNoLonger();
  ComesLate();
  NoneWaitsForGood();
  AFlightIsReadToo();
  TheQueueWaitsForOneLook();
  HoldsStillForPictures();
  return test::Finish("drive_ground_tests");
}
