#include "core/wardrobe_data.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <utility>

#include "core/model_key.h"   // Joaat: the game's 32-bit hash of a name (declared again in wardrobe_data.h)

namespace gta6d {
namespace {

char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

// The fields of a line between its bars: up to `most` (the last holds the rest of the line when there are more).
// How many.
size_t Fields(std::string_view line, std::string_view* fields, size_t most) {
  size_t count = 0;
  size_t from = 0;
  while (count + 1 < most) {
    const size_t bar = line.find('|', from);
    if (bar == std::string_view::npos) break;
    fields[count++] = line.substr(from, bar - from);
    from = bar + 1;
  }
  fields[count++] = line.substr(from);
  return count;
}

// 1 to 8 hexadecimal digits.
bool Hex(std::string_view text, uint32_t* value) {
  if (text.empty() || text.size() > 8) return false;
  uint32_t read = 0;
  for (const char raw : text) {
    const char c = Lower(raw);
    const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    if (digit < 0) return false;
    read = (read << 4) | static_cast<uint32_t>(digit);
  }
  *value = read;
  return true;
}

// A number from 0 up, in decimal digits.
bool Whole(std::string_view text, int* value) {
  if (text.empty() || text.size() > 9) return false;
  int read = 0;
  for (const char c : text) {
    if (c < '0' || c > '9') return false;
    read = read * 10 + (c - '0');
  }
  *value = read;
  return true;
}

bool PlaceBits(std::string_view letters, uint16_t* bits) {
  unsigned read = 0;
  for (const char c : letters) {
    switch (c) {
      case 'T': read |= kPlaceTop; break;
      case 'L': read |= kPlaceLegs; break;
      case 'O': read |= kPlaceOuter; break;
      case 'V': read |= kPlaceVest; break;
      case 'B': read |= kPlaceBra; break;
      case 'F': read |= kPlaceFeet; break;
      case 'S': read |= kPlaceSocks; break;
      case 'H': read |= kPlaceHead; break;
      default: return false;
    }
  }
  *bits = static_cast<uint16_t>(read);
  return true;
}

// Hex numbers between commas, none empty.
bool HexList(std::string_view text, std::vector<uint32_t>* out) {
  size_t from = 0;
  while (from <= text.size()) {
    size_t comma = text.find(',', from);
    if (comma == std::string_view::npos) comma = text.size();
    uint32_t value = 0;
    if (!Hex(text.substr(from, comma - from), &value)) return false;
    out->push_back(value);
    from = comma + 1;
  }
  return true;
}

bool Fail(std::string* error, int line, const char* what) {
  if (error) {
    char text[160];
    std::snprintf(text, sizeof(text), "Line %d of the wardrobe: %s", line, what);
    *error = text;
  }
  return false;
}

// The MetaPed categories of Kerosene's src/metaped.cpp, by name (their hashes are the joaat of the names; every one
// of its 218 was checked against its hash). Each name comes with its "alt" and "proxy" copies, as the game has them.
//
// The person: two body layers under the clothes (an ambient ped's base layers, a story model's body layers), the
// head, eyes, teeth, lashes, nails, hair strands, and a story model's own colouring and make-up (cs_mandy). Taking one
// off leaves a hole where that part of the body was (Kerosene, in game 2026-12-08).
constexpr const char* kBodyNames[] = {
    "basetops", "basebottoms", "bodyuppers", "bodylowers", "fullbody", "heads", "eyes", "teeth", "eyelashes",
    "eyecaps", "fingernails", "hairstrands", "skintone", "brows", "browscolor", "lashes", "lashescolor", "haircolor",
    "makeuplipstick", "makeupeyeshadow", "makeupeyeliner",
};
// Clothing that covers the body (underwear and swimwear too): taken off only a ped with a body under it.
constexpr const char* kCoveringNames[] = {
    "undies", "bras", "lingerie", "swimsuit", "shirts", "tshirts", "tanktops", "undershirts", "tops", "blouses",
    "sweaters", "sweatshirts", "hoodies", "jackets", "coats", "vests", "gilets", "dress", "costume", "cycling",
    "bodysuits", "jumpsuits", "coveralls", "overalls", "outfits", "uniforms", "suits", "workwear", "pants", "shorts",
    "skirts", "shoes", "boots", "socks", "gloves", "armortorso", "armorarm", "armorleg",
};
// Hair and beards: replaced by another hairstyle, never just taken off (a ped's own hair often has no key to put it
// back by, and the ped is left bald).
constexpr const char* kHairNames[] = {"hair", "beard"};

struct CategorySets {
  std::vector<uint32_t> body, covering, hair;
};

void AddNamed(std::vector<uint32_t>* out, std::string_view name) {
  out->push_back(Joaat(name));
  out->push_back(Joaat(std::string("alt") + std::string(name)));
  out->push_back(Joaat(std::string("proxy") + std::string(name)));
}

const CategorySets& Sets() {
  static const CategorySets sets = [] {
    CategorySets made;
    for (const char* name : kBodyNames) AddNamed(&made.body, name);
    for (const char* name : kCoveringNames) AddNamed(&made.covering, name);
    for (const char* name : kHairNames) AddNamed(&made.hair, name);
    for (std::vector<uint32_t>* list : {&made.body, &made.covering, &made.hair}) std::sort(list->begin(), list->end());
    return made;
  }();
  return sets;
}

bool In(const std::vector<uint32_t>& sorted, uint32_t category) {
  return std::binary_search(sorted.begin(), sorted.end(), category);
}

bool Has(const std::vector<uint32_t>& list, uint32_t value) {
  return std::find(list.begin(), list.end(), value) != list.end();
}

// Whether `text` holds `word` (already in lower case), case ignored.
bool Holds(std::string_view text, std::string_view word) {
  if (word.size() > text.size()) return false;
  for (size_t i = 0; i + word.size() <= text.size(); ++i) {
    size_t k = 0;
    while (k < word.size() && Lower(text[i + k]) == word[k]) ++k;
    if (k == word.size()) return true;
  }
  return false;
}

// The words of a search, in lower case: between spaces and commas ("hoodie, white").
std::vector<std::string> WordsOf(std::string_view search) {
  std::vector<std::string> words;
  std::string word;
  for (const char c : search) {
    if (c == ' ' || c == ',' || c == '\t') {
      if (!word.empty()) words.push_back(std::move(word));
      word.clear();
    } else {
      word.push_back(Lower(c));
    }
  }
  if (!word.empty()) words.push_back(std::move(word));
  return words;
}

}  // namespace

bool ParseWardrobe(std::string_view text, WardrobeData* out, std::string* error) {
  WardrobeData data;
  // About 28 bytes a line, two lines in three a piece (data/wardrobe.txt: 915 KB, 17,627 pieces).
  data.pieces.reserve(text.size() / 50 + 16);
  data.garments.reserve(text.size() / 150 + 16);
  data.by_key.reserve(text.size() / 25 + 16);
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
      static_cast<unsigned char>(text[2]) == 0xBF) {
    text.remove_prefix(3);
  }
  std::string_view f[10];
  int number = 0;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string_view::npos) end = text.size();
    std::string_view line = text.substr(at, end - at);
    at = end + 1;
    ++number;
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.size() < 2 || line[1] != '|') continue;   // a comment, a blank line, or no record
    const size_t count = Fields(line, f, 10);
    switch (line[0]) {
      case 'C': {
        WardrobeCategory category;
        if (count < 9 || !Whole(f[1], &category.index) || !Whole(f[3], &category.group) || category.group > 1) {
          return Fail(error, number, "a category that is not one");
        }
        if (category.index != static_cast<int>(data.categories.size())) {
          return Fail(error, number, "the categories are not numbered in order");
        }
        if (!PlaceBits(f[7], &category.places) || !PlaceBits(f[8], &category.replaces)) {
          return Fail(error, number, "a category's places are not letters of TLOVBFSH");
        }
        category.key = std::string(f[2]);
        category.men = std::string(f[4]);
        category.women = std::string(f[5]);
        size_t from = 0;
        while (from < f[6].size()) {
          size_t space = f[6].find(' ', from);
          if (space == std::string_view::npos) space = f[6].size();
          if (space > from) category.parts.emplace_back(f[6].substr(from, space - from));
          from = space + 1;
        }
        data.categories.push_back(std::move(category));
        break;
      }
      case 'T': {
        int index = 0;
        if (count < 3 || !Whole(f[1], &index) || f[2].empty()) return Fail(error, number, "a theme that is not one");
        if (index != static_cast<int>(data.themes.size())) {
          return Fail(error, number, "the themes are not numbered in order");
        }
        if (index >= 8) return Fail(error, number, "more than eight themes");
        data.themes.emplace_back(f[2]);
        break;
      }
      case 'M': {
        int index = 0;
        if (count < 3 || !Whole(f[1], &index) || f[2].empty()) {
          return Fail(error, number, "a pin model that is not one");
        }
        if (index != static_cast<int>(data.pin_models.size())) {
          return Fail(error, number, "the pin models are not numbered in order");
        }
        data.pin_models.emplace_back(f[2]);
        break;
      }
      case 'G': {
        WardrobeGarment garment;
        if (count < 5 || !Whole(f[1], &garment.category) || f[2].size() != 1 || f[3].size() != 1 || f[4].empty()) {
          return Fail(error, number, "a garment that is not one");
        }
        if (garment.category >= static_cast<int>(data.categories.size())) {
          return Fail(error, number, "a garment of a category that is not listed above it");
        }
        switch (f[2][0]) {
          case 'm': garment.sex = Sex::Man; break;
          case 'f': garment.sex = Sex::Woman; break;
          case 'u': garment.sex = Sex::Any; break;
          default: return Fail(error, number, "a garment's sex is not m, f or u");
        }
        switch (f[3][0]) {
          case 'r': garment.build = Build::Regular; break;
          case 'x': garment.build = Build::Large; break;
          case 'b': garment.build = Build::Bodybuilder; break;
          default: return Fail(error, number, "a garment's build is not r, x or b");
        }
        garment.name = std::string(f[4]);
        data.garments.push_back(std::move(garment));
        break;
      }
      case 'P': {
        if (data.garments.empty()) return Fail(error, number, "a piece before any garment");
        WardrobePiece piece;
        if (count < 10 || !Hex(f[1], &piece.item) || piece.item == 0 || f[4].size() != 1) {
          return Fail(error, number, "a piece that is not one");
        }
        if (!f[2].empty() && (!Hex(f[2], &piece.pack) || piece.pack == 0)) {
          return Fail(error, number, "a piece's pack is not a hex number");
        }
        piece.variant = std::string(f[3]);
        switch (f[4][0]) {
          case 'c': piece.source = PieceSource::Catalog; break;
          case 's': piece.source = PieceSource::Story; break;
          case 'k': piece.source = PieceSource::KitTable; break;
          case 'n': piece.source = PieceSource::NpcKit; break;
          default: return Fail(error, number, "a piece's source is not c, s, k or n");
        }
        if (!f[5].empty() &&
            (!Whole(f[5], &piece.as_category) || piece.as_category >= static_cast<int>(data.categories.size()))) {
          return Fail(error, number, "a piece's category is not a listed one");
        }
        // A flag this version does not know is passed over.
        unsigned flags = 0;
        for (const char c : f[6]) {
          if (c == 'U') flags |= kPieceUntagged;
          if (c == 'L') flags |= kPieceBodyLayer;
          if (c == 'H') flags |= kPieceHalf;
          if (c == 'N') flags |= kPieceNoName;
        }
        piece.flags = static_cast<uint8_t>(flags);
        for (const char c : f[7]) {
          const int theme = c - '0';
          if (theme < 0 || theme >= static_cast<int>(data.themes.size())) {
            return Fail(error, number, "a piece's theme is not a listed one");
          }
          piece.themes = static_cast<uint8_t>(piece.themes | (1u << theme));
        }
        if (!f[8].empty() && !HexList(f[8], &piece.alts)) {
          return Fail(error, number, "a piece's alts are not hex numbers");
        }
        const std::string_view with = f[9].substr(0, f[9].find('|'));   // fields after it: a later version's
        if (!with.empty()) {
          const size_t colon = with.find(':');
          if (colon == std::string_view::npos || !Hex(with.substr(0, colon), &piece.with_item) ||
              !Hex(with.substr(colon + 1), &piece.with_pack)) {
            return Fail(error, number, "a piece's partner is not item:pack");
          }
        }
        const int index = static_cast<int>(data.pieces.size());
        piece.garment = static_cast<int>(data.garments.size()) - 1;
        data.garments.back().pieces.push_back(index);
        data.by_key.emplace(PieceKey(piece.item, piece.pack), index);
        data.pieces.push_back(std::move(piece));
        break;
      }
      case 'K': {
        uint32_t item = 0;
        if (count < 3 || !Hex(f[1], &item)) return Fail(error, number, "an item's pins are not one");
        std::vector<int>& pins = data.pins[item];
        const std::string_view list = f[2];
        size_t from = 0;
        while (from <= list.size()) {
          size_t comma = list.find(',', from);
          if (comma == std::string_view::npos) comma = list.size();
          int pin = 0;
          if (!Whole(list.substr(from, comma - from), &pin) || pin >= static_cast<int>(data.pin_models.size())) {
            return Fail(error, number, "an item's pin is not a listed pin model");
          }
          pins.push_back(pin);
          from = comma + 1;
        }
        break;
      }
      default:
        break;   // a record this version does not know
    }
  }
  if (data.categories.empty()) {
    if (error) *error = "The wardrobe has no categories: it is not a wardrobe file";
    return false;
  }
  // FindPiece with pack 0 (any pack): the item's first piece. Pack 0 is never a piece's own (the default is
  // kDefaultPack), so the item's first piece is kept under it too.
  for (size_t i = 0; i < data.pieces.size(); ++i) {
    data.by_key.emplace(PieceKey(data.pieces[i].item, 0), static_cast<int>(i));
  }
  *out = std::move(data);
  if (error) error->clear();
  return true;
}

const WardrobePiece* FindPiece(const WardrobeData& data, uint32_t item, uint32_t pack) {
  const auto found = data.by_key.find(PieceKey(item, pack));
  if (found == data.by_key.end() || found->second < 0 || found->second >= static_cast<int>(data.pieces.size())) {
    return nullptr;
  }
  return &data.pieces[static_cast<size_t>(found->second)];
}

const WardrobePiece* FindPiece(const WardrobeData& data, const DressPiece& piece) {
  return FindPiece(data, piece.item, piece.pack);
}

const WardrobeCategory* CategoryOf(const WardrobeData& data, const WardrobePiece& piece) {
  int index = piece.as_category;
  if (index < 0 && piece.garment >= 0 && piece.garment < static_cast<int>(data.garments.size())) {
    index = data.garments[static_cast<size_t>(piece.garment)].category;
  }
  if (index < 0 || index >= static_cast<int>(data.categories.size())) return nullptr;
  return &data.categories[static_cast<size_t>(index)];
}

const std::string& CategoryTitle(const WardrobeCategory& category, Sex sex) {
  const std::string& title = sex == Sex::Woman ? category.women : category.men;
  return title.empty() ? category.key : title;
}

std::string PieceName(const WardrobeData& data, const WardrobePiece& piece) {
  std::string name;
  if (piece.garment >= 0 && piece.garment < static_cast<int>(data.garments.size())) {
    name = data.garments[static_cast<size_t>(piece.garment)].name;
  }
  if (piece.variant.empty()) return name;
  if (name.empty()) return piece.variant;
  return name + " (" + piece.variant + ")";
}

std::string ItemName(const WardrobeData& data, uint32_t item, uint32_t pack) {
  const WardrobePiece* piece = FindPiece(data, item, pack);
  if (!piece && pack != 0) piece = FindPiece(data, item, 0);
  if (piece) return PieceName(data, *piece);
  char text[24];
  std::snprintf(text, sizeof(text), "Item %08X", static_cast<unsigned>(item));
  return text;
}

uint16_t PlacesOf(const WardrobeData& data, const WardrobePiece& piece) {
  const WardrobeCategory* category = CategoryOf(data, piece);
  if (!category) return 0;
  return category->places;
}

uint16_t ReplacesOf(const WardrobeData& data, const WardrobePiece& piece) {
  const WardrobeCategory* category = CategoryOf(data, piece);
  if (!category) return 0;
  return category->replaces;
}

bool StacksInCategory(const WardrobeCategory& category) {
  static const char* const kStacking[] = {"Tattoos", "Piercings & Earrings", "Rings", "Bracelets",
                                          "Necklaces & Chains"};
  return std::any_of(std::begin(kStacking), std::end(kStacking), [&](const char* key) { return category.key == key; });
}

std::vector<uint32_t> CoveredCategories(const WardrobeData& data, const WardrobePiece& piece) {
  std::vector<uint32_t> out;
  const WardrobeCategory* category = CategoryOf(data, piece);
  // A piece worn beside others of its category takes none of their places (StacksInCategory).
  if (!category || StacksInCategory(*category)) return out;
  std::vector<std::string_view> names(category->parts.begin(), category->parts.end());
  // Kerosene's coveredBy: a hairstyle takes the place of the hair (and its strands), facial hair of the beard.
  if (category->key == "Hairstyles") {
    names.emplace_back("hair");
    names.emplace_back("hairstrands");
  } else if (category->key == "Facial Hair") {
    names.emplace_back("beard");
  }
  std::vector<uint32_t> hashes;
  for (const std::string_view name : names) {
    hashes.clear();
    AddNamed(&hashes, name);
    for (const uint32_t hash : hashes) {
      if (!Has(out, hash)) out.push_back(hash);
    }
  }
  return out;
}

bool IsBodyCategory(uint32_t category) { return In(Sets().body, category); }
bool IsCoveringCategory(uint32_t category) { return In(Sets().covering, category); }
bool IsHairCategory(uint32_t category) { return In(Sets().hair, category); }

bool HasBodyLayers(const std::vector<uint32_t>& categories) {
  // Kerosene's hasBody: both base layers (an ambient ped, Jason, Lucia), or both body layers (a story model).
  static const uint32_t kBaseTops = Joaat("basetops"), kBaseBottoms = Joaat("basebottoms");
  static const uint32_t kBodyUppers = Joaat("bodyuppers"), kBodyLowers = Joaat("bodylowers");
  return (Has(categories, kBaseTops) && Has(categories, kBaseBottoms)) ||
         (Has(categories, kBodyUppers) && Has(categories, kBodyLowers));
}

std::vector<int> FindGarments(const WardrobeData& data, const GarmentFilter& filter) {
  std::vector<int> out;
  if (filter.category == -2 && filter.theme < 0) return out;
  const std::vector<std::string> words = WordsOf(filter.search);
  const unsigned theme_bit = filter.theme >= 0 && filter.theme < 8 ? 1u << filter.theme : 0u;
  for (size_t g = 0; g < data.garments.size(); ++g) {
    const WardrobeGarment& garment = data.garments[g];
    if (garment.pieces.empty()) continue;
    if (filter.category >= 0 && garment.category != filter.category) continue;
    if (filter.sex != Sex::Any && garment.sex != Sex::Any && garment.sex != filter.sex) continue;
    if (garment.build != filter.build) continue;
    const WardrobePiece& first = data.pieces[static_cast<size_t>(garment.pieces.front())];
    if (!filter.kit_gear && first.source != PieceSource::Catalog) continue;
    if (filter.theme >= 0) {
      bool in = false;
      for (const int p : garment.pieces) in = in || (data.pieces[static_cast<size_t>(p)].themes & theme_bit) != 0;
      if (!in) continue;
    }
    bool all = true;
    for (const std::string& word : words) {
      bool found = Holds(garment.name, word);
      for (size_t i = 0; i < garment.pieces.size() && !found; ++i) {
        found = Holds(data.pieces[static_cast<size_t>(garment.pieces[i])].variant, word);
      }
      if (!found) {
        all = false;
        break;
      }
    }
    if (all) out.push_back(static_cast<int>(g));
  }
  return out;
}

std::vector<std::string> PinModelsOf(const WardrobeData& data, uint32_t item) {
  std::vector<std::string> out;
  const auto found = data.pins.find(item);
  if (found == data.pins.end()) return out;
  for (const int pin : found->second) {
    if (pin >= 0 && pin < static_cast<int>(data.pin_models.size())) {
      out.push_back(data.pin_models[static_cast<size_t>(pin)]);
    }
  }
  return out;
}

}  // namespace gta6d
