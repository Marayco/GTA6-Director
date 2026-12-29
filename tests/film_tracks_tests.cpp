// Which movements of a recording its film keeps (core/film_tracks.h): those of the people it has, whatever the others did.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/body_follow.h"
#include "core/body_play.h"
#include "core/brief_visits.h"
#include "core/film.h"
#include "core/film_tracks.h"
#include "core/recorded_scene.h"
#include "core/recording.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr char kLead[] = "player_story000_01";
constexpr char kStreet[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";
constexpr char kFile[] = "0123456789abcdef";
constexpr int kLong = 84, kNear = 12, kFought = 4;   // people who are far off for long, near for a moment, and who fight
constexpr int kAll = kLong + kNear + kFought + 1;    // and the person's own
constexpr int kOwnCar = 900, kSecondCar = 901, kGlimpsed = 902;   // the keys of vehicles the person was in

BodySample Body(double seconds, float x, float z) {
  BodySample sample;
  sample.seconds = seconds;
  sample.place = {x, 2, z};
  return sample;
}

// A track nobody else has the like of: its model and where it begins say whose it is.
BodyTrack TrackOf(int whose, double from, double until) {
  BodyTrack track;
  track.model = static_cast<uint64_t>(1000 + whose);
  BodyWriter writer(&track);
  BodyLayout layout;
  layout.groups = {{1, 1}};
  for (int i = 0; from + i / 30.0 < until - 1e-9; ++i) {
    BodyBone body, bone;
    body.place[0] = static_cast<float>(whose);
    body.turn_is = body.place_is = bone.turn_is = BodyIs::Value;
    writer.Add(from + i / 30.0, layout, body, &bone, 1);
  }
  writer.Finish();
  return track;
}

bool IsOf(const BodyTrack& track, int whose) { return track.model == static_cast<uint64_t>(1000 + whose); }

struct Taken {
  Recording recording;
  BodyFile file;
  std::vector<uint8_t> cast;
};

// The person stands in a street for 30 s. Everybody around has a track, those who are far off the longest ones and the first
// ones; the person's own is one of the last.
Taken AStreet() {
  Taken out;
  out.recording.seconds = 30;
  for (int i = 0; i < 900; ++i) out.recording.body.push_back(Body(i / 30.0, 100, 200));
  const auto add = [&](double from, double until, float z, bool fought) {
    const int number = static_cast<int>(out.file.tracks.size());
    OtherTrack track;
    track.key = number;
    track.kit = kStreet;
    track.name = "Passer-by " + std::to_string(number);
    track.fought = fought;
    for (int i = 0; from + i / 30.0 < until - 1e-9; ++i) {
      OtherSample one;
      one.body = Body(from + i / 30.0, 100 + static_cast<float>(i) / 30, z);
      track.samples.push_back(one);
    }
    track.movement = number;
    out.recording.others.push_back(std::move(track));
    out.file.tracks.push_back(TrackOf(number, from, until));
    out.cast.push_back(fought ? 1 : 0);
  };
  for (int i = 0; i < kLong; ++i) add(0, 28, 400.0f + static_cast<float>(i) * 0.2f, false);
  for (int i = 0; i < kNear; ++i) add(2 + i * 2, 3.8 + i * 2, 203, false);
  out.recording.movement_track = static_cast<int>(out.file.tracks.size());
  out.file.tracks.push_back(TrackOf(out.recording.movement_track, 0, 3));
  out.cast.push_back(1);
  for (int i = 0; i < kFought; ++i) add(10 + i, 11.5 + i, 230, true);
  return out;
}

// The same, but the person sits in a vehicle that stands there.
Taken AStreetFromACar() {
  Taken out = AStreet();
  out.recording.car = std::move(out.recording.body);
  out.recording.body.clear();
  out.recording.car_key = kOwnCar;
  return out;
}

Recorded Drive(Document* doc, int car, const Recording& recording) {
  RecordedDriver driver;
  driver.kit = kLead;
  driver.name = "Jason";
  return AddRecordedDrive(doc, car, "Vehicles/Sedans/allander/Allander", "Allander", "", recording, MeasuredGaits(), &driver);
}

// The people of `recording` who came into the film, as PeopleForTheFilm says them.
std::vector<size_t> WhoCame(const Recording& recording, const Recorded& made) {
  std::vector<size_t> out;
  for (const auto& one : made.by_key) {
    for (size_t i = 0; i < recording.others.size(); ++i) {
      if (!recording.others[i].vehicle && recording.others[i].key == one.first) out.push_back(i);
    }
  }
  return out;
}

const Item* Named(const Document& doc, const std::string& name) {
  for (const Item& item : doc.shot().items) {
    if (item.name == name) return &item;
  }
  return nullptr;
}

// Everybody who comes into the film moves there, however short they were seen. Fails when the 64 longest tracks are kept: those
// of people the film does not have.
void TestWhoIsInTheFilmMoves() {
  Document doc(GameFilm());
  Taken taken = AStreet();
  const std::vector<OtherTrack> were = taken.recording.others;
  const int own = taken.recording.movement_track;
  CHECK(taken.file.tracks.size() == static_cast<size_t>(kAll));
  const std::vector<size_t> said = PeopleForTheFilm(taken.recording, doc.shot());
  KeepTheFilmsTracks(&taken.recording, &taken.file, taken.cast, doc.shot(), {});
  CHECK(taken.file.tracks.size() == kBodyMostTracks);
  // The numbers went with the tracks, the person's own as well.
  const int now = taken.recording.movement_track;
  CHECK(now >= 0 && now < static_cast<int>(kBodyMostTracks) && IsOf(taken.file.tracks[static_cast<size_t>(now)], own));
  int left = 0;
  for (size_t i = 0; i < taken.recording.others.size(); ++i) {
    const OtherTrack& track = taken.recording.others[i];
    CHECK(track.movement_let_go == (track.movement < 0));
    if (track.movement < 0) continue;
    ++left;
    CHECK(static_cast<size_t>(track.movement) < taken.file.tracks.size());
    if (static_cast<size_t>(track.movement) >= taken.file.tracks.size()) continue;
    const BodyTrack& its = taken.file.tracks[static_cast<size_t>(track.movement)];
    CHECK(IsOf(its, were[i].movement) && std::fabs(its.first() - were[i].samples.front().body.seconds) < 1e-3);
  }
  CHECK(left == static_cast<int>(kBodyMostTracks) - 1);
  taken.recording.movement = kFile;
  const Recorded made = AddRecordedWalk(&doc, 0, kLead, "You", "Jason", taken.recording, MeasuredGaits());
  const HowTheyMove how = HowTheyMoveIn(doc.shot(), taken.recording, made);
  CHECK(how.people >= kNear + kFought && how.people < kLong && WhoCame(taken.recording, made) == said);
  int moves = 0;
  for (const OtherTrack& track : were) {
    if (track.movement >= kLong && Named(doc, track.name)) ++moves;
  }
  CHECK(moves == kNear + kFought);   // these are in the film ...
  CHECK(how.as_recorded == how.people && how.walk == 0 && how.no_room == 0 && how.only_sit == 0 && how.armed == 0);   // ... and all move
}

// The person was in three vehicles, one of them too short for the film, with somebody else in each: who comes in is known
// before the film is made, and nobody else is taken for one. Fails when every vehicle of the person's counts as the film's.
void TestADriveIsAskedForAsItIsMade() {
  Document doc(GameFilm());
  Taken taken = AStreetFromACar();
  Recording& recording = taken.recording;
  recording.car.resize(600);   // 20 of the 30 seconds
  for (const int key : {kSecondCar, kGlimpsed}) {
    RecordedCar car;
    car.key = key;
    car.kit = "Vehicles/Sports/banshee/Banshee";
    car.title = "Banshee " + std::to_string(key);
    const int ticks = key == kGlimpsed ? 1 : 270;
    for (int i = 0; i < ticks; ++i) car.samples.push_back(Body((key == kGlimpsed ? 29.8 : 20.5) + i / 30.0, 104, 200));
    recording.other_cars.push_back(std::move(car));
  }
  for (const int key : {kOwnCar, kSecondCar, kGlimpsed}) {
    const double from = key == kOwnCar ? 1 : 20.5;
    OtherTrack rider;
    rider.key = 1000 + key;
    rider.kit = kStreet;
    rider.name = "Rider " + std::to_string(key);
    for (int i = 0; i < 270; ++i) {
      OtherSample one;
      one.body = Body(from + i / 30.0, 104, 200);
      one.seated = true;
      one.car = key;
      one.seat = 1;
      rider.samples.push_back(one);
    }
    recording.others.push_back(std::move(rider));
  }
  const std::vector<size_t> said = PeopleForTheFilm(recording, doc.shot());
  const Recorded made = Drive(&doc, 0, recording);
  CHECK(made.cars.size() == 2 && made.cars[0] != 0 && made.cars[1] == 0);
  CHECK(Named(doc, "Rider 900") && Named(doc, "Rider 901") && !Named(doc, "Rider 902"));
  CHECK(WhoCame(recording, made) == said && said.size() > static_cast<size_t>(kNear));
}

// A second recording in the same film, in a vehicle that only passed by in the first one: it is the person's now and takes no
// room of the new one's people, so more of them come in. All of them move. Fails when it is still counted as passing by.
void TestASecondRecordingInTheSameFilm() {
  Document doc(GameFilm());
  Recording first;
  first.seconds = 10;
  for (int i = 0; i <= 300; ++i) first.body.push_back(Body(i / 30.0, 100, 200));
  for (int i = 0; i < kSeenInTheCity - kMostKeptVehicles - kMostKeptPeople - kMostKeptRiders + 1; ++i) {
    OtherTrack track;
    track.key = i;
    track.vehicle = i == 0;
    track.kit = track.vehicle ? "Vehicles/Sedans/allander/Allander" : kStreet;
    track.name = (track.vehicle ? "The car " : "Before ") + std::to_string(i);
    for (int k = 0; k < 300; ++k) {
      OtherSample one;
      one.body = Body(k / 30.0, 90 + static_cast<float>(k) / 30, 205 + static_cast<float>(i) * 3);
      track.samples.push_back(one);
    }
    first.others.push_back(std::move(track));
  }
  const Recorded before = AddRecordedWalk(&doc, 0, kLead, "You", "Jason", first, MeasuredGaits());
  const int car = before.Of(0);
  CHECK(car != 0 && before.others.size() == first.others.size());
  // One more passes by than leaves a new recording all of its room, and that one is the vehicle.
  const auto passing = [](const Item& item) { return item.passing; };
  const int pass = static_cast<int>(std::count_if(doc.shot().items.begin(), doc.shot().items.end(), passing));
  CHECK(RoomBeside(pass).people < RoomBeside(pass - 1).people);

  Taken taken = AStreetFromACar();
  const std::vector<size_t> said = PeopleForTheFilm(taken.recording, doc.shot(), {car});
  KeepTheFilmsTracks(&taken.recording, &taken.file, taken.cast, doc.shot(), {car, 0});
  taken.recording.movement = kFile;
  const Recorded made = Drive(&doc, car, taken.recording);
  CHECK(made.item == car && WhoCame(taken.recording, made) == said);
  const HowTheyMove how = HowTheyMoveIn(doc.shot(), taken.recording, made);
  CHECK(how.people >= kMostKeptPeople && how.as_recorded == how.people && how.no_room == 0 && how.walk == 0);
}

// With no more tracks than a film keeps none is touched.
void TestFewTracksStayAsTheyAre() {
  Document doc(GameFilm());
  Taken taken = AStreet();
  KeepTheFilmsTracks(&taken.recording, &taken.file, taken.cast, doc.shot(), {}, static_cast<size_t>(kAll));
  CHECK(taken.file.tracks.size() == static_cast<size_t>(kAll) && taken.recording.movement_track == kLong + kNear);
  for (const OtherTrack& track : taken.recording.others) CHECK(track.movement == track.key && !track.movement_let_go);
  // With room for few of the film's own: the person's first, then those who fought, then the others in the order the film has.
  KeepTheFilmsTracks(&taken.recording, &taken.file, taken.cast, doc.shot(), {}, 10);
  CHECK(taken.file.tracks.size() == 10 && taken.recording.movement_track >= 0);
  int fought = 0, near_by = 0;
  for (const OtherTrack& track : taken.recording.others) {
    if (track.movement < 0) continue;
    fought += track.fought ? 1 : 0;
    near_by += !track.fought && track.key >= kLong ? 1 : 0;
  }
  CHECK(fought == kFought && near_by == 9 - kFought);
}

// An actor's take has the movement of who played it, and what else there is room for: the cast's, then the longest.
void TestAnActorsTakeKeepsItsOwn() {
  Taken taken = AStreet();
  const int own = kLong + 3;   // a short one, and none of the cast
  SayWhoIsSeenToTheEnd(&taken.file.tracks);
  std::vector<bool> to_the_end;
  for (const BodyTrack& track : taken.file.tracks) to_the_end.push_back(track.to_the_end);
  const std::vector<int> now = KeepTracks(&taken.file, {own}, taken.cast);
  // What is said of them with all of them together stays with those that are kept.
  for (size_t i = 0; i < now.size(); ++i) CHECK(now[i] < 0 || taken.file.tracks[static_cast<size_t>(now[i])].to_the_end == to_the_end[i]);
  CHECK(to_the_end[0] && !to_the_end[static_cast<size_t>(own)]);
  CHECK(now.size() == static_cast<size_t>(kAll) && taken.file.tracks.size() == kBodyMostTracks && now[own] >= 0);
  if (now[own] >= 0) CHECK(IsOf(taken.file.tracks[static_cast<size_t>(now[own])], own));
  for (size_t i = 0; i < now.size(); ++i) CHECK(taken.cast[i] == 0 || now[i] >= 0);
  CHECK(std::count_if(now.begin(), now.end(), [](int one) { return one >= 0; }) == static_cast<int>(kBodyMostTracks));
  CHECK(KeepTracks(&taken.file, {-1, 500}, {}, 3).size() == kBodyMostTracks && taken.file.tracks.size() == 3);
}

// Who walks in the film although others move is said, and why. Fails when whose track went for somebody else's while the
// recording ran counts as one who was never followed.
void TestTheLogSaysWhoWalks() {
  Document doc(GameFilm());
  Taken taken = AStreet();
  taken.recording.movement = kFile;
  OtherTrack& never = taken.recording.others[static_cast<size_t>(kLong)];          // near, and never followed
  OtherTrack& no_room = taken.recording.others[static_cast<size_t>(kLong + 1)];    // followed, and let go of
  OtherTrack& given_up = taken.recording.others[static_cast<size_t>(kLong + 2)];   // followed, and given up for one who came later
  never.movement = no_room.movement = given_up.movement = -1;
  no_room.movement_let_go = true;
  given_up.movement_given_up = true;
  GunSample gun;
  gun.weapon = 0x1B06D571u;
  gun.aiming = gun.shooting = true;
  for (int i = 0; i < 10; ++i) {
    gun.seconds = 2.5 + i / 30.0;
    never.gun.push_back(gun);
  }
  const Recorded made = AddRecordedWalk(&doc, 0, kLead, "You", "Jason", taken.recording, MeasuredGaits());
  const HowTheyMove how = HowTheyMoveIn(doc.shot(), taken.recording, made);
  CHECK(how.walk == 1 && how.no_room == 1 && how.given_up == 1 && how.armed == 1 && how.as_recorded == how.people - 3);
}

// Minutes of a run from one crowd to the next, sixty people a minute, as plugin/body_capture.cpp follows them. In each minute a
// driver gets out near the person and is gone three seconds later: their car is in the film, and so are they.
struct Run {
  Recording recording;
  BodyFile file;
  int followed = 0, given_up = 0, drivers = 0;
  double person_until = 0, others_until = 0;   // seconds: the last they had a movement, and anybody around
  std::vector<double> at_once;                 // how many may be followed, in each minute
};
// `pose`: bytes of one. In the recordings of a bank and of the street before it they were 1340 to 2090 on the average.
Run ThroughTheCrowds(int minutes, int megabytes, double pose) {
  constexpr int kHz = 10, kCrowd = 59;
  const double bytes_a_look = pose * 3;   // thirty poses a second
  struct Ped {
    float x = 0, z = 0, walks = 0;
    double from = 0, until = 0, out = -1;   // `out`: when they get out of their car
    double first = -1, last = 0;            // followed
    int place = -1, track = -1;
    std::vector<OtherSample> samples;
  };
  struct Track {
    int whose = 0;
    size_t samples = 0;
    bool on = true;
  };
  unsigned number = 1;
  const auto any = [&](double from, double until) {
    number = number * 1664525u + 1013904223u;
    return static_cast<float>(from + (until - from) * (number >> 8) / 16777216.0);
  };
  // Half a minute in one place, then on at a run.
  const auto person_at = [](double now) {
    const double minute = std::floor(now / 60);
    return static_cast<float>(minute * 150 + std::max(0.0, now - minute * 60 - 30) * 5);
  };
  std::vector<Ped> peds;
  for (int minute = 0; minute < minutes; ++minute) {
    const double from = minute * 60.0;
    const auto side = [&] { return any(0, 1) < 0.5f ? 1.0f : -1.0f; };
    for (int i = 0; i < kCrowd; ++i) {
      const bool stands = i < 20;
      Ped one;
      one.x = static_cast<float>(minute * 150) + (stands ? any(-15, 15) : any(5, 140));
      one.z = (stands ? any(3, 20) : any(1, 12)) * side();
      one.walks = stands ? 0.0f : any(-1.4, 1.4);
      one.from = from + (stands ? -10 : 22);
      one.until = from + (stands ? 40 : 62);
      peds.push_back(std::move(one));
    }
    Ped driver;
    driver.x = person_at(from + 48);
    driver.z = 4;
    driver.from = from + 38;
    driver.out = from + 48;
    driver.until = from + 51;
    peds.push_back(std::move(driver));
  }

  Run out;
  out.recording.seconds = minutes * 60;
  out.at_once.resize(static_cast<size_t>(minutes));
  const uint64_t limit = static_cast<uint64_t>(megabytes) << 20;
  uint64_t bytes = 0;
  RoomFor room = RoomFor::Everybody;
  std::vector<Track> tracks;
  const auto give_one_up = [&] {
    std::vector<TrackWorth> worth;
    for (const Track& track : tracks) worth.push_back({false, !track.on, track.samples, -1, peds[static_cast<size_t>(track.whose)].out >= 0});
    const int least = TrackToGiveUp(worth);
    if (least < 0) return false;
    const Track gone = tracks[static_cast<size_t>(least)];
    bytes -= static_cast<uint64_t>(static_cast<double>(gone.samples) * bytes_a_look);
    tracks.erase(tracks.begin() + least);
    peds[static_cast<size_t>(gone.whose)].track = -1;
    for (Ped& one : peds) one.track -= one.track > least ? 1 : 0;
    ++out.given_up;
    return true;
  };
  for (int i = 0; i < minutes * 60 * kHz; ++i) {
    const double now = i / static_cast<double>(kHz);
    const float person = person_at(now);
    out.recording.body.push_back(Body(now, person, 0));
    if (bytes >= limit) continue;
    out.person_until = now;
    bytes += static_cast<uint64_t>(bytes_a_look * 2);   // sixty a second
    room = RoomIsFor(bytes, limit, room);
    std::vector<int> who, has;
    std::vector<float> distance;
    for (size_t k = 0; k < peds.size(); ++k) {
      Ped& one = peds[k];
      const float x = one.x + one.walks * static_cast<float>(now - one.from), away = std::hypot(x - person, one.z);
      if (one.track >= 0) tracks[static_cast<size_t>(one.track)].on = false;
      if (now < one.from || now >= one.until || away > 60) {
        one.place = -1;
        continue;
      }
      OtherSample sample;
      sample.body = Body(now, x, one.z);
      sample.seated = now < one.out;
      if (sample.seated) {
        sample.car = static_cast<int>(peds.size() + k);
        sample.seat = 0;
      }
      one.samples.push_back(sample);
      who.push_back(static_cast<int>(k));
      has.push_back(one.place);
      distance.push_back(DistanceWhile(room, false, false, DistanceToFollow(sample.seated, false, away)));
    }
    std::vector<size_t> sizes;
    for (const Track& track : tracks) sizes.push_back(static_cast<size_t>(static_cast<double>(track.samples) * bytes_a_look));
    const int at_once = FollowedAtOnce(TakenByTheCrowd(std::move(sizes)), limit, 18);
    out.at_once[static_cast<size_t>(now / 60)] += at_once / (60.0 * kHz);
    const std::vector<int> places = PlacesOfTheNearest(distance, has, 18, at_once);
    for (size_t k = 0; k < who.size(); ++k) {
      Ped& one = peds[static_cast<size_t>(who[k])];
      one.place = places[k];
      if (one.place >= 0 && one.track >= 0) tracks[static_cast<size_t>(one.track)].on = true;
    }
    for (const int k : who) {
      Ped& one = peds[static_cast<size_t>(k)];
      if (one.place < 0) continue;
      if (one.track < 0) {
        bool fits = true;
        while (fits && tracks.size() >= TracksAtMost(bytes, limit)) fits = give_one_up();
        if (!fits) continue;
        out.followed += one.first < 0 ? 1 : 0;
        one.first = now;
        one.track = static_cast<int>(tracks.size());
        tracks.push_back({k});
      }
      ++tracks[static_cast<size_t>(one.track)].samples;
      bytes += static_cast<uint64_t>(bytes_a_look);
      one.last = out.others_until = now;
    }
  }
  for (const Track& track : tracks) {
    const Ped& one = peds[static_cast<size_t>(track.whose)];
    out.file.tracks.push_back(TrackOf(track.whose, one.first, one.last + 1.0 / kHz));
  }
  for (size_t k = 0; k < peds.size(); ++k) {
    Ped& one = peds[k];
    if (one.samples.empty()) continue;
    OtherTrack track;
    track.key = static_cast<int>(k);
    track.kit = kStreet;
    track.name = (one.out >= 0 ? "Driver " : "Passer-by ") + std::to_string(k);
    track.samples = one.samples;
    track.movement = one.track;
    track.movement_given_up = one.first >= 0 && one.track < 0;
    out.recording.others.push_back(track);
    if (one.out < 0) continue;
    ++out.drivers;
    OtherTrack car;
    car.vehicle = true;
    car.key = static_cast<int>(peds.size() + k);
    car.kit = "Vehicles/Sedans/allander/Allander";
    car.name = "Car " + std::to_string(k);
    for (OtherSample sample : one.samples) {
      sample.seated = false;
      sample.car = sample.seat = -1;
      sample.body.place = {one.x, 2, one.z};
      car.samples.push_back(sample);
    }
    out.recording.others.push_back(std::move(car));
  }
  return out;
}

// Six hundred people in ten minutes: whoever comes into the film and was followed moves there as they did, but for a few whose movement
// the recorder let go of for others' before anybody knew who comes into the film: no more than the places of those who were there for a
// short time (core/brief_visits.h). Fails with no more than 128 tracks while the recording runs, and when a driver's goes as anybody's
// does, the shortest first: for all ten drivers.
void TestSixHundredPeopleGoBy() {
  for (const double pose : {1820.0, 900.0}) {
    Run run = ThroughTheCrowds(10, 504, pose);
    CHECK(run.recording.others.size() >= 600 && run.followed > 500 && run.given_up > 0);
    Document doc(GameFilm());
    KeepTheFilmsTracks(&run.recording, &run.file, {}, doc.shot(), {});
    CHECK(run.file.tracks.size() == kBodyMostTracks);
    run.recording.movement = kFile;
    const Recorded made = AddRecordedWalk(&doc, 0, kLead, "You", "Jason", run.recording, MeasuredGaits());
    const HowTheyMove how = HowTheyMoveIn(doc.shot(), run.recording, made);
    int drivers = 0;
    for (const OtherTrack& track : run.recording.others) {
      const Item* item = track.vehicle || track.samples.front().car < 0 ? nullptr : Named(doc, track.name);
      drivers += item && HasRealMovement(*item) ? 1 : 0;
    }
    CHECK(run.drivers == 10 && drivers == run.drivers);
    CHECK(how.people == kMostKeptPeople + run.drivers && how.as_recorded + how.given_up == how.people && how.no_room == 0);
    CHECK(how.given_up <= PlacesOfTheBrief(kMostKeptPeople, run.followed));
  }
}

// Twice that long: the tracks nobody will need do not take the room of those who come later, nor the person's. Fails when 384 may
// have one all along: then nobody around is followed after nine minutes, and the person for fifteen.
void TestACrowdThatChangesDoesNotFillTheRoom() {
  const Run run = ThroughTheCrowds(20, 504, 1820);
  CHECK(run.followed > 1000 && run.others_until > 20 * 60 - 1 && run.person_until > 20 * 60 - 1);
  CHECK(run.file.tracks.size() >= kTracksWithoutRoom);
}

// Nor are fewer followed at once for them than when no more than 128 had a track. Fails when all tracks count: 14 and 12 in the
// fourth and the fifth minute, and with poses that take less 12 from the ninth on in place of 18.
void TestMoreTracksDoNotMeanFewerAtOnce() {
  const Run run = ThroughTheCrowds(20, 504, 1820), small = ThroughTheCrowds(20, 504, 900);
  CHECK(run.at_once[2] > 17.9 && run.at_once[3] > 16.5 && run.at_once[4] > 13.5 && run.at_once[19] > 11.9);
  for (size_t minute = 0; minute < 20; ++minute) CHECK(small.at_once[minute] > (minute < 16 ? 17.9 : 16));
  CHECK(small.person_until > 20 * 60 - 1 && small.others_until > 20 * 60 - 1);
}

}  // namespace

int main() {
  TestWhoIsInTheFilmMoves();
  TestADriveIsAskedForAsItIsMade();
  TestASecondRecordingInTheSameFilm();
  TestFewTracksStayAsTheyAre();
  TestAnActorsTakeKeepsItsOwn();
  TestTheLogSaysWhoWalks();
  TestSixHundredPeopleGoBy();
  TestACrowdThatChangesDoesNotFillTheRoom();
  TestMoreTracksDoNotMeanFewerAtOnce();
  return test::Finish("film_tracks_tests");
}
