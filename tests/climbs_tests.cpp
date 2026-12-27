#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/climbs.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recording.h"
#include "core/trim.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr char kRun150[] = "gameplay@traversal@generic@climb_up@wall@normal@stand@high_a@enter@run@150";

BodySample At(double seconds, float x, float y, float z) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {x, y, z};
  return sample;
}

// The person runs along +x at `speed` for two seconds (from the clock's 50 s), then climbs for 1.8 s, the feet `rise`
// higher at its middle and `end_rise` at its end, then walks on a second.
std::vector<BodySample> AClimb(float speed, float rise, float end_rise) {
  std::vector<BodySample> samples;
  for (int k = 0; k <= 30 * 5; ++k) {
    const double t = k / 30.0;
    BodySample sample;
    if (t < 2.0) {
      sample = At(50.0 + t, static_cast<float>(t) * speed, 4.0f, 7.0f);
    } else if (t < 3.8) {
      const float f = static_cast<float>((t - 2.0) / 1.8);
      const float up = f < 0.5f ? rise * f * 2 : rise + (end_rise - rise) * (f - 0.5f) * 2;
      sample = At(50.0 + t, 2.0f * speed + f * 0.8f, 4.0f + up, 7.0f);
      sample.climbing = true;
    } else {
      sample = At(50.0 + t, 2.0f * speed + 0.8f + static_cast<float>(t - 3.8) * 1.2f, 4.0f + end_rise, 7.0f);
    }
    samples.push_back(sample);
  }
  return samples;
}

// A recording's climb is where the person climbed,
// with a clip of the game's. Fails if the climb is missed, begins or ends elsewhere, or has the wrong clip.
void TestAClimbIsWhereThePersonClimbed() {
  CHECK(FindClimbClip(kRun150, "enter_fwd_rf_0") >= 0);
  const std::vector<WalkClimb> climbs = ClimbsOfBody(AClimb(4.0f, 1.33f, 1.33f));
  CHECK(climbs.size() == 1);
  if (climbs.size() != 1) return;
  CHECK(std::fabs(climbs[0].from - 2.0f) < 0.02f);
  CHECK(std::fabs(climbs[0].until - 3.8f) < 0.04f);
  CHECK(climbs[0].dict == kRun150 && climbs[0].clip == "enter_fwd_rf_0");
  CHECK(ClimbAt(climbs, 1.99) == -1 && ClimbAt(climbs, 2.05) == 0 && ClimbAt(climbs, 3.7) == 0 && ClimbAt(climbs, 3.9) == -1);
}

// A climb gets the game's clip for how high and how fast it went (which one the character played is not to be read):
// a run up 1.3 m, a climb from standing up 2 m, a run up a metre, a vault over 1 m, and nothing for a step. Fails if a
// pick is not one of the game's clips, or is the wrong kind.
void TestAClimbGetsTheClipForItsRise() {
  const auto picked = [](float speed, float rise, float end_rise) {
    const std::vector<WalkClimb> climbs = ClimbsOfBody(AClimb(speed, rise, end_rise));
    return climbs.empty() ? std::string() : climbs[0].dict + " " + climbs[0].clip;
  };
  const std::string p = kClimbDictPrefix;
  CHECK(picked(4.0f, 1.33f, 1.33f) == std::string(kRun150) + " enter_fwd_rf_0");
  CHECK(picked(0.0f, 2.0f, 2.0f) == p + "climb_up@wall@normal@stand@high_a@enter@idle@200 enter_fwd_0");
  CHECK(picked(4.0f, 1.0f, 1.0f) == p + "climb_up@wall@normal@stand@low_a@enter@run@100 enter_fwd_rf_0");
  CHECK(picked(2.0f, 1.0f, 0.1f) == p + "climb_over@wall@normal@stand@safety_a@enter@walk@125_200@125 enter_fwd_rf_0");
  CHECK(picked(4.0f, 0.3f, 0.3f).empty());
  // Every pick is a clip of the list.
  for (const float speed : {0.0f, 2.0f, 5.0f}) {
    for (const float rise : {0.6f, 1.0f, 1.5f, 2.0f, 2.6f, 3.3f, 4.0f}) {
      for (const bool over : {false, true}) CHECK(PickClimbClip(rise, speed, over) >= 0);
    }
  }
}

// A film that plays through a climb goes on in it; one that goes round, or whose playhead is moved, is elsewhere in it.
void TestAClimbIsLeftByAMoveOfTheFilm() {
  CHECK(!ClimbPutElsewhere(2.0, 2.0));
  CHECK(!ClimbPutElsewhere(2.0, 2.033) && !ClimbPutElsewhere(2.0, 2.2));
  CHECK(ClimbPutElsewhere(3.5, 2.0) && ClimbPutElsewhere(2.1, 2.0));
  CHECK(ClimbPutElsewhere(2.0, 3.5));
}

// None is noted for a climb already under way when the recording began, for no samples, or for samples out of order.
// Fails if one is made of them.
void TestNoClimbFromHalfAClimb() {
  std::vector<BodySample> begun = AClimb(4.0f, 1.33f, 1.33f);
  for (size_t i = 0; i < 70; ++i) begun[i].climbing = true;
  CHECK(ClimbsOfBody(begun).empty());
  CHECK(ClimbsOfBody({}).empty());
  std::vector<BodySample> back = AClimb(4.0f, 1.33f, 1.33f);
  for (BodySample& sample : back) sample.seconds = 100.0 - sample.seconds;   // each before the one before
  CHECK(ClimbsOfBody(back).empty());
}

// The list is the game's: each clip once, each of some length, each found by its names.
void TestTheListIsTheGames() {
  const std::vector<ClimbClip>& clips = ClimbClips();
  CHECK(clips.size() == 825);
  for (size_t i = 0; i < clips.size(); ++i) {
    CHECK(clips[i].seconds > 0.0f && clips[i].seconds < 20.0f);
    CHECK(FindClimbClip(ClimbDictName(clips[i]), clips[i].clip) == static_cast<int>(i));
  }
  CHECK(FindClimbClip("climb_up@wall@normal@stand@high_a@enter@run@150", "enter_fwd_rf_0") == -1);   // no prefix
}

// A take cut (core/trim.h) keeps the climbs that begin inside it, on its own clock. Fails if one before the cut is
// kept, or one is not moved.
void TestACutTakeKeepsItsClimbs() {
  WalkClimb a{1.0f, 2.0f, kRun150, "enter_fwd_rf_0"};
  WalkClimb b{4.0f, 5.5f, kRun150, "enter_fwd_rf_0"};
  const std::vector<WalkClimb> cut = CutClimbs({a, b}, 1.5, 5.0);
  CHECK(cut.size() == 1);
  if (cut.size() == 1) CHECK(std::fabs(cut[0].from - 2.5f) < 1e-5f && std::fabs(cut[0].until - 3.5f) < 1e-5f);
  CHECK(CutClimbs({a, b}, 0.0, 10.0).size() == 2);
}

// A recording on foot keeps its climbs with its walk, and so does a saved film; a file's climb out of the take, out
// of order or without a clip is left out, and a film with none writes none. Fails if the walk loses a climb, or a bad
// one is read.
void TestARecordedWalkKeepsItsClimbs() {
  Document doc(GameFilm());
  Recording walked;
  walked.body = AClimb(4.0f, 1.33f, 1.33f);
  walked.seconds = 5.0;
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", walked, MeasuredGaits());
  const Item* you = nullptr;
  for (const Item& item : doc.shot().items) {
    if (item.id == made.item) you = &item;
  }
  CHECK(you && you->walks.size() == 1 && you->walks[0].climbs.size() == 1);
  Film film = doc.film();
  const WalkClimb good{2.0f, 3.8f, kRun150, "enter_fwd_rf_0"};
  for (Item& item : film.shots[0].items) {
    if (item.id != made.item || item.walks.empty()) continue;
    item.walks[0].climbs = {good, WalkClimb{3.0f, 3.5f, kRun150, "enter_fwd_rf_0"}, WalkClimb{4.0f, 4.5f, kRun150, ""},
                            WalkClimb{4.0f, 99.0f, kRun150, "enter_fwd_rf_0"}, WalkClimb{4.2f, 4.6f, kRun150, "enter_fwd_rf_0"}};
  }
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &read, &error));
  const Item* again = nullptr;
  for (const Item& item : read.shots[0].items) {
    if (item.id == made.item) again = &item;
  }
  CHECK(again && again->walks.size() == 1 && again->walks[0].climbs.size() == 2);
  if (again && again->walks.size() == 1 && again->walks[0].climbs.size() == 2) {
    CHECK(again->walks[0].climbs[0] == good);
    CHECK(std::fabs(again->walks[0].climbs[1].from - 4.2f) < 1e-4f);
  }
  CHECK(FilmToText(GameFilm()).find("climbs") == std::string::npos);
}

}  // namespace

int main() {
  TestAClimbIsWhereThePersonClimbed();
  TestAClimbGetsTheClipForItsRise();
  TestAClimbIsLeftByAMoveOfTheFilm();
  TestNoClimbFromHalfAClimb();
  TestTheListIsTheGames();
  TestACutTakeKeepsItsClimbs();
  TestARecordedWalkKeepsItsClimbs();
  return test::Finish("climbs_tests");
}
