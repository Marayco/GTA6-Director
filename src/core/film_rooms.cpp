#include "core/film_rooms.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <tuple>

#include "core/lamp_state.h"

namespace gta6d {
namespace {

constexpr uint32_t kNone = 0xFFFFFFFF;

uint32_t Number(const uint8_t* from) {
  uint32_t value;
  std::memcpy(&value, from, sizeof value);
  return value;
}

}  // namespace

// --- the game's lamps -------------------------------------------------------------------------------------------------------------------

bool LampTree::Places(const uint8_t* bytes, size_t count) {
  for (const uint8_t* one = bytes; one != bytes + count * kLampPlaceBytes; one += kLampPlaceBytes) {
    if (one[0x2C] > 1) return false;
    places_.push_back({Number(one + 0x28), Number(one)});
  }
  return true;
}

bool LampTree::Kinds(const uint8_t* bytes, size_t count) {
  if (count == 0 || count > kMostLampKinds) return false;
  for (size_t i = 0; i < count; ++i) kinds_.push_back(Number(bytes + i * kLampKindBytes + 0x10));
  return true;
}

size_t LampTree::DepthOf(uint32_t place) const {
  size_t depth = 0;
  while (depth < kDeepest && place < places_.size() && places_[place].in != kNone) {
    place = places_[place].in;
    ++depth;
  }
  return depth;
}
bool LampTree::Inside(uint32_t place, uint32_t in) const {
  for (size_t depth = 0; depth <= kDeepest && place < places_.size(); ++depth, place = places_[place].in) {
    if (place == in) return true;
  }
  return false;
}

void LampTree::Want(const std::vector<uint64_t>& keys) {
  wanted_.assign(places_.size(), {});
  nodes_.clear();
  at_.clear();
  lamps_ = 0;
  std::map<uint32_t, std::vector<uint32_t>> named;   // the kinds that are told of, by the place's name
  for (const uint64_t key : keys) {
    const auto kind = std::find(kinds_.begin(), kinds_.end(), static_cast<uint32_t>(key));   // the first of that name is the game's too
    if (kind != kinds_.end()) named[static_cast<uint32_t>(key >> 32)].push_back(static_cast<uint32_t>(kind - kinds_.begin()));
  }
  std::map<uint32_t, const std::vector<uint32_t>*> told;   // ... and by its number
  for (uint32_t place = 0; place < places_.size(); ++place) {
    if (const auto its = named.find(places_[place].name); its != named.end()) told.emplace(place, &its->second);
  }
  for (uint32_t place = 0; place < places_.size() && !told.empty(); ++place) {
    uint32_t in = place;
    for (size_t depth = 0; depth <= kDeepest && in < places_.size(); ++depth, in = places_[in].in) {
      const auto its = told.find(in);
      if (its == told.end()) continue;
      for (const uint32_t kind : *its->second) {
        if (std::find(wanted_[place].begin(), wanted_[place].end(), kind) == wanted_[place].end()) wanted_[place].push_back(kind);
      }
    }
  }
}

bool LampTree::Lamps(const uint8_t* bytes, size_t count) {
  size_t odd = 0;   // a few may be left over from what the game let go of
  for (const uint8_t* one = bytes; one != bytes + count * kLampBytes; one += kLampBytes) {
    const uint32_t lamp = lamps_++, kind = Number(one), place = Number(one + 0x08);
    if (lamp == 0 || place == kNone) continue;
    if (place >= places_.size()) {
      ++odd;
      continue;
    }
    const std::vector<uint32_t>& its = wanted_[place];
    if (std::find(its.begin(), its.end(), kind) == its.end()) continue;
    const bool on = (one[0x14] & 1) != 0;
    const auto [at, first] = at_.emplace(std::make_pair(place, kind), nodes_.size());
    if (first) nodes_.push_back({place, kind, lamp, DepthOf(place), on, false});
    else if (nodes_[at->second].on != on) nodes_[at->second].mixed = true;
  }
  return odd * 10 <= count;
}

std::optional<bool> LampTree::On(uint64_t key) const {
  const auto one = std::find_if(nodes_.begin(), nodes_.end(), [&](const Node& node) { return KeyOf(node) == key; });
  if (one == nodes_.end() || one->mixed) return std::nullopt;
  return one->on;
}

std::vector<LampsTold> LampTree::To(const std::map<uint64_t, bool>& to) {
  struct Goes {
    Node* node;
    bool on;
  };
  std::vector<Goes> goes;
  for (Node& node : nodes_) {
    const auto told = to.find(KeyOf(node));
    goes.push_back({&node, told == to.end() ? node.on : told->second});
  }
  // From the outermost in: what went along with one is put right after it.
  std::stable_sort(goes.begin(), goes.end(), [](const Goes& a, const Goes& b) { return a.node->depth < b.node->depth; });
  std::vector<LampsTold> calls;
  for (const Goes& one : goes) {
    if (one.node->mixed || one.node->on == one.on) continue;
    std::vector<Node*> along;
    for (Node& node : nodes_) {
      if (node.kind == one.node->kind && Inside(node.place, one.node->place)) along.push_back(&node);
    }
    // Some of them on and some off could not be put back.
    if (std::any_of(along.begin(), along.end(), [](const Node* node) { return node->mixed; })) continue;
    for (Node* node : along) node->on = one.on;
    calls.push_back({places_[one.node->place].name, kinds_[one.node->kind], one.on});
  }
  return calls;
}

bool LampTree::SeeOne(Node* node, const Read& read) {
  const std::optional<uint8_t> marks = read(node->lamp);
  if (!marks || node->mixed || node->on == ((*marks & 1) != 0)) return false;
  node->on = !node->on;
  return true;
}
bool LampTree::See(const Read& read) {
  bool another = false;
  for (Node& node : nodes_) another = SeeOne(&node, read) || another;
  return another;
}
bool LampTree::SeeNext(const Read& read) { return !nodes_.empty() && SeeOne(&nodes_[next_++ % nodes_.size()], read); }

bool LampTree::SwitchedMeanwhile(const Read& read) const {
  return std::any_of(nodes_.begin(), nodes_.end(), [&](const Node& node) {
    const std::optional<uint8_t> marks = read(node.lamp);
    return marks && node.on != ((*marks & 1) != 0);
  });
}
bool LampTree::some_on_some_off() const {
  return std::any_of(nodes_.begin(), nodes_.end(), [](const Node& node) { return node.mixed; });
}

// --- what the film has switched ---------------------------------------------------------------------------------------------------------

std::vector<LampsTold> FilmLamps::Film(const std::map<uint64_t, bool>& wanted, LampTree* tree) {
  for (auto& [key, held] : held_) {
    const std::optional<bool> now = tree->On(key);
    if (now && *now != held.told) held = {*now, *now};
  }
  for (const auto& [key, on] : wanted) {
    if (const std::optional<bool> now = tree->On(key)) held_.emplace(key, Held{*now, *now});
  }
  std::map<uint64_t, bool> to;
  for (const auto& [key, held] : held_) {
    const auto its = wanted.find(key);
    to[key] = its == wanted.end() ? held.was : its->second;
  }
  const std::vector<LampsTold> calls = tree->To(to);
  for (auto one = held_.begin(); one != held_.end();) {
    const std::optional<bool> now = tree->On(one->first);
    if (!now) {
      ++one;
      continue;
    }
    one->second.told = *now;
    one = one->second.told == one->second.was ? held_.erase(one) : std::next(one);
  }
  return calls;
}

std::vector<FurnitureTold> FilmFurniture::Film(int inside, bool built, const std::vector<FurnitureOn>& now, const std::vector<uint32_t>& recorded) {
  if (!built) return {};
  std::vector<uint32_t> sets = recorded;
  for (const FurnitureOn& one : now) sets.push_back(one.set);
  for (auto& [which, held] : held_) {
    if (which.first != inside) continue;
    sets.push_back(which.second);
    held.goes = false;
  }
  std::sort(sets.begin(), sets.end());
  sets.erase(std::unique(sets.begin(), sets.end()), sets.end());
  std::vector<FurnitureTold> calls;
  for (const uint32_t set : sets) {
    const auto its = std::find_if(now.begin(), now.end(), [&](const FurnitureOn& one) { return one.set == set; });
    const bool is = its != now.end(), wanted = std::find(recorded.begin(), recorded.end(), set) != recorded.end();
    auto held = held_.find({inside, set});
    if (is == wanted) {
      if (held == held_.end()) continue;
      if (held->second.was == wanted) held_.erase(held);
      else held->second.told = wanted, held->second.tries = 0;
      continue;
    }
    if (held == held_.end()) {
      if (is && !its->plain) continue;
      held = held_.emplace(std::make_pair(inside, set), Held{is, is ? its->how : uint8_t{0}, is, 0}).first;
    }
    Held& one = held->second;
    if (one.told != wanted) one.told = wanted, one.tries = 0;
    if (one.tries == kTries) continue;
    ++one.tries;
    calls.push_back({inside, set, wanted, one.was ? one.how : uint8_t{0}});
  }
  return calls;
}

std::vector<FurnitureTold> FilmFurniture::Back(int inside, const std::vector<FurnitureOn>& now) {
  std::vector<FurnitureTold> calls;
  for (auto one = held_.lower_bound({inside, 0}); one != held_.end() && one->first.first == inside;) {
    const uint32_t set = one->first.second;
    const bool is = std::any_of(now.begin(), now.end(), [&](const FurnitureOn& on) { return on.set == set; });
    if (is == one->second.was) {
      one = held_.erase(one);
      continue;
    }
    one->second.goes = true;
    calls.push_back({inside, set, one->second.was, one->second.how});
    ++one;
  }
  return calls;
}
void FilmFurniture::Gone(int inside) { held_.erase(held_.lower_bound({inside, 0}), held_.upper_bound({inside, kNone})); }

std::vector<int> FilmFurniture::insides(bool going) const {
  std::vector<int> all;
  for (const auto& [which, held] : held_) {
    if (going && !held.goes) continue;
    if (all.empty() || all.back() != which.first) all.push_back(which.first);
  }
  return all;
}

// --- what the recordings had ------------------------------------------------------------------------------------------------------------

RoomsWanted RoomsAt(const std::vector<WorldPlace>& places, int frame, int fps) {
  using Rank = std::tuple<int, int>;
  RoomsWanted all;
  all.from = std::numeric_limits<int>::min();
  all.until = std::numeric_limits<int>::max();
  const auto turns = [&](int at) {   // something is another from this frame on
    if (at <= frame) all.from = std::max(all.from, at);
    else all.until = std::min(all.until, at);
  };
  std::map<uint64_t, Rank> lamps;
  std::vector<Rank> insides;   // of each in all.insides
  for (const WorldPlace& place : places) {
    if (!place.kept) continue;
    const auto frame_of = [&](double seconds) { return place.from + static_cast<int>(std::lround(seconds * fps)); };
    const int end = frame_of(place.kept->seconds);
    turns(place.from);
    turns(end + 1);
    const Rank rank = place.from > frame ? Rank{0, -place.from} : end < frame ? Rank{1, end} : Rank{2, place.from};
    std::map<uint64_t, bool> its_lamps;
    for (const PlaceRecord::Change& seen : place.kept->lamps) {
      const int at = frame_of(seen.seconds);
      // The first word on it holds for the time before it too.
      if (its_lamps.emplace(seen.now.key, seen.now.on()).second) continue;
      turns(at);
      if (at <= frame) its_lamps[seen.now.key] = seen.now.on();
    }
    for (const auto& [key, on] : its_lamps) {
      const auto had = lamps.find(key);
      if (had != lamps.end() && rank < had->second) continue;
      lamps[key] = rank;
      all.lamps[key] = on;
    }
    std::vector<InsideSeen> its_insides;
    for (const PlaceRecord::Inside& seen : place.kept->insides) {
      if (seen.inside.name == 0 || !seen.inside.furniture_read) continue;
      const int at = frame_of(seen.seconds);
      const auto had = std::find_if(its_insides.begin(), its_insides.end(), [&](const InsideSeen& one) { return SameInside(one, seen.inside); });
      if (had == its_insides.end()) {
        its_insides.push_back(seen.inside);
        continue;
      }
      turns(at);
      if (at <= frame) *had = seen.inside;
    }
    for (const InsideSeen& one : its_insides) {
      const auto had = std::find_if(all.insides.begin(), all.insides.end(), [&](const InsideSeen& other) { return SameInside(one, other); });
      if (had == all.insides.end()) {
        all.insides.push_back(one);
        insides.push_back(rank);
      } else if (Rank& its = insides[static_cast<size_t>(had - all.insides.begin())]; !(rank < its)) {
        *had = one;
        its = rank;
      }
    }
  }
  return all;
}

std::vector<uint64_t> LampsIn(const std::vector<WorldPlace>& places) {
  std::vector<uint64_t> keys;
  for (const WorldPlace& place : places) {
    if (!place.kept) continue;
    for (const PlaceRecord::Change& seen : place.kept->lamps) keys.push_back(seen.now.key);
  }
  std::sort(keys.begin(), keys.end());
  keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
  return keys;
}

}  // namespace gta6d
