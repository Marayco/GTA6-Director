#include <cmath>

#include "check.h"
#include "core/camera_track.h"
#include "core/camera_transfer.h"
#include "core/film_io.h"
#include "core/fly_camera.h"

using namespace gta6d;

namespace {

bool Near(float a, float b, float tolerance = 1e-4f) { return std::fabs(a - b) <= tolerance; }

CameraView Seen(float x, float y, float z, float yaw, float pitch, float roll, float fov) {
  CameraView view;
  view.position[0] = x;
  view.position[1] = y;
  view.position[2] = z;
  view.yaw = yaw;
  view.pitch = pitch;
  view.roll = roll;
  view.fov = fov;
  return view;
}

Item Camera() {
  Item camera;
  camera.id = 7;
  camera.kind = ItemKind::Camera;
  return camera;
}

void TestAViewIsAPoseAndALens() {
  FlyPose pose;
  pose.position[0] = 1;
  pose.position[1] = 2;
  pose.position[2] = 3;
  pose.yaw = 0.5f;
  pose.pitch = -0.25f;
  pose.roll = 0.125f;
  const CameraView view = ViewOf(pose, 42.0f);
  CHECK(view.position[0] == 1 && view.position[1] == 2 && view.position[2] == 3);
  CHECK(view.yaw == 0.5f && view.pitch == -0.25f && view.roll == 0.125f && view.fov == 42.0f);
  const FlyPose back = PoseOf(view);
  CHECK(back.position[0] == 1 && back.position[1] == 2 && back.position[2] == 3);
  CHECK(back.yaw == 0.5f && back.pitch == -0.25f && back.roll == 0.125f);
}

void TestTheKeysOfACameraAreItsPath() {
  Item camera = Camera();
  camera.keys = {30, 90, 240};
  camera.views = {Seen(0, 0, 0, 0.1f, 0, 0, 55), Seen(4, 1, 0, 0.3f, 0.1f, 0, 40), Seen(8, 1, -6, 0.6f, 0, 0.2f, 70)};
  const CameraPath path = PathOf(camera, 60);
  CHECK(path.size() == 3);
  CHECK(Near(path.keys()[0].time, 0.5f) && Near(path.keys()[1].time, 1.5f) && Near(path.keys()[2].time, 4.0f));
  FlyPose pose;
  float fov = 0;
  CHECK(path.Sample(1.5f, &pose, &fov));              // on the second key: exactly its view
  CHECK(Near(pose.position[0], 4) && Near(pose.position[1], 1) && Near(pose.yaw, 0.3f) && Near(pose.pitch, 0.1f) &&
        Near(fov, 40));
  CHECK(path.Sample(0.0f, &pose, &fov) && Near(pose.position[0], 0) && Near(fov, 55));    // before the first: held
  CHECK(path.Sample(60.0f, &pose, &fov) && Near(pose.position[0], 8) && Near(fov, 70));   // after the last: held
}

// The playhead on a key nobody touched. Fails if a key of an older film, wider than the game shows, counts as changed.
void TestAViewIsStillItsKeys() {
  Item camera = Camera();
  camera.keys = {0, 60, 120};
  camera.views = {Seen(1, 2, 3, 0.1f, 0, 0, 55), Seen(1, 2, 3, 0.1f, 0, 0, 150), Seen(1, 2, 3, 0.1f, 0, 0, 2)};
  const CameraPath path = PathOf(camera, 60);
  for (size_t i = 0; i < camera.keys.size(); ++i) {
    FlyPose pose;
    float fov = 0;
    CHECK(path.Sample(static_cast<float>(i), &pose, &fov) && StillTheKey(ViewOf(pose, fov), camera.views[i]));
    CHECK(!StillTheKey(ViewOf(pose, fov - 1.0f), camera.views[i]) && !StillTheKey(ViewOf(pose, fov + 1.0f), camera.views[i]));
    pose.yaw += 0.1f;
    CHECK(!StillTheKey(ViewOf(pose, fov), camera.views[i]));
  }
}

void TestAKeysEaseGoesIntoThePath() {
  Item camera = Camera();
  camera.keys = {0, 60, 120};
  camera.views = {Seen(0, 0, 0, 0, 0, 0, 55), Seen(4, 0, 0, 0, 0, 0, 40), Seen(8, 0, 0, 0, 0, 0, 70)};
  camera.views[1].ease = KeyEase::Hold;
  const CameraPath path = PathOf(camera, 60);
  CHECK(path.size() == 3 && path.keys()[0].ease == KeyEase::Smooth && path.keys()[1].ease == KeyEase::Hold);
  FlyPose pose;
  float fov = 0;
  CHECK(path.Sample(1.5f, &pose, &fov));              // held: halfway to the third key it is still the second's view
  CHECK(Near(pose.position[0], 4) && Near(fov, 40));
}

void TestACameraWithoutKeysHasNoPath() {
  const Item camera = Camera();
  CHECK(PathOf(camera, 60).size() == 0);
  Item actor = Camera();
  actor.kind = ItemKind::Actor;
  actor.keys = {0, 10};
  CHECK(PathOf(actor, 60).size() == 0);               // only a camera is looked through
}

void TestKeysWithoutViewsAreLeftOut() {
  Item camera = Camera();
  camera.keys = {0, 60, 120};
  camera.views = {Seen(1, 0, 0, 0, 0, 0, 55)};        // damaged: two views short
  CHECK(PathOf(camera, 60).size() == 1);
  CHECK(PathOf(camera, 0).size() == 1);               // and a frame rate of nothing does not divide
}

void TestRecordedPathSmoothingSoftensSpikesAndUnwrapsAngles() {
  Item camera = Camera();
  camera.phone_seed = 10;
  // 30 samples at 30 Hz (every 2 film frames) with a sharp yaw snap across +/-pi and a sharp position step.
  constexpr float kPi = 3.14159265f;
  for (int i = 0; i < 30; ++i) {
    PlayedView v;
    v.frame = i * 2.0;
    v.position[0] = i < 15 ? 0.0f : 2.0f;
    v.yaw = i < 15 ? (kPi - 0.1f) : (-kPi + 0.1f);  // 0.2 rad step across the wrap seam
    v.pitch = 0.0f;
    v.roll = i < 15 ? 0.0f : 0.4f;
    v.fov = 55.0f;
    camera.played.push_back(v);
  }
  const CameraPath raw = PathOf(camera, 60);
  camera.smooth = 0.5f;
  const CameraPath smoothed = PathOf(camera, 60);
  CHECK(raw.size() == 30 && smoothed.size() == 30);
  // Measure max frame-to-frame position jump: smoothing should cut it sharply.
  float raw_max = 0, smooth_max = 0;
  for (size_t i = 1; i < 30; ++i) {
    raw_max = std::max(raw_max, std::fabs(raw.keys()[i].pose.position[0] - raw.keys()[i - 1].pose.position[0]));
    smooth_max = std::max(smooth_max, std::fabs(smoothed.keys()[i].pose.position[0] - smoothed.keys()[i - 1].pose.position[0]));
    // Yaw must stay near +/-pi across the seam, never jumping through 0.
    CHECK(std::fabs(smoothed.keys()[i].pose.yaw) > 2.8f);
  }
  CHECK(raw_max > 1.9f && smooth_max < 0.4f);
  // Film JSON round-trip preserves smooth.
  Film film;
  film.shots.resize(1);
  film.shots[0].items.push_back(camera);
  Film back;
  std::string err;
  CHECK(FilmFromText(FilmToText(film), &back, &err));
  CHECK(back.shots.size() == 1 && back.shots[0].items.size() == 1);
  CHECK(Near(back.shots[0].items[0].smooth, 0.5f, 1e-4f));
}

}  // namespace

int main() {
  const auto cam = Seen(2, 3, -4, .5f, .1f, .2f, 55.f);
  const auto script = CameraScript({cam, cam}, 1920, 1080, 30, false);
  CHECK(script.find("w=1920,h=1080,fps=30") != std::string::npos);
  CHECK(script.find("ADBE Camera Zoom") != std::string::npos);
  CHECK(CameraScript({cam}, 1080, 1920, 24, true).find("w,h,fps = 1080,1920,24") != std::string::npos);
  CHECK(CameraScript({}, 1920, 1080, 30, false).empty());

  TestAViewIsAPoseAndALens();
  TestTheKeysOfACameraAreItsPath();
  TestAViewIsStillItsKeys();
  TestAKeysEaseGoesIntoThePath();
  TestACameraWithoutKeysHasNoPath();
  TestKeysWithoutViewsAreLeftOut();
  TestRecordedPathSmoothingSoftensSpikesAndUnwrapsAngles();
  return test::Finish("camera_track_tests");
}
