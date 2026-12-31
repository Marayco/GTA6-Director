// Whose hands a recording looks at next (core/hand_looks.h): who takes something out is seen with it at once, however many others
// there are, and nobody is forgotten.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.h"
#include "core/hand_looks.h"
#include "core/held_things.h"

using namespace gta6d;

namespace {

constexpr float kRadians = 0.0174532925f;

// A body of a spine and two arms: 1, 6 the upper arms, 2, 7 the forearms, 3, 8 the hands, 4, 9 a finger, 5, 10 where things go.
constexpr int16_t kParents[] = {-1, 0, 1, 2, 3, 3, 0, 6, 7, 8, 8};
constexpr uint8_t kHandBits[] = {0, 0, 0, 0, kRightHand, kRightHand, 0, 0, 0, kLeftHand, kLeftHand};
constexpr int kPalms[2] = {3, 8};
constexpr size_t kBones = 11;

struct Pose {
  RawBone bones[kBones];
  Pose() {
    for (RawBone& bone : bones) {
      bone = RawBone{};
      bone.turn[3] = 1;
    }
  }
  void Turn(int bone, float degrees) {
    bones[bone].turn[0] = std::sin(degrees * kRadians * 0.5f);
    bones[bone].turn[3] = std::cos(degrees * kRadians * 0.5f);
  }
};

HandTurns Turns(const Pose& pose) {
  static const std::vector<int> bones = BonesOfTheHands(kParents, kHandBits, kBones, kPalms);
  return TurnsOf(pose.bones, kBones, bones);
}

void TestTheBonesOfTheHands() {
  const std::vector<int> bones = BonesOfTheHands(kParents, kHandBits, kBones, kPalms);
  CHECK((bones == std::vector<int>{3, 2, 8, 7, 4, 5, 9, 10}));
  const int none[2] = {-1, 40};
  CHECK((BonesOfTheHands(kParents, kHandBits, kBones, none) == std::vector<int>{4, 5, 9, 10}));
}

void TestHowFarTheyMoved() {
  Pose then, now;
  CHECK(DegreesMoved(Turns(then), Turns(now)) < 0.01f);
  now.Turn(1, 60);   // an upper arm swings
  CHECK(DegreesMoved(Turns(then), Turns(now)) < 0.01f);
  now.Turn(7, 25);
  now.Turn(4, 40);
  CHECK(std::fabs(DegreesMoved(Turns(then), Turns(now)) - 40) < 0.5f);
  // Nothing moves the finger now: that is no number, and says nothing.
  for (float& one : now.bones[4].turn) one = NAN;
  CHECK(std::fabs(DegreesMoved(Turns(then), Turns(now)) - 25) < 0.5f);
  CHECK(DegreesMoved({}, Turns(now)) == 0 && DegreesMoved({}, {}) == 0);
}

HandsDue Due(double looked, float moved = 0, bool walks = false, float away = 20) {
  HandsDue due;
  due.looked = looked;
  due.moved = moved;
  due.walks = walks;
  due.away = away;
  return due;
}

void TestWhoIsNext() {
  CHECK(WhoseHandsNext({}, 5, 1) == -1);
  CHECK(WhoseHandsNext({Due(1), Due(0), Due(2)}, 5, 1) == 1);                           // whoever waited longest
  CHECK(WhoseHandsNext({Due(1), Due(-1), Due(-1, 0, false, 4)}, 5, 1) == 2);            // never seen, the nearest first
  CHECK(WhoseHandsNext({Due(1), Due(4, 60), Due(4, 12)}, 5, 1) == 1);                   // the hands that moved the most
  CHECK(WhoseHandsNext({Due(1), Due(4, 60), Due(4, 12)}, 5, 2) == 0);                   // ... by turns with who waits
  CHECK(WhoseHandsNext({Due(1), Due(4, 28, true), Due(4, 12)}, 5, 1) == 2);             // the arms of who walks swing
  CHECK(WhoseHandsNext({Due(1), Due(4, 80, true), Due(4, 12)}, 5, 1) == 1);
  CHECK(WhoseHandsNext({Due(1), Due(4, 8)}, 5, 1) == 0);
  CHECK(WhoseHandsNext({Due(1), Due(2, 0, false, 3)}, 5, 2) == 1);                      // near: half as long
  HandsDue dies = Due(4);
  dies.falls = true;
  CHECK(WhoseHandsNext({Due(1), dies}, 5, 1) == 1 && WhoseHandsNext({Due(1), dies, Due(4, 60)}, 5, 1) == 2);
  // One of twenty puts a bag on: the bag is gone from the floor at once, so they are next whoever's turn it is.
  std::vector<HandsDue> crowd(20, Due(1, 60));
  crowd[3] = Due(-1);
  crowd[13] = Due(4.9);
  crowd[13].takes = true;
  for (uint64_t turn = 0; turn < 4; ++turn) CHECK(WhoseHandsNext(crowd, 5, turn) == 13);
  crowd[17] = Due(4.8);
  crowd[17].takes = true;
  CHECK(WhoseHandsNext(crowd, 5, 1) == 17);
}

double Part(double from, double until, double at) { return std::clamp((at - from) / (until - from), 0.0, 1.0); }

// What the forty people of a street do: so many who stand talk with their hands, a forearm turning so many degrees either way, and
// the arms of who walks swing by so many.
struct Street {
  int talk = 0;
  float by = 20;
  float swing = 14;
};

// Forty people in a street, half of them on their way, looked at every `apart` seconds. One takes a phone out for a second and a
// half: how far off the recording has the beginning and the end, the worse of both; 9 when it does not have it.
double OffBy(const Street& street, int who, double takes, double apart, double* waited) {
  constexpr int kPeople = 40;
  constexpr double kFor = 1.5;
  const double puts = takes + kFor;
  std::vector<HandTurns> then(kPeople), now(kPeople);
  std::vector<HandsDue> due(kPeople);
  std::vector<HeldLog> logs(kPeople);
  uint64_t turn = 0;
  *waited = 0;
  for (int look = 0; look * apart < 20; ++look) {
    const double at = look * apart;
    for (int i = 0; i < kPeople; ++i) {
      Pose pose;
      const bool walks = i % 2 == 0 && i != who;
      const float swing = std::sin(static_cast<float>(at) * 6.3f * (0.9f + 0.005f * static_cast<float>(i)) + static_cast<float>(i));
      pose.Turn(1, (walks ? 20.0f : 1.0f) * swing);
      pose.Turn(2, (walks ? street.swing : 2.0f) * swing + 20);
      if (!walks && i / 2 < street.talk) {
        const float at_it = std::sin(static_cast<float>(at) * 3.1f * (0.8f + 0.02f * static_cast<float>(i)) + 1.7f * static_cast<float>(i));
        pose.Turn(2, street.by * at_it + 20);
      }
      pose.Turn(6, (walks ? -20.0f : 1.0f) * swing);
      pose.Turn(7, (walks ? -street.swing : 2.0f) * swing + 20);
      if (i == who) {
        // Into the pocket, up to the ear with it, down again and out of the pocket.
        const double up = Part(takes - 0.6, takes - 0.1, at) + Part(takes, takes + 0.5, at);
        const double down = Part(puts - 0.5, puts, at) + Part(puts + 0.1, puts + 0.6, at);
        pose.Turn(2, 20 + 60 * static_cast<float>(up - down));
        pose.Turn(4, 40 * static_cast<float>(Part(takes - 0.15, takes + 0.05, at) - Part(puts - 0.05, puts + 0.15, at)));
      }
      now[static_cast<size_t>(i)] = Turns(pose);
      HandsDue& one = due[static_cast<size_t>(i)];
      one.moved = DegreesMoved(then[static_cast<size_t>(i)], now[static_cast<size_t>(i)]);
      one.walks = walks;
      one.away = 2.0f + static_cast<float>((i * 7) % kPeople);
    }
    const size_t next = static_cast<size_t>(WhoseHandsNext(due, at, ++turn));
    if (due[next].looked >= 0) *waited = std::max(*waited, at - due[next].looked);
    due[next].looked = at;
    then[next] = now[next];
    HeldThing phone;
    phone.model = 42;
    phone.bone = 77;
    std::vector<HeldThing> has;
    if (next == static_cast<size_t>(who) && at >= takes && at <= puts) has.push_back(phone);
    logs[next].Add(at, has);
  }
  const std::vector<HeldSpan> spans = logs[static_cast<size_t>(who)].Spans(0, 20);
  return spans.size() == 1 ? std::max(std::fabs(spans[0].from - takes), std::fabs(spans[0].until - puts)) : 9;
}

// Eighty such phones: how many the recording does not have, and how far off the others are at the most.
struct Phones {
  int missed = 0;
  double worst = 0;
};
Phones InAStreet(const char* what, const Street& street) {
  Phones out;
  double longest = 0;
  for (int k = 0; k < 80; ++k) {
    double waited = 0;
    // Every third tick of 60 a second, or every fourth.
    const double off = OffBy(street, k % 40, 8 + (k % 40) * 0.137, k < 40 ? 0.05 : 0.0667, &waited);
    if (off >= 9) ++out.missed;
    else out.worst = std::max(out.worst, off);
    longest = std::max(longest, waited);
  }
  // Nobody is forgotten for it: twice as long as before is the most, and five of them are near and have two turns each.
  CHECK(longest < 2 * (40 + 5) * 0.0667);
  std::printf("%s: %d of 80 missed, the others off by %.2f s at most, and nobody waited longer than %.2f s\n", what, out.missed,
              out.worst, longest);
  return out;
}

void TestAPhoneInAFullStreet() {
  const Phones calm = InAStreet("nobody else moves a hand", {});
  CHECK(calm.missed == 0 && calm.worst < 0.2);
}

// With others who move their hands too, or walk with a wide swing, it comes later but comes; with ten who talk some are missed.
void TestAPhoneAmongMovingHands() {
  const Phones five = InAStreet("five talk with their hands", {5, 20, 14});
  CHECK(five.missed == 0 && five.worst < 0.5);
  const Phones wide = InAStreet("arms that swing by 25 degrees", {0, 20, 25});
  CHECK(wide.missed == 0 && wide.worst < 0.5);
  const Phones ten = InAStreet("ten talk with their hands", {10, 20, 14});
  CHECK(ten.missed <= 8);
}

}  // namespace

int main() {
  TestTheBonesOfTheHands();
  TestHowFarTheyMoved();
  TestWhoIsNext();
  TestAPhoneInAFullStreet();
  TestAPhoneAmongMovingHands();
  return test::Finish("hand_looks_tests");
}
