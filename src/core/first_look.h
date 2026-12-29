#pragma once

// The look an actor keeps (GTA VI). A film's actor whose outfit is "the game's own" (0) got another random look each
// time its ped was made: after every plugin swap and crash, and on each undo back to it. So one is chosen a moment after
// its first ped was made and kept in the film as the actor's outfit, and every ped after it wears it. Of somebody recorded
// it is the look they wore (core/look_worn.h, core/recording.h); this is for those whose look was not read.
//
// What the street wore is seen by which of the model's looks have their files in memory, before the film brings any of its
// own: what an actor of the film was given is no evidence of anything (ten officers were alike as the first of them had
// been given that look at random). Where that says nothing, they are at least not each other's twins.

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <set>
#include <vector>

#include "core/film.h"
#include "core/leads.h"
#include "core/model_key.h"

namespace gta6d {

// The film has an actor in a look by itself: the one they were recorded in, or one it chose for want of that. While they are
// in it still, nobody chose another for them, and what a new recording saw goes before it (core/recording.h).
inline void GiveLook(Item* actor, int outfit) { actor->outfit = actor->outfit_given = outfit; }
inline bool LookChosen(const Item& actor) { return actor.outfit > 0 && actor.outfit != actor.outfit_given; }

// The looks (from 0) other actors of the model of `item` have in this film, one for each of them.
inline std::vector<int> LooksInUse(const Shot& shot, const Item& item) {
  std::vector<int> used;
  const uint64_t model = ModelKey(item.kit);
  for (const Item& other : shot.items) {
    if (other.kind == ItemKind::Actor && other.id != item.id && other.outfit > 0 && ModelKey(other.kit) == model) {
      used.push_back(other.outfit - 1);
    }
  }
  return used;
}

// The look (from 0) to keep for a model with `count` looks, of which `street` had their files in memory before the film's
// first ped of it: the only one, for everybody, as people of one uniform are alike; else one nobody of the film has, `used`,
// of the street's first and then of all; else the one the fewest have. `worn`, the look its ped was made in (-1: not known),
// goes before others as good, so that nobody is seen to change. `seed` picks among the rest: the item's number, so that a
// film opened again comes out the same. -1 for a model without looks.
inline int FirstLook(int count, const std::vector<int>& street, const std::vector<int>& used, int worn, uint32_t seed) {
  if (count <= 0) return -1;
  std::vector<int> times(static_cast<size_t>(count), 0);
  for (const int look : used) {
    if (look >= 0 && look < count) ++times[static_cast<size_t>(look)];
  }
  std::vector<int> seen, all;
  for (int look = 0; look < count; ++look) {
    all.push_back(look);
    if (std::find(street.begin(), street.end(), look) != street.end()) seen.push_back(look);
  }
  if (seen.size() == 1) return seen.front();
  const auto had_by = [&](const std::vector<int>& looks) {
    int fewest = times[static_cast<size_t>(looks.front())];
    for (const int look : looks) fewest = std::min(fewest, times[static_cast<size_t>(look)]);
    return fewest;
  };
  const std::vector<int>& from = !seen.empty() && had_by(seen) <= had_by(all) ? seen : all;
  std::vector<int> best;
  for (const int look : from) {
    if (times[static_cast<size_t>(look)] == had_by(from)) best.push_back(look);
  }
  if (std::find(best.begin(), best.end(), worn) != best.end()) return worn;
  // A small mix of the seed: neighbouring items do not pick neighbouring looks.
  seed ^= seed >> 16;
  seed *= 0x7FEB352Du;
  seed ^= seed >> 15;
  return best[seed % best.size()];
}

// Which looks of each model the street wore, as far as the memory says. A look put on a ped of the film stays in memory for
// a while after it, and is no evidence until it was seen gone.
class StreetLooks {
 public:
  // `resident`: those of the model in memory now, while the film has no ped of it.
  void See(uint64_t model, const std::vector<int>& resident) {
    std::set<int>& ours = ours_[model];
    for (auto look = ours.begin(); look != ours.end();) {
      const bool in = std::find(resident.begin(), resident.end(), *look) != resident.end();
      look = in ? std::next(look) : ours.erase(look);
    }
    std::vector<int>& street = street_[model];
    street.clear();
    for (const int look : resident) {
      if (ours.count(look) == 0) street.push_back(look);
    }
  }
  // A ped of the film wears it.
  void Gave(uint64_t model, int look) {
    if (look >= 0) ours_[model].insert(look);
  }
  std::vector<int> Of(uint64_t model) const {
    const auto found = street_.find(model);
    return found == street_.end() ? std::vector<int>{} : found->second;
  }

 private:
  std::map<uint64_t, std::vector<int>> street_;
  std::map<uint64_t, std::set<int>> ours_;
};

// The look (from 0) an actor whose own was not read keeps, the item `id` of the film: by what the street wore, as FirstLook has
// it, but for two. One added by hand (`by_hand`) was on no street, and keeps the look its ped was made in unless another of the
// film has that. The leads always do: the clothes they were recorded in go on over it, and what does not come off for those
// would show of a story's outfit. The first of theirs when it is not known.
inline int LookToKeep(uint64_t model, int count, const StreetLooks& street, const std::vector<int>& used, int worn, bool by_hand, int id) {
  if (count > 0 && IsLeadModel(model)) return worn >= 0 && worn < count ? worn : 0;
  return FirstLook(count, by_hand ? std::vector<int>{} : street.Of(model), used, worn, static_cast<uint32_t>(id) * 2654435761u);
}

// How long after its ped was made a look is chosen: its files are in by then.
inline constexpr unsigned kLookSettlesMs = 1000;

}  // namespace gta6d
