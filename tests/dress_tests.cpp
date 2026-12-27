// A C Actor's clothes (core/dress.h): a piece put on the film's list takes the place of what it covers, the host's
// next step to make a ped wear the list, the store's camera, and the list kept in a film file.

#include <cmath>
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
// wanted back; then the look's unwanted pieces off; then the list's pieces on, in order; then a bake.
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
  // A piece of the look to be taken off comes off before anything goes on; one not worn is no step.
  step = Next(look, outfit, {0x501});
  CHECK(step.kind == DressStep::Kind::Remove && step.item == 0x501);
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
  TestReplacedPiecesLeaveTheList();
  TestTheStoresCamera();
  TestUnlistedClothesAreWornAsALook();
  TestTheListIsKeptInTheFilm();
  return test::Finish("dress_tests");
}
