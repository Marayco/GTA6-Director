// The bodies the game makes of a lead nobody plays, one after the other or beside each other (core/lead_bodies.h), and how
// they come into the film.

#include "core/lead_bodies.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/recording.h"
#include "core/ride.h"
#include "core/stood_on.h"

using namespace gta6d;

namespace {

constexpr char kJason[] = "player_story000_01";
constexpr char kStreet[] = "a_f_y_aa_hiphop_casual_mixed_mid_00";
constexpr int kThatCar = 91;

// Ticks from `from` up to, not including, `until`, 30 a second.
std::vector<OtherSample> Ticks(double from, double until, float x = 100, int car = -1) {
  std::vector<OtherSample> out;
  for (int i = 0; from + i / 30.0 < until - 1e-9; ++i) {
    OtherSample one;
    one.body.seconds = from + i / 30.0;
    one.body.place = {x, 2, 200};
    one.seated = car >= 0;
    one.car = car;
    one.seat = car >= 0 ? 1 : -1;
    out.push_back(one);
  }
  return out;
}
SeenBody Seen(double from, double until, bool died = false) { return {Ticks(from, until), died}; }
bool Near(double a, double b) { return std::fabs(a - b) < 0.05; }

// One alone is what it was seen to be.
void OneBody() {
  const std::vector<LeadBody> one = BodiesOfALead({Seen(5, 20)}, false);
  CHECK(one.size() == 1 && one[0].goes_on && !one[0].kept && one[0].There(-100) && one[0].There(1000));
  CHECK(BodiesOfALead({}, false).empty() && BodiesOfALead({}, true).empty());
  // Never seen but put away or dead: the same.
  CHECK(BodiesOfALead({SeenBody{}}, false)[0].goes_on);
}

// The game took one away after 2.3 s and made another at 3 s: both are the lead, the first until the second is there.
void OneAfterTheOther() {
  const std::vector<LeadBody> two = BodiesOfALead({Seen(0, 2.3), Seen(3, 60)}, false);
  CHECK(two[0].goes_on && two[1].goes_on);
  CHECK(Near(two[0].until, 3) && two[1].until < 0);
  CHECK(two[0].There(0) && two[0].There(2.9) && !two[0].There(3.01));
  CHECK(!two[1].There(2.9) && two[1].There(3) && two[1].There(500));
  // For half a second of the change both were there.
  const std::vector<LeadBody> change = BodiesOfALead({Seen(9.5, 60), Seen(0, 10)}, false);
  CHECK(change[0].goes_on && change[1].goes_on && Near(change[1].until, 9.5));
  // Three of them, and one of a few ticks, which is nobody.
  const std::vector<LeadBody> four = BodiesOfALead({Seen(0, 20), Seen(20.5, 24), Seen(24.2, 24.5), Seen(25, 40)}, false);
  CHECK(four[0].goes_on && four[1].goes_on && four[3].goes_on && !four[2].goes_on && !four[2].kept);
  CHECK(Near(four[0].until, 20.5) && Near(four[1].until, 25) && four[3].until < 0);
  // One that died lies where it fell, also when the next is there.
  const std::vector<LeadBody> dead = BodiesOfALead({Seen(0, 10, true), Seen(15, 60)}, false);
  CHECK(dead[0].goes_on && dead[0].until < 0 && dead[1].goes_on);
}

// A scene of the game had a second one beside the first for 1.9 s: somebody else, there while they were seen.
void BesideTheOther() {
  const std::vector<LeadBody> two = BodiesOfALead({Seen(40.89, 42.81), Seen(0, 90)}, false);
  CHECK(two[1].goes_on && two[1].until < 0 && two[1].There(41));
  CHECK(!two[0].goes_on && two[0].kept && !two[0].There(40.8) && two[0].There(41) && !two[0].There(43));
  // The same with the first one far off in a vehicle, who is looked at with every third tick.
  SeenBody far_off = Seen(0, 90);
  for (size_t i = 0; i < far_off.up.size(); ++i) {
    if (i % 3 == 0) far_off.up[i / 3] = far_off.up[i];
  }
  far_off.up.resize((far_off.up.size() + 2) / 3);
  const std::vector<LeadBody> seldom = BodiesOfALead({Seen(30, 32), far_off}, false);
  CHECK(!seldom[0].goes_on && seldom[0].kept && seldom[1].goes_on && seldom[1].until < 0);
  // Too short to be anybody.
  const std::vector<LeadBody> flicker = BodiesOfALead({Seen(40, 40.3), Seen(0, 90)}, false);
  CHECK(!flicker[0].goes_on && !flicker[0].kept);
  // The person played that lead: whoever else was there is somebody else, one alone too.
  const std::vector<LeadBody> played = BodiesOfALead({Seen(40.89, 42.81)}, true);
  CHECK(!played[0].goes_on && played[0].kept && !played[0].There(50));
}

OtherTrack Someone(int key, const std::string& kit, const std::string& name) {
  OtherTrack track;
  track.key = key;
  track.kit = kit;
  track.name = name;
  return track;
}
Recording Standing(double seconds) {
  Recording recording;
  recording.seconds = seconds;
  for (const OtherSample& one : Ticks(0, seconds, 100)) recording.body.push_back(one.body);
  return recording;
}

// A hundred of the street are nearer than any of them: the film has every body of the lead, each in its own clothes, and the
// one of a scene too.
void AllOfThemComeIn() {
  std::vector<OtherTrack> tracks;
  for (int i = 0; i < 100; ++i) {
    tracks.push_back(Someone(i, kStreet, "Passer-by"));
    tracks.back().samples = Ticks(0, 60, 101);
  }
  const std::vector<SeenBody> seen = {Seen(0, 2.3), Seen(3, 60), Seen(40.89, 42.81)};
  const std::vector<LeadBody> bodies = BodiesOfALead(seen, false);
  for (int i = 0; i < 3; ++i) {
    const LeadBody& body = bodies[static_cast<size_t>(i)];
    OtherTrack jason = Someone(200 + i, kJason, "Jason " + std::to_string(i));
    jason.samples = seen[static_cast<size_t>(i)].up;
    for (OtherSample& sample : jason.samples) sample.body.place[0] = 140;
    jason.with = body.goes_on;
    jason.fought = body.kept;
    jason.until = body.until;
    jason.dress = {DressPiece{0x600u + static_cast<uint32_t>(i)}};
    tracks.push_back(jason);
  }
  Recording recording = Standing(60);
  recording.others = tracks;
  Document doc(GameFilm());
  AddRecordedWalk(&doc, 0, kStreet, "The person", "", recording, MeasuredGaits());
  int found = 0;
  for (const Item& item : doc.shot().items) {
    if (item.kit != kJason || item.dress.empty()) continue;
    ++found;
    const int which = static_cast<int>(item.dress.front().item) - 0x600;
    const auto there = [&](double second) { return InScene(doc.shot(), item, second * doc.film().fps, doc.film().fps, MeasuredGaits()); };
    CHECK(which != 0 || (there(1) && !there(3.5) && !there(30)));
    CHECK(which != 1 || (!there(1) && there(30) && there(59)));
    CHECK(which != 2 || (!there(38) && there(42) && !there(44) && !there(59)));
  }
  CHECK(found == 3);
}

// The first body sat in a vehicle that goes on without it: it is out of the seat when the next body is there, not at the
// film's end.
void TheSeatIsFreeForTheNext() {
  OtherTrack car = Someone(kThatCar, "Vehicles/Sedans/allander/Allander", "Allander");
  car.vehicle = true;
  car.samples = Ticks(0, 20, 104);
  for (OtherSample& one : car.samples) one.seated = false;
  OtherTrack first = Someone(1, kJason, "Jason"), second = Someone(2, kJason, "Jason 2");
  first.samples = Ticks(0, 5, 104, kThatCar);
  second.samples = Ticks(6, 20, 110);
  first.with = second.with = true;
  first.until = 6;
  Recording recording = Standing(20);
  recording.others = {car, first, second};
  Document doc(GameFilm());
  AddRecordedWalk(&doc, 0, kStreet, "The person", "", recording, MeasuredGaits());
  int rode = 0;
  for (const Item& item : doc.shot().items) {
    if (item.name != "Jason") continue;
    const std::vector<Ride> rides = RidesOf(item);
    CHECK(rides.size() == 1);
    if (rides.empty()) continue;
    ++rode;
    CHECK(rides[0].until == 6 * doc.film().fps);
  }
  CHECK(rode == 1);
}

// Who is there no more from a second on does not stand on after it, though nobody of the street would be in their way.
void WhoIsGoneDoesNotStandOn() {
  for (const bool gone : {false, true}) {
    std::vector<OtherTrack> tracks = {Someone(1, kJason, "Jason")};
    tracks[0].samples = Ticks(10, 15, 140);
    if (gone) tracks[0].until = 15;
    std::vector<BodySample> path;
    for (const OtherSample& one : Ticks(0, 40, 100)) path.push_back(one.body);
    std::vector<KeptOther> kept = KeptOthers(tracks, path);
    CHECK(kept.size() == 1);
    if (kept.empty()) continue;
    PeopleStandOn(&kept, tracks, path, path, 40, {});
    CHECK((kept[0].way.parts.back().samples.back().seconds > 20) == !gone);
  }
}

}  // namespace

int main() {
  OneBody();
  OneAfterTheOther();
  BesideTheOther();
  AllOfThemComeIn();
  TheSeatIsFreeForTheNext();
  WhoIsGoneDoesNotStandOn();
  return test::Finish("lead_bodies_tests");
}
