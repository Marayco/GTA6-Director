#pragma once

// The strap a long gun hangs by on the back of one of the two leads (GTA VI; core/gun_place.h kOnTheBack). To the game it is a
// piece of clothing like any other: it puts it on them as the gun goes to the back and takes it off as the gun is drawn
// (0x01858F90, for the models of those two alone). It goes with the gun and is none of their clothes: read as such, they had
// changed each time they drew a rifle, and somebody in a film could have a strap on and no gun.

//
// The strap of a bag that is carried on the back is the same: it is there within half a second of the bag and goes with it, on the
// leads and on everybody of a story who has one. Each outfit counted twice by it, and with more than a film keeps of them whole ones
// were lost (a tester's bank robbery, 2026-12-30).

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <vector>

namespace gta6d {

// Lucia's (seen on her, 2026-12-29) and Jason's (both read at 0x019667B0), whatever pack they are read in: the game says none of
// one that is worn, and a film has it as the catalog's own then.
inline constexpr uint32_t kGunStraps[] = {0xB991AF9Eu, 0xC23382AAu};
// Of bags: Jason's own, the one of the robbery's on a man and on a woman, and Nicole's (out of the tester's films; category 0x36F78B53).
inline constexpr uint32_t kBagStraps[] = {0x08FF02D1u, 0x3A40D259u, 0x3A04C5D7u, 0xCA63604Eu};
inline bool IsGunStrap(uint32_t item) { return std::find(std::begin(kGunStraps), std::end(kGunStraps), item) != std::end(kGunStraps); }
inline bool IsBagStrap(uint32_t item) { return std::find(std::begin(kBagStraps), std::end(kBagStraps), item) != std::end(kBagStraps); }

// Leaves both out of what somebody has on: pieces, or the parts of pieces, by their `item`.
template <typename Piece>
void LeaveOutStraps(std::vector<Piece>* worn) {
  worn->erase(std::remove_if(worn->begin(), worn->end(), [](const Piece& piece) { return IsGunStrap(piece.item) || IsBagStrap(piece.item); }),
              worn->end());
}

}  // namespace gta6d
