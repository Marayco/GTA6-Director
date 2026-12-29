// Where the game cleared the scene while a recording ran (core/wipes.h), and that nobody of before lies or stands in the film after it.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/away.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/take_gun.h"
#include "core/trim.h"
#include "core/walk_plan.h"
#include "core/wipes.h"

using namespace gta6d;

namespace {

constexpr char kStreet[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";

// Ten ticks a second from one second up to another, at one place.
std::vector<BodySample> Stands(double from, double until, float x, float z) {
  std::vector<BodySample> way;
  for (int i = 0; from + i / 10.0 <= until + 1e-9; ++i) {
    BodySample sample;
    sample.seconds = from + i / 10.0;
    sample.place = {x, 2, z};
    way.push_back(sample);
  }
  if (way.back().seconds < until - 1e-9) {
    way.push_back(way.back());
    way.back().seconds = until;
  }
  return way;
}
OtherTrack Track(int key, const std::vector<BodySample>& way) {
  OtherTrack track;
  track.key = key;
  track.kit = kStreet;
  track.name = "Passer-by " + std::to_string(key);
  for (const BodySample& sample : way) {
    OtherSample one;
    one.body = sample;
    track.samples.push_back(one);
  }
  return track;
}
OtherTrack Dead(int key, double died, double until, float x, float z) {
  OtherTrack track = Track(key, Stands(0, until, x, z));
  track.died = died;
  track.fought = true;
  return track;
}
OtherTrack Parked(int key, double from, double until, float x, float z) {
  OtherTrack track = Track(key, Stands(from, until, x, z));
  track.vehicle = true;
  track.kit = "Vehicles/Sedans/allander/Allander";
  track.name = "Allander " + std::to_string(key);
  return track;
}
// The person at (100, 200); set back to there `at` a second, after they had been at (500, 200) from `left` on.
std::vector<BodySample> SetBackAt(double at, double left, double seconds) {
  std::vector<BodySample> way = Stands(0, seconds, 100, 200);
  for (BodySample& sample : way) {
    if (sample.seconds > left && sample.seconds < at) sample.place[0] = 100 + static_cast<float>(std::min(400.0, (sample.seconds - left) * 10));
    if (sample.seconds >= at) sample.place[0] = 100.9f;
  }
  return way;
}
// Of `of` people `ended` are last seen within a sixth of a second at `at`, the others at the end.
std::vector<OtherTrack> People(int ended, int of, double at, double seconds) {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < of; ++i) {
    const double until = i < ended ? at - 0.16 * (i % 5) / 4 : seconds;
    tracks.push_back(Track(i, Stands(0, until, 110 + static_cast<float>(i % 7), 200 + static_cast<float>(i / 7))));
  }
  return tracks;
}

void OneWipeEach() {
  struct Seen {
    int ended, of;
    double at;
  };
  for (const Seen& one : {Seen{36, 37, 95.2}, Seen{46, 48, 163.9}, Seen{36, 36, 34.0}, Seen{28, 28, 571.17}, Seen{4, 6, 2.3}}) {
    const double seconds = one.at + 14.2;
    const std::vector<Wipe> wipes = WipesOf(People(one.ended, one.of, one.at, seconds), Stands(0, seconds, 100, 200), seconds);
    CHECK(wipes.size() == 1);
    if (wipes.size() != 1) continue;
    CHECK(wipes[0].ended == one.ended && wipes[0].of == one.of && !wipes[0].restart());
    CHECK(std::fabs(wipes[0].until - one.at) < 1e-6 && wipes[0].from >= one.at - 0.17);
  }
  const std::vector<BodySample> way = Stands(0, 110, 100, 200);
  CHECK(WipesOf(People(3, 3, 95, 110), way, 110).empty());
  CHECK(WipesOf(People(5, 11, 95, 110), way, 110).empty());   // most of them went on
  CHECK(WipesOf(People(20, 20, 110, 110), way, 110).empty() && WipesOf({}, way, 110).empty());
  // Ten a few seconds apart went one by one.
  std::vector<OtherTrack> one_by_one;
  for (int i = 0; i < 10; ++i) one_by_one.push_back(Track(i, Stands(0, 90 + i * 0.5, 110, 200)));
  CHECK(WipesOf(one_by_one, way, 110).empty());
  // The game was at rest in its menu before the recording was ended: nobody was seen any more, the person neither.
  CHECK(WipesOf(People(20, 20, 95, 110), Stands(0, 95, 100, 200), 110).empty());
  // The one the person plays ended with them, and the other lead goes on.
  std::vector<OtherTrack> with = People(20, 20, 95, 110);
  with.push_back(Track(90, Stands(0, 110, 100, 210)));
  with.back().with = true;
  CHECK(WipesOf(with, Stands(0, 95, 100, 200), 110).size() == 1);
  // Vehicles and animals are not asked.
  std::vector<OtherTrack> others = People(4, 4, 95, 110);
  others[0].animal = others[1].vehicle = true;
  CHECK(WipesOf(others, way, 110).empty());
}

// It is another try when the lead is back where they were before, and only then.
void AnotherTry() {
  const std::vector<OtherTrack> tracks = People(28, 28, 95.2, 110);
  const auto back = [&](const std::vector<BodySample>& way, const std::vector<OtherTrack>& all) {
    const std::vector<Wipe> wipes = WipesOf(all, way, 110);
    CHECK(wipes.size() == 1);
    return wipes.empty() ? -2.0f : wipes[0].back;
  };
  CHECK(std::fabs(back(SetBackAt(95.3, 30, 110), tracks) - 399.1f) < 0.5f);
  std::vector<BodySample> shuffled = SetBackAt(95.3, 30, 110);   // a way has the ticks on foot first
  std::rotate(shuffled.begin(), shuffled.begin() + 500, shuffled.end());
  CHECK(back(shuffled, tracks) > 0);
  CHECK(back(SetBackAt(97.0, 30, 110), tracks) < 0);     // not then
  CHECK(back(Stands(0, 110, 100, 200), tracks) < 0);
  // A scene's cut takes them to where they never were.
  std::vector<BodySample> cut = Stands(0, 110, 100, 200);
  for (BodySample& sample : cut) sample.place[0] += sample.seconds >= 95.3 ? 300.0f : static_cast<float>(sample.seconds) * 0.5f;
  CHECK(back(cut, tracks) < 0);
  // So near it is a scene that has them in another corner of the room.
  cut = Stands(0, 110, 100, 200);
  for (BodySample& sample : cut) sample.place[0] += sample.seconds > 50 && sample.seconds < 95.3 ? 15.0f : 0.0f;
  CHECK(back(cut, tracks) < 0);
  // The person had gone over to the other lead: it is they who are set back.
  std::vector<OtherTrack> with = tracks;
  with.push_back(Track(90, SetBackAt(95.3, 30, 110)));
  with.back().with = true;
  CHECK(back(Stands(0, 110, 100, 200), with) < 0);   // somebody who came along
  with.back().kit = "player_story000_01";
  CHECK(back(Stands(0, 110, 100, 200), with) > 0);
}

const Item* Find(const Shot& shot, int id) {
  for (const Item& item : shot.items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}
Recorded Walked(Document* doc, const Recording& recording) {
  return AddRecordedWalk(doc, 0, "player_story000_00", "You", "Lucia", recording, MeasuredGaits());
}
bool There(const Shot& shot, int fps, int id, double second) {
  const Item* item = Find(shot, id);
  CHECK(item);
  return item && InScene(shot, *item, second * fps, fps, MeasuredGaits());
}

// Three who had died and four who lived, last seen at 95.2 s: nobody lies there after that, in a film that is longer neither.
void TheDeadAreGoneWithIt() {
  Recording recording;
  recording.seconds = 109.4;
  recording.body = Stands(0, 109.4, 100, 200);
  for (int i = 0; i < 3; ++i) recording.others.push_back(Dead(i, 60 + i, 95.2 - i * 0.05, 112 + static_cast<float>(i) * 3, 205));
  for (int i = 0; i < 4; ++i) recording.others.push_back(Track(10 + i, Stands(0, 95.2, 112 + static_cast<float>(i) * 3, 210)));
  recording.others.push_back(Dead(20, 40, 62, 130, 200));   // the recorder let this one go for somebody nearer
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Recorded made = Walked(&doc, recording);
  CHECK(made.wipes.size() == 1 && made.wipes[0].ended == 7);
  Shot shot = doc.shot();
  shot.length = 250 * fps;
  for (int i = 0; i < 3; ++i) {
    const int id = made.Of(i);
    CHECK(There(shot, fps, id, 50) && There(shot, fps, id, 94) && !There(shot, fps, id, 96) && !There(shot, fps, id, 109) && !There(shot, fps, id, 200));
  }
  CHECK(There(shot, fps, made.Of(20), 61) && There(shot, fps, made.Of(20), 96) && There(shot, fps, made.Of(20), 200));

  // It stays as it is in the file, moved in time, and cut.
  Film film = doc.film();
  film.shots = {shot};
  Film again;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &again, &error));
  CHECK(There(again.shots[0], fps, made.Of(0), 94) && !There(again.shots[0], fps, made.Of(0), 96) && !There(again.shots[0], fps, made.Of(0), 200));
  for (Item& item : shot.items) {
    if (item.id == made.Of(0)) CHECK(ShiftWithGun(&item, 2 * fps, fps) == 2 * fps);
  }
  CHECK(There(shot, fps, made.Of(0), 96) && !There(shot, fps, made.Of(0), 98) && !There(shot, fps, made.Of(0), 249));
  CHECK(TrimShot(&again.shots[0], 80 * fps, 100 * fps, fps, MeasuredGaits()));
  again.shots[0].length = 250 * fps;
  CHECK(There(again.shots[0], fps, made.Of(0), 14) && !There(again.shots[0], fps, made.Of(0), 16) && !There(again.shots[0], fps, made.Of(0), 200));

  // Two who were last seen at other times lie there still.
  Recording quiet = recording;
  quiet.others.erase(quiet.others.begin() + 2, quiet.others.end());
  quiet.others[1] = Dead(1, 61, 80, 115, 205);
  Document alone(GameFilm());
  const Recorded both = Walked(&alone, quiet);
  CHECK(both.wipes.empty());
  for (const int key : {0, 1}) CHECK(There(alone.shot(), fps, both.Of(key), 109) && There(alone.shot(), fps, both.Of(key), 96));
}

// After another try nobody lies there who had died before, and was out of sight when it began.
void NorInAnotherTry() {
  Recording recording;
  recording.seconds = 109.4;
  recording.body = SetBackAt(95.3, 30, 109.4);
  recording.others = People(6, 6, 95.2, 109.4);
  recording.others.push_back(Dead(20, 20, 25, 130, 200));
  recording.others.push_back(Dead(21, 100, 109.4, 130, 220));   // and who dies in it does
  recording.others.back().samples.erase(recording.others.back().samples.begin(), recording.others.back().samples.begin() + 970);
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Recorded made = Walked(&doc, recording);
  CHECK(made.wipes.size() == 1 && made.wipes[0].restart());
  CHECK(There(doc.shot(), fps, made.Of(20), 24) && There(doc.shot(), fps, made.Of(20), 94) && !There(doc.shot(), fps, made.Of(20), 96));
  CHECK(There(doc.shot(), fps, made.Of(21), 101) && There(doc.shot(), fps, made.Of(21), 109));
}

// A parked car and somebody who stood, lost sight of with all the others, do not stand on; by themselves they do.
void NobodyStandsOn() {
  for (const bool wiped : {true, false}) {
    Recording recording;
    recording.seconds = 109.4;
    recording.body = Stands(0, 109.4, 100, 200);
    if (wiped) recording.others = People(6, 6, 95.2, 109.4);
    recording.others.push_back(Parked(30, 0, 95.2, 112, 190));
    recording.others.push_back(Track(31, Stands(0, 95.2, 150, 200)));
    recording.others.push_back(Parked(32, 0, 50, 88, 190));   // gone from sight long before
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    const Recorded made = Walked(&doc, recording);
    CHECK(made.wipes.size() == (wiped ? 1u : 0u));
    for (const int key : {30, 31}) CHECK(There(doc.shot(), fps, made.Of(key), 95) && There(doc.shot(), fps, made.Of(key), 97) == !wiped);
    CHECK(There(doc.shot(), fps, made.Of(32), 109));
  }
}

// What stood there in the first try is not in the second, nor what stands in the second in the first.
void EachTryHasItsOwn() {
  Recording recording;
  recording.seconds = 109.4;
  recording.body = SetBackAt(95.3, 30, 109.4);
  recording.others = People(6, 6, 95.2, 109.4);
  recording.others.push_back(Parked(30, 0, 40, 112, 170));
  recording.others.push_back(Parked(31, 98, 109.4, 112, 240));
  recording.others.push_back(Track(32, Stands(100, 109.4, 160, 170)));
  recording.others.push_back(Parked(33, 100, 109.4, 90, 170));   // somebody got into this one then
  recording.others.back().stood = true;
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Recorded made = Walked(&doc, recording);
  const auto there = [&](int key, double second) { return There(doc.shot(), fps, made.Of(key), second); };
  CHECK(there(30, 10) && there(30, 90) && !there(30, 97) && !there(30, 109));
  for (const int key : {31, 33}) CHECK(!there(key, 0) && !there(key, 90) && there(key, 97) && there(key, 109));
  CHECK(!there(32, 50) && !there(32, 94) && there(32, 97) && there(32, 108));
}

// One who died lies there as long as the game had them, when it took them alone, and to the end when the recorder let them go.
void TheDeadAreGoneWhenTheGameTookThem() {
  OtherTrack dead = Dead(30, 10, 40, 105, 200);
  CHECK(LayUntil(dead, {}, 110) < 0);
  dead.taken = true;
  CHECK(std::fabs(LayUntil(dead, {}, 110) - 40) < 1e-6);
  CHECK(LayUntil(dead, {}, 40.4) < 0 && LayUntil(OtherTrack{}, {}, 110) < 0);   // at the recording's end everybody is seen last
  Recording recording;
  recording.seconds = 110;
  recording.body = Stands(0, 110, 100, 200);
  recording.others = {dead, Dead(31, 10, 40, 108, 200), Dead(32, 10, 109.8, 111, 200)};
  recording.others[2].taken = true;
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const Recorded made = Walked(&doc, recording);
  const auto there = [&](int key, double second) { return There(doc.shot(), fps, made.Of(key), second); };
  CHECK(there(30, 5) && there(30, 39) && !there(30, 41) && !there(30, 109));
  for (const int key : {31, 32}) CHECK(there(key, 5) && there(key, 41) && there(key, 109));
}

}  // namespace

int main() {
  TheDeadAreGoneWhenTheGameTookThem();
  OneWipeEach();
  AnotherTry();
  TheDeadAreGoneWithIt();
  NorInAnotherTry();
  NobodyStandsOn();
  EachTryHasItsOwn();
  return test::Finish("wipes_tests");
}
