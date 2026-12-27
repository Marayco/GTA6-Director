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

}  // namespace

int main() {
  ACutIsNotFlownThrough();
  FastFlightAndAHitchAreNoCut();
  TheNextPlaceIsKnownAhead();
  return test::Finish("view_cuts_tests");
}
