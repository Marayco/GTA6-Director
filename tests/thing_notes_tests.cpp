// What the log says of the things near the leads while a recording runs, how much of it, and what is told of one that a hand got or let
// go of (core/thing_notes.h).

#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/thing_notes.h"

using namespace gta6d;

namespace {

using Does = ThingDoes;
using On = ThingHangs::On;
using Is = ThingAnswer::Is;
using All = std::vector<ThingDoes>;

constexpr uint32_t kCrate = 0x00480012, kPerson = 0x00460003, kSomebody = 0x00460009, kPickup = 0x00440007;

ThingThere Crate(float x = 0) {
  ThingThere is;
  is.number = kCrate;
  is.model = 0x1234;
  is.at[0] = x;
  is.away = 2;
  return is;
}
ThingThere OnOne(uint32_t number, float x = 0, ThingWho who = ThingWho::Person, ThingHand hand = ThingHand::Right) {
  ThingThere is = Crate(x);
  is.hangs.on = HangsOn(true, number);
  is.hangs.number = number;
  is.hangs.who = who;
  is.hangs.hand = hand;
  return is;
}

void TestWhatItHangsOn() {
  CHECK(HangsOn(false, kPerson) == On::Nothing);
  CHECK(HangsOn(true, kPerson) == On::Person);
  CHECK(HangsOn(true, kPickup) == On::Vehicle);
  CHECK(HangsOn(true, kCrate) == On::Object);
  CHECK(HangsOn(true, 0x00420001) == On::Object);   // of another of the game's stores: its number says which
  CHECK(HangsOn(true, 0) == On::NoStore);
}

void TestALoadedCrate() {
  ThingStory crate;
  CHECK((crate.Look(Crate(), 0, true, true) == All{Does::SeenFirst}));
  for (int i = 1; i < 20; ++i) CHECK(crate.Look(Crate(), i * 0.25, true, true).empty());   // it lies: nothing is said of that
  CHECK((crate.Look(OnOne(kPerson), 5.0, true, false) == All{Does::TakenUp}));
  CHECK(crate.held() && crate.was_held());
  for (int i = 1; i < 20; ++i) CHECK(crate.Look(OnOne(kPerson, i * 0.3f), 5.0 + i * 0.25, true, true).empty());   // carried
  CHECK((crate.Look(Crate(6), 10.0, true, false) == All{Does::LetGo}));
  CHECK(!crate.held() && crate.was_held());
  CHECK(std::fabs(crate.last_hold().until - crate.last_hold().since - 5.0) < 1e-9);
  CHECK(crate.last_hold().hand == ThingHand::Right && crate.last_hold().who == ThingWho::Person);
  // It comes to lie, 1 s after it last moved by more than 5 mm. That it goes needs no line of its own.
  CHECK(crate.Look(Crate(6.2f), 10.25, true, true).empty());
  CHECK(crate.Look(Crate(6.3f), 10.5, true, true).empty());
  for (const double at : {10.75, 11.0, 11.25}) CHECK(crate.Look(Crate(6.302f), at, true, true).empty());
  CHECK((crate.Look(Crate(6.302f), 11.5, true, true) == All{Does::Lies}));
  CHECK(crate.Look(Crate(6.302f), 11.75, true, true).empty());
  // The vehicle under it drives off and stops.
  CHECK((crate.Look(Crate(6.4f), 12.0, true, true) == All{Does::Goes}));
  CHECK(crate.Look(Crate(8), 12.25, true, true).empty());
  for (const double at : {12.5, 12.75, 13.0}) CHECK(crate.Look(Crate(8), at, true, true).empty());
  CHECK((crate.Look(Crate(8), 13.25, true, true) == All{Does::Lies}));
  CHECK((crate.Gone(14, true) == All{Does::Gone}));
  CHECK(crate.gone() && crate.gone_at() == 14 && crate.Gone(15, true).empty());
}

void TestFromHandToHandAndIntoAVehicle() {
  ThingStory crate;
  CHECK((crate.Look(OnOne(kPerson), 1, true, true) == All{Does::SeenFirst}));   // in the hand as the recording began
  CHECK((crate.Look(OnOne(kSomebody, 0, ThingWho::Somebody, ThingHand::Left), 3, true, true) == All{Does::LetGo, Does::TakenUp}));
  CHECK(crate.last_hold().who == ThingWho::Person && crate.last_hold().since == 1 && crate.last_hold().until == 3);
  CHECK(crate.hold().who == ThingWho::Somebody && crate.hold().hand == ThingHand::Left && crate.hold().since == 3);
  // The other hand of the same one, and the back, are no letting go.
  CHECK(crate.Look(OnOne(kSomebody, 0, ThingWho::Somebody, ThingHand::None), 4, true, true).empty());
  CHECK(crate.hold().hand == ThingHand::None && crate.hold().since == 3);
  CHECK((crate.Look(OnOne(kPickup), 5, true, true) == All{Does::LetGo}));
  CHECK(crate.Look(OnOne(kPickup), 5.5, true, true).empty());
  CHECK((crate.Look(OnOne(kPickup), 6.25, true, true) == All{Does::Lies}));
  CHECK(crate.Look(OnOne(kPickup, 5), 6.5, true, true).empty());   // the vehicle drives: something holds it
}

void TestOneThatIsNewInAHand() {
  ThingStory one, first;
  CHECK((one.Look(OnOne(kPerson), 5, true, true, true) == All{Does::TakenUp}));
  CHECK((first.Look(OnOne(kPerson), 5, true, true, false) == All{Does::SeenFirst}));
  ThingStory gone;
  gone.Look(OnOne(kPerson), 5, true, true, true);
  CHECK((gone.Gone(7, false) == All{Does::LetGo}));   // out of the hand and out of the store at once
  CHECK(gone.last_hold().until == 7 && gone.is().hangs.on == On::Nothing);
}

void TestAThingOfTheMap() {
  const auto chair = [](float x) {
    ThingThere is = Crate(x);
    is.of_the_map = true;
    return is;
  };
  ThingStory one;
  CHECK(one.Look(chair(0), 0, true, true).empty());
  CHECK(one.Look(chair(0.02f), 0.25, true, true).empty());
  CHECK((one.Look(chair(0.06f), 0.5, true, true) == All{Does::Goes}));
  for (int i = 3; i < 12; ++i) CHECK(one.Look(chair(0.06f), i * 0.25, true, true).empty());   // nothing says that it lies
  ThingThere hidden = chair(0.06f);
  hidden.shown = false;
  CHECK((one.Look(hidden, 4, true, true) == All{Does::Hidden}));
  CHECK((one.Gone(5, true) == All{Does::Gone}));
  ThingStory up;
  up.Look(chair(0), 0, true, true);
  ThingThere held = OnOne(kPickup);
  held.of_the_map = true;
  CHECK((up.Look(held, 1, true, true) == All{Does::TakenUp}));   // it became fastened
}

void TestWhatNoLineIsFor() {
  ThingStory far_off;
  far_off.Look(Crate(), 0, true, true);
  CHECK(far_off.Look(Crate(1), 0.25, false, true).empty());
  CHECK(far_off.Gone(1, false).empty());
  // Hidden and shown again and again: said once.
  ThingStory blinks;
  blinks.Look(Crate(), 0, true, true);
  ThingThere hidden = Crate();
  hidden.shown = false;
  CHECK(blinks.Look(hidden, 1, true, true).size() == 1);
  blinks.Look(Crate(), 2, true, true);
  CHECK(blinks.Look(hidden, 3, true, true).empty());
  // Between two whole looks a place is measured against nothing: a crate that slides slowly goes all the same.
  ThingStory slides;
  slides.Look(Crate(), 0, true, true);
  for (int i = 1; i < 15; ++i) CHECK(slides.Look(Crate(i * 0.01f), i / 60.0, true, false).empty());
  CHECK((slides.Look(Crate(0.15f), 0.25, true, true) == All{Does::Goes}));
}

ThingBeside Beside(uint32_t number, float off, double first) { return {number, 7, off, first}; }

void TestTheThreeSecondsAfter() {
  ThingAnswer answer;
  {
    ThingAfter after(kCrate, 10);
    for (int i = 0; i < 180; ++i) CHECK(!after.Tick(10 + i / 60.0, true, i * 0.001f, {Beside(5, 0.4f, 2)}, &answer));
    CHECK(after.Tick(13, true, 0.2f, {Beside(5, 0.4f, 2)}, &answer) && answer.is == Is::Same);
    CHECK(after.there());
  }
  {
    // Another one in its place at once, and one that lay beside it all the time and is nearer.
    ThingAfter after(kCrate, 10);
    CHECK(after.Tick(10, false, 0, {Beside(5, 0.2f, 2), Beside(6, 0.7f, 10)}, &answer));
    CHECK(answer.is == Is::Another && answer.number == 6 && answer.population == 7 && answer.later == 0 && answer.of_its_model == 2);
    CHECK(std::fabs(answer.off - 0.7f) < 1e-6f);
  }
  {
    // 100 ms later; it is there from its first tick on, whatever is said of when it was first seen after that.
    ThingAfter after(kCrate, 10);
    CHECK(!after.Tick(10, false, 0, {}, &answer));
    CHECK(!after.Tick(10.05, false, 0, {Beside(5, 0.2f, 2)}, &answer));
    CHECK(after.Tick(10.1, false, 0, {Beside(6, 0.3f, 10.1)}, &answer) && answer.is == Is::Another && std::fabs(answer.later - 0.1) < 1e-9);
  }
  {
    // The other was there first, and the old one went a little later.
    ThingAfter after(kCrate, 10);
    CHECK(!after.Tick(10, true, 0, {Beside(6, 0.3f, 9.9)}, &answer));
    CHECK(!after.Tick(10.1, true, 0, {Beside(6, 0.3f, 10.1)}, &answer));
    CHECK(after.Tick(10.2, false, 0, {Beside(6, 0.3f, 10.2)}, &answer) && answer.is == Is::Another && std::fabs(answer.later + 0.3) < 1e-9);
  }
  {
    // Away for a moment.
    ThingAfter after(kCrate, 10);
    CHECK(!after.Tick(10, false, 0, {}, &answer));
    CHECK(after.Tick(10.25, true, 0.5f, {}, &answer) && answer.is == Is::SameLater && std::fabs(answer.later - 0.25) < 1e-9 && answer.off == 0.5f);
  }
  {
    ThingAfter after(kCrate, 10);
    CHECK(!after.Tick(12.9, false, 0, {Beside(5, 0.2f, 2)}, &answer));
    CHECK(after.Tick(13, false, 0, {Beside(5, 0.2f, 2)}, &answer) && answer.is == Is::None && !after.there());
  }
}

void TestWhichOneAHandGot() {
  ThingAnswer answer;
  uint32_t lay = 0;
  {
    ThingBefore before(10, {{5, 0.9f, -1}, {6, 0.6f, 9.9}});
    CHECK(before.Tick(10, &answer, &lay) && answer.is == Is::Another && lay == 6 && std::fabs(answer.later - 0.1) < 1e-9 && answer.of_its_model == 2);
  }
  {
    ThingBefore before(10, {{5, 0.9f, -1}, {6, 0.6f, -1}});
    CHECK(before.ToAsk().size() == 2);
    CHECK(!before.Tick(10, &answer, &lay));
    before.Gone(5, 10.05);
    CHECK(before.ToAsk() == std::vector<uint32_t>{6});
    CHECK(before.Tick(10.05, &answer, &lay) && lay == 5 && std::fabs(answer.later + 0.05) < 1e-9);
  }
  {
    ThingBefore before(10, {{6, 0.6f, -1}});
    CHECK(!before.Tick(12.9, &answer, &lay));
    CHECK(before.Tick(13, &answer, &lay) && answer.is == Is::None && lay == 0);
  }
}

void TestHowManyLines() {
  ThingLines lines;
  // Six of one model, of what is told of any thing; the seventh is counted. What hands do with it has its line all the same.
  for (int i = 0; i < 6; ++i) CHECK(lines.Say(i % 3 == 0 ? Does::SeenFirst : i % 3 == 1 ? Does::Goes : Does::Lies, 1));
  CHECK(!lines.Say(Does::SeenFirst, 1) && !lines.Say(Does::Goes, 1) && !lines.Say(Does::Lies, 1));
  CHECK(lines.Say(Does::Hidden, 1) && lines.Say(Does::Gone, 1));
  CHECK(lines.SayOfAHand(ThingWho::Person));
  CHECK(lines.left_out() == 3);
  // 80 lines for anything, and no more of the 200 however few the hands have had.
  int said = 8;
  for (uint64_t model = 2; model < 500; ++model) said += lines.Say(Does::SeenFirst, model) ? 1 : 0;
  CHECK(said == 80);
  CHECK(!lines.Say(Does::Gone, 1) && !lines.SayOther());
  // The hands of the street take no more than 60 of the 120, and the leads have the rest.
  int others = 0, leads = 1;
  for (int i = 0; i < 100; ++i) others += lines.SayOfAHand(ThingWho::Somebody) ? 1 : 0;
  CHECK(others == 30);
  for (int i = 0; i < 100; ++i) leads += lines.SayOfAHand(i % 2 ? ThingWho::Person : ThingWho::OtherLead) ? 1 : 0;
  CHECK(leads == 30);
  CHECK(said + 2 * (others + leads) == ThingLines::kMost);
  ThingLines hands;
  int all = 0;
  for (int i = 0; i < 200; ++i) all += hands.SayOfAHand(ThingWho::Person) ? 1 : 0;
  CHECK(all == 100);   // two each
  CHECK(!hands.Say(Does::SeenFirst, 9));
}

void TestTheWords() {
  ThingThere is;
  is.number = 0x00480012;
  is.model = 0x1122334455667788ull;
  is.at[0] = 1.234f, is.at[1] = -2, is.at[2] = 300.5f;
  is.away = 1.26f;
  is.state = 0x40;
  is.population = 7;
  CHECK(ThingText(12.5, Does::SeenFirst, is, {}) ==
        "things: 12.50 s: seen first #00480012 0x1122334455667788 at (1.23, -2.00, 300.50), 1.3 m from the person, state 0x040, population 7, owner not asked, on nothing");
  is.other_lead = true;
  ThingHangs& hangs = is.hangs;
  hangs.on = On::Person;
  hangs.model = 0xAB;
  hangs.who = ThingWho::OtherLead;
  hangs.bone = 56;
  hangs.bone_id = 0xBADF00D;
  hangs.off[0] = 0.1f, hangs.off[1] = -0.25f, hangs.off[2] = 0;
  CHECK(ThingText(1, Does::TakenUp, is, {ThingOwner::Is::Script, 0x1A2B3C4D}) ==
        "things: 1.00 s: taken up #00480012 0x1122334455667788 at (1.23, -2.00, 300.50), 1.3 m from the other lead, state 0x040, population 7, owner script 0x1A2B3C4D, "
        "on person 0x00000000000000AB (the other lead), bone 56, id 0x0BADF00D, off it (0.100, -0.250, 0.000), turned (0.000, 0.000, 0.000, 1.000)");
  hangs.number = 0x00440007;
  hangs.on = On::Vehicle;
  CHECK(ThingHangsText(hangs) == "on vehicle #00440007 0x00000000000000AB, bone 56, off it (0.100, -0.250, 0.000), turned (0.000, 0.000, 0.000, 1.000)");
  hangs.on = On::Object;
  CHECK(ThingHangsText(hangs) == "on object #00440007 0x00000000000000AB, bone 56, off it (0.100, -0.250, 0.000)");
  hangs.on = On::NoStore;
  CHECK(ThingHangsText(hangs) == "on something that is in no store, bone 56, off it (0.100, -0.250, 0.000)");
  hangs.on = On::Loose;
  CHECK(ThingHangsText(hangs) == "loose, (0.10, -0.25, 0.00) from the middle of vehicle #00440007 0x00000000000000AB");
  const char* const names[] = {"seen first", "taken up", "let go", "goes", "lies", "hidden", "gone"};
  for (int i = 0; i < 7; ++i) CHECK(ThingText(0, static_cast<Does>(i), is, {ThingOwner::Is::Nobody, 0}).find(std::string("s: ") + names[i] + " #") != std::string::npos);

  const ThingHold hold{ThingWho::Person, ThingHand::Right, 2, 5.5};
  ThingAnswer answer;
  CHECK(ThingLetGoText(5.5, 0x12, hold, answer, {}) == "things: 5.50 s: #00000012 let go after 3.50 s in the right hand of the person: the same one, never away");
  answer.is = Is::SameLater;
  answer.later = 0.25;
  answer.off = 0.5f;
  CHECK(ThingLetGoText(5.5, 0x12, {ThingWho::Somebody, ThingHand::Left, 2, 5.5}, answer, {}) ==
        "things: 5.50 s: #00000012 let go after 3.50 s in the left hand of somebody: the same one is there 250 ms later, 0.50 m off");
  answer.is = Is::Another;
  answer.number = 0x34;
  answer.population = 7;
  answer.of_its_model = 3;
  CHECK(ThingLetGoText(5.5, 0x12, hold, answer, {ThingOwner::Is::Nobody, 0}) ==
        "things: 5.50 s: #00000012 let go after 3.50 s in the right hand of the person: it is gone, and #00000034 of its model is there 250 ms later, 0.50 m off "
        "(population 7, owner nobody; 3 of its model within 1.5 m)");
  CHECK(ThingTakenUpText(5.5, 0x12, hold, answer, {ThingOwner::Is::Ours, 0}) ==
        "things: 5.50 s: #00000012 taken up in the right hand of the person: it is gone, and #00000034 of its model is there 250 ms later, 0.50 m off "
        "(population 7, owner ours; 3 of its model within 1.5 m)");
  answer.is = Is::None;
  CHECK(ThingLetGoText(5.5, 0x12, {ThingWho::Person, ThingHand::None, 2, 5.5}, answer, {}) ==
        "things: 5.50 s: #00000012 let go after 3.50 s on the body of the person: it is gone and none of its model came within 1.5 m in 3 s");
  CHECK(ThingTakenUpText(5.5, 0x12, hold, answer, {}) ==
        "things: 5.50 s: #00000012 taken up in the right hand of the person: it is new and none of its model went within 1.5 m in 3 s");
  CHECK(ThingsSetBackText(571.25, 603.4f, 12, 9) == "things: 571.25 s: the leads were set back 603 m; 12 things gone within 1 s, 9 new");
  ThingCounts counts;
  counts.near_a_lead = 1, counts.taken_up = 2, counts.let_go = 6, counts.kept = 1, counts.another = 2, counts.not_again = 3;
  counts.on_a_vehicle = 4, counts.at_a_vehicle = 5, counts.of_the_map = 6, counts.most_ms = 1.234, counts.references = 17;
  CHECK(ThingsEndText(counts, 8) ==
        "things: 1 loose ones were near a lead, 2 taken up, 6 let go: 1 kept their number, 2 came back as another, 3 were not seen again; 4 fastened to a vehicle, "
        "5 loose at one; 6 of the map moved; 8 lines left out; a look took 1.23 ms at most, 17 references made");
}

void TestTheVehiclesOwnAxes() {
  // A vehicle that heads west: what is a metre south of its middle is a metre to its left. By the game x is east and y north.
  const float west[3] = {0, 0, 1.5707963f}, south[3] = {0, -1, 0.5f};
  float out[3];
  AlongItsAxes(south, west, out);
  CHECK(std::fabs(out[0] + 1) < 1e-5f && std::fabs(out[1]) < 1e-5f && std::fabs(out[2] - 0.5f) < 1e-5f);
  // It stays where it is on the vehicle wherever that goes and however it leans.
  const float bed[3] = {0.4f, -1.8f, 0.6f};
  const float turn[3] = {0.2f, -0.15f, 2.1f};
  const float c = std::cos(turn[2]), s = std::sin(turn[2]);
  const float cr = std::cos(turn[0]), sr = std::sin(turn[0]), cl = std::cos(turn[1]), sl = std::sin(turn[1]);
  // Lean about its length, then the rise about its side, then the heading.
  const float a[3] = {cl * bed[0] + sl * bed[2], bed[1], -sl * bed[0] + cl * bed[2]};
  const float b[3] = {a[0], cr * a[1] - sr * a[2], sr * a[1] + cr * a[2]};
  const float way[3] = {c * b[0] - s * b[1], s * b[0] + c * b[1], b[2]};
  AlongItsAxes(way, turn, out);
  for (int k = 0; k < 3; ++k) CHECK(std::fabs(out[k] - bed[k]) < 1e-5f);
}

void TestWhatIsGoneAndWhatIsNew() {
  size_t gone = 9, came = 9;
  ThingsApart({1, 2, 3, 5}, {2, 3, 4, 6, 7}, &gone, &came);
  CHECK(gone == 2 && came == 3);
  ThingsApart({}, {}, &gone, &came);
  CHECK(gone == 0 && came == 0);
}

struct Told {
  bool is_weapon = false;
  uint32_t weapon = 0;
};
struct Untold {};

void TestAWeaponWhereItIsTold() {
  uint32_t weapon = 1;
  CHECK(!ThingIsWeapon(Untold{}, &weapon, 0) && weapon == 0);
  CHECK(ThingIsWeapon(Told{true, 0x5EF9FEC4}, &weapon, 0) && weapon == 0x5EF9FEC4);
  CHECK(!ThingIsWeapon(Told{}, &weapon, 0));
  CHECK(ThingWeaponText(3, 0x12, 0xAB, 0x5EF9FEC4) == "things: 3.00 s: #00000012 0x00000000000000AB is the weapon 0x5EF9FEC4");
}

}  // namespace

int main() {
  TestWhatItHangsOn();
  TestALoadedCrate();
  TestFromHandToHandAndIntoAVehicle();
  TestOneThatIsNewInAHand();
  TestAThingOfTheMap();
  TestWhatNoLineIsFor();
  TestTheThreeSecondsAfter();
  TestWhichOneAHandGot();
  TestHowManyLines();
  TestTheWords();
  TestTheVehiclesOwnAxes();
  TestWhatIsGoneAndWhatIsNew();
  TestAWeaponWhereItIsTold();
  return test::Finish("thing_notes_tests");
}
