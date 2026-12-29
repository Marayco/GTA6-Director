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

// The recorder asks with each tick, by the last three views: a cut is told in its tick, and nothing in a fast car, a jet or a chase
// camera that swings round, at 30 ticks a second as at 120.
void ACutIsKnownAtOnce() {
  const auto told = [](const std::vector<PlayedView>& views) {
    std::vector<size_t> at;
    for (size_t i = 0; i < views.size(); ++i) {
      const size_t from = i < 2 ? 0 : i - 2;
      if (CutsInto({views.begin() + static_cast<std::ptrdiff_t>(from), views.begin() + static_cast<std::ptrdiff_t>(i) + 1}, 1.0).back()) at.push_back(i);
    }
    return at;
  };
  for (const double tick : {1 / 30.0, 1 / 120.0}) {
    std::vector<PlayedView> car, cut;
    for (int i = 0; i < 90; ++i) {
      const float x = static_cast<float>(40 * i * tick);   // 144 km/h
      car.push_back(View(i * tick, x + 3 * std::cos(static_cast<float>(i * tick) * 3), 3 * std::sin(static_cast<float>(i * tick) * 3)));
      cut.push_back(View(i * tick, x * 0.05f + (i >= 45 ? 4.0f : 0.0f), 0));
    }
    // Its first view has none before it.
    CHECK(told(car).size() <= 1 && (told(car).empty() || told(car)[0] == 1));
    CHECK((told(cut) == std::vector<size_t>{45}));
  }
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


// Steps between two shots of recorded views that go less far than a cut did: the two moments before each and the two from it on.
// Of the 14 the first ten turn, by 17 to 177 degrees; then one that zooms with 9 degrees of turn; the last three turn by 10, 12
// and 14 within one scene.
const std::vector<std::vector<PlayedView>> kNearCuts = {
    {{5322.05, {-335.428f, 6.502f, -1679.189f}, 1.1676f, -0.0473f, 0.0000f, 34.19f},
     {5323.53, {-335.429f, 6.502f, -1679.189f}, 1.1676f, -0.0478f, 0.0001f, 34.19f},
     {5325.16, {-336.246f, 6.432f, -1678.833f}, 0.4362f, 0.0113f, 0.0000f, 34.19f},
     {5326.88, {-336.248f, 6.431f, -1678.833f}, 0.4363f, 0.0111f, 0.0001f, 34.19f}},
    {{6464.98, {-339.909f, 6.490f, -1676.054f}, -0.7390f, -0.0333f, -0.0001f, 34.19f},
     {6467.74, {-339.909f, 6.490f, -1676.055f}, -0.7390f, -0.0336f, -0.0001f, 34.19f},
     {6469.32, {-340.159f, 6.198f, -1675.765f}, 2.4223f, -0.0424f, 0.0000f, 34.19f},
     {6471.13, {-340.159f, 6.198f, -1675.766f}, 2.4223f, -0.0422f, 0.0000f, 34.19f}},
    {{8984.38, {-331.067f, 3.195f, -1668.528f}, -1.0040f, -0.0164f, -0.0013f, 34.19f},
     {8985.79, {-331.066f, 3.195f, -1668.528f}, -1.0038f, -0.0164f, -0.0013f, 34.19f},
     {8987.28, {-330.482f, 3.190f, -1668.709f}, -2.5429f, -0.0737f, 0.0000f, 27.63f},
     {8989.02, {-330.482f, 3.190f, -1668.709f}, -2.5427f, -0.0737f, 0.0000f, 27.63f}},
    {{9120.62, {-330.486f, 3.204f, -1668.737f}, -2.4628f, 0.0462f, 0.0001f, 27.63f},
     {9122.30, {-330.486f, 3.204f, -1668.737f}, -2.4611f, 0.0479f, 0.0000f, 27.63f},
     {9123.81, {-330.500f, 3.141f, -1669.205f}, 2.7527f, 0.0090f, 0.0000f, 34.19f},
     {9125.69, {-330.500f, 3.141f, -1669.205f}, 2.7527f, 0.0094f, 0.0000f, 34.19f}},
    {{9272.26, {-330.511f, 3.140f, -1669.225f}, 2.7630f, 0.0148f, 0.0061f, 34.19f},
     {9274.75, {-330.512f, 3.140f, -1669.225f}, 2.7636f, 0.0146f, 0.0062f, 34.19f},
     {9276.14, {-331.072f, 3.226f, -1668.514f}, -0.9902f, 0.0156f, 0.0000f, 27.63f},
     {9277.78, {-331.072f, 3.226f, -1668.514f}, -0.9901f, 0.0158f, 0.0001f, 27.63f}},
    {{9602.06, {-331.076f, 3.223f, -1668.502f}, -0.9902f, 0.0122f, 0.0005f, 27.63f},
     {9603.47, {-331.076f, 3.223f, -1668.502f}, -0.9902f, 0.0121f, 0.0005f, 27.63f},
     {9604.89, {-331.403f, 3.182f, -1669.142f}, -2.4215f, -0.0049f, 0.0000f, 27.63f},
     {9606.51, {-331.403f, 3.182f, -1669.142f}, -2.4215f, -0.0049f, 0.0000f, 27.63f}},
    {{9786.86, {-331.414f, 3.181f, -1669.152f}, -2.4213f, -0.0001f, 0.0000f, 27.63f},
     {9788.38, {-331.414f, 3.181f, -1669.152f}, -2.4213f, -0.0002f, 0.0000f, 27.63f},
     {9790.83, {-330.830f, 3.248f, -1668.452f}, -0.7972f, 0.0178f, 0.0000f, 27.63f},
     {9792.53, {-330.830f, 3.248f, -1668.451f}, -0.7972f, 0.0178f, 0.0000f, 27.63f}},
    {{1552.40, {-749.942f, 3.170f, -926.832f}, -1.8482f, 0.0170f, 0.0000f, 49.55f},
     {1554.01, {-749.903f, 3.171f, -926.818f}, -1.8482f, 0.0170f, 0.0000f, 49.55f},
     {1555.75, {-748.979f, 3.471f, -926.732f}, -1.8186f, -0.2800f, 0.0000f, 20.61f},
     {1557.68, {-748.935f, 3.440f, -926.715f}, -1.8183f, -0.2770f, 0.0000f, 20.73f}},
    {{29088.05, {-874.752f, 4.240f, -1445.746f}, 2.1496f, -0.0330f, -0.0002f, 53.59f},
     {29090.79, {-873.573f, 4.247f, -1446.821f}, 2.1496f, -0.0326f, 0.0002f, 53.62f},
     {29092.75, {-877.722f, 4.214f, -1444.333f}, -0.9920f, -0.0182f, 0.0004f, 53.88f},
     {29094.75, {-876.856f, 4.217f, -1445.125f}, -0.9920f, -0.0177f, 0.0004f, 53.88f}},
    {{29398.74, {-787.044f, 4.777f, -1553.664f}, 2.1904f, -0.0802f, 0.0001f, 53.22f},
     {29400.80, {-786.186f, 4.763f, -1554.405f}, 2.1897f, -0.0800f, 0.0003f, 53.25f},
     {29402.81, {-790.085f, 4.795f, -1551.782f}, -0.9576f, -0.0935f, 0.0003f, 49.22f},
     {29405.03, {-789.244f, 4.759f, -1552.644f}, -0.9871f, -0.0865f, 0.0002f, 49.22f}},
    {{855.82, {1950.679f, 3.969f, -169.712f}, 0.1619f, -0.0395f, -0.0209f, 34.62f},
     {857.82, {1950.679f, 3.976f, -169.712f}, 0.1621f, -0.0416f, -0.0209f, 34.62f},
     {859.82, {1950.691f, 3.966f, -169.010f}, 0.0000f, -0.0115f, 0.0000f, 49.55f},
     {861.96, {1950.697f, 3.977f, -169.003f}, 0.0000f, -0.0137f, 0.0000f, 49.55f}},
    {{26441.33, {-5267.444f, 3.205f, 3009.096f}, 2.3496f, -0.0586f, 0.0044f, 50.17f},
     {26442.78, {-5267.449f, 3.204f, 3009.093f}, 2.3516f, -0.0584f, 0.0037f, 50.17f},
     {26443.81, {-5267.000f, 3.709f, 3009.088f}, 2.2095f, -0.1706f, 0.0013f, 50.17f},
     {26445.09, {-5267.000f, 3.710f, 3009.087f}, 2.2121f, -0.1707f, 0.0029f, 50.17f}},
    {{27409.21, {-5267.959f, 3.656f, 3009.893f}, 2.1500f, -0.0488f, 0.0010f, 50.17f},
     {27410.29, {-5267.959f, 3.657f, 3009.896f}, 2.1489f, -0.0476f, -0.0007f, 50.17f},
     {27411.43, {-5267.888f, 3.289f, 3009.523f}, 2.3227f, 0.0631f, 0.0116f, 50.17f},
     {27412.76, {-5267.888f, 3.289f, 3009.523f}, 2.3228f, 0.0659f, 0.0127f, 50.17f}},
    {{27547.27, {-5268.145f, 3.271f, 3009.423f}, 2.4880f, 0.0593f, 0.0057f, 50.17f},
     {27548.40, {-5268.146f, 3.271f, 3009.423f}, 2.4874f, 0.0590f, 0.0057f, 50.17f},
     {27549.62, {-5268.240f, 3.589f, 3010.108f}, 2.2581f, -0.0274f, 0.0090f, 50.17f},
     {27551.03, {-5268.240f, 3.589f, 3010.108f}, 2.2562f, -0.0244f, 0.0100f, 50.17f}}};

// Both sides of the second of them, a quarter of a second each.
const std::vector<PlayedView> kFromSideToSide = {
    {6453.29, {-339.909f, 6.490f, -1676.053f}, -0.7403f, -0.0324f, -0.0001f, 34.19f},
    {6454.91, {-339.909f, 6.490f, -1676.053f}, -0.7400f, -0.0325f, -0.0001f, 34.19f},
    {6456.61, {-339.909f, 6.490f, -1676.053f}, -0.7398f, -0.0326f, -0.0001f, 34.19f},
    {6458.16, {-339.909f, 6.490f, -1676.053f}, -0.7395f, -0.0327f, -0.0001f, 34.19f},
    {6459.82, {-339.909f, 6.490f, -1676.053f}, -0.7393f, -0.0328f, -0.0001f, 34.19f},
    {6461.49, {-339.909f, 6.490f, -1676.054f}, -0.7392f, -0.0329f, -0.0001f, 34.19f},
    {6463.17, {-339.909f, 6.490f, -1676.054f}, -0.7391f, -0.0330f, -0.0001f, 34.19f},
    {6464.98, {-339.909f, 6.490f, -1676.054f}, -0.7390f, -0.0333f, -0.0001f, 34.19f},
    {6467.74, {-339.909f, 6.490f, -1676.055f}, -0.7390f, -0.0336f, -0.0001f, 34.19f},
    {6469.32, {-340.159f, 6.198f, -1675.765f}, 2.4223f, -0.0424f, 0.0000f, 34.19f},
    {6471.13, {-340.159f, 6.198f, -1675.766f}, 2.4223f, -0.0422f, 0.0000f, 34.19f},
    {6472.75, {-340.159f, 6.198f, -1675.766f}, 2.4223f, -0.0419f, 0.0000f, 34.19f},
    {6474.54, {-340.159f, 6.198f, -1675.766f}, 2.4223f, -0.0415f, 0.0000f, 34.19f},
    {6476.25, {-340.158f, 6.198f, -1675.766f}, 2.4223f, -0.0413f, 0.0000f, 34.19f},
    {6478.29, {-340.158f, 6.198f, -1675.767f}, 2.4223f, -0.0410f, 0.0000f, 34.19f},
    {6480.77, {-340.158f, 6.198f, -1675.767f}, 2.4222f, -0.0408f, 0.0000f, 34.19f},
    {6483.75, {-340.157f, 6.198f, -1675.767f}, 2.4222f, -0.0406f, 0.0000f, 34.19f},
    {6485.52, {-340.157f, 6.198f, -1675.767f}, 2.4222f, -0.0406f, 0.0000f, 34.19f}};

// The end of a fast turn of the person's own, 12 degrees in its last step.
const std::vector<PlayedView> kTurnEnds = {
    {394.03, {-2180.143f, 3.512f, -779.975f}, -0.2832f, 0.1092f, 0.0000f, 46.40f},
    {396.03, {-2182.065f, 3.516f, -780.590f}, -0.5162f, 0.1092f, 0.0000f, 46.40f},
    {398.07, {-2181.879f, 3.814f, -783.587f}, -0.7443f, 0.1091f, 0.0001f, 46.40f},
    {400.08, {-2182.051f, 3.928f, -784.785f}, -0.9542f, 0.1090f, 0.0001f, 46.40f},
    {402.08, {-2182.090f, 3.969f, -785.083f}, -0.9542f, 0.1090f, 0.0001f, 46.40f},
    {404.09, {-2182.100f, 4.026f, -785.163f}, -0.9565f, 0.0936f, -0.0015f, 46.40f}};

// Jolts within a shot, of a camera at rest twice and of one that drives: the lens is thrown open by a sixth in one step, with 4
// degrees of turn, and falls back while the view swings. Four moments before that step, and 0.6 s from it on.
const std::vector<std::vector<PlayedView>> kJolts = {
    {{6060.98, {-725.892f, 4.014f, -946.044f}, 1.5719f, -0.1782f, 0.0000f, 50.75f},
     {6062.37, {-725.903f, 4.013f, -946.050f}, 1.5719f, -0.1782f, 0.0000f, 50.75f},
     {6064.75, {-725.921f, 4.013f, -946.058f}, 1.5719f, -0.1782f, 0.0000f, 50.75f},
     {6066.18, {-725.931f, 4.013f, -946.063f}, 1.5719f, -0.1782f, 0.0000f, 50.75f},
     {6067.64, {-725.940f, 4.013f, -946.068f}, 1.5758f, -0.1144f, -0.0304f, 59.57f},
     {6069.09, {-725.949f, 4.012f, -946.072f}, 1.5843f, -0.0960f, -0.0512f, 59.45f},
     {6070.56, {-725.958f, 4.012f, -946.076f}, 1.5893f, -0.1033f, -0.0515f, 59.26f},
     {6072.28, {-725.967f, 4.012f, -946.081f}, 1.5886f, -0.1393f, -0.0252f, 58.95f},
     {6074.04, {-725.968f, 4.012f, -946.081f}, 1.5809f, -0.1836f, 0.0159f, 58.54f},
     {6076.05, {-725.967f, 4.012f, -946.081f}, 1.5679f, -0.2040f, 0.0459f, 57.33f},
     {6077.95, {-725.965f, 4.011f, -946.080f}, 1.5593f, -0.1822f, 0.0412f, 56.26f},
     {6080.60, {-725.958f, 4.011f, -946.076f}, 1.5593f, -0.1311f, -0.0017f, 54.95f},
     {6082.17, {-725.952f, 4.011f, -946.073f}, 1.5649f, -0.1192f, -0.0261f, 54.26f},
     {6083.68, {-725.944f, 4.011f, -946.069f}, 1.5717f, -0.1288f, -0.0361f, 53.66f},
     {6085.26, {-725.935f, 4.011f, -946.064f}, 1.5780f, -0.1532f, -0.0295f, 53.11f},
     {6086.79, {-725.924f, 4.012f, -946.058f}, 1.5814f, -0.1776f, -0.0113f, 52.64f},
     {6088.32, {-725.911f, 4.012f, -946.052f}, 1.5815f, -0.1913f, 0.0093f, 52.23f},
     {6089.80, {-725.898f, 4.012f, -946.044f}, 1.5787f, -0.1898f, 0.0229f, 51.90f},
     {6091.42, {-725.881f, 4.012f, -946.036f}, 1.5739f, -0.1755f, 0.0256f, 51.59f},
     {6092.88, {-725.865f, 4.012f, -946.027f}, 1.5697f, -0.1597f, 0.0177f, 51.36f},
     {6094.51, {-725.846f, 4.012f, -946.017f}, 1.5664f, -0.1487f, 0.0027f, 51.16f},
     {6097.13, {-725.813f, 4.013f, -946.000f}, 1.5663f, -0.1556f, -0.0163f, 50.93f},
     {6098.68, {-725.793f, 4.013f, -945.989f}, 1.5686f, -0.1688f, -0.0173f, 50.85f},
     {6100.13, {-725.774f, 4.014f, -945.979f}, 1.5714f, -0.1797f, -0.0115f, 50.80f},
     {6101.63, {-725.754f, 4.014f, -945.969f}, 1.5740f, -0.1849f, -0.0021f, 50.76f},
     {6103.13, {-725.733f, 4.014f, -945.958f}, 1.5683f, -0.1634f, 0.0006f, 52.52f},
     {6104.68, {-725.712f, 4.015f, -945.946f}, 1.5699f, -0.1593f, 0.0085f, 52.49f}},
    {{5037.49, {-1032.767f, 3.894f, -87.958f}, 0.3627f, -0.0894f, -0.0159f, 49.89f},
     {5038.95, {-1032.767f, 3.894f, -87.959f}, 0.3627f, -0.0894f, -0.0161f, 49.88f},
     {5040.28, {-1032.767f, 3.894f, -87.959f}, 0.3627f, -0.0894f, -0.0163f, 49.88f},
     {5041.65, {-1032.767f, 3.894f, -87.959f}, 0.3627f, -0.0894f, -0.0164f, 49.88f},
     {5043.08, {-1032.767f, 3.894f, -87.960f}, 0.3458f, -0.0251f, -0.0189f, 58.63f},
     {5044.46, {-1032.766f, 3.894f, -87.960f}, 0.3492f, -0.0065f, 0.0139f, 58.53f},
     {5046.03, {-1032.766f, 3.894f, -87.960f}, 0.3572f, -0.0133f, 0.0367f, 58.32f},
     {5047.59, {-1032.766f, 3.894f, -87.959f}, 0.3670f, -0.0457f, 0.0353f, 58.05f},
     {5049.32, {-1032.765f, 3.894f, -87.956f}, 0.3763f, -0.0909f, 0.0072f, 57.65f},
     {5052.16, {-1032.760f, 3.894f, -87.947f}, 0.3774f, -0.1122f, -0.0526f, 55.99f},
     {5053.87, {-1032.757f, 3.893f, -87.938f}, 0.3709f, -0.0845f, -0.0639f, 55.08f},
     {5055.46, {-1032.752f, 3.893f, -87.928f}, 0.3630f, -0.0518f, -0.0514f, 54.29f},
     {5057.03, {-1032.747f, 3.893f, -87.916f}, 0.3562f, -0.0321f, -0.0257f, 53.58f},
     {5058.66, {-1032.740f, 3.892f, -87.901f}, 0.3523f, -0.0349f, 0.0005f, 52.92f},
     {5060.22, {-1032.733f, 3.892f, -87.884f}, 0.3524f, -0.0558f, 0.0139f, 52.36f},
     {5061.77, {-1032.725f, 3.891f, -87.866f}, 0.3558f, -0.0818f, 0.0114f, 51.87f},
     {5063.34, {-1032.716f, 3.891f, -87.846f}, 0.3611f, -0.1001f, -0.0035f, 51.44f},
     {5064.89, {-1032.707f, 3.890f, -87.825f}, 0.3663f, -0.1029f, -0.0226f, 51.08f},
     {5066.31, {-1032.698f, 3.890f, -87.805f}, 0.3696f, -0.0930f, -0.0367f, 50.80f},
     {5067.79, {-1032.688f, 3.889f, -87.783f}, 0.3707f, -0.0769f, -0.0428f, 50.56f},
     {5069.29, {-1032.678f, 3.888f, -87.760f}, 0.3694f, -0.0633f, -0.0389f, 50.36f},
     {5070.83, {-1032.667f, 3.887f, -87.736f}, 0.3663f, -0.0589f, -0.0276f, 50.20f},
     {5072.28, {-1032.657f, 3.887f, -87.712f}, 0.3627f, -0.0646f, -0.0156f, 50.08f},
     {5074.04, {-1032.644f, 3.886f, -87.684f}, 0.3593f, -0.0791f, -0.0062f, 49.98f},
     {5075.53, {-1032.633f, 3.885f, -87.659f}, 0.3579f, -0.0905f, -0.0055f, 49.93f},
     {5077.02, {-1032.622f, 3.884f, -87.634f}, 0.3583f, -0.0960f, -0.0108f, 49.90f},
     {5078.65, {-1032.610f, 3.883f, -87.607f}, 0.3602f, -0.0938f, -0.0199f, 49.89f},
     {5080.14, {-1032.599f, 3.882f, -87.582f}, 0.3625f, -0.0870f, -0.0272f, 49.89f}},
    {{6508.38, {-3236.164f, 10.230f, 2941.132f}, 2.3732f, -0.1099f, -0.0755f, 43.02f},
     {6510.41, {-3235.605f, 10.274f, 2940.518f}, 2.3370f, -0.0992f, -0.0989f, 43.10f},
     {6512.37, {-3235.170f, 10.238f, 2939.902f}, 2.3061f, -0.1019f, -0.0828f, 43.17f},
     {6514.74, {-3234.741f, 10.214f, 2939.283f}, 2.2910f, -0.1051f, -0.0657f, 43.22f},
     {6517.79, {-3234.037f, 10.180f, 2938.262f}, 2.3050f, -0.0274f, 0.0047f, 50.12f},
     {6519.75, {-3233.607f, 10.162f, 2937.656f}, 2.3017f, -0.0418f, 0.0149f, 49.64f},
     {6521.76, {-3233.180f, 10.152f, 2937.053f}, 2.2948f, -0.0798f, -0.0098f, 49.11f},
     {6523.90, {-3232.687f, 10.147f, 2936.354f}, 2.2907f, -0.1168f, -0.0467f, 48.69f},
     {6526.04, {-3232.203f, 10.147f, 2935.652f}, 2.2984f, -0.1065f, -0.0494f, 47.90f},
     {6528.47, {-3231.708f, 10.166f, 2934.957f}, 2.3125f, -0.0605f, -0.0129f, 47.44f},
     {6531.27, {-3231.057f, 10.203f, 2934.068f}, 2.3240f, -0.0452f, 0.0430f, 47.30f},
     {6535.27, {-3230.107f, 10.274f, 2932.783f}, 2.3280f, -0.0977f, 0.0169f, 46.13f},
     {6537.78, {-3229.514f, 10.302f, 2931.987f}, 2.3282f, -0.0950f, -0.0265f, 45.25f},
     {6539.81, {-3229.060f, 10.326f, 2931.387f}, 2.3278f, -0.0682f, -0.0379f, 44.76f},
     {6542.10, {-3228.455f, 10.355f, 2930.582f}, 2.3272f, -0.0393f, -0.0201f, 44.31f},
     {6544.18, {-3227.999f, 10.374f, 2929.977f}, 2.3259f, -0.0346f, 0.0021f, 43.99f},
     {6546.20, {-3227.466f, 10.393f, 2929.264f}, 2.3243f, -0.0463f, 0.0083f, 43.75f},
     {6548.43, {-3227.008f, 10.411f, 2928.655f}, 2.3202f, -0.0657f, -0.0080f, 43.56f},
     {6551.38, {-3226.244f, 10.443f, 2927.632f}, 2.3202f, -0.0688f, -0.0413f, 43.41f},
     {6553.61, {-3225.785f, 10.458f, 2927.019f}, 2.3212f, -0.0599f, -0.0500f, 43.36f},
     {6555.68, {-3225.251f, 10.476f, 2926.302f}, 2.3212f, -0.0542f, -0.0410f, 43.35f}}};

// How far two views look apart and are zoomed apart, together.
float Between(const FlyPose& pose, float fov, const PlayedView& view) {
  const float across = std::cos(pose.yaw - view.yaw);
  const float along = std::sin(pose.pitch) * std::sin(view.pitch) + std::cos(pose.pitch) * std::cos(view.pitch) * across;
  return std::acos(std::fmin(1.0f, std::fmax(-1.0f, along))) + std::fabs(std::log(fov / view.fov));
}

int CountCuts(const std::vector<PlayedView>& views) {
  int count = 0;
  for (const bool cut : CutsInto(views, kRate)) count += cut ? 1 : 0;
  return count;
}

void ACutThatHardlyMovesIsOne() {
  for (const std::vector<PlayedView>& views : kNearCuts) {
    CHECK(CountCuts(views) == 1 && CutsInto(views, kRate)[2]);
    for (const float smooth : {0.0f, 0.5f}) {
      Item camera = PlayerView(views);
      camera.smooth = smooth;
      const CameraPath path = PathOf(camera, 60);
      // Up to the cut the old shot and from it on the new one, and nothing in between.
      for (double frame = views[0].frame; frame < views[3].frame; frame += 0.125) {
        if (std::fabs(frame - views[2].frame) < 0.01) continue;   // a float's seconds of a frame as late as these
        FlyPose pose;
        float fov = 0;
        CHECK(path.Sample(static_cast<float>(frame / kRate), &pose, &fov));
        const size_t side = frame < views[2].frame ? 0 : 2;
        CHECK(std::fmin(Between(pose, fov, views[side]), Between(pose, fov, views[side + 1])) < 0.03f);
      }
      const double first = std::ceil(views[1].frame) - 1, last = std::ceil(views[2].frame) + 1;
      for (const double each : {0.25, 1.0, 2.0}) CHECK(ToldFrom(path, first, last, each) == 1);
    }
  }
}

// 176 degrees of turn within 60 cm: the camera swung through the room for a picture, and with a smoothed view for half a second.
void AViewAtACutIsOfOneSide() {
  CHECK(CountCuts(kFromSideToSide) == 1);
  for (const float smooth : {0.0f, 0.5f}) {
    Item camera = PlayerView(kFromSideToSide);
    camera.smooth = smooth;
    const CameraPath path = PathOf(camera, 60);
    for (int frame = 6453; frame <= 6483; ++frame) {
      FlyPose pose;
      float fov = 0;
      CHECK(path.Sample(static_cast<float>(frame) / 60.0f, &pose, &fov));
      CHECK(Between(pose, fov, frame <= 6469 ? kFromSideToSide[8] : kFromSideToSide[9]) < 0.01f);
    }
  }
}

// A view that turns by `degrees` and has the lens `lens` in each step, a tick of the film's apart or `ticks` of them.
std::vector<PlayedView> Turning(const std::vector<float>& degrees, const std::vector<float>& lens = {}, const std::vector<int>& ticks = {}) {
  std::vector<PlayedView> views;
  float yaw = 0;
  double frame = 0;
  for (size_t i = 0; i < degrees.size(); ++i) {
    yaw += degrees[i] * 0.01745329f;
    if (i > 0) frame += ticks.empty() ? 1 : ticks[i];
    views.push_back(View(frame, 0, 0));
    views.back().yaw = std::remainder(yaw, 6.2831853f);   // from 180 to -180 on the way round
    if (!lens.empty()) views.back().fov = lens[i];
  }
  return views;
}

void AFastTurnOrZoomIsNoCut() {
  CHECK(CountCuts(kTurnEnds) == 0);
  CHECK(CountCuts(Turning({0, 0, 8, 25, 8, 0, 0})) == 0);
  CHECK(CountCuts(Turning({0, 0, 45, 45, 45, 45, 0, 0})) == 0);                  // round in four ticks ...
  CHECK(CountCuts(Turning({0, 0, 20, 35, 35, 35, 35, 20, 0, 0})) == 0);          // ... and in six
  CHECK(CountCuts(Turning({0, 5, 5, 5, 5, 5}, {}, {1, 1, 1, 1, 1, 1})) == 0);
  CHECK(CountCuts(Turning({0, 5, 5, 20, 5, 5}, {}, {1, 1, 1, 4, 1, 1})) == 0);   // a tick of the game's as long as four
  CHECK(CountCuts(Turning({170, 3, 3, 3, 3, 3, 3})) == 0);                       // over the heading that is counted anew
  CHECK(CountCuts(Turning({0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, {50, 50, 48.6f, 47.3f, 46, 44.7f, 43.5f, 42.3f, 41.1f, 40, 40})) == 0);
  CHECK(CountCuts(Turning({0, 0, 0, 0, 0}, {50.75f, 50.75f, 54.6f, 54.6f, 54.6f})) == 0);   // what aiming takes in one tick
  CHECK(CountCuts(Turning({0, 0, 0, 0, 0}, {50.8f, 50.8f, 44.3f, 44.3f, 44.3f})) == 0);     // ... and in one of 100 ms
  CHECK(CountCuts(Turning({0, 0, 90, 0, 0})) == 1);
  CHECK(CountCuts(Turning({0, 0, 8, 0, 0}, {50, 50, 25, 25, 25})) == 1);
  CHECK(CountCuts(Turning({0, 0, 8, 0, 0})) == 0);
  // Straight down a heading says nothing.
  std::vector<PlayedView> down = Turning({0, 0, 90, 0, 0});
  for (PlayedView& view : down) view.pitch = -1.56f;
  CHECK(CountCuts(down) == 0);
  // A car at 60 m/s that is turned with.
  std::vector<PlayedView> car = Turning({0, 1, 2, 3, 4, 5, 6, 6, 6, 5, 4, 3, 2, 1, 0});
  for (size_t i = 0; i < car.size(); ++i) car[i].position[0] = static_cast<float>(i);
  CHECK(CountCuts(car) == 0);
}

// The view goes on through a jolt: nothing is held before it, and smoothed it is taken out.
void AJoltIsNoCut() {
  for (const std::vector<PlayedView>& views : kJolts) {
    for (size_t each = 1; each <= 3; ++each) {   // recorded at a third of the rate too
      for (size_t first = 0; first < each; ++first) {
        std::vector<PlayedView> seen;
        for (size_t i = first; i < views.size(); i += each) seen.push_back(views[i]);
        CHECK(CountCuts(seen) == 0);
      }
    }
    Item camera = PlayerView(views);
    CHECK(ToldFrom(PathOf(camera, 60), std::ceil(views.front().frame), std::floor(views.back().frame), 1) == 0);
    camera.smooth = 0.5f;
    const CameraPath path = PathOf(camera, 60);
    float before = 0;
    for (const PlayedView& view : views) {
      FlyPose pose;
      float fov = 0;
      CHECK(path.Sample(static_cast<float>(view.frame / kRate), &pose, &fov));
      CHECK(before == 0 || std::fabs(fov - before) < 1);   // 6 to 7 degrees when it was held
      before = fov;
    }
  }
}

}  // namespace

int main() {
  ACutIsNotFlownThrough();
  FastFlightAndAHitchAreNoCut();
  ACutIsKnownAtOnce();
  TheNextPlaceIsKnownAhead();
  TheCutsOfARecordedViewAreToldOnce();
  AFastShotIsNoCut();
  APlayheadThatIsMovedIsACut();
  ACutThatHardlyMovesIsOne();
  AViewAtACutIsOfOneSide();
  AFastTurnOrZoomIsNoCut();
  AJoltIsNoCut();
  return test::Finish("view_cuts_tests");
}
