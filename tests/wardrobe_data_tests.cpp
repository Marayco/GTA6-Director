// What a C Actor can wear (core/wardrobe_data.h): data/wardrobe.txt read, its pieces found and named, the game's
// MetaPed categories told apart, and the store's lists filtered.

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/model_key.h"
#include "core/wardrobe_data.h"

using namespace gta6d;

namespace {

// A wardrobe of a few lines in the file's format: two categories of clothing, one of hair, Other; a theme; two pin
// models; a catalog hoodie in two colours, a man's and a woman's tee, an untagged tattoo, a pair of leggings that
// replaces as pants, a hairstyle and an NPC piece in two packs with alts, a partner and pins.
const char* const kSample =
    "# a remark\n"
    "\n"
    "C|0|Hoodies|0|Hoodies|Hoodies|hoodies sweatshirts|T|T\r\n"
    "C|1|Pants|0|Pants|Pants|pants|L|L\n"
    "C|2|Bras & Bikini Tops|0|Base Layer Tops|Bras, Bikini Tops & Sports Bras|bras|B|BT\n"
    "C|3|Hairstyles|1|Hairstyles|Hairstyles|||\n"
    "C|4|Facial Hair|1|Facial Hair|Facial Hair|||\n"
    "C|5|Tattoos|1|Tattoos|Tattoos|||\n"
    "C|6|Leggings|0|Base Layer Leggings|Leggings & Tights|pants cycling|L|L\n"
    "C|7|Other|0|Other|Other|||\n"
    "T|0|Novelty Masks\n"
    "T|1|Tactical & Military Gear\n"
    "M|0|m_bil_fun_m_00\n"
    "M|1|0x1234567890ABCDEF\n"
    "X|a record this version does not know\n"
    "G|0|f|r|Baddie Zipped Hoodie\n"
    "P|F183CFBF||Cornflower Blue|c|||||\n"
    "P|98A3197B||Lilac|c|||1||\n"
    "G|0|m|r|Basic Hoodie\n"
    "P|00000011||White|c|||||\n"
    "G|5|u|r|Alligator\n"
    "P|4A6C9347|||c||UN|||\n"
    "G|6|f|r|Ribbed Leggings\n"
    "P|00000061||Black|c|1||||\n"
    "G|3|m|r|90s Preppy\n"
    "P|00000071||Brown|c|||||\n"
    "G|7|m|b|Belt Gear 3\n"
    "P|E3EDF7CE|FA6FCBE5|style 1|n||L|01|5599FB5B,54C397B0|\n"
    "P|E3EDF7CE|12345678|style 2|n||H|1||45C56B41:44E21C90\n"
    "K|E3EDF7CE|1,0\n"
    "K|00000011|0\n";

WardrobeData Sample() {
  WardrobeData data;
  std::string error;
  CHECK(ParseWardrobe(kSample, &data, &error));
  CHECK(error.empty());
  return data;
}

int GarmentNamed(const WardrobeData& data, const std::string& name) {
  for (size_t i = 0; i < data.garments.size(); ++i) {
    if (data.garments[i].name == name) return static_cast<int>(i);
  }
  return -1;
}

bool Holds(const std::vector<uint32_t>& list, uint32_t value) {
  return std::find(list.begin(), list.end(), value) != list.end();
}

// Every record of the sample read: the categories with their MetaPed parts and places, the themes and pin models,
// the garments with their pieces, a default pack where none is written, the flags, themes, alts and partner.
void TestASmallWardrobeIsRead() {
  const WardrobeData data = Sample();
  CHECK(data.categories.size() == 8);
  CHECK(data.themes.size() == 2 && data.themes[1] == "Tactical & Military Gear");
  CHECK(data.pin_models.size() == 2 && data.pin_models[1] == "0x1234567890ABCDEF");
  CHECK(data.garments.size() == 6);
  CHECK(data.pieces.size() == 8);
  if (data.categories.size() != 8 || data.pieces.size() != 8 || data.garments.size() != 6) return;
  const WardrobeCategory& hoodies = data.categories[0];
  CHECK(hoodies.key == "Hoodies" && hoodies.group == 0 && hoodies.index == 0);
  CHECK(hoodies.parts == (std::vector<std::string>{"hoodies", "sweatshirts"}));
  CHECK(hoodies.places == kPlaceTop && hoodies.replaces == kPlaceTop);
  const WardrobeCategory& bras = data.categories[2];
  CHECK(bras.men == "Base Layer Tops" && bras.women == "Bras, Bikini Tops & Sports Bras");
  CHECK(bras.places == kPlaceBra && bras.replaces == (kPlaceBra | kPlaceTop));
  CHECK(data.categories[3].group == 1 && data.categories[3].parts.empty() && data.categories[3].places == 0);

  const WardrobeGarment& baddie = data.garments[0];
  CHECK(baddie.name == "Baddie Zipped Hoodie" && baddie.sex == Sex::Woman && baddie.build == Build::Regular);
  CHECK(baddie.category == 0 && baddie.pieces == (std::vector<int>{0, 1}));
  const WardrobePiece& blue = data.pieces[0];
  CHECK(blue.item == 0xF183CFBFu && blue.pack == kDefaultPack && blue.variant == "Cornflower Blue");
  CHECK(blue.source == PieceSource::Catalog && blue.as_category == -1 && blue.flags == 0 && blue.themes == 0);
  CHECK(blue.alts.empty() && blue.with_item == 0 && blue.garment == 0);
  CHECK(data.pieces[1].themes == 2);   // theme 1
  CHECK(data.garments[2].sex == Sex::Any);
  const WardrobePiece& alligator = data.pieces[3];
  CHECK(alligator.variant.empty() && alligator.flags == (kPieceUntagged | kPieceNoName));
  CHECK(data.pieces[4].as_category == 1);
  const WardrobeGarment& belt = data.garments[5];
  CHECK(belt.build == Build::Bodybuilder && belt.sex == Sex::Man && belt.pieces.size() == 2);
  const WardrobePiece& gear = data.pieces[6];
  CHECK(gear.item == 0xE3EDF7CEu && gear.pack == 0xFA6FCBE5u && gear.source == PieceSource::NpcKit);
  CHECK(gear.flags == kPieceBodyLayer && gear.themes == 3);
  CHECK(gear.alts == (std::vector<uint32_t>{0x5599FB5Bu, 0x54C397B0u}));
  const WardrobePiece& other = data.pieces[7];
  CHECK(other.flags == kPieceHalf && other.with_item == 0x45C56B41u && other.with_pack == 0x44E21C90u);

  // Pins: by item, best first; a piece without any has none.
  CHECK(PinModelsOf(data, 0xE3EDF7CEu) == (std::vector<std::string>{"0x1234567890ABCDEF", "m_bil_fun_m_00"}));
  CHECK(PinModelsOf(data, 0x00000011u) == (std::vector<std::string>{"m_bil_fun_m_00"}));
  CHECK(PinModelsOf(data, 0xF183CFBFu).empty());
  // A model named by its key is the key itself (core/model_key.h).
  const std::vector<std::string> pins = PinModelsOf(data, 0xE3EDF7CEu);
  CHECK(!pins.empty() && ModelKey(pins.front()) == 0x1234567890ABCDEFull);
}

// A piece is found by its item and pack; with pack 0 by its item alone (the first of its packs).
void TestAPieceIsFound() {
  const WardrobeData data = Sample();
  const WardrobePiece* lilac = FindPiece(data, 0x98A3197Bu, kDefaultPack);
  CHECK(lilac && lilac->variant == "Lilac");
  CHECK(FindPiece(data, 0x98A3197Bu) == lilac);
  CHECK(FindPiece(data, DressPiece{0x98A3197Bu, kDefaultPack}) == lilac);
  const WardrobePiece* second = FindPiece(data, 0xE3EDF7CEu, 0x12345678u);
  CHECK(second && second->variant == "style 2");
  const WardrobePiece* first = FindPiece(data, 0xE3EDF7CEu);
  CHECK(first && first->variant == "style 1");
  CHECK(FindPiece(data, 0xE3EDF7CEu, kDefaultPack) == nullptr);   // not in the default pack
  CHECK(FindPiece(data, 0xDEADBEEFu) == nullptr);
  CHECK(FindPiece(data, DressPiece{0xF183CFBFu, 0x12345678u}) == nullptr);
}

// Names, the category a piece is put on as, its title for a man or a woman, its places.
void TestNamesAndCategories() {
  const WardrobeData data = Sample();
  if (data.pieces.size() != 8) return;
  CHECK(PieceName(data, data.pieces[0]) == "Baddie Zipped Hoodie (Cornflower Blue)");
  CHECK(PieceName(data, data.pieces[3]) == "Alligator");
  CHECK(ItemName(data, 0x98A3197Bu) == "Baddie Zipped Hoodie (Lilac)");
  CHECK(ItemName(data, 0xE3EDF7CEu, 0x12345678u) == "Belt Gear 3 (style 2)");
  CHECK(ItemName(data, 0xE3EDF7CEu, 0x0BADBEEFu) == "Belt Gear 3 (style 1)");   // another pack: the item's name
  CHECK(ItemName(data, 0x1A2B3C4Du) == "Item 1A2B3C4D");
  CHECK(ItemName(data, 0x00000ABCu) == "Item 00000ABC");

  const WardrobeCategory* hoodie = CategoryOf(data, data.pieces[0]);
  CHECK(hoodie && hoodie->key == "Hoodies");
  // The leggings are listed under Leggings and put on as pants.
  const WardrobeCategory* leggings = CategoryOf(data, data.pieces[4]);
  CHECK(leggings && leggings->key == "Pants");
  CHECK(data.garments[3].category == 6);
  const WardrobeCategory& bras = data.categories[2];
  CHECK(CategoryTitle(bras, Sex::Man) == "Base Layer Tops");
  CHECK(CategoryTitle(bras, Sex::Woman) == "Bras, Bikini Tops & Sports Bras");
  CHECK(CategoryTitle(bras, Sex::Any) == "Base Layer Tops");
  CHECK(PlacesOf(data, data.pieces[0]) == kPlaceTop && ReplacesOf(data, data.pieces[0]) == kPlaceTop);
  CHECK(PlacesOf(data, data.pieces[4]) == kPlaceLegs);
  CHECK(PlacesOf(data, data.pieces[3]) == 0 && ReplacesOf(data, data.pieces[3]) == 0);
}

// What is not a wardrobe is refused, with the line that is wrong; a refused text leaves the wardrobe as it was.
void TestABrokenWardrobeIsRefused() {
  const auto refused = [](const char* text, const char* line) {
    WardrobeData data;
    data.themes = {"kept"};
    std::string error;
    const bool read = ParseWardrobe(text, &data, &error);
    return !read && error.find(line) != std::string::npos && data.themes.size() == 1 && data.themes[0] == "kept";
  };
  CHECK(refused("", "not a wardrobe"));
  CHECK(refused("# only a remark\n", "not a wardrobe"));
  CHECK(refused("C|0|Hoodies|0|Hoodies|Hoodies|hoodies|T|T\nP|00000011||White|c|||||\n", "Line 2"));
  CHECK(refused("C|1|Hoodies|0|Hoodies|Hoodies|hoodies|T|T\n", "Line 1"));
  CHECK(refused("C|0|Hoodies|0|Hoodies|Hoodies|hoodies|T|Q\n", "Line 1"));
  CHECK(refused("C|0|Hoodies|0|Hoodies|Hoodies|hoodies|T|T\nG|3|m|r|Hoodie\n", "Line 2"));
  CHECK(refused("C|0|Hoodies|0|Hoodies|Hoodies|hoodies|T|T\nG|0|z|r|Hoodie\n", "Line 2"));
  CHECK(refused("C|0|Hoodies|0|Hoodies|Hoodies|hoodies|T|T\nG|0|m|r|Hoodie\nP|xyz||White|c|||||\n", "Line 3"));
  CHECK(refused("C|0|Hoodies|0|Hoodies|Hoodies|hoodies|T|T\nG|0|m|r|Hoodie\nP|00000011|nope|White|c|||||\n", "Line 3"));
  CHECK(refused("C|0|Hoodies|0|Hoodies|Hoodies|hoodies|T|T\nG|0|m|r|Hoodie\nP|00000011||White|c|||||\nK|00000011|0\n",
                "Line 4"));   // a pin model that is not listed
  CHECK(refused("C|0|Hoodies|0|Hoodies|Hoodies|hoodies|T|T\nG|0|m|r|Hoodie\nP|00000011||White|c|||7||\n", "Line 3"));
  CHECK(refused("C|0|Hoodies|0|Hoodies|Hoodies|hoodies|T|T\nG|0|m|r|Hoodie\nP|00000011||White|c|||\n", "Line 3"));
  // A later version's fields after the last are passed over.
  WardrobeData later;
  std::string error;
  CHECK(ParseWardrobe("C|0|Hoodies|0|Hoodies|Hoodies|hoodies|T|T|more\nG|0|m|r|Hoodie|more\n"
                      "P|00000011||White|c||Z|||00000012:44E21C90|more|still more\n",
                      &later, &error));
  CHECK(later.pieces.size() == 1 && !later.pieces.empty() && later.pieces[0].with_item == 0x12u);
}

// The game's MetaPed categories, by their hashes (the joaat of their names): the person's never come off, covering
// clothes only off a body, hair is only ever replaced. A piece takes the place of its category's parts.
void TestMetaPedCategories() {
  CHECK(Joaat("basetops") == 0x34596CE1u && Joaat("BaseTops") == 0x34596CE1u);
  CHECK(Joaat("base") == kDefaultPack);
  CHECK(IsBodyCategory(0x34596CE1u) && IsBodyCategory(0x4E347DC1u));   // basetops, basebottoms
  CHECK(IsBodyCategory(0x378AD10Cu) && IsBodyCategory(0x61326BC9u));   // heads, proxyheads
  CHECK(IsBodyCategory(0xCDECC238u) && IsBodyCategory(0x2B7F9BC8u));   // althairstrands, skintone
  CHECK(!IsBodyCategory(0x70D4BE6Au) && !IsBodyCategory(0x864B03AEu));
  CHECK(IsCoveringCategory(0x70D4BE6Au) && IsCoveringCategory(0x0818A780u));   // hoodies, althoodies
  CHECK(IsCoveringCategory(0x596DBAB8u) && IsCoveringCategory(0x8E88BCDEu));   // costume, armorleg
  CHECK(!IsCoveringCategory(0x9925C067u) && !IsCoveringCategory(0x34596CE1u));  // hats, basetops
  CHECK(IsHairCategory(0x864B03AEu) && IsHairCategory(0x44D2709Fu) && IsHairCategory(0x85DC8364u));
  CHECK(!IsHairCategory(0x38B84C7Du) && !IsHairCategory(0x9925C067u));   // hairstrands is the person's
  CHECK(HasBodyLayers({0x9925C067u, 0x34596CE1u, 0x4E347DC1u}));
  CHECK(HasBodyLayers({0x3817131Du, 0x44925BFDu}));   // a story model's body layers
  CHECK(!HasBodyLayers({0x34596CE1u, 0x44925BFDu}));
  CHECK(!HasBodyLayers({}));

  const WardrobeData data = Sample();
  if (data.pieces.size() != 8) return;
  const std::vector<uint32_t> hoodie = CoveredCategories(data, data.pieces[0]);
  CHECK(hoodie.size() == 6);
  CHECK(Holds(hoodie, 0x70D4BE6Au) && Holds(hoodie, 0x0818A780u) && Holds(hoodie, 0x7C3C43E7u));
  CHECK(Holds(hoodie, 0x690FFEE0u) && Holds(hoodie, 0x2CAA4535u) && Holds(hoodie, 0x332E92D8u));
  // The leggings take the place of pants, as their category says, not of what they are listed under.
  const std::vector<uint32_t> leggings = CoveredCategories(data, data.pieces[4]);
  CHECK(leggings.size() == 3 && Holds(leggings, 0x1D4C528Au) && !Holds(leggings, 0xF6D4976Du));
  const std::vector<uint32_t> hair = CoveredCategories(data, data.pieces[5]);
  CHECK(Holds(hair, 0x864B03AEu) && Holds(hair, 0x7C3689DCu) && Holds(hair, 0xDCEE8C18u));
  CHECK(Holds(hair, 0x38B84C7Du) && hair.size() == 6);
  CHECK(CoveredCategories(data, data.pieces[3]).empty());   // a tattoo
  CHECK(CoveredCategories(data, data.pieces[6]).empty());   // gear in Other
  WardrobeData beard;
  std::string error;
  CHECK(ParseWardrobe("C|0|Facial Hair|1|Facial Hair|Facial Hair|||\nG|0|m|r|Boxed Beard\nP|00000021||Black|c|||||\n",
                      &beard, &error));
  if (beard.pieces.size() == 1) {
    const std::vector<uint32_t> covered = CoveredCategories(beard, beard.pieces[0]);
    CHECK(covered.size() == 3 && Holds(covered, 0x44D2709Fu) && Holds(covered, 0xB84DB493u));
  }
  // A chain is worn beside others: it takes no MetaPed category's place, or the wardrobe would take the other chains
  // off as it goes on. A watch takes the watch's.
  WardrobeData chains;
  CHECK(ParseWardrobe("C|0|Necklaces & Chains|0|Chains & Pendants|Necklaces & Chokers|necklaces neckwear||\n"
                      "C|1|Watches|0|Watches & Wristwear|Watches & Wristwear|watches||\n"
                      "G|0|u|r|Cuban Chain\nP|00000031||Gold|c|||||\nG|1|u|r|Diver Watch\nP|00000032||Steel|c|||||\n",
                      &chains, &error));
  CHECK(chains.categories.size() == 2 && StacksInCategory(chains.categories[0]) &&
        !StacksInCategory(chains.categories[1]));
  if (chains.pieces.size() == 2) {
    CHECK(CoveredCategories(chains, chains.pieces[0]).empty());
    CHECK(CoveredCategories(chains, chains.pieces[1]).size() == 3);
  }
}

// The store's lists: by category, theme, sex, build, the catalog alone or with NPC gear, and every word searched
// for in a garment's name or its colours, case and commas aside. In the file's order.
void TestGarmentsAreFound() {
  const WardrobeData data = Sample();
  const int baddie = GarmentNamed(data, "Baddie Zipped Hoodie");
  const int basic = GarmentNamed(data, "Basic Hoodie");
  const int alligator = GarmentNamed(data, "Alligator");
  const int leggings = GarmentNamed(data, "Ribbed Leggings");
  const int preppy = GarmentNamed(data, "90s Preppy");
  const int belt = GarmentNamed(data, "Belt Gear 3");
  GarmentFilter all;
  CHECK(FindGarments(data, all) == (std::vector<int>{baddie, basic, alligator, leggings, preppy}));   // regular builds
  GarmentFilter hoodies;
  hoodies.category = 0;
  CHECK(FindGarments(data, hoodies) == (std::vector<int>{baddie, basic}));
  hoodies.sex = Sex::Man;
  CHECK(FindGarments(data, hoodies) == (std::vector<int>{basic}));
  GarmentFilter women;
  women.sex = Sex::Woman;
  CHECK(FindGarments(data, women) == (std::vector<int>{baddie, alligator, leggings}));   // the tattoo is anyone's
  GarmentFilter search;
  search.search = "  ZIPPED,lilac ";
  CHECK(FindGarments(data, search) == (std::vector<int>{baddie}));
  search.search = "hoodie";
  CHECK(FindGarments(data, search) == (std::vector<int>{baddie, basic}));
  search.search = "hoodie black";
  CHECK(FindGarments(data, search).empty());
  search.search = "white";
  CHECK(FindGarments(data, search) == (std::vector<int>{basic}));
  GarmentFilter big;
  big.build = Build::Bodybuilder;
  CHECK(FindGarments(data, big) == (std::vector<int>{belt}));
  big.kit_gear = false;
  CHECK(FindGarments(data, big).empty());
  GarmentFilter theme;
  theme.category = -2;
  theme.theme = 1;
  theme.build = Build::Bodybuilder;
  CHECK(FindGarments(data, theme) == (std::vector<int>{belt}));
  theme.build = Build::Regular;
  CHECK(FindGarments(data, theme) == (std::vector<int>{baddie}));
  theme.theme = 0;
  CHECK(FindGarments(data, theme).empty());
  theme.theme = -1;
  CHECK(FindGarments(data, theme).empty());   // a theme's list with no theme
}

std::string FileText(const char* path) {
  std::ifstream file(path, std::ios::binary);
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

// The wardrobe the plugin carries (data/wardrobe.txt, tools/gen_wardrobe_data.py): the game's catalog without the
// pieces that are not worn, the NPC kits' gear, each NPC item with the models whose kits make it known.
void TestTheWardrobeThePluginCarries() {
  const std::string text = FileText("data/wardrobe.txt");
  CHECK(text.size() > 500000);
  WardrobeData data;
  std::string error;
  CHECK(ParseWardrobe(text, &data, &error));
  CHECK(error.empty());
  if (!error.empty()) std::printf("  %s\n", error.c_str());
  CHECK(data.categories.size() == 43);
  CHECK(data.themes.size() == 5);
  CHECK(data.pin_models.size() > 1000);
  int catalog = 0, npc = 0, story = 0, kit = 0, unpinned = 0;
  for (const WardrobePiece& piece : data.pieces) {
    if (piece.source == PieceSource::Catalog) ++catalog;
    if (piece.source == PieceSource::Story) ++story;
    if (piece.source == PieceSource::KitTable) ++kit;
    if (piece.source == PieceSource::NpcKit) {
      ++npc;
      if (data.pins.find(piece.item) == data.pins.end()) ++unpinned;
    }
    CHECK(piece.garment >= 0 && piece.garment < static_cast<int>(data.garments.size()));
  }
  CHECK(catalog >= 6000 && npc >= 9000 && story > 0 && kit > 1000);
  CHECK(unpinned == 0);
  // Every garment has pieces, all of one source, all in its list.
  for (const WardrobeGarment& garment : data.garments) {
    CHECK(!garment.pieces.empty());
    if (garment.pieces.empty()) continue;
    const PieceSource source = data.pieces[static_cast<size_t>(garment.pieces[0])].source;
    for (const int p : garment.pieces) CHECK(data.pieces[static_cast<size_t>(p)].source == source);
  }
  // A woman's hoodie of the catalog, in the colour the store shows it in.
  const WardrobePiece* blue = FindPiece(data, 0xF183CFBFu);
  CHECK(blue && PieceName(data, *blue) == "Baddie Zipped Hoodie (Cornflower Blue)");
  CHECK(blue && data.garments[static_cast<size_t>(blue->garment)].sex == Sex::Woman);
  CHECK(blue && CategoryOf(data, *blue) && CategoryOf(data, *blue)->key == "Hoodies");
  // An animal costume goes on with its head, is a costume, and its kit comes with two models' looks.
  const WardrobePiece* costume = FindPiece(data, 0xAE55C064u, kDefaultPack);
  CHECK(costume && costume->source == PieceSource::NpcKit && costume->with_item == 0x45C56B41u);
  CHECK(costume && costume->with_pack == kDefaultPack && (costume->themes & (1u << 3)) != 0);
  CHECK(data.themes.size() == 5 && data.themes[3] == "Costumes");
  CHECK(PinModelsOf(data, 0xAE55C064u) == (std::vector<std::string>{"csc_eco_moint_m_00", "csc_eco_monk_m_00"}));
  // The body item and the wardrobe menu's slots are not pieces to wear.
  CHECK(FindPiece(data, 0x28B9713Fu) == nullptr && FindPiece(data, 0xF31883A7u) == nullptr);
  CHECK(FindPiece(data, 0x3EAFDE3Au) == nullptr && FindPiece(data, 0x7332AB2Eu) == nullptr);
  // A white hoodie, basketball shorts and slides: the store has each for a man.
  const auto has = [&](int category, const char* words) {
    GarmentFilter filter;
    filter.category = category;
    filter.sex = Sex::Man;
    filter.kit_gear = false;
    filter.search = words;
    return !FindGarments(data, filter).empty();
  };
  CHECK(has(3, "white"));
  CHECK(has(11, "basketball"));
  CHECK(has(15, "slides"));
  CHECK(data.categories.size() == 43 && data.categories[3].key == "Hoodies" && data.categories[11].key == "Shorts" &&
        data.categories[15].key == "Shoes");
  // The categories worn many at once (necklaces, bracelets, rings and piercings have MetaPed parts) cover nothing.
  int stacking = 0, covering = 0;
  for (const WardrobePiece& piece : data.pieces) {
    const WardrobeCategory* category = CategoryOf(data, piece);
    if (!category || !StacksInCategory(*category)) continue;
    ++stacking;
    if (!CoveredCategories(data, piece).empty()) ++covering;
  }
  CHECK(stacking > 100 && covering == 0);
  CHECK(data.categories.size() == 43 && data.categories[22].key == "Necklaces & Chains" &&
        !data.categories[22].parts.empty());
}

}  // namespace

int main() {
  TestASmallWardrobeIsRead();
  TestAPieceIsFound();
  TestNamesAndCategories();
  TestABrokenWardrobeIsRefused();
  TestMetaPedCategories();
  TestGarmentsAreFound();
  TestTheWardrobeThePluginCarries();
  return test::Finish("wardrobe_data_tests");
}
