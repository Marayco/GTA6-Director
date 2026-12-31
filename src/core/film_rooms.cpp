#include "core/film_rooms.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <set>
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

float NormStrength(uint32_t hash, float strength) {
  return hash == 0 ? 1.0f : (std::isfinite(strength) ? strength : 1.0f);
}

bool SameTimecycle(uint32_t a_hash, float a_strength, uint32_t b_hash, float b_strength) {
  if (a_hash != b_hash) return false;
  return a_hash == 0 || std::fabs(a_strength - b_strength) < 1e-4f;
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

std::vector<MapGroupTold> FilmMapGroups::Film(bool has_recording, const std::vector<uint64_t>& wanted_on, const std::vector<MapGroup>& now) {
  if (!has_recording) return Back(now);
  std::vector<uint64_t> now_on;
  now_on.reserve(now.size());
  for (const MapGroup& group : now) {
    if (group.shown()) now_on.push_back(group.key);
  }
  std::sort(now_on.begin(), now_on.end());
  now_on.erase(std::unique(now_on.begin(), now_on.end()), now_on.end());

  std::vector<uint64_t> wanted_sorted;
  const std::vector<uint64_t>* wanted = &wanted_on;
  if (!std::is_sorted(wanted_on.begin(), wanted_on.end())) {
    wanted_sorted = wanted_on;
    std::sort(wanted_sorted.begin(), wanted_sorted.end());
    wanted = &wanted_sorted;
  }

  std::vector<uint64_t> keys;
  keys.reserve(now_on.size() + wanted->size() + held_.size());
  keys.insert(keys.end(), now_on.begin(), now_on.end());
  for (const uint64_t key : *wanted) {
    if (key != 0) keys.push_back(key);
  }
  for (const auto& entry : held_) {
    if (entry.first != 0) keys.push_back(entry.first);
  }
  std::sort(keys.begin(), keys.end());
  keys.erase(std::unique(keys.begin(), keys.end()), keys.end());

  std::vector<MapGroupTold> calls;
  for (const uint64_t key : keys) {
    const bool is = std::binary_search(now_on.begin(), now_on.end(), key);
    const bool want = std::binary_search(wanted->begin(), wanted->end(), key);
    auto held = held_.find(key);
    if (is == want) {
      if (held == held_.end()) continue;
      if (held->second.was == want) held_.erase(held);
      else held->second.told = want, held->second.tries = 0;
      continue;
    }
    if (held == held_.end()) {
      if (held_.size() >= kMostGroupsSwitched) continue;
      held = held_.emplace(key, Held{is, is, 0}).first;
    }
    Held& one = held->second;
    if (one.told != want) one.told = want, one.tries = 0;
    if (one.tries >= kTries) continue;
    ++one.tries;
    calls.push_back({key, want});
  }
  return calls;
}

std::vector<MapGroupTold> FilmMapGroups::Back(const std::vector<MapGroup>& now) {
  std::vector<uint64_t> now_on;
  now_on.reserve(now.size());
  for (const MapGroup& group : now) {
    if (group.shown()) now_on.push_back(group.key);
  }
  std::sort(now_on.begin(), now_on.end());
  now_on.erase(std::unique(now_on.begin(), now_on.end()), now_on.end());

  std::vector<MapGroupTold> calls;
  for (auto it = held_.begin(); it != held_.end();) {
    const bool is_now = std::binary_search(now_on.begin(), now_on.end(), it->first);
    if (is_now == it->second.was) {
      it = held_.erase(it);
      continue;
    }
    Held& one = it->second;
    if (one.told != one.was) one.told = one.was, one.tries = 0;
    if (one.tries < kTries) {
      ++one.tries;
      calls.push_back({it->first, one.was});
    }
    ++it;
  }
  return calls;
}

void FilmTimecycle::Left(uint32_t was_hash, float was_strength, uint32_t told_hash, float told_strength) {
  held_ = true;
  was_hash_ = was_hash;
  was_strength_ = NormStrength(was_hash, was_strength);
  told_hash_ = told_hash;
  told_strength_ = NormStrength(told_hash, told_strength);
  tries_ = 0;
}

TimecycleTold FilmTimecycle::Film(bool has_recording, uint32_t wanted_hash, float wanted_strength, uint32_t now_hash, float now_strength) {
  const float norm_now = NormStrength(now_hash, now_strength);
  if (!has_recording) return Back(now_hash, norm_now);
  const float norm_wanted = NormStrength(wanted_hash, wanted_strength);
  if (SameTimecycle(now_hash, norm_now, wanted_hash, norm_wanted)) {
    if (!held_) return {};
    if (SameTimecycle(was_hash_, was_strength_, wanted_hash, norm_wanted)) {
      held_ = false;
      tries_ = 0;
    } else {
      told_hash_ = wanted_hash;
      told_strength_ = norm_wanted;
      tries_ = 0;
    }
    return {};
  }
  if (!held_) {
    held_ = true;
    was_hash_ = now_hash;
    was_strength_ = norm_now;
    told_hash_ = now_hash;
    told_strength_ = norm_now;
    tries_ = 0;
  }
  if (!SameTimecycle(told_hash_, told_strength_, wanted_hash, norm_wanted)) {
    told_hash_ = wanted_hash;
    told_strength_ = norm_wanted;
    tries_ = 0;
  }
  if (tries_ >= kTries) return {};
  ++tries_;
  if (wanted_hash == 0) return {TimecycleTold::Action::Clear, 0, 1.0f};
  return {TimecycleTold::Action::Set, wanted_hash, norm_wanted};
}

TimecycleTold FilmTimecycle::Back(uint32_t now_hash, float now_strength) {
  if (!held_) return {};
  const float norm_now = NormStrength(now_hash, now_strength);
  if (SameTimecycle(now_hash, norm_now, was_hash_, was_strength_)) {
    held_ = false;
    tries_ = 0;
    return {};
  }
  if (!SameTimecycle(told_hash_, told_strength_, was_hash_, was_strength_)) {
    told_hash_ = was_hash_;
    told_strength_ = was_strength_;
    tries_ = 0;
  }
  if (tries_ >= kTries) return {};
  ++tries_;
  if (was_hash_ == 0) return {TimecycleTold::Action::Clear, 0, 1.0f};
  return {TimecycleTold::Action::Set, was_hash_, was_strength_};
}

std::vector<LampPresetTold> FilmLampPresets::Film(const std::map<uint32_t, uint32_t>& wanted, const std::map<uint32_t, uint32_t>& now) {
  std::set<uint32_t> targets;
  for (const auto& [target, preset] : wanted) {
    if (target != 0) targets.insert(target);
  }
  for (const auto& [target, held] : held_) {
    if (target != 0) targets.insert(target);
  }
  const auto preset_in = [](const std::map<uint32_t, uint32_t>& m, uint32_t target) -> uint32_t {
    const auto it = m.find(target);
    return it == m.end() ? 0u : it->second;
  };
  std::vector<LampPresetTold> calls;
  for (const uint32_t target : targets) {
    const uint32_t is = preset_in(now, target);
    auto held = held_.find(target);
    const auto want_it = wanted.find(target);
    const uint32_t want = want_it != wanted.end() ? want_it->second : held->second.was;
    if (is == want) {
      if (held == held_.end()) continue;
      if (held->second.was == want) held_.erase(held);
      else held->second.told = want, held->second.tries = 0;
      continue;
    }
    if (held == held_.end()) held = held_.emplace(target, Held{is, is, 0}).first;
    Held& one = held->second;
    if (one.told != want) one.told = want, one.tries = 0;
    if (one.tries >= kTries) continue;
    ++one.tries;
    calls.push_back({target, want, want == 0});
  }
  return calls;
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
  std::map<uint32_t, Rank> lamp_presets;
  std::vector<Rank> insides;   // of each in all.insides
  const WorldPlace* group_place = nullptr;
  Rank group_rank{};
  const WorldPlace* tc_place = nullptr;
  Rank tc_rank{};
  for (const WorldPlace& place : places) {
    if (!place.kept) continue;
    const auto frame_of = [&](double seconds) { return place.from + static_cast<int>(std::lround(seconds * fps)); };
    const int end = frame_of(place.kept->seconds);
    turns(place.from);
    turns(end + 1);
    const Rank rank = place.from > frame ? Rank{0, -place.from} : end < frame ? Rank{1, end} : Rank{2, place.from};
    if (!place.kept->on.empty() && (!group_place || !(rank < group_rank))) {
      group_place = &place;
      group_rank = rank;
    }
    if (!place.kept->timecycles.empty() && (!tc_place || !(rank < tc_rank))) {
      tc_place = &place;
      tc_rank = rank;
    }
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
    std::map<uint32_t, uint32_t> its_presets;
    for (const PlaceRecord::LampPresetPoint& seen : place.kept->lamp_presets) {
      if (seen.target == 0) continue;
      const int at = frame_of(seen.seconds);
      // The first word on it holds for the time before it too.
      if (its_presets.emplace(seen.target, seen.preset).second) continue;
      turns(at);
      if (at <= frame) its_presets[seen.target] = seen.preset;
    }
    for (const auto& [target, preset] : its_presets) {
      const auto had = lamp_presets.find(target);
      if (had != lamp_presets.end() && rank < had->second) continue;
      lamp_presets[target] = rank;
      all.lamp_presets[target] = preset;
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
  if (group_place && group_place->kept) {
    const auto frame_of = [&](double seconds) { return group_place->from + static_cast<int>(std::lround(seconds * fps)); };
    std::set<uint64_t> on;
    for (const MapGroup& g : group_place->kept->on) {
      if (g.shown()) on.insert(g.key);
    }
    for (const PlaceRecord::Change& ch : group_place->kept->changes) {
      if (ch.now.key == 0) continue;
      const int at = frame_of(ch.seconds);
      turns(at);
      if (at <= frame) {
        if (ch.now.shown()) on.insert(ch.now.key);
        else on.erase(ch.now.key);
      }
    }
    all.has_map_groups = true;
    all.map_groups_on.assign(on.begin(), on.end());
    std::set<uint64_t> changed;
    for (const PlaceRecord::Change& ch : group_place->kept->changes) {
      if (ch.now.key != 0) changed.insert(ch.now.key);
    }
    all.map_groups_changed.assign(changed.begin(), changed.end());
  }
  if (tc_place && tc_place->kept && !tc_place->kept->timecycles.empty()) {
    const auto frame_of = [&](double seconds) { return tc_place->from + static_cast<int>(std::lround(seconds * fps)); };
    const std::vector<PlaceRecord::TimecyclePoint>& pts = tc_place->kept->timecycles;
    PlaceRecord::TimecyclePoint current = pts.front();
    for (size_t i = 1; i < pts.size(); ++i) {
      const int at = frame_of(pts[i].seconds);
      turns(at);
      if (at <= frame) current = pts[i];
    }
    all.has_timecycle = true;
    all.timecycle_hash = current.hash;
    all.timecycle_strength = NormStrength(current.hash, current.strength);
  }
  return all;
}

void TellFirst(std::vector<MapGroupTold>* calls, const std::vector<uint64_t>& changed) {
  const auto rank = [&](const MapGroupTold& one) { return (one.on ? 2 : 0) + (std::binary_search(changed.begin(), changed.end(), one.key) ? 0 : 1); };
  std::stable_sort(calls->begin(), calls->end(), [&](const MapGroupTold& a, const MapGroupTold& b) { return rank(a) < rank(b); });
}

std::vector<uint64_t> OfTheScene(const std::vector<uint64_t>& wanted_on, const std::vector<MapGroup>& now, const std::function<bool(uint64_t)>& of_scene) {
  std::set<uint64_t> on(wanted_on.begin(), wanted_on.end()), is_on;
  for (const MapGroup& one : now) {
    if (one.shown()) is_on.insert(one.key);
  }
  for (const uint64_t key : is_on) {
    if (!on.count(key) && !of_scene(key)) on.insert(key);
  }
  for (const uint64_t key : wanted_on) {
    if (!is_on.count(key) && !of_scene(key)) on.erase(key);
  }
  return {on.begin(), on.end()};
}

bool AnyWithin(const std::vector<PieceBox>& boxes, const float place[3], float metres) {
  return std::any_of(boxes.begin(), boxes.end(), [&](const PieceBox& box) {
    double far = 0;
    for (int i = 0; i < 3; ++i) {
      const double d = std::max(0.0, std::fabs(static_cast<double>(place[i]) - box.middle[i]) - box.half[i]);
      far += d * d;
    }
    return far <= static_cast<double>(metres) * metres;
  });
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
