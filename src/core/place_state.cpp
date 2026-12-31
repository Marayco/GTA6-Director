#include "core/place_state.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>
#include <string_view>
#include <utility>

#include "core/recorded_sky.h"
#include "core/take_marks.h"
#include "core/world_doors.h"

namespace gta6d {
namespace {

constexpr size_t kGroupBytes = 0x20, kKeyAt = 0x10, kCountAt = 0x1C, kPiecesAt = 0x20, kStateAt = 0x28;
constexpr uint8_t kNoneHere = 0x80;       // in the byte a block has for each group
constexpr size_t kMostSets = 64;
constexpr double kMostSeconds = 1e6;
constexpr size_t kMostKeysSaid = 40;

template <typename T>
T At(const uint8_t* from) {
  T value;
  std::memcpy(&value, from, sizeof value);
  return value;
}

bool ByKey(const MapGroup& a, const MapGroup& b) { return a.key < b.key; }

int FramesOf(const WorldPlace& place, int fps) { return place.kept ? static_cast<int>(std::lround(place.kept->seconds * fps)) : 0; }

bool Any(const PlaceRecord& record) {
  return !(record.on.empty() && record.changes.empty() && record.insides.empty() && record.lamps.empty() &&
           record.timecycles.empty() && record.lamp_presets.empty());
}

// Of a take on an actor's track: it begins with its take, goes where `carry` has that frame, and is over when the take is gone.
using Carry = std::function<std::vector<int>(const std::vector<int>&)>;
std::vector<WorldPlace> Carried(const std::vector<WorldPlace>& places, int by, const Carry& carry) {
  std::vector<WorldPlace> out;
  for (const WorldPlace& was : places) {
    WorldPlace& one = out.emplace_back(was);
    if (!was.take || was.by != by) continue;
    one.from = carry({was.from}).front();
    if (one.from == kFrameGone) out.pop_back();
  }
  return out;
}

void Keep(Document* doc, std::vector<WorldPlace> now, const char* label, const char* gesture) {
  const std::vector<WorldPlace>& was = doc->shot().places;
  const auto same = [](const WorldPlace& a, const WorldPlace& b) { return a.by == b.by && a.take == b.take && a.from == b.from && a.kept == b.kept; };
  if (std::equal(was.begin(), was.end(), now.begin(), now.end(), same)) return;
  if (Shot* shot = doc->EditShot(label, gesture)) shot->places = std::move(now);
}

bool HasOfTake(const Document& doc, int by) {
  const std::vector<WorldPlace>& places = doc.shot().places;
  return by != 0 && std::any_of(places.begin(), places.end(), [&](const WorldPlace& one) { return one.take && one.by == by; });
}

// A group as the file has it: its key's 16 digits, and how it is.
std::string GroupText(const MapGroup& group) { return DoorIdText(group.key) + static_cast<char>('0' + group.state); }
bool GroupOf(std::string_view text, MapGroup* group) {
  if (text.size() != 17 || text[16] < '0' || text[16] > '0' + kGroupOff) return false;
  group->state = static_cast<uint8_t>(text[16] - '0');
  return DoorIdOf(text.substr(0, 16), &group->key);
}
std::vector<std::string_view> Words(std::string_view text) {
  std::vector<std::string_view> words;
  while (!text.empty()) {
    const size_t end = std::min(text.find(' '), text.size());
    if (end > 0) words.push_back(text.substr(0, end));
    text.remove_prefix(std::min(end + 1, text.size()));
  }
  return words;
}
bool ThousandthsOf(std::string_view text, double* seconds) {
  int64_t read = 0;
  if (text.empty() || text.size() > 10) return false;
  for (const char c : text) {
    if (c < '0' || c > '9') return false;
    read = read * 10 + (c - '0');
  }
  *seconds = static_cast<double>(read) / 1000;
  return true;
}
bool SecondsOf(const json::Value* value, double* seconds) {
  *seconds = value ? value->as_number(-1) : -1;
  return *seconds >= 0 && *seconds <= kMostSeconds;
}
const json::Value& Of(const json::Value& object, std::string_view key) {
  static const json::Value none;
  const json::Value* found = object.Find(key);
  return found ? *found : none;
}

bool ReadThree(const json::Value& value, float out[3]) {
  const std::vector<json::Value>& at = value.items();
  if (at.size() != 3) return false;
  for (size_t i = 0; i < 3; ++i) {
    out[i] = static_cast<float>(at[i].as_number(1e9));
    if (!(std::fabs(out[i]) < 1e6f)) return false;
  }
  return true;
}
json::Value Three(const float at[3]) {
  json::Value out = json::Value::Array();
  for (int i = 0; i < 3; ++i) out.Push(json::Value::Number(at[i]));
  return out;
}

bool ReadInside(const json::Value& value, PlaceRecord::Inside* out) {
  InsideSeen& inside = out->inside;
  out->who = Of(value, "who").as_string();
  if (!SecondsOf(value.Find("at"), &out->seconds) || out->who.empty() || out->who.size() > 16) return false;
  if (!value.Find("name")) return true;   // in none
  const std::vector<json::Value>& sets = Of(value, "furniture").items();
  inside.furniture_read = value.Find("furniture") != nullptr;
  if (!DoorIdOf(Of(value, "name").as_string(), &inside.name) || sets.size() > kMostSets) return false;
  if (!ReadThree(Of(value, "place"), inside.middle)) return false;
  // A film of before does not say where somebody was in it: the middle has to do.
  if (!value.Find("asked_at")) std::copy_n(inside.middle, 3, inside.asked_at);
  else if (!ReadThree(Of(value, "asked_at"), inside.asked_at)) return false;
  inside.reach = static_cast<float>(Of(value, "reach").as_number(-1));
  if (!(inside.reach >= 0 && inside.reach < 1e5f)) return false;
  inside.piece = std::max(-1, Of(value, "piece").as_int(-1));
  inside.state = std::clamp(Of(value, "state").as_int(0), 0, 255);
  inside.off = Of(value, "off").as_bool(false);
  for (const json::Value& set : sets) {
    const double hash = set.as_number(-1);
    if (!(hash >= 0 && hash <= 4294967295.0)) return false;
    inside.sets.push_back(static_cast<uint32_t>(hash));
  }
  std::sort(inside.sets.begin(), inside.sets.end());
  return true;
}

}  // namespace

// --- the game's table --------------------------------------------------------------------------------------------------------------------

bool CanBeGroupBlocks(uint32_t blocks) { return blocks != 0 && blocks <= kMostGroupBlocks && (blocks & (blocks - 1)) == 0; }

bool MapGroupsOf(const uint8_t* table, uint32_t blocks, std::vector<MapGroup>* places) {
  places->clear();
  if (!CanBeGroupBlocks(blocks)) return false;
  places->reserve(blocks * kGroupsInABlock);
  for (const uint8_t* block = table; block != table + blocks * kGroupBlockBytes; block += kGroupBlockBytes) {
    for (size_t i = 0; i < kGroupsInABlock; ++i) {
      MapGroup& group = places->emplace_back();
      if (block[i] & kNoneHere) continue;
      const uint8_t* its = block + i * kGroupBytes;
      group.key = At<uint64_t>(its + kKeyAt);
      group.state = its[kStateAt];
      if (block[i] == (group.key & 0x7F) && group.key != 0 && group.state <= kGroupOff) continue;
      places->clear();
      return false;
    }
  }
  return true;
}

GroupPieces PiecesOfGroup(const uint8_t* table, size_t place) {
  const uint8_t* block = table + place / kGroupsInABlock * kGroupBlockBytes;
  const size_t i = place % kGroupsInABlock;
  if (block[i] & kNoneHere) return {};
  const uint8_t* its = block + i * kGroupBytes;
  const GroupPieces pieces{At<uint64_t>(its + kPiecesAt), At<uint32_t>(its + kCountAt)};
  return pieces.at != 0 && pieces.count != 0 ? pieces : GroupPieces{};
}

std::vector<MapGroup> GroupChanges(const std::vector<MapGroup>& was, const std::vector<MapGroup>& now) {
  std::vector<MapGroup> before, after;
  const bool one_size = was.size() == now.size();
  for (size_t i = 0; i < std::max(was.size(), now.size()); ++i) {
    if (one_size && was[i].key == now[i].key && was[i].state == now[i].state) continue;
    if (i < was.size() && was[i].key != 0) before.push_back(was[i]);
    if (i < now.size() && now[i].key != 0) after.push_back(now[i]);
  }
  std::sort(before.begin(), before.end(), ByKey);
  std::sort(after.begin(), after.end(), ByKey);
  std::vector<MapGroup> changes;
  for (auto a = before.begin(), b = after.begin(); a != before.end() || b != after.end();) {
    if (b == after.end() || (a != before.end() && a->key < b->key)) {   // no longer in the table: off
      if (a->on()) changes.push_back({a->key, kGroupOff});
      ++a;
    } else if (a == before.end() || b->key < a->key) {
      if (b->on()) changes.push_back(*b);
      ++b;
    } else {
      if (a->state != b->state) changes.push_back(*b);
      ++a, ++b;
    }
  }
  return changes;
}

bool SameInside(const InsideSeen& a, const InsideSeen& b) {
  const auto near = [&](int i) { return std::fabs(a.middle[i] - b.middle[i]) < 1.0f; };
  return a.name == b.name && (a.name == 0 || (near(0) && near(1) && near(2)));
}
bool StandsAlike(const InsideSeen& a, const InsideSeen& b) { return SameInside(a, b) && a.off == b.off && a.sets == b.sets; }

std::string FurnitureText(const std::vector<uint32_t>& sets) {
  if (sets.empty()) return "no furniture of its own";
  std::string text = "furniture";
  for (const uint32_t set : sets) {
    char one[16];
    std::snprintf(one, sizeof one, " 0x%08x", set);
    text += one;
  }
  return text;
}

// --- the recorder -----------------------------------------------------------------------------------------------------------------------

std::shared_ptr<const PlaceRecord> PartOf(const std::shared_ptr<const PlaceRecord>& record, double from, double to) {
  if (!record || (from == 0 && to >= record->seconds)) return record;
  auto its = std::make_shared<PlaceRecord>();
  its->seconds = std::max(0.0, std::min(record->seconds, to) - from);
  its->on = record->on;
  for (const PlaceRecord::Change& change : record->changes) {
    if (change.seconds > to) continue;
    if (change.seconds > from) {
      its->changes.push_back({change.seconds - from, change.now});
      continue;
    }
    const auto at = std::lower_bound(its->on.begin(), its->on.end(), change.now, ByKey);
    const bool has = at != its->on.end() && at->key == change.now.key;
    if (has && change.now.on()) *at = change.now;
    else if (has) its->on.erase(at);
    else if (change.now.on()) its->on.insert(at, change.now);
  }
  std::vector<PlaceRecord::Inside>& insides = its->insides;
  for (const PlaceRecord::Inside& seen : record->insides) {
    if (seen.seconds > to) continue;
    // Of those before it only the last of each counts.
    const auto over = [&](const PlaceRecord::Inside& one) { return seen.seconds <= from && one.who == seen.who; };
    insides.erase(std::remove_if(insides.begin(), insides.end(), over), insides.end());
    insides.push_back({std::max(0.0, seen.seconds - from), seen.who, seen.inside});
  }
  std::vector<PlaceRecord::Change>& lamps = its->lamps;
  for (const PlaceRecord::Change& seen : record->lamps) {
    if (seen.seconds > to) continue;
    const auto over = [&](const PlaceRecord::Change& one) { return seen.seconds <= from && one.now.key == seen.now.key; };
    lamps.erase(std::remove_if(lamps.begin(), lamps.end(), over), lamps.end());
    lamps.push_back({std::max(0.0, seen.seconds - from), seen.now});
  }
  std::vector<PlaceRecord::TimecyclePoint>& timecycles = its->timecycles;
  for (const PlaceRecord::TimecyclePoint& seen : record->timecycles) {
    if (seen.seconds > to) continue;
    if (seen.seconds <= from) timecycles.clear();
    timecycles.push_back({std::max(0.0, seen.seconds - from), seen.hash, seen.strength});
  }
  std::vector<PlaceRecord::LampPresetPoint>& lamp_presets = its->lamp_presets;
  for (const PlaceRecord::LampPresetPoint& seen : record->lamp_presets) {
    if (seen.seconds > to) continue;
    const auto over = [&](const PlaceRecord::LampPresetPoint& one) { return seen.seconds <= from && one.target == seen.target; };
    lamp_presets.erase(std::remove_if(lamp_presets.begin(), lamp_presets.end(), over), lamp_presets.end());
    lamp_presets.push_back({std::max(0.0, seen.seconds - from), seen.target, seen.preset});
  }
  return its;
}
std::shared_ptr<const PlaceRecord> BegunLater(const std::shared_ptr<const PlaceRecord>& record, double seconds) {
  return PartOf(record, seconds, std::numeric_limits<double>::infinity());
}

void PlaceLog::Groups(double seconds, std::vector<MapGroup> places) {
  if (!std::exchange(looked_, true)) {   // what was on is picked out in the end: the tick that looks has little time
    first_ = std::move(places);
    return;
  }
  for (const MapGroup& now : GroupChanges(last_.empty() ? first_ : last_, places)) {
    if (kept_.changes.size() < kMostChanges) kept_.changes.push_back({seconds, now});
    else ++left_out_;
  }
  last_ = std::move(places);
}

void PlaceLog::Inside(double seconds, const std::string& who, const InsideSeen& inside) {
  const auto had = in_.find(who);
  // Where the furniture is not known this time, that is no change of it; where it was not until now, it is.
  if (had != in_.end() && SameInside(had->second, inside) && had->second.off == inside.off &&
      (!inside.furniture_read || (had->second.furniture_read && had->second.sets == inside.sets))) return;
  if (kept_.insides.size() >= kMostInsides) return;
  in_[who] = inside;
  kept_.insides.push_back({seconds, who, inside});
}

void PlaceLog::Lamps(double seconds, const std::vector<MapGroup>& lamps) {
  for (const MapGroup& one : lamps) {
    const auto had = lamps_.find(one.key);
    if ((had != lamps_.end() && had->second == one.state) || kept_.lamps.size() >= kMostLamps) continue;
    lamps_[one.key] = one.state;
    kept_.lamps.push_back({seconds, one});
  }
}

void PlaceLog::Timecycle(double seconds, uint32_t hash, float strength) {
  const float norm_strength = hash == 0 ? 1.0f : (std::isfinite(strength) ? strength : 1.0f);
  if (tc_seen_ && hash == tc_hash_ && (hash == 0 || std::fabs(norm_strength - tc_strength_) < 1e-4f)) return;
  if (kept_.timecycles.size() >= kMostTimecycles) return;
  tc_seen_ = true;
  tc_hash_ = hash;
  tc_strength_ = norm_strength;
  kept_.timecycles.push_back({seconds, hash, norm_strength});
}

void PlaceLog::LampPresets(double seconds, const std::vector<std::pair<uint32_t, uint32_t>>& active) {
  std::map<uint32_t, uint32_t> now;
  for (const auto& [target, preset] : active) {
    if (target != 0) now[target] = preset;
  }
  const bool had_prior = lamp_presets_seen_;
  if (!lamp_presets_seen_) {
    lamp_presets_seen_ = true;
    lamp_presets_first_ = seconds;
  }
  for (auto& [target, was] : lamp_presets_) {
    if (was == 0 || now.find(target) != now.end()) continue;
    if (kept_.lamp_presets.size() >= kMostLampPresets) break;
    was = 0;
    kept_.lamp_presets.push_back({seconds, target, 0});
  }
  for (const auto& [target, preset] : now) {
    const auto had = lamp_presets_.find(target);
    if (had != lamp_presets_.end() && had->second == preset) continue;
    // If earlier ticks already confirmed this target had no preset, anchor its pre-activation TOD state first.
    const bool needs_baseline = had == lamp_presets_.end() && had_prior && preset != 0 && seconds > lamp_presets_first_;
    if (kept_.lamp_presets.size() + (needs_baseline ? 2 : 1) > kMostLampPresets) continue;
    if (needs_baseline) {
      const auto at = std::upper_bound(kept_.lamp_presets.begin(), kept_.lamp_presets.end(), lamp_presets_first_,
                                       [](double t, const PlaceRecord::LampPresetPoint& pt) { return t < pt.seconds; });
      kept_.lamp_presets.insert(at, {lamp_presets_first_, target, 0});
    }
    lamp_presets_[target] = preset;
    kept_.lamp_presets.push_back({seconds, target, preset});
  }
}

PlaceRecord PlaceLog::Kept(double seconds) const {
  PlaceRecord kept = kept_;
  std::copy_if(first_.begin(), first_.end(), std::back_inserter(kept.on), [](const MapGroup& group) { return group.on(); });
  std::sort(kept.on.begin(), kept.on.end(), ByKey);
  kept.seconds = seconds;
  return kept;
}

// --- in the film -----------------------------------------------------------------------------------------------------------------------

bool HasPlace(const Shot& shot, const WorldPlace& place) {
  WorldSky as_sky;
  as_sky.by = place.by;
  as_sky.take = place.take;
  return place.kept && HasSky(shot, as_sky);
}

std::vector<WorldPlace> PlacesOf(const Shot& shot) {
  std::vector<WorldPlace> has;
  std::copy_if(shot.places.begin(), shot.places.end(), std::back_inserter(has), [&](const WorldPlace& one) { return HasPlace(shot, one); });
  return has;
}

std::vector<WorldPlace> PlacesAsTheyBreak(std::vector<WorldPlace> places, const std::vector<DoorBreak>& doors, int fps) {
  // Only what drives through: a door that is shot off leaves the front as it is.
  std::vector<double> breaks;
  for (const DoorBreak& one : doors) {
    if (one.push[0] != 0 || one.push[1] != 0 || one.push[2] != 0) breaks.push_back(one.frame / std::max(1, fps));
  }
  if (breaks.empty()) return places;
  for (WorldPlace& place : places) {
    if (!place.kept) continue;
    const double from = static_cast<double>(place.from) / std::max(1, fps);
    std::shared_ptr<PlaceRecord> sooner;
    for (size_t i = 0; i < place.kept->changes.size(); ++i) {
      const double at = from + place.kept->changes[i].seconds;
      const auto broke = std::find_if(breaks.begin(), breaks.end(), [&](double one) { return at > one + kFrontGoes && at <= one + kFrontStands; });
      if (broke == breaks.end()) continue;
      if (!sooner) sooner = std::make_shared<PlaceRecord>(*place.kept);
      sooner->changes[i].seconds = *broke + kFrontGoes - from;
    }
    if (!sooner) continue;
    std::stable_sort(sooner->changes.begin(), sooner->changes.end(), [](const PlaceRecord::Change& a, const PlaceRecord::Change& b) { return a.seconds < b.seconds; });
    place.kept = std::move(sooner);
  }
  return places;
}

bool PlacesMeet(const WorldPlace& a, const WorldPlace& b, int fps) {
  return a.kept && b.kept && a.from <= b.from + FramesOf(b, fps) && b.from <= a.from + FramesOf(a, fps);
}

bool PutPlace(std::vector<WorldPlace>* places, const WorldPlace& its, const std::function<bool(const WorldPlace&)>& over) {
  const size_t before = places->size();
  places->erase(std::remove_if(places->begin(), places->end(), over), places->end());
  const bool any = its.kept && Any(*its.kept);
  if (any) places->push_back(its);
  return any || places->size() != before;
}

void CarryPlaces(Document* doc, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, const char* label, const char* gesture) {
  if (!HasOfTake(*doc, by)) return;
  const int fps = std::max(1, doc->film().fps);
  Keep(doc, Carried(doc->shot().places, by, [&](const std::vector<int>& frames) { return CarryFrames(frames, was, now, fps); }), label, gesture);
}

void ShiftPlaces(Document* doc, int by, int frames, const char* label, const char* gesture) {
  if (!HasOfTake(*doc, by)) return;
  std::vector<WorldPlace> places = doc->shot().places;
  for (WorldPlace& one : places) one.from += one.take && one.by == by ? frames : 0;
  Keep(doc, std::move(places), label, gesture);
}

void AddPlaceOfTake(Document* doc, int actor, Walk take, int start, std::shared_ptr<const PlaceRecord> kept, const GaitTable& gaits,
                    const WalkRestart& restart, const char* label, const char* gesture) {
  const std::vector<Item>& items = doc->shot().items;
  const auto who = std::find_if(items.begin(), items.end(), [&](const Item& item) { return item.id == actor && item.kind == ItemKind::Actor; });
  if (who == items.end() || take.take.size() < 2) return;   // the take is not put there either
  const int fps = std::max(1, doc->film().fps);
  take.start = std::max(0, start);
  std::vector<WorldPlace> places = Carried(doc->shot().places, actor, [&](const std::vector<int>& frames) {
    return PlaceFrames(*who, frames, take, {}, fps, gaits, &restart);
  });
  const std::vector<int> begins = PlaceFrames(*who, {}, take, {0}, fps, gaits, &restart);
  const WorldPlace its{actor, true, begins.front(), PartOf(kept, 0, TakeSeconds(take.take))};
  if (its.from != kFrameGone) PutPlace(&places, its, [](const WorldPlace&) { return false; });
  Keep(doc, std::move(places), label, gesture);
}

void TrimPlaces(Shot* shot, int first, int end, int fps) {
  std::vector<WorldPlace> stay;
  for (WorldPlace one : shot->places) {
    if (!HasPlace(*shot, one) || one.from >= end || one.from + FramesOf(one, fps) <= first) continue;
    const double rate = std::max(1, fps);
    one.kept = PartOf(one.kept, std::max(0, first - one.from) / rate, (end - one.from) / rate);
    one.from = std::max(0, one.from - first);
    if (Any(*one.kept)) stay.push_back(std::move(one));
  }
  shot->places = std::move(stay);
}

json::Value PlaceValue(const Shot& shot, const WorldPlace& place) {
  using json::Value;
  Value out = Value::Object();
  WorldSky as_sky;
  as_sky.by = place.by;
  if (const int by = SkyBy(shot, as_sky)) out.Set("by", Value::Number(by));   // an item added later may get the number of one who is gone
  if (place.take) out.Set("take", Value::Bool(true));
  if (place.from != 0) out.Set("from", Value::Number(place.from));
  out.Set("seconds", Value::Number(place.kept->seconds));
  std::string on, changes, lamps;
  for (const MapGroup& group : place.kept->on) on += (on.empty() ? "" : " ") + GroupText(group);
  for (const auto& [from, text] : {std::make_pair(&place.kept->changes, &changes), std::make_pair(&place.kept->lamps, &lamps)}) {
    for (const PlaceRecord::Change& change : *from) {
      *text += (text->empty() ? "" : " ") + std::to_string(std::llround(change.seconds * 1000)) + " " + GroupText(change.now);
    }
  }
  if (!on.empty()) out.Set("groups_on", Value::String(std::move(on)));
  if (!changes.empty()) out.Set("groups_changed", Value::String(std::move(changes)));
  if (!lamps.empty()) out.Set("lamps", Value::String(std::move(lamps)));
  Value insides = Value::Array();
  for (const PlaceRecord::Inside& seen : place.kept->insides) {
    const InsideSeen& inside = seen.inside;
    Value one = Value::Object();
    one.Set("at", Value::Number(seen.seconds));
    one.Set("who", Value::String(seen.who));
    if (inside.name != 0) {
      one.Set("name", Value::String(DoorIdText(inside.name)));
      one.Set("place", Three(inside.middle));
      one.Set("asked_at", Three(inside.asked_at));
      one.Set("reach", Value::Number(inside.reach));
      one.Set("piece", Value::Number(inside.piece));
      one.Set("state", Value::Number(inside.state));
      if (inside.off) one.Set("off", Value::Bool(true));
      Value sets = Value::Array();
      for (const uint32_t set : inside.sets) sets.Push(Value::Number(set));
      if (inside.furniture_read) one.Set("furniture", std::move(sets));
    }
    insides.Push(std::move(one));
  }
  if (!insides.items().empty()) out.Set("insides", std::move(insides));
  if (!place.kept->timecycles.empty()) {
    Value tc = Value::Array();
    for (const PlaceRecord::TimecyclePoint& pt : place.kept->timecycles) {
      Value row = Value::Array();
      row.Push(Value::Number(pt.seconds));
      row.Push(Value::Number(pt.hash));
      row.Push(Value::Number(pt.strength));
      tc.Push(std::move(row));
    }
    out.Set("timecycles", std::move(tc));
  }
  if (!place.kept->lamp_presets.empty()) {
    Value presets = Value::Array();
    for (const PlaceRecord::LampPresetPoint& pt : place.kept->lamp_presets) {
      Value row = Value::Array();
      row.Push(Value::Number(pt.seconds));
      row.Push(Value::Number(pt.target));
      row.Push(Value::Number(pt.preset));
      presets.Push(std::move(row));
    }
    out.Set("lamp_presets", std::move(presets));
  }
  return out;
}

bool ReadPlace(const json::Value& value, const Shot& shot, WorldPlace* place) {
  PlaceRecord record;
  place->by = std::max(0, Of(value, "by").as_int(0));
  place->take = Of(value, "take").as_bool(false);
  place->from = Of(value, "from").as_int(0);
  if (std::abs(static_cast<int64_t>(place->from)) > 100000000 || !SecondsOf(value.Find("seconds"), &record.seconds)) return false;
  const std::vector<std::string_view> on = Words(Of(value, "groups_on").as_string());
  if (on.size() > kMostGroupBlocks * kGroupsInABlock) return false;
  for (const std::string_view word : on) {
    MapGroup group;
    if (!GroupOf(word, &group) || !group.on() || (!record.on.empty() && !(record.on.back().key < group.key))) return false;
    record.on.push_back(group);
  }
  static_assert(PlaceLog::kMostLamps == PlaceLog::kMostChanges);
  for (const auto& [key, to] : {std::make_pair("groups_changed", &record.changes), std::make_pair("lamps", &record.lamps)}) {
    const std::vector<std::string_view> changed = Words(Of(value, key).as_string());
    if (changed.size() % 2 != 0 || changed.size() > PlaceLog::kMostChanges * 2) return false;
    for (size_t i = 0; i < changed.size(); i += 2) {
      PlaceRecord::Change change;
      if (!ThousandthsOf(changed[i], &change.seconds) || !GroupOf(changed[i + 1], &change.now)) return false;
      if (!to->empty() && change.seconds < to->back().seconds) return false;
      to->push_back(change);
    }
  }
  for (const json::Value& entry : Of(value, "insides").items()) {
    // One that cannot be read goes alone.
    PlaceRecord::Inside seen;
    if (record.insides.size() < PlaceLog::kMostInsides && ReadInside(entry, &seen)) record.insides.push_back(std::move(seen));
    else ++record.unread;
  }
  if (const json::Value* tc = value.Find("timecycles")) {
    if (!tc->is_array() || tc->items().size() > PlaceLog::kMostTimecycles) return false;
    for (const json::Value& entry : tc->items()) {
      const std::vector<json::Value>& row = entry.items();
      if (row.size() != 3) return false;
      PlaceRecord::TimecyclePoint pt;
      const double hash = row[1].as_number(-1), strength = row[2].as_number(-1);
      if (!SecondsOf(&row[0], &pt.seconds) || !(hash >= 0 && hash <= 4294967295.0 && std::floor(hash) == hash) ||
          !(std::isfinite(strength) && strength >= 0.0 && strength <= 100.0)) return false;
      if (!record.timecycles.empty() && pt.seconds < record.timecycles.back().seconds) return false;
      pt.hash = static_cast<uint32_t>(hash);
      pt.strength = static_cast<float>(strength);
      record.timecycles.push_back(pt);
    }
  }
  if (const json::Value* presets = value.Find("lamp_presets")) {
    if (!presets->is_array() || presets->items().size() > PlaceLog::kMostLampPresets) return false;
    for (const json::Value& entry : presets->items()) {
      const std::vector<json::Value>& row = entry.items();
      if (row.size() != 3) return false;
      PlaceRecord::LampPresetPoint pt;
      const double target = row[1].as_number(-1), preset = row[2].as_number(-1);
      if (!SecondsOf(&row[0], &pt.seconds) || !(target >= 1 && target <= 4294967295.0 && std::floor(target) == target) ||
          !(preset >= 0 && preset <= 4294967295.0 && std::floor(preset) == preset)) return false;
      if (!record.lamp_presets.empty() && pt.seconds < record.lamp_presets.back().seconds) return false;
      pt.target = static_cast<uint32_t>(target);
      pt.preset = static_cast<uint32_t>(preset);
      record.lamp_presets.push_back(pt);
    }
  }
  if (!Any(record)) return false;
  place->kept = std::make_shared<const PlaceRecord>(std::move(record));
  WorldSky as_sky;
  as_sky.by = place->by;
  place->by = SkyBy(shot, as_sky);
  return HasPlace(shot, *place);
}

// --- against the game as it is now ----------------------------------------------------------------------------------------------------

GroupsCompared::GroupsCompared(const std::vector<MapGroup>& now) {
  for (const MapGroup& group : now) {
    if (group.on()) here_.push_back(group.key);
  }
  std::sort(here_.begin(), here_.end());
  was_on_.resize(here_.size());
}

void GroupsCompared::Add(const PlaceRecord& recorded) {
  std::vector<uint64_t> off;
  const auto one = [&](std::vector<uint64_t>::iterator at, uint64_t key) {
    if (at != here_.end() && *at == key) was_on_[static_cast<size_t>(at - here_.begin())] = 1;
    else off.push_back(key);
  };
  auto at = here_.begin();
  for (const MapGroup& group : recorded.on) {   // by their keys, as those here
    while (at != here_.end() && *at < group.key) ++at;
    one(at, group.key);
  }
  for (const PlaceRecord::Change& change : recorded.changes) {
    if (change.now.on()) one(std::lower_bound(here_.begin(), here_.end(), change.now.key), change.now.key);
  }
  if (off.empty()) return;
  std::sort(off.begin(), off.end());
  off.erase(std::unique(off.begin(), off.end()), off.end());
  std::vector<uint64_t> all;
  std::set_union(off_now_.begin(), off_now_.end(), off.begin(), off.end(), std::back_inserter(all));
  off_now_ = std::move(all);
}

GroupsApart GroupsCompared::Apart() const {
  GroupsApart apart{off_now_, {}};
  for (size_t i = 0; i < here_.size(); ++i) {
    if (!was_on_[i]) apart.on_now.push_back(here_[i]);
  }
  return apart;
}

bool InsideRecordedAt(const std::vector<WorldPlace>& places, const float place[3], float was_at[3]) {
  const auto away = [&](const float at[3]) { return std::hypot(at[0] - place[0], at[1] - place[1], at[2] - place[2]); };
  const InsideSeen* near = nullptr;
  for (const WorldPlace& one : places) {
    for (const PlaceRecord::Inside& seen : one.kept->insides) {
      const InsideSeen& inside = seen.inside;
      if (inside.name == 0 || inside.off || away(inside.middle) > inside.reach) continue;
      if (!near || away(inside.asked_at) < away(near->asked_at)) near = &inside;
    }
  }
  if (near) std::copy_n(near->asked_at, 3, was_at);
  return near != nullptr;
}

GroupsApart GroupsApartFrom(const std::vector<WorldPlace>& places, const std::vector<MapGroup>& now) {
  GroupsCompared compared(now);
  for (const WorldPlace& place : places) compared.Add(*place.kept);
  return compared.Apart();
}

std::vector<uint32_t> PiecesIn(const std::vector<WorldPlace>& places) {
  std::vector<uint32_t> pieces;
  for (const WorldPlace& place : places) {
    for (const PlaceRecord::Inside& seen : place.kept->insides) {
      if (seen.inside.name != 0 && seen.inside.piece >= 0) pieces.push_back(static_cast<uint32_t>(seen.inside.piece));
    }
  }
  std::sort(pieces.begin(), pieces.end());
  pieces.erase(std::unique(pieces.begin(), pieces.end()), pieces.end());
  return pieces;
}

std::string GroupsApartText(const GroupsApart& apart, const std::vector<uint64_t>& holders) {
  const auto holds = [&](uint64_t key) { return std::binary_search(holders.begin(), holders.end(), key); };
  size_t held = 0, said = 0;
  std::string these;
  for (const bool holding : {true, false}) {
    for (const auto& [keys, sign] : {std::make_pair(&apart.off_now, '-'), std::make_pair(&apart.on_now, '+')}) {
      for (const uint64_t key : *keys) {
        if (holds(key) != holding) continue;
        held += holding;
        if (said == kMostKeysSaid) continue;
        ++said;
        char one[24];
        std::snprintf(one, sizeof one, " %c%llx%s", sign, static_cast<unsigned long long>(key), holding ? "*" : "");
        these += one;
      }
    }
  }
  char counts[200];
  std::snprintf(counts, sizeof counts,
                "%zu groups of map pieces were on in the recording and are off now, %zu the other way round, %zu of them hold pieces of insides this film is in",
                apart.off_now.size(), apart.on_now.size(), held);
  return counts + (said > 0 ? ":" + these : std::string());
}

std::string AsRecordedText(const std::vector<WorldPlace>& places, const float place[3], const InsideSeen& here,
                           const std::function<InsideSeen(const float place[3])>& stands) {
  constexpr size_t kMostAsked = 4;
  const auto away = [&](const float at[3]) { return std::hypot(at[0] - place[0], at[1] - place[1], at[2] - place[2]); };
  // The same one, and of its furniture there is nothing to say.
  const auto unknown = [](const InsideSeen& a, const InsideSeen& b) {
    return SameInside(a, b) && a.off == b.off && !(a.furniture_read && b.furniture_read);
  };
  const InsideSeen* of_here = nullptr;
  std::vector<const InsideSeen*> near;
  for (const WorldPlace& one : places) {
    for (const PlaceRecord::Inside& seen : one.kept->insides) {
      const InsideSeen& inside = seen.inside;
      if (inside.name == 0 || unknown(inside, here)) continue;
      if (StandsAlike(inside, here)) return ", as in the recording";
      if (SameInside(inside, here)) of_here = &inside;
      else if (away(inside.middle) <= inside.reach) near.push_back(&inside);
    }
  }
  const auto with = [](const InsideSeen& one) { return "with " + FurnitureText(one.sets) + (one.off ? ", switched off" : ""); };
  if (of_here) return "; the recording had it " + with(*of_here) + (here.off && !of_here->off ? ", switched on" : "");
  // One the recordings had now so and now otherwise is as it was when it stands like one of the two.
  std::stable_sort(near.begin(), near.end(), [&](const InsideSeen* a, const InsideSeen* b) { return away(a->asked_at) < away(b->asked_at); });
  for (size_t asked = 0; !near.empty() && asked < kMostAsked; ++asked) {
    const InsideSeen& then = *near.front();
    const InsideSeen now = stands(then.asked_at);
    if (std::none_of(near.begin(), near.end(), [&](const InsideSeen* one) { return StandsAlike(*one, now) || unknown(*one, now); })) {
      char metres[32];
      std::snprintf(metres, sizeof metres, ", %.0f m from here, ", away(then.asked_at));
      return "; the recording was in " + DoorIdText(then.name) + metres + with(then) + ": " +
             (now.name == 0             ? "there is none now"
              : !SameInside(then, now)  ? "now " + DoorIdText(now.name) + " is there"
              : now.off != then.off     ? std::string(now.off ? "it is switched off now" : "it is switched on now")
                                        : "it has " + FurnitureText(now.sets) + " now");
    }
    near.erase(std::remove_if(near.begin(), near.end(), [&](const InsideSeen* one) { return SameInside(*one, then); }), near.end());
  }
  return {};
}

}  // namespace gta6d
