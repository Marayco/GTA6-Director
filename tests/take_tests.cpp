#include <cmath>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/take.h"

using namespace gta6d;

namespace {

TakeSample Sample(double seconds, float x, float y, float z, float yaw = 0, float pitch = 0, float roll = 0,
                  float fov = 55) {
  TakeSample sample;
  sample.seconds = seconds;
  sample.pose.position[0] = x;
  sample.pose.position[1] = y;
  sample.pose.position[2] = z;
  sample.pose.yaw = yaw;
  sample.pose.pitch = pitch;
  sample.pose.roll = roll;
  sample.fov = fov;
  return sample;
}

void TestTakesAreNamedInTurn() {
  Document doc(GameFilm());
  CHECK(NextTakeName(doc.shot()) == "Take 1");
  doc.AddItem(ItemKind::Camera, "Take 1");
  doc.AddItem(ItemKind::Camera, "Take 4");
  doc.AddItem(ItemKind::Camera, "Taken");
  CHECK(NextTakeName(doc.shot()) == "Take 5");
  // An actor's takes (his walks that are takes) count with the cameras'.
  const int actor = doc.AddItem(ItemKind::Actor, "Actor 1");
  Walk take;
  take.name = "Take 7";
  take.take = {BodyKey{}, BodyKey{1.0f, {}, 0}};
  doc.EditItem(actor, "test")->walks = {take};
  CHECK(NextTakeName(doc.shot()) == "Take 8");
}

void TestATakeBecomesACameraInOneUndoStep() {
  Document doc(GameFilm());
  doc.SetPlayhead(200);
  const int length = doc.shot().length;
  const size_t items = doc.shot().items.size();
  std::vector<TakeKey> keys(3);
  keys[0].frame = 0;
  keys[1].frame = 400;
  keys[2].frame = 900;   // past the film's end
  keys[2].pose.position[0] = 7;
  const int id = AddTake(&doc, "Take 1", keys, 15.0);
  const Item* take = doc.selected();
  CHECK(id > 0 && take && take->id == id && take->kind == ItemKind::Camera && take->name == "Take 1");
  CHECK(take && take->keys == std::vector<int>({0, 400, 900}) && take->views.size() == 3);
  CHECK(take && take->views.size() == 3 && take->views[2].position[0] == 7);
  CHECK(take && !take->detail.empty());
  CHECK(doc.shot().length == 901);
  CHECK(doc.playhead() == 0 && !doc.playing());
  CHECK(ViewCamera(doc.shot(), doc.selected_id()) == take);
  CHECK(doc.Undo());
  CHECK(doc.shot().items.size() == items && doc.shot().length == length);
  CHECK(!doc.CanUndo());
}

void TestATakeWithNoKeysIsNotAdded() {
  Document doc(GameFilm());
  const size_t items = doc.shot().items.size();
  CHECK(AddTake(&doc, "Take 1", {}, 0) == 0);
  CHECK(doc.shot().items.size() == items && !doc.CanUndo());
}

// The game's camera moves 30 times a second; frames are shown about 140 times. The repeats are
// left out, so the take moves on smoothly between the views where the camera moved.
void TestTheRecorderLeavesOutTheGamesRepeats() {
  TakeRecorder recorder;
  for (int frame = 0; frame <= 140; ++frame) {
    const double seconds = frame / 140.0;
    const int tick = static_cast<int>(seconds * 30);   // the camera's own step
    recorder.Add(Sample(seconds, tick * 0.05f, 0, 0));   // walking, 1.5 m/s
  }
  CHECK(recorder.seconds() > 0.99 && recorder.seconds() < 1.01);
  const std::vector<TakeSample> samples = recorder.Finish();
  CHECK(samples.size() >= 30 && samples.size() <= 33);
  for (size_t i = 1; i + 1 < samples.size(); ++i) CHECK(samples[i].pose.position[0] != samples[i - 1].pose.position[0]);
}

// A view held still for a while was held: the take stands still there, and does not drift
// slowly towards where the camera went next.
void TestTheRecorderKeepsAHold() {
  TakeRecorder recorder;
  for (int frame = 0; frame <= 140; ++frame) recorder.Add(Sample(frame / 140.0, frame / 140.0f, 0, 0));
  for (int frame = 141; frame <= 420; ++frame) recorder.Add(Sample(frame / 140.0, 1, 0, 0));   // two seconds still
  recorder.Add(Sample(421 / 140.0, 1.01f, 0, 0));
  const std::vector<TakeSample> samples = recorder.Finish();
  bool held_to_the_end = false;
  for (const TakeSample& sample : samples) {
    held_to_the_end = held_to_the_end || (sample.pose.position[0] == 1 && sample.seconds > 2.9);
  }
  CHECK(held_to_the_end);
}

// A take that ends on a hold ends where it stopped, at the time it stopped.
void TestTheRecorderEndsWithTheLastView() {
  TakeRecorder recorder;
  recorder.Add(Sample(10.0, 0, 0, 0));
  recorder.Add(Sample(10.5, 1, 0, 0));
  recorder.Add(Sample(11.0, 1, 0, 0));
  recorder.Add(Sample(12.0, 1, 0, 0));
  CHECK(recorder.seconds() > 1.99 && recorder.seconds() < 2.01);
  const std::vector<TakeSample> samples = recorder.Finish();
  CHECK(samples.size() == 3 && samples.back().seconds == 12.0);
  CHECK(recorder.Finish().empty());   // finished, it starts again empty
  CHECK(recorder.seconds() == 0);
}

// The time on the recording badge: minutes, seconds and tenths, hours once there are any.
void TestTheTakeClock() {
  CHECK(TakeClock(0) == "00:00.0");
  CHECK(TakeClock(12.46) == "00:12.4");
  CHECK(TakeClock(59.99) == "00:59.9");
  CHECK(TakeClock(61.0) == "01:01.0");
  CHECK(TakeClock(3600 + 62.5) == "1:01:02.5");
  CHECK(TakeClock(-3) == "00:00.0");
}

}  // namespace

int main() {
  TestTheTakeClock();
  TestTheRecorderLeavesOutTheGamesRepeats();
  TestTheRecorderKeepsAHold();
  TestTheRecorderEndsWithTheLastView();
  TestTakesAreNamedInTurn();
  TestATakeBecomesACameraInOneUndoStep();
  TestATakeWithNoKeysIsNotAdded();
  return test::Finish("take_tests");
}
