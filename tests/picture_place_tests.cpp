// Recordings whose picture is elsewhere than the person's character.

#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/picture_place.h"
#include "core/recorded_scene.h"
#include "core/recording.h"

using namespace gta6d;

namespace {

constexpr double kRate = 60.0;

BodySample Body(double seconds, float x, float z) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {x, 2, z};
  return sample;
}

OtherSample Seen(double seconds, float x, float z) {
  OtherSample sample;
  sample.body = Body(seconds, x, z);
  return sample;
}

PlayedView View(double frame, float x, float z) {
  PlayedView view;
  view.frame = frame;
  view.position[0] = x;
  view.position[1] = 3;
  view.position[2] = z;
  return view;
}

void ThePathIsThePicturesWhileThatIsElsewhere() {
  std::vector<BodySample> path;
  std::vector<PlayedView> views;
  for (int i = 0; i < 40; ++i) {
    path.push_back(Body(i * 0.1, 0, 0));
    views.push_back(i < 20 ? View(i * 0.1 - 0.02, 4, 0) : View(i * 0.1 - 0.02, 700, 50));
  }
  const std::vector<BodySample> seen = WhereItWasSeen(path, views);
  CHECK(seen.size() == path.size());
  CHECK(seen[10].place[0] == 0 && seen[10].place[1] == 2);   // the camera behind them is no other place
  CHECK(seen[30].place[0] == 700 && seen[30].place[2] == 50);
  CHECK(seen[30].seconds == path[30].seconds);
  CHECK(WhereItWasSeen(path, {}).size() == path.size());
  CHECK(WhereItWasSeen({}, views).empty());
}

void TwoAtTheSameTimeAreTwo() {
  std::vector<OtherSample> played, beside, later;
  for (int i = 0; i < 300; ++i) {
    played.push_back(Seen(i / kRate, 0, 0));
    if (i >= 60 && i < 240) beside.push_back(Seen(i / kRate, 700, 0));
  }
  for (int i = 300; i < 500; ++i) later.push_back(Seen(i / kRate, 5, 0));
  CHECK(std::fabs(SeenTogether(played, beside) - 179 / kRate) < 1e-6);
  CHECK(SeenTogether(played, beside) >= kTwoPeopleFrom);
  CHECK(SeenTogether(played, later) == 0);   // made anew: the same one
  CHECK(SeenTogether({}, beside) == 0 && SeenTogether(played, {}) == 0);
}

// The street round the character has more people than there is room for; the one in the picture comes into the film.
void WhoIsInThePictureComesIntoTheFilm() {
  Recording recording;
  recording.seconds = 5;
  for (int i = 0; i <= 50; ++i) {
    recording.body.push_back(Body(i * 0.1, 0, 0));
    recording.views.push_back(View(i * 0.1, 700, 0));
  }
  const auto someone = [&](const std::string& name, int key, float x) {
    OtherTrack track;
    track.kit = "a_f_y_aa_hiphop_casual_mixed_mid_00";
    track.name = name;
    track.key = key;
    for (int i = 0; i <= 50; ++i) track.samples.push_back(Seen(i * 0.1, x + static_cast<float>(i) * 0.1f, 0));
    recording.others.push_back(track);
  };
  for (int i = 0; i < 80; ++i) someone("Passer-by " + std::to_string(i + 1), i, 20.0f + static_cast<float>(i) * 0.2f);
  someone("In the scene", 200, 705);
  Film film;
  film.shots.resize(1);
  Document doc(film);
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_01", "Jason", "", recording, {}, {});
  CHECK(made.item != 0);
  bool there = false;
  for (const Item& item : doc.shot().items) there = there || item.name == "In the scene";
  CHECK(there);
}

// The picture goes elsewhere at the end only, and the recorder's clock is not the recording's: who was beside the person
// before comes into the film, however many are where it ended.
void WhoWasThereBeforeThePictureWentComesToo() {
  Recording recording;
  recording.seconds = 5;
  for (int i = 0; i <= 50; ++i) {
    recording.body.push_back(Body(500 + i * 0.1, 0, 0));
    recording.views.push_back(View(i * 0.1, i < 42 ? 0.0f : 700.0f, 0));
  }
  const auto someone = [&](const std::string& name, int key, float x) {
    OtherTrack track;
    track.kit = "a_f_y_aa_hiphop_casual_mixed_mid_00";
    track.name = name;
    track.key = key;
    for (int i = 0; i <= 50; ++i) track.samples.push_back(Seen(i * 0.1, x + static_cast<float>(i) * 0.1f, 0));
    recording.others.push_back(track);
  };
  for (int i = 0; i < 80; ++i) someone("Passer-by " + std::to_string(i + 1), i, 700.0f + static_cast<float>(i) * 0.2f);
  someone("Beside them", 200, 3);
  Film film;
  film.shots.resize(1);
  Document doc(film);
  CHECK(AddRecordedWalk(&doc, 0, "player_story000_01", "Jason", "", recording, {}, {}).item != 0);
  bool there = false;
  for (const Item& item : doc.shot().items) there = there || item.name == "Beside them";
  CHECK(there);
}

}  // namespace

int main() {
  ThePathIsThePicturesWhileThatIsElsewhere();
  TwoAtTheSameTimeAreTwo();
  WhoIsInThePictureComesIntoTheFilm();
  WhoWasThereBeforeThePictureWentComesToo();
  return test::Finish("picture_place_tests");
}
