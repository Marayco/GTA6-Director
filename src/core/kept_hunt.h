#pragma once

// The police and the enemies after the person's character, kept while the director's camera is on. The character is
// wanted by nobody then; the stars and those who fought it are given back for a recording and when the camera goes off.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

#include "core/police_car.h"

namespace gta6d {

struct KeptHunt {
  struct Ped {
    uint64_t a = 0, b = 0;   // the game's two cells for it
    bool someone() const { return a != 0 || b != 0; }
    bool operator==(const Ped& other) const { return a == other.a && b == other.b; }
  };
  int stars = 0;
  Ped whose;                   // the character that had them
  float place[3] = {};         // where it was
  std::vector<Ped> fighters;   // who fought it
  bool any() const { return stars > 0 || !fighters.empty(); }
};

// How far from where it was the character may be for the hunt to go on, in metres. Further away a scene or a trip has put it
// somewhere else, and nobody there knows of it.
inline constexpr float kHuntWithin = 300.0f;

inline bool HuntReaches(const KeptHunt& kept, const float place[3]) {
  return std::hypot(place[0] - kept.place[0], place[2] - kept.place[2]) <= kHuntWithin;
}

// Whether the hunt still is one after `who`, at `place`. `down`: dead or dying.
inline bool HuntGoesOn(const KeptHunt& kept, const KeptHunt::Ped& who, const float place[3], bool down) {
  return kept.any() && !down && who.someone() && kept.whose == who && HuntReaches(kept, place);
}

inline void AddFighters(const std::vector<KeptHunt::Ped>& more, std::vector<KeptHunt::Ped>* fighters) {
  for (const KeptHunt::Ped& one : more) {
    if (std::find(fighters->begin(), fighters->end(), one) == fighters->end()) fighters->push_back(one);
  }
}

// What is kept as the camera comes on. `now`: the hunt as the game has it, of nobody when there is no character; `down`: it is
// dead or dying. `given`: what was given back in the last seconds, which the game may not show yet. `before`: what was kept
// and not given back: the camera came on again too soon, or the character was elsewhere for a recording.
inline KeptHunt KeepHunt(const KeptHunt& before, const KeptHunt& given, KeptHunt now, bool down) {
  if (!now.whose.someone()) return before;
  if (down) return {};
  if (given.whose == now.whose) {
    if (given.stars > now.stars) now.stars = given.stars;
    AddFighters(given.fighters, &now.fighters);
  }
  if (!before.any() || !(before.whose == now.whose)) return now;
  // From elsewhere: one or the other, and stars count for more than those who fight.
  if (!HuntReaches(before, now.place)) return now.stars > 0 || (before.stars == 0 && now.any()) ? now : before;
  // The same hunt: nothing of it is lost.
  KeptHunt both = before.stars > now.stars || !now.any() ? before : now;
  AddFighters(before.fighters, &both.fighters);
  AddFighters(now.fighters, &both.fighters);
  return both;
}

// Whether somebody who fought the character is told to fight it again, by the group of their model in data/peds.txt. The police
// come with the stars and have a task of their own. Soldiers come with them too, but guard their base without any.
inline bool ToldToFightAgain(std::string_view group, int stars) {
  if (IsPoliceGroup(group)) return false;
  return stars == 0 || group != "Military & Coast Guard";
}

// The game's highest cap of stars, and the one it starts with.
inline constexpr int kHighestCap = 6;
// The cap of stars to give back for the one found: that one. 0 is another plugin's that did not get to give it back.
inline int CapToGiveBack(int found) { return found > 0 && found < kHighestCap ? found : kHighestCap; }

}  // namespace gta6d
