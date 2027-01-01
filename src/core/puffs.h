#pragma once

// Smoke and dust of the film's own that the game does not make by itself: at the muzzle and along the way of a launcher's round, and
// round a front that is broken in. Where they are and how strong says the film's time alone. Nothing here touches the game.

#include <vector>

#include "core/door_pieces.h"
#include "core/gunplay.h"

namespace gta6d {

enum class PuffKind {
  Dust,             // thick lingering dust/smoke cloud across a broken front
  MuzzleSmoke,      // launcher barrel smoke puff and trailing wisps
  RoundTrail,       // active smoke trail moving with a launcher's round
  FireSmokePlume,   // dark rising explosion/fire smoke column (ent_amb_fire_smoke_plume)
};

struct Puff {
  int key = 0;   // the same one from one moment to the next
  PuffKind kind = PuffKind::Dust;
  float at[3] = {};   // the director's space
  float scale = 1;
};

inline constexpr int kRoundPuffs = 12, kFrontPuffs = 8;
// Of a round that flies `way`, `seconds` after its shot: keys from `key` on, kRoundPuffs at most.
void RoundPuffs(const Landed& way, int key, double seconds, std::vector<Puff>* out);
// Of a front, `seconds` after it broke: keys from `key` on, kFrontPuffs at most.
void FrontDust(const Front& front, int key, double seconds, std::vector<Puff>* out);

}  // namespace gta6d
