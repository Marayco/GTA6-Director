// What a piece the wardrobe does not list covers, and what of the look under a recording's clothes comes off for it
// (core/clothes_cover.h, core/dress.h).

#include "core/clothes_cover.h"

#include <algorithm>
#include <string>
#include <vector>

#include "check.h"
#include "core/dress.h"
#include "core/film_io.h"

using namespace gta6d;

namespace {

const WardrobeData& Book() {
  static const WardrobeData data = [] {
    const std::string text =
        "C|0|T-Shirts & Tops|0|T|T|tshirts tanktops|T|T\n"
        "C|1|Pants|0|T|T|pants|L|L\n"
        "C|2|Shoes|0|T|T|shoes boots|F|F\n"
        "C|3|Hats & Caps|0|T|T|hats|H|H\n"
        "G|0|u|r|Tee\nP|00000601||White|c|||||\nP|00000602||Black|c|||||\n"
        "G|1|u|r|Jeans\nP|00000603||Blue|c|||||\nP|00000604||Black|c|||||\n"
        "G|2|u|r|Boots\nP|00000605||Black|c|||||\nP|00000606||White|c|||||\n"
        "G|3|u|r|Cap\nP|00000607||White|c|||||\n";
    WardrobeData read;
    std::string error;
    CHECK(ParseWardrobe(text, &read, &error));
    return read;
  }();
  return data;
}

using List = std::vector<DressPiece>;
constexpr uint32_t kOwnTee = 0x602, kOwnJeans = 0x604, kOwnBoots = 0x606;   // of the look
const DressPiece kJeans{0x603}, kBoots{0x605}, kUnheardOf{0xEC4BD2DEu};

struct On {
  uint32_t item = 0;
  std::string part;
};
// A ped in its look, and how it was dressed.
struct Ped {
  std::vector<On> worn = {{kOwnTee, "tshirts"}, {kOwnJeans, "pants"}, {kOwnBoots, "shoes"}};
  std::vector<uint32_t> undress;
  bool Wears(uint32_t item) const {
    return std::any_of(worn.begin(), worn.end(), [&](const On& one) { return one.item == item; });
  }
  std::vector<uint32_t> Items() const {
    std::vector<uint32_t> items;
    for (const On& one : worn) items.push_back(one.item);
    return items;
  }
  void Off(uint32_t item) {
    worn.erase(std::remove_if(worn.begin(), worn.end(), [&](const On& one) { return one.item == item; }), worn.end());
  }
};

// As the host does it (plugin/director.cpp OwnLeftOn and DressOne): what sticks out from under the list, then one step after
// another. The piece the wardrobe does not list is worn in `part`, and `known` whether the film says so; `takes`: the game
// takes it.
Ped Dressed(const List& dress, const std::string& part, bool known, bool takes, bool body = true) {
  Ped ped;
  const std::vector<DressPart> parts = known ? std::vector<DressPart>{{kUnheardOf.item, Joaat(part)}} : std::vector<DressPart>{};
  const unsigned held = HeldPlaces(Book(), dress, parts, ped.Items());
  for (const On& one : ped.worn) {
    if (!StaysOn({Joaat(one.part)}, body, held)) ped.undress.push_back(one.item);
  }
  DressState state;
  state.body = body;
  for (int steps = 0; steps < 50; ++steps) {
    state.covers.clear();
    if (known) {
      std::vector<DressPart> all = parts;
      for (const On& one : ped.worn) all.push_back({one.item, Joaat(one.part)});
      state.covers = CoversByItem(all);
    }
    const DressStep step = NextDressStep(Book(), ped.Items(), dress, ped.undress, state);
    if (step.kind == DressStep::Kind::Done) return ped;
    if (step.kind == DressStep::Kind::Remove) {
      ped.Off(step.item);
    } else if (step.kind == DressStep::Kind::Wear) {
      const bool listed = FindPiece(Book(), step.piece) != nullptr;
      if (!listed && !takes) {
        state.refused.insert(PieceKey(step.piece.item, step.piece.pack));
        continue;
      }
      ped.worn.push_back({step.piece.item, listed ? "" : part});
      state.applied.push_back(step.piece);
    } else {
      CHECK(!"nothing else is to be done here");
      return ped;
    }
  }
  CHECK(!"the dressing never ended");
  return ped;
}

// Every covering part covers something, and nothing else does.
void WhatAPartCovers() {
  for (const char* name : {"undies", "bras", "lingerie", "swimsuit", "shirts", "tshirts", "tanktops", "sweatshirts", "hoodies", "jackets",
                           "coats", "vests", "gilets", "dress", "costume", "cycling", "pants", "shorts", "skirts", "shoes", "boots",
                           "socks", "gloves", "armortorso", "armorarm", "armorleg"}) {
    for (const char* copy : {"", "alt", "proxy"}) {
      const uint32_t category = Joaat(std::string(copy) + name);
      CHECK(IsCoveringCategory(category) && CoversOf({category}) != 0 && CoversOf({category}) == CoversOf({Joaat(name)}));
    }
  }
  for (const char* name : {"hats", "watches", "necklaces", "hair", "heads", "basetops", "bodyuppers"}) CHECK(CoversOf({Joaat(name)}) == 0);
  CHECK(CoversOf({}) == 0);
  CHECK(CoversOf({Joaat("tshirts")}) == kPlaceTop && CoversOf({Joaat("hats"), Joaat("pants")}) == kPlaceLegs);
  CHECK(CoversOf({Joaat("dress")}) == (kPlaceTop | kPlaceLegs));
  CHECK((CoversOf({Joaat("gloves")}) & CoversOf({Joaat("tshirts"), Joaat("pants"), Joaat("shoes"), Joaat("armortorso")})) == 0);
}

// Bare to the waist, with a thing on that the wardrobe does not list and that covers nothing: the look's T-shirt comes off,
// and its trousers and boots do for those of the recording.
void ABareChestStaysBare() {
  const List dress = {kBoots, kJeans, kUnheardOf};
  for (const bool takes : {true, false}) {
    const Ped ped = Dressed(dress, "necklaces", true, takes);
    CHECK(!ped.Wears(kOwnTee) && !ped.Wears(kOwnJeans) && !ped.Wears(kOwnBoots));
    CHECK(ped.Wears(kJeans.item) && ped.Wears(kBoots.item) && ped.Wears(kUnheardOf.item) == takes);
  }
  // Nobody wrote down what it is (recordings before 0.3.0), or there is no body under the clothes: nothing of the look that
  // covers it comes off for that, but what a listed piece takes the place of.
  CHECK(Dressed(dress, "necklaces", false, true).Wears(kOwnTee));
  CHECK(Dressed(dress, "necklaces", true, true, false).Wears(kOwnTee));
}

// A top the wardrobe does not list: the look's own stays only if the game does not take it, and nothing else of the look does.
void OnlyItsOwnPlaceIsKept() {
  const List dress = {kBoots, kUnheardOf};
  const Ped on = Dressed(dress, "tanktops", true, true);
  CHECK(on.Wears(kUnheardOf.item) && !on.Wears(kOwnTee) && !on.Wears(kOwnJeans) && !on.Wears(kOwnBoots));
  const Ped off = Dressed(dress, "tanktops", true, false);
  CHECK(!off.Wears(kUnheardOf.item) && off.Wears(kOwnTee) && !off.Wears(kOwnJeans) && !off.Wears(kOwnBoots));
  // The film is told to take off nothing that may have to stay: another version of the plugin goes by that too.
  CHECK(std::find(off.undress.begin(), off.undress.end(), kOwnTee) == off.undress.end());
  // One of its look that has it on already holds nothing back.
  CHECK(HeldPlaces(Book(), dress, {{kUnheardOf.item, Joaat("tanktops")}}, {kUnheardOf.item, kOwnTee}) == 0);
  // Of two such pieces with one nobody knows, every place is held.
  CHECK(HeldPlaces(Book(), {kUnheardOf, DressPiece{0x51BF2F7Eu}}, {{kUnheardOf.item, Joaat("hats")}}, {}) == ~0u);
  CHECK(HeldPlaces(Book(), {kBoots, kJeans}, {}, {}) == 0);
}

// Trousers of the look that the wardrobe does not list stay on while the recording's have yet to load, as listed ones do:
// nobody's legs are bare meanwhile.
void WhatNobodyListsWaitsToo() {
  constexpr uint32_t kOwnUnlisted = 0x900;
  const List dress = {kBoots, kJeans, kUnheardOf};
  for (const char* part : {"pants", "hats"}) {
    DressState state;
    state.body = true;
    state.applied = {kBoots, kUnheardOf};
    state.given_up = {PieceKey(kJeans.item, kJeans.pack)};
    state.covers = CoversByItem({{kOwnUnlisted, Joaat(part)}, {kUnheardOf.item, Joaat("necklaces")}});
    std::vector<uint32_t> worn = {kOwnUnlisted, kBoots.item, kUnheardOf.item};
    const DressStep waits = NextDressStep(Book(), worn, dress, {kOwnUnlisted}, state);
    const bool trousers = std::string(part) == "pants";
    CHECK(waits.kind == (trousers ? DressStep::Kind::Done : DressStep::Kind::Remove));   // a hat holds nobody up
    state.given_up.clear();
    const DressStep wear = NextDressStep(Book(), worn, dress, {kOwnUnlisted}, state);
    CHECK(wear.kind == DressStep::Kind::Wear && wear.piece == kJeans);
    state.applied.push_back(kJeans);
    worn.push_back(kJeans.item);
    const DressStep off = NextDressStep(Book(), worn, dress, {kOwnUnlisted}, state);
    CHECK(off.kind == DressStep::Kind::Remove && off.item == kOwnUnlisted);
  }
  // What a person takes off by hand comes off all the same.
  DressState by_hand;
  by_hand.body = true;
  by_hand.undress_waits = false;
  by_hand.given_up = {PieceKey(kJeans.item, kJeans.pack)};
  by_hand.covers = CoversByItem({{kOwnUnlisted, Joaat("pants")}});
  CHECK(NextDressStep(Book(), {kOwnUnlisted}, {kJeans}, {kOwnUnlisted}, by_hand).kind == DressStep::Kind::Remove);
}

// One that took a piece of the look's place does not come off alone: that would be missing.
void ItDoesNotComeOffAlone() {
  DressState state;
  state.applied = {kUnheardOf};
  state.alone = {PieceKey(kUnheardOf.item, kUnheardOf.pack)};
  TookOwnPiece(Book(), &state);
  CHECK(state.alone.size() == 1);
  state.covers = {{kUnheardOf.item, unsigned{kPlaceTop}}};
  TookOwnPiece(Book(), &state);
  CHECK(state.alone.empty());
}

// The film keeps the parts of what the wardrobe does not list, beside the list: that stays as every version reads it.
void TheFilmKeepsTheParts() {
  const List dress = {kBoots, kUnheardOf};
  const std::vector<DressPart> parts = PartsNobodyLists(
      Book(), dress, {{kBoots.item, Joaat("boots")}, {kUnheardOf.item, 7}, {kUnheardOf.item, 9}, {kUnheardOf.item, 7}, {0x51BF2F7Eu, 5}});
  CHECK(parts == (std::vector<DressPart>{{kUnheardOf.item, 7}, {kUnheardOf.item, 9}}));

  Film film = GameFilm();
  Item actor;
  actor.id = 5;
  actor.kind = ItemKind::Actor;
  actor.name = "Jason";
  actor.kit = "player_story000_01";
  actor.dress = dress;
  film.shots[0].items.push_back(actor);
  const std::string plain = FilmToText(film);
  CHECK(plain.find("dress_parts") == std::string::npos);
  film.shots[0].items.back().dress_parts = parts;
  const std::string text = FilmToText(film);
  CHECK(text.find("\"dress_parts\"") != std::string::npos);
  Film back;
  std::string error;
  CHECK(FilmFromText(text, &back, &error) && back.shots.size() == 1 && back.shots[0].items.size() == film.shots[0].items.size());
  if (back.shots.empty() || back.shots[0].items.empty()) return;
  CHECK(back.shots[0].items.back().dress == dress && back.shots[0].items.back().dress_parts == parts);
  CHECK(FilmToText(back) == text);
  // Its piece left the list: nothing of it is written any more.
  back.shots[0].items.back().dress = {kBoots};
  CHECK(FilmToText(back).find("dress_parts") == std::string::npos);
}

}  // namespace

int main() {
  WhatAPartCovers();
  ABareChestStaysBare();
  OnlyItsOwnPlaceIsKept();
  WhatNobodyListsWaitsToo();
  ItDoesNotComeOffAlone();
  TheFilmKeepsTheParts();
  return test::Finish("clothes_cover_tests");
}
