// Player views that cut from one camera to another.

#include <cmath>
#include <vector>

#include "check.h"
#include "core/camera_track.h"
#include "core/film.h"
#include "core/view_cuts.h"

using namespace gta6d;

namespace {

constexpr double kRate = 60.0;

PlayedView View(double frame, float x, float z) {
  PlayedView view;
  view.frame = frame;
  view.position[0] = x;
  view.position[1] = 3;
  view.position[2] = z;
  return view;
}

Item PlayerView(const std::vector<PlayedView>& views) {
  Item camera;
  camera.kind = ItemKind::Camera;
  camera.played = views;
  return camera;
}

// 60 frames beside one place, moving, then 60 at another; ticks that fall between the film's frames.
std::vector<PlayedView> TwoShots(float apart) {
  std::vector<PlayedView> views;
  for (int i = 0; i < 120; ++i) views.push_back(View(i + 0.4, (i < 60 ? 0.0f : apart) + static_cast<float>(i) * 0.02f, 0));
  return views;
}

void ACutIsNotFlownThrough() {
  for (const float apart : {3.0f, 700.0f}) {
    const std::vector<PlayedView> views = TwoShots(apart);
    const std::vector<bool> cuts = CutsInto(views, kRate);
    int count = 0;
    for (const bool cut : cuts) count += cut ? 1 : 0;
    CHECK(count == 1 && cuts[60]);
    for (const float smooth : {0.0f, 1.0f}) {
      Item camera = PlayerView(views);
      camera.smooth = smooth;
      const CameraPath path = PathOf(camera, 60);
      for (int k = 0; k < 480; ++k) {
        FlyPose pose;
        float fov = 0;
        CHECK(path.Sample(static_cast<float>(k) / 240.0f, &pose, &fov));
        const float x = pose.position[0];
        CHECK((x >= -0.01f && x <= 1.21f) || (x >= apart + 1.19f && x <= apart + 2.4f));
      }
    }
  }
}

void FastFlightAndAHitchAreNoCut() {
  std::vector<PlayedView> jet, hitch;
  for (int i = 0; i < 100; ++i) jet.push_back(View(i, static_cast<float>(i) * 2.0f, 0));   // 120 m/s
  for (int i = 0; i < 100; ++i) hitch.push_back(View(i < 50 ? i : i + 30, static_cast<float>(i < 50 ? i : i + 30) * 0.3f, 0));
  for (const auto* views : {&jet, &hitch}) {
    for (const bool cut : CutsInto(*views, kRate)) CHECK(!cut);
  }
  CHECK(CutsInto({}, kRate).empty());
  CHECK(!CutsInto({View(0, 0, 0)}, kRate)[0]);
}

void TheNextPlaceIsKnownAhead() {
  const CameraPath path = PathOf(PlayerView(TwoShots(700)), 60);
  float place[3] = {}, at = 0;
  CHECK(NextFarCut(path, 0, 5, 80, place, &at));
  CHECK(place[0] > 700 && std::fabs(at - 60.4f / 60.0f) < 1e-3f);
  CHECK(!NextFarCut(path, 0, 0.5f, 80, place, &at));       // not yet
  CHECK(!NextFarCut(path, 1.2f, 5, 80, place, &at));       // over
  CHECK(!NextFarCut(PathOf(PlayerView(TwoShots(20)), 60), 0, 5, 80, place, &at));   // near
  CHECK(!NextFarCut(CameraPath(), 0, 5, 80, place, &at));
}

// How often a cut is told while a video of 60 frames a second of film goes from `first` to `last` in steps of `each`.
int ToldFrom(const CameraPath& path, double first, double last, double each) {
  int told = 0;
  double shown = first;
  for (double frame = first + each; frame <= last + 1e-6; frame += each) {
    told += CutsTo(path, shown / kRate, frame / kRate, true) ? 1 : 0;
    shown = frame;
  }
  return told;
}

// Three cuts of a view recorded on 2026-12-28: 1.8 m with 85 degrees of turn, 24.6 m and 30.4 m.
void TheCutsOfARecordedViewAreToldOnce() {
  const std::vector<PlayedView> turned = {
      {5054.36, {-331.320f, 6.4677f, -1678.39f}, 2.5587f, -0.0400f, 0, 34.19f},
      {5056.18, {-331.331f, 6.4683f, -1678.39f}, 2.5582f, -0.0399f, 0, 34.19f},
      {5057.78, {-331.341f, 6.4690f, -1678.40f}, 2.5576f, -0.0399f, 0, 34.19f},
      {5059.32, {-331.352f, 6.4696f, -1678.40f}, 2.5571f, -0.0399f, 0, 34.19f},
      {5060.89, {-331.363f, 6.4702f, -1678.40f}, 2.5565f, -0.0399f, 0, 34.19f},
      {5063.40, {-333.102f, 6.7274f, -1677.95f}, 1.0689f, -0.0820f, 0, 34.19f},
      {5065.46, {-333.128f, 6.7253f, -1677.96f}, 1.0695f, -0.0826f, 0, 34.19f},
      {5067.40, {-333.158f, 6.7229f, -1677.98f}, 1.0701f, -0.0834f, 0, 34.19f},
      {5069.49, {-333.180f, 6.7211f, -1677.99f}, 1.0706f, -0.0841f, 0, 34.19f},
      {5071.42, {-333.210f, 6.7186f, -1678.01f}, 1.0713f, -0.0851f, 0, 34.19f}};
  const std::vector<PlayedView> out = {
      {14235.0, {-334.876f, 6.8381f, -1678.98f}, -2.3662f, -0.1544f, 0, 49.55f},
      {14236.9, {-334.833f, 6.8384f, -1678.97f}, -2.3765f, -0.1544f, 0, 49.55f},
      {14238.3, {-334.799f, 6.8386f, -1678.97f}, -2.3865f, -0.1544f, 0, 49.55f},
      {14239.7, {-334.762f, 6.8389f, -1678.96f}, -2.3976f, -0.1544f, 0, 49.55f},
      {14241.3, {-353.119f, 2.7982f, -1694.76f}, -2.8033f, 0.2348f, 0, 43},
      {14243.5, {-353.119f, 2.7982f, -1694.76f}, -2.8035f, 0.2351f, 0, 43},
      {14246.6, {-353.119f, 2.7982f, -1694.76f}, -2.8038f, 0.2352f, 0, 43}};
  const std::vector<PlayedView> back = {
      {14473.2, {-353.119f, 2.7982f, -1694.76f}, -2.8023f, 0.2365f, 0, 43},
      {14474.6, {-353.119f, 2.7982f, -1694.76f}, -2.8022f, 0.2366f, 0, 43},
      {14475.9, {-353.119f, 2.7982f, -1694.76f}, -2.8022f, 0.2367f, 0, 43},
      {14477.6, {-353.119f, 2.7982f, -1694.76f}, -2.8023f, 0.2370f, 0, 43},
      {14479.1, {-353.119f, 2.7982f, -1694.76f}, -2.8026f, 0.2372f, 0, 43},
      {14480.4, {-337.128f, 4.5530f, -1668.94f}, 1.0696f, -0.1002f, 0, 37.88f},
      {14482.3, {-337.143f, 4.5466f, -1668.95f}, 1.0694f, -0.0997f, 0, 37.88f},
      {14484.2, {-337.159f, 4.5399f, -1668.96f}, 1.0692f, -0.0994f, 0, 37.88f}};
  for (const auto* views : {&turned, &out, &back}) {
    const CameraPath path = PathOf(PlayerView(*views), 60);
    const double first = std::ceil(views->front().frame), last = std::floor(views->back().frame);
    CHECK(ToldFrom(path, first, last, 2) == 1);         // the pictures of a video of 30 a second
    CHECK(ToldFrom(path, first, last, 1) == 1);
    CHECK(ToldFrom(path, first, last, 2.0 / 8) == 1);   // ... each made of eight moments: once, in the first of the new view
    // It is told of the very view that is the new one, not of one before.
    for (double frame = first; frame + 0.25 <= last; frame += 0.25) {
      FlyPose was, now;
      float fov = 0;
      CHECK(path.Sample(static_cast<float>(frame / kRate), &was, &fov));
      CHECK(path.Sample(static_cast<float>((frame + 0.25) / kRate), &now, &fov));
      const float x = now.position[0] - was.position[0], z = now.position[2] - was.position[2];
      CHECK(CutsTo(path, frame / kRate, (frame + 0.25) / kRate, true) == (std::hypot(x, z) > 1.0f));
    }
  }
}

// 60 m/s at four times its speed: 8 m from one picture of 30 a second to the next, and no cut.
void AFastShotIsNoCut() {
  std::vector<PlayedView> views;
  for (int i = 0; i < 600; ++i) views.push_back(View(i, static_cast<float>(i), 0));
  const CameraPath path = PathOf(PlayerView(views), 60);
  CHECK(ToldFrom(path, 0, 592, 8) == 0);
}

// The playhead put somewhere else is a cut however near that is, and playing on from there is none.
void APlayheadThatIsMovedIsACut() {
  std::vector<PlayedView> views;
  for (int i = 0; i < 1500; ++i) views.push_back(View(i, static_cast<float>(i) * 0.02f, 0));
  const CameraPath path = PathOf(PlayerView(views), 60);
  CHECK(CutsTo(path, 1463 / kRate, 958 / kRate, false));
  int told = 0;
  for (int i = 0; i < 120; ++i) told += CutsTo(path, (958 + i * 0.5) / kRate, (958.5 + i * 0.5) / kRate, true) ? 1 : 0;
  CHECK(told == 0);
  CHECK(CutsTo(path, 958 / kRate, 958.4 / kRate, false));   // a drag of 8 mm: the game takes that back by itself
  CHECK(CutsTo(path, -1, 958 / kRate, true));               // the view was another camera's, or the person's own
}

}  // namespace

int main() {
  ACutIsNotFlownThrough();
  FastFlightAndAHitchAreNoCut();
  TheNextPlaceIsKnownAhead();
  TheCutsOfARecordedViewAreToldOnce();
  AFastShotIsNoCut();
  APlayheadThatIsMovedIsACut();
  return test::Finish("view_cuts_tests");
}
