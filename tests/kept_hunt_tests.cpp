// What is kept of the police and the enemies while the director's camera is on (core/kept_hunt.h).

#include "check.h"
#include "core/kept_hunt.h"

using namespace gta6d;

namespace {

constexpr KeptHunt::Ped kLucia{0xAA, 1}, kJason{0xAA, 2}, kGuard{0xAA, 3};

KeptHunt Hunt(int stars, const KeptHunt::Ped& whose, float x = 0, std::vector<KeptHunt::Ped> fighters = {}) {
  KeptHunt hunt;
  hunt.stars = stars;
  hunt.whose = whose;
  hunt.place[0] = x;
  hunt.fighters = std::move(fighters);
  return hunt;
}

void TestItGoesOnWhereItWas() {
  const float here[3] = {10, 50, 0}, far_away[3] = {0, 0, 900};
  CHECK(HuntGoesOn(Hunt(3, kLucia), kLucia, here, false));
  CHECK(HuntGoesOn(Hunt(0, kLucia, 0, {kGuard}), kLucia, here, false));
  CHECK(!HuntGoesOn(Hunt(0, kLucia), kLucia, here, false));
  CHECK(!HuntGoesOn(Hunt(3, kLucia), kLucia, far_away, false));
  CHECK(!HuntGoesOn(Hunt(3, kLucia), kLucia, here, true));   // dying
  CHECK(!HuntGoesOn(Hunt(3, kLucia), kJason, here, false));   // another character, or made again after a death
  CHECK(!HuntGoesOn(Hunt(3, {}), {}, here, false));
}

void TestWhatIsKeptAsTheCameraComesOn() {
  const KeptHunt none;
  CHECK(KeepHunt(none, none, Hunt(2, kLucia), false).stars == 2);
  CHECK(!KeepHunt(none, none, Hunt(2, kLucia), true).any());
  // The camera on again before the stars that were given back have come.
  CHECK(KeepHunt(none, Hunt(4, kLucia, 0, {kGuard}), Hunt(0, kLucia), false).stars == 4);
  CHECK(KeepHunt(none, Hunt(4, kLucia, 0, {kGuard}), Hunt(0, kLucia), false).fighters.size() == 1);
  CHECK(KeepHunt(none, Hunt(2, kLucia), Hunt(3, kLucia), false).stars == 3);
  CHECK(KeepHunt(none, Hunt(4, kLucia), Hunt(0, kJason), false).stars == 0);
  // Kept through a recording made elsewhere, with the place it was at.
  const KeptHunt before = Hunt(3, kLucia, 700);
  CHECK(KeepHunt(before, none, Hunt(0, kLucia), false).stars == 3);
  CHECK(KeepHunt(before, none, Hunt(0, kLucia), false).place[0] == 700);
  CHECK(KeepHunt(before, none, Hunt(1, kLucia), false).stars == 1);
  CHECK(!KeepHunt(before, none, Hunt(0, kJason), false).any());
  // Held twice with somebody still at the character: the stars are not given back yet.
  constexpr KeptHunt::Ped kOther{0xAA, 4};
  const KeptHunt near_by = Hunt(3, kLucia, 100, {kGuard});
  CHECK(KeepHunt(near_by, none, Hunt(0, kLucia, 0, {kGuard}), false).stars == 3);
  CHECK(KeepHunt(near_by, none, Hunt(0, kLucia, 0, {kGuard}), false).place[0] == 100);
  CHECK(KeepHunt(near_by, none, Hunt(0, kLucia, 0, {kGuard}), false).fighters.size() == 1);
  CHECK(KeepHunt(near_by, none, Hunt(0, kLucia, 0, {kOther}), false).fighters.size() == 2);
  CHECK(KeepHunt(near_by, none, Hunt(1, kLucia), false).stars == 3);
  CHECK(KeepHunt(near_by, none, Hunt(4, kLucia), false).stars == 4);
  CHECK(KeepHunt(near_by, none, Hunt(4, kLucia), false).place[0] == 0);
  CHECK(KeepHunt(near_by, none, Hunt(4, kLucia), false).fighters.size() == 1);
  CHECK(KeepHunt(Hunt(0, kLucia, 0, {kGuard}), none, Hunt(0, kLucia, 0, {kOther}), false).fighters.size() == 2);
  CHECK(!KeepHunt(near_by, none, Hunt(0, kLucia, 0, {kGuard}), true).any());
  CHECK(KeepHunt(near_by, none, Hunt(0, kJason, 0, {kGuard}), false).stars == 0);
  // The same with the stars kept from elsewhere.
  CHECK(KeepHunt(before, none, Hunt(0, kLucia, 0, {kGuard}), false).stars == 3);
  CHECK(KeepHunt(Hunt(0, kLucia, 700, {kOther}), none, Hunt(0, kLucia, 0, {kGuard}), false).fighters.front() == kGuard);
  // No character yet: nothing is known.
  CHECK(KeepHunt(before, none, Hunt(0, {}), false).stars == 3);
}

void TestWhoIsToldToFightAgain() {
  CHECK(ToldToFightAgain("Gangs", 0) && ToldToFightAgain("Gangs", 3) && ToldToFightAgain("", 0));
  CHECK(!ToldToFightAgain("Police & Law", 0) && !ToldToFightAgain("SWAT & Tactical", 4));
  CHECK(ToldToFightAgain("Military & Coast Guard", 0) && !ToldToFightAgain("Military & Coast Guard", 4));
}

void TestTheCap() {
  for (int found = 1; found <= 6; ++found) CHECK(CapToGiveBack(found) == found);   // a mission's 3, the game's own 6
  CHECK(CapToGiveBack(0) == 6 && CapToGiveBack(-1) == 6 && CapToGiveBack(7) == 6);
}

}  // namespace

int main() {
  TestItGoesOnWhereItWas();
  TestWhatIsKeptAsTheCameraComesOn();
  TestWhoIsToldToFightAgain();
  TestTheCap();
  return test::Finish("kept_hunt_tests");
}
