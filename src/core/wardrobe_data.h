#pragma once

// Everything a C Actor can wear in GTA VI (core/dress.h): the game's clothing and cosmetic catalog (6,311 pieces:
// tops, pants, shoes, hats, glasses, hair, make-up, tattoos...) and the NPC gear its people wear (about 10,000 pieces:
// police and tactical gear, uniforms, costumes...), as `data/wardrobe.txt` lists them. That file is made by
// tools/gen_wardrobe_data.py from Kerosene's wardrobe data (https://github.com/ACDevkit/Kerosene, MIT; its
// research/wardrobe/NOTES.md says how the game's MetaPed dresses a ped piece by piece). Nothing here knows the game.
//
// The file, one record a line, `|` between fields, `#` for a comment:
//   C|<category #>|<key>|<group 0 clothing, 1 hair & body>|<men's title>|<women's title>|<MetaPed parts>|<places>|<replaces>
//   T|<theme #>|<name>
//   M|<pin #>|<ped model name, or 0x + 16 hex for one without a known name>
//   G|<category #>|<sex m, f or u>|<build r, x or b>|<garment name>
//   P|<item hex>|<pack hex, empty for the default>|<variant>|<source c, s, k or n>|<as category #, empty for the
//     garment's>|<flags U, L, H, N>|<theme digits>|<alts hex,hex best first>|<with item:pack>
//   K|<item hex>|<pin #>[,<pin #>]
// A P line is a piece of the last G line above it. MetaPed parts are names of the game's MetaPed categories (their
// hashes are the joaat of the name, and each comes also as "alt" + name and "proxy" + name). Places are letters of
// T top, L legs, O outer, V vest, B bra, F feet, S socks, H head.

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/film.h"

namespace gta6d {

enum class Sex : uint8_t { Any, Man, Woman };
// The body a piece was made for: the regular one (every catalog piece, Jason's and Lucia's), an XXL body, a
// bodybuilder's.
enum class Build : uint8_t { Regular, Large, Bodybuilder };
// Where a piece comes from: the game's catalog (what its shops sell), a story outfit, the kit table (shop display
// pieces), the NPC kits (what the game's people wear).
enum class PieceSource : uint8_t { Catalog, Story, KitTable, NpcKit };

// The places on the body a piece takes (Kerosene's wardrobe.cpp kPlaces), as bits.
enum : uint16_t {
  kPlaceTop = 1,
  kPlaceLegs = 2,
  kPlaceOuter = 4,
  kPlaceVest = 8,
  kPlaceBra = 16,
  kPlaceFeet = 32,
  kPlaceSocks = 64,
  kPlaceHead = 128,
};

// A piece's flags.
enum : uint8_t {
  kPieceUntagged = 1,     // U: the catalog does not say whose it is: the game says per body whether it has a version
  kPieceBodyLayer = 2,    // L: it goes into a body layer (a base layer top or bottom): never taken off by a category
  kPieceHalf = 4,         // H: a shop display's left or right shoe
  kPieceNoName = 8,       // N: the game has no text for it; its name is made up (a category and a number)
};

struct WardrobeCategory {
  int index = 0;
  std::string key;                 // "Hoodies"
  int group = 0;                   // 0 clothing, 1 hair & body
  std::string men, women;          // its title on a man's and on a woman's list ("Footwear")
  std::vector<std::string> parts;  // the MetaPed categories it takes the place of ("hoodies", "sweatshirts")
  uint16_t places = 0;             // kPlace* bits it takes
  uint16_t replaces = 0;           // kPlace* bits it takes the place of (a bra takes Bra and replaces Bra and Top)
};

struct WardrobePiece {
  uint32_t item = 0;
  uint32_t pack = kDefaultPack;
  std::string variant;             // its colour or style ("Cornflower Blue", "style 2"); may be empty
  PieceSource source = PieceSource::Catalog;
  int as_category = -1;            // the category it replaces as, when not its garment's; -1: its garment's
  uint8_t flags = 0;
  uint8_t themes = 0;              // bit t: it is in theme t (WardrobeData::themes)
  std::vector<uint32_t> alts;      // other items that hold the same look, best first (an NPC piece whose own item
                                   // shows nothing is put on by one of them)
  uint32_t with_item = 0;          // a piece that goes on with it (an animal costume's head), with its pack
  uint32_t with_pack = 0;
  int garment = -1;                // its garment (WardrobeData::garments)
};

// A garment: one piece in all its colours or styles ("Baddie Zipped Hoodie" for women, in six colours).
struct WardrobeGarment {
  int category = 0;
  Sex sex = Sex::Any;
  Build build = Build::Regular;
  std::string name;
  std::vector<int> pieces;         // its pieces (WardrobeData::pieces), in the file's order
};

struct WardrobeData {
  std::vector<WardrobeCategory> categories;
  std::vector<std::string> themes;         // "Novelty Masks", "Tactical & Military Gear", ...
  std::vector<std::string> pin_models;     // ped models whose kits make NPC pieces known to the game
  std::vector<WardrobeGarment> garments;
  std::vector<WardrobePiece> pieces;
  // An NPC piece is known to the game only while a kit that defines it is in (Kerosene's NOTES.md "kit
  // registration"): by item, the pin models (indices of pin_models) whose look 0 brings such a kit, best first.
  std::unordered_map<uint32_t, std::vector<int>> pins;
  // By (item, pack): the piece's index.
  std::unordered_map<uint64_t, int> by_key;
};
using WardrobePtr = std::shared_ptr<const WardrobeData>;

inline uint64_t PieceKey(uint32_t item, uint32_t pack) { return (static_cast<uint64_t>(pack) << 32) | item; }

// Reads the file. False, with what is wrong and on which line, for a file that is not one; a line it does not know
// is skipped.
bool ParseWardrobe(std::string_view text, WardrobeData* out, std::string* error);

// The piece of that item and pack; with pack 0 the item's first piece. Null when the wardrobe has none.
const WardrobePiece* FindPiece(const WardrobeData& data, uint32_t item, uint32_t pack = 0);
const WardrobePiece* FindPiece(const WardrobeData& data, const DressPiece& piece);

// The category a piece is put on as (its own, or its garment's), or null.
const WardrobeCategory* CategoryOf(const WardrobeData& data, const WardrobePiece& piece);
// Its title for a man's or a woman's list.
const std::string& CategoryTitle(const WardrobeCategory& category, Sex sex);

// "Baddie Zipped Hoodie (Cornflower Blue)"; the garment's name alone for a piece with no variant.
std::string PieceName(const WardrobeData& data, const WardrobePiece& piece);
// The name of any item: a piece's, or "Item 1A2B3C4D" for one the wardrobe does not list.
std::string ItemName(const WardrobeData& data, uint32_t item, uint32_t pack = 0);

// The places a piece takes, and those it takes the place of (its category's).
uint16_t PlacesOf(const WardrobeData& data, const WardrobePiece& piece);
uint16_t ReplacesOf(const WardrobeData& data, const WardrobePiece& piece);
// Whether a category is worn many at once (tattoos, piercings & earrings, rings, bracelets, necklaces & chains): a
// piece of it takes the place of no other, on the film's list (core/dress.h WithPiece) or on the ped.
bool StacksInCategory(const WardrobeCategory& category);

// joaat, the game's hash of a name (lower case first).
uint32_t Joaat(std::string_view text);
// The MetaPed category hashes a piece takes the place of on the ped: its category's parts, each also as "alt" + part
// and "proxy" + part; hairstyles add hair and hairstrands, facial hair adds beard. Empty for a piece that takes no
// category's place (make-up, tattoos, NPC gear outside the catalog's categories), and for a piece of a category worn
// many at once: the wardrobe takes a piece's covered categories off before it goes on, and a second chain would take
// the first one off with them.
std::vector<uint32_t> CoveredCategories(const WardrobeData& data, const WardrobePiece& piece);
// Whether a MetaPed category is part of the person (body layers, head, eyes, teeth, skin...): never taken off.
bool IsBodyCategory(uint32_t category);
// Whether it is a covering piece of clothing (tops, legs, shoes, underwear...): taken off only a ped with a body
// under its clothes. Otherwise it is an accessory or hair.
bool IsCoveringCategory(uint32_t category);
bool IsHairCategory(uint32_t category);
// Whether a ped wearing these categories has a body under its clothes (both base layers, or both body layers).
bool HasBodyLayers(const std::vector<uint32_t>& categories);

// The garments a list shows: those of `category` (-1: all; -2: every garment of `theme`), for `sex` (a garment for
// Any is everyone's; Sex::Any shows all), with `kit_gear` the NPC pieces too, of `build` only (regular bodies unless
// asked), whose name or variants hold every word of `search` (case ignored). In the file's order.
struct GarmentFilter {
  int category = -1;
  int theme = -1;
  Sex sex = Sex::Any;
  Build build = Build::Regular;
  bool kit_gear = true;
  std::string search;
};
std::vector<int> FindGarments(const WardrobeData& data, const GarmentFilter& filter);

// The pin models for an item (names from pin_models), best first.
std::vector<std::string> PinModelsOf(const WardrobeData& data, uint32_t item);

}  // namespace gta6d
