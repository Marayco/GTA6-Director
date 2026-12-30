// A C Actor's clothes (core/dress.h): a piece put on the film's list takes the place of what it covers, the host's
// next step to make a ped wear the list, the store's camera, and the list kept in a film file.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/dress.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/wardrobe_data.h"

using namespace gta6d;

namespace {

constexpr float kPi = 3.14159265358979f;

// A small wardrobe: the categories the rules turn on, and a piece or two in each.
const char* const kSample =
    "C|0|T-Shirts & Tops|0|T-Shirts|T-Shirts|tshirts tanktops|T|T\n"
    "C|1|Hoodies|0|Hoodies|Hoodies|hoodies sweatshirts|T|T\n"
    "C|2|Bras & Bikini Tops|0|Base Layer Tops|Bras|bras|B|BT\n"
    "C|3|Dresses & Jumpsuits|0|Dresses|Dresses|dress|TL|TL\n"
    "C|4|Pants|0|Pants|Pants|pants|L|L\n"
    "C|5|Shorts|0|Shorts|Shorts|shorts cycling|L|L\n"
    "C|6|Shoes|0|Footwear|Footwear|shoes boots|F|F\n"
    "C|7|Tattoos|1|Tattoos|Tattoos|||\n"
    "C|8|Other|0|Other|Other|||\n"
    "C|9|Jackets & Coats|0|Jackets|Jackets|jackets coats|O|O\n"
    "C|10|Hats & Caps|0|Headwear|Headwear|hats|H|H\n"
    "C|11|Helmets|0|Helmets|Helmets|helmets|H|H\n"
    "C|12|Leggings|0|Leggings|Leggings|pants cycling|L|L\n"
    "C|13|Bodysuits & Swimsuits|0|Bodysuits|Bodysuits|swimsuit lingerie|TLB|TLB\n"
    "C|14|Necklaces & Chains|0|Chains|Necklaces|necklaces neckwear||\n"
    "C|15|Sweatshirts|0|Sweatshirts|Sweatshirts|sweatshirts|T|T\n"
    "G|1|m|r|Basic Zipped Hoodie\n"
    "P|00000011||White|c|||||\n"
    "P|00000012||Black|c|||||\n"
    "G|1|m|r|Bigness Pullover Hoodie\n"
    "P|00000013||Gray|c|||||\n"
    "G|0|m|r|Tee\n"
    "P|00000021||White|c|||||\n"
    "G|2|f|r|Sports Bra\n"
    "P|00000031||Black|c|||||\n"
    "G|3|f|r|Slip Dress\n"
    "P|00000041||Red|c|||||\n"
    "G|4|m|r|Jeans\n"
    "P|00000051||Blue|c|||||\n"
    "G|5|m|r|Basketball Shorts\n"
    "P|00000061||Red|c|||||\n"
    "G|6|m|r|Basic Slides\n"
    "P|00000071||Black|c|||||\n"
    "G|7|u|r|Rose\n"
    "P|00000081||Outline|c||U|||\n"
    "G|7|u|r|Dagger\n"
    "P|00000083||Shaded|c||U|||\n"
    "G|8|m|r|Belt Gear 3\n"
    "P|00000091|AAAAAAAA|style 1|n|||||\n"
    "P|00000091|BBBBBBBB|style 2|n|||||\n"
    "G|8|m|r|Kit Piece 1\n"
    "P|000000A1||style 1|n||||000000A2,000000A3|\n"
    "G|9|m|r|Bomber Jacket\n"
    "P|000000B1||Black|c|||||\n"
    "G|10|m|r|Cap\n"
    "P|000000C1||Black|c|||||\n"
    "G|11|m|r|Helmet\n"
    "P|000000D1||Black|c|||||\n"
    "G|12|f|r|Ribbed Leggings\n"
    "P|000000E1||Black|c|4||||\n"
    "G|13|f|r|Swimsuit\n"
    "P|000000F1||Blue|c|||||\n"
    "G|14|u|r|Cuban Chain\n"
    "P|00000101||Gold|c|||||\n"
    "G|14|u|r|Rope Chain\n"
    "P|00000102||Silver|c|||||\n"
    "G|15|m|r|Crewneck\n"
    "P|00000014||Navy|c|||||\n"
    "G|4|m|r|Cargo Pants\n"
    "P|00000052||Olive|n||||00000053|\n"
    "G|4|m|r|Work Pants\n"
    "P|00000053||Gray|n|||||\n"
    "G|12|m|r|Base Layer Leggings\n"
    "P|000000E2||Black|c||L|||\n";

const WardrobeData& Data() {
  static const WardrobeData data = [] {
    WardrobeData read;
    std::string error;
    CHECK(ParseWardrobe(kSample, &read, &error));
    return read;
  }();
  return data;
}

DressPiece Piece(uint32_t item, uint32_t pack = kDefaultPack) { return DressPiece{item, pack}; }

const DressPiece kWhiteHoodie = Piece(0x11), kBlackHoodie = Piece(0x12), kGrayHoodie = Piece(0x13);
const DressPiece kTee = Piece(0x21), kBra = Piece(0x31), kDress = Piece(0x41), kJeans = Piece(0x51);
const DressPiece kShorts = Piece(0x61), kSlides = Piece(0x71), kRose = Piece(0x81), kDagger = Piece(0x83);
const DressPiece kBeltA = Piece(0x91, 0xAAAAAAAAu), kBeltB = Piece(0x91, 0xBBBBBBBBu), kKitPiece = Piece(0xA1);
const DressPiece kJacket = Piece(0xB1), kCap = Piece(0xC1), kHelmet = Piece(0xD1), kLeggings = Piece(0xE1);
const DressPiece kSwimsuit = Piece(0xF1), kChainA = Piece(0x101), kChainB = Piece(0x102), kSweatshirt = Piece(0x14);
const DressPiece kCargo = Piece(0x52);

using List = std::vector<DressPiece>;

List With(const List& dress, const DressPiece& piece) { return WithPiece(Data(), dress, piece, nullptr); }

// The store's rules: a piece takes the place of the list's pieces of its category and of those whose places it
// replaces; tattoos, piercings, rings, bracelets and necklaces are worn many at once; the same piece again changes
// nothing; another colour of an item takes the place of the first.
void TestAPieceTakesThePlaceOfWhatItCovers() {
  CHECK(Data().pieces.size() == 25);
  // A hoodie takes the place of a hoodie, of the same garment or another.
  CHECK(With({kWhiteHoodie}, kBlackHoodie) == (List{kBlackHoodie}));
  CHECK(With({kWhiteHoodie, kSlides}, kGrayHoodie) == (List{kSlides, kGrayHoodie}));
  // A hoodie takes the place of a tee (both are tops); a jacket goes over either.
  CHECK(With({kTee, kJeans}, kWhiteHoodie) == (List{kJeans, kWhiteHoodie}));
  CHECK(With({kTee}, kJacket) == (List{kTee, kJacket}));
  CHECK(With({kJacket}, kTee) == (List{kJacket, kTee}));
  // A dress takes the top and the pants off; a top, or pants, take the dress off.
  CHECK(With({kTee, kJeans, kSlides}, kDress) == (List{kSlides, kDress}));
  CHECK(With({kDress, kSlides}, kTee) == (List{kSlides, kTee}));
  CHECK(With({kDress}, kJeans) == (List{kJeans}));
  // A bra takes the place of a top (it is to show); a top goes over a bra.
  CHECK(With({kTee}, kBra) == (List{kBra}));
  CHECK(With({kBra}, kTee) == (List{kBra, kTee}));
  // A swimsuit takes the top, the bra and the pants; a bra takes the swimsuit off again.
  CHECK(With({kBra, kTee, kJeans, kSlides}, kSwimsuit) == (List{kSlides, kSwimsuit}));
  CHECK(With({kSwimsuit}, kBra) == (List{kBra}));
  // Shorts take the place of jeans; leggings, listed as leggings, are put on as pants.
  CHECK(With({kJeans}, kShorts) == (List{kShorts}));
  CHECK(With({kJeans}, kLeggings) == (List{kLeggings}));
  CHECK(With({kLeggings}, kShorts) == (List{kShorts}));
  // A helmet takes the place of a cap (both are on the head).
  CHECK(With({kCap, kTee}, kHelmet) == (List{kTee, kHelmet}));
  // Tattoos and chains are worn many at once.
  CHECK(With({kRose}, kDagger) == (List{kRose, kDagger}));
  CHECK(With({kChainA}, kChainB) == (List{kChainA, kChainB}));
  // The same piece again changes nothing, and stays where it was in the list.
  CHECK(With({kWhiteHoodie}, kWhiteHoodie) == (List{kWhiteHoodie}));
  CHECK(With({kTee, kSlides}, kTee) == (List{kTee, kSlides}));
  CHECK(With({kRose}, kRose) == (List{kRose}));
  // Another pack of an item takes the place of the first: the game wears an item once.
  CHECK(With({kBeltA}, kBeltB) == (List{kBeltB}));
  // Gear in Other takes no place but its own, and is taken off by nothing but itself.
  CHECK(With({kBeltA}, kKitPiece) == (List{kBeltA, kKitPiece}));
  CHECK(With({kTee}, kBeltA) == (List{kTee, kBeltA}));
  CHECK(With({kBeltA}, kTee) == (List{kBeltA, kTee}));
  // A piece the wardrobe does not know replaces only itself.
  const DressPiece unknown = Piece(0xDEADBEEFu);
  CHECK(With({kTee}, unknown) == (List{kTee, unknown}));
  CHECK(With({unknown}, kTee) == (List{unknown, kTee}));
  CHECK(With({}, kTee) == (List{kTee}));
  // A piece of the person's own look taken off and now put on again by the list is no longer taken off.
  std::vector<uint32_t> undress = {0x21, 0x500};
  CHECK(WithPiece(Data(), {}, kTee, &undress) == (List{kTee}));
  CHECK(undress == (std::vector<uint32_t>{0x500}));
}

// The lists' plain edits, and which categories are worn many at once.
void TestTheListsEdits() {
  CHECK(WithoutPiece({kTee, kJeans, kSlides}, kJeans) == (List{kTee, kSlides}));
  CHECK(WithoutPiece({kBeltA}, kBeltB) == (List{kBeltA}));   // by item and pack
  CHECK(WithoutPiece({}, kTee).empty());
  CHECK(WithUndressed({0x500}, 0x501) == (std::vector<uint32_t>{0x500, 0x501}));
  CHECK(WithUndressed({0x500}, 0x500) == (std::vector<uint32_t>{0x500}));
  CHECK(WithoutUndressed({0x500, 0x501}, 0x500) == (std::vector<uint32_t>{0x501}));
  CHECK(WithoutUndressed({0x501}, 0x500) == (std::vector<uint32_t>{0x501}));
  WardrobeCategory category;
  for (const char* key : {"Tattoos", "Piercings & Earrings", "Rings", "Bracelets", "Necklaces & Chains"}) {
    category.key = key;
    CHECK(StacksInCategory(category));
  }
  for (const char* key : {"Hoodies", "Hats & Caps", "Watches", "Hairstyles", "Other"}) {
    category.key = key;
    CHECK(!StacksInCategory(category));
  }
}

DressStep Next(const std::vector<uint32_t>& worn, const List& dress, const std::vector<uint32_t>& undress = {},
               const DressState& state = {}) {
  return NextDressStep(Data(), worn, dress, undress, state);
}

// What the host does next: the look back on whole when a piece put on is no longer wanted or a piece of the look is
// wanted back; then the list's clothes on; then the look's unwanted pieces off; then the list's other pieces on; then a bake.
void TestTheNextStepToDressAPed() {
  // A ped in its look (items 0x500 and 0x501), and nothing asked of it.
  const std::vector<uint32_t> look = {0x500, 0x501};
  CHECK(Next(look, {}).kind == DressStep::Kind::Done);
  // "a white hoodie on, basketball shorts, slides": one at a time, in order.
  const List outfit = {kWhiteHoodie, kShorts, kSlides};
  DressStep step = Next(look, outfit);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kWhiteHoodie);
  DressState state;
  state.applied = {kWhiteHoodie};
  state.covering_since_bake = true;
  step = Next({0x500, 0x501, 0x11}, outfit, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kShorts);
  state.applied = {kWhiteHoodie, kShorts, kSlides};
  step = Next({0x500, 0x11, 0x61, 0x71}, outfit, {}, state);
  CHECK(step.kind == DressStep::Kind::Bake);
  state.covering_since_bake = false;
  CHECK(Next({0x500, 0x11, 0x61, 0x71}, outfit, {}, state).kind == DressStep::Kind::Done);
  // A bake waits for every piece.
  state = DressState{};
  state.covering_since_bake = true;
  CHECK(Next(look, outfit, {}, state).kind == DressStep::Kind::Wear);
  // A piece the game would not put on is not asked again; the next is.
  state = DressState{};
  state.given_up.insert(PieceKey(0x11, kDefaultPack));
  step = Next(look, outfit, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kShorts);
  // A piece worn as one of the items that hold its look is on.
  CHECK(Next({0x500, 0xA3}, {kKitPiece}).kind == DressStep::Kind::Done);
  CHECK(Next({0x500}, {kKitPiece}).kind == DressStep::Kind::Wear);
  // A piece of the look to be taken off comes off once the clothes are on; one not worn is no step.
  step = Next(look, outfit, {0x501});
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kWhiteHoodie);
  step = Next({0x500, 0x501, 0x11, 0x61, 0x71}, {kWhiteHoodie, kShorts, kSlides, kCap}, {0x501});
  CHECK(step.kind == DressStep::Kind::Remove && step.item == 0x501);
  CHECK(Next(look, {}, {0x501}).kind == DressStep::Kind::Remove);
  CHECK(Next(look, {}, {0x999}).kind == DressStep::Kind::Done);
  // The list wins over a taken-off item it wears.
  CHECK(Next({0x21}, {kTee}, {0x21}).kind == DressStep::Kind::Done);
  // A piece put on, then taken off the list while still worn: the look goes on whole again, before anything else.
  state = DressState{};
  state.applied = {kWhiteHoodie};
  CHECK(Next({0x500, 0x11}, {kShorts}, {0x501}, state).kind == DressStep::Kind::Redress);
  // Not when the game took it off already (another piece took its place).
  CHECK(Next({0x500, 0x13}, {kGrayHoodie}, {}, state).kind == DressStep::Kind::Done);
  // A piece that went on as one of its alts counts as still on.
  state.applied = {kKitPiece};
  CHECK(Next({0x500, 0xA2}, {}, {}, state).kind == DressStep::Kind::Redress);
  // A piece of the look taken off and wanted back: the look again.
  state = DressState{};
  state.removed = {0x501};
  CHECK(Next({0x500}, {}, {}, state).kind == DressStep::Kind::Redress);
  CHECK(Next({0x500}, {}, {0x501}, state).kind == DressStep::Kind::Done);
}

// A piece that took nothing off as it went on comes off by itself; one that may have taken a place of the look's own does
// not, nor one of two when the other needs the look.
void TestAPieceThatTookNothingComesOffAlone() {
  DressState state;
  state.applied = {kWhiteHoodie, kChainA};
  state.alone = {PieceKey(kWhiteHoodie.item, kWhiteHoodie.pack), PieceKey(kChainA.item, kChainA.pack)};
  DressStep step = Next({0x500, 0x11, 0x101}, {kWhiteHoodie}, {}, state);
  CHECK(step.kind == DressStep::Kind::TakeOff && step.piece == kChainA && step.item == 0x101);
  // Before a new piece goes on.
  step = Next({0x500, 0x11, 0x101}, {kWhiteHoodie, kSlides}, {}, state);
  CHECK(step.kind == DressStep::Kind::TakeOff && step.piece == kChainA);
  // Another colour takes its place: that goes on.
  step = Next({0x500, 0x11, 0x101}, {kBlackHoodie, kChainA}, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kBlackHoodie);
  // Worn as one of its alts: that item comes off.
  DressState kit;
  kit.applied = {kKitPiece};
  kit.alone = {PieceKey(kKitPiece.item, kKitPiece.pack)};
  step = Next({0x500, 0xA2}, {}, {}, kit);
  CHECK(step.kind == DressStep::Kind::TakeOff && step.item == 0xA2);
  // The other has to be put right by the look: that takes both off.
  DressState one = state;
  one.alone.erase(PieceKey(kWhiteHoodie.item, kWhiteHoodie.pack));
  CHECK(Next({0x500, 0x11, 0x101}, {}, {}, one).kind == DressStep::Kind::Redress);
  // Listed in another style: what is on is that one, and nothing comes off.
  DressState style;
  style.applied = {kWhiteHoodie};
  style.alone = {PieceKey(kWhiteHoodie.item, kWhiteHoodie.pack)};
  CHECK(Next({0x500, 0x11}, {DressPiece{kWhiteHoodie.item, 0x77}}, {}, style).kind == DressStep::Kind::Done);
  // The look lost a piece of its own to one of them: a hoodie may have taken it, a chain takes no place.
  TookOwnPiece(Data(), &state);
  CHECK(state.alone.size() == 1 && state.alone.count(PieceKey(kChainA.item, kChainA.pack)) == 1);
}

// A piece of a category worn many at once covers none of the game's MetaPed categories: the wardrobe takes a piece's
// covered categories off before it goes on, so a second chain would take the first off, and the first the second,
// again and again. Both stay on the list, and each is asked for once.
void TestStackingPiecesCoverNothing() {
  const WardrobeData& data = Data();
  for (const DressPiece& piece : {kChainA, kChainB, kRose, kDagger}) {
    const WardrobePiece* found = FindPiece(data, piece);
    const WardrobeCategory* category = found ? CategoryOf(data, *found) : nullptr;
    CHECK(category && StacksInCategory(*category));
    CHECK(found && CoveredCategories(data, *found).empty());
  }
  const WardrobePiece* hoodie = FindPiece(data, kWhiteHoodie);
  CHECK(hoodie && CoveredCategories(data, *hoodie).size() == 6);
  DressState state;
  state.applied = {kChainA};
  const DressStep step = Next({0x500, 0x101}, {kChainA, kChainB}, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kChainB);
  state.applied = {kChainA, kChainB};
  CHECK(Next({0x500, 0x101, 0x102}, {kChainA, kChainB}, {}, state).kind == DressStep::Kind::Done);
}

// Another colour of a piece put on (or another piece of its category, or one that takes one of the same MetaPed
// categories) goes on in its place, and the wardrobe takes the old one off with it: the look is not put on whole
// again. A piece taken off the list with nothing to take its place still brings the look back.
void TestAPieceSwappedGoesOnInItsPlace() {
  DressState state;
  state.applied = {kWhiteHoodie, kShorts};
  const std::vector<uint32_t> worn = {0x500, 0x11, 0x61};
  DressStep step = Next(worn, {kShorts, kBlackHoodie}, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kBlackHoodie);
  step = Next(worn, {kShorts, kGrayHoodie}, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kGrayHoodie);
  // A sweatshirt takes one of the hoodie's MetaPed categories (sweatshirts).
  step = Next(worn, {kShorts, kSweatshirt}, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kSweatshirt);
  // Before the list's other pieces not on yet.
  step = Next(worn, {kShorts, kSlides, kBlackHoodie}, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kBlackHoodie);
  // The new one on and the old one still on (the game left it): the look.
  CHECK(Next({0x500, 0x11, 0x12, 0x61}, {kShorts, kBlackHoodie}, {}, state).kind == DressStep::Kind::Redress);
  // A tee does not take the hoodie's place on the ped (another category, other MetaPed categories): the look.
  CHECK(Next(worn, {kShorts, kTee}, {}, state).kind == DressStep::Kind::Redress);
  // Nor does a piece the game would not put on.
  DressState refused = state;
  refused.given_up.insert(PieceKey(0x12, kDefaultPack));
  CHECK(Next(worn, {kShorts, kBlackHoodie}, {}, refused).kind == DressStep::Kind::Redress);
  // A piece taken off the list with nothing in its place: the look; and so when one of two has nothing.
  CHECK(Next(worn, {kShorts}, {}, state).kind == DressStep::Kind::Redress);
  CHECK(Next(worn, {kBlackHoodie}, {}, state).kind == DressStep::Kind::Redress);
  // Pieces worn many at once, and gear in Other, take no other's place.
  state.applied = {kRose};
  CHECK(Next({0x500, 0x81}, {kDagger}, {}, state).kind == DressStep::Kind::Redress);
  state.applied = {kKitPiece};
  CHECK(Next({0x500, 0xA1}, {kBeltA}, {}, state).kind == DressStep::Kind::Redress);
}

// A piece of the ped's own look that a piece put on takes the place of, though it is in another of the game's MetaPed
// categories, comes off once every piece is on: the look's jeans under basketball shorts, its hoodie over a tee. A
// covering one only off a ped with a body under its clothes; an accessory never for a garment.
void TestTheLooksOwnPiecesMakeWay() {
  DressState state;
  state.applied = {kShorts};
  state.body = true;
  // The shorts go on first, then the jeans come off.
  DressStep step = Next({0x500, 0x51}, {kShorts}, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kShorts);
  step = Next({0x500, 0x51, 0x61}, {kShorts}, {}, state);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == 0x51);
  // After every piece of the list; then the bake.
  step = Next({0x500, 0x51, 0x61}, {kShorts, kSlides}, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kSlides);
  state.applied = {kShorts, kSlides};
  state.covering_since_bake = true;
  step = Next({0x500, 0x51, 0x61, 0x71}, {kShorts, kSlides}, {}, state);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == 0x51);
  CHECK(Next({0x500, 0x61, 0x71}, {kShorts, kSlides}, {}, state).kind == DressStep::Kind::Bake);
  // The look's hoodie over a tee; its tee and jeans under a dress, one at a time.
  state = DressState{};
  state.body = true;
  state.applied = {kTee};
  step = Next({0x500, 0x13, 0x21}, {kTee}, {}, state);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == 0x13);
  state.applied = {kDress};
  step = Next({0x500, 0x21, 0x51, 0x41}, {kDress}, {}, state);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == 0x21);
  step = Next({0x500, 0x51, 0x41}, {kDress}, {}, state);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == 0x51);
  // A piece no longer wanted brings the look back first.
  state.applied = {kWhiteHoodie, kShorts};
  CHECK(Next({0x500, 0x11, 0x51, 0x61}, {kShorts}, {}, state).kind == DressStep::Kind::Redress);
  // Without a body the jeans stay (taken off alone, they would leave a hole); a cap under a helmet comes off.
  state = DressState{};
  state.applied = {kShorts};
  CHECK(Next({0x500, 0x51, 0x61}, {kShorts}, {}, state).kind == DressStep::Kind::Done);
  state.applied = {kHelmet};
  step = Next({0x500, 0xC1, 0xD1}, {kHelmet}, {}, state);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == 0xC1);
  // A listed piece the look wore already (not put on by the film) takes nothing off: nothing would put it back.
  state = DressState{};
  state.body = true;
  CHECK(Next({0x500, 0x51, 0x61}, {kShorts}, {}, state).kind == DressStep::Kind::Done);
  // Never an item a listed piece is worn as (the cargo pants go on as the work pants' item), nor a body layer.
  state.applied = {kCargo};
  CHECK(Next({0x500, 0x53}, {kCargo}, {}, state).kind == DressStep::Kind::Done);
  state.applied = {kShorts};
  CHECK(Next({0x500, 0xE2, 0x61}, {kShorts}, {}, state).kind == DressStep::Kind::Done);
  // A tee takes no cap, chain, tattoo, gear or unknown item off; a chain, a tattoo or gear put on takes nothing off.
  state.applied = {kTee};
  CHECK(Next({0x500, 0xC1, 0x101, 0x81, 0x91, 0x21}, {kTee}, {}, state).kind == DressStep::Kind::Done);
  state.applied = {kChainA, kRose, kBeltA};
  CHECK(Next({0x500, 0x51, 0x13, 0xC1, 0x102, 0x83, 0x101, 0x81, 0x91}, {kChainA, kRose, kBeltA}, {}, state).kind ==
        DressStep::Kind::Done);
}

// ---- A whole ped dressed, with the game's limit of assets ----

// The wardrobe of the two leads, as far as the order goes: their clothes, and more tattoos than the game takes.
constexpr uint32_t kFirstTattoo = 0x700;
const WardrobeData& Whole() {
  static const WardrobeData data = [] {
    std::string text =
        "C|0|T-Shirts & Tops|0|T|T|tshirts tanktops|T|T\n"
        "C|1|Jackets & Coats|0|T|T|jackets coats|O|O\n"
        "C|2|Pants|0|T|T|pants|L|L\n"
        "C|3|Shorts|0|T|T|shorts cycling|L|L\n"
        "C|4|Skirts|0|T|T|skirts|L|L\n"
        "C|5|Shoes|0|T|T|shoes boots|F|F\n"
        "C|6|Socks|0|T|T|socks|S|S\n"
        "C|7|Hats & Caps|0|T|T|hats|H|H\n"
        "C|8|Masks|0|T|T|masks bandanas||\n"
        "C|9|Glasses|0|T|T|shades goggles||\n"
        "C|10|Necklaces & Chains|0|T|T|necklaces neckwear||\n"
        "C|11|Watches|0|T|T|watches||\n"
        "C|12|Bracelets|0|T|T|bracelets||\n"
        "C|13|Gloves|0|T|T|gloves||\n"
        "C|14|Body Armor|0|T|T|armortorso armorarm armorleg||\n"
        "C|15|Other|0|T|T|||\n"
        "C|16|Hairstyles|1|T|T|||\n"
        "C|17|Tattoos|1|T|T|||\n"
        "C|18|Piercings & Earrings|1|T|T|piercings||\n"
        "C|19|Chest Hair|1|T|T|||\n"
        "G|0|u|r|Tee\nP|00000601||White|c|||||\nP|00000602||Black|c|||||\n"
        "G|1|u|r|Cardigan\nP|00000603||Red|c|||||\n"
        "G|2|u|r|Jeans\nP|00000604||Blue|c|||||\n"
        "G|3|u|r|Shorts\nP|00000605||Blue|c|||||\n"
        "G|4|u|r|Skirt\nP|00000606||Black|c|||||\n"
        "G|5|u|r|Heels\nP|00000607||Black|c|||||\nP|00000608||White|c|||||\n"
        "G|6|u|r|Socks\nP|00000609||White|c|||||\n"
        "G|7|u|r|Cap\nP|0000060A||White|c|||||\n"
        "G|8|u|r|Mask\nP|0000060B||White|c|||||\n"
        "G|9|u|r|Shades\nP|0000060C||Black|c|||||\n"
        "G|10|u|r|Chain\nP|0000060D||Gold|c|||||\n"
        "G|11|u|r|Watch\nP|0000060E||Gold|c|||||\n"
        "G|12|u|r|Bracelet\nP|0000060F||Gold|c|||||\n"
        "G|13|u|r|Gloves\nP|00000610||Black|c|||||\n"
        "G|14|u|r|Vest\nP|00000611||Black|c|||||\n"
        "G|15|u|r|Underwear\nP|00000612||Black|s|||||\n"
        "G|16|u|r|Bob\nP|00000613||Black|c|||||\n"
        "G|18|u|r|Hoops\nP|00000614||Gold|c|||||\n"
        "G|19|u|r|Chest\nP|00000615||Some|c|||||\n"
        "G|17|u|r|Ink\n";
    for (uint32_t i = 0; i < 40; ++i) {
      char line[64];
      std::snprintf(line, sizeof line, "P|%08X||%u|c||U|||\n", kFirstTattoo + i, i);
      text += line;
    }
    WardrobeData read;
    std::string error;
    CHECK(ParseWardrobe(text, &read, &error));
    return read;
  }();
  return data;
}
const DressPiece kHerTee = Piece(0x601), kOwnTee = Piece(0x602), kCardigan = Piece(0x603), kHerJeans = Piece(0x604);
const DressPiece kSkirt = Piece(0x606), kHeels = Piece(0x607), kSocks = Piece(0x609);
const DressPiece kHerCap = Piece(0x60A), kMask = Piece(0x60B), kShades = Piece(0x60C), kChain = Piece(0x60D), kWatch = Piece(0x60E);
const DressPiece kBracelet = Piece(0x60F), kGloves = Piece(0x610), kVest = Piece(0x611), kUnderwear = Piece(0x612);
const DressPiece kBob = Piece(0x613), kHoops = Piece(0x614), kChest = Piece(0x615), kUnheardOf = Piece(0xEC4BD2DEu);
constexpr uint32_t kOwnShorts = 0x605, kOwnShoes = 0x608;

List Tattoos(int count) {
  List out;
  for (int i = 0; i < count; ++i) out.push_back(Piece(kFirstTattoo + static_cast<uint32_t>(i)));
  return out;
}
bool IsTattoo(uint32_t item) { return item >= kFirstTattoo && item < kFirstTattoo + 40; }
List Joined(List a, const List& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}
// Lucia as the recordings had her: underwear of the story, tattoos and a piercing first, then what is seen.
List HerClothes(int tattoos) {
  return Joined(Joined({kUnderwear}, Tattoos(tattoos)),
                {kHoops, kBob, kChain, kBracelet, kCardigan, kHerTee, kSkirt, kHeels, kShades, kVest});
}

// A ped as build 1.0.2.1 has it: its look is one asset and each piece put on one more, whatever came off since; nothing goes on
// from 24 on, and a look built again as a whole counts as one. What the game would do otherwise is switched here.
struct StandIn {
  std::vector<uint32_t> worn = {kOwnTee.item, kOwnShorts, kOwnShoes};
  int count = 1;
  bool counted = true;      // the plugin can read the count
  bool bake_counts = true;  // a bake makes one of all
  int lost = 0;             // so many bakes do not land
  bool hides_shoes = false; // a bake that lands leaves the shoes that are on undrawn, as the game seems to
  std::vector<uint32_t> hidden;
  int late = 0;             // so many asks for shoes to go on again end with their files not in
  int late_asks = 0;        // ... how many did
  // What was done to it, and to the peds made in its place.
  int refused = 0, bakes = 0, removed = 0, made = 0, steps = 0;
  int most = 1;             // the count at its highest
  MadeForRoom room;         // whose ped was made again, as the host keeps it
  List went_on;
  bool bare = false;        // without anything on its top, legs or feet at some time
  DressStep last;
};

bool Covered(const StandIn& ped, uint16_t place) {
  return std::any_of(ped.worn.begin(), ped.worn.end(), [&](uint32_t item) {
    const WardrobePiece* found = FindPiece(Whole(), item);
    return found && (PlacesOf(Whole(), *found) & place) != 0;
  });
}

// The host's part (plugin/director.cpp DressOne and TookJob): one step after another until there is nothing to do.
void DressIt(StandIn* ped, const List& dress, const std::vector<uint32_t>& undress, DressState* state) {
  const auto off = [&](uint32_t item) { ped->worn.erase(std::remove(ped->worn.begin(), ped->worn.end(), item), ped->worn.end()); };
  Item actor;
  actor.id = 4;
  actor.dress = dress;
  actor.undress = undress;
  for (int steps = 0; steps < 300; ++steps) {
    state->assets = ped->counted ? ped->count : 0;
    state->body = true;
    state->made_again = ped->room.Was(actor, 1);
    state->not_drawn = {ped->hidden.begin(), ped->hidden.end()};
    const DressStep step = NextDressStep(Whole(), ped->worn, dress, undress, *state);
    ped->last = step;
    if (step.kind == DressStep::Kind::Done) return;
    ++ped->steps;
    if (step.kind == DressStep::Kind::Anew) {
      ped->room.Now(actor, 1);
      ++ped->made;
      ped->worn = {kOwnTee.item, kOwnShorts, kOwnShoes};
      ped->count = 1;
      ped->went_on.clear();
      const bool no_bake = state->no_bake, shoes_again = state->shoes_again;
      *state = DressState{};
      state->no_bake = no_bake;   // of the model
      state->shoes_again = shoes_again;
      ped->hidden.clear();
      continue;
    }
    const int before = state->assets;
    const uint64_t key = PieceKey(step.piece.item, step.piece.pack);
    if (step.kind == DressStep::Kind::Wear) {
      if (ped->count >= 24) {
        ++ped->refused;
        state->given_up.insert(key);
        continue;
      }
      if (step.again) state->on_again.insert(key);
      if (step.again && ped->late > 0) {
        --ped->late;
        ++ped->late_asks;
        AgainInVain(state, key);
        continue;
      }
      // What it covers comes off for it, as the wardrobe has it.
      bool alone = true;
      if (const WardrobePiece* found = FindPiece(Whole(), step.piece)) {
        const std::vector<uint32_t> covers = CoveredCategories(Whole(), *found);
        for (const uint32_t item : std::vector<uint32_t>(ped->worn)) {
          const WardrobePiece* other = FindPiece(Whole(), item);
          const std::vector<uint32_t> theirs = other ? CoveredCategories(Whole(), *other) : std::vector<uint32_t>{};
          if (std::none_of(theirs.begin(), theirs.end(),
                           [&](uint32_t one) { return std::find(covers.begin(), covers.end(), one) != covers.end(); })) {
            continue;
          }
          off(item);
          alone = false;
        }
        if ((PlacesOf(Whole(), *found) & (kPlaceTop | kPlaceLegs | kPlaceFeet | kPlaceOuter)) != 0 && !step.again) state->covering_since_bake = true;
      }
      ped->worn.push_back(step.piece.item);
      ped->hidden.erase(std::remove(ped->hidden.begin(), ped->hidden.end(), step.piece.item), ped->hidden.end());
      state->again_in_vain.erase(key);
      ped->most = std::max(ped->most, ++ped->count);
      ped->went_on.push_back(step.piece);
      state->applied.push_back(step.piece);
      if (alone) state->alone.insert(key);
    } else if (step.kind == DressStep::Kind::TakeOff || step.kind == DressStep::Kind::Remove) {
      off(step.item);
      ++ped->removed;
      if (step.kind == DressStep::Kind::TakeOff) {
        state->applied.erase(std::remove(state->applied.begin(), state->applied.end(), step.piece), state->applied.end());
        state->alone.erase(key);
      }
    } else if (step.kind == DressStep::Kind::Bake) {
      ++ped->bakes;
      const bool lands = ped->count < 24 && ped->bakes > ped->lost;
      if (lands && ped->bake_counts) ped->count = 1;
      if (lands && ped->hides_shoes) {
        for (const uint32_t item : ped->worn) {
          const WardrobePiece* found = FindPiece(Whole(), item);
          if (found && (PlacesOf(Whole(), *found) & kPlaceFeet) != 0) ped->hidden = {item};
        }
      }
      BakeEnded(state, lands, before, ped->counted ? ped->count : 0);
    } else {
      CHECK(!"no look is put on whole here");
      return;
    }
    if (!Covered(*ped, kPlaceTop) || !Covered(*ped, kPlaceLegs) || !Covered(*ped, kPlaceFeet)) ped->bare = true;
  }
  CHECK(!"the dressing never ended");
}

List Missing(const StandIn& ped, const List& dress) {
  List out;
  for (const DressPiece& piece : dress) {
    if (std::find(ped.worn.begin(), ped.worn.end(), piece.item) == ped.worn.end()) out.push_back(piece);
  }
  return out;
}
bool AllJewels(const List& pieces) {
  return std::all_of(pieces.begin(), pieces.end(), [](const DressPiece& piece) {
    return IsTattoo(piece.item) || piece == kHoops || piece == kChain || piece == kBracelet || piece == kWatch;
  });
}
const std::vector<uint32_t> kHerOwn = {kOwnTee.item, kOwnShorts, kOwnShoes};

// What is seen first goes on first, a tattoo last; within a group as the list has it.
void TestWhatIsSeenGoesOnFirst() {
  const List jason = Joined(Tattoos(11), {kUnheardOf, kChest, kBob, kSocks, kHerTee, kCardigan, kHerJeans, kHeels, kChain, kBracelet,
                                          kWatch, kMask, kVest, kGloves, kHerCap, kShades});
  const List order = InDressOrder(Whole(), jason);
  const List expected = Joined({kHerTee, kCardigan, kHerJeans, kSocks, kHeels, kBob, kHerCap, kShades, kVest, kMask, kGloves, kUnheardOf,
                                kChest, kChain, kBracelet, kWatch},
                               Tattoos(11));
  CHECK(order == expected);
  // The underwear of a story is filed under no category: it keeps its place before the clothes over it.
  CHECK(InDressOrder(Whole(), HerClothes(2)).front() == kUnderwear);
  const DressStep first = NextDressStep(Whole(), kHerOwn, jason, {}, {});
  CHECK(first.kind == DressStep::Kind::Wear && first.piece == kHerTee);
  // Lucia: the clothes and shoes within the first five, the shades and the vest before any tattoo.
  StandIn ped;
  DressState state;
  DressIt(&ped, HerClothes(15), kHerOwn, &state);
  const auto place = [&](const DressPiece& piece) {
    return std::find(ped.went_on.begin(), ped.went_on.end(), piece) - ped.went_on.begin();
  };
  for (const DressPiece& piece : {kCardigan, kHerTee, kSkirt, kHeels}) CHECK(place(piece) < 5);
  CHECK(place(kShades) < 8 && place(kVest) < 8);
}

// The two leads as a recording read them, with the wardrobe the plugin carries: seen first of them are the clothes, the hair
// and the glasses, and the last of all their tattoos.
void TestTheLeadsAsTheyWereRecorded() {
  std::ifstream file("data/wardrobe.txt", std::ios::binary);
  std::stringstream text;
  text << file.rdbuf();
  WardrobeData book;
  std::string error;
  CHECK(ParseWardrobe(text.str(), &book, &error));
  const auto worn = [](std::initializer_list<uint32_t> items) {
    List out;
    for (const uint32_t item : items) out.push_back(Piece(item));
    return out;
  };
  const List hers = worn({0x41102F7Bu, 0x876B0142u, 0xCB615D5Fu, 0xA7A72C36u, 0x9F14879Fu, 0xF837BF7Bu, 0xFD639D5Au, 0xEAA1D92Au,
                          0xF64192FAu, 0xFDFA2C18u, 0x66BA7CA5u, 0x47216470u, 0xABAAB0C7u, 0x7535B8E4u, 0xBA972A76u, 0xFB5899C7u,
                          0x0ED5FDE4u, 0xCC198669u, 0xC3A087DCu, 0x6539DB49u, 0x6851E279u, 0xA425130Au, 0x36F36229u, 0x81E911FAu,
                          0x28E6EA97u});
  const List her_order = InDressOrder(book, hers);
  CHECK(her_order.size() == 25 && std::is_permutation(her_order.begin(), her_order.end(), hers.begin()));
  // Underwear of the story, skirt, tee, shoes, hair, shades, then a piercing, a chain, a bracelet, hoops.
  const List her_seen = worn({0x41102F7Bu, 0xA425130Au, 0x36F36229u, 0x81E911FAu, 0xCC198669u, 0x28E6EA97u, 0xCB615D5Fu, 0xC3A087DCu,
                              0x6539DB49u, 0x6851E279u});
  CHECK(std::equal(her_seen.begin(), her_seen.end(), her_order.begin()));
  const List his = worn({0x862D8ACDu, 0x8BEF110Eu, 0xF36C145Du, 0xFD092E82u, 0x0D478648u, 0xDA40D3D4u, 0xA542E5E3u, 0x229A0EF7u,
                         0xCBB7F24Fu, 0xD4507FD8u, 0x21219C0Du, 0xEC4BD2DEu, 0x9092F625u, 0x645AA814u, 0x1CD3F55Fu, 0x9F53559Eu,
                         0x2E3412DDu, 0x4FE62BA4u, 0x79534065u, 0xEA6CA759u, 0xF1B3B1D3u, 0x8CD5D915u, 0x13445E47u});
  const List his_order = InDressOrder(book, his);
  CHECK(his_order.size() == 23 && std::is_permutation(his_order.begin(), his_order.end(), his.begin()));
  // Tee, jacket, jeans, socks, boots, hair, glasses, a piece nobody lists, the chest, pendant, bracelet, watch.
  const List his_seen = worn({0x79534065u, 0xEA6CA759u, 0xF1B3B1D3u, 0x1CD3F55Fu, 0x8CD5D915u, 0x645AA814u, 0x13445E47u, 0xEC4BD2DEu,
                              0x9092F625u, 0x9F53559Eu, 0x2E3412DDu, 0x4FE62BA4u});
  CHECK(std::equal(his_seen.begin(), his_seen.end(), his_order.begin()));
}

// More pieces than the game takes at once: the look is built again in between, and everything goes on.
void TestMorePiecesThanTheGameTakes() {
  const List list = HerClothes(16);
  CHECK(list.size() == 27);
  StandIn her;
  DressState begun;
  DressIt(&her, list, kHerOwn, &begun);
  CHECK(Missing(her, list).empty() && her.refused == 0 && her.most == 23 && her.bakes == 1 && her.made == 0);
  const List dress = HerClothes(19);
  CHECK(dress.size() == 30);
  StandIn ped;
  DressState state;
  DressIt(&ped, dress, kHerOwn, &state);
  CHECK(ped.refused == 0 && Missing(ped, dress).empty());
  CHECK(ped.bakes == 1 && !ped.last.full);
  CHECK(ped.count <= 23 && !state.covering_since_bake);
  // As the recordings had her: 25 and 26.
  for (const int tattoos : {14, 15}) {
    StandIn lucia;
    DressState hers;
    DressIt(&lucia, HerClothes(tattoos), kHerOwn, &hers);
    CHECK(lucia.refused == 0 && Missing(lucia, HerClothes(tattoos)).empty() && lucia.bakes == 1);
  }
  // More than two times the limit.
  const List many = Joined(HerClothes(40), {kWatch, kGloves, kHerCap, kMask, kSocks, kChest});
  StandIn full;
  DressState on;
  DressIt(&full, many, kHerOwn, &on);
  CHECK(full.refused == 0 && Missing(full, many).empty() && full.bakes == 2);
}

// With room for all, one bake, at the end; with the last piece the game takes, before it, as it would not land after it.
void TestTheBakeIsNotLost() {
  const List few = HerClothes(11);
  CHECK(few.size() == 22);
  StandIn ped;
  DressState state;
  DressIt(&ped, few, kHerOwn, &state);
  CHECK(ped.bakes == 1 && ped.refused == 0 && Missing(ped, few).empty() && !state.covering_since_bake);
  CHECK(ped.count == 1);
  const List all = HerClothes(12);
  CHECK(all.size() == 23);
  StandIn last;
  DressState its;
  DressIt(&last, all, kHerOwn, &its);
  CHECK(last.bakes == 1 && last.refused == 0 && Missing(last, all).empty() && !its.covering_since_bake);
}

// Shoes that a bake left on and not drawn go on once more, by themselves and last of all, and no bake follows that would hide
// them again; only shoes, and nothing at all while that is switched off.
void TestShoesTheBakeHides() {
  for (const int tattoos : {3, 11, 12, 13, 19, 35}) {   // a bake at the end, before the last pieces, and two of them
    const List dress = HerClothes(tattoos);
    StandIn ped;
    ped.hides_shoes = true;
    DressState state;
    state.shoes_again = true;
    DressIt(&ped, dress, kHerOwn, &state);
    CHECK(ped.hidden.empty() && ped.refused == 0 && ped.made == 0 && Missing(ped, dress).empty() && !state.covering_since_bake);
    CHECK(ped.went_on.back() == kHeels && ped.went_on.size() == dress.size() + 1);
    const int steps = ped.steps;
    DressIt(&ped, dress, kHerOwn, &state);
    CHECK(ped.steps == steps);
    // Another piece over all of that is another bake, and they go on after that one too.
    List more = dress;
    more.push_back(kHerJeans);
    more.erase(std::remove(more.begin(), more.end(), kSkirt), more.end());
    DressIt(&ped, more, kHerOwn, &state);
    CHECK(ped.hidden.empty() && ped.went_on.back() == kHeels && Missing(ped, more).empty());
    StandIn off;
    off.hides_shoes = true;
    DressState as_it_was;
    as_it_was.shoes_again = false;
    DressIt(&off, dress, kHerOwn, &as_it_was);
    CHECK(off.hidden == std::vector<uint32_t>{kHeels.item} && off.went_on.size() == dress.size());
  }
  // Not loaded in time, they are asked for again as any piece is; too often, and they wait until the pieces given up are asked
  // for again, still on and not given up. Once they went on they are left alone then.
  for (const int late : {1, 2, 3, 5, 6}) {
    const List dress = HerClothes(13);
    StandIn ped;
    ped.hides_shoes = true;
    ped.late = late;
    DressState state;
    state.shoes_again = true;
    DressIt(&ped, dress, kHerOwn, &state);
    CHECK(ped.hidden.empty() == (late < 3) && ped.late_asks == std::min(late, 3));
    CHECK(state.given_up.empty() && Missing(ped, dress).empty() && ped.last.kind == DressStep::Kind::Done);
    const int asked = ped.late_asks;
    DressIt(&ped, dress, kHerOwn, &state);
    CHECK(ped.late_asks == asked);   // not without end
    AgainLater(&state);
    DressIt(&ped, dress, kHerOwn, &state);
    CHECK(ped.hidden.empty() == (late < 6));
    AgainLater(&state);
    DressIt(&ped, dress, kHerOwn, &state);
    CHECK(ped.hidden.empty() && ped.went_on.back() == kHeels && ped.went_on.size() == dress.size() + 1);
    ped.hidden = {kHeels.item};   // and the game does not draw them after that either
    AgainLater(&state);
    DressIt(&ped, dress, kHerOwn, &state);
    CHECK(ped.went_on.size() == dress.size() + 1);
  }
  // They stay as they are when the game does not draw them after that either, and on a ped that takes nothing more.
  DressState state;
  state.shoes_again = true;
  state.not_drawn = {kHeels.item, kSkirt.item};
  const std::vector<uint32_t> worn = {kSkirt.item, kHeels.item};
  DressStep step = NextDressStep(Whole(), worn, {kSkirt, kHeels}, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.again && step.piece == kHeels);
  state.assets = kMostAssets;
  CHECK(NextDressStep(Whole(), worn, {kSkirt, kHeels}, {}, state).kind == DressStep::Kind::Done);
  state.assets = 1;
  state.on_again = {PieceKey(kHeels.item, kHeels.pack)};
  CHECK(NextDressStep(Whole(), worn, {kSkirt, kHeels}, {}, state).kind == DressStep::Kind::Done);
  state.on_again.clear();
  state.covering_since_bake = true;
  CHECK(NextDressStep(Whole(), worn, {kSkirt, kHeels}, {}, state).kind == DressStep::Kind::Bake);
}

// A ped that is full a second time is left as it is, however often it is looked at.
void LeftAlone(StandIn* ped, const List& dress, DressState* state) {
  CHECK(ped->last.kind == DressStep::Kind::Done && ped->last.full && ped->made == 1);
  const int steps = ped->steps;
  for (int i = 0; i < 5; ++i) DressIt(ped, dress, kHerOwn, state);
  CHECK(ped->steps == steps && ped->refused == 0 && AllJewels(Missing(*ped, dress)));
}

// Should the game count no less after a bake, there is no second one for that ped. Full, it is made again, once; then a tattoo
// or two stay off, and nothing is asked of the game that it would refuse.
void TestABakeThatMakesNoRoom() {
  const List dress = HerClothes(19);
  StandIn ped;
  ped.bake_counts = false;
  DressState state;
  DressIt(&ped, dress, kHerOwn, &state);
  CHECK(ped.bakes == 2 && Missing(ped, dress).size() == 7);
  LeftAlone(&ped, dress, &state);
}

// A bake that did not land is still due: made once more, and no third time. Nothing comes off for it, as that makes no room.
void TestABakeThatDidNotLand() {
  const List few = HerClothes(11);
  StandIn once;
  once.lost = 1;
  DressState state;
  DressIt(&once, few, kHerOwn, &state);
  CHECK(once.bakes == 2 && once.made == 0 && Missing(once, few).empty() && !state.covering_since_bake);
  CHECK(once.went_on.size() == few.size());   // each of them once
  StandIn never;
  never.lost = 100;
  DressState marked;
  DressIt(&never, few, kHerOwn, &marked);
  CHECK(never.bakes == 2 && never.made == 0 && !never.last.full && Missing(never, few).empty());
  CHECK(marked.covering_since_bake);   // it is known that the body may show
  // With one more on it is full, and the bake still due: another ped is made, whose bakes land.
  const List all = HerClothes(12);
  StandIn second;
  second.lost = 2;
  DressState its;
  DressIt(&second, all, kHerOwn, &its);
  CHECK(second.bakes == 3 && second.made == 1 && Missing(second, all).empty() && !its.covering_since_bake && !second.last.full);
  // More pieces than the game takes and no bake that lands, on neither ped: as many as it takes, the seen ones among them.
  StandIn both;
  both.lost = 100;
  DressState half;
  DressIt(&both, HerClothes(19), kHerOwn, &half);
  CHECK(both.bakes == 4 && both.most == 24);
  LeftAlone(&both, HerClothes(19), &half);
}

// A ped that counts all the game takes before anything of the list is on: made again once, and all of the list goes on.
void TestAPedThatIsFullFromTheStart() {
  const List dress = HerClothes(17);
  StandIn ped;
  ped.count = 24;
  DressState state;
  DressIt(&ped, dress, kHerOwn, &state);
  CHECK(ped.made == 1 && ped.refused == 0 && Missing(ped, dress).empty() && !ped.last.full && ped.most == 23);
  // All of it on, and nothing to come: it stays.
  StandIn dressed;
  dressed.count = 24;
  dressed.worn.clear();
  for (const DressPiece& piece : dress) dressed.worn.push_back(piece.item);
  DressState done;
  DressIt(&dressed, dress, kHerOwn, &done);
  CHECK(dressed.steps == 0 && !dressed.last.full);
}

// The count cannot be read: as before, the pieces in the order they are seen, and a bake at the end that is tried twice.
void TestAPedWhoseCountIsUnknown() {
  const List dress = HerClothes(15);
  StandIn ped;
  ped.counted = false;
  DressState state;
  DressIt(&ped, dress, kHerOwn, &state);
  CHECK(AllJewels(Missing(ped, dress)) && ped.bakes <= 2 && ped.made == 0);
}

// A ped that is not built again as a whole: the order alone. Another one would end the same, so none is made.
void TestAPedThatIsNotBuiltAgain() {
  StandIn ped;
  DressState state;
  state.no_bake = true;
  DressIt(&ped, HerClothes(19), kHerOwn, &state);
  CHECK(ped.bakes == 0 && ped.refused == 0 && ped.made == 0 && ped.last.full && AllJewels(Missing(ped, HerClothes(19))));
  for (const uint32_t own : kHerOwn) CHECK(std::find(ped.worn.begin(), ped.worn.end(), own) == ped.worn.end());
  // A piece the person puts on then: on another ped it goes on before the tattoos.
  const List changed = Joined(HerClothes(19), {kGloves});
  DressIt(&ped, changed, kHerOwn, &state);
  CHECK(ped.refused == 0 && Missing(ped, {kGloves}).empty());
  LeftAlone(&ped, changed, &state);
}

// Nobody stands in their underwear while they dress: the look's own clothes come off once the list's are on, before the hair,
// the jewellery and the tattoos.
void TestNobodyIsBareWhileTheyDress() {
  StandIn ped;
  DressState state;
  DressIt(&ped, HerClothes(15), kHerOwn, &state);
  CHECK(!ped.bare);
  for (const uint32_t own : kHerOwn) CHECK(std::find(ped.worn.begin(), ped.worn.end(), own) == ped.worn.end());
  const DressStep step = NextDressStep(Whole(), {kOwnShorts, 0x601, 0x603, 0x606, 0x607, 0x612}, HerClothes(15), kHerOwn, {});
  CHECK(step.kind == DressStep::Kind::Remove && step.item == kOwnShorts);
  // The skirt would not go on: the look's own shorts stay until it does. What a person takes off a C Actor comes off.
  DressState refused;
  refused.given_up.insert(PieceKey(kSkirt.item, kSkirt.pack));
  const std::vector<uint32_t> without = {kOwnShorts, 0x601, 0x603, 0x607, 0x612};
  const DressStep kept = NextDressStep(Whole(), without, HerClothes(15), kHerOwn, refused);
  CHECK(kept.kind == DressStep::Kind::Wear && kept.piece == kBob);
  refused.undress_waits = false;
  CHECK(NextDressStep(Whole(), without, HerClothes(15), kHerOwn, refused).kind == DressStep::Kind::Remove);
}

// A ped that wears all the game takes, and the person changes a piece: it is made again with the new list, once for each
// change, and nothing is asked for that the game would refuse.
void TestAChangeByHandOnAFullPed() {
  const List dress = HerClothes(12);
  CHECK(dress.size() == 23);
  StandIn ped;
  DressState state;
  state.no_bake = true;
  DressIt(&ped, dress, kHerOwn, &state);
  CHECK(ped.count == 24 && ped.made == 0 && !ped.last.full && Missing(ped, dress).empty());
  const List changed = WithPiece(Whole(), dress, kHerJeans, nullptr);
  CHECK(changed.size() == 23);
  DressIt(&ped, changed, kHerOwn, &state);
  CHECK(ped.made == 1 && ped.refused == 0 && Missing(ped, changed).empty() && Missing(ped, {kSkirt}).size() == 1);
  // A piece off comes off by itself, and leaves the count; on again it takes another ped, as any change does.
  const List less = WithoutPiece(changed, kShades);
  DressIt(&ped, less, kHerOwn, &state);
  CHECK(ped.made == 1 && ped.count == 24 && ped.last.kind == DressStep::Kind::Done && Missing(ped, {kShades}).size() == 1);
  DressIt(&ped, changed, kHerOwn, &state);
  CHECK(ped.made == 2 && ped.refused == 0 && Missing(ped, changed).empty());
}

// Whose ped was made again for want of room, and for what: another look or list is worth another ped, the same is not.
void TestMadeForRoomOnce() {
  MadeForRoom room;
  Item her;
  her.id = 4;
  her.outfit = 1;
  her.dress = {kHerTee, kSkirt};
  CHECK(!room.Was(her, 7));
  room.Now(her, 7);
  CHECK(room.Was(her, 7) && room.Was(her, 7));
  Item other = her;
  other.id = 5;
  CHECK(!room.Was(other, 7) && room.Was(her, 7));
  // Changed and changed back: that is a change.
  Item changed = her;
  changed.dress.push_back(kShades);
  CHECK(!room.Was(changed, 7) && !room.Was(her, 7));
  room.Now(her, 7);
  CHECK(!room.Was(her, 8));   // another film's actor has the same number
  // Another look for her: refused by the game from 24 on, so her ped is made again for it, once.
  CHECK(!room.ForALook(her, 7, 0) && !room.ForALook(her, 7, 23));
  her.outfit = 12;
  CHECK(room.ForALook(her, 7, 24));
  CHECK(!room.ForALook(her, 7, 24) && room.Was(her, 7));
  her.outfit = 3;
  CHECK(room.ForALook(her, 7, 24));
}

// The step at the limit itself, and one before it.
void TestTheStepAtTheLimit() {
  const List dress = HerClothes(13);
  CHECK(dress.size() == 24);
  DressState state;
  state.applied = dress;
  for (const DressPiece& piece : dress) state.alone.insert(PieceKey(piece.item, piece.pack));
  state.assets = 24;
  std::vector<uint32_t> worn;
  for (const DressPiece& piece : dress) worn.push_back(piece.item);
  const List changed = WithPiece(Whole(), dress, kOwnTee, nullptr);
  DressStep step = NextDressStep(Whole(), worn, changed, {}, state);
  CHECK(step.kind == DressStep::Kind::Anew);
  // Made again for this already: it is not asked for, so the tee it was to replace stays on. What is to come off still does.
  state.made_again = true;
  step = NextDressStep(Whole(), worn, changed, {}, state);
  CHECK(step.kind == DressStep::Kind::Done && step.full);
  std::vector<uint32_t> over_own = worn;
  over_own.push_back(kOwnShoes);
  step = NextDressStep(Whole(), over_own, changed, {kOwnShoes}, state);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == kOwnShoes);
  CHECK(TooManyPieces(24).find("24") != std::string::npos);
  // One before the limit the bake comes first, then the change.
  state.made_again = false;
  state.assets = 23;
  CHECK(NextDressStep(Whole(), worn, changed, {}, state).kind == DressStep::Kind::Bake);
  state.assets = 1;
  step = NextDressStep(Whole(), worn, changed, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kOwnTee);
  // The look whole again is refused at the limit as well, and so is a bake.
  state.assets = 24;
  state.covering_since_bake = true;
  CHECK(NextDressStep(Whole(), worn, dress, {}, state).kind == DressStep::Kind::Anew);
  state.look_again = true;
  CHECK(NextDressStep(Whole(), worn, dress, {}, state).kind == DressStep::Kind::Anew);
  state.made_again = true;
  step = NextDressStep(Whole(), worn, dress, {}, state);
  CHECK(step.kind == DressStep::Kind::Done && step.full);
  state.assets = 23;
  CHECK(NextDressStep(Whole(), worn, dress, {}, state).kind == DressStep::Kind::Redress);
}

// A recorded piece the wardrobe does not list is asked for as it was worn, once, after the listed ones that are seen: the
// game refuses it, or it stays; one that took a listed piece's place comes off again.
void TestAPieceNobodyLists() {
  const List dress = {kUnheardOf, Piece(kFirstTattoo), kChain, kHerTee, kSkirt, kHeels, kMask};
  std::vector<uint32_t> worn = {0x601, 0x606, 0x607, 0x60B};
  DressState state;
  state.applied = {kHerTee, kSkirt, kHeels, kMask};
  DressStep step = NextDressStep(Whole(), worn, dress, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kUnheardOf);
  state.refused.insert(PieceKey(kUnheardOf.item, kUnheardOf.pack));
  step = NextDressStep(Whole(), worn, dress, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kChain);
  // Refused, everything else on: done, and it is not asked for again.
  worn.insert(worn.end(), {0x60D, kFirstTattoo});
  CHECK(NextDressStep(Whole(), worn, dress, {}, state).kind == DressStep::Kind::Done);
  // It went on and took the mask's place: it comes off, and the mask goes on again.
  worn.erase(std::remove(worn.begin(), worn.end(), 0x60Bu), worn.end());
  worn.push_back(kUnheardOf.item);
  state.applied.push_back(kUnheardOf);
  state.alone.insert(PieceKey(kUnheardOf.item, kUnheardOf.pack));
  step = NextDressStep(Whole(), worn, dress, {}, state);
  CHECK(step.kind == DressStep::Kind::TakeOff && step.piece == kUnheardOf);
  worn.pop_back();
  step = NextDressStep(Whole(), worn, dress, {}, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kMask);
  // Which lists it is tried for: known clothes with a piece among them; a uniform nobody lists only on somebody in it.
  CHECK(AskedAsItWasWorn(Whole(), {0x601}, dress));
  const List uniform = {Piece(0xE1000001u), Piece(0xE1000002u), Piece(0xE1000003u)};
  CHECK(!AskedAsItWasWorn(Whole(), {0x601, 0x606}, uniform));
  CHECK(AskedAsItWasWorn(Whole(), {0xE1000001u, 0xE1000002u}, uniform));
}

// How one piece is asked for on a ped, as the host goes about it (plugin/director.cpp DressOne and TookJob): so many asks that wait for its
// files do not load it in time (`slow`), and once it is loaded the game takes it or not. A second and third ask only look whether it is
// there, but for one that waits in full. How often it was asked for.
int AsksFor(const DressPiece& piece, int slow, bool takes, DressState* state) {
  constexpr int kMost = 3;   // kMostWears and kMostUnloaded
  const bool listed = FindPiece(Whole(), piece) != nullptr;
  const uint64_t key = PieceKey(piece.item, piece.pack);
  std::vector<uint32_t> worn = kHerOwn;
  int asks = 0, waited = 0, unloaded = 0;
  for (int tries = 0; tries < 50;) {
    if (NextDressStep(Whole(), worn, {piece}, {}, *state).kind != DressStep::Kind::Wear) return asks;
    if (++tries > MostAsks(listed, kMost, unloaded)) {
      (listed ? state->given_up : state->refused).insert(key);
      continue;
    }
    waited += asks++ == 0 || WaitsInFull(listed, unloaded);
    const bool late = waited <= slow;
    if (!late && takes) {
      worn.push_back(piece.item);
      state->applied.push_back(piece);
    } else if (StaysOffForGood(listed, late)) {
      state->refused.insert(key);
    } else if (late && ++unloaded >= kMost) {
      state->given_up.insert(key);
    }
  }
  CHECK(!"it is asked for without end");
  return asks;
}

// The four pieces of a mission's suit, which the wardrobe does not list, took more than 6 s each to load on a PC short of memory, and
// the man of a film stood there in a T-shirt till its end (2026-12-29). Fails while one that is slow is taken for one that is refused.
void TestAnUnlistedPieceThatLoadsSlowly() {
  const uint64_t key = PieceKey(kUnheardOf.item, kUnheardOf.pack);
  for (const int slow : {0, 1}) {
    DressState state;
    CHECK(AsksFor(kUnheardOf, slow, true, &state) == slow + 1 && state.applied.size() == 1 && state.refused.empty() && state.given_up.empty());
  }
  // The game does not want it: one ask once it is loaded, and it stays off for good.
  for (const int slow : {0, 1}) {
    DressState state;
    CHECK(AsksFor(kUnheardOf, slow, false, &state) == slow + 1 && state.refused.count(key) == 1 && state.applied.empty());
    state.given_up.clear();
    CHECK(AsksFor(kUnheardOf, 0, true, &state) == 0);
  }
  // It never loads: given up for now after as many asks as a listed one, and asked for again when those are.
  DressState never, listed;
  CHECK(AsksFor(kUnheardOf, 100, true, &never) == 3 && never.given_up.count(key) == 1 && never.refused.empty());
  CHECK(AsksFor(kChain, 100, true, &listed) == 3 && listed.given_up.size() == 1 && listed.refused.empty());
  CHECK(AsksFor(kUnheardOf, 100, true, &never) == 0);
  never.given_up.clear();
  CHECK(AsksFor(kUnheardOf, 1, true, &never) == 2 && never.applied.size() == 1);
}

// Unlisted covering items (from mission outfits whose parts are in DressState::covers) go on before `undress` runs,
// hold the look's own covering piece on if they fail or are refused, and `keep_covered` stops `undress` from leaving a
// protected part (e.g. Lucia's chest or anyone's legs) bare when `dress` has no covering piece for it.
void TestUnlistedCoveringClothesAndKeepCovered() {
  const DressPiece kLingerie = Piece(0x410A292Fu);
  const DressPiece kHeistPants = Piece(0xE3F0B72Fu);
  const DressPiece kHeistBoots = Piece(0x80AF50FCu);
  const DressPiece kHeistJacket = Piece(0x9D080C67u);
  const DressPiece kHeistGloves = Piece(0x17A43EEAu);
  const DressPiece kHeistArmour = Piece(0xA1000001u);
  constexpr unsigned kHands = 1u << 8;
  constexpr unsigned kArmourTorso = 1u << 9;

  // 1. Unlisted covering clothes/shoes are ordered BEFORE listed hair/shades and BEFORE `undress` runs;
  //    non-covering unlisted gear (gloves) stays after `undress`.
  const List heist = {kBob, kShades, kHeistGloves, kHeistBoots, kHeistPants, kLingerie, kHeistJacket};
  DressState state;
  state.covers = {
      {kLingerie.item, unsigned{kPlaceTop} | kPlaceLegs | kPlaceBra},
      {kHeistPants.item, unsigned{kPlaceLegs}},
      {kHeistBoots.item, unsigned{kPlaceFeet}},
      {kHeistJacket.item, unsigned{kPlaceOuter}},
      {kHeistGloves.item, kHands},
      {kHeistArmour.item, kArmourTorso},
  };
  std::vector<uint32_t> worn = kHerOwn;
  // All unlisted clothes (pants, lingerie, jacket in list order) go on first, then unlisted boots, all BEFORE `undress`.
  DressStep step = NextDressStep(Whole(), worn, heist, kHerOwn, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kHeistPants);
  worn.push_back(kHeistPants.item);
  step = NextDressStep(Whole(), worn, heist, kHerOwn, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kLingerie);
  worn.push_back(kLingerie.item);
  step = NextDressStep(Whole(), worn, heist, kHerOwn, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kHeistJacket);
  worn.push_back(kHeistJacket.item);
  step = NextDressStep(Whole(), worn, heist, kHerOwn, state);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kHeistBoots);
  worn.push_back(kHeistBoots.item);
  // Now all covering clothes and shoes are on: `undress` runs BEFORE hair, shades and unlisted gloves.
  step = NextDressStep(Whole(), worn, heist, kHerOwn, state);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == kOwnTee.item);

  // 2. Unlisted covering piece refused / given up keeps the base tank top on (even with keep_covered == 0).
  DressState refused = state;
  refused.refused.insert(PieceKey(kLingerie.item, kLingerie.pack));
  const std::vector<uint32_t> without_top = {kOwnTee.item, kOwnShorts, kOwnShoes, kHeistPants.item, kHeistJacket.item, kHeistBoots.item};
  step = NextDressStep(Whole(), without_top, heist, kHerOwn, refused);
  // kOwnTee stays (kLingerie is missing for kPlaceTop); kOwnShorts comes off because kHeistPants covers kPlaceLegs.
  CHECK(step.kind == DressStep::Kind::Remove && step.item == kOwnShorts);
  const std::vector<uint32_t> only_own_tee = {kOwnTee.item, kHeistPants.item, kHeistJacket.item, kHeistBoots.item};
  step = NextDressStep(Whole(), only_own_tee, heist, kHerOwn, refused);
  // kOwnTee still waits; next step moves on to kBob instead of stripping kOwnTee.
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kBob);
  // Same when the unlisted piece is in given_up instead of refused.
  DressState given_up = state;
  given_up.given_up.insert(PieceKey(kLingerie.item, kLingerie.pack));
  step = NextDressStep(Whole(), only_own_tee, heist, kHerOwn, given_up);
  CHECK(step.kind == DressStep::Kind::Wear && step.piece == kBob);

  // 3. Missing top on Lucia (`keep_covered` protects chest and legs): `dress` has pants, boots, jacket, armour, gloves
  //    (NO top or bra at all), and `undress` contains her base tank top (`kOwnTee`) and shorts/shoes.
  //    Neither an open jacket (`kPlaceOuter`), a listed cardigan (`kPlaceOuter`), nor body armour (`kArmourTorso`)
  //    counts as covering the chest, so her base tank top stays on!
  const List no_top = {kHeistPants, kHeistBoots, kHeistJacket, kHeistArmour, kHeistGloves, kCardigan, kVest};
  DressState lucia = state;
  lucia.keep_covered = unsigned{kPlaceLegs} | kPlaceTop | kPlaceBra;
  const std::vector<uint32_t> lucia_worn = {kOwnTee.item, kOwnShorts, kOwnShoes, kHeistPants.item, kHeistBoots.item,
                                            kHeistJacket.item, kHeistArmour.item, kHeistGloves.item, kCardigan.item, kVest.item};
  // Shorts and shoes come off (covered by heist pants and boots), then Done — kOwnTee is NEVER stripped!
  step = NextDressStep(Whole(), lucia_worn, no_top, kHerOwn, lucia);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == kOwnShorts);
  const std::vector<uint32_t> lucia_after_shorts = {kOwnTee.item, kOwnShoes, kHeistPants.item, kHeistBoots.item,
                                                    kHeistJacket.item, kHeistArmour.item, kHeistGloves.item, kCardigan.item, kVest.item};
  step = NextDressStep(Whole(), lucia_after_shorts, no_top, kHerOwn, lucia);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == kOwnShoes);
  const std::vector<uint32_t> lucia_final = {kOwnTee.item, kHeistPants.item, kHeistBoots.item, kHeistJacket.item,
                                             kHeistArmour.item, kHeistGloves.item, kCardigan.item, kVest.item};
  step = NextDressStep(Whole(), lucia_final, no_top, kHerOwn, lucia);
  CHECK(step.kind == DressStep::Kind::Done);

  // A bra (`kPlaceBra`) DOES cover the chest, allowing her base tank top (`kPlaceTop`) to come off once worn,
  // while keeping it on if the bra is missing/given up.
  DressState with_bra;
  with_bra.keep_covered = unsigned{kPlaceLegs} | kPlaceTop | kPlaceBra;
  with_bra.given_up.insert(PieceKey(kBra.item, kBra.pack));
  CHECK(NextDressStep(Data(), {kTee.item, kJeans.item}, {kBra, kJeans}, {kTee.item}, with_bra).kind == DressStep::Kind::Done);
  with_bra.given_up.clear();
  step = NextDressStep(Data(), {kTee.item, kBra.item, kJeans.item}, {kBra, kJeans}, {kTee.item}, with_bra);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == kTee.item);

  // 4. Recorded man (`keep_covered = kPlaceLegs`): missing legs keeps base shorts on, while shirtless top still comes off.
  DressState man;
  man.keep_covered = kPlaceLegs;
  step = NextDressStep(Whole(), {kOwnTee.item, kOwnShorts, kHeels.item}, {kHeels}, {kOwnTee.item, kOwnShorts}, man);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == kOwnTee.item);
  step = NextDressStep(Whole(), {kOwnShorts, kHeels.item}, {kHeels}, {kOwnTee.item, kOwnShorts}, man);
  CHECK(step.kind == DressStep::Kind::Done);

  // 5. Custom C Actor (`undress_waits = false`): user-requested undress still strips even when `keep_covered` is set.
  DressState custom = lucia;
  custom.undress_waits = false;
  step = NextDressStep(Whole(), lucia_final, no_top, kHerOwn, custom);
  CHECK(step.kind == DressStep::Kind::Remove && step.item == kOwnTee.item);
}

// A piece the game took off when another went on is taken off the list too; the piece that went on stays.
void TestReplacedPiecesLeaveTheList() {
  CHECK(WithoutReplaced({kTee, kJeans, kWhiteHoodie}, {0x21, 0x51}, kWhiteHoodie) == (List{kWhiteHoodie}));
  CHECK(WithoutReplaced({kTee, kWhiteHoodie}, {0x11, 0x21}, kWhiteHoodie) == (List{kWhiteHoodie}));
  CHECK(WithoutReplaced({kTee, kWhiteHoodie}, {}, kWhiteHoodie) == (List{kTee, kWhiteHoodie}));
  CHECK(WithoutReplaced({kBeltA, kTee}, {0x91, 0x999}, kTee) == (List{kTee}));
}

// The store's camera looks at the part it shows, from in front of the actor (turned round it to its right by
// `side`), far enough for the part to fill most of the picture.
void TestTheStoresCamera() {
  struct Expect {
    DressView view;
    float aim, height, fov;
  };
  const Expect expected[] = {{DressView::Body, 0.95f, 2.1f, 40.0f}, {DressView::Head, 1.62f, 0.45f, 24.0f},
                             {DressView::Top, 1.3f, 0.9f, 32.0f},   {DressView::Legs, 0.55f, 1.1f, 32.0f},
                             {DressView::Feet, 0.12f, 0.45f, 24.0f}};
  const float feet[3] = {-1679.7f, 3.9f, 2092.4f};
  for (const Expect& e : expected) {
    for (const float heading : {0.0f, 1.0f, -2.5f, 3.1f}) {
      for (const float side : {0.0f, 0.25f, 1.0f}) {
        const DressCamera camera = DressCameraFor(feet, heading, e.view, side);
        CHECK(camera.fov == e.fov && camera.angles[2] == 0);
        const float yaw = camera.angles[0], pitch = camera.angles[1];
        CHECK(yaw > -kPi - 1e-4f && yaw <= kPi + 1e-4f);
        const float forward[3] = {-std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
        const float aim[3] = {feet[0], feet[1] + e.aim, feet[2]};
        float to[3];
        float length = 0;
        for (int i = 0; i < 3; ++i) {
          to[i] = aim[i] - camera.position[i];
          length += to[i] * to[i];
        }
        length = std::sqrt(length);
        // The forward vector from the camera hits the aim point.
        for (int i = 0; i < 3; ++i) CHECK(std::fabs(camera.position[i] + forward[i] * length - aim[i]) < 1e-3f);
        // Far enough: the part's height fits in the picture, a little to spare; never nearer than a metre.
        const float across = std::sqrt(to[0] * to[0] + to[2] * to[2]);
        CHECK(across >= 1.0f - 1e-4f);
        CHECK(2.0f * across * std::tan(e.fov * 0.5f * kPi / 180.0f) >= e.height * 1.1f);
        // Feet are looked at from a little above, the rest straight on.
        if (e.view == DressView::Feet) {
          CHECK(pitch < -0.1f && std::fabs(camera.position[1] - (feet[1] + 0.12f + 0.35f)) < 1e-4f);
        } else {
          CHECK(pitch == 0 && std::fabs(camera.position[1] - aim[1]) < 1e-4f);
        }
      }
    }
  }
  // Straight in front of an actor facing -z (heading 0): the camera is on -z of it and looks back along +z.
  const DressCamera ahead = DressCameraFor(feet, 0.0f, DressView::Body, 0.0f);
  CHECK(std::fabs(ahead.position[0] - feet[0]) < 1e-4f && ahead.position[2] < feet[2] - 2.5f);
  CHECK(std::fabs(std::fabs(ahead.angles[0]) - kPi) < 1e-4f);
  // Turned to its right: facing -z, its right is +x.
  const DressCamera right = DressCameraFor(feet, 0.0f, DressView::Body, 1.0f);
  CHECK(right.position[0] > feet[0] + 1.5f && right.position[2] < feet[2] - 1.5f);
  // a preview of the clothes on the left side, beside the dressing window over the picture's
  // right. `across` is where across the picture the actor stands: -0.4 is a fifth of the picture's width left of its
  // middle, the camera in the same place.
  for (const float heading : {0.0f, 1.0f, -2.5f}) {
    for (const float across : {-0.4f, 0.0f, 0.5f}) {
      const DressCamera centred = DressCameraFor(feet, heading, DressView::Top, 0.25f);
      const DressCamera moved = DressCameraFor(feet, heading, DressView::Top, 0.25f, across, 16.0f / 9.0f);
      for (int i = 0; i < 3; ++i) CHECK(std::fabs(moved.position[i] - centred.position[i]) < 1e-4f);
      const float yaw = moved.angles[0];
      const float forward[2] = {-std::sin(yaw), -std::cos(yaw)};
      const float rightward[2] = {std::cos(yaw), -std::sin(yaw)};
      const float to[2] = {feet[0] - moved.position[0], feet[2] - moved.position[2]};
      const float depth = to[0] * forward[0] + to[1] * forward[1];
      const float aside = to[0] * rightward[0] + to[1] * rightward[1];
      const float half_width = 16.0f / 9.0f * std::tan(moved.fov * 0.5f * kPi / 180.0f);
      CHECK(depth > 0 && std::fabs(aside / depth / half_width - across) < 1e-3f);
    }
  }
  // The full body is seen from further than the head.
  const DressCamera head = DressCameraFor(feet, 0.0f, DressView::Head);
  CHECK(head.position[2] > ahead.position[2]);
  CHECK(std::string(DressViewName(DressView::Body)) == "Full body");
  CHECK(std::string(DressViewName(DressView::Head)) == "Head");
  CHECK(std::string(DressViewName(DressView::Top)) == "Top" && std::string(DressViewName(DressView::Legs)) == "Legs");
  CHECK(std::string(DressViewName(DressView::Feet)) == "Feet");
}

Item ActorItem(int id, const char* name) {
  Item item;
  item.id = id;
  item.kind = ItemKind::Actor;
  item.name = name;
  return item;
}

Film Opened(const std::string& text) {
  Film film;
  std::string error;
  if (FilmFromText(text, &film, &error)) return film;
  return Film{};
}

const Item* Find(const Film& film, int id) {
  if (film.shots.empty()) return nullptr;
  for (const Item& item : film.shots[0].items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

std::string Replaced(std::string text, const std::string& from, const std::string& to) {
  const size_t at = text.find(from);
  if (at == std::string::npos) return text;
  return text.replace(at, from.size(), to);
}

// Clothes of a recording the wardrobe does not list are worn as the look of the model that has them; when none has, the
// actor keeps the look the game gave it.
void TestUnlistedClothesAreWornAsALook() {
  const DressPiece kTop = Piece(0xE1000001u), kBottom = Piece(0xE1000002u), kFeet = Piece(0xE1000003u);
  const DressPiece kHair = Piece(0xE1000004u);
  const List uniform = {kHair, kTop, kBottom, kFeet};
  CHECK(UnlistedClothes(Data(), uniform));
  CHECK(UnlistedClothes(Data(), {kTop, kBottom, kSlides}));
  // Clothes it lists, and hair it does not: they go on piece by piece.
  CHECK(!UnlistedClothes(Data(), {kHair, kTee, kShorts}));
  CHECK(!UnlistedClothes(Data(), {kTee, kShorts}));
  CHECK(!UnlistedClothes(Data(), {kHair, kBeltA, kRose}));
  CHECK(!UnlistedClothes(Data(), {}));
  CHECK(!UnlistedClothes(Data(), {kHair}));

  const std::vector<uint32_t> own = {0x21, 0x61, 0x500};
  const std::vector<uint32_t> in_uniform = {kTop.item, kBottom.item, kFeet.item, 0x501};
  CHECK(!InClothes(Data(), own, uniform));
  CHECK(!InClothes(Data(), {kHair.item, 0x21}, uniform));   // the hair alone says nothing
  CHECK(InClothes(Data(), in_uniform, uniform));

  // The second look tried has more of it than the first: that one is kept, and nothing more is tried.
  const std::vector<int> looks = {4, 26};
  OutfitSearch search;
  CHECK(NextOutfit(Data(), own, uniform, looks, 1, &search) == 4);
  CHECK(!search.over && search.own == 1 && search.look == 4);
  CHECK(NextOutfit(Data(), {kTop.item, kBottom.item}, uniform, looks, 4, &search) == 26);
  CHECK(NextOutfit(Data(), in_uniform, uniform, looks, 26, &search) == 26);
  CHECK(search.over && search.on == 3 && search.look == 0);
  CHECK(NextOutfit(Data(), own, uniform, looks, 7, &search) == 7);   // a look the person picks later stays

  // The first had more: back to it.
  search = {};
  CHECK(NextOutfit(Data(), own, uniform, looks, 1, &search) == 4);
  CHECK(NextOutfit(Data(), in_uniform, uniform, looks, 4, &search) == 26);
  CHECK(NextOutfit(Data(), own, uniform, looks, 26, &search) == 4);
  CHECK(search.over);

  // The whole list in the first: the second is not tried.
  search = {};
  CHECK(NextOutfit(Data(), own, uniform, looks, 1, &search) == 4);
  CHECK(NextOutfit(Data(), {kHair.item, kTop.item, kBottom.item, kFeet.item}, uniform, looks, 4, &search) == 4);
  CHECK(search.over);

  // The film has it in them already (a new ped, a film opened again), though not in all: nothing is tried.
  search = {};
  CHECK(NextOutfit(Data(), in_uniform, uniform, looks, 4, &search) == 4);
  CHECK(search.over && search.on == 3 && search.tried == 0);

  // None has it, or the model has none to try: the game's own look.
  search = {};
  CHECK(NextOutfit(Data(), own, uniform, looks, 4, &search) == 26);   // 4 is the one it is in
  CHECK(NextOutfit(Data(), {kHair.item}, uniform, looks, 26, &search) == 4);
  CHECK(search.over && search.on == 0);
  search = {};
  CHECK(NextOutfit(Data(), own, uniform, {}, 1, &search) == 1);
  CHECK(search.over);
  CHECK(UnlistedOutfits("player_story000_00") == looks);
  CHECK(UnlistedOutfits("player_story000_01").empty());

  // Recorded again in clothes the wardrobe lists: they go on over the model's first look, not over the uniform. A look
  // that is not of such clothes stays, and so does the uniform's under the same clothes or none.
  const char* kLucia = "player_story000_00";
  CHECK(OutfitUnder(Data(), kLucia, 4, uniform, {kHair, kTee, kShorts}) == 1);
  CHECK(OutfitUnder(Data(), kLucia, 7, uniform, {kTee, kShorts}) == 7);
  CHECK(OutfitUnder(Data(), kLucia, 4, uniform, {kTop, kBottom, kFeet}) == 4);
  CHECK(OutfitUnder(Data(), kLucia, 4, uniform, {}) == 4);
  CHECK(OutfitUnder(Data(), kLucia, 4, {}, {kTee, kShorts}) == 4);
  CHECK(OutfitUnder(Data(), "player_story000_01", 4, uniform, {kTee, kShorts}) == 4);
}

// A C Actor's list is kept in the film file, in order; a film without one is written as before, a camera's is not
// written, and what is not a piece is left out when it is read.
void TestTheListIsKeptInTheFilm() {
  Film film = GameFilm();
  CHECK(!film.shots.empty());
  if (film.shots.empty()) return;
  CHECK(FilmToText(film).find("\"dress\"") == std::string::npos);
  Item dressed = ActorItem(31, "C Actor 1");
  dressed.custom = true;
  dressed.kit = "a_m_y_aa_hiphop_casual_mixed_mid_00";
  dressed.outfit = 2;
  dressed.dress = {kWhiteHoodie, kBeltB, kShorts, Piece(0xFFFFFFFFu, 0x00000001u)};
  dressed.undress = {0x500, 0xFFFFFFFEu};
  Item plain = ActorItem(32, "Actor 2");
  film.shots[0].items.push_back(dressed);
  film.shots[0].items.push_back(plain);
  film.shots[0].items.front().dress = {kTee};   // the film's first item is no actor: not written
  film.shots[0].items.front().custom = true;
  const std::string text = FilmToText(film);
  CHECK(text.find("\"custom\": true") != std::string::npos);
  CHECK(text.find("\"undress\": [1280, 4294967294]") != std::string::npos);
  CHECK(text.find("[17, 1155669136]") != std::string::npos);
  CHECK(text.find("[33, ") == std::string::npos);
  const Film back = Opened(text);
  const Item* one = Find(back, 31);
  CHECK(one && one->custom && one->dress == dressed.dress && one->undress == dressed.undress);
  CHECK(one && one->outfit == 2 && one->kit == dressed.kit);
  const Item* two = Find(back, 32);
  CHECK(two && !two->custom && two->dress.empty() && two->undress.empty());
  CHECK(!back.shots.empty() && !back.shots[0].items.empty() && back.shots[0].items.front().dress.empty() &&
        !back.shots[0].items.front().custom);
  // Written again, the same text.
  CHECK(FilmToText(back) == text);

  // What is not a piece goes; of two pieces of one item the later stays, put on last; an item taken off twice is
  // once.
  std::string mended = Replaced(text, "\"undress\": [1280, 4294967294]",
                                "\"undress\": [1280, 0, -4, 1.5, 4294967296, 1280, 7]");
  mended = Replaced(mended, "[17, 1155669136]",
                    "[17, 1155669136],\n[\"a\", 1],\n[0, 5],\n[145, 2863311530],\n[18, 1.5],\n[19]");
  const Film fixed = Opened(mended);
  const Item* three = Find(fixed, 31);
  CHECK(three && three->undress == (std::vector<uint32_t>{0x500, 7}));
  // [145, AAAAAAAA] (the belt's style 1) is taken out again by its style 2, later in the list.
  CHECK(three && three->dress == (List{kWhiteHoodie, kBeltB, kShorts, Piece(0xFFFFFFFFu, 0x00000001u)}));
  // The hoodie's item again after the shorts, in another pack: that one is kept, after the shorts.
  mended = Replaced(text, "[97, 1155669136]", "[97, 1155669136],\n[17, 3149642683]");
  const Film moved = Opened(mended);
  const Item* four = Find(moved, 31);
  CHECK(four && four->dress == (List{kBeltB, kShorts, Piece(0x11, 0xBBBBBBBBu), Piece(0xFFFFFFFFu, 0x00000001u)}));
}

}  // namespace

int main() {
  TestAPieceTakesThePlaceOfWhatItCovers();
  TestTheListsEdits();
  TestTheNextStepToDressAPed();
  TestAPieceThatTookNothingComesOffAlone();
  TestStackingPiecesCoverNothing();
  TestAPieceSwappedGoesOnInItsPlace();
  TestTheLooksOwnPiecesMakeWay();
  TestWhatIsSeenGoesOnFirst();
  TestTheLeadsAsTheyWereRecorded();
  TestMorePiecesThanTheGameTakes();
  TestTheBakeIsNotLost();
  TestShoesTheBakeHides();
  TestABakeThatMakesNoRoom();
  TestABakeThatDidNotLand();
  TestAPedThatIsFullFromTheStart();
  TestAPedWhoseCountIsUnknown();
  TestAPedThatIsNotBuiltAgain();
  TestNobodyIsBareWhileTheyDress();
  TestAChangeByHandOnAFullPed();
  TestMadeForRoomOnce();
  TestTheStepAtTheLimit();
  TestAPieceNobodyLists();
  TestAnUnlistedPieceThatLoadsSlowly();
  TestUnlistedCoveringClothesAndKeepCovered();
  TestReplacedPiecesLeaveTheList();
  TestTheStoresCamera();
  TestUnlistedClothesAreWornAsALook();
  TestTheListIsKeptInTheFilm();
  return test::Finish("dress_tests");
}
