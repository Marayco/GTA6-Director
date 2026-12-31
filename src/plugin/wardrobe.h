#pragma once

// Dressing a ped piece by piece (a C Actor, core/dress.h): one piece of clothing, hair, make-up or gear put on or
// taken off, what it wears read back, its look built again as a whole. How the game's MetaPed does it is Kerosene's
// finding (github.com/ACDevkit/Kerosene, MIT: research/wardrobe/NOTES.md, src/metaped.cpp, src/wardrobe.cpp
// wearOnPed); this is the director's own code that calls the same routines and natives. The routines are not natives:
// they are found by their place in build 1.0.2.1, each checked by its first bytes before the first call, and every call
// is guarded (as plugin/looks.h): a fault switches the wardrobe off until the plugin is loaded again, and nothing else.
//
// A piece goes on as Kerosene's wearOnPed puts it: its key built for the ped's body (the game's own BuildItemKey for a
// catalog piece, by hand for NPC gear), the kit that makes NPC gear known to the game brought in first (look 0 of a
// ped model whose kit defines that item, the piece's own or an alt's), its files asked for until they are in, the
// same item worn in another pack taken off, the categories it takes the place of taken off (covering clothes only on
// a ped with a body under them), the wear native, the look watched until it settles, an alt item tried when nothing
// showed, and the other pieces in the categories it went into taken off (neither for a piece that stacks). Nothing is
// left waiting inside the game: every wait is the plugin's, and the ped is found again at each step.
//
// Everything here is for the game's script thread (plugin/script_tick.h) unless it says otherwise.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/film.h"
#include "core/health.h"
#include "core/look_worn.h"
#include "core/piece_shown.h"
#include "plugin/natives.h"

namespace gta6d::wardrobe {

// Adds the wardrobe's step to the script tick. Before script_tick::Install.
void Init();
// Takes every pin and job down (the plugin is leaving). Script thread or the leaving thread after the tick stopped.
void Shutdown();

// Whether this build's routines and natives are where the wardrobe knows them. Any thread.
bool Ready(std::string* why);
// The ped's object in the game's memory (its CPed), through the resolver the ped natives use; 0 when the wardrobe's
// routines are not where it knows them, or the ped is not there. On the script thread.
uint64_t ObjectOf(const natives::Entity& ped);

// A piece on a ped, as read from its MetaPed component list (dealt with by item: alt and proxy copies of a piece are
// one piece).
struct Worn {
  uint32_t item = 0;
  uint32_t category = 0;        // its MetaPed category's hash (the first one it is in)
  std::vector<uint32_t> categories;  // every category it has a component in
  bool keyed = false;           // its record carries its key (catalog pieces, pieces put on by key)
  uint64_t key_lo = 0;          // the key's bytes 0-7 (item, pack)
  uint32_t key_hi = 0;          // bytes 8-11
  uint32_t asked = 0, state = 0;   // the state it was put on in, and the one it is in (core/piece_shown.h)
};
// What the ped wears now, but for the strap of a gun or a bag on its back (core/gun_strap.h). False, with why, when it cannot be read
// now (just made and not yet built, gone, a fault).
bool Read(const natives::Entity& ped, std::vector<Worn>* worn, std::string* why);
// The pieces it wears now that should be seen and that the game does not draw (core/piece_shown.h). Of a ped this wardrobe put
// something on; false when it cannot be read. What changed since they were looked at last goes into the log.
bool NotDrawn(const natives::Entity& ped, std::vector<PieceShown>* pieces);
// What the game counts on the ped now: its look and each piece put on it since (core/dress.h kMostAssets). 0 when it cannot
// be read, or what is read is no such number.
int Assets(const natives::Entity& ped);
// The key of the first of them, the ped's look as it was made (core/look_worn.h). False when it cannot be read.
bool FirstAsset(const natives::Entity& ped, AssetKey* key);
// The categories of what it wears (core/wardrobe_data.h HasBodyLayers reads them).
std::vector<uint32_t> CategoriesOf(const std::vector<Worn>& worn);
// Whether a MetaPed category is one of the game's wearable accessory / gear categories (belts, holsters, bags, pouches, etc.).
bool IsAccessoryCategory(uint32_t category);

// The ped's body as a key needs it (Kerosene's rule on the model's +0x264), 0 or 1, -1 when it cannot be read. It is
// the body the keys are made for, not man or woman: the C Actor's man (a_m_y_aa_hiphop_casual_mixed_mid_00) reads 0
// and wears keys of FF0F0401. Man or woman is game::Male (IS_PED_MALE).
int Gender(const natives::Entity& ped);

// What a piece needs to go on.
struct PieceAsk {
  DressPiece piece;
  bool catalog = true;                 // a catalog piece: its key is the game's (BuildItemKey); else made by hand
  std::vector<uint32_t> alts;          // other items that hold its look, best first (same pack)
  bool alts_first = false;             // the alts are tried before its own item (a story or kit-table piece: its alts
                                       // are the record holders, and its own item has no record to load by;
                                       // Kerosene's wearOnPed); an NPC kit piece tries its own item first
  // By item (its own, then each alt): model keys (core/model_key.h) of peds whose kit makes that item known, best
  // first. Each try is pinned by its own item's models (Kerosene's loadBest: ensureKit per key); an item with none
  // here has no kit to pin.
  std::vector<std::pair<uint32_t, std::vector<uint64_t>>> pins;
  std::vector<uint32_t> covers;        // MetaPed categories it takes the place of (CoveredCategories)
  bool stacks = false;                 // its category is worn many at once (core/dress.h StacksInCategory: tattoos,
                                       // piercings, rings, bracelets, chains): nothing is cleared before it goes on,
                                       // and nothing in the categories it goes into is taken off for it
  bool raw = false;                    // no piece of the wardrobe's, but one read from a person who wore it: nobody knows
                                       // what it takes the place of, so nothing comes off for it but other hair, when it
                                       // turns out to be hair (with `stacks`)
  bool body = false;                   // the ped has a body under its clothes: covering categories may come off
  bool again = false;                  // it goes on also when it is on already (worn and not drawn)
  bool afresh = false;                 // that its kit or files did not come in before counts for nothing: the place was
                                       // still loading then
};

// Jobs, one a ped at a time (a new one for the same ped waits for the one under way). Each returns at once, false
// with why when it cannot even be asked; the job goes on over the next frames, and Of says how it went.
bool Wear(const natives::Entity& ped, const PieceAsk& ask, std::string* error);
// Asks for a piece's files (and its kit) before it is put on, so that Wear finds them in: the other pieces of a list
// while the first goes on, or the one the mouse rests on in the store. Held for a while, then let go. Nothing is said
// when it cannot be done: Wear asks again and says why. The same piece again keeps it longer.
void Bring(const natives::Entity& ped, const PieceAsk& ask);
// Takes the item off (every component of it); a piece that will not come off by item comes off by its category,
// when no other piece is in that category.
bool Remove(const natives::Entity& ped, uint32_t item, std::string* error);
// The look the ped wears now built again as a whole, so the body under its clothes is hidden as the game hides it
// when it builds a look (pieces put on one by one leave it showing through, or missing where it should show).
bool Bake(const natives::Entity& ped, std::string* error);

struct JobNow {
  bool busy = false;
  uint64_t serial = 0;                 // counts the ped's ended jobs, so the director sees a new outcome
  bool ok = false;                     // the last job did what it was asked
  std::string note;                    // what it did, or why not, as a sentence
  DressPiece worn;                     // Wear: the item that showed (one of the alts, maybe)
  std::vector<uint32_t> into;          // Wear: the MetaPed categories it went into
  std::vector<uint32_t> replaced;      // Wear: other items the game, or the job, took off for it
  std::vector<DressPiece> gone;        // Wear: every piece worn before it that is not now, those its categories were
                                       // emptied of and its own item in another pack too; the body is never one
  bool covering = false;               // Wear: it went into a covering category (a bake is due)
  bool never = false;                  // Wear: the game has no such piece for this body, or it never shows: give up
  bool unloaded = false;               // Wear: the game did not load it in time (streaming, far from the camera): it
                                       // may go on when asked again later; never is false then
  bool full = false;                   // Wear, Bake: the ped wears all the game takes, so it was not asked: nothing came off
  bool landed = false;                 // Bake: the look built again came onto the ped (ok says no piece was lost by it)
  int assets_before = 0, assets = 0;   // what the game counted on the ped before the job, and after it (0 not known)
  double seconds = 0;
};
// How the ped's last job went, and whether one is under way. Any thread.
JobNow Of(const natives::Entity& ped);
// Drops the ped's jobs and what is known of it (the ped is gone or made anew).
void Forget(const natives::Entity& ped);

// The kits held in now, for the state and the log. Any thread.
int Pins();
// Where the game keeps the ped and its look (its MetaPed), for research (`actor memory`). On the script thread.
bool Places(const natives::Entity& ped, uint64_t* object, uint64_t* meta);

// How it stands, for plugin/health.h: from any thread, and nothing is tried by it.
health::Part Health();

}  // namespace gta6d::wardrobe
