// The keys' own handles and the graph that draws and changes them (core/key_bend.h, core/graph_track.h): the curve of each
// thing that has keys, cut, moved, trimmed, saved and taken back.

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "check.h"
#include "core/camera_path.h"
#include "core/camera_track.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/graph_track.h"
#include "core/own_light.h"
#include "core/pose_track.h"
#include "core/trim.h"
#include "core/walk_plan.h"

using namespace gta6d;

#define CHECK_NEAR(a, b, within) CHECK(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (within))

namespace {

constexpr int kFps = 24;

// One of each thing with keys: a camera, the look, the speed, an actor's forearm and a light.
struct Sample {
  Document doc;
  static constexpr int camera = 1, actor = 2, light = 3, overlay = 2;
  GraphTrack View(ViewValue value) const { return {GraphKind::Camera, camera, static_cast<int>(value), {}}; }
  GraphTrack Contrast() const { return {GraphKind::Look, 0, static_cast<int>(LookChannel::Contrast), {}}; }
  GraphTrack Speed() const { return {GraphKind::Speed, 0, 0, {}}; }
  GraphTrack Arm(int number = 0) const { return {GraphKind::Pose, actor, number, "l-forearm"}; }
  GraphTrack Bright() const { return {GraphKind::Light, light, static_cast<int>(LightValue::Bright), {}}; }
  GraphTrack Laid() const { return {GraphKind::Overlay, overlay, 0, {}}; }
  std::vector<GraphTrack> Each() const { return {View(ViewValue::Pitch), View(ViewValue::Yaw), View(ViewValue::X), Contrast(), Speed(), Arm(), Bright(), Laid()}; }
  std::vector<GraphKey> Keys(const GraphTrack& track) const { return GraphKeys(doc.shot(), track, kFps); }
  double At(const GraphTrack& track, double frame) const { return GraphCurve(doc.shot(), track, kFps)(frame); }
};

Sample Make() {
  Film film;
  film.fps = kFps;
  Shot shot;
  shot.id = 9;   // an id is one thing's, shots and items alike: a double one is changed when the film is read
  shot.name = "Shot";
  shot.length = 241;
  Item camera;
  camera.id = Sample::camera;
  camera.kind = ItemKind::Camera;
  camera.name = "Camera 1";
  const float yaws[4] = {0.0f, 1.0f, 3.0f, -3.0f};   // the last by way of half round
  for (int i = 0; i < 4; ++i) {
    CameraView view;
    view.position[0] = static_cast<float>(i * i);
    view.yaw = yaws[i];
    view.pitch = i % 2 ? 0.3f : -0.1f;
    view.fov = 50.0f - 5.0f * static_cast<float>(i);
    camera.keys.push_back(i * 40);
    camera.views.push_back(view);
  }
  Item actor;
  actor.id = Sample::actor;
  actor.kind = ItemKind::Actor;
  actor.name = "Actor 1";
  PoseTrack arm;
  arm.joint = "l-forearm";
  for (int i = 0; i < 3; ++i) {
    PoseKey key;
    key.frame = i * 50;
    key.turn[0] = i == 1 ? 60.0f : 0.0f;
    key.turn[1] = static_cast<float>(i) * 10.0f;
    arm.keys.push_back(key);
  }
  actor.pose.push_back(arm);
  Item light;
  light.id = Sample::light;
  light.kind = ItemKind::Light;
  light.light = LightKind::Own;
  light.name = "Light 1";
  SetLookKey(&LightKeysOf(light, LightValue::Bright), 10, 0.2f);
  SetLookKey(&LightKeysOf(light, LightValue::Bright), 90, 0.9f);
  SetLookKey(&LightKeysOf(light, LightValue::Colour), 10, 255.0f);
  shot.items = {camera, actor, light};
  std::vector<LookKey>& contrast = LookKeysOf(shot, LookChannel::Contrast);
  SetLookKey(&contrast, 0, 0.0f);
  SetLookKey(&contrast, 60, 40.0f);
  SetLookKey(&contrast, 120, 10.0f);
  Overlay burn;
  burn.id = Sample::overlay;
  burn.length = 200;
  SetLookKey(&burn.amount_keys, 20, 10.0f);
  SetLookKey(&burn.amount_keys, 70, 90.0f);
  SetLookKey(&burn.amount_keys, 130, 40.0f);
  shot.overlays = {burn};
  SetSpeedKey(&shot.speed_keys, 0, 1.0f);
  SetSpeedKey(&shot.speed_keys, 60, 0.3f);
  SetSpeedKey(&shot.speed_keys, 120, 1.0f);
  film.shots = {shot};
  return Sample{Document(std::move(film))};
}

std::vector<double> Drawn(const Sample& sample, const GraphTrack& track, int from, int to) {
  const auto curve = GraphCurve(sample.doc.shot(), track, kFps);
  std::vector<double> out;
  for (int i = from * 4; i <= to * 4; ++i) out.push_back(curve(i / 4.0));
  return out;
}
bool Alike(const std::vector<double>& a, const std::vector<double>& b, double within) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::fabs(a[i] - b[i]) > within) return false;
  }
  return true;
}

void AStretchIsWhatItsHandlesDraw() {
  // Slopes that point at the other key, a third of the way: a straight line.
  BendSpan line{2, 12, 20, 0.5, kPlainReach, 0.5, kPlainReach};
  for (int i = 0; i <= 20; ++i) CHECK_NEAR(BendAt(line, i), 2 + i * 0.5, 1e-9);
  // Flat handles all the way across: an S as steep as there is, never back in time and never outside its keys.
  BendSpan steep{0, 1, 10, 0, 1, 0, 1};
  double before = 0;
  for (int i = 0; i <= 1000; ++i) {
    const double now = BendAt(steep, i / 100.0);
    CHECK(now >= before - 1e-9 && now <= 1 + 1e-9);
    before = now;
  }
  CHECK_NEAR(BendAt(steep, 5), 0.5, 1e-6);
  CHECK(BendAt(steep, -3) == 0 && BendAt(steep, 99) == 1);
  // Cut anywhere, the two halves are the curve they came from.
  const BendSpan any{-3, 7, 48, 1.7, 0.8, -0.6, 0.15};
  for (const double at : {1.0, 13.0, 24.0, 47.0}) {
    BendSpan a, b;
    CutBend(any, at, &a, &b);
    for (int i = 0; i <= 96; ++i) {
      const double t = i / 2.0;
      CHECK_NEAR(t < at ? BendAt(a, t) : BendAt(b, t - at), BendAt(any, t), 1e-4);
    }
  }
  KeyBend bad{std::nanf(""), 0.5f, 3.0f, 7.0f};
  bad = CleanBend(bad);
  CHECK(bad.in_reach == 0 && bad.in_slope == 0 && bad.out_reach == 1 && bad.out_slope == 3);
  CHECK(CleanBend({5, -1, 5, 0}) == KeyBend{});
}

void EveryKindOfKeyHasItsCurve() {
  const Sample sample = Make();
  const std::vector<GraphTrack> tracks = GraphTracks(sample.doc.shot(), sample.camera);
  // Seven of the camera, contrast, the speed, the arm's three turns (it is moved nowhere), the light's brightness,
  // the overlay's amount. A colour is no curve.
  CHECK(tracks.size() == 14);
  for (const GraphTrack& track : tracks) {
    const std::vector<GraphKey> keys = sample.Keys(track);
    CHECK(keys.size() >= 2);
    const auto curve = GraphCurve(sample.doc.shot(), track, kFps);
    for (const GraphKey& key : keys) CHECK_NEAR(curve(key.frame), key.value, 1e-3);
    CHECK(keys.front().handles.in_reach == 0 && keys.back().handles.out_reach == 0);
    CHECK(keys.front().handles.out_reach > 0 && !keys.front().bent);
  }
  // A pan past half round goes on the short way, as the camera turns.
  const std::vector<GraphKey> pan = sample.Keys(sample.View(ViewValue::Yaw));
  CHECK_NEAR(pan[2].value, 171.887, 1e-2);
  CHECK_NEAR(pan[3].value, 360.0 - 171.887, 1e-2);
  const std::vector<double> turned = Drawn(sample, sample.View(ViewValue::Yaw), 0, 120);
  for (size_t i = 1; i < turned.size(); ++i) CHECK(std::fabs(turned[i] - turned[i - 1]) < 5.0);
}

// The handles shown for a key nobody has bent are where its curve runs: taken hold of and let go, nothing jumps.
void HandlesShownAreHandlesKept() {
  Sample sample = Make();
  for (const GraphTrack& track : sample.Each()) {
    const std::vector<double> before = Drawn(sample, track, 0, 120);
    double range = 1e-3;
    for (const double v : before) range = std::max(range, std::fabs(v - before.front()));
    for (const GraphKey& key : sample.Keys(track)) CHECK(SetGraphBend(&sample.doc, track, key.frame, key.handles));
    CHECK(sample.Keys(track)[1].bent);
    CHECK(Alike(Drawn(sample, track, 0, 120), before, range * 0.02));
  }
}

void AHandleBendsOnlyItsOwnStretch() {
  Sample sample = Make();
  for (const GraphTrack& track : sample.Each()) {
    const std::vector<GraphKey> keys = sample.Keys(track);
    if (keys.size() < 3) continue;
    const std::vector<double> before = Drawn(sample, track, keys[1].frame, keys[2].frame);
    const std::vector<double> first = Drawn(sample, track, 0, keys[1].frame);
    KeyBend bend = keys[0].own;
    bend.out_reach = 0.6f;
    bend.out_slope = keys[0].handles.out_slope + static_cast<float>(LimitsOf(track).narrowest * 0.1);
    CHECK(SetGraphBend(&sample.doc, track, keys[0].frame, bend));
    CHECK(Alike(Drawn(sample, track, keys[1].frame, keys[2].frame), before, 1e-4));
    CHECK(!Alike(Drawn(sample, track, 0, keys[1].frame), first, 1e-4));
    // And only its own value: the camera's others fly as they did.
    CHECK_NEAR(sample.At(track, keys[1].frame), keys[1].value, 1e-3);
    CHECK(sample.doc.Undo());
    CHECK(Alike(Drawn(sample, track, 0, keys[1].frame), first, 1e-9));
  }
}

void AKeyPutOnABentCurveLeavesItAsItIs() {
  Sample sample = Make();
  for (const GraphTrack& track : sample.Each()) {
    const std::vector<GraphKey> keys = sample.Keys(track);
    const double narrow = LimitsOf(track).narrowest;
    KeyBend out{0, 0, static_cast<float>(narrow * 0.05), 0.7f}, in{static_cast<float>(-narrow * 0.05), 0.4f, 0, 0};
    CHECK(SetGraphBend(&sample.doc, track, keys[0].frame, out) && SetGraphBend(&sample.doc, track, keys[1].frame, in));
    const std::vector<double> before = Drawn(sample, track, keys[0].frame, keys[1].frame);
    const int between = keys[0].frame + (keys[1].frame - keys[0].frame) / 3;
    CHECK(AddGraphKey(&sample.doc, track, between));
    CHECK(sample.Keys(track).size() == keys.size() + 1);
    CHECK(Alike(Drawn(sample, track, keys[0].frame, keys[1].frame), before, narrow * 0.02));
    CHECK(!AddGraphKey(&sample.doc, track, between));         // there is one
    CHECK(!AddGraphKey(&sample.doc, track, keys.back().frame + 5));   // past the last
    CHECK(sample.doc.Undo() && sample.Keys(track).size() == keys.size());
  }
}

void KeysAreMovedChangedAndTaken() {
  Sample sample = Make();
  for (const GraphTrack& track : sample.Each()) {
    const std::vector<GraphKey> keys = sample.Keys(track);
    const int second = keys[1].frame;
    // Up and along in one drag: one step of undo.
    CHECK(MoveGraphKeys(&sample.doc, track, {second}, 7, "drag") == 7);
    CHECK(SetGraphValues(&sample.doc, track, {{second + 7, keys[1].value + LimitsOf(track).narrowest * 0.3}}, "drag"));
    sample.doc.EndGesture();
    CHECK(sample.Keys(track)[1].frame == second + 7);
    CHECK_NEAR(sample.Keys(track)[1].value, keys[1].value + LimitsOf(track).narrowest * 0.3, 1e-3);
    CHECK(sample.doc.Undo());
    CHECK(sample.Keys(track)[1].frame == second && std::fabs(sample.Keys(track)[1].value - keys[1].value) < 1e-9);
    // Never onto a key that stays, never out of the shot.
    CHECK(MoveGraphKeys(&sample.doc, track, {second}, keys[0].frame - second) == 0);
    std::vector<int> all;
    for (const GraphKey& key : keys) all.push_back(key.frame);
    CHECK(MoveGraphKeys(&sample.doc, track, all, -1000) == -keys[0].frame);
    if (keys[0].frame > 0) sample.doc.Undo();
    CHECK(SetGraphBend(&sample.doc, track, second, {1, 0.5f, 1, 0.5f}));
    CHECK(SetGraphEase(&sample.doc, track, {second}, KeyEase::Hold));
    CHECK(sample.Keys(track)[1].ease == KeyEase::Hold && !sample.Keys(track)[1].bent);
    CHECK(!SetGraphEase(&sample.doc, track, {second}, KeyEase::Hold));
    CHECK(RemoveGraphKeys(&sample.doc, track, {second, 9999}) == 1);
    CHECK(sample.Keys(track).size() == keys.size() - 1);
    while (sample.doc.CanUndo()) sample.doc.Undo();
    CHECK(sample.Keys(track).size() == keys.size());
  }
  // An overlay without keys keeps the amount of its last one.
  const GraphTrack amount{GraphKind::Overlay, Sample::overlay, 0, {}};
  CHECK(RemoveGraphKeys(&sample.doc, amount, {20, 70, 130}) == 3 && sample.Keys(amount).empty() && sample.doc.shot().overlays[0].amount == 40);
  sample.doc.Undo();
  CHECK(sample.Keys(amount).size() == 3 && sample.doc.shot().overlays[0].amount == 100);
  // Kept to what it can be.
  CHECK(SetGraphValues(&sample.doc, sample.View(ViewValue::Pitch), {{40, 500}}));
  CHECK(sample.Keys(sample.View(ViewValue::Pitch))[1].value < 89);
  CHECK(SetGraphValues(&sample.doc, sample.Speed(), {{60, -5}}));
  CHECK_NEAR(sample.Keys(sample.Speed())[1].value, kMinRampSpeed, 1e-6);
  // A pan goes no further than half round from the key beside it.
  CHECK(SetGraphValues(&sample.doc, sample.View(ViewValue::Yaw), {{120, 900}}));
  const std::vector<GraphKey> pan = sample.Keys(sample.View(ViewValue::Yaw));
  CHECK(pan[3].value > pan[2].value && pan[3].value - pan[2].value < 180);
}

// A key of an older film with a lens wider than there is now, dragged in time. Fails if it takes the widest there is on the way: the
// lens between it and the keys beside it changes. Pulled up or down it goes to what it can be.
void AWiderLensIsLeftAloneInTime() {
  Sample sample = Make();
  const GraphTrack lens = sample.View(ViewValue::Fov);
  sample.doc.EditItem(Sample::camera, "Set up")->views[1].fov = 150.0f;
  sample.doc.EndGesture();
  const uint64_t step = sample.doc.last_step();
  CHECK(!SetGraphValues(&sample.doc, lens, {{40, sample.Keys(lens)[1].value}}, "drag") && sample.doc.last_step() == step);
  CHECK(MoveGraphKeys(&sample.doc, lens, {40, 80}, 7, "drag") == 7);
  CHECK(!SetGraphValues(&sample.doc, lens, {{47, 150.0}, {87, sample.Keys(lens)[2].value}}, "drag"));
  CHECK(sample.doc.shot().items[0].keys[1] == 47 && sample.doc.shot().items[0].views[1].fov == 150.0f);
  CHECK(SetGraphValues(&sample.doc, lens, {{47, 145.0}}, "drag") && sample.doc.shot().items[0].views[1].fov == 130.0f);
}

// The Camera page's field of view with keys picked: theirs, and nothing else of them.
void PickedKeysTakeOneFieldOfView() {
  Sample sample = Make();
  CHECK(SetGraphBend(&sample.doc, sample.View(ViewValue::Fov), 40, {-0.1f, 0.4f, -0.2f, 0.5f}));
  Item* camera = sample.doc.EditItem(Sample::camera, "Set up");
  camera->rig = CameraRig::Follow;
  camera->subject = Sample::actor;
  camera->views[1].ease = KeyEase::Linear;
  camera->views[1].anchored = true;
  camera->views[1].anchor[0] = 3.0f;
  camera->views[1].anchor_heading = 0.5f;
  sample.doc.EndGesture();
  const std::vector<CameraView> before = sample.doc.shot().items[0].views;
  const uint64_t step = sample.doc.last_step();

  // Dragged over two of the four, and over a frame whose key is gone: one step of undo.
  const auto set = [&](double value) { return SetCameraKeys(&sample.doc, Sample::camera, ViewValue::Fov, {40, 55, 120}, value, "key-fov"); };
  for (const double value : {60.0, 70.0, 72.5}) CHECK(set(value));
  CHECK(!set(72.5));   // held still
  sample.doc.EndGesture();
  const std::vector<CameraView>& after = sample.doc.shot().items[0].views;
  CHECK(after.size() == before.size() && sample.doc.shot().items[0].keys.size() == before.size());
  CHECK(after[0].fov == 50.0f && after[1].fov == 72.5f && after[2].fov == 40.0f && after[3].fov == 72.5f);
  for (size_t i = 0; i < after.size() && i < before.size(); ++i) {
    CHECK(std::equal(std::begin(after[i].position), std::end(after[i].position), std::begin(before[i].position)));
    CHECK(after[i].yaw == before[i].yaw && after[i].pitch == before[i].pitch && after[i].roll == before[i].roll);
    CHECK(after[i].ease == before[i].ease && after[i].anchored == before[i].anchored && after[i].anchor_heading == before[i].anchor_heading);
    CHECK(std::equal(std::begin(after[i].anchor), std::end(after[i].anchor), std::begin(before[i].anchor)));
    CHECK(std::equal(std::begin(after[i].bends), std::end(after[i].bends), std::begin(before[i].bends)));
  }
  CHECK(sample.doc.Undo() && sample.doc.last_step() == step);
  CHECK(sample.doc.shot().items[0].views[1].fov == before[1].fov && sample.doc.shot().items[0].views[3].fov == before[3].fov);

  // No wider than a lens goes, and none for a camera that is gone or is what the game showed.
  CHECK(SetCameraKeys(&sample.doc, Sample::camera, ViewValue::Fov, {0}, 400) && sample.doc.shot().items[0].views[0].fov == 130.0f);
  CHECK(!SetCameraKeys(&sample.doc, Sample::camera, ViewValue::Fov, {}, 30));
  CHECK(!SetCameraKeys(&sample.doc, Sample::camera, ViewValue::Fov, {0}, std::nan("")));
  CHECK(!SetCameraKeys(&sample.doc, 77, ViewValue::Fov, {0}, 30) && !SetCameraKeys(&sample.doc, Sample::light, ViewValue::Fov, {0}, 30));
  sample.doc.EditItem(Sample::camera, "Set up")->played.resize(2);
  CHECK(!SetCameraKeys(&sample.doc, Sample::camera, ViewValue::Fov, {0}, 30));
}

// Their roll likewise, whatever that of the keys beside them is, and both put back in one step of undo.
void PickedKeysTakeOneRoll() {
  constexpr double kRadians = 0.017453292519943295;
  Sample sample = Make();
  const auto roll = [&](size_t i) { return sample.doc.shot().items[0].views[i].roll; };
  const auto set = [&](const std::vector<int>& frames, double degrees, std::string_view gesture = {}) {
    return SetCameraKeys(&sample.doc, Sample::camera, ViewValue::Roll, frames, degrees, gesture);
  };
  CHECK(set({0}, 170) && set({40, 120}, -170));   // more than half a turn from the key before, by the numbers
  CHECK_NEAR(roll(0), 170 * kRadians, 1e-5);
  CHECK_NEAR(roll(1), -170 * kRadians, 1e-5);
  CHECK_NEAR(roll(3), -170 * kRadians, 1e-5);
  CHECK(roll(2) == 0.0f);

  const std::vector<CameraView> before = sample.doc.shot().items[0].views;
  const uint64_t step = sample.doc.last_step();
  for (const double value : {-90.0, 0.0, 25.0}) CHECK(set({40, 120}, value, "key-roll"));
  CHECK(!set({40, 120}, 25.0, "key-roll"));
  sample.doc.EndGesture();
  const std::vector<CameraView>& after = sample.doc.shot().items[0].views;
  CHECK_NEAR(after[1].roll, 25 * kRadians, 1e-5);
  CHECK(after[1].roll == after[3].roll && after[0].roll == before[0].roll && after[2].roll == before[2].roll);
  for (size_t i = 0; i < after.size() && i < before.size(); ++i) {
    CHECK(std::equal(std::begin(after[i].position), std::end(after[i].position), std::begin(before[i].position)));
    CHECK(after[i].yaw == before[i].yaw && after[i].pitch == before[i].pitch && after[i].fov == before[i].fov && after[i].ease == before[i].ease);
  }
  CHECK(sample.doc.Undo() && sample.doc.last_step() == step && roll(1) == before[1].roll && roll(3) == before[3].roll);

  // Reset: the field of view and the roll.
  CHECK(SetCameraKeys(&sample.doc, Sample::camera, ViewValue::Fov, {40, 120}, 55, "key-lens-reset") && set({40, 120}, 0, "key-lens-reset"));
  sample.doc.EndGesture();
  CHECK(roll(1) == 0.0f && roll(3) == 0.0f && sample.doc.shot().items[0].views[1].fov == 55.0f);
  CHECK(sample.doc.Undo() && sample.doc.last_step() == step && roll(1) == before[1].roll);
  CHECK(sample.doc.shot().items[0].views[1].fov == before[1].fov);
}

void HandlesAreSavedAndReadBack() {
  Sample sample = Make();
  for (const GraphTrack& track : sample.Each()) {
    CHECK(SetGraphBend(&sample.doc, track, sample.Keys(track)[0].frame, {0, 0, static_cast<float>(LimitsOf(track).narrowest * 0.05), 0.7f}));
  }
  const std::string text = FilmToText(sample.doc.film());
  Film back;
  std::string error;
  CHECK(FilmFromText(text, &back, &error));
  const Sample again{Document(back)};
  for (const GraphTrack& track : sample.Each()) {
    CHECK(again.Keys(track)[0].own == sample.Keys(track)[0].own && again.Keys(track)[0].bent);
    CHECK(Alike(Drawn(again, track, 0, 120), Drawn(sample, track, 0, 120), 1e-6));
  }
  // A film without handles says nothing of them, so an older Director reads it as it always did.
  CHECK(FilmToText(Make().doc.film()).find("bend") == std::string::npos);
}

void ATrimKeepsTheCurve() {
  Sample sample = Make();
  for (const GraphTrack& track : sample.Each()) {
    const std::vector<GraphKey> keys = sample.Keys(track);
    const float lean = static_cast<float>(LimitsOf(track).narrowest * 0.05);
    for (size_t i = 0; i < keys.size(); ++i) {
      CHECK(SetGraphBend(&sample.doc, track, keys[i].frame, {-lean, i ? 0.6f : 0.0f, lean, i + 1 < keys.size() ? 0.4f : 0.0f}));
    }
  }
  std::vector<std::vector<double>> before;
  for (const GraphTrack& track : sample.Each()) before.push_back(Drawn(sample, track, 17, 85));
  Film film = sample.doc.film();
  CHECK(TrimShot(&film.shots[0], 17, 85, kFps, MeasuredGaits()));
  const Sample cut{Document(film)};
  size_t at = 0;
  for (const GraphTrack& track : sample.Each()) {
    std::vector<double> after = Drawn(cut, track, 0, 68);
    // A pan may be told from another whole turn.
    const double turn = track == sample.View(ViewValue::Yaw) ? std::round((before[at][0] - after[0]) / 360.0) * 360.0 : 0.0;
    for (double& v : after) v += turn;
    CHECK(Alike(after, before[at++], LimitsOf(track).narrowest * 0.03));
  }
}

}  // namespace

int main() {
  AStretchIsWhatItsHandlesDraw();
  EveryKindOfKeyHasItsCurve();
  HandlesShownAreHandlesKept();
  AHandleBendsOnlyItsOwnStretch();
  AKeyPutOnABentCurveLeavesItAsItIs();
  KeysAreMovedChangedAndTaken();
  AWiderLensIsLeftAloneInTime();
  PickedKeysTakeOneFieldOfView();
  PickedKeysTakeOneRoll();
  HandlesAreSavedAndReadBack();
  ATrimKeepsTheCurve();
  return test::Finish("graph_track_tests");
}
