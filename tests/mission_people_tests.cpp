// The people of a mission and of a full street in the film of a recording (core/recorded_scene.h): who has a place in it when many
// were there for longer.

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/recorded_scene.h"

using namespace gta6d;

namespace {

constexpr char kStreet[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";

// Ticks from one second up to, not including, another, ten a second, going along x at `speed`.
std::vector<BodySample> Way(double from, double until, float x, float z, float speed = 0) {
  std::vector<BodySample> way;
  for (int i = 0; from + i / 10.0 < until - 1e-9; ++i) {
    BodySample sample;
    sample.seconds = from + i / 10.0;
    sample.place = {x + static_cast<float>(i) / 10.0f * speed, 2, z};
    way.push_back(sample);
  }
  return way;
}
void OnFoot(OtherTrack* track, double from, double until, float x, float z, float speed = 0) {
  for (const BodySample& sample : Way(from, until, x, z, speed)) {
    OtherSample one;
    one.body = sample;
    track->samples.push_back(one);
  }
}
OtherTrack Standing(int key, double from, double until, float x, float z, const std::string& kit = kStreet) {
  OtherTrack track;
  track.key = key;
  track.kit = kit;
  track.name = "Somebody " + std::to_string(key);
  OnFoot(&track, from, until, x, z);
  return track;
}
int From(const std::vector<KeptOther>& kept, int first, int last) {
  return static_cast<int>(std::count_if(kept.begin(), kept.end(), [&](const KeptOther& one) {
    return one.track->key >= first && one.track->key <= last;
  }));
}
// So many who stand 8 m from the person, who is at (100, 200), for all of it: 0 and on.
std::vector<OtherTrack> ACrowd(int many, double seconds) {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < many; ++i) {
    const float at = static_cast<float>(i) * 0.15f;
    tracks.push_back(Standing(i, 0, seconds, 100 + 8 * std::cos(at), 200 + 8 * std::sin(at)));
  }
  return tracks;
}

// Who comes into a recording for its last scene, or for one that is elsewhere, has a place in the film beside those who stood there for
// minutes. Fails with 16 places.
void WhoComesLateHasAPlace() {
  struct Scene {
    int many;
    double from, until;
    float x;
  };
  for (const Scene& scene : {Scene{2, 553, 600, 105}, Scene{4, 593.6, 600, 105}, Scene{5, 300, 313.4, 400}}) {
    std::vector<OtherTrack> tracks = ACrowd(kMostKeptPeople - scene.many, 600);
    for (int i = 0; i < scene.many; ++i) tracks.push_back(Standing(100 + i, scene.from, scene.until, scene.x, 200 + static_cast<float>(i)));
    KeptCount count;
    const std::vector<KeptOther> kept = KeptOthers(tracks, Way(0, 600, 100, 200), {}, {}, RoomBeside(0), &count);
    CHECK(From(kept, 100, 199) == scene.many && count.people == 40 && count.more_people == 0);
  }
}

// A film's first recording has all of its places, the second those of a further one, and both together are fewer than a film ever has.
// Fails when the number up to which a film counts as empty is less than what one recording brings.
void TheFirstRecordingHasAllItsPlaces() {
  const auto is = [](const KeptRoom& room, int vehicles, int people, int riders) {
    return room.vehicles == vehicles && room.people == people && room.riders == riders;
  };
  constexpr int kFirst = 20 + 40 + kMostKeptRiders, kSecond = 8 + 24 + kMostFurtherRiders;
  CHECK(is(RoomBeside(0), 20, 40, kMostKeptRiders) && RoomBeside(0).most == 160);
  CHECK(is(RoomBeside(14), 20, 40, kMostKeptRiders) && is(RoomBeside(15), 8, 24, kMostFurtherRiders));
  CHECK(is(RoomBeside(kFirst), 8, 24, kMostFurtherRiders) && RoomBeside(kFirst).most == 160 - kFirst);
  CHECK(is(RoomBeside(kFirst + kSecond), 0, 0, 0) && kFirst + kSecond < 160);
  CHECK(is(RoomBeside(109), 8, 24, kMostFurtherRiders) && is(RoomBeside(110), 0, 0, 0) && RoomBeside(110).most == 50);
}

}  // namespace

int main() {
  WhoComesLateHasAPlace();
  TheFirstRecordingHasAllItsPlaces();
  return ::test::Finish("mission_people_tests");
}
