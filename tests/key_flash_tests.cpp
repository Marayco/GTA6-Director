// How a key answers the pointer and the person (core/key_flash.h), and which keys were just set (core/key_watch.h).

#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/key_flash.h"
#include "core/key_watch.h"

using namespace gta6d;

namespace {

constexpr float kFrame = 1.0f / 60.0f;

bool Near(float a, float b, float within = 1e-3f) { return std::fabs(a - b) <= within; }

void TestSizes() {
  CHECK(KeySize(false, false) == 0.82f);
  CHECK(KeySize(true, false) == 1.05f);
  CHECK(KeySize(false, true) == 1.15f);
  CHECK(KeySize(true, true) == 1.15f);
  CHECK(Near(KeyRadius(5.5f, kKeyAtRest), 5.5f));
  CHECK(Near(KeyRadius(5.5f, kKeyPicked), 5.5f * 1.15f / 0.82f));
  // The rims are shares of the key, whatever its size.
  CHECK(Near(KeyRimRadius(9.0f, kKeyRing), 12.0f));
  CHECK(Near(KeyRimRadius(9.0f, 0.0f), 9.0f));
  // A picked key with its seam stays inside the lowest lane, 24 high, whose keys are 5 at rest.
  CHECK(KeyRimRadius(KeyRadius(5.0f, kKeyPicked), kKeySeam) < 12.0f);
}

void TestEase() {
  CHECK(KeyFlashEase(0) == 0.0f);
  CHECK(KeyFlashEase(1) == 1.0f);
  CHECK(KeyFlashEase(-1) == 0.0f);
  CHECK(KeyFlashEase(2) == 1.0f);
  CHECK(Near(KeyFlashEase(0.5f), 0.6846f, 2e-3f));
  float last = 0;
  for (int i = 1; i <= 100; ++i) {
    const float now = KeyFlashEase(static_cast<float>(i) / 100.0f);
    CHECK(now >= last);
    last = now;
  }
}

void TestFlash() {
  const KeyFlash start = KeyFlashAt(0);
  CHECK(start.reach == 0.0f && start.ring == 1.0f && start.lit == 0.0f);
  CHECK(start.shown());
  // The ring spreads as it fades, and the key takes the accent.
  KeyFlash last = start;
  for (float t = 0.02f; t < 0.35f; t += 0.02f) {
    const KeyFlash now = KeyFlashAt(t);
    CHECK(now.reach > last.reach && now.ring < last.ring && now.lit > last.lit);
    CHECK(now.reach <= 7.0f);
    last = now;
  }
  const KeyFlash peak = KeyFlashAt(0.3601f);
  CHECK(peak.ring == 0.0f && peak.lit > 0.99f);
  last = peak;
  for (float t = 0.4f; t < 0.89f; t += 0.02f) {
    const KeyFlash now = KeyFlashAt(t);
    CHECK(now.ring == 0.0f && now.lit < last.lit);
    last = now;
  }
  for (const float t : {-0.1f, 0.9f, 5.0f, std::numeric_limits<float>::quiet_NaN()}) CHECK(!KeyFlashAt(t).shown());
  CHECK(KeyRowFlashAt(0) == 1.0f);
  CHECK(KeyRowFlashAt(0.6f) > 0.0f && KeyRowFlashAt(0.6f) < 0.5f);
  CHECK(KeyRowFlashAt(1.0f) > 0.0f);
  CHECK(KeyRowFlashAt(1.2f) == 0.0f);
  CHECK(KeyRowFlashAt(-1.0f) == 0.0f);
}

CameraView ViewAt(float x) {
  CameraView view;
  view.position[0] = x;
  return view;
}

// A film with a camera that has keys at 0, 50 and 100.
struct Filmed {
  Document doc{Film()};
  int camera = 0;
  KeyWatch watch;

  Filmed() {
    doc.EditShot("Length")->length = 400;
    camera = doc.AddItem(ItemKind::Camera, "Camera 1");
    for (const int frame : {0, 50, 100}) Key(frame, static_cast<float>(frame));
    watch.Follow(doc, kFrame, true);
  }
  void Key(int frame, float x) {
    doc.SetPlayhead(frame);
    doc.KeyCamera(camera, ViewAt(x));
  }
  bool Lit(int frame) const { return watch.Since(TrackKeyList(camera), frame) >= 0; }
};

void TestAKeyAddedAndUpdated() {
  Filmed film;
  CHECK(!film.Lit(0) && !film.Lit(50) && !film.Lit(100));   // shown the first time
  film.Key(70, 7);
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(TrackKeyList(film.camera), 70) == 0.0f);
  CHECK(!film.Lit(50) && !film.Lit(100));
  film.watch.Follow(film.doc, 0.5f, true);
  CHECK(Near(film.watch.Since(TrackKeyList(film.camera), 70), 0.5f));
  // Seen anew: from the start again, and it runs out.
  film.Key(70, 8);
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(TrackKeyList(film.camera), 70) == 0.0f);
  film.watch.Follow(film.doc, 0.8f, true);
  film.watch.Follow(film.doc, 0.8f, true);
  CHECK(!film.Lit(70));
}

void TestWhatIsNoNewKey() {
  Filmed film;
  // Moved in time.
  film.doc.MoveKeys(film.camera, {50}, 5, "drag-key");
  film.watch.Follow(film.doc, kFrame, true);
  film.doc.MoveKeys(film.camera, {55}, 5, "drag-key");
  film.watch.Follow(film.doc, kFrame, true);
  film.doc.EndGesture();
  CHECK(!film.Lit(50) && !film.Lit(55) && !film.Lit(60));
  // All of them, by as much as they are apart.
  Filmed even;
  even.doc.MoveKeys(even.camera, {0, 50, 100}, 50);
  even.watch.Follow(even.doc, kFrame, true);
  CHECK(!even.Lit(50) && !even.Lit(100) && !even.Lit(150));
  // Removed, brought back by an undo, taken away by a redo and brought back again.
  even.doc.RemoveKey(even.camera, 100);
  even.watch.Follow(even.doc, kFrame, true);
  for (int i = 0; i < 2; ++i) {
    even.doc.Undo();
    even.watch.Follow(even.doc, kFrame, true);
    CHECK(!even.Lit(50) && !even.Lit(100) && !even.Lit(150));
    even.doc.Redo();
    even.watch.Follow(even.doc, kFrame, true);
    CHECK(!even.Lit(50) && !even.Lit(100) && !even.Lit(150));
  }
  // How a key is come to and left.
  film.doc.SetKeyEase(film.camera, {100}, KeyEase::Hold);
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(!film.Lit(100));
  // Another change of the film, looking around, another camera.
  film.doc.EditFilm("Title")->title = "Night";
  film.watch.Follow(film.doc, kFrame, true);
  const int other = film.doc.AddItem(ItemKind::Camera, "Camera 2");
  film.watch.Follow(film.doc, kFrame, true);
  film.doc.Select(film.camera);
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(!film.Lit(0) && !film.Lit(60) && !film.Lit(100));
  // A copy that comes with its keys.
  Item copy = *film.doc.selected();
  copy.name = "Camera 3";
  const int made = film.doc.AddCopy(copy, "Duplicate");
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(TrackKeyList(made), 0) < 0);
  CHECK(other != made);
}

void TestAnUndoWithAChangeAfterIt() {
  Filmed film;
  film.Key(70, 7);
  film.watch.Follow(film.doc, kFrame, true);
  film.doc.RemoveKey(film.camera, 100);
  film.watch.Follow(film.doc, kFrame, true);
  // Both between two frames: what the game found out about an item is no edit.
  film.doc.Undo();
  film.doc.AmendItem(film.camera, [](Item* item) { item->detail = "50 mm"; });
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(!film.Lit(100));
}

void TestAnotherFilm() {
  Filmed film;
  Filmed opened;
  opened.Key(20, 3);
  film.watch.Follow(opened.doc, kFrame, true);
  CHECK(film.watch.Since(TrackKeyList(opened.camera), 20) < 0);
}

// A value dragged with the pointer is one flash, however long that takes; the next drag is another.
void TestOneFlashForAGesture() {
  Filmed film;
  const int list = LookKeyList(LookChannel::Exposure);
  film.doc.SetPlayhead(30);
  for (int i = 0; i < 120; ++i) {
    SetLookKey(&LookKeysOf(*film.doc.EditShot("Exposure", "slide"), LookChannel::Exposure), 30, static_cast<float>(i) * 0.01f);
    film.watch.Follow(film.doc, kFrame, true);
    if (i == 0) CHECK(film.watch.Since(list, 30) == 0.0f);   // the value's first key of all
    if (i == 119) CHECK(film.watch.Since(list, 30) < 0);
  }
  film.doc.EndGesture();
  film.watch.Follow(film.doc, KeyWatch::kOneChangeSeconds, true);   // the hand goes back to the slider
  SetLookKey(&LookKeysOf(*film.doc.EditShot("Exposure", "slide"), LookChannel::Exposure), 30, 3.0f);
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(list, 30) == 0.0f);
}

// Dragged in time and value at once: at some frames of that only the value changes.
void TestADragInTimeAndValue() {
  Filmed film;
  int at = 50;
  for (int i = 0; i < 90; ++i) {
    if (i % 3 == 0) {
      film.doc.MoveKeys(film.camera, {at}, 1, "drag-graph");
      ++at;
    } else {
      Item* camera = film.doc.EditItem(film.camera, "Move key", "drag-graph");
      for (size_t k = 0; k < camera->keys.size(); ++k) {
        if (camera->keys[k] == at) camera->views[k].pitch = static_cast<float>(i);
      }
    }
    film.watch.Follow(film.doc, i == 40 ? 0.4f : kFrame, true);   // held still for a moment on the way
    CHECK(!film.Lit(at));
  }
  film.doc.EndGesture();
  film.watch.Follow(film.doc, 0.5f, true);
  film.Key(at, 9);
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(TrackKeyList(film.camera), at) == 0.0f);
}

// The Camera move window takes its keys back and makes them anew at each change of a slider: every one is a step of its own.
void TestStepsWithoutAPause() {
  Filmed film;
  const int list = TrackKeyList(film.camera);
  uint64_t step = 0;
  for (int i = 0; i < 120; ++i) {
    film.doc.AbandonGesture("move");
    Item* camera = film.doc.EditItem(film.camera, "Camera move", "move");
    camera->views[2].yaw = static_cast<float>(i + 1);
    CHECK(film.doc.last_step() != step);
    step = film.doc.last_step();
    film.watch.Follow(film.doc, kFrame, true);
    if (i < 60) CHECK(Near(film.watch.Since(list, 100), static_cast<float>(i) * kFrame, 5e-3f));
    if (i > 80) CHECK(!film.Lit(100));
    CHECK(!film.Lit(0) && !film.Lit(50));
  }
  film.doc.EndGesture();
  film.watch.Follow(film.doc, 0.5f, true);
  film.Key(100, 4);
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(list, 100) == 0.0f);
}

void TestGaitAndSpeed() {
  Filmed film;
  const int actor = film.doc.AddItem(ItemKind::Actor, "Actor 1");
  Walk walk;
  walk.start = 30;
  film.doc.EditItem(actor, "Walk")->walks.push_back(walk);
  film.watch.Follow(film.doc, kFrame, true);
  film.doc.EditItem(actor, "Gait")->walks[0].gait_keys.push_back({12, Gait::Run});
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(GaitKeyList(actor), 42) == 0.0f);
  film.watch.Follow(film.doc, 0.8f, true);
  film.watch.Follow(film.doc, 0.8f, true);
  film.doc.EditItem(actor, "Gait")->walks[0].gait_keys[0].gait = Gait::Walk;
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(GaitKeyList(actor), 42) == 0.0f);
  film.doc.EditItem(actor, "Move walk")->walks[0].start = 40;
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(GaitKeyList(actor), 42) < 0 && film.watch.Since(GaitKeyList(actor), 52) < 0);

  SpeedKey slow;
  slow.frame = 25;
  slow.speed = 0.2f;
  film.doc.EditShot("Speed")->speed_keys.push_back(slow);
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(SpeedKeyList(), 25) == 0.0f);
  film.watch.Follow(film.doc, 0.5f, true);
  film.doc.EditShot("Ease")->speed_keys[0].ease = KeyEase::Hold;
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(SpeedKeyList(), 25) > 0.4f);
}

void TestALightAndAPose() {
  Filmed film;
  const int light = film.doc.AddItem(ItemKind::Light, "Light 1");
  const int actor = film.doc.AddItem(ItemKind::Actor, "Actor 1");
  film.watch.Follow(film.doc, kFrame, true);
  film.doc.SetPlayhead(40);
  film.doc.KeyLight(light, true);
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(TrackKeyList(light), 40) == 0.0f);
  film.watch.Follow(film.doc, 0.5f, true);
  film.doc.KeyLight(light, false);
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(TrackKeyList(light), 40) == 0.0f);

  PoseTrack arm;
  arm.joint = "l-forearm";
  PoseKey bent;
  bent.frame = 10;
  bent.turn[0] = 30.0f;
  arm.keys = {bent};
  bent.frame = 20;
  arm.keys.push_back(bent);
  film.doc.EditItem(actor, "Pose actor")->pose.push_back(arm);
  film.watch.Follow(film.doc, 0.85f, true);
  CHECK(film.watch.Since(PoseKeyList(actor), 10) == 0.0f);
  film.watch.Follow(film.doc, 0.85f, true);
  film.watch.Follow(film.doc, 0.85f, true);
  // Another joint turned at the first of the two gets a key at the other as well, where it is not turned.
  PoseTrack head;
  head.joint = "head";
  PoseKey still;
  still.frame = 20;
  bent.frame = 10;
  head.keys = {bent, still};
  film.doc.EditItem(actor, "Pose actor")->pose.push_back(head);
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.watch.Since(PoseKeyList(actor), 10) == 0.0f);
  CHECK(film.watch.Since(PoseKeyList(actor), 20) < 0);
}

void TestQuietWhenAskedAndAfterALongFrame() {
  Filmed film;
  film.Key(70, 7);
  film.watch.Follow(film.doc, kFrame, false);
  CHECK(!film.Lit(70));
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(!film.Lit(70));
  film.Key(80, 8);   // set while the editor was closed
  film.watch.Follow(film.doc, 1.0f, true);
  CHECK(!film.Lit(80));
}

// Thousands of keys: they do not flash all together, and one more among them does.
void TestALongList() {
  Filmed film;
  Item* camera = film.doc.EditItem(film.camera, "Many keys");
  camera->keys.clear();
  camera->views.clear();
  for (int i = 0; i < 5000; ++i) {
    camera->keys.push_back(i * 2);
    camera->views.push_back(ViewAt(static_cast<float>(i)));
  }
  film.doc.EditShot("Length")->length = 10000;
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(!film.Lit(2) && !film.Lit(9998));
  for (const WatchedKeys& watched : KeysToWatch(film.doc.shot())) CHECK(watched.held.size() <= KeyWatch::kMostHeld);
  film.Key(9001, 1);
  film.watch.Follow(film.doc, kFrame, true);
  CHECK(film.Lit(9001) && !film.Lit(9002));
}

// A camera made from a recording takes no keys.
void TestARecordedCameraIsLeftOut() {
  Shot shot;
  Item camera;
  camera.id = 7;
  camera.kind = ItemKind::Camera;
  camera.played.resize(3);
  shot.items.push_back(std::move(camera));
  for (const WatchedKeys& watched : KeysToWatch(shot)) CHECK(watched.list != TrackKeyList(7));
}

}  // namespace

int main() {
  TestSizes();
  TestEase();
  TestFlash();
  TestAKeyAddedAndUpdated();
  TestWhatIsNoNewKey();
  TestAnUndoWithAChangeAfterIt();
  TestAnotherFilm();
  TestOneFlashForAGesture();
  TestADragInTimeAndValue();
  TestStepsWithoutAPause();
  TestGaitAndSpeed();
  TestALightAndAPose();
  TestQuietWhenAskedAndAfterALongFrame();
  TestALongList();
  TestARecordedCameraIsLeftOut();
  return test::Finish("key_flash_tests");
}
