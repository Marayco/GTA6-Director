// The samples of a video's picture and the cuts of its camera (core/open_shutter.h): each picture is of one shot.

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "check.h"
#include "core/open_shutter.h"

using namespace gta6d;

namespace {

constexpr double kFps = 60.0;   // the film's

// Shots that stand still, each ten metres from the last: the first from the start, the others from `cuts` (seconds) on.
CameraPath Shots(const std::vector<double>& cuts) {
  CameraPath path;
  FlyPose pose;
  path.Set(0, pose, 40, KeyEase::Hold);
  for (const double cut : cuts) {
    pose.position[0] += 10;
    path.Set(static_cast<float>(cut), pose, 40, KeyEase::Hold);
  }
  return path;
}

int ShotAt(const CameraPath& path, double frame) {
  FlyPose pose;
  float fov = 0;
  CHECK(path.Sample(static_cast<float>(frame / kFps), &pose, &fov));
  return static_cast<int>(std::lround(pose.position[0] / 10));
}

struct Counted {
  int mixed = 0;   // pictures of two shots
  int back = 0;    // samples that are before the one before them
  int early = 0;   // pictures of another shot than their own moment's
};
// The pictures at `frames` of the film, the last only for how long the one before it is.
Counted Pictures(const CameraPath& path, const std::vector<double>& frames, int samples, float shutter) {
  Counted counted;
  double before = -1e9;
  for (size_t i = 0; i + 1 < frames.size(); ++i) {
    const double lasts = frames[i + 1] - frames[i];
    const double next = i == 0 && frames.size() > 2 && lasts > 0 ? (frames[2] - frames[1]) / lasts : 1.0;
    OpenShutter open(frames[i], lasts, samples, shutter, i == 0, next);
    open.KeepToTheShotOf(path, kFps);
    const int shot = ShotAt(path, open.Moment(0));
    bool mixed = false;
    for (int j = 0; j < samples; ++j) {
      const double at = open.Moment(j);
      mixed = mixed || ShotAt(path, at) != shot;
      if (at < before) ++counted.back;
      before = at;
    }
    if (mixed) ++counted.mixed;
    if (shot != ShotAt(path, frames[i] + 0.005)) ++counted.early;
  }
  return counted;
}

std::vector<double> Even(double first, double step, int count) {
  std::vector<double> frames;
  for (int i = 0; i < count; ++i) frames.push_back(first + i * step);
  return frames;
}

void EachPictureIsOfOneShot() {
  const std::vector<std::vector<double>> all = {
      {1.0}, {1.004}, {1.0 + 1 / 60.0}, {0.99}, {0.5, 0.5 + 1 / 30.0, 0.5 + 2 / 30.0}, {0.7, 0.71, 0.72}, {1.0, 1.0 + 1 / 120.0}};
  for (const std::vector<double>& cuts : all) {
    const CameraPath path = Shots(cuts);
    for (const float shutter : {0.25f, 0.5f, 1.0f}) {
      for (const int samples : {2, 8, 16}) {
        for (const double rate : {24.0, 25.0, 30.0, 60.0}) {   // of the video: 25 a second are 2.4 frames of the film, never quite
          const Counted counted = Pictures(path, Even(0, kFps / rate, 60), samples, shutter);
          CHECK(counted.mixed == 0 && counted.back == 0 && counted.early == 0);
        }
      }
    }
  }
}

// The time of a film is kept in seconds as short numbers: eight minutes in they are coarser.
void LateInALongFilmToo() {
  for (const double cut : {500.0, 500.004, 899.99}) {
    const CameraPath path = Shots({cut});
    for (const float shutter : {0.5f, 1.0f}) {
      const Counted counted = Pictures(path, Even(cut * kFps - 41, 2, 40), 8, shutter);
      CHECK(counted.mixed == 0 && counted.back == 0 && counted.early == 0);
    }
  }
}

// From slow to fast and back, so that no two pictures are as far apart. Open all the time, the shutter of one that lasts longer
// opens before the one before it has closed; no cut makes more of that.
void WithARamp() {
  std::vector<double> frames{0};
  for (int i = 0; i < 120; ++i) frames.push_back(frames.back() + 2.0 + 1.9 * std::sin(i * 0.2));
  const CameraPath path = Shots({0.3, 1.0, 1.5, 2.9, 3.3});
  for (const float shutter : {0.5f, 1.0f}) {
    const Counted counted = Pictures(path, frames, 8, shutter), uncut = Pictures(Shots({}), frames, 8, shutter);
    CHECK(counted.mixed == 0 && counted.back <= uncut.back && counted.early == 0);
  }
}

// The samples beside a cut are spread over all that is left of the open shutter, and not doubled at its edge.
void TheSamplesStaySpread() {
  const CameraPath path = Shots({1.0});
  OpenShutter after(60, 2, 8, 0.5f, false);
  after.KeepToTheShotOf(path, kFps);
  CHECK(after.Moment(0) > 60 && std::fabs(after.Moment(7) - after.Moment(0) - 0.5 * 7 / 8) < 1e-9);
  OpenShutter before(59.6, 2, 8, 0.5f, false);
  before.KeepToTheShotOf(path, kFps);
  CHECK(before.Moment(0) > 59.1 && before.Moment(7) < 60 - OpenShutter::kBesideACut);
  for (int j = 1; j < 8; ++j) CHECK(before.Moment(j) - before.Moment(j - 1) > 0.1);
}

// Where nothing cuts, every sample is where it was.
void WithoutACutNothingChanges() {
  CameraPath flown;
  FlyPose pose;
  flown.Set(0, pose, 40);
  pose.position[0] = 30;
  flown.Set(1, pose, 40);
  pose.position[0] = 50;
  flown.Set(2, pose, 40, KeyEase::Hold);
  flown.Set(3, pose, 40);   // held up to a key that sees the same
  for (const CameraPath& path : {flown, CameraPath(), Shots({10.0})}) {
    for (const float shutter : {0.0f, 0.5f, 1.0f}) {
      for (int i = 0; i < 100; ++i) {
        OpenShutter open(i * 2.0, 2, 8, shutter, i == 0, 1.5);
        open.KeepToTheShotOf(path, kFps);
        for (int j = 0; j < 8; ++j) {
          const double into_it = i == 0 ? FirstShutterOffset(j, 8, shutter, 1.5) : ShutterOffset(j, 8, shutter);
          CHECK(open.Moment(j) == i * 2.0 + into_it * 2);
        }
      }
    }
  }
}

}  // namespace

int main() {
  EachPictureIsOfOneShot();
  LateInALongFilmToo();
  WithARamp();
  TheSamplesStaySpread();
  WithoutACutNothingChanges();
  return test::Finish("open_shutter_tests");
}
