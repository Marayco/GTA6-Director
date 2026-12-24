// What an actor holds and the cash around it (core/hand_props.h): the list, the spread, the film's edits and its file.

#include <cmath>
#include <set>
#include <string>

#include "check.h"
#include "core/actor_copy.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/hand_props.h"
#include "core/model_key.h"

using namespace gta6d;

namespace {

const Item* Find(const Document& doc, int id) {
  for (const Item& item : doc.shot().items)
    if (item.id == id) return &item;
  return nullptr;
}

// Every prop once, by a key the film can keep, and a model of the game's own (Kerosene's data/objects.txt names).
void TestTheList() {
  std::set<std::string> keys, models;
  for (const HandProp& prop : HandProps()) {
    CHECK(keys.insert(prop.key).second);
    CHECK(models.insert(prop.model).second);
    CHECK(std::string(prop.model).rfind("prop_am_", 0) == 0);
    CHECK(ModelKey(prop.model) != 0);
    CHECK(FindHandProp(prop.key) == &prop);
    const HandFit right = FitFor(prop, false), left = FitFor(prop, true);
    // The prop handles of the hands, where the game fastens what a hand holds: seen in the game, a stack held right.
    CHECK(std::string(right.bone) == "ph_r_hand");
    CHECK(std::string(left.bone) == (prop.grip == Grip::Microphone ? "skel_l_hand" : "ph_l_hand"));
  }
  CHECK(keys.count("cash-stack") && keys.count("cash-roll") && keys.count("used-bills") && keys.count("cigar"));
  CHECK(FindHandProp("") == nullptr && FindHandProp("briefcase") == nullptr);
}

// The hand closes round what it holds: the game's own
// hold for each prop and hand, a woman's where the game has one, and where the thing goes with none.
void TestTheGrips() {
  for (const HandProp& prop : HandProps()) {
    const GripClip right = GripFor(prop, false, false), left = GripFor(prop, true, false);
    CHECK(right.dict.empty() == left.dict.empty());
    if (prop.grip == Grip::None) {   // a stand is not held in a fist
      CHECK(std::string(prop.group) == "Stage");
      CHECK(right.dict.empty());
      continue;
    }
    // The game has no item clips with a microphone: its hold is a moment of a show in its story.
    const bool microphone = prop.grip == Grip::Microphone;
    CHECK(right.dict != left.dict && (right.phase > 0 && left.phase > 0) == microphone);
    CHECK(right.dict.rfind(microphone ? "cin@clb_party_mcs9_" : "ambient@iteminteraction@", 0) == 0);
    CHECK(microphone || std::string(right.clip) == "base");
    // Without a grip: from the hand's own bone, within the hand's reach, the two hands each other's mirror.
    const HandFit r = FitWithoutGrip(prop, false), l = FitWithoutGrip(prop, true);
    CHECK(std::string(r.bone) == "skel_r_hand" && std::string(l.bone) == "skel_l_hand");
    CHECK(r.offset[0] == l.offset[0] && r.offset[1] == l.offset[1] && r.offset[2] == -l.offset[2]);
    CHECK(std::hypot(l.offset[0], l.offset[1], l.offset[2]) > 0.05f && std::hypot(l.offset[0], l.offset[1], l.offset[2]) < 0.27f);
  }
  const HandProp& bottle = *FindHandProp("water-bottle");
  CHECK(GripFor(bottle, true, false).dict == "ambient@iteminteraction@drink@waterbottle@lefthand@male@1h@low");
  CHECK(GripFor(bottle, true, true).dict == "ambient@iteminteraction@drink@waterbottle@lefthand@female@low");
  CHECK(GripFor(*FindHandProp("phone-2"), false, true).dict == "ambient@iteminteraction@cellphone@rh@heldatside");
  // A clip made with such a thing in the hand holds it with its own fingers.
  CHECK(HoldsItself(bottle, true, "Performances/Hanging out/Hangout, drinking cheers can low-key"));
  CHECK(!HoldsItself(*FindHandProp("flashlight"), true, "Performances/Hanging out/Hangout, drinking cheers can low-key"));
  CHECK(HoldsItself(bottle, true, "Performances/Drinks/Hold a beer bottle up (left hand)"));
  CHECK(!HoldsItself(bottle, false, "Performances/Drinks/Hold a beer bottle up (left hand)"));
  CHECK(HoldsItself(*FindHandProp("phone"), false, "Performances/Flexing/Selfie poses/Selfie 1") && !HoldsItself(bottle, true, ""));
}

// Cash on the floor: as many as asked (no more than the most), around the feet but never on them, and the same each time.
void TestTheSpread() {
  CHECK(SpreadCash(0).empty() && SpreadCash(-3).empty());
  CHECK(SpreadCash(kMostFloorCash + 10).size() == static_cast<size_t>(kMostFloorCash));
  const std::vector<FloorCash> some = SpreadCash(14);
  CHECK(some.size() == 14u);
  for (const FloorCash& one : some) {
    const float reach = std::hypot(one.across, one.along);
    CHECK(reach >= 0.44f && reach <= 2.0f);
    CHECK(one.turn >= 0 && one.turn < 6.3f);
    CHECK(std::string(one.model).find("cash") != std::string::npos);
  }
  const std::vector<FloorCash> again = SpreadCash(14);
  for (size_t i = 0; i < some.size(); ++i) CHECK(some[i].across == again[i].across && some[i].model == again[i].model);
  // A bigger spread keeps the smaller one's pieces where they were: more cash only adds.
  const std::vector<FloorCash> more = SpreadCash(24);
  for (size_t i = 0; i < some.size(); ++i) CHECK(more[i].along == some[i].along);
}

// One undo step each; nothing for what is not an actor, a prop not listed, or what is there already.
void TestTheFilmKeepsThem() {
  Document doc(GameFilm());
  const int car = doc.AddItem(ItemKind::Vehicle, "Banshee");
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  CHECK(HoldInHand(&doc, ann, false, "cash-stack"));
  CHECK(Find(doc, ann)->hold_right == "cash-stack" && Find(doc, ann)->hold_left.empty());
  CHECK(!HoldInHand(&doc, ann, false, "cash-stack"));
  CHECK(!HoldInHand(&doc, ann, true, "briefcase"));
  CHECK(!HoldInHand(&doc, car, false, "cigar"));
  CHECK(HoldInHand(&doc, ann, true, "cigar"));
  CHECK(CashOnTheFloor(&doc, ann, 14));
  CHECK(!CashOnTheFloor(&doc, ann, 14));
  CHECK(!CashOnTheFloor(&doc, car, 6));
  CHECK(CashOnTheFloor(&doc, ann, 999) && Find(doc, ann)->floor_cash == kMostFloorCash);
  CHECK(doc.Undo());
  CHECK(Find(doc, ann)->floor_cash == 14);
  CHECK(doc.Undo());
  CHECK(Find(doc, ann)->floor_cash == 0 && Find(doc, ann)->hold_left == "cigar");
  CHECK(doc.Undo());
  CHECK(Find(doc, ann)->hold_left.empty() && Find(doc, ann)->hold_right == "cash-stack");
  CHECK(HoldInHand(&doc, ann, false, std::string()));
  CHECK(Find(doc, ann)->hold_right.empty());
  // A copy of an actor holds what it held.
  CHECK(HoldInHand(&doc, ann, false, "cash-roll"));
  const Item copy = CopyOfActor(*Find(doc, ann), {1.0f, 0.0f, 0.0f});
  CHECK(copy.hold_right == "cash-roll");
}

// A hand on the weapon holds nothing else: any weapon has the right hand, a long gun the left too. Fails if a prop
// is put in a hand a weapon has, or a free hand is refused.
void TestAHandOnTheWeaponHoldsNothingElse() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  const auto arm = [&](const std::string& weapon) {
    if (Item* edit = doc.EditItem(ann, "weapon")) edit->weapon = weapon;
    doc.EndGesture();
  };
  CHECK(WeaponInHand(*Find(doc, ann), false).empty() && WeaponInHand(*Find(doc, ann), true).empty());
  arm("none");
  CHECK(WeaponInHand(*Find(doc, ann), false).empty());
  arm("Weapons/pistol/Duke 1922/0x63701876");
  CHECK(WeaponInHand(*Find(doc, ann), false) == "Duke 1922");
  CHECK(WeaponInHand(*Find(doc, ann), true).empty());
  CHECK(!HoldInHand(&doc, ann, false, "cash-stack"));
  CHECK(HoldInHand(&doc, ann, true, "cash-stack"));
  arm("Weapons/smg/AdB PD-90/0x78F78BAD");
  CHECK(WeaponInHand(*Find(doc, ann), true) == "AdB PD-90");
  CHECK(!HoldInHand(&doc, ann, true, "cigar"));
  CHECK(HoldInHand(&doc, ann, true, std::string()));   // emptied, always
  // The weapon gone, the hands are free again.
  arm(std::string());
  CHECK(HoldInHand(&doc, ann, false, "cash-roll") && HoldInHand(&doc, ann, true, "cigar"));
}

// A saved film keeps them; a prop this editor does not know, or too much cash, is read as none or as the most.
void TestASavedFilmKeepsThem() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  const int bob = doc.AddItem(ItemKind::Actor, "Bob");
  CHECK(HoldInHand(&doc, ann, false, "used-bills"));
  CHECK(HoldInHand(&doc, ann, true, "cash-envelope"));
  CHECK(CashOnTheFloor(&doc, ann, 24));
  const std::string text = FilmToText(doc.film());
  CHECK(text.find("\"hold_right\": \"used-bills\"") != std::string::npos);
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error));
  for (const Item& item : read.shots[0].items) {
    if (item.id == ann) CHECK(item.hold_right == "used-bills" && item.hold_left == "cash-envelope" && item.floor_cash == 24);
    if (item.id == bob) CHECK(item.hold_right.empty() && item.hold_left.empty() && item.floor_cash == 0);
  }
  Film odd = doc.film();
  for (Item& item : odd.shots[0].items) {
    if (item.id == ann) {
      item.hold_right = "golden-gun";
      item.floor_cash = 5000;
    }
  }
  Film mended;
  CHECK(FilmFromText(FilmToText(odd), &mended, &error));
  for (const Item& item : mended.shots[0].items) {
    if (item.id == ann) CHECK(item.hold_right.empty() && item.hold_left == "cash-envelope" && item.floor_cash == kMostFloorCash);
  }
  // A film without them is written as before.
  Document plain(GameFilm());
  plain.AddItem(ItemKind::Actor, "Cy");
  const std::string plain_text = FilmToText(plain.film());
  CHECK(plain_text.find("hold_") == std::string::npos && plain_text.find("floor_cash") == std::string::npos);
}

// The game says for good that the grip is gone: a film that stands lets the world run 0.15 s for each tell, and still comes
// to a stand.
void TestAGripIsNotToldWithoutEnd() {
  CHECK(!GripMayBeToldAgain(true, 99, 0) && GripMayBeToldAgain(true, 100, 50));
  double world = 0, told = 0, left = 0.15;
  int again = 0;
  for (int tick = 0; tick < 300; ++tick) {
    if (left > 0) {
      left -= 1.0 / 30;
      world += 1000.0 / 30;
    }
    if (GripMayBeToldAgain(false, world - told, again)) {
      ++again;
      told = world;
      left = 0.15;
    }
  }
  CHECK(again == 2 && left <= 0 && world < 700);
}

}  // namespace

int main() {
  TestAGripIsNotToldWithoutEnd();
  TestTheList();
  TestTheGrips();
  TestTheSpread();
  TestTheFilmKeepsThem();
  TestAHandOnTheWeaponHoldsNothingElse();
  TestASavedFilmKeepsThem();
  return test::Finish("hand_props_tests");
}
