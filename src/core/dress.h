#pragma once

// A C Actor's clothes (Item::custom, Item::dress, Item::undress): the film holds what it wears, and the host puts
// that on its ped
// whenever the ped is made, over its person (its model's look Item::outfit). This is the film's side: a piece put on
// or taken off the list, what the host does next to make the ped wear the list, and where the store's camera stands
// to show a part of it. Nothing here knows the game.

#include <cstdint>
#include <map>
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

// The game counts what a ped wears: its look is one, and each piece put on since one more. A ped that counts this many
// takes no further piece, and is neither put in a look nor built again as a whole (build 1.0.2.1: 23 pieces went on, a 24th
// never did, and with 23 on no look built again ever landed). Lucia wears 25 and 26 in the story. Built again before that it
// counts one; a piece that comes off leaves the count as it is, so that at this many only another ped helps.
inline constexpr int kMostAssets = 24;
// Whether the shoes of the list that a look built again as a whole left on and not drawn (core/piece_shown.h) go on once more
// after it, by themselves. Off until it is seen in the game: that the bake hides them, and that they are seen again after this.
// The log says of everybody dressed which of their pieces are worn and not drawn ("dress: actor ... worn and not drawn").
inline constexpr bool kShoesOnAgain = false;
// Why such a ped is not dressed further, as a sentence, for the log.
std::string TooManyPieces(int assets);
// A list in the order its pieces go on: what is seen first goes on first, so that a ped is dressed soon and at the limit
// lacks a tattoo rather than its glasses. Clothes, shoes, hair, headwear, glasses, body armour, a mask, gloves and bags, what
// the wardrobe does not list, make-up, jewellery, tattoos; in each group as the list has them, as one may go over another.
std::vector<DressPiece> InDressOrder(const WardrobeData& data, const std::vector<DressPiece>& dress);

// What the host does next to make a ped that wears `worn` (the items on it now, as read from the game) wear the
// film's `dress` over its look, without `undress`, having put on `applied` since its look was last put on whole.
//   Redress: a piece put on before is no longer wanted and no listed piece takes its place, or one taken off is
//            wanted again: the look goes on whole again (it takes every piece off), and the list after it.
//   TakeOff: the same, where that piece took nothing off as it went on (a hat on a bare head): it alone comes off.
//   Wear:    a listed piece that takes the place of one no longer wanted (another colour of it), or the first piece
//            of the list not worn, and not given up, in the order above.
//   Remove:  an item of `undress` is still worn once the clothes and shoes of the list are on: it comes off then, so nobody
//            stands in their underwear while they dress. Not while a piece for the same place is missing, or a place that
//            must stay covered (`keep_covered`) has nothing covering it on. Or, once every piece is on, a piece of the look
//            that one of them takes the place of though the game left it on (the look's jeans under shorts; a covering one
//            only off a ped with a body), or that one the wardrobe does not list covers the place of too (DressState::covers).
//            Or shoes that are on and not drawn (`again`, DressState::shoes_again): once after each bake, last of all. Asked
//            for again should they not come in on time (AgainInVain).
//   Bake:    every piece is on and one or more covering pieces went on since the last bake: the look is built again
//            as a whole, so the body under the clothes is hidden as the game hides it (Kerosene's wearlook bake). Or
//            the ped counts one less than the game takes, and more is to go on: built again, all it wears counts as one.
//   Anew:    the ped counts all the game takes, and a look, a piece or a bake is still to come: another ped of the actor's
//            is made and dressed from the start. Once for what the actor is to wear (MadeForRoom).
//   Done:    nothing to do, or nothing more the game would take (`full`).
struct DressStep {
  enum class Kind : uint8_t { Done, Redress, TakeOff, Remove, Wear, Bake, Anew } kind = Kind::Done;
  DressPiece piece;     // Wear, TakeOff: which
  uint32_t item = 0;    // Remove: which; TakeOff: the item it is worn as
  bool full = false;    // Done: something is still to come, but the ped wears all the game takes
  bool again = false;   // Wear: it is on and not drawn
};
struct DressState {
  std::vector<DressPiece> applied;          // put on since the look was put on whole, in order
  std::vector<uint32_t> removed;            // taken off since then (undress)
  std::unordered_set<uint64_t> alone;       // of `applied` (PieceKey): nothing came off for it, so it can come off alone
  std::unordered_set<uint64_t> given_up;    // pieces (PieceKey) the game would not put on this ped; tried no more
  std::unordered_set<uint64_t> refused;     // pieces the wardrobe does not list that the game would not have, or that
                                            // took a listed one's place: off, and never asked for on this ped again
  bool covering_since_bake = false;         // a covering piece went on since the last bake (or the look)
  bool body = false;                        // the ped has a body under its clothes: a covering piece of its own look
                                            // may come off (without one, it would leave a hole)
  bool undress_waits = true;                // an item of `undress` stays on while the piece for its place is not on
                                            // (not one a person took off by hand)
  unsigned keep_covered = 0;                // kPlace* bits that `undress` does not leave bare even when `dress` has no
                                            // covering piece on for them (while `undress_waits` is true)
  bool look_again = false;                  // the look is to go on whole again whatever the lists say
  int assets = 0;                           // what the game counts on the ped now (kMostAssets); 0 when it is not known
  bool no_bake = false;                     // this ped is not built again as a whole (it loses pieces by it)
  int bakes_lost = 0;                       // bakes in a row that did not land: one more is tried, and no third
  bool bakes_in_vain = false;               // a bake landed and the game counts no less: none is made for room
  bool made_again = false;                  // the ped was made for these very clothes, as the one before it was full
  bool shoes_again = kShoesOnAgain;         // shoes that are on and not drawn go on once more
  std::unordered_set<uint32_t> not_drawn;   // items worn now whose state has no model (WithoutModel; for `shoes_again`)
  std::unordered_set<uint64_t> on_again;    // pieces (PieceKey) asked for once more since the last bake: not again now
  std::map<uint64_t, int> again_in_vain;    // ... of them, how often one was asked for and did not come (AgainInVain)
  std::map<uint32_t, unsigned> covers;      // what each worn item covers (core/clothes_cover.h CoversOf), where the film says it
                                            // of the pieces of its list that the wardrobe does not list
};
// A piece the wardrobe does not list is asked for as it was worn, once: what the game will not have stays off this ped for good. One
// whose files did not come in time was not refused: it is asked for again as often as that happens, and is given up for a while as any
// other then. On a PC short of memory a mission's suit stayed off for the whole of a film, whose man stood there in a T-shirt
// (2026-12-29). `most`: how often a listed one is asked for; `unloaded`: how often this one did not come in time.
inline bool StaysOffForGood(bool listed, bool unloaded) { return !listed && !unloaded; }
inline int MostAsks(bool listed, int most, int unloaded) { return listed ? most : 1 + unloaded; }
// One that did not come in time is only looked for in passing when it is asked for again at once. The second ask of a piece that is not
// listed waits for its files as the first did, for it needed 7 to 10 s; with more of that a film would stand longer for it than for one
// that is listed.
inline bool WaitsInFull(bool listed, int unloaded) { return !listed && unloaded == 1; }

// A bake ended: whether the look that was built again came onto the ped, and what the game counted before and counts now
// (0 not known). One that did not land is still due.
void BakeEnded(DressState* state, bool landed, int before, int now);
// A piece that was to go on once more (DressStep::again) was not loaded in time, or could not be asked for: it is on and not
// drawn as before. True when it is asked for again at once; false after kMostAgainInVain such asks, then it waits for
// AgainLater, which is for when the pieces given up are asked for again.
inline constexpr int kMostAgainInVain = 3;
bool AgainInVain(DressState* state, uint64_t key);
void AgainLater(DressState* state);
DressStep NextDressStep(const WardrobeData& data, const std::vector<uint32_t>& worn, const std::vector<DressPiece>& dress,
                        const std::vector<uint32_t>& undress, const DressState& state);

// The actors whose ped was made again as it counted all the game takes, and what the film had them wear then: once for that
// look and those lists. One that is full a second time stays as it is; anything else to wear since is worth another ped.
class MadeForRoom {
 public:
  // Whether the actor's ped was made again for what it is to wear now, in the film `film` (Document::serial).
  bool Was(const Item& actor, uint64_t film);
  void Now(const Item& actor, uint64_t film);
  // Another look is to go on a ped that counts `assets`: whether it is made again for that, which it is then (Now).
  bool ForALook(const Item& actor, uint64_t film, int assets);

 private:
  struct Clothes {
    uint64_t film = 0;
    int outfit = 0;
    std::vector<DressPiece> dress;
    std::vector<uint32_t> undress;
    bool Are(const Item& actor, uint64_t now) const {
      return film == now && outfit == actor.outfit && dress == actor.dress && undress == actor.undress;
    }
  };
  std::map<int, Clothes> made_;   // by the actor's item
};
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
// Whether a piece of the list that the wardrobe does not know is asked for, once, by the key it was read with: a piece
// among clothes that are known. Not one of clothes that are a look of their own, over somebody who is not in that look.
bool AskedAsItWasWorn(const WardrobeData& data, const std::vector<uint32_t>& worn, const std::vector<DressPiece>& dress);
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
