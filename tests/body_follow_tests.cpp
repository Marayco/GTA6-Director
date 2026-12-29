#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/body_follow.h"

using namespace gta6d;

namespace {

using Places = std::vector<int>;

constexpr uint32_t kBlock = 32;   // poses that are written together (core/body_track.h kBodyBlock)

void TestTheNearestGetThePlaces() {
  CHECK((PlacesOfTheNearest({5, 1, 3}, {-1, -1, -1}, 2) == Places{-1, 0, 1}));
  CHECK((PlacesOfTheNearest({5, 1, 3}, {-1, -1, -1}, 5) == Places{2, 0, 1}));
  CHECK((PlacesOfTheNearest({5, -1, 3}, {-1, -1, -1}, 2) == Places{1, -1, 0}));   // one who cannot be followed
  CHECK((PlacesOfTheNearest({}, {}, 2) == Places{}));
  CHECK((PlacesOfTheNearest({1}, {-1}, 0) == Places{-1}));
}

void TestAPlaceIsKept() {
  // A little nearer is no reason to change; much nearer is.
  CHECK((PlacesOfTheNearest({10, 9}, {0, -1}, 1) == Places{0, -1}));
  CHECK((PlacesOfTheNearest({10, 5}, {0, -1}, 1) == Places{-1, 0}));
  // The farthest goes first.
  CHECK((PlacesOfTheNearest({20, 30, 4}, {1, 0, -1}, 2) == Places{1, -1, 0}));
  // One who went away leaves theirs to the next.
  CHECK((PlacesOfTheNearest({-1, 9, 30}, {0, 1, -1}, 2) == Places{-1, 1, 0}));
  // Two with the same place, and places that are none.
  CHECK((PlacesOfTheNearest({3, 4, 5}, {0, 0, 7}, 3) == Places{0, 1, 2}));
}

// Twelve birds at the person's feet and as many people a little farther off: the people are followed, and the birds have what
// is left. Fails when a bird is as good as a person.
void TestAnimalsComeLast() {
  constexpr int kPlaces = 18;
  std::vector<float> distance;
  Places has;
  for (int i = 0; i < 12; ++i) distance.push_back(DistanceToFollow(false, false, 2.0f + 0.05f * i, true));
  for (int i = 0; i < 12; ++i) distance.push_back(DistanceToFollow(false, false, 10.0f + 0.4f * i));
  has.assign(distance.size(), -1);
  const auto followed = [](const Places& places, size_t from, size_t until) {
    int count = 0;
    for (size_t i = from; i < until; ++i) count += places[i] >= 0 ? 1 : 0;
    return count;
  };
  Places places = PlacesOfTheNearest(distance, has, kPlaces);
  CHECK(followed(places, 12, 24) == 12 && followed(places, 0, 12) == 6);
  // The birds were there first and have all the places: people who come up get theirs.
  for (size_t i = 0; i < has.size(); ++i) has[i] = i < 12 ? static_cast<int>(i) : -1;
  places = PlacesOfTheNearest(distance, has, 12);
  CHECK(followed(places, 12, 24) == 12 && followed(places, 0, 12) == 0);
  // And no bird takes one of theirs, nor another bird's that is as near.
  has = places;
  CHECK(PlacesOfTheNearest(distance, has, 12) == places);
  CHECK((PlacesOfTheNearest({kFollowLast + 10, kFollowLast + 9}, {0, -1}, 1) == Places{0, -1}));
  CHECK((PlacesOfTheNearest({kFollowLast + 10, kFollowLast + 5}, {0, -1}, 1) == Places{-1, 0}));
  // One that was shot is followed as somebody who falls is; one that goes with the person always.
  CHECK(DistanceToFollow(false, false, 3, true, true) == 3 && DistanceToFollow(false, true, 3, true) == 0);
  CHECK(DistanceToFollow(true, false, 3, true) < 0);
}

// A street that always has eighteen people to follow: seconds until the room of `megabytes` is full, and until there are fewer
// than twelve at once.
struct Lasted {
  int seconds = 0, crowd = 0;
};
Lasted LastsFor(int megabytes, int most, bool all_along = false) {
  constexpr double kASecond = 36 * 1820;   // bytes of one, as a recording of a bank took them, with every pose there is to be
  const uint64_t limit = static_cast<uint64_t>(megabytes) << 20;
  Lasted out;
  int last = most;
  for (double taken = 0; taken < static_cast<double>(limit) && out.seconds < 100000; ++out.seconds) {
    const int now = all_along ? most : FollowedAtOnce(static_cast<uint64_t>(taken), limit, most);
    CHECK(now <= last && last - now <= 1 && now >= kFollowAtLeast);   // one after the other
    CHECK(now >= kFollowCrowd || taken > 0.85 * static_cast<double>(limit));
    if (now >= kFollowCrowd) out.crowd = out.seconds + 1;
    last = now;
    taken += (now + 1) * kASecond;
  }
  return out;
}

// As the room fills up fewer are followed, but never fewer than the twelve there were places for before it is nearly gone: whoever
// loses theirs goes on in the film with a walk that is not theirs. Fails when all go on until nothing is left for anybody, and
// when the twelve give way from half of the room on.
void TestTheRoomLastsForTheCrowd() {
  constexpr uint64_t kLimit = 1000;
  CHECK(FollowedAtOnce(0, kLimit, 18) == 18 && FollowedAtOnce(350, kLimit, 18) == 18 && FollowedAtOnce(401, kLimit, 18) == 15);
  CHECK(FollowedAtOnce(450, kLimit, 18) == 12 && FollowedAtOnce(715, kLimit, 18) == 12 && FollowedAtOnce(850, kLimit, 18) == 12);
  CHECK(FollowedAtOnce(930, kLimit, 18) == 8 && FollowedAtOnce(1000, kLimit, 18) == kFollowAtLeast);
  CHECK(FollowedAtOnce(9000, kLimit, 18) == kFollowAtLeast && FollowedAtOnce(9, 0, 18) == 18);
  // With places for no more than a crowd they are only fewer at the end, and with places for three always three.
  CHECK(FollowedAtOnce(840, kLimit, 12) == 12 && FollowedAtOnce(840, kLimit, 10) == 10);
  CHECK(FollowedAtOnce(1000, kLimit, 10) == kFollowAtLeast);
  CHECK(FollowedAtOnce(500, kLimit, 3) == 3 && FollowedAtOnce(1000, kLimit, 3) == 3);
  // The largest room there is would last for twelve all along for 620 seconds, and for eighteen for 424.
  const Lasted large = LastsFor(504, 18), small = LastsFor(175, 18);
  CHECK(LastsFor(504, 18, true).seconds < 430 && large.seconds > 570 && large.crowd > 440);
  CHECK(small.seconds > 195 && small.crowd > 150);
  // The farthest gives way, not the lead, and one who comes near takes a place by the margin only.
  CHECK((PlacesOfTheNearest({0, 30, 12, 20}, {0, 1, 2, 3}, 4, 3) == Places{0, -1, 2, 3}));
  CHECK((PlacesOfTheNearest({0, 30, 12, 20}, {0, -1, 2, 3}, 4, 3) == Places{0, -1, 2, 3}));
  CHECK((PlacesOfTheNearest({0, 5, 12, 20}, {0, -1, 2, 3}, 4, 3) == Places{0, 3, 2, -1}));
  CHECK((PlacesOfTheNearest({0, 5}, {-1, -1}, 4, 1) == Places{0, -1}));
  CHECK((PlacesOfTheNearest({0, 5}, {0, 1}, 4, 0) == Places{-1, -1}));
}

// The poses taken of a game whose frames last `tick`: how many a second, the part of the frames, and the longest between two.
struct Taken {
  double a_second = 0, part = 0, longest = 0;
};
Taken TakenAt(double tick, double apart, double sways = 0) {
  constexpr double kFor = 60;
  PoseDue due;
  Taken out;
  int frames = 0, taken = 0;
  double at = 0, last = -1;
  for (; at < kFor; ++frames) {
    const double long_is = tick * (1 + sways * std::sin(frames * 1.7));
    if (due.Wants(at, long_is, apart)) {
      due.Took(at, long_is, apart);
      CHECK(!due.Wants(at, long_is, apart) && !due.Wants(at - tick, long_is, apart));   // none twice, and none of a moment before
      if (last >= 0) out.longest = std::max(out.longest, at - last);
      last = at;
      ++taken;
    }
    at += long_is;
  }
  out.a_second = taken / kFor;
  out.part = static_cast<double>(taken) / frames;
  return out;
}

// Poses come as often as they are to, whatever the game's frames last. Fails when each has to be a whole step after the last
// one: at 27.5 ms a frame only every second was taken.
void TestThePosesAreAsOftenAsTheyAreTo() {
  constexpr double kOthers = 1.0 / 36, kOwn = 1.0 / 75;
  for (const double sways : {0.0, 0.05, 0.15}) {
    const Taken it = TakenAt(0.0275, kOthers, sways);
    CHECK(it.part > 0.95 && it.longest < 0.0275 * 2.4);
  }
  // Slower than the poses are to be: each frame has one.
  CHECK(TakenAt(1 / 30.0, kOthers).part > 0.999 && TakenAt(0.05, kOthers).part > 0.999);
  // Twice as fast: each second frame, evenly.
  const Taken sixty = TakenAt(1 / 60.0, kOthers);
  CHECK(std::fabs(sixty.a_second - 30) < 0.1 && sixty.longest < 1 / 29.9);
  // Between them, no more than a frame longer than they are to be apart, and as many as are to be.
  for (const double tick : {0.022, 1 / 75.0, 0.0111, 1 / 144.0}) {
    const Taken it = TakenAt(tick, kOthers);
    CHECK(it.a_second > 36 * 0.9 && it.a_second < 36 * 1.1 && it.longest < kOthers + tick);
  }
  // The person's own at 60 and at 75 frames a second: all; at 144 each second.
  CHECK(TakenAt(1 / 60.0, kOwn).part > 0.999 && TakenAt(1 / 75.0, kOwn).part > 0.999);
  CHECK(std::fabs(TakenAt(1 / 144.0, kOwn).a_second - 72) < 1);
}

// A long frame, or somebody who had no place for a while: the poses go on from there, not faster to make up for it.
void TestNoPosesAreMadeUpFor() {
  PoseDue due;
  double at = 0;
  const double tick = 1 / 144.0, apart = 1 / 36.0;
  int taken = 0;
  for (int i = 0; i < 288; ++i, at += tick) {
    if (i == 144) at += 3;
    if (!due.Wants(at, tick, apart)) continue;
    due.Took(at, tick, apart);
    taken += i >= 144 ? 1 : 0;
  }
  CHECK(taken >= 34 && taken <= 38 && due.last() > 3);
}

// Who is down and neither limp nor dead is posed by the game no more: their pose is read off them. Fails when only the limp and
// the dead are.
void TestWhoIsDownIsReadOffTheSkeleton() {
  CHECK(ReadOffTheSkeleton(true, false, false, 0));
  CHECK(!ReadOffTheSkeleton(false, false, true, 3) && ReadOffTheSkeleton(false, false, true, 4));
  CHECK(!ReadOffTheSkeleton(false, true, false, 3) && ReadOffTheSkeleton(false, true, false, 4));
  CHECK(!ReadOffTheSkeleton(false, false, false, 100));   // one who stands far off is posed again when the game does
}

// A street that stays full for twenty minutes, tick by tick as plugin/body_capture.cpp takes it: the person, always more people
// around than there are places for, and with `company` the other lead and one who goes with them. A pose has the bytes that
// LastsFor counts, and bytes are counted when a block of poses is whole.
struct Street {
  double person = 0, lead = 0, with = 0, others = 0;   // until when each has a movement, seconds
  int stretches = 0;                                   // the most of anybody's
  std::vector<std::pair<double, int>> told;            // when the person is told how long it lasts, and what; 0: no more
};
// `fights`: so many seconds from one fight to the next, or 0 for none. The leads' poses have between 1200 and 5300 bytes then.
Street AFullStreet(int megabytes, int frames, bool company, double fights = 0) {
  constexpr double kFor = 20 * 60, kPose = 1820, kOwn = 1.0 / 75, kOthers = 1.0 / 36;
  struct One {
    bool with = false, lead = false;
    float distance = 0;
    double apart = kOthers;
    int place = -1;
    PoseDue due;
    uint32_t held = 0;
    double bytes = 0;   // of those
    int stretches = 0;
  };
  const uint64_t limit = static_cast<uint64_t>(megabytes) << 20;
  const double tick = 1.0 / frames;
  std::vector<One> around;
  if (company) {
    around.push_back({true, true, 4, kOwn});
    around.push_back({true, false, 5, kOthers});
  }
  for (int i = 0; i < 24; ++i) around.push_back({false, false, 2.0f + static_cast<float>(i)});
  One person{true, true, 0, kOwn};
  uint64_t bytes = 0;
  RoomFor room = RoomFor::Everybody;
  RoomTaken taken;
  RoomLasts lasts;
  LeftSaid said;
  Street out;
  const auto write = [&](One* one) {
    const uint64_t more = static_cast<uint64_t>(std::exchange(one->bytes, 0));
    bytes += more;
    (one->lead ? taken.leads : one->with ? taken.with : taken.all) += more;
    one->held = 0;
  };
  const auto take = [&](One* one, double now) {
    if (!one->due.Wants(now, tick, one->apart)) return;
    one->due.Took(now, tick, one->apart);
    one->bytes += one->lead && fights > 0 ? 3250 + 2050 * std::sin(now * 6.2832 / fights) : kPose;
    if (++one->held == kBlock) write(one);
  };
  for (int i = 0; i * tick <= kFor && bytes < limit; ++i) {
    const double now = i * tick;
    room = RoomIsFor(bytes, limit, room);
    taken.all = bytes;
    lasts.Add(now, taken);
    if (const int says = said.Of(lasts.Left(bytes, limit, room)); says != (out.told.empty() ? 0 : out.told.back().second)) out.told.emplace_back(now, says);
    std::vector<float> distance;
    Places has;
    for (const One& one : around) {
      distance.push_back(DistanceWhile(room, one.with, one.lead, DistanceToFollow(false, one.with, one.distance)));
      has.push_back(one.place);
    }
    const Places places = PlacesOfTheNearest(distance, has, 18, FollowedAtOnce(bytes, limit, 18));
    take(&person, now);
    out.person = now;
    for (size_t k = 0; k < around.size(); ++k) {
      One& one = around[k];
      if (one.place >= 0 && places[k] < 0) write(&one);   // as they lose it
      if (one.place < 0 && places[k] >= 0) out.stretches = std::max(out.stretches, ++one.stretches);
      one.place = places[k];
      if (one.place < 0) continue;
      (one.lead ? out.lead : one.with ? out.with : out.others) = now;
      take(&one, now);
    }
  }
  return out;
}

// Who has a movement after 1, 5, 10, 15 and 20 minutes: the person, the lead, who goes with them, others.
std::string WhoMoves(const Street& street) {
  std::string out;
  for (const int minute : {1, 5, 10, 15, 20}) {
    if (minute > 1) out += ' ';
    const double at = minute * 60 - 0.1;
    const std::string who = std::string(street.person >= at ? "p" : "") + (street.lead >= at ? "l" : "") + (street.with >= at ? "w" : "") + (street.others >= at ? "o" : "");
    out += who.empty() ? "-" : who;
  }
  return out;
}

// The person's own movement goes on when there is no more room for that of the street, the lead's as long as theirs, and that of
// who goes with them for a while. Fails when the last part of the room is for everybody: then all end together.
void TestTheLastPartOfTheRoomIsTheLeads() {
  struct Row {
    int megabytes, frames;
    const char* alone;     // the person and the street
    const char* company;   // ... with the lead and one who goes with them
  };
  const Row rows[] = {
      {48, 60, "p - - - -", "pl - - - -"},
      {175, 60, "po p - - -", "plwo - - - -"},
      {375, 60, "po po p - -", "plwo plwo - - -"},
      {504, 60, "po po p p -", "plwo plwo plw - -"},
      {175, 36, "po p - - -", "plwo - - - -"},
      {375, 36, "po po p p -", "plwo plwo pl - -"},
      {504, 36, "po po p p p", "plwo plwo plw - -"},
  };
  for (const Row& row : rows) {
    const Street alone = AFullStreet(row.megabytes, row.frames, false), company = AFullStreet(row.megabytes, row.frames, true);
    CHECK(WhoMoves(alone) == row.alone);
    CHECK(WhoMoves(company) == row.company);
    for (const Street& street : {alone, company}) {
      CHECK(street.stretches == 1);   // nobody is followed for a moment again
      CHECK(street.person > street.others * 1.35);
    }
    CHECK(company.lead == company.person && company.with > company.others && company.with < company.person);
  }
}

// The person is told a minute and a half before their movement ends, or in a small room as soon as it is known, and what they are
// told is so. The line comes once, and its number only goes down. Fails when how fast the room is taken is counted up to now and
// not to the last block of poses, and what was said does not stay: the line came and went eight times within six seconds. And when
// nothing is known until the street's part is taken: with 48 MB it came fourteen seconds before the end.
void TestThePersonIsToldOnce() {
  for (const int megabytes : {48, 100, 175, 375, 504}) {
    for (const int frames : {36, 60}) {
      for (const bool company : {false, true}) {
        for (const double fights : {0, 20, 40, 63, 90}) {
          const Street street = AFullStreet(megabytes, frames, company, fights);
          if (street.person > 20 * 60 - 1) continue;   // it lasts
          CHECK(!street.told.empty() && street.told.size() <= 12);
          if (street.told.empty()) continue;
          const double before = street.person - street.told.front().first, known = street.person - 8;
          CHECK(before > std::min(fights > 0 ? 60.0 : 85.0, known) && before < (fights > 0 ? 130 : 110));
          for (size_t i = 0; i < street.told.size(); ++i) {
            const auto& [at, says] = street.told[i];
            CHECK(says > 0);   // it does not go again
            if (fights > 0) continue;
            const double left = street.person - at;
            CHECK(says > left - 20 && says < left + 8 && (i == 0 || says < street.told[i - 1].second));
          }
        }
      }
    }
  }
}

// Fails when whom the room is for goes back as a track is given up, and when who goes with the person may keep a lead out.
void TestWhoIsFollowedInTheLastPart() {
  constexpr uint64_t kLimit = 1000;
  CHECK(RoomIsFor(0, kLimit, RoomFor::Everybody) == RoomFor::Everybody && RoomIsFor(899, kLimit, RoomFor::Everybody) == RoomFor::Everybody);
  CHECK(RoomIsFor(900, kLimit, RoomFor::Everybody) == RoomFor::WhoIsWith && RoomIsFor(949, kLimit, RoomFor::Everybody) == RoomFor::WhoIsWith);
  CHECK(RoomIsFor(950, kLimit, RoomFor::Everybody) == RoomFor::Leads && RoomIsFor(5000, kLimit, RoomFor::WhoIsWith) == RoomFor::Leads);
  CHECK(RoomIsFor(890, kLimit, RoomFor::WhoIsWith) == RoomFor::WhoIsWith && RoomIsFor(100, kLimit, RoomFor::Leads) == RoomFor::Leads);
  CHECK(RoomIsFor(100, 0, RoomFor::Everybody) == RoomFor::Everybody);
  // Until then everybody is as far as they are.
  CHECK(DistanceWhile(RoomFor::Everybody, false, false, 7) == 7 && DistanceWhile(RoomFor::Everybody, true, false, 0) == 0);
  CHECK(DistanceWhile(RoomFor::WhoIsWith, false, false, 7) < 0 && DistanceWhile(RoomFor::Leads, false, false, 7) < 0);
  CHECK(DistanceWhile(RoomFor::Leads, true, false, 0) < 0 && DistanceWhile(RoomFor::Leads, true, true, 0) == 0);
  // The person came in a full bus, and the other lead gets on late: with places for three, one of the bus gives theirs.
  std::vector<float> distance;
  for (int i = 0; i < 4; ++i) distance.push_back(DistanceWhile(RoomFor::WhoIsWith, true, i == 3, 0));
  const Places places = PlacesOfTheNearest(distance, {0, 1, 2, -1}, 18, 3);
  CHECK(places[3] >= 0 && std::count(places.begin(), places.end(), -1) == 1);
}

// How long the room lasts is told by how fast it was taken lately, and by whom to its end. Fails with what was taken since the
// recording began, and with what all take: the crowd is not followed to the end.
void TestHowLongTheRoomLasts() {
  constexpr uint64_t kLimit = 100000;
  RoomLasts lasts;
  RoomTaken taken;
  double now = 0;
  const auto run = [&](double seconds, uint64_t street, uint64_t with, uint64_t leads) {
    for (int i = 0; i < static_cast<int>(std::lround(seconds)); ++i) {
      lasts.Add(now, taken);
      taken.all += street + with + leads;
      taken.with += with;
      taken.leads += leads;
      now += 1;
    }
    lasts.Add(now, taken);
  };
  const auto left = [&](RoomFor room) { return lasts.Left(taken.all, kLimit, room); };
  CHECK(lasts.Left(0, kLimit, RoomFor::Everybody) < 0);
  run(4, 800, 100, 100);
  CHECK(left(RoomFor::Everybody) < 0);   // not known yet
  run(16, 800, 100, 100);
  // 70000 bytes for all of them, 5000 for the leads and who goes with them, and 5000 for the leads.
  CHECK(std::fabs(left(RoomFor::Everybody) - (70 + 25 + 50)) < 0.1);
  // The street is empty from here on: what it took before is forgotten within two minutes.
  run(121, 0, 100, 100);
  CHECK(std::fabs(left(RoomFor::Everybody) - (45800 / 200.0 + 25 + 50)) < 0.1);
  taken.all += 48000;
  run(1, 0, 100, 100);
  CHECK(std::fabs(left(RoomFor::WhoIsWith) - ((95000 - 92400) / 200.0 + 50)) < 0.1);
  CHECK(std::fabs(left(RoomFor::Leads) - 7600 / 100.0) < 0.1);
  // Between two blocks of poses it stays as it is.
  const double was = left(RoomFor::Leads);
  lasts.Add(now + 0.9, taken);
  CHECK(left(RoomFor::Leads) == was);
  // Who went with them got off: what they took counts no more.
  run(6, 0, 0, 100);
  CHECK(std::fabs(left(RoomFor::WhoIsWith) - (95000 - 93000) / 100.0 - 50) < 0.1);
  CHECK(lasts.Left(kLimit, kLimit, RoomFor::Leads) < 0 && lasts.Left(kLimit + 9, kLimit, RoomFor::Leads) < 0);
  // As much is given up of the street as comes: it lasts, and does not end in the seconds that were said last.
  RoomLasts balanced;
  for (int i = 0; i < 20; ++i) balanced.Add(i, {static_cast<uint64_t>(50000 + i % 2), 0, static_cast<uint64_t>(i * 100)});
  CHECK(balanced.Left(50000, kLimit, RoomFor::Everybody) > 10000);
  run(6, 100, 0, 0);   // the leads are not followed: nothing fills up
  CHECK(left(RoomFor::Leads) < 0);
  run(2, 0, 0, 100);   // and are again, how fast is not known yet
  CHECK(left(RoomFor::Leads) < 0);
}

void TestWhatIsSaidStays() {
  LeftSaid said;
  CHECK(said.Of(-1) == 0 && said.Of(400) == 0 && said.Of(90.5) == 0 && said.Of(89.5) == 90);
  CHECK(said.Of(91) == 90 && said.Of(99) == 90 && said.Of(-1) == 90);
  CHECK(said.Of(79) == 80 && said.Of(81) == 80 && said.Of(90) == 80 && said.Of(90.5) == 100);   // wrong by more than ten
  CHECK(said.Of(41) == 50 && said.Of(119) == 120 && said.Of(121) == 0 && said.Of(100) == 0 && said.Of(12) == 20);
  CHECK(said.Of(0.01) == 10 && said.Of(0) == 10);
}

// What is said of a recording that ran out of room is so for the people around and for the person. Fails when only the end of the
// person's is known: nothing was said of a street that walked for the last six minutes, or that it moved for eight more.
void TestWhatIsSaidOfItAfterwards() {
  CHECK(HowLongTheyMoved(-1, -1).empty());
  CHECK(HowLongTheyMoved(539.4, -1) ==
        "The movement of the people around was taken for the first 539 seconds: there is no room for more. After that they are walked again. Your own was taken to the end.");
  CHECK(HowLongTheyMoved(539.4, 1022) ==
        "The movement of the people around was taken for the first 539 seconds, your own for the first 1022 seconds: there is no room for more. After that everyone is walked again.");
  // Nobody else was there.
  CHECK(HowLongTheyMoved(-1, 604) == "The movement of the bodies was taken for the first 604 seconds: there is no room for more. After that everyone is walked again.");
}

// Many have a track while there is room, and no more than there were before as it runs out. What those have who are given up then
// is no reason to follow fewer.
void TestFewerTracksAsTheRoomRunsOut() {
  constexpr uint64_t kLimit = 1000;
  CHECK(TracksAtMost(0, kLimit) == 384 && TracksAtMost(500, kLimit) == 384 && TracksAtMost(9, 0) == 384);
  CHECK(TracksAtMost(675, kLimit) == 256 && TracksAtMost(850, kLimit) == 128 && TracksAtMost(5000, kLimit) == 128);
  size_t last = 384;
  for (uint64_t bytes = 0; bytes <= kLimit; ++bytes) {
    const size_t now = TracksAtMost(bytes, kLimit);
    CHECK(now <= last && last - now <= 1);
    last = now;
  }
  CHECK(TakenByTheCrowd({}) == 0 && TakenByTheCrowd({5, 9, 1}) == 15);
  std::vector<size_t> tracks(300, 7);
  for (size_t i = 0; i < kTracksWithoutRoom; ++i) tracks[2 * i + 1] = 1000 + i;
  CHECK(TakenByTheCrowd(tracks) == 128 * 1000 + 127 * 128 / 2);
}

TrackWorth Worth(bool cast, bool free, size_t samples) { return {cast, free, samples}; }

void TestAShortTrackGoesForANewOne() {
  CHECK(TrackToGiveUp({}) == -1);
  CHECK(TrackToGiveUp({Worth(false, true, 90), Worth(false, true, 30), Worth(false, true, 60)}) == 1);
  // Not one who is followed now, and nobody of the cast.
  CHECK(TrackToGiveUp({Worth(false, true, 90), Worth(false, false, 30), Worth(true, true, 5)}) == 0);
  CHECK(TrackToGiveUp({Worth(false, false, 30), Worth(true, true, 5)}) == -1);
  // Who was in a vehicle after all others: a driver who got out for three seconds is in the film with their car.
  TrackWorth driver = Worth(false, true, 5), other_driver = Worth(false, true, 9);
  driver.rides = other_driver.rides = true;
  CHECK(TrackToGiveUp({driver, Worth(false, true, 90), other_driver}) == 1 && TrackToGiveUp({Worth(false, true, 90), driver}) == 0);
  CHECK(TrackToGiveUp({other_driver, driver, Worth(false, false, 90)}) == 1);
}

void TestAFilmKeepsTheCastAndTheLongest() {
  using Kept = std::vector<size_t>;
  CHECK((TracksToKeep({Worth(false, true, 9), Worth(false, true, 1), Worth(true, true, 2)}, 5) == Kept{0, 1, 2}));
  // One without a sample is no track.
  CHECK((TracksToKeep({Worth(false, true, 9), Worth(true, true, 0), Worth(false, true, 2)}, 5) == Kept{0, 2}));
  // In their order, whoever comes last: the lead the person changed to late in the take.
  CHECK((TracksToKeep({Worth(false, true, 9), Worth(false, true, 1), Worth(false, true, 5), Worth(true, true, 2)}, 2) == Kept{0, 3}));
  CHECK((TracksToKeep({Worth(true, true, 3), Worth(true, true, 9)}, 1) == Kept{1}));
  CHECK(TracksToKeep({Worth(true, true, 3)}, 0).empty());
}

// Of more tracks than a film keeps it keeps those of the people it has, however short they are. Fails when the longest stay.
void TestAFilmKeepsWhoIsInIt() {
  using Kept = std::vector<size_t>;
  const auto in_film = [](int rank, size_t samples) {
    TrackWorth worth = Worth(false, true, samples);
    worth.in_film = rank;
    return worth;
  };
  CHECK((TracksToKeep({Worth(true, true, 900), Worth(false, true, 800), in_film(1, 2), in_film(0, 1)}, 2) == Kept{2, 3}));
  CHECK((TracksToKeep({Worth(true, true, 900), Worth(false, true, 800), in_film(1, 2), in_film(0, 1)}, 3) == Kept{0, 2, 3}));
  // With more of those than there is room for, the first of them.
  CHECK((TracksToKeep({in_film(2, 900), in_film(0, 5), in_film(1, 4), in_film(3, 0)}, 2) == Kept{1, 2}));
}

}  // namespace

int main() {
  TestTheNearestGetThePlaces();
  TestAPlaceIsKept();
  TestAnimalsComeLast();
  TestTheRoomLastsForTheCrowd();
  TestTheLastPartOfTheRoomIsTheLeads();
  TestWhoIsFollowedInTheLastPart();
  TestThePersonIsToldOnce();
  TestHowLongTheRoomLasts();
  TestWhatIsSaidStays();
  TestWhatIsSaidOfItAfterwards();
  TestFewerTracksAsTheRoomRunsOut();
  TestThePosesAreAsOftenAsTheyAreTo();
  TestNoPosesAreMadeUpFor();
  TestWhoIsDownIsReadOffTheSkeleton();
  TestAShortTrackGoesForANewOne();
  TestAFilmKeepsTheCastAndTheLongest();
  TestAFilmKeepsWhoIsInIt();
  return test::Finish("body_follow_tests");
}
