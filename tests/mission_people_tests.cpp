// The people of a mission and of a full street in the film of a recording (core/recorded_scene.h): who has a place in it when many
// were there for longer, and how the story's people are told from the street's (core/story.h).

#include <algorithm>
#include <cmath>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/brief_visits.h"
#include "core/film.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/ride.h"
#include "core/stood_on.h"
#include "core/story.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr char kStreet[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";
constexpr char kGil[] = "cs_gil_reynolds";
constexpr char kGuest[] = "m_ban_carte_f_00";

// Ticks from one second up to, not including, another, ten a second, going along x at `speed`.
std::vector<BodySample> Way(double from, double until, float x, float z, float speed = 0) {
  std::vector<BodySample> way;
  for (int i = 0; from + i / 10.0 < until - 1e-9; ++i) {
    BodySample sample;
    sample.seconds = from + i / 10.0;
    sample.place = {x + static_cast<float>(i) / 10.0f * speed, 2, z};
    way.push_back(sample);
  }
  return way;
}
void OnFoot(OtherTrack* track, double from, double until, float x, float z, float speed = 0) {
  for (const BodySample& sample : Way(from, until, x, z, speed)) {
    OtherSample one;
    one.body = sample;
    track->samples.push_back(one);
  }
}
OtherTrack Standing(int key, double from, double until, float x, float z, const std::string& kit = kStreet) {
  OtherTrack track;
  track.key = key;
  track.kit = kit;
  track.name = "Somebody " + std::to_string(key);
  track.story = StoryOfModel(kit);
  OnFoot(&track, from, until, x, z);
  return track;
}
int From(const std::vector<KeptOther>& kept, int first, int last) {
  return static_cast<int>(std::count_if(kept.begin(), kept.end(), [&](const KeptOther& one) {
    return one.track->key >= first && one.track->key <= last;
  }));
}
// So many who stand 8 m from the person, who is at (100, 200), for all of it, or so far `away`: 0 and on.
std::vector<OtherTrack> ACrowd(int many, double seconds, float away = 8, const std::string& kit = kStreet) {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < many; ++i) {
    const float at = static_cast<float>(i) * 0.15f;
    tracks.push_back(Standing(i, 0, seconds, 100 + away * std::cos(at), 200 + away * std::sin(at), kit));
  }
  return tracks;
}

// Who comes into a recording for its last scene, or for one that is elsewhere, has a place in the film beside forty and more who stood
// there for minutes, near the person or not so near, of the street or guests of a mission as they are. Fails when all the places go to
// who was there for longest, or when there are 16.
void WhoComesLateHasAPlace() {
  struct Scene {
    int many;
    double from, until;
    float x;   // the person's, or the picture's, meanwhile
  };
  for (const Scene& scene : {Scene{2, 553, 600, 100}, Scene{4, 593.6, 600, 100}, Scene{5, 300, 313.4, 400}}) {
    std::vector<BodySample> path = Way(0, 600, 100, 200);
    for (BodySample& sample : path) {
      if (sample.seconds >= scene.from && sample.seconds < scene.until) sample.place[0] = scene.x;
    }
    for (const int crowd : {38, 40, 45, 58}) {
      for (const float away : {5.0f, 8.0f, 15.0f}) {
        for (const char* const kit : {kStreet, kGuest}) {
          std::vector<OtherTrack> tracks = ACrowd(crowd, 600, away, kit);
          for (int i = 0; i < scene.many; ++i) {
            tracks.push_back(Standing(100 + i, scene.from, scene.until, scene.x + 5, 200 + static_cast<float>(i), kit));
          }
          KeptCount count;
          const std::vector<KeptOther> kept = KeptOthers(tracks, path, {}, {}, RoomBeside(0), &count);
          CHECK(From(kept, 100, 199) == scene.many && count.people == std::min(40, crowd + scene.many));
        }
      }
    }
  }
}

// Beside those who were there for a minute one who came near for six seconds has a place, but nobody who was far off meanwhile, nor who
// only went past.
void WhoOnlyWentPastHasNone() {
  std::vector<OtherTrack> tracks = ACrowd(45, 60);
  tracks.push_back(Standing(100, 20, 26, 190, 200));
  CHECK(From(KeptOthers(tracks, Way(0, 60, 100, 200)), 100, 100) == 0);
  tracks.push_back(Standing(101, 30, 36, 104, 200));
  CHECK(From(KeptOthers(tracks, Way(0, 60, 100, 200)), 100, 101) == 1);
  for (int i = 0; i < 9; ++i) tracks.push_back(Standing(110 + i, 40, 41.2, 104, 202 + static_cast<float>(i)));
  CHECK(From(KeptOthers(tracks, Way(0, 60, 100, 200)), 101, 101) == 1 && From(KeptOthers(tracks, Way(0, 60, 100, 200)), 100, 199) == 1);
  CHECK(PlacesOfTheBrief(40, 40) == 0 && PlacesOfTheBrief(40, 41) == 8 && PlacesOfTheBrief(4, 9) == 0 && PlacesOfTheBrief(-2, 9) == 0);
  CHECK(ThereBriefly(29, 60) && !ThereBriefly(30, 60) && !ThereBriefly(2, 60) && WorthOfABriefOne(10, 10) > WorthOfABriefOne(3, 3));
}

// A film's first recording has all of its places, and a further one 24 on foot and as much traffic as the film has free, but no more of all kinds than leaves the next as many as
// there were places for before. Fails when the number up to which a film counts as empty is less than what one recording brings.
void TheFirstRecordingHasAllItsPlaces() {
  const auto is = [](const KeptRoom& room, int vehicles, int people, int riders) {
    return room.vehicles == vehicles && room.people == people && room.riders == riders;
  };
  constexpr int kFirst = kMostKeptVehicles + 40 + kMostKeptRiders, kCars = kMostFurtherVehicles, kLast = kMostPassingInAFilm;
  CHECK(is(RoomBeside(0), kMostKeptVehicles, 40, kMostKeptRiders) && RoomBeside(0).most == kMostInAFilm);
  CHECK(is(RoomBeside(14), kMostKeptVehicles, 40, kMostKeptRiders) && is(RoomBeside(15), kMostKeptVehicles, 24, kMostKeptRiders));
  CHECK(RoomBeside(60).street == kMostKeptVehicles + 24 + kMostKeptRiders);
  // With thirty places more than a further one has at the least: twelve cars and eighteen in them.
  CHECK(is(RoomBeside(kLast - 2 * kLeastFurtherStreet - 14 - 30), kCars + 12, 24, kMostFurtherRiders + 18));
  CHECK(is(RoomBeside(kFirst), kCars, 24, kMostFurtherRiders) && RoomBeside(kFirst).most == kMostInAFilm - kFirst);
  constexpr int kHalf = kLeastFurtherStreet / 2;
  CHECK(RoomBeside(kLast - 2 * kLeastFurtherStreet).street == kLeastFurtherStreet && RoomBeside(kLast - kLeastFurtherStreet).street == kLeastFurtherStreet);
  CHECK(RoomBeside(kLast - kHalf).street == kHalf && is(RoomBeside(kLast - kHalf), kCars / 2, 24, kMostFurtherRiders / 2));
  CHECK(is(RoomBeside(kLast), 0, 0, 0) && RoomBeside(kLast).most == 8);
  // Whatever the film has, a further one leaves the last eight, and who is on foot has something of what there is.
  for (int passing = 0; passing <= kMostInAFilm; ++passing) {
    const KeptRoom room = RoomBeside(passing);
    CHECK(passing == 0 || (room.vehicles <= RoomBeside(passing - 1).vehicles && room.riders <= RoomBeside(passing - 1).riders));
    CHECK(room.vehicles + room.riders < room.street && (passing <= 14 || passing + room.street <= kLast || room.people == 0));
  }
}

// Three recordings of a full street in one film: each has vehicles, riders and people on foot. One of a mission with no traffic has
// 24 on foot after a full one, and a character of the story comes into a fourth. Fails when the third has nobody of the street.
void TheThirdRecordingHasAStreetToo() {
  const auto car = [](int key) {
    OtherTrack track = Standing(key, 0, 20, 110 + static_cast<float>(key % 100), 210);
    track.vehicle = true;
    track.kit = "Vehicles/Sedans/allander/Allander";
    return track;
  };
  const auto rider = [](int key, int in, int seat) {
    OtherTrack track = Standing(key, 0, 20, 110 + static_cast<float>(in % 100), 210);
    for (OtherSample& sample : track.samples) {
      sample.seated = true;
      sample.car = in;
      sample.seat = seat;
    }
    return track;
  };
  std::vector<OtherTrack> street = ACrowd(60, 20);
  for (int i = 0; i < 30; ++i) {
    street.push_back(car(300 + i));
    street.push_back(rider(400 + i, 300 + i, 0));
    street.push_back(rider(500 + i, 300 + i, 1));
  }
  const auto record = [](Document* doc, const std::vector<OtherTrack>& others) {
    Recording recording;
    recording.seconds = 20;
    recording.body = Way(0, 20, 100, 200);
    recording.others = others;
    return AddRecordedWalk(doc, 0, kJasonModel, "You", "Jason", recording, MeasuredGaits());
  };
  Document doc(GameFilm());
  for (int take = 0; take < 3; ++take) {
    const Recorded made = record(&doc, street);
    int riders = 0;
    for (const int id : made.others) {
      for (const Item& item : doc.shot().items) riders += item.id == id && !RidesOf(item).empty() ? 1 : 0;
    }
    const int part = take == 2 ? 2 : 1;   // of a further one's
    CHECK(part * made.kept.vehicles >= kMostFurtherVehicles && part * riders >= kMostFurtherRiders && part * (made.kept.people - riders) >= 10);
  }
  street.push_back(Standing(600, 5, 15, 104, 200, kGil));
  CHECK(record(&doc, street).Of(600) != 0);
  CHECK(std::count_if(doc.shot().items.begin(), doc.shot().items.end(), [](const Item& item) { return item.passing; }) <= kMostInAFilm);

  Document mission(GameFilm());
  street.pop_back();
  record(&mission, street);
  CHECK(record(&mission, ACrowd(60, 20)).kept.people == 24);
}

// The names of the game's models say who is of the story, in the list the plugin ships.
void TheModelsSayWhoIsOfTheStory() {
  int characters = 0, missions = 0, animals = 0;
  std::ifstream list("data/peds.txt");
  for (std::string line; std::getline(list, line);) {
    const size_t bar = line.find('|');
    if (line.empty() || line[0] == '#' || bar == std::string::npos) continue;
    const std::string group = line.substr(0, bar), model = line.substr(bar + 1, line.find_first_of("|\r", bar + 1) - bar - 1);
    const int level = StoryOfModel(model);
    characters += level == kOfTheStory ? 1 : 0;
    missions += level == kOfAMission ? 1 : 0;
    animals += level > kOfTheStreet && group.rfind("Animals", 0) == 0 ? 1 : 0;
    CHECK(group != "Story Characters" || level == kOfTheStory);
    CHECK(group != "Story Missions" || level == kOfAMission);
  }
  CHECK(characters > 300 && missions > 300 && animals == 0);
  CHECK(StoryOfModel(kLuciaModel) == kOfTheStory && StoryOfModel(kStreet) == kOfTheStreet && StoryOfModel("s_m_y_cop_01") == kOfTheStreet);
  // What a script has is told in the log alone until it was measured.
  const ScriptsOwn guard = {7, 0x1234, true}, keeper = {7, 0x1234, false}, passer = {4, 0, true};
  CHECK(!kScriptsOwnCount && StoryOf(kOfTheStreet, guard) == kOfTheStreet);
  CHECK(StoryOf(kOfTheStreet, guard, true) == kOfAMission && StoryOf(kOfTheStory, guard, true) == kOfTheStory);
  CHECK(StoryOf(kOfTheStreet, keeper, true) == kOfTheStreet && StoryOf(kOfTheStreet, passer, true) == kOfTheStreet);
}

// A recording that is full follows a character of the story who comes then, one of a mission as long as the police, nobody of the street.
void AFullRecordingFollowsTheStory() {
  constexpr size_t kMost = 1000;
  CHECK(RoomForSomebody(kMost - 1, kMost, false, kOfTheStreet) && !RoomForSomebody(kMost, kMost, false, kOfTheStreet));
  CHECK(RoomForSomebody(kMost, kMost, true, kOfTheStreet) && RoomForSomebody(kMost, kMost, false, kOfAMission));
  CHECK(!RoomForSomebody(2 * kMost, kMost, true, kOfTheStreet) && !RoomForSomebody(2 * kMost, kMost, false, kOfAMission));
  CHECK(RoomForSomebody(20 * kMost, kMost, false, kOfTheStory));
}

const std::vector<BodySample> kStands = Way(0, 600, 100, 200);

// Somebody of the story who comes for twenty seconds of the last minute, among 45 who stood there for ten. Fails when only how long and
// how near they were decides.
void ACharacterOfTheStoryIsInTheFilm() {
  std::vector<OtherTrack> tracks = ACrowd(45, 600);
  tracks.push_back(Standing(100, 560, 580, 106, 200, kGil));
  KeptCount count;
  std::vector<KeptOther> kept = KeptOthers(tracks, kStands, {}, {}, {}, &count);
  CHECK(From(kept, 100, 100) == 1 && From(kept, 0, 99) == kMostKeptPeople && count.more_people == 45 - kMostKeptPeople);
  // Beside another recording's too, however many the film has of them, but for the most it ever has.
  CHECK(From(KeptOthers(tracks, kStands, {}, {}, RoomBeside(kMostPassingInAFilm)), 0, 199) == 1);
  CHECK(From(KeptOthers(tracks, kStands, {}, {}, RoomBeside(kMostInAFilm - 1)), 100, 100) == 1);
  CHECK(KeptOthers(tracks, kStands, {}, {}, RoomBeside(kMostInAFilm), &count).empty() && count.more_fighters == 1);
  // With room for one more they come before who fought the person, nearer and dead by then.
  tracks[0].fought = true;
  tracks[0].died = 300;
  kept = KeptOthers(tracks, kStands, {}, {}, RoomBeside(kMostInAFilm - 1));
  CHECK(kept.size() == 1 && From(kept, 100, 100) == 1);
}

// Of two who were there for as long, one a mission placed is in the film before one of the street, who was even nearer. A fifth of the
// places is left to the street.
void AMissionsPeopleComeBeforeTheStreet() {
  KeptRoom one;
  one.people = 1;
  const std::vector<OtherTrack> two = {Standing(0, 0, 60, 105, 200), Standing(100, 0, 60, 108, 200, kGuest)};
  CHECK(From(KeptOthers(two, kStands, {}, {}, one), 100, 100) == 1);
  std::vector<OtherTrack> tracks = ACrowd(20, 600);
  for (int i = 0; i < 60; ++i) tracks.push_back(Standing(100 + i, 300, 360, 110, 180 + static_cast<float>(i) * 0.6f, kGuest));
  CHECK(From(KeptOthers(tracks, kStands), 100, 199) == 32 && From(KeptOthers(tracks, kStands), 0, 99) == 8);
  tracks.erase(tracks.begin(), tracks.begin() + 17);
  CHECK(From(KeptOthers(tracks, kStands), 100, 199) == 37 && From(KeptOthers(tracks, kStands), 0, 99) == 3);
  CHECK(PlacesOfAMission(0, 5) == 0 && PlacesOfAMission(-3, 5) == 0 && PlacesOfAMission(4, 5) == 4 && PlacesOfAMission(40, 0) == 40);
}

// A cut shows a character for half a second: they are in the film then, and nobody of the street is for so short a time. While nobody
// saw them they are not there, unlike one the person fought. Fails with the least time of the street.
void AMomentOfThemIsEnough() {
  std::vector<OtherTrack> tracks = {Standing(100, 20, 20.6, 105, 200, kGil), Standing(101, 20, 20.15, 105, 203, kGil),
                                    Standing(0, 20, 20.6, 105, 206)};
  CHECK(From(KeptOthers(tracks, kStands), 100, 100) == 1 && KeptOthers(tracks, kStands).size() == 1);
  OnFoot(&tracks[0], 50, 50.6, 130, 200);
  tracks.resize(1);
  const std::vector<KeptOther> kept = KeptOthers(tracks, kStands);
  CHECK(kept.size() == 1 && kept[0].way.parts.size() == 2 && kept[0].way.parts[1].after_gone);
}

// The car a character of the story is in has a place before those of the street that were there all along, and so has one that only
// was seen from afar with them at its wheel.
void TheirVehicleIsInTheFilm() {
  std::vector<OtherTrack> tracks;
  const auto add_car = [&](int key, double from, double until, float x) {
    OtherTrack car = Standing(key, from, until, x, 200);
    car.vehicle = true;
    car.kit = "Vehicles/Sedans/allander/Allander";
    tracks.push_back(car);
  };
  for (int i = 0; i < kMostVehiclesAtOnce; ++i) add_car(i, 0, 600, 110 + static_cast<float>(i));
  add_car(50, 500, 510, 160);
  add_car(51, 500, 510, 260);
  tracks.back().driver_kit = kGil;
  tracks.back().story = kOfTheStory;
  OtherTrack rider = Standing(100, 500, 510, 160, 200, kGil);
  for (OtherSample& sample : rider.samples) {
    sample.seated = true;
    sample.car = 50;
    sample.seat = 1;
  }
  tracks.push_back(rider);
  const std::vector<KeptOther> kept = KeptOthers(tracks, kStands);
  CHECK(From(kept, 100, 100) == 1 && From(kept, 50, 50) == 1 && From(kept, 51, 51) == 1 && From(kept, 0, 51) == kMostVehiclesAtOnce);
}

// The game makes a character anew for a cut: the one before it is seen up to 949.6 s, the new one from there to the end. Among forty who
// stand there for minutes both are in the film, one after the other, and so they are with nobody else around. Fails when the new one has
// to be there for long, and when the one before goes on standing where nobody sees them any more.
void MadeAnewAtACutTheyAreThereOnce() {
  for (const int crowd : {40, 0}) {
    Document doc(GameFilm());
    const int fps = doc.film().fps;
    Recording recording;
    recording.seconds = 956;
    recording.body = Way(0, 956, 100, 200);
    recording.others = ACrowd(crowd, 956);
    recording.others.push_back(Standing(100, 900, 949.6, 140, 200, kGil));
    recording.others.back().taken = true;
    recording.others.push_back(Standing(101, 949.6, 956, 105, 200, kGil));
    const Recorded made = AddRecordedWalk(&doc, 0, kJasonModel, "You", "Jason", recording, MeasuredGaits());
    CHECK(made.Of(100) != 0 && made.Of(101) != 0);
    const auto there = [&](double second) {
      return std::count_if(doc.shot().items.begin(), doc.shot().items.end(),
                           [&](const Item& item) { return item.kit == kGil && InScene(doc.shot(), item, second * fps, fps, MeasuredGaits()); });
    };
    for (const double second : {901.0, 930.0, 949.0, 950.0, 952.0, 955.5}) CHECK(there(second) == 1);
  }
}

// Each of the story or of a mission is told once, in the film or why not, however far off they were: the characters first. Of the
// street those who were near and are not in it, as before.
void EachOfTheStoryIsTold() {
  std::vector<OtherTrack> tracks = ACrowd(45, 600);
  tracks.push_back(Standing(100, 300, 300.4, 400, 200, kGuest));
  tracks.push_back(Standing(101, 200, 260, 104, 200, kGuest));
  tracks.push_back(Standing(102, 500, 520, 700, 200, kGil));
  tracks.push_back(Standing(103, 400, 400.1, 700, 200, "cs_abel"));
  tracks.push_back(Standing(104, 100, 160, 180, 200, kGil));
  for (OtherSample& sample : tracks.back().samples) sample.seated = true;
  KeptCount count;
  KeptOthers(tracks, kStands, {}, {}, {}, &count);
  CHECK(count.story.size() == 5);
  std::vector<int> keys;
  for (const LeftOut& one : count.story) keys.push_back(one.key);
  CHECK((keys == std::vector<int>{104, 103, 102, 101, 100}));
  if (count.story.size() == 5) {
    CHECK(count.story[0].why == LeftOutFor::kTooShort && count.story[1].why == LeftOutFor::kTooShort && count.story[2].why == LeftOutFor::kInTheFilm);
    CHECK(count.story[3].why == LeftOutFor::kInTheFilm && count.story[4].why == LeftOutFor::kTooShort);
    CHECK(std::fabs(count.story[2].away - 600) < 1 && LeftOutText(count.story[2]).find("cs_gil_reynolds, 600.0 m off") == 0);
    CHECK(LeftOutText(count.story[2]).find(": in the film") != std::string::npos);
  }
  CHECK(count.left_out.size() == static_cast<size_t>(45 - (kMostKeptPeople - 1)));
  CHECK(std::none_of(count.left_out.begin(), count.left_out.end(), [](const LeftOut& one) { return one.key >= 100; }));
}

// One of them whose seat somebody else had all the time is in no film, though there was a place for them.
void WhoseSeatWasTakenIsToldSo() {
  Document doc(GameFilm());
  Recording recording;
  recording.seconds = 60;
  recording.body = Way(0, 60, 100, 200);
  OtherTrack car = Standing(50, 0, 60, 110, 200);
  car.vehicle = true;
  car.kit = "Vehicles/Sedans/allander/Allander";
  recording.others.push_back(car);
  for (const int key : {100, 101}) {
    recording.others.push_back(Standing(key, key == 100 ? 0 : 20, key == 100 ? 60 : 40, 110, 200, key == 100 ? kGil : "cs_abel"));
    for (OtherSample& sample : recording.others.back().samples) {
      sample.seated = true;
      sample.car = 50;
      sample.seat = 1;
    }
  }
  const Recorded made = AddRecordedWalk(&doc, 0, kJasonModel, "You", "Jason", recording, MeasuredGaits());
  CHECK(made.Of(100) != 0 && made.Of(101) == 0 && made.kept.story.size() == 2);
  for (const LeftOut& one : made.kept.story) CHECK(one.why == (one.key == 100 ? LeftOutFor::kInTheFilm : LeftOutFor::kSeat));
}

}  // namespace

int main() {
  WhoComesLateHasAPlace();
  WhoOnlyWentPastHasNone();
  TheFirstRecordingHasAllItsPlaces();
  TheThirdRecordingHasAStreetToo();
  TheModelsSayWhoIsOfTheStory();
  AFullRecordingFollowsTheStory();
  ACharacterOfTheStoryIsInTheFilm();
  AMissionsPeopleComeBeforeTheStreet();
  AMomentOfThemIsEnough();
  TheirVehicleIsInTheFilm();
  MadeAnewAtACutTheyAreThereOnce();
  EachOfTheStoryIsTold();
  WhoseSeatWasTakenIsToldSo();
  return ::test::Finish("mission_people_tests");
}
