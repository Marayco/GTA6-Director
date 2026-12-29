#include "core/clothes_watch.h"

#include <algorithm>

namespace gta6d {
namespace {

constexpr double kReadAgain = 0.5;      // seconds
constexpr int kQuickReads = 20;
constexpr double kReadSlowly = 10.0;
constexpr double kLookAgainAt = 1.0;    // at what a lead has on

bool SamePiece(const SeenPiece& a, const SeenPiece& b) {
  return a.item == b.item && (a.pack == b.pack || a.pack == 0 || b.pack == 0);
}

// Those of `of` that are not in `other`.
std::vector<SeenPiece> NotIn(const std::vector<SeenPiece>& of, const std::vector<SeenPiece>& other) {
  std::vector<SeenPiece> out;
  for (const SeenPiece& piece : of) {
    if (std::none_of(other.begin(), other.end(), [&](const SeenPiece& one) { return SamePiece(piece, one); })) out.push_back(piece);
  }
  return out;
}

}  // namespace

ClothesChange ClothesChanged(const std::vector<SeenPiece>& before, const std::vector<SeenPiece>& now) {
  return {NotIn(now, before), NotIn(before, now)};
}

void ClothesReads::NotThere(double now) { next = now + kReadAgain; }

bool ClothesReads::Failed(double now) {
  ++tries;
  next = now + (tries >= kQuickReads ? kReadSlowly : kReadAgain);
  return tries == kQuickReads;
}

void ClothesReads::Read(double now, bool again) {
  tries = 0;
  done = !again;
  next = now + kLookAgainAt;
}

ClothesChange WornSets::Read(double second, const std::vector<SeenPiece>& pieces, int look) {
  const bool first = times.empty();
  const ClothesChange change = first ? ClothesChange{} : ClothesChanged(last, pieces);
  last = pieces;
  if (!first && !change.any()) {
    times.back().until = second;
    if (const int worn = times.back().set; worn >= 0 && looks[static_cast<size_t>(worn)] < 0) looks[static_cast<size_t>(worn)] = look;
    return change;
  }
  const auto same = [&](const std::vector<SeenPiece>& set) { return !ClothesChanged(set, pieces).any(); };
  const auto known = std::find_if(sets.begin(), sets.end(), same);
  int set = static_cast<int>(known - sets.begin());
  if (known == sets.end()) {
    if (sets.size() < kMostSets) sets.push_back(pieces);
    else set = -1;
  }
  looks.resize(sets.size(), -1);
  if (set >= 0 && looks[static_cast<size_t>(set)] < 0) looks[static_cast<size_t>(set)] = look;
  times.push_back({second, set, second});
  return change;
}

int FilmsClothes(const std::vector<ClothesSet>& sets, const std::vector<PlayedSpell>& spells, int who, double end,
                 std::vector<double>* worn) {
  if (!sets.empty() && std::none_of(spells.begin(), spells.end(), [&](const PlayedSpell& spell) { return spell.who == who; })) {
    return FilmsClothes(sets, {{sets.front().from, who}}, who, end, worn);
  }
  std::vector<double> seconds(sets.size(), 0.0);
  for (size_t i = 0; i < sets.size(); ++i) {
    if (sets[i].pieces.empty()) continue;
    // The first set is what they had on before it was read, too.
    const double until = i + 1 < sets.size() ? sets[i + 1].from : end;
    double played = 0;
    for (size_t s = 0; s < spells.size(); ++s) {
      if (spells[s].who != who) continue;
      const double from = i == 0 ? spells[s].from : std::max(sets[i].from, spells[s].from);
      const double to = std::min(until, s + 1 < spells.size() ? spells[s + 1].from : end);
      played += std::max(0.0, to - from);
    }
    size_t as = 0;
    while (as < i && ClothesChanged(sets[as].pieces, sets[i].pieces).any()) ++as;
    seconds[as] += played;
  }
  if (worn) *worn = seconds;
  if (sets.empty()) return -1;
  return static_cast<int>(std::max_element(seconds.begin(), seconds.end()) - seconds.begin());
}

int LookUnder(const std::vector<ClothesSet>& sets, int film) {
  if (film < 0) return -1;
  const ClothesSet& worn = sets[static_cast<size_t>(film)];
  if (worn.look >= 0) return worn.look;
  // Read in the same clothes another time.
  const auto same = std::find_if(sets.begin(), sets.end(), [&](const ClothesSet& set) {
    return set.look >= 0 && !ClothesChanged(set.pieces, worn.pieces).any();
  });
  return same != sets.end() ? same->look : -1;
}

}  // namespace gta6d
