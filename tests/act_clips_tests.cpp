#include "core/act_clips.h"

#include <string>

#include "check.h"

using namespace gta6d;

namespace {

Item Actor(int id) {
  Item item;
  item.id = id;
  item.kind = ItemKind::Actor;
  return item;
}

Clip ActClip(const char* act, int partner, int start, int length) {
  Clip clip;
  clip.label = ActClipLabel(act, partner);
  clip.start = start;
  clip.length = length;
  return clip;
}

void LabelsGoBothWays() {
  CHECK(ActClipLabel("threaten", 25) == "Acts/threaten/25");
  std::string id;
  int partner = 0;
  CHECK(ParseActClip("Acts/threaten/25", &id, &partner) && id == "threaten" && partner == 25);
  CHECK(ParseActClip("Acts/knock-out/3", &id, &partner) && id == "knock-out" && partner == 3);
  CHECK(!ParseActClip("Acts/dance/3", &id, &partner));
  CHECK(!ParseActClip("Acts/fight/", &id, &partner));
  CHECK(!ParseActClip("Acts/fight/x2", &id, &partner));
  CHECK(!ParseActClip("Acts/fight/0", &id, &partner));
  CHECK(!ParseActClip("Scenes/Smoke & Drink/Lean Railing Front Drink Drunk (Female, Male)", &id, &partner));
  CHECK(IsActPath("Acts/fight/2") && !IsActPath("Scenes/x"));
  CHECK(ActClipTitle("Acts/threaten/25", "Hank") == "Threatens Hank");
  CHECK(ActClipTitle("Acts/fight/25", "") == "Fights actor 25");
}

// The person's film of 2026-12-17: Actor 2 (item 24) threatens Actor 3 (item 25) from frame 329.
void AnActLastsAsLongAsItsClip() {
  Shot shot;
  shot.length = 1014;
  Item a = Actor(24), b = Actor(25);
  a.clips.push_back(ActClip("threaten", 25, 329, 360));
  shot.items = {a, b};
  CHECK(ActsAt(shot, 328).empty());
  const auto inside = ActsAt(shot, 329);
  CHECK(inside.size() == 2);
  CHECK(inside.at(24).id == "threaten" && inside.at(24).partner == 25 && inside.at(24).leads);
  CHECK(inside.at(25).id == "threaten" && inside.at(25).partner == 24 && !inside.at(25).leads);
  CHECK(ActsAt(shot, 688.5).size() == 2);
  CHECK(ActsAt(shot, 689).empty());   // over where the clip ends: the two are back on their marks
}

void AnActWithNoOneIsNone() {
  Shot shot;
  Item a = Actor(24);
  a.clips.push_back(ActClip("fight", 99, 0, 100));   // no actor 99
  a.clips.push_back(ActClip("fight", 24, 100, 100));  // with itself
  Item car;
  car.id = 30;
  car.kind = ItemKind::Vehicle;
  a.clips.push_back(ActClip("fight", 30, 200, 100));  // with a vehicle
  shot.items = {a, car};
  CHECK(ActsAt(shot, 50).empty());
  CHECK(ActsAt(shot, 150).empty());
  CHECK(ActsAt(shot, 250).empty());
}

void OneActorIsInOneActAtATime() {
  Shot shot;
  Item a = Actor(1), b = Actor(2), c = Actor(3);
  a.clips.push_back(ActClip("fight", 2, 0, 100));     // 1 fights 2 from 0
  c.clips.push_back(ActClip("chase", 2, 50, 100));    // 3 chases 2 from 50: 2 is busy until 100
  b.clips.push_back(ActClip("attack", 1, 20, 40));    // 2 attacks 1 from 20: both busy already
  shot.items = {a, b, c};
  const auto at60 = ActsAt(shot, 60);
  CHECK(at60.size() == 2 && at60.at(1).partner == 2 && at60.at(2).partner == 1 && at60.at(1).leads && !at60.at(2).leads);
  CHECK(!at60.count(3));
  const auto at120 = ActsAt(shot, 120);   // the fight is over: the chase is on
  CHECK(at120.size() == 2 && at120.at(3).id == "chase" && at120.at(3).leads && at120.at(2).partner == 3);
  // Two that lead each other at the same moment: the one that began first.
  Shot both;
  Item d = Actor(4), e = Actor(5);
  d.clips.push_back(ActClip("fight", 5, 10, 100));
  e.clips.push_back(ActClip("attack", 4, 0, 100));
  both.items = {d, e};
  const auto now = ActsAt(both, 20);
  CHECK(now.size() == 2 && now.at(5).leads && now.at(5).id == "attack" && !now.at(4).leads);
}

}  // namespace

int main() {
  LabelsGoBothWays();
  AnActLastsAsLongAsItsClip();
  AnActWithNoOneIsNone();
  OneActorIsInOneActAtATime();
  return test::Finish("act_clips_tests");
}
