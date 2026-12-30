#include "core/dress.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/model_key.h"

namespace gta6d {
namespace {

constexpr float kPi = 3.14159265358979f;

bool HasItem(const std::vector<uint32_t>& items, uint32_t item) {
  return std::find(items.begin(), items.end(), item) != items.end();
}

bool Listed(const std::vector<DressPiece>& dress, const DressPiece& piece) {
  return std::find(dress.begin(), dress.end(), piece) != dress.end();
}

bool ListedItem(const std::vector<DressPiece>& dress, uint32_t item) {
  return std::any_of(dress.begin(), dress.end(), [&](const DressPiece& one) { return one.item == item; });
}

// The category a piece is put on as, when it has one that takes a place: a piece the wardrobe does not list has none,
// and nor has one in Other (NPC gear the kits file under no category): such a piece only replaces itself.
const WardrobeCategory* PlacedCategory(const WardrobeData& data, const DressPiece& piece) {
  const WardrobePiece* found = FindPiece(data, piece);
  if (!found) return nullptr;
  const WardrobeCategory* category = CategoryOf(data, *found);
  if (!category || category->key == "Other") return nullptr;
  return category;
}

// Whether the ped wears the piece: its item, or one of the items that hold the same look (an NPC piece may have gone
// on as one of them).
bool Wears(const WardrobeData& data, const std::vector<uint32_t>& worn, const DressPiece& piece) {
  if (HasItem(worn, piece.item)) return true;
  const WardrobePiece* found = FindPiece(data, piece);
  if (!found) return false;
  return std::any_of(found->alts.begin(), found->alts.end(), [&](uint32_t alt) { return HasItem(worn, alt); });
}

// Whether `item` is one a listed piece is worn as: its own item, or one of the items that hold its look.
bool HoldsListed(const WardrobeData& data, const std::vector<DressPiece>& dress, uint32_t item) {
  return std::any_of(dress.begin(), dress.end(), [&](const DressPiece& piece) {
    if (piece.item == item) return true;
    const WardrobePiece* found = FindPiece(data, piece);
    return found && HasItem(found->alts, item);
  });
}

bool Shares(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
  return std::any_of(a.begin(), a.end(), [&](uint32_t one) { return HasItem(b, one); });
}

// Whether `piece` takes the place of `old` on the ped as it goes on: another piece of its category (but for those
// worn many at once), or one that takes the place of one of the same MetaPed categories (the wardrobe takes those off
// before a piece goes on).
bool TakesPlaceOf(const WardrobeData& data, const DressPiece& piece, const DressPiece& old) {
  const WardrobePiece* found = FindPiece(data, piece);
  const WardrobePiece* old_found = FindPiece(data, old);
  if (!found || !old_found) return false;
  const WardrobeCategory* category = PlacedCategory(data, piece);
  if (category && category == PlacedCategory(data, old) && !StacksInCategory(*category)) return true;
  return Shares(CoveredCategories(data, *found), CoveredCategories(data, *old_found));
}

// The listed piece, not on yet and not given up, that takes the place of `old` as it goes on (another colour of a
// hoodie put on for the first); null when none does.
const DressPiece* ComingInstead(const WardrobeData& data, const std::vector<uint32_t>& worn,
                                const std::vector<DressPiece>& dress, const DressState& state, const DressPiece& old) {
  for (const DressPiece& piece : dress) {
    if (Wears(data, worn, piece) || state.given_up.count(PieceKey(piece.item, piece.pack)) != 0) continue;
    if (TakesPlaceOf(data, piece, old)) return &piece;
  }
  return nullptr;
}

// Whether a category is clothing that covers the body (tops, legs, shoes, underwear, outfits): it takes a place on
// the body other than the head, or one of its MetaPed parts is a covering one.
bool CoversTheBody(const WardrobeCategory& category) {
  if ((category.places & ~kPlaceHead) != 0) return true;
  return std::any_of(category.parts.begin(), category.parts.end(),
                     [](const std::string& part) { return IsCoveringCategory(Joaat(part)); });
}

// What a worn item covers, as far as it is known (DressState::covers).
unsigned Covered(const DressState& state, uint32_t item) {
  const auto known = state.covers.find(item);
  return known != state.covers.end() ? known->second : 0;
}

// What places on the body a piece of the list covers: its wardrobe category's when listed, else what the film recorded
// of it (DressState::covers).
unsigned PiecePlaces(const WardrobeData& data, const DressState& state, const DressPiece& piece) {
  const WardrobePiece* found = FindPiece(data, piece);
  return found ? PlacesOf(data, *found) : Covered(state, piece.item);
}

// The body regions that `undress` must not strip bare: chest (top or bra), legs, feet. Outer layers (jackets, vests,
// body armour) do not cover bare skin on the chest.
unsigned BareRegions(unsigned places) {
  unsigned regions = places & (kPlaceTop | kPlaceLegs | kPlaceFeet);
  if ((places & kPlaceBra) != 0) regions |= kPlaceTop;
  return regions;
}

// A piece of the ped's own look that a piece the film put on takes the place of, though the wardrobe left it on (it
// is in another of the game's MetaPed categories than those the film's piece covers: the look's jeans under
// basketball shorts, its hoodie over a T-shirt): Kerosene's places, as WithPiece keeps them on the list. 0 when none.
// Only a listed piece on the ped since the look went on whole counts: when it leaves the list, the look goes on whole
// again and brings back what it took off. Never an item a listed piece is worn as, one the person takes off anyway
// (undress), a body layer, hair or make-up, or gear that takes no place; a covering piece only off a ped with a body
// under its clothes (taken off alone, it would leave a hole).
uint32_t DisplacedOwnPiece(const WardrobeData& data, const std::vector<uint32_t>& worn,
                           const std::vector<DressPiece>& dress, const std::vector<uint32_t>& undress,
                           const DressState& state) {
  unsigned replaced = 0;
  unsigned covered = 0;   // by pieces the wardrobe does not list
  for (const DressPiece& piece : dress) {
    const WardrobeCategory* category = PlacedCategory(data, piece);
    if (category && Listed(state.applied, piece) && Wears(data, worn, piece)) replaced |= category->replaces;
    if (!FindPiece(data, piece) && Listed(state.applied, piece) && HasItem(worn, piece.item) &&
        state.refused.count(PieceKey(piece.item, piece.pack)) == 0) {
      covered |= Covered(state, piece.item);
    }
  }
  if (replaced == 0 && covered == 0) return 0;
  for (const uint32_t item : worn) {
    if (HasItem(undress, item) || HoldsListed(data, dress, item)) continue;
    const WardrobePiece* own = FindPiece(data, item);
    if (state.body && (Covered(state, item) & covered) != 0 && !(own && (own->flags & kPieceBodyLayer) != 0)) return item;
    if (!own || (own->flags & kPieceBodyLayer) != 0) continue;
    const WardrobeCategory* category = CategoryOf(data, *own);
    if (!category || category->group != 0 || (category->places & replaced) == 0) continue;
    if (!state.body && CoversTheBody(*category)) continue;
    return item;
  }
  return 0;
}

// The groups a ped is dressed in (InDressOrder). What is over the last of the shoes waits until the look's own clothes are off.
enum Rank : int {
  kClothes, kShoes, kHair, kHeadwear, kGlasses, kArmour, kMask, kGear, kUnlisted, kMakeup, kJewellery, kTattoos
};
Rank RankOf(const WardrobeData& data, const DressPiece& piece, const DressState* state = nullptr) {
  const WardrobePiece* found = FindPiece(data, piece);
  const WardrobeCategory* category = found ? CategoryOf(data, *found) : nullptr;
  if (!category) {
    if (state) {
      const unsigned places = Covered(*state, piece.item);
      if ((places & (kPlaceTop | kPlaceLegs | kPlaceOuter | kPlaceVest | kPlaceBra)) != 0) return kClothes;
      if ((places & (kPlaceFeet | kPlaceSocks)) != 0) return kShoes;
      if ((places & kPlaceHead) != 0) return kHeadwear;
    }
    return kUnlisted;
  }
  if ((category->places & (kPlaceTop | kPlaceLegs | kPlaceOuter | kPlaceVest | kPlaceBra)) != 0) return kClothes;
  if ((category->places & (kPlaceFeet | kPlaceSocks)) != 0) return kShoes;
  if ((category->places & kPlaceHead) != 0) return kHeadwear;
  // Gear the game's kits file under no category may be clothing (the underwear of a story): it keeps its place among it.
  if (category->group == 0 && category->key == "Other") return kClothes;
  static constexpr struct {
    const char* key;
    Rank rank;
  } kRanks[] = {{"Hairstyles", kHair}, {"Hair Color", kHair}, {"Facial Hair", kHair}, {"Facial Hair & Brow Color", kHair},
                {"Eyebrows", kHair}, {"Glasses", kGlasses}, {"Body Armor", kArmour}, {"Masks", kMask},
                {"Watches", kJewellery}, {"Tattoos", kTattoos}};
  for (const auto& one : kRanks) {
    if (category->key == one.key) return one.rank;
  }
  if (StacksInCategory(*category)) return kJewellery;
  return category->group == 0 ? kGear : kMakeup;   // gloves, bags, headphones; make-up, nails, a chest's hair
}

std::vector<DressPiece> OrderPieces(const WardrobeData& data, const std::vector<DressPiece>& dress,
                                    const DressState* state) {
  std::vector<std::pair<Rank, DressPiece>> ranked;
  ranked.reserve(dress.size());
  for (const DressPiece& piece : dress) ranked.emplace_back(RankOf(data, piece, state), piece);
  std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  std::vector<DressPiece> out;
  out.reserve(ranked.size());
  for (const auto& one : ranked) out.push_back(one.second);
  return out;
}

// Whether a piece of the ped's own look keeps its place for now: no piece of the list (listed or unlisted with known
// coverage) covers that part of the body yet while one is listed for it (it would not go on, or has yet to), or that
// part must stay covered (DressState::keep_covered) and nothing covering it is on.
bool PlaceWaits(const WardrobeData& data, const std::vector<uint32_t>& worn, const std::vector<DressPiece>& dress, const DressState& state,
                uint32_t item) {
  const WardrobePiece* own = FindPiece(data, item);
  const unsigned places = BareRegions(own ? PlacesOf(data, *own) : Covered(state, item));
  if (places == 0) return false;
  unsigned on = 0, missing = 0;
  for (const DressPiece& piece : dress) {
    const unsigned covered = BareRegions(PiecePlaces(data, state, piece)) & places;
    if (covered != 0) (Wears(data, worn, piece) ? on : missing) |= covered;
  }
  return ((missing | (places & BareRegions(state.keep_covered))) & ~on) != 0;
}

// The shoes of the list that are on and not drawn, and were not put on once more yet; null for none.
const DressPiece* ShoesNotDrawn(const WardrobeData& data, const std::vector<uint32_t>& worn, const std::vector<DressPiece>& dress,
                                const DressState& state) {
  if (!state.shoes_again || state.not_drawn.empty()) return nullptr;
  const std::vector<uint32_t> hidden(state.not_drawn.begin(), state.not_drawn.end());
  for (const DressPiece& piece : dress) {
    const WardrobePiece* found = FindPiece(data, piece);
    if (!found || (PlacesOf(data, *found) & kPlaceFeet) == 0 || state.on_again.count(PieceKey(piece.item, piece.pack)) != 0) continue;
    if (Wears(data, worn, piece) && Wears(data, hidden, piece)) return &piece;
  }
  return nullptr;
}

// The step that takes a piece off again, by the item it is worn as.
DressStep TakenOff(const WardrobeData& data, const std::vector<uint32_t>& worn, const DressPiece& piece) {
  DressStep step;
  step.kind = DressStep::Kind::TakeOff;
  step.piece = piece;
  step.item = piece.item;
  if (const WardrobePiece* found = FindPiece(data, piece); found && !HasItem(worn, piece.item)) {
    for (const uint32_t alt : found->alts) {
      if (!HasItem(worn, alt)) continue;
      step.item = alt;
      break;
    }
  }
  return step;
}

constexpr int kMostBakesLost = 2;   // one that did not land is made once more

size_t CountWorn(const WardrobeData& data, const std::vector<uint32_t>& worn, const std::vector<DressPiece>& dress) {
  return static_cast<size_t>(std::count_if(dress.begin(), dress.end(), [&](const DressPiece& piece) { return Wears(data, worn, piece); }));
}

float Wrapped(float angle) {
  while (angle > kPi) angle -= 2.0f * kPi;
  while (angle <= -kPi) angle += 2.0f * kPi;
  return angle;
}

// What each framing shows: the height on the body it looks at, how much of the body fills the picture, the lens.
struct Framing {
  float aim;      // metres over the feet
  float height;   // metres of the body in view
  float fov;      // degrees, vertical
};
Framing FramingOf(DressView view) {
  switch (view) {
    case DressView::Head: return {1.62f, 0.45f, 24.0f};
    case DressView::Top: return {1.3f, 0.9f, 32.0f};
    case DressView::Legs: return {0.55f, 1.1f, 32.0f};
    case DressView::Feet: return {0.12f, 0.45f, 24.0f};
    case DressView::Body: break;
  }
  return {0.95f, 2.1f, 40.0f};
}

}  // namespace

// StacksInCategory (dress.h) is in wardrobe_data.cpp, where CoveredCategories asks it too.

std::vector<DressPiece> WithPiece(const WardrobeData& data, const std::vector<DressPiece>& dress, const DressPiece& piece,
                                  std::vector<uint32_t>* undress) {
  if (undress) *undress = WithoutUndressed(*undress, piece.item);
  if (Listed(dress, piece)) return dress;
  const WardrobeCategory* category = PlacedCategory(data, piece);
  const WardrobePiece* found = FindPiece(data, piece);
  uint16_t replaces = 0;
  if (found && category) replaces = ReplacesOf(data, *found);
  const bool stacks = category && StacksInCategory(*category);
  std::vector<DressPiece> out;
  out.reserve(dress.size() + 1);
  for (const DressPiece& old : dress) {
    // The game wears an item once: another colour of it takes its place.
    if (old.item == piece.item) continue;
    if (category) {
      const WardrobeCategory* old_category = PlacedCategory(data, old);
      if (old_category) {
        if (old_category == category && !stacks) continue;
        const WardrobePiece* old_found = FindPiece(data, old);
        if (old_found && (replaces & PlacesOf(data, *old_found)) != 0) continue;
      }
    }
    out.push_back(old);
  }
  out.push_back(piece);
  return out;
}

std::vector<DressPiece> WithoutPiece(const std::vector<DressPiece>& dress, const DressPiece& piece) {
  std::vector<DressPiece> out;
  out.reserve(dress.size());
  for (const DressPiece& one : dress) {
    if (one != piece) out.push_back(one);
  }
  return out;
}

std::vector<uint32_t> WithUndressed(const std::vector<uint32_t>& undress, uint32_t item) {
  std::vector<uint32_t> out = undress;
  if (item != 0 && !HasItem(out, item)) out.push_back(item);
  return out;
}

std::vector<uint32_t> WithoutUndressed(const std::vector<uint32_t>& undress, uint32_t item) {
  std::vector<uint32_t> out;
  out.reserve(undress.size());
  for (const uint32_t one : undress) {
    if (one != item) out.push_back(one);
  }
  return out;
}

std::vector<DressPiece> InDressOrder(const WardrobeData& data, const std::vector<DressPiece>& dress) {
  return OrderPieces(data, dress, nullptr);
}

DressStep NextDressStep(const WardrobeData& data, const std::vector<uint32_t>& worn, const std::vector<DressPiece>& dress,
                        const std::vector<uint32_t>& undress, const DressState& state) {
  DressStep step;
  // The game takes neither a look nor a piece nor a bake onto a ped that wears all it can: another ped does, once.
  const bool full = state.assets >= kMostAssets;
  const auto unless_full = [&](DressStep::Kind kind) {
    step.kind = !full ? kind : state.made_again ? DressStep::Kind::Done : DressStep::Kind::Anew;
    step.full = full;
    return step;
  };
  const auto look_again = [&] { return unless_full(DressStep::Kind::Redress); };
  if (state.look_again) return look_again();
  // A piece put on over the look took the place of one of the look's own: taken off alone, it would leave a hole
  // there. So a piece no longer wanted (and still on) and a piece of the look wanted back are both put right by the
  // whole look. A piece no longer listed that is not on any more needs nothing (the game took it off for another).
  // Nor does one that a listed piece not on yet takes the place of (another colour of the hoodie): that piece goes on
  // and the wardrobe takes the old one off with it, rather than the whole look and every piece again. Should the old
  // one stay on after all, it is a piece no longer wanted with nothing to take its place: the look.
  // And one that took nothing off as it went on leaves nothing missing: it comes off by itself.
  const DressPiece* instead = nullptr;
  const DressPiece* off = nullptr;
  for (const DressPiece& applied : state.applied) {
    // The game wears an item once: listed in another style, what is on is that one. One that took a listed piece's place
    // though the wardrobe does not know it is wanted no more, listed or not.
    const bool refused = state.refused.count(PieceKey(applied.item, applied.pack)) != 0;
    if ((ListedItem(dress, applied.item) && !refused) || !Wears(data, worn, applied)) continue;
    const DressPiece* coming = ComingInstead(data, worn, dress, state, applied);
    if (!coming && state.alone.count(PieceKey(applied.item, applied.pack)) != 0) {
      if (!off) off = &applied;
      continue;
    }
    if (!coming) return look_again();
    if (!instead) instead = coming;
  }
  for (const uint32_t removed : state.removed) {
    if (!HasItem(undress, removed)) return look_again();
  }
  if (off) return TakenOff(data, worn, *off);
  // What goes on next: what takes the place of a piece no longer wanted, then the list in its order.
  const std::vector<DressPiece> order = OrderPieces(data, dress, &state);
  const auto to_go_on = [&](const DressPiece& piece) {
    const uint64_t key = PieceKey(piece.item, piece.pack);
    return !Wears(data, worn, piece) && state.given_up.count(key) == 0 && state.refused.count(key) == 0;
  };
  const DressPiece* next = instead;
  for (size_t i = 0; !next && i < order.size(); ++i) {
    if (to_go_on(order[i])) next = &order[i];
  }
  // One that is not built again and wears the first of the list, as many as the game takes, would be the same made anew. Then,
  // and on one made anew already, nothing more goes on; what is to come off still does.
  const auto takes = order.begin() + static_cast<std::ptrdiff_t>(std::min(order.size(), static_cast<size_t>(kMostAssets - 1)));
  const auto is_on = [&](const DressPiece& piece) { return Wears(data, worn, piece); };
  const bool the_same = state.no_bake && std::all_of(order.begin(), takes, is_on);
  const bool goes_on = next && !(full && (state.made_again || the_same));
  const bool bakes = !state.no_bake && state.bakes_lost < kMostBakesLost;
  const auto wear = [&](const DressPiece& piece) {
    // The last piece the game takes would leave no room for the bake after it: the bake comes first, and all that is on
    // counts as one. One that did not land is made again before anything else goes on.
    const bool bake = (state.assets >= kMostAssets - 1 || state.bakes_lost > 0) && bakes && !state.bakes_in_vain;
    if (!full && !bake) step.piece = piece;
    return unless_full(bake ? DressStep::Kind::Bake : DressStep::Kind::Wear);
  };
  if (goes_on && (next == instead || RankOf(data, *next, &state) <= kShoes)) return wear(*next);
  // A piece of the look to be taken off, unless the list wears the same item (the list wins: a piece put on later).
  for (const uint32_t item : undress) {
    if (HasItem(worn, item) && !ListedItem(dress, item) && !(state.undress_waits && PlaceWaits(data, worn, dress, state, item))) {
      step.kind = DressStep::Kind::Remove;
      step.item = item;
      return step;
    }
  }
  if (goes_on) return wear(*next);
  // Every piece is on: a piece of the look one of them takes the place of comes off after it, so the actor is never
  // bare there.
  if (const uint32_t displaced = DisplacedOwnPiece(data, worn, dress, undress, state)) {
    step.kind = DressStep::Kind::Remove;
    step.item = displaced;
    return step;
  }
  // One that did not land twice is due all the same on a ped that is full: the next one may take it.
  if (state.covering_since_bake && (bakes || (full && !state.no_bake))) return unless_full(DressStep::Kind::Bake);
  // Last of all, as each bake may hide them. On their own they are not built together with anything.
  if (const DressPiece* shoes = full || next ? nullptr : ShoesNotDrawn(data, worn, dress, state)) {
    step.kind = DressStep::Kind::Wear;
    step.piece = *shoes;
    step.again = true;
    return step;
  }
  step.full = next != nullptr;
  return step;
}

std::string TooManyPieces(int assets) {
  return "Too many pieces are on: the game counts " + std::to_string(assets) + " and takes no more.";
}

void BakeEnded(DressState* state, bool landed, int before, int now) {
  if (!landed) {
    ++state->bakes_lost;
    return;
  }
  state->covering_since_bake = false;
  state->bakes_lost = 0;
  state->on_again.clear();
  state->again_in_vain.clear();
  if (before > 0 && now >= before) state->bakes_in_vain = true;
}

bool AgainInVain(DressState* state, uint64_t key) {
  if (++state->again_in_vain[key] >= kMostAgainInVain) return false;
  state->on_again.erase(key);
  return true;
}

void AgainLater(DressState* state) {
  for (const auto& [key, times] : state->again_in_vain) state->on_again.erase(key);
  state->again_in_vain.clear();
}

bool MadeForRoom::Was(const Item& actor, uint64_t film) {
  const auto made = made_.find(actor.id);
  if (made == made_.end()) return false;
  if (made->second.Are(actor, film)) return true;
  made_.erase(made);
  return false;
}

void MadeForRoom::Now(const Item& actor, uint64_t film) { made_[actor.id] = {film, actor.outfit, actor.dress, actor.undress}; }

bool MadeForRoom::ForALook(const Item& actor, uint64_t film, int assets) {
  if (Was(actor, film) || assets < kMostAssets) return false;
  Now(actor, film);
  return true;
}

void TookOwnPiece(const WardrobeData& data, DressState* state) {
  for (const DressPiece& piece : state->applied) {
    const WardrobeCategory* category = PlacedCategory(data, piece);
    const bool takes = category ? category->replaces != 0 : !FindPiece(data, piece) && Covered(*state, piece.item) != 0;
    if (takes) state->alone.erase(PieceKey(piece.item, piece.pack));
  }
}

std::vector<DressPiece> WithoutReplaced(const std::vector<DressPiece>& dress, const std::vector<uint32_t>& replaced_items,
                                        const DressPiece& kept) {
  std::vector<DressPiece> out;
  out.reserve(dress.size());
  for (const DressPiece& one : dress) {
    if (one == kept || !HasItem(replaced_items, one.item)) out.push_back(one);
  }
  return out;
}

bool UnlistedClothes(const WardrobeData& data, const std::vector<DressPiece>& dress) {
  size_t unlisted = 0;
  for (const DressPiece& piece : dress) {
    const WardrobePiece* found = FindPiece(data, piece);
    if (!found) ++unlisted;
    else if ((PlacesOf(data, *found) & ~(kPlaceHead | kPlaceFeet | kPlaceSocks)) != 0) return false;
  }
  return unlisted >= 2 && unlisted * 2 > dress.size();
}

bool InClothes(const WardrobeData& data, const std::vector<uint32_t>& worn, const std::vector<DressPiece>& dress) {
  const size_t on = CountWorn(data, worn, dress);
  return on >= 2 && on * 2 >= dress.size();
}

bool AskedAsItWasWorn(const WardrobeData& data, const std::vector<uint32_t>& worn, const std::vector<DressPiece>& dress) {
  return !UnlistedClothes(data, dress) || InClothes(data, worn, dress);
}

std::vector<int> UnlistedOutfits(std::string_view kit) {
  // Lucia's looks 3 and 25 are the uniform the first mission has her in (seen in build 1.0.2.1).
  static const uint64_t kLucia = ModelKey("player_story000_00");
  if (ModelKey(kit) == kLucia) return {4, 26};
  return {};
}

int NextOutfit(const WardrobeData& data, const std::vector<uint32_t>& worn, const std::vector<DressPiece>& dress,
               const std::vector<int>& outfits, int now, OutfitSearch* search) {
  if (search->over) return now;
  const bool first = search->own == 0;
  if (first) search->own = search->best = now;
  const size_t on = CountWorn(data, worn, dress);
  if (on > search->on && InClothes(data, worn, dress)) {
    search->best = now;
    search->on = on;
  }
  while (!(first && search->on > 0) && search->on < dress.size() && search->tried < outfits.size()) {
    const int next = outfits[search->tried++];
    if (next != search->own) return search->look = next;
  }
  search->over = true;
  search->look = 0;
  return search->best;
}

int OutfitUnder(const WardrobeData& data, std::string_view kit, int outfit, const std::vector<DressPiece>& before,
                const std::vector<DressPiece>& dress) {
  if (dress.empty() || !UnlistedClothes(data, before) || UnlistedClothes(data, dress)) return outfit;
  const std::vector<int> outfits = UnlistedOutfits(kit);
  return std::find(outfits.begin(), outfits.end(), outfit) != outfits.end() ? 1 : outfit;
}

DressCamera DressCameraFor(const float feet[3], float heading, DressView view, float side, float across, float aspect) {
  const Framing framing = FramingOf(view);
  const float half_fov = framing.fov * 0.5f * kPi / 180.0f;
  const float distance = std::max(1.0f, framing.height * 0.5f / std::tan(half_fov) * 1.15f);
  // The feet are looked at from a little above, so the shoes are seen from their tops; the rest straight on.
  const float up = view == DressView::Feet ? 0.35f : 0.0f;
  // In front of the actor (it faces (-sin h, 0, -cos h)), turned round it towards its right by up to 45 degrees
  // (a side below 0 towards its left).
  const float around = heading - std::clamp(side, -1.0f, 1.0f) * kPi * 0.25f;
  DressCamera camera;
  camera.position[0] = feet[0] - std::sin(around) * distance;
  camera.position[1] = feet[1] + framing.aim + up;
  camera.position[2] = feet[2] - std::cos(around) * distance;
  // Turned away from the actor by the angle that puts it `across` the picture: yaw grows to the camera's left (it looks
  // along (-sin yaw, -cos yaw), its right is (cos yaw, -sin yaw)), so a turn to the left shows the actor to the right.
  const float off = std::atan(std::clamp(across, -1.0f, 1.0f) * std::max(0.1f, aspect) * std::tan(half_fov));
  camera.angles[0] = Wrapped(around + kPi + off);
  camera.angles[1] = up > 0 ? -std::atan2(up, distance) : 0.0f;
  camera.angles[2] = 0;
  camera.fov = framing.fov;
  return camera;
}

const char* DressViewName(DressView view) {
  switch (view) {
    case DressView::Body: return "Full body";
    case DressView::Head: return "Head";
    case DressView::Top: return "Top";
    case DressView::Legs: return "Legs";
    case DressView::Feet: return "Feet";
  }
  return "Full body";
}

}  // namespace gta6d
