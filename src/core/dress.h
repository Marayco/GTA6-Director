#pragma once

// A C Actor's clothes (Item::custom, Item::dress, Item::undress): the film holds what it wears, and the host puts
// that on its ped
// whenever the ped is made, over its person (its model's look Item::outfit). This is the film's side: a piece put on
// or taken off the list, what the host does next to make the ped wear the list, and where the store's camera stands
// to show a part of it. Nothing here knows the game.

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "core/film.h"
#include "core/wardrobe_data.h"

namespace gta6d {

// The list with `piece` put on: the pieces of the list it takes the place of come off it (a piece of the same
// category, or one whose places it replaces: a dress takes the top and the pants off; a bra a top; for the categories
// that are worn many at once (tattoos, piercings, rings, bracelets, necklaces) only the same piece). Put on last. The
// same piece again changes nothing. An item of `undress` it is comes off that list (returned in `undress`).
std::vector<DressPiece> WithPiece(const WardrobeData& data, const std::vector<DressPiece>& dress, const DressPiece& piece,
                                  std::vector<uint32_t>* undress);
// The list without that piece (by item and pack).
std::vector<DressPiece> WithoutPiece(const std::vector<DressPiece>& dress, const DressPiece& piece);
// A piece of the person's own look (the item worn now that is not on the list) taken off: added to `undress`.
std::vector<uint32_t> WithUndressed(const std::vector<uint32_t>& undress, uint32_t item);
// Put back on.
std::vector<uint32_t> WithoutUndressed(const std::vector<uint32_t>& undress, uint32_t item);
// Whether a category is worn many at once (tattoos, piercings & earrings, rings, bracelets, necklaces & chains).
bool StacksInCategory(const WardrobeCategory& category);

// What the host does next to make a ped that wears `worn` (the items on it now, as read from the game) wear the
// film's `dress` over its look, without `undress`, having put on `applied` since its look was last put on whole.
//   Redress: a piece put on before is no longer wanted and no listed piece takes its place, or one taken off is
//            wanted again: the look goes on whole again (it takes every piece off), and the list after it.
//   TakeOff: the same, where that piece took nothing off as it went on (a hat on a bare head): it alone comes off.
//   Remove:  an item of `undress` is still worn: it comes off. Or, once every piece is on, a piece of the look that
//            one of them takes the place of though the game left it on (the look's jeans under shorts; a covering
//            one only off a ped with a body).
//   Wear:    a listed piece that takes the place of one no longer wanted (another colour of it), or the first piece
//            of the list not worn, and not given up.
//   Bake:    every piece is on and one or more covering pieces went on since the last bake: the look is built again
//            as a whole, so the body under the clothes is hidden as the game hides it (Kerosene's wearlook bake).
//   Done:    nothing to do.
struct DressStep {
  enum class Kind : uint8_t { Done, Redress, TakeOff, Remove, Wear, Bake } kind = Kind::Done;
  DressPiece piece;     // Wear, TakeOff: which
  uint32_t item = 0;    // Remove: which; TakeOff: the item it is worn as
};
struct DressState {
  std::vector<DressPiece> applied;          // put on since the look was put on whole, in order
  std::vector<uint32_t> removed;            // taken off since then (undress)
  std::unordered_set<uint64_t> alone;       // of `applied` (PieceKey): nothing came off for it, so it can come off alone
  std::unordered_set<uint64_t> given_up;    // pieces (PieceKey) the game would not put on this ped; tried no more
  bool covering_since_bake = false;         // a covering piece went on since the last bake (or the look)
  bool body = false;                        // the ped has a body under its clothes: a covering piece of its own look
                                            // may come off (without one, it would leave a hole)
};
DressStep NextDressStep(const WardrobeData& data, const std::vector<uint32_t>& worn, const std::vector<DressPiece>& dress,
                        const std::vector<uint32_t>& undress, const DressState& state);
// The game's look lost `item`, a piece of its own, to a piece of the list (Remove above): those that may have taken its
// place no longer come off alone, as it would be missing then.
void TookOwnPiece(const WardrobeData& data, DressState* state);
// A piece the game took off when another went on (they share a MetaPed category the film's list could not know):
// it is taken off the film's list too, so the ped is never asked to wear both.
std::vector<DressPiece> WithoutReplaced(const std::vector<DressPiece>& dress, const std::vector<uint32_t>& replaced_items,
                                        const DressPiece& kept);

// A recording's list of clothes the wardrobe does not list (a mission's own): none of its pieces can be asked for by
// itself, so the actor wears them as the look of its model that has them, or keeps the look under them whole.
// Whether it is one: most of it is not listed, more than one piece (that may be the hair), and nothing that is covers
// the body but the feet.
bool UnlistedClothes(const WardrobeData& data, const std::vector<DressPiece>& dress);
// Whether a ped that wears `worn` is in those clothes: at least half of the list, and two of it, as one may be the hair.
bool InClothes(const WardrobeData& data, const std::vector<uint32_t>& worn, const std::vector<DressPiece>& dress);
// The looks of a model (as Item::outfit counts them) known to be clothes the wardrobe does not list.
std::vector<int> UnlistedOutfits(std::string_view kit);
struct OutfitSearch {
  int own = 0;         // the look the film has it in
  int look = 0;        // the look tried now, which the film does not have; 0 for none
  int best = 0;        // the look with the most of the list so far, and how much of it; the own one until one has it
  size_t on = 0;
  size_t tried = 0;    // of the looks to try
  bool over = false;
};
// The look to put on next, for a ped that wears `worn` in the look `now`: one of `outfits` not tried yet until one has
// the whole list, then the best of them. `now` when nothing is left to do, as when the look it begins with has the clothes.
int NextOutfit(const WardrobeData& data, const std::vector<uint32_t>& worn, const std::vector<DressPiece>& dress,
               const std::vector<int>& outfits, int now, OutfitSearch* search);
// The look an actor in `outfit` is to have under `dress`, a new recording's clothes, when those it had `before` were not
// listed: such clothes are the look itself, and what is listed does not take all of it off, so the model's first look.
int OutfitUnder(const WardrobeData& data, std::string_view kit, int outfit, const std::vector<DressPiece>& before,
                const std::vector<DressPiece>& dress);

// The store's camera (the creator's framing buttons): where it stands to show a part of an actor whose feet are at
// `feet` (x, y up, z: the director's axes), facing `heading` (radians; it faces (-sin h, 0, -cos h)).
enum class DressView : uint8_t { Body, Head, Top, Legs, Feet };
struct DressCamera {
  float position[3] = {};
  float angles[3] = {};   // yaw, pitch, roll (radians); the camera looks along (-sin yaw cos pitch, sin pitch, -cos yaw cos pitch)
  float fov = 40;         // degrees, vertical
};
// From in front of it, a little to its right (`side` 0..1 turns the camera round it, 0 straight ahead), at the
// height of what is shown, far enough for it to fill about 80% of the picture's height. `across` (-1..1, 0 the middle)
// is where across the picture the actor stands: the dressing window covers the picture's right, and the person asked for
// a preview of the clothes on the left (2026-12-18). `aspect`: the picture's width over its height.
DressCamera DressCameraFor(const float feet[3], float heading, DressView view, float side = 0.25f, float across = 0.0f,
                           float aspect = 16.0f / 9.0f);
const char* DressViewName(DressView view);   // "Full body", "Head", "Top", "Legs", "Feet"

}  // namespace gta6d
