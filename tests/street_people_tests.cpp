// The people around a recording in the film made of it (core/recorded_scene.h, core/stood_on.h): who comes into it when there are
// more than a film has, and when each of them is in the scene.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/actor_copy.h"
#include "core/away.h"
#include "core/body_play.h"
#include "core/car_perch.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/ride.h"
#include "core/stood_on.h"
#include "core/trim.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr char kStreet[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";
constexpr char kFile[] = "0123456789abcdef";
constexpr int kThatCar = 91;

BodySample Body(double seconds, float x, float z, float y = 2) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {x, y, z};
  return sample;
}
// Ticks from one second up to, not including, another, ten a second, going along x at `speed`.
std::vector<BodySample> Way(double from, double until, float x, float z, float speed = 0) {
  std::vector<BodySample> way;
  for (int i = 0; from + i / 10.0 < until - 1e-9; ++i) way.push_back(Body(from + i / 10.0, x + static_cast<float>(i) / 10.0f * speed, z));
  return way;
}
void OnFoot(OtherTrack* track, double from, double until, float x, float z, float speed = 0) {
  for (const BodySample& sample : Way(from, until, x, z, speed)) {
    OtherSample one;
    one.body = sample;
    track->samples.push_back(one);
  }
}
OtherTrack Someone(int key, const std::string& name = "Passer-by") {
  OtherTrack track;
  track.key = key;
  track.kit = kStreet;
  track.name = name;
  return track;
}
OtherTrack Standing(int key, double from, double until, float x, float z) {
  OtherTrack track = Someone(key);
  OnFoot(&track, from, until, x, z);
  return track;
}
bool Has(const std::vector<KeptOther>& kept, int key) {
  return std::any_of(kept.begin(), kept.end(), [&](const KeptOther& one) { return one.track->key == key; });
}
int From(const std::vector<KeptOther>& kept, int first, int last) {
  return static_cast<int>(std::count_if(kept.begin(), kept.end(), [&](const KeptOther& one) {
    return one.track->key >= first && one.track->key <= last;
  }));
}

const Item* Named(const Document& doc, const std::string& name) {
  for (const Item& item : doc.shot().items) {
    if (item.name == name) return &item;
  }
  return nullptr;
}
Document OpenedAgain(const Document& doc) {
  Film film;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &film, &error));
  return Document(film);
}
// The person at (100, 200) up to `leaves`, then 200 m away.
Recording AtThePlace(double seconds, double leaves = 1e9) {
  Recording recording;
  recording.seconds = seconds;
  recording.body = Way(0, seconds, 100, 200);
  for (BodySample& sample : recording.body) {
    if (sample.seconds >= leaves) sample.place[0] += 200;
  }
  return recording;
}
Recorded Walked(Document* doc, const Recording& recording) {
  return AddRecordedWalk(doc, 0, "player_story000_01", "You", "Jason", recording, MeasuredGaits());
}
bool There(const Document& doc, const std::string& name, double second) {
  const int fps = doc.film().fps;
  const Item* item = Named(doc, name);
  CHECK(item);
  return item && InScene(doc.shot(), *item, second * fps, fps, MeasuredGaits());
}

// How many of a film stand on in the pose they were last seen in.
int HoldingAPose(const Document& doc) {
  return static_cast<int>(std::count_if(doc.shot().items.begin(), doc.shot().items.end(), [](const Item& item) {
    return !item.walks.empty() && item.walks.back().body.held_from >= 0;
  }));
}

// Whoever is kept in any case has no place of the bystanders'.
void WhoIsKeptAnywayTakesNoPlace() {
  const std::vector<BodySample> path = Way(0, 60, 100, 200);
  for (const bool with : {false, true}) {
    std::vector<OtherTrack> tracks;
    const int anyway = with ? 4 : 8;
    for (int i = 0; i < anyway; ++i) {
      tracks.push_back(Standing(100 + i, 0, 60, 104, 190 + static_cast<float>(i)));
      (with ? tracks.back().with : tracks.back().fought) = true;
    }
    for (int i = 0; i < kMostKeptPeople + 4; ++i) tracks.push_back(Standing(200 + i, 0, 60, 97, 193 + static_cast<float>(i) * 0.7f));
    KeptCount count;
    const std::vector<KeptOther> kept = KeptOthers(tracks, path, {}, {}, {}, &count);
    CHECK(From(kept, 100, 199) == anyway && From(kept, 200, 299) == kMostKeptPeople);
    CHECK(count.people == anyway + kMostKeptPeople && count.more_people == 4);
    // A film that has many already takes fewer, and one that is full none.
    const KeptRoom further = RoomBeside(60);
    CHECK(From(KeptOthers(tracks, path, {}, {}, further), 200, 299) == kMostFurtherPeople);
    KeptRoom nearly_full;
    nearly_full.most = anyway + 5;
    CHECK(From(KeptOthers(tracks, path, {}, {}, nearly_full), 200, 299) == 5);
  }
}

// The people of a room the person was in, before those alone in the street far off at other times.
void ACrowdBesideThePersonComesFirst() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < 5; ++i) tracks.push_back(Standing(i, 0, 60, 105, 200 + static_cast<float>(i) * 0.5f));
  tracks.push_back(Standing(50, 60, 120, 150, 200));
  KeptRoom five;
  five.people = 5;
  std::vector<KeptOther> kept = KeptOthers(tracks, Way(0, 120, 100, 200), {}, {}, five);
  CHECK(From(kept, 0, 4) == 5 && !Has(kept, 50));

  tracks.clear();
  for (int i = 0; i < 12; ++i) tracks.push_back(Standing(i, 0, 60, 105, 199 + static_cast<float>(i) * 0.2f));
  for (int i = 0; i < kMostKeptPeople; ++i) tracks.push_back(Standing(50 + i, 60 + i * 60, 120 + i * 60, 150, 200));
  kept = KeptOthers(tracks, Way(0, 60 + kMostKeptPeople * 60, 100, 200));
  CHECK(From(kept, 0, 11) == 12 && From(kept, 50, 49 + kMostKeptPeople) == kMostKeptPeople - 12);

  // Whoever is alone but not far, at another time, is still before one more of a crowd: no part of it is left empty.
  tracks.clear();
  for (int i = 0; i < kMostKeptPeople + 5; ++i) tracks.push_back(Standing(i, 0, 60, 105, 197 + static_cast<float>(i) * 0.14f));
  for (int i = 0; i < 4; ++i) tracks.push_back(Standing(50 + i, 60 + i * 60, 120 + i * 60, 120, 200));
  kept = KeptOthers(tracks, Way(0, 300, 100, 200));
  CHECK(From(kept, 50, 53) == 4 && From(kept, 0, 49) == kMostKeptPeople - 4);
}

// A dog and a bird are no people: they have a small number of their own.
void AnimalsTakeNobodysPlace() {
  const std::vector<BodySample> path = Way(0, 60, 100, 200);
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < kMostKeptPeople; ++i) tracks.push_back(Standing(i, 0, 60, 106, 194 + static_cast<float>(i) * 0.7f));
  std::vector<int> people, had;
  for (const KeptOther& one : KeptOthers(tracks, path)) had.push_back(one.track->key);
  for (int i = 0; i < 5; ++i) {
    tracks.push_back(Standing(100 + i, 0, 60, 101, 199 + static_cast<float>(i) * 0.3f));
    tracks.back().animal = true;
  }
  KeptCount count;
  std::vector<KeptOther> kept = KeptOthers(tracks, path, {}, {}, {}, &count);
  CHECK(From(kept, 0, 99) == kMostKeptPeople && From(kept, 100, 199) == kMostKeptAnimals && kMostKeptAnimals == 4);
  CHECK(count.people == kMostKeptPeople && count.more_people == 0 && count.more_fighters == 0);
  CHECK(count.animals == 4 && count.more_animals == 1);
  // The people are who they are without any animal, in the same order.
  for (const KeptOther& one : kept) {
    if (!one.track->animal) people.push_back(one.track->key);
  }
  CHECK(people == had);
  // One that was shot comes before the others, and among them.
  tracks.push_back(Standing(150, 0, 60, 140, 200));
  tracks.back().animal = true;
  tracks.back().died = 30;
  kept = KeptOthers(tracks, path, {}, {}, {}, &count);
  CHECK(Has(kept, 150) && From(kept, 100, 199) == kMostKeptAnimals && From(kept, 0, 99) == kMostKeptPeople && count.animals == 4);
  CHECK(From(KeptOthers(tracks, path, {}, {}, RoomBeside(60)), 100, 199) == kMostFurtherAnimals);
  CHECK(From(KeptOthers(tracks, path, {}, {}, RoomBeside(kMostPassingInAFilm)), 100, 199) == 0);
}

// Each who was near and is not in the film is told, with the reason: near at the same moment, not where the person once was.
void WhoIsLeftOutIsTold() {
  std::vector<BodySample> path = Way(0, 60, 100, 200);
  for (BodySample& sample : path) {
    if (sample.seconds >= 30) sample.place[0] = 400;
  }
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < kMostKeptPeople; ++i) tracks.push_back(Standing(i, 0, 60, 101, 200));
  tracks.push_back(Standing(100, 0, 40, 109, 200));     // one too many
  tracks.push_back(Standing(101, 0, 0.6, 103, 200));    // seen for a moment
  tracks.push_back(Standing(102, 40, 60, 100, 200));    // at the place the person had left by then
  tracks.push_back(Someone(103));
  for (const BodySample& sample : Way(0, 10, 104, 200)) {
    OtherSample one;
    one.body = sample;
    one.seated = true;
    one.car = 77;   // in no vehicle of the film
    one.seat = 1;
    tracks.back().samples.push_back(one);
  }
  tracks.push_back(Standing(104, 5, 20, 106, 200));   // dead as they were found
  tracks.back().died = 5;
  tracks.back().lay = true;
  KeptCount count;
  KeptOthers(tracks, path, {}, {}, {}, &count);
  const std::vector<LeftOut>& out = count.left_out;
  CHECK(out.size() == 4);
  if (out.size() != 4) return;
  CHECK(out[0].key == 101 && out[0].why == LeftOutFor::kTooShort && std::fabs(out[0].away - 3) < 0.01f);
  CHECK(out[1].key == 103 && out[1].why == LeftOutFor::kVehicle);
  CHECK(out[2].key == 104 && out[2].why == LeftOutFor::kLayDead && std::fabs(out[2].at - 5) < 0.01);
  CHECK(out[3].key == 100 && out[3].why == LeftOutFor::kMost && std::fabs(out[3].place[0] - 109) < 0.01f);
  CHECK(std::fabs(out[3].until - 39.9) < 0.01);
  const std::string said = LeftOutText(out[3]);
  CHECK(said == std::string(kStreet) + ", 9.0 m off at 0.0 s, at 109.0 2.0 200.0, seen from 0.0 s to 39.9 s: over the most a film has");
}

// 20 s on foot, a minute unseen, 40 s in a car, a minute unseen and 30 s on foot: there three times, and gone between. The car was
// seen for 5 s more, and nobody saw them out of it.
void WhoRodeOnceIsThereEachTime() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = AtThePlace(220);
  OtherTrack car;
  car.vehicle = true;
  car.key = kThatCar;
  car.kit = "Vehicles/Sedans/allander/Allander";
  car.name = "Allander";
  OnFoot(&car, 75, 125, 110, 205, 10);
  OtherTrack they = Someone(3);
  OnFoot(&they, 0, 20, 104, 200, 0.5f);
  for (const BodySample& sample : Way(80, 120, 160, 205, 10)) {
    OtherSample one;
    one.body = sample;
    one.seated = true;
    one.car = kThatCar;
    one.seat = 1;
    they.samples.push_back(one);
  }
  OnFoot(&they, 180, 210, 108, 200, 0.5f);
  recording.others = {car, they};
  Walked(&doc, recording);
  const Document again = OpenedAgain(doc);
  for (const Document* film : {static_cast<const Document*>(&doc), &again}) {
    const Item* item = Named(*film, "Passer-by");
    CHECK(item && item->walks.size() == 2 && RidesOf(*item).size() == 1);
    // Nobody saw them get in, nor out: they are in it until they are seen again, and by then it is long gone.
    if (item && RidesOf(*item).size() == 1) {
      const Ride ride = RidesOf(*item)[0];
      CHECK(FoundOnTheSeat(*item, ride) && ride.until == 180 * fps);
      CHECK(!GetsOutThere(film->shot(), *item, ride, fps, MeasuredGaits(), RideRestart(film->shot(), *item, nullptr)));
    }
    for (const double second : {0.0, 10.0, 19.8, 80.5, 100.0, 119.5, 120.5, 124.5, 180.1, 200.0, 209.8}) CHECK(There(*film, "Passer-by", second));
    for (const double second : {20.2, 20.25833, 50.0, 79.5, 125.5, 150.0, 179.5, 211.0, 219.0}) CHECK(!There(*film, "Passer-by", second));
  }
  // Made in time for the next time they come, once the first is over.
  const Item* item = Named(doc, "Passer-by");
  CHECK(item && std::fabs(NeededIn(doc.shot(), *item, 50 * fps, fps, MeasuredGaits()) - 30 * fps) < 2);
  CHECK(item && NeededIn(doc.shot(), *item, 215 * fps, fps, MeasuredGaits()) > 1e8);
  // Cut to the second minute and the third, the holes are where they were.
  Shot cut = doc.shot();
  CHECK(TrimShot(&cut, 60 * fps, 190 * fps, fps, MeasuredGaits()));
  for (const Item& one : cut.items) {
    if (one.name != "Passer-by") continue;
    const auto there = [&](double second) { return InScene(cut, one, second * fps, fps, MeasuredGaits()); };
    CHECK(!there(10) && there(40) && !there(70) && !there(115) && there(125));
  }
}

// Whom the game put elsewhere from one tick to the next was gone for no frame of it, though they rode later and so have holes.
void PutElsewhereTheyAreNotGone() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  Recording recording = AtThePlace(100);
  OtherTrack car;
  car.vehicle = true;
  car.key = kThatCar;
  car.kit = "Vehicles/Sedans/allander/Allander";
  car.name = "Allander";
  OnFoot(&car, 40, 80, 110, 205, 10);
  OtherTrack they = Someone(3);
  // Off the ticks a frame begins at, so that a tick is no whole number of frames.
  OnFoot(&they, 0.013, 10, 104, 200, 0.5f);
  OnFoot(&they, 10.013, 20, 125, 200, 0.5f);
  for (const BodySample& sample : Way(45, 75, 160, 205, 10)) {
    OtherSample one;
    one.body = sample;
    one.seated = true;
    one.car = kThatCar;
    one.seat = 1;
    they.samples.push_back(one);
  }
  recording.others = {car, they};
  Walked(&doc, recording);
  const Item* item = Named(doc, "Passer-by");
  CHECK(item && item->walks.size() == 2 && RidesOf(*item).size() == 1);
  for (int half = 4; item && half < 2 * 19 * fps; ++half) CHECK(InScene(doc.shot(), *item, half / 2.0, fps, MeasuredGaits()));
  CHECK(!There(doc, "Passer-by", 30));
}

// Last seen standing at 60 s, with the person ten metres off until 100 s: they stand there until then.
Recording Bystander(bool stood, double leaves = 100) {
  Recording recording = AtThePlace(140, leaves);
  OtherTrack they = Someone(3);
  OnFoot(&they, 20, 57, 110, 200);
  OnFoot(&they, 57, 60, 110, 200, stood ? 0.0f : 4.0f);
  recording.others = {they};
  return recording;
}
void WhoStoodStandsOn() {
  Document doc(GameFilm());
  Walked(&doc, Bystander(true));
  for (const double second : {20.0, 40.0, 59.0, 60.0, 61.0, 80.0, 99.5}) CHECK(There(doc, "Passer-by", second));
  for (const double second : {19.0, 101.0, 120.0, 139.0}) CHECK(!There(doc, "Passer-by", second));
  // To the end when the person never left.
  Document stays(GameFilm());
  Walked(&stays, Bystander(true, 1e9));
  CHECK(There(stays, "Passer-by", 80) && There(stays, "Passer-by", 139.9));
  // Who ran as they were last seen ends there.
  Document ran(GameFilm());
  Walked(&ran, Bystander(false));
  CHECK(There(ran, "Passer-by", 59) && !There(ran, "Passer-by", 61) && !There(ran, "Passer-by", 80));
  // So does who died, but for lying there, and whom the game took away beside the person.
  Recording recording = Bystander(true);
  recording.others[0].taken = true;
  Document gone(GameFilm());
  Walked(&gone, recording);
  CHECK(There(gone, "Passer-by", 59) && !There(gone, "Passer-by", 61));
  // Far from the person it was the distance.
  recording = Bystander(true);
  for (OtherSample& sample : recording.others[0].samples) sample.body.place[0] += 40;
  recording.others[0].taken = true;
  Document far_off(GameFilm());
  Walked(&far_off, recording);
  CHECK(There(far_off, "Passer-by", 80) && !There(far_off, "Passer-by", 101));
  recording = Bystander(true);
  recording.others[0].died = 50;
  Document dead(GameFilm());
  Walked(&dead, recording);
  const Item* item = Named(dead, "Passer-by");
  CHECK(item && item->dies_at == 50 * dead.film().fps && item->walks.size() == 1 && TakeSeconds(item->walks[0].take) < 30.2);
}

// Somebody else at their place, the person themself or a car: they were not there by then. Who stood beside them all along is not.
void NobodyStandsInAnother() {
  const auto until = [](const std::vector<OtherTrack>& others, const std::vector<BodySample>& through = {}) {
    Recording recording = Bystander(true);
    recording.others.insert(recording.others.end(), others.begin(), others.end());
    for (const BodySample& one : through) {
      for (BodySample& sample : recording.body) {
        if (std::fabs(sample.seconds - one.seconds) < 0.01) sample = one;
      }
    }
    Document doc(GameFilm());
    Walked(&doc, recording);
    double last = 60;
    for (double second = 60; second < 139; second += 0.5) {
      if (There(doc, "Passer-by", second)) last = second;
    }
    return last;
  };
  const auto beside = [](double from, double to, float x) {
    OtherTrack other = Someone(4, "Another");
    OnFoot(&other, from, to, x, 200);
    return other;
  };
  CHECK(std::fabs(until({}) - 100) <= 0.5);
  CHECK(std::fabs(until({beside(80, 90, 110.2f)}) - 80) <= 0.5);   // appears there, and stands
  CHECK(std::fabs(until({beside(0, 90, 110.5f)}) - 100) <= 0.5);   // stood that near while both were seen
  CHECK(std::fabs(until({beside(70, 90, 111.5f)}) - 100) <= 0.5);
  OtherTrack passes = Someone(4, "Another");
  OnFoot(&passes, 70, 90, 100, 200, 1);   // on the place after ten seconds
  CHECK(std::fabs(until({passes}) - 79.5) <= 0.5);
  CHECK(std::fabs(until({}, Way(75, 76, 110, 200.3f)) - 75) <= 0.5);
  OtherTrack car = passes;
  car.vehicle = true;
  car.key = kThatCar;
  car.kit = "Vehicles/Sedans/allander/Allander";
  car.samples.clear();
  OnFoot(&car, 85, 95, 60, 202, 10);
  CHECK(std::fabs(until({car}) - 89.8) <= 0.7);
  // They themself, seen again elsewhere for too short a time to come into the film.
  Recording recording = Bystander(true);
  OnFoot(&recording.others[0], 90, 90.6, 130, 200);
  Document doc(GameFilm());
  Walked(&doc, recording);
  CHECK(There(doc, "Passer-by", 88) && !There(doc, "Passer-by", 91));
}

// One after the other at one place, each drawn out into the time nobody was seen there: never both at once. The recorder has them in
// any order.
void OnePlaceHoldsOne() {
  const auto made = [](double leaves, double comes, float beside, bool turned) {
    Recording recording = AtThePlace(100);
    OtherTrack one = Someone(3), other = Someone(4, "Another");
    OnFoot(&one, 0, leaves, 150, 200);
    OnFoot(&other, comes, 80, 150 + beside, 200);
    recording.others = {one, other};
    if (turned) std::swap(recording.others[0], recording.others[1]);
    Document doc(GameFilm());
    Walked(&doc, recording);
    return doc;
  };
  for (const bool turned : {false, true}) {
    for (const double comes : {50.0, 30.6}) {
      const Document doc = made(30, comes, 0, turned);
      for (double second = 0; second < 99; second += 0.1) CHECK(There(doc, "Passer-by", second) + There(doc, "Another", second) <= 1);
      CHECK(There(doc, "Passer-by", 20) && There(doc, "Another", comes + 1) && There(doc, "Another", 90));
      CHECK(There(doc, "Passer-by", 40) || There(doc, "Another", 40));
    }
    // Beside each other they were there both: one was let go for the other.
    const Document both = made(30, 30.6, 0.5f, turned);
    for (const double second : {10.0, 40.0, 90.0}) CHECK(There(both, "Passer-by", second) && There(both, "Another", second));
  }
}

// Found standing as the person came, they stood there before: since the person was that near, or since the recorder knew of them.
void WhoIsFoundStandingStoodThere() {
  const auto since = [](float x, double known, double comes) {
    Recording recording;
    recording.seconds = 60;
    recording.body = Way(0, 60, 100, 200);
    for (BodySample& sample : recording.body) {
      if (sample.seconds < comes) sample.place[0] -= 200;
    }
    recording.others = {Standing(3, 40, 60, x, 200)};
    recording.others[0].known = known;
    Document doc(GameFilm());
    Walked(&doc, recording);
    double first = 60;
    for (double second = 59; second >= 0; second -= 0.5) {
      if (There(doc, "Passer-by", second)) first = second;
    }
    return first;
  };
  CHECK(std::fabs(since(150, -1, 10) - 10) <= 0.5);
  CHECK(since(150, -1, -1) <= 0.5);
  CHECK(std::fabs(since(110, -1, 10) - 40) <= 0.5);    // beside the person: they came just then
  CHECK(std::fabs(since(110, 25, 10) - 25) <= 0.5);    // ... or had no place among those followed
}

// Let go for somebody nearer and found again on the same spot, they stood there meanwhile.
void AHoleOnTheSameSpotIsNone() {
  const auto made = [](float x, bool rode) {
    Recording recording = AtThePlace(50);
    OtherTrack they = Someone(3);
    OnFoot(&they, 0, 10, 110, 200);
    if (rode) {   // round the block in a vehicle the film has not
      for (const BodySample& sample : Way(12, 28, 160, 200)) {
        OtherSample one;
        one.body = sample;
        one.seated = true;
        one.car = 77;
        one.seat = 0;
        they.samples.push_back(one);
      }
    }
    OnFoot(&they, 30, 40, x, 200);
    recording.others = {they};
    Document doc(GameFilm());
    Walked(&doc, recording);
    return doc;
  };
  const Document same = made(110.2f, false), other = made(114, false), rode = made(110.2f, true);
  for (const double second : {5.0, 10.2, 20.0, 29.9, 35.0}) CHECK(There(same, "Passer-by", second));
  CHECK(There(other, "Passer-by", 5) && !There(other, "Passer-by", 20) && There(other, "Passer-by", 35));
  CHECK(There(rode, "Passer-by", 5) && !There(rode, "Passer-by", 20) && There(rode, "Passer-by", 35));
}

// Their movement while they stood at (110, 200): one bone that turns all the time.
BodyTrack Moving(const std::vector<std::pair<double, double>>& looks) {
  BodyTrack track;
  track.feet_below = 1;
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, 1}};
  for (const auto& [from, until] : looks) {
    for (const BodySample& sample : Way(from, until, 110, 200)) {
      BodyBone body, bone;
      body.place[0] = sample.place[0];
      body.place[1] = sample.place[1] + 1;
      body.place[2] = sample.place[2];
      body.place_is = body.turn_is = bone.turn_is = BodyIs::Value;
      const float turn = static_cast<float>(sample.seconds) * 0.02f;
      bone.turn[2] = std::sin(turn);
      bone.turn[3] = std::cos(turn);
      writer.Add(sample.seconds, layout, body, &bone, 1);
    }
  }
  writer.Finish();
  return track;
}

// The pose they were last seen in is theirs while they stand on, and the first one before. They stand upright: who sits stays there
// anyway (SeenStretches).
void TheLastPoseIsHeld() {
  const BodyTrack track = Moving({{20, 30}, {45, 60}});
  const auto track_of = [&](const BodyUse&) { return &track; };
  Recording recording = AtThePlace(140, 100);
  OtherTrack they = Someone(3);
  OnFoot(&they, 20, 30, 110, 200);
  OnFoot(&they, 45, 60, 110, 200);
  they.known = 10;
  they.movement = 1;
  recording.movement = kFile;
  recording.others = {they};
  Document doc(GameFilm());
  Walked(&doc, recording);
  const Document again = OpenedAgain(doc);
  for (const Document* film : {static_cast<const Document*>(&doc), &again}) {
    const int fps = film->film().fps;
    const Item* item = Named(*film, "Passer-by");
    CHECK(item);
    if (!item) return;
    const auto second_at = [&](const Item& one, double second) {
      const std::vector<BodySpan> spans = BodySpansOf(one, WalkBlocksOf(one, fps, MeasuredGaits()), fps, track_of);
      const BodyMoment now = RealBodyAt(one, spans, second * fps, fps);
      return now.inside && now.body == 1 ? now.seconds : -1.0;
    };
    CHECK(There(*film, "Passer-by", 10.5) && There(*film, "Passer-by", 38) && There(*film, "Passer-by", 80));
    CHECK(std::fabs(second_at(*item, 25) - 25) < 0.01 && std::fabs(second_at(*item, 50) - 50) < 0.01);
    CHECK(std::fabs(second_at(*item, 12) - 20) < 0.01);
    CHECK(std::fabs(second_at(*item, 31) - 29.9) < 0.01 && std::fabs(second_at(*item, 44) - 29.9) < 0.01);
    CHECK(std::fabs(second_at(*item, 61) - 59.9) < 0.01 && std::fabs(second_at(*item, 99) - 59.9) < 0.01);
    // It stands where it was recorded all through it.
    const std::vector<WalkBlock> blocks = WalkBlocksOf(*item, fps, MeasuredGaits());
    const std::vector<BodySpan> spans = BodySpansOf(*item, blocks, fps, track_of);
    BodyReader reader;
    for (const BodySpan& span : spans) {
      BodyBone body;
      WalkPoint place{};
      float heading = 0;
      CHECK(reader.BodyAt(track, span.at, &body));
      const size_t at = static_cast<size_t>(span.walk);
      CHECK(BodyPlace(track, &reader, item->walks[at], blocks[at], span, body, &place, &heading));
      CHECK(std::hypot(place[0] - 110, place[1] - 2, place[2] - 200) < 0.05f);
    }
    // Cut to where nobody saw them, the pose is still theirs.
    Shot cut = film->shot();
    CHECK(TrimShot(&cut, 70 * fps, 90 * fps, fps, MeasuredGaits()));
    for (const Item& one : cut.items) {
      if (one.name == "Passer-by") CHECK(std::fabs(second_at(one, 10) - 59.9) < 0.01);
    }
  }
  // A walk through a gap is no standing: nothing is held there, as before.
  const Item* item = Named(doc, "Passer-by");
  Item goes = *item;
  for (Walk& walk : goes.walks) walk.body.held_until = walk.body.held_from = -1;
  const int fps = doc.film().fps;
  const std::vector<BodySpan> spans = BodySpansOf(goes, WalkBlocksOf(goes, fps, MeasuredGaits()), fps, track_of);
  CHECK(!RealBodyAt(goes, spans, 80 * fps, fps).any());
}

// Their movement was captured for a while only, and they turned after that: the pose from before is nobody's then, neither while the
// recorder followed them nor while they stand on.
void WhoTurnedSinceHoldsNothing() {
  for (const double moves : {20.0, 59.5}) {
    const BodyTrack track = Moving({{10, moves}});
    const auto track_of = [&](const BodyUse&) { return &track; };
    Recording recording = AtThePlace(140, 100);
    OtherTrack they = Someone(3);
    OnFoot(&they, 10, 60, 110, 200);
    for (OtherSample& sample : they.samples) {
      sample.body.heading = 1.57f * static_cast<float>(std::clamp((sample.body.seconds - moves) / 0.3, 0.0, 1.0));
    }
    they.movement = 1;
    recording.movement = kFile;
    recording.others = {they};
    Document doc(GameFilm());
    Walked(&doc, recording);
    const int fps = doc.film().fps;
    const Item* item = Named(doc, "Passer-by");
    CHECK(item);
    if (!item) return;
    const std::vector<BodySpan> spans = BodySpansOf(*item, WalkBlocksOf(*item, fps, MeasuredGaits()), fps, track_of);
    const auto moved = [&](double second) { return RealBodyAt(*item, spans, second * fps, fps).any(); };
    CHECK(There(doc, "Passer-by", 40) && There(doc, "Passer-by", 80));
    CHECK(moved(15) && moved(40) == (moves > 40) && !moved(80));
  }
}

// All of them stand on, however many there are. As many hold the pose they were last seen in as have a body's place: the nearest do.
void NotMoreThanCanBePlayed() {
  Recording recording = AtThePlace(100);
  for (int i = 0; i < 12; ++i) {
    recording.others.push_back(Standing(100 + i, 0, 100, 120, 190 + static_cast<float>(i) * 2));
    recording.others.back().fought = true;
    recording.others.back().movement = 1 + i;
  }
  recording.movement = kFile;
  for (int i = 0; i < kMostKeptPeople; ++i) {
    // One after the other: gone all at once, the game cleared the scene of them (core/wipes.h).
    recording.others.push_back(Standing(200 + i, 0, 50 - i * 0.2, 101.5f + static_cast<float>(i), 200));
    recording.others.back().name = "Bystander " + std::to_string(i);
    recording.others.back().movement = 20 + i;
  }
  Document doc(GameFilm());
  const Recorded made = Walked(&doc, recording);
  const int fps = doc.film().fps;
  const auto up = [&](double second) {
    int up = 1;   // the person's own
    for (const Item& item : doc.shot().items) {
      if (item.passing && InScene(doc.shot(), item, second * fps, fps, MeasuredGaits())) ++up;
    }
    return up;
  };
  CHECK(made.others.size() == 12 + static_cast<size_t>(kMostKeptPeople));
  CHECK(up(20) == 13 + kMostKeptPeople && up(80) == 13 + kMostKeptPeople);
  CHECK(HoldingAPose(doc) == kMostUpPlayed - 13);
  const auto holds = [&](int i) {
    const Item* item = Named(doc, "Bystander " + std::to_string(i));
    return item && item->walks.size() == 1 && item->walks[0].body.held_from >= 0;
  };
  CHECK(holds(0) && !holds(kMostKeptPeople - 1));
}

// Many are followed all along and each has a movement, but no more of them move at one time than the recorder follows with it: the places of
// a body beside those are for who is let go. Fails when each of them has one.
void WhoMovesLeavesRoomForAPose() {
  Recording recording = AtThePlace(100);
  recording.movement = kFile;
  for (int i = 0; i < kMostKeptPeople; ++i) {
    const bool let_go = i >= kMostMoveAtOnce;
    recording.others.push_back(Standing(i, 0, let_go ? 40 + (i - kMostMoveAtOnce) * 0.2 : 100, 103 + static_cast<float>(i % 10) * 1.5f, 194 + static_cast<float>(i / 10) * 1.5f));
    recording.others.back().movement = 1 + i;
  }
  Document doc(GameFilm());
  Walked(&doc, recording);
  CHECK(HoldingAPose(doc) == kMostUpPlayed - 1 - kMostMoveAtOnce);
}

// Fifty-eight guests stand in a hall of 40 m, the person walks through it and back, and the recorder has the forty nearest. Whoever of them
// is in the film stands there all the time: nobody goes and nobody comes. Fails when only as many are there as have a body's place.
void AFullHallStaysFull() {
  constexpr int kGuests = 58, kPlaces = 40;
  Recording recording = AtThePlace(120);
  for (BodySample& sample : recording.body) {
    const float at = static_cast<float>(sample.seconds < 60 ? sample.seconds : 120 - sample.seconds);
    sample.place = {100 + at * 40 / 60, 2, 200};
  }
  recording.movement = kFile;
  std::vector<WalkPoint> stand;
  for (int i = 0; i < kGuests; ++i) {
    stand.push_back({101 + static_cast<float>(i % 10) * 4, 2, 200 + (static_cast<float>(i / 10) - 2.5f) * 4});
    recording.others.push_back(Someone(i, "Guest " + std::to_string(i)));
    recording.others.back().movement = 1 + i;
    recording.others.back().known = 0;
  }
  std::vector<int> has;
  for (int i = 0; i < kPlaces; ++i) has.push_back(i);
  int changes = 0;
  for (const BodySample& person : recording.body) {
    const auto away = [&](int i) { return std::hypot(stand[static_cast<size_t>(i)][0] - person.place[0], stand[static_cast<size_t>(i)][2] - person.place[2]); };
    for (int i = 0; i < kGuests; ++i) {
      if (std::find(has.begin(), has.end(), i) != has.end()) continue;
      const auto farthest = std::max_element(has.begin(), has.end(), [&](int a, int b) { return away(a) < away(b); });
      if (away(i) + 5 > away(*farthest)) continue;
      *farthest = i;
      ++changes;
    }
    for (const int i : has) {
      OtherSample one;
      one.body = Body(person.seconds, stand[static_cast<size_t>(i)][0], stand[static_cast<size_t>(i)][2]);
      recording.others[static_cast<size_t>(i)].samples.push_back(one);
    }
  }
  CHECK(changes > 20);
  Document doc(GameFilm());
  const Recorded made = Walked(&doc, recording);
  const int fps = doc.film().fps;
  CHECK(made.others.size() == static_cast<size_t>(kMostKeptPeople));
  for (const Item& item : doc.shot().items) {
    if (!item.passing) continue;
    for (double second = 0; second < 119.9; second += 0.5) CHECK(InScene(doc.shot(), item, second * fps, fps, MeasuredGaits()));
  }
}

// ... those who hold one in the film's other recordings among them.
void NorOfTwoRecordings() {
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  constexpr int kPerTake = (kMostUpPlayed / 2) + 2;
  for (int take = 0; take < 2; ++take) {
    Recording recording = AtThePlace(100);
    recording.movement = kFile;
    for (int i = 0; i < kPerTake; ++i) {
      recording.others.push_back(Standing(100 + i, 0, 40 + i * 0.2, 103.0f + static_cast<float>(i), 200 + 3 * static_cast<float>(take)));
      recording.others.back().movement = 1 + i;
    }
    Walked(&doc, recording);
  }
  const auto up = [&](double second) {
    return std::count_if(doc.shot().items.begin(), doc.shot().items.end(), [&](const Item& item) {
      return item.kind == ItemKind::Actor && HasRealMovement(item) && InScene(doc.shot(), item, second * fps, fps, MeasuredGaits());
    });
  };
  CHECK(up(20) == 2 * kPerTake && up(80) == 2 * kPerTake);
  CHECK(HoldingAPose(doc) == kMostUpPlayed - 1);   // one is the person's own
}

// What the choice of the people and their standing on cost for ten minutes of a full street: once, as the film is made.
void AFullStreetIsQuick() {
  Recording recording = AtThePlace(600);
  for (int i = 0; i < 800; ++i) {
    recording.others.push_back(Someone(i));
    const double from = (i * 37) % 500;
    const float x = 60 + static_cast<float>(i % 80), z = 160 + static_cast<float>((i * 7) % 80);
    OnFoot(&recording.others.back(), from, from + 60 + i % 40, x, z, i % 3 ? 0.0f : 1.2f);
  }
  const std::vector<BodySample> way = recording.body;
  auto began = std::chrono::steady_clock::now();
  const auto took = [&] {
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    began = std::chrono::steady_clock::now();
    return ms;
  };
  KeptCount count;
  std::vector<KeptOther> kept = KeptOthers(recording.others, way, {}, {}, {}, &count);
  const double choice = took();
  PeopleStandOn(&kept, recording.others, way, way, recording.seconds);
  const double stand = took();
  std::printf("the choice of %zu of 800: %.0f ms, their standing on: %.0f ms, %zu near ones left out\n", kept.size(), choice, stand,
              count.left_out.size());
  CHECK(choice < 2000 && stand < 1000);
}

// A street of 900 frames: a car of it drives from 300 to 600 with a rider who never walks, or `walks` for a second after it.
struct ACarOfTheStreet {
  Document doc{GameFilm()};
  int car = 0, rider = 0, own = 0;
  explicit ACarOfTheStreet(bool walks) {
    const auto take_from = [&](float x) {
      std::vector<BodyKey> take;
      for (int i = 0; i <= 10; ++i) {
        BodyKey key;
        key.seconds = static_cast<float>(i) * (x > 0 ? 0.1f : 0.5f);
        key.place = {x + static_cast<float>(i), 0, 0};
        take.push_back(key);
      }
      return take;
    };
    doc.EditShot("Length")->length = 900;
    car = doc.AddItem(ItemKind::Vehicle, "Banshee");
    rider = doc.AddItem(ItemKind::Actor, "Passer-by");
    own = doc.AddItem(ItemKind::Actor, "Ann");
    Item* vehicle = doc.EditItem(car, "Street");
    vehicle->marked = vehicle->passing = true;
    vehicle->drives.resize(1);
    vehicle->drives[0].start = 300;
    vehicle->drives[0].name = "Recording 1";
    vehicle->drives[0].take = take_from(0);
    Item* person = doc.EditItem(rider, "Street");
    person->kit = kStreet;
    person->marked = person->passing = true;
    person->away = {Away{200, 300, true}};
    person->rides = car;
    person->rides_from = 300;
    person->rides_until = walks ? 600 : -1;
    if (!walks) return;
    person->walks.resize(1);
    person->walks[0].start = 600;
    person->walks[0].name = "Recording 1";
    person->walks[0].take = take_from(20);
  }
  const Item& Person(int id) const {
    for (const Item& item : doc.shot().items) {
      if (item.id == id) return item;
    }
    return doc.shot().items.front();
  }
  bool Seen(int id, double frame) const { return InScene(doc.shot(), Person(id), frame, doc.film().fps, MeasuredGaits()); }
};

// One of the street who only sat in a car, whom the person puts on foot, whose seat they give to another, whom they duplicate or put
// on the car: there from the first frame to the last, also in a film cut before the car came and once it is saved; and as before
// after one undo. Fails if they are still in the scene only while a take of theirs plays: they have none, and were never seen again.
void WhoIsTakenOffTheirSeatIsSeen() {
  enum class Way { OnFoot, RoomMade, Copied, OnTheHood };
  for (const Way way : {Way::OnFoot, Way::RoomMade, Way::Copied, Way::OnTheHood}) {
    for (const bool walks : {false, true}) {
      ACarOfTheStreet street(walks);
      Document& doc = street.doc;
      const int fps = doc.film().fps;
      CHECK(!street.Seen(street.rider, 100) && street.Seen(street.rider, 450) && !street.Seen(street.rider, 890));
      const std::string before = FilmToText(doc.film());
      int who = street.rider;
      doc.EndGesture();
      if (way == Way::OnFoot) CHECK(SeatActor(&doc, who, 0, 0));
      if (way == Way::RoomMade) CHECK(SeatActor(&doc, street.own, street.car, 0));
      if (way == Way::Copied) who = doc.AddCopy(CopyOfActor(street.Person(who), {1, 0, 0}), "Duplicate");
      if (way == Way::OnTheHood) CHECK(PerchActor(&doc, who, street.car, "hood"));
      const bool all_along = !walks || way == Way::OnTheHood;
      const Item& person = street.Person(who);
      CHECK(RidesOf(person).empty() && person.passing == !all_along && !IsNowhere(person));
      CHECK(!all_along || person.away.empty());
      CHECK(street.Seen(who, 0) == all_along && street.Seen(who, 450) == all_along && street.Seen(who, 899) == all_along);
      CHECK(all_along || street.Seen(who, 630));
      const Document again = OpenedAgain(doc);
      CHECK(FilmToText(again.film()) == FilmToText(doc.film()));
      Shot cut = doc.shot();
      CHECK(TrimShot(&cut, 0, 250, fps, MeasuredGaits()));
      CHECK(std::any_of(cut.items.begin(), cut.items.end(), [&](const Item& item) { return item.id == who; }) == all_along);
      CHECK(doc.Undo() && FilmToText(doc.film()) == before);
    }
  }
}

// A performance given to one of the street is seen for as long as it lasts, also beside their walk and in a cut film. Fails if they
// are there while their takes play alone.
void APerformanceOfTheStreetIsSeen() {
  for (const bool walks : {false, true}) {
    ACarOfTheStreet street(walks);
    Item* person = street.doc.EditItem(street.rider, "Perform");
    person->rides = 0;
    person->rides_from = 0;
    person->rides_until = -1;
    CHECK(IsNowhere(*person) == !walks);
    Clip wave;
    wave.start = 100;
    wave.length = 60;
    person->clips = {wave};
    CHECK(!IsNowhere(*person));
    CHECK(!street.Seen(street.rider, 99) && street.Seen(street.rider, 100) && street.Seen(street.rider, 159) && !street.Seen(street.rider, 170));
    CHECK(street.Seen(street.rider, 630) == walks);
    const double soon = NeededIn(street.doc.shot(), *person, 40, street.doc.film().fps, MeasuredGaits());
    CHECK(soon == 60);
    Shot cut = street.doc.shot();
    CHECK(TrimShot(&cut, 80, 250, street.doc.film().fps, MeasuredGaits()));
    CHECK(std::any_of(cut.items.begin(), cut.items.end(), [&](const Item& item) { return item.id == street.rider; }));
  }
}

}  // namespace

int main() {
  WhoIsKeptAnywayTakesNoPlace();
  ACrowdBesideThePersonComesFirst();
  AnimalsTakeNobodysPlace();
  WhoIsLeftOutIsTold();
  WhoRodeOnceIsThereEachTime();
  PutElsewhereTheyAreNotGone();
  WhoStoodStandsOn();
  NobodyStandsInAnother();
  OnePlaceHoldsOne();
  WhoIsFoundStandingStoodThere();
  AHoleOnTheSameSpotIsNone();
  TheLastPoseIsHeld();
  WhoTurnedSinceHoldsNothing();
  NotMoreThanCanBePlayed();
  WhoMovesLeavesRoomForAPose();
  AFullHallStaysFull();
  NorOfTwoRecordings();
  AFullStreetIsQuick();
  WhoIsTakenOffTheirSeatIsSeen();
  APerformanceOfTheStreetIsSeen();
  return test::Finish("street_people_tests");
}
