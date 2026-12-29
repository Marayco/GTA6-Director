#include "core/clothes_watch.h"

#include <algorithm>
#include <limits>

#include "core/leaps.h"
#include "core/view_cuts.h"

namespace gta6d {
namespace {

constexpr double kReadAgain = 0.5;      // seconds
constexpr int kQuickReads = 20;
constexpr double kReadSlowly = 10.0;
constexpr double kLookAgainAt = 1.0;    // at what a lead has on
constexpr double kSoonAfter[] = {0.1, 0.3, 0.6, 1.0};
constexpr double kReadOn = 3.0;         // seconds: what is read still so long after the last read of another set is on again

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

double ClothesReads::After(double now, double otherwise) {
  for (const double after : kSoonAfter) {
    if (soon >= 0 && soon + after > now) return std::min(soon + after, now + otherwise);
  }
  soon = -1;
  return now + otherwise;
}

void ClothesReads::NotThere(double now) { next = After(now, kReadAgain); }

bool ClothesReads::Failed(double now) {
  ++tries;
  next = After(now, tries >= kQuickReads ? kReadSlowly : kReadAgain);
  return tries == kQuickReads;
}

void ClothesReads::Read(double now, bool again) {
  tries = 0;
  done = !again;
  once = true;
  next = After(now, kLookAgainAt);
}

void ClothesReads::Soon(double now) {
  if (done || !once) return;
  next = soon = now;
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

namespace {

// Somebody in the clothes `set` from the first read in them, or from where nobody knows of others, to the last.
struct Spell {
  double from = 0, until = 0;
  int set = 0;
  bool again = false;   // those of a body that was there all along, once another one's are read no more
};

// `sets` as somebody has them on. Several bodies of a lead are read, and one that goes on in what it had on says nothing new: where a
// set is read no more, and no other one from about then, they have on again the last one before it that was read on well past that.
// Without it a second body of theirs that was there for a moment dresses them to the film's end.
std::vector<Spell> SpellsOf(const std::vector<ClothesSet>& sets) {
  std::vector<Spell> out;
  const auto read_until = [&](size_t i) { return std::max(sets[i].from, sets[i].until); };
  for (size_t i = 0; i < sets.size(); ++i) {
    const double gone = read_until(i);
    out.push_back({sets[i].from, gone, static_cast<int>(i), false});
    if (i + 1 < sets.size() && sets[i + 1].from < gone + kReadOn) continue;
    size_t before = i;
    while (before > 0 && read_until(before - 1) < gone + kReadOn) --before;
    if (before > 0) out.push_back({gone, read_until(before - 1), static_cast<int>(before - 1), true});
  }
  return out;
}

}  // namespace

int FilmsClothes(const std::vector<ClothesSet>& sets, const std::vector<PlayedSpell>& spells, int who, double end,
                 std::vector<double>* worn) {
  if (!sets.empty() && std::none_of(spells.begin(), spells.end(), [&](const PlayedSpell& spell) { return spell.who == who; })) {
    return FilmsClothes(sets, {{sets.front().from, who}}, who, end, worn);
  }
  std::vector<double> seconds(sets.size(), 0.0);
  const std::vector<Spell> on = SpellsOf(sets);
  for (size_t i = 0; i < on.size(); ++i) {
    const size_t set = static_cast<size_t>(on[i].set);
    if (sets[set].pieces.empty()) continue;
    // The first set is what they had on before it was read, too.
    const double until = i + 1 < on.size() ? on[i + 1].from : end;
    double played = 0;
    for (size_t s = 0; s < spells.size(); ++s) {
      if (spells[s].who != who) continue;
      const double from = i == 0 ? spells[s].from : std::max(on[i].from, spells[s].from);
      const double to = std::min(until, s + 1 < spells.size() ? spells[s + 1].from : end);
      played += std::max(0.0, to - from);
    }
    size_t as = 0;
    while (as < set && ClothesChanged(sets[as].pieces, sets[set].pieces).any()) ++as;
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

ClothesMoments MomentsOn(const std::vector<OtherSample>& way) {
  ClothesMoments out;
  std::vector<WayPoint> points;
  points.reserve(way.size());
  for (const OtherSample& sample : way) {
    if (!points.empty() && sample.body.seconds - points.back().seconds > kOtherMostGap) out.anew.push_back(sample.body.seconds);
    points.push_back({sample.body.seconds, {sample.body.place[0], sample.body.place[1], sample.body.place[2]}});
  }
  for (const size_t at : LeapsOf(points, kOtherMostGap)) out.leaps.push_back((points[at - 1].seconds + points[at].seconds) / 2);
  return out;
}

std::vector<double> CutsOf(const std::vector<PlayedView>& views, double first) {
  std::vector<double> out;
  const std::vector<bool> cuts = CutsInto(views, 1.0);
  for (size_t i = 0; i < views.size(); ++i) {
    if (cuts[i]) out.push_back(views[i].frame + first);
  }
  return out;
}

namespace {

// Those next to each other in the same clothes are one.
void Join(std::vector<Spell>* worn) {
  std::vector<Spell> out;
  for (const Spell& one : *worn) {
    if (!out.empty() && out.back().set == one.set) out.back().until = std::max(out.back().until, one.until);
    else out.push_back(one);
  }
  *worn = std::move(out);
}

// The last read in the clothes before the change at `second`. Another body of theirs that is still there is read on in them.
double LastRead(const Spell& before, double second) {
  return before.until <= second ? before.until : std::max(before.from, second - kLookAgainAt);
}

}  // namespace

std::vector<ClothesTime> ClothesChanges(const std::vector<ClothesSet>& sets, const ClothesMoments& moments, double from, double end,
                                        double died, std::vector<int>* shown) {
  std::vector<int> as(sets.size(), -1);
  std::vector<Spell> worn;
  for (Spell one : SpellsOf(sets)) {
    const size_t i = static_cast<size_t>(one.set);
    if (sets[i].pieces.empty()) continue;   // one that was not kept: its time is that of the clothes before it
    // What they had on after they died, no film shows.
    if (died >= 0 && !worn.empty() && one.from >= died && LastRead(worn.back(), one.from) >= died) break;
    size_t same = 0;
    while (sets[same].pieces.empty() || ClothesChanged(sets[same].pieces, sets[i].pieces).any()) ++same;
    one.set = as[i] = static_cast<int>(same);
    // Of two of one second the second one counts.
    if (!worn.empty() && one.from <= worn.back().from) worn.pop_back();
    worn.push_back(one);
    Join(&worn);
  }
  if (worn.empty()) {
    if (shown) *shown = as;
    return {};
  }
  std::vector<double> seconds(sets.size(), 0.0);
  for (size_t i = 0; i < worn.size(); ++i) {
    const double since = i == 0 ? from : std::max(from, worn[i].from), to = i + 1 < worn.size() ? std::min(end, worn[i + 1].from) : end;
    seconds[static_cast<size_t>(worn[i].set)] += std::max(0.0, to - since);
  }
  const auto in_all = [&](int set) { return seconds[static_cast<size_t>(set)]; };
  // In the middle of it, or caught as they were dressed: no clothes of theirs.
  if (std::any_of(worn.begin(), worn.end(), [&](const Spell& one) { return in_all(one.set) >= kLeastWorn; })) {
    worn.erase(std::remove_if(worn.begin(), worn.end(), [&](const Spell& one) { return in_all(one.set) < kLeastWorn; }), worn.end());
    for (int& set : as) {
      if (set >= 0 && in_all(set) < kLeastWorn) set = -1;
    }
    Join(&worn);
  }
  // Those that are too many are taken for the ones most like them.
  while (true) {
    std::vector<int> kept;
    for (const Spell& one : worn) {
      if (std::find(kept.begin(), kept.end(), one.set) == kept.end()) kept.push_back(one.set);
    }
    if (kept.size() <= kMostSetsWorn) break;
    const int least = *std::min_element(kept.begin(), kept.end(), [&](int a, int b) { return in_all(a) < in_all(b); });
    int like = -1;
    size_t fewest = 0;
    for (const int other : kept) {
      if (other == least) continue;
      const ClothesChange change = ClothesChanged(sets[static_cast<size_t>(least)].pieces, sets[static_cast<size_t>(other)].pieces);
      if (like >= 0 && change.on.size() + change.off.size() >= fewest) continue;
      like = other;
      fewest = change.on.size() + change.off.size();
    }
    seconds[static_cast<size_t>(like)] += in_all(least);
    std::replace(as.begin(), as.end(), least, like);
    for (Spell& one : worn) one.set = one.set == least ? like : one.set;
    Join(&worn);
  }
  if (shown) *shown = as;
  std::vector<ClothesTime> out = {{from, worn.front().set, ChangedBy::Start}};
  double before = std::numeric_limits<double>::lowest();
  for (size_t i = 1; i < worn.size(); ++i) {
    const double read = worn[i].from, since = LastRead(worn[i - 1], read) - kReadLate;
    ClothesTime change{read, worn[i].set, ChangedBy::Read};
    const auto last_of = [&](const std::vector<double>& those, ChangedBy by) {
      if (worn[i].again) {   // it is the first thing that happened after the last read of the other body
        const auto next = std::upper_bound(those.begin(), those.end(), std::max(read, before));
        if (change.by == ChangedBy::Read && next != those.end() && *next <= read + kLookAgainAt) change = {*next, worn[i].set, by};
        return;
      }
      for (size_t at = those.size(); at-- > 0 && change.by == ChangedBy::Read;) {
        if (those[at] <= read && those[at] >= since && those[at] > before) change = {those[at], worn[i].set, by};
      }
    };
    last_of(moments.leaps, ChangedBy::Leap);
    last_of(moments.anew, ChangedBy::Anew);
    last_of(moments.cuts, ChangedBy::Cut);
    if (died >= 0 && change.second >= died) break;
    before = change.second;
    if (change.second <= from) out.front().set = change.set;
    else out.push_back(change);
  }
  return out;
}

int MainClothes(const std::vector<ClothesTime>& changes, const std::vector<int>& shown, int film, double end) {
  const int as = film >= 0 && static_cast<size_t>(film) < shown.size() ? shown[static_cast<size_t>(film)] : -1;
  std::map<int, double> seconds;
  for (size_t i = 0; i < changes.size(); ++i) {
    if (changes[i].set == as) return as;
    seconds[changes[i].set] += std::max(0.0, (i + 1 < changes.size() ? changes[i + 1].second : end) - changes[i].second);
  }
  int longest = -1;
  for (const ClothesTime& one : changes) {
    if (longest < 0 || seconds[one.set] > seconds[longest]) longest = one.set;
  }
  return longest;
}

}  // namespace gta6d
