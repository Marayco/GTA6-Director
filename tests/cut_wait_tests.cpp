// What a video waits for at a cut before it takes the first picture of the new view (core/cut_wait.h).

#include "core/cut_wait.h"

#include <algorithm>
#include <cmath>

#include "check.h"
#include "core/camera_track.h"
#include "core/view_cuts.h"

using namespace gta6d;

namespace {

constexpr double kTick = 0.05;

InsideNow Room(int number, bool ready) {
  InsideNow one;
  one.number = number * 256 + 1;
  one.name = 1000 + static_cast<uint64_t>(number);
  one.ready = ready;
  return one;
}

// A video at one place: when it is known that the game has read all of it, kRoomCalm after the last of its reads, and when the
// inside there is ready, in seconds from the cut.
struct Place {
  double read = 0;      // 0: nothing is read there
  int number = 0;       // of the inside the camera is in; 0 for none
  double ready = 0;
  bool people = false;
};

struct Video {
  CutWait wait;
  int lights = 0, asked = 0;
  double waited = 0;   // of all cuts

  Video() { wait.Begin(false); }
  // One picture `metres` from the last. How long it waited for.
  double Cut(double metres, const Place& place) {
    wait.Cuts(metres);
    Tick(place, 0, false);   // the tick the view is told in: no picture is due yet
    return Picture(place, kTick);
  }
  double Picture(const Place& place, double from) {
    double now = from;
    while (Tick(place, now, true) && now < 1000) now += kTick;
    waited += now - from;
    return now - from;
  }
  bool Tick(const Place& place, double now, bool due) {
    const bool ready = now >= place.ready;
    const InsideNow room = place.number != 0 ? Room(place.number, ready) : InsideNow{};
    const double calm = place.read > 0 ? std::max(0.0, now - place.read + kRoomCalm) : 100 + now;
    return wait.Waits(room, place.number != 0 && !ready, calm, kTick, due, [&] { ++asked; return place.people; },
                      [&] { ++lights; return true; });
  }
};

bool About(double a, double b) { return std::fabs(a - b) < 3 * kTick; }

// Most cuts of a scene stay in one place. Neither they nor a fast flight cost a video anything, whatever the game reads there.
void ACutNearbyWaitsForNothing() {
  Video video;
  Place place;
  place.read = 500;
  CHECK(video.Cut(20, place) == 0 && video.Cut(54, place) == 0 && video.Cut(79, place) == 0);
  CHECK(video.asked == 1);   // of the last alone
  for (int k = 0; k < 300; ++k) CHECK(video.Picture(place, 0) == 0);   // a flight at 60 m/s: no cut
  CHECK(video.lights == 0 && !video.wait.owes() && !video.wait.lit());
}

// 3 km further a video waits until the place is loaded. The light it had meanwhile was that of bare ground: it begins anew, once.
void ACutFarOffWaitsUntilThePlaceIsLoaded() {
  Video video;
  Place place;
  place.read = 20;
  CHECK(About(video.Cut(3000, place), 20));
  CHECK(video.lights == 1 && video.wait.lit() && video.wait.in_vain() == 0 && !video.wait.owes());
  CHECK(video.Picture(place, 21) == 0 && video.lights == 1);   // the next picture of that shot
  // While it waits it says so: at once that it does, and that the place loads once that takes longer than for any.
  video.wait.Cuts(3000);
  CHECK(video.Tick(place, 0, true) && video.wait.owes() && video.wait.far_off() && !video.wait.loads());
  for (double now = 0; now < 4; now += kTick) CHECK(video.Tick(place, now, true));
  CHECK(video.wait.loads());
}

// One that was loaded already is known for it after the time its reads would have begun in, and has the light it was cut to with.
void OneThatIsThereCostsThreeSeconds() {
  Video video;
  CHECK(About(video.Cut(3000, Place{}), CutWait::kLands) && video.lights == 0 && !video.wait.lit());
  CHECK(About(video.Cut(CutWait::kFar, Place{}), CutWait::kLands) && video.lights == 0);
}

// A place the game goes on reading at for good costs a minute, and two such on end are the last.
void APlaceThatNeverComesIsWaitedForTwice() {
  Video video;
  Place never;
  never.read = 1e9;
  CHECK(About(video.Cut(3000, never), CutWait::kMostFar) && video.wait.in_vain() == 1);
  CHECK(About(video.Cut(3000, Place{}), CutWait::kLands) && video.wait.in_vain() == 0);   // one that comes: they count anew
  CHECK(About(video.Cut(3000, never), CutWait::kMostFar) && About(video.Cut(3000, never), CutWait::kMostFar));
  CHECK(video.wait.in_vain() == CutWait::kInVain);
  CHECK(video.Cut(3000, never) == 0 && video.Cut(3000, Place{}) == 0);
  // The next scenes of the queue's one video are other places: one try each, where the game reads on and on, and all of it again
  // once a place came. Another video begins anew.
  for (int scene = 0; scene < 3; ++scene) {
    video.wait.Begin(true);
    CHECK(About(video.Cut(3000, never), CutWait::kMostFar) && video.Cut(3000, never) == 0);
  }
  video.wait.Begin(true);
  CHECK(About(video.Cut(3000, Place{}), CutWait::kLands) && video.wait.in_vain() == 0);
  video.wait.Begin(false);
  CHECK(About(video.Cut(3000, never), CutWait::kMostFar) && About(video.Cut(3000, never), CutWait::kMostFar));
}

// The inside of a building and the street around it load at the same time, and are waited for in the same: the longer of both
// counts, not their sum, and the light begins anew once.
void AllOfItIsOneWait() {
  Place place;
  place.number = 5;
  place.read = 12;
  place.ready = 8;
  {
    Video video;
    CHECK(About(video.Cut(3000, place), 12) && video.lights == 1 && video.wait.lit());
  }
  place.ready = 30;
  {
    Video video;
    CHECK(About(video.Cut(3000, place), 30) && video.lights == 1);
    CHECK(video.wait.given_up() == 0 && !video.wait.without() && video.wait.in_vain() == 0);
  }
  {
    Video video;   // a room next door that is not ready: as ever
    CHECK(About(video.Cut(10, place), 30) && video.lights == 1);
  }
}

// People of the film stand 60 m from the last view and the game has no inside there: its piece of the map may be on its way. It
// is waited for as long as the place loads, and no longer: they stand in a street, and where nothing is read after the cut a
// second is all it costs.
void PeopleWithNoInsideYet() {
  Place place;
  place.read = 6;
  place.people = true;
  {
    Video video;
    CHECK(About(video.Cut(60, place), 6) && video.lights == 1 && video.asked == 1);
    CHECK(About(video.Cut(60, Place{0, 0, 0, true}), CutWait::kLandsNear) && video.lights == 1);
  }
  {
    // What was read before the cut was for the place the camera was in; what is read after it may be the inside's piece of the map.
    Video video;
    CHECK(About(video.Cut(60, Place{2.5, 0, 0, true}), CutWait::kLandsNear) && video.lights == 0);
    CHECK(About(video.Cut(60, Place{3.4, 0, 0, true}), 3.4) && video.wait.in_vain() == 0);
    CHECK(About(video.Cut(CutWait::kFar, Place{2.5, 0, 0, true}), CutWait::kLands));   // far off it is waited for its reads to begin
    CHECK(About(video.Cut(60, Place{1e9, 0, 0, true}), CutWait::kMostFar) && video.wait.in_vain() == 1);
    CHECK(About(video.Cut(60, Place{0, 0, 0, true}), CutWait::kLandsNear) && video.wait.in_vain() == 0);
  }
  {
    Video video;
    place.people = false;
    CHECK(video.Cut(60, place) == 0 && video.asked == 1 && video.lights == 0);
  }
  {
    Video video;
    place.people = true;
    CHECK(video.Cut(54, place) == 0 && video.asked == 0);   // the game has all of its insides there already
    place.number = 5;
    CHECK(video.Cut(60, place) == 0 && video.asked == 0);   // there is one, and it is ready
  }
  {
    // The inside comes with its piece of the map after 4 s, and is ready 5 s later: one wait until then.
    Video video;
    place.number = 0;
    video.wait.Cuts(60);
    double now = 0;
    for (; now < 100; now += kTick) {
      if (now >= 4) place.number = 5;
      place.ready = 9;
      if (!video.Tick(place, now, true)) break;
    }
    CHECK(About(now, 9) && video.lights == 1);
  }
}

// A film cuts from a street into the vaults of a bank 3 km off, at 386.0 s (recorded 2026-12-29). A video waits there once, for
// each picture made of one of the game's frames or of eight.
void AFilmsCutIsWaitedForOnce() {
  Item camera;
  camera.kind = ItemKind::Camera;
  camera.played = {{23156.41, {-345.3468f, 2.9418f, -1668.2473f}, 2.8717f, -0.4037f, 0.0791f, 15.36f},
                   {23157.90, {-345.3468f, 2.9418f, -1668.2473f}, 2.8716f, -0.4036f, 0.0790f, 15.36f},
                   {23159.78, {-970.8322f, -24, 1228.4047f}, 2.7053f, 0, 0, 100},
                   {23165.10, {-970.8322f, -24, 1228.4047f}, 2.7053f, 0, 0, 100}};
  const CameraPath path = PathOf(camera, 60);
  const auto view = [&](double at) {
    FlyPose pose;
    float fov = 0;
    CHECK(path.Sample(static_cast<float>(at), &pose, &fov));
    return pose;
  };
  for (const int samples : {1, 8}) {
    Video video;
    Place vaults;
    vaults.number = 5;
    vaults.ready = 7;
    vaults.read = 10;
    int waits = 0;
    double cut_at = -1;
    FlyPose was = view(385.95);
    for (int k = 1; k <= 8 * samples; ++k) {
      const double at = 385.95 + k / (60.0 * samples);
      const FlyPose is = view(at);
      const double metres = std::hypot(is.position[0] - was.position[0], is.position[1] - was.position[1], is.position[2] - was.position[2]);
      if (metres > 1000) {
        cut_at = at;
        video.wait.Cuts(metres);
      }
      const double waited = video.Picture(cut_at < 0 ? Place{} : vaults, cut_at < 0 || cut_at == at ? 0 : 1000);
      waits += waited > 0;
      was = is;
    }
    CHECK(waits == 1 && std::fabs(cut_at - 386) < 0.04 && About(video.waited, 10) && video.lights == 1);
  }
}

// A truck goes through a bank's front and the film shows the broken one: it is waited for with a cut to another corner of the
// hall in the same tick or without any, and the picture after it is not.
void PiecesOfTheMapThatAreShownAreWaitedFor() {
  Place place;
  place.read = 7;   // the last of it is read 4 s after
  for (const bool cut : {false, true}) {
    Video video;
    if (cut) video.wait.Cuts(12);
    video.wait.Switches();
    if (cut) video.wait.Cuts(12);   // whichever comes first
    video.Tick(place, 0, false);
    CHECK(About(video.Picture(place, kTick), 7) && video.lights == (cut ? 1 : 0));   // in the middle of a shot the light goes on
    CHECK(video.Picture(place, 8) == 0 && !video.wait.owes());
  }
  // Nothing had to be read: three seconds. A camera that drives, where the game reads on and on: ten, each time, and the next far
  // cut is waited for as ever.
  Video there;
  there.wait.Switches();
  CHECK(About(there.Picture(Place{}, 0), CutWait::kLands) && there.lights == 0);
  Video never;
  place.read = 1e6;
  for (int k = 0; k < 4; ++k) {
    never.wait.Switches();
    CHECK(About(never.Picture(place, 0), CutWait::kMostShown) && never.lights == 0);
  }
  CHECK(never.Cut(3000, place) > CutWait::kMostFar - 1);
}

// The game stands for minutes, as it does where it is not in front: it loaded nothing in that time.
void AGameThatStoodLoadedNothing() {
  Video video;
  video.wait.Cuts(3000);
  const auto none = [] { return false; };
  const auto light = [] { return true; };
  CHECK(video.wait.Waits({}, false, 500, 0.05, true, none, light));
  CHECK(video.wait.Waits({}, false, 500, 200, true, none, light));   // no more than a second of it counts
  CHECK(video.wait.Waits({}, false, 500, 200, true, none, light));
  CHECK(!video.wait.Waits({}, false, 500, 200, true, none, light));
}

}  // namespace

int main() {
  ACutNearbyWaitsForNothing();
  ACutFarOffWaitsUntilThePlaceIsLoaded();
  OneThatIsThereCostsThreeSeconds();
  APlaceThatNeverComesIsWaitedForTwice();
  AllOfItIsOneWait();
  PeopleWithNoInsideYet();
  AFilmsCutIsWaitedForOnce();
  AGameThatStoodLoadedNothing();
  PiecesOfTheMapThatAreShownAreWaitedFor();
  return test::Finish("cut_wait_tests");
}
