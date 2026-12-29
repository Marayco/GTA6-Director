#pragma once

// What of the body a worn piece covers, by the parts it is worn in, and what that means for a piece the wardrobe does not
// list: the look under a recording's clothes keeps a piece of its own only where such a piece is still to come or would not
// go on. Nothing here knows the game.

#include <cstdint>
#include <map>
#include <vector>

#include "core/film.h"
#include "core/wardrobe_data.h"

namespace gta6d {

// The places a piece worn in these MetaPed categories covers, as bits: kPlace*, and one more for each of the gloves and
// parts of body armour. 0 for one that covers nothing (a hat, a watch, hair, the body itself).
unsigned CoversOf(const std::vector<uint32_t>& categories);

// Of `parts`, a person's worn pieces with their categories, those the film keeps (Item::dress_parts): of the pieces on `dress`
// that the wardrobe does not list. A listed one's places are known.
std::vector<DressPart> PartsNobodyLists(const WardrobeData& data, const std::vector<DressPiece>& dress, const std::vector<DressPart>& parts);
// The places each item of `parts` covers.
std::map<uint32_t, unsigned> CoversByItem(const std::vector<DressPart>& parts);

// The places where a look under `dress` keeps what it has: those a piece the wardrobe does not list covers that is not among
// `worn` yet. Every place when nobody wrote down what one of them covers (recordings before 0.3.0).
unsigned HeldPlaces(const WardrobeData& data, const std::vector<DressPiece>& dress, const std::vector<DressPart>& parts,
                    const std::vector<uint32_t>& worn);
// Whether a look keeps a piece of its own worn in these categories, which no list has: one that covers a place that is held,
// or any place of a ped without a body under its clothes (taken off, it would leave a hole).
bool StaysOn(const std::vector<uint32_t>& categories, bool body, unsigned held);

}  // namespace gta6d
