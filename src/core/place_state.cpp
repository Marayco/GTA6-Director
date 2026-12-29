#include "core/place_state.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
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

// Of a take on an actor's track: its moments go where `carry` has them, and it begins as far before the first that is left as it did.
// One with none left is over. The last quarter is not asked: the recording ran on a little after the take's last moment, and what
// is after that belongs to no take and stays.
using Carry = std::function<std::vector<int>(const std::vector<int>&)>;
std::vector<WorldPlace> Carried(const std::vector<WorldPlace>& places, int by, int fps, const Carry& carry) {
  std::vector<WorldPlace> out;
  for (const WorldPlace& was : places) {
    WorldPlace& one = out.emplace_back(was);
    if (!was.take || was.by != by || !was.kept) continue;
    std::vector<int> frames;
    const int every = std::max(1, fps / 4), last = FramesOf(was, fps) * 3 / 4;
    for (int frame = 0; frame <= last; frame += every) frames.push_back(was.from + frame);
    const std::vector<int> now = carry(frames);
    const size_t left = static_cast<size_t>(std::find_if(now.begin(), now.end(), [](int frame) { return frame != kFrameGone; }) - now.begin());
    if (left == now.size()) out.pop_back();
    else one.from = now[left] - (frames[left] - was.from);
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

bool ReadInside(const json::Value& value, PlaceRecord::Inside* out) {
  InsideSeen& inside = out->inside;
  out->who = Of(value, "who").as_string();
  if (!SecondsOf(value.Find("at"), &out->seconds) || out->who.empty() || out->who.size() > 16) return false;
  if (!value.Find("name")) return true;   // in none
  const std::vector<json::Value>&place = Of(value, "place").items(), &sets = Of(value, "furniture").items();
  if (!DoorIdOf(Of(value, "name").as_string(), &inside.name) || place.size() != 3 || sets.size() > kMostSets) return false;
  for (int i = 0; i < 3; ++i) {
    inside.middle[i] = static_cast<float>(place[static_cast<size_t>(i)].as_number(1e9));
    if (!(std::fabs(inside.middle[i]) < 1e6f)) return false;
  }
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

bool StandsAlike(const InsideSeen& a, const InsideSeen& b) {
  const auto near = [&](int i) { return std::fabs(a.middle[i] - b.middle[i]) < 1.0f; };
  return a.name == b.name && a.off == b.off && a.sets == b.sets && (a.name == 0 || (near(0) && near(1) && near(2)));
}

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

std::shared_ptr<const PlaceRecord> BegunLater(const std::shared_ptr<const PlaceRecord>& record, double seconds) {
  if (!record) return nullptr;
  auto its = std::make_shared<PlaceRecord>(*record);
  const auto later = [&](double* one) { *one = std::max(0.0, *one - seconds); };
  later(&its->seconds);
  for (PlaceRecord::Change& change : its->changes) later(&change.seconds);
  for (PlaceRecord::Inside& inside : its->insides) later(&inside.seconds);
  return its;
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
  if (had != in_.end() && StandsAlike(had->second, inside)) return;
  if (kept_.insides.size() >= kMostInsides) return;
  in_[who] = inside;
  kept_.insides.push_back({seconds, who, inside});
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

bool PlacesMeet(const WorldPlace& a, const WorldPlace& b, int fps) {
  return a.kept && b.kept && a.from <= b.from + FramesOf(b, fps) && b.from <= a.from + FramesOf(a, fps);
}

bool PutPlace(std::vector<WorldPlace>* places, const WorldPlace& its, const std::function<bool(const WorldPlace&)>& over) {
  const size_t before = places->size();
  places->erase(std::remove_if(places->begin(), places->end(), over), places->end());
  const bool any = its.kept && !(its.kept->on.empty() && its.kept->changes.empty() && its.kept->insides.empty());
  if (any) places->push_back(its);
  return any || places->size() != before;
}

void CarryPlaces(Document* doc, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, const char* label, const char* gesture) {
  if (!HasOfTake(*doc, by)) return;
  const int fps = std::max(1, doc->film().fps);
  Keep(doc, Carried(doc->shot().places, by, fps, [&](const std::vector<int>& frames) { return CarryFrames(frames, was, now, fps); }), label, gesture);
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
  std::vector<WorldPlace> places = Carried(doc->shot().places, actor, fps, [&](const std::vector<int>& frames) {
    return PlaceFrames(*who, frames, take, {}, fps, gaits, &restart);
  });
  const std::vector<int> begins = PlaceFrames(*who, {}, take, {0}, fps, gaits, &restart);
  if (!begins.empty() && begins[0] != kFrameGone) PutPlace(&places, {actor, true, begins[0], std::move(kept)}, [](const WorldPlace&) { return false; });
  Keep(doc, std::move(places), label, gesture);
}

void TrimPlaces(Shot* shot, int first, int end, int fps) {
  std::vector<WorldPlace> stay;
  for (WorldPlace one : shot->places) {
    if (!HasPlace(*shot, one) || one.from >= end || one.from + FramesOf(one, fps) < first) continue;
    one.from -= first;
    stay.push_back(std::move(one));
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
  std::string on, changes;
  for (const MapGroup& group : place.kept->on) on += (on.empty() ? "" : " ") + GroupText(group);
  for (const PlaceRecord::Change& change : place.kept->changes) {
    changes += (changes.empty() ? "" : " ") + std::to_string(std::llround(change.seconds * 1000)) + " " + GroupText(change.now);
  }
  if (!on.empty()) out.Set("groups_on", Value::String(std::move(on)));
  if (!changes.empty()) out.Set("groups_changed", Value::String(std::move(changes)));
  Value insides = Value::Array();
  for (const PlaceRecord::Inside& seen : place.kept->insides) {
    const InsideSeen& inside = seen.inside;
    Value one = Value::Object();
    one.Set("at", Value::Number(seen.seconds));
    one.Set("who", Value::String(seen.who));
    if (inside.name != 0) {
      one.Set("name", Value::String(DoorIdText(inside.name)));
      Value middle = Value::Array();
      for (const float at : inside.middle) middle.Push(Value::Number(at));
      one.Set("place", std::move(middle));
      one.Set("reach", Value::Number(inside.reach));
      one.Set("piece", Value::Number(inside.piece));
      one.Set("state", Value::Number(inside.state));
      if (inside.off) one.Set("off", Value::Bool(true));
      Value sets = Value::Array();
      for (const uint32_t set : inside.sets) sets.Push(Value::Number(set));
      if (!inside.sets.empty()) one.Set("furniture", std::move(sets));
    }
    insides.Push(std::move(one));
  }
  if (!insides.items().empty()) out.Set("insides", std::move(insides));
  return out;
}

bool ReadPlace(const json::Value& value, const Shot& shot, WorldPlace* place) {
  PlaceRecord record;
  place->by = std::max(0, Of(value, "by").as_int(0));
  place->take = Of(value, "take").as_bool(false);
  place->from = Of(value, "from").as_int(0);
  if (std::abs(static_cast<int64_t>(place->from)) > 100000000 || !SecondsOf(value.Find("seconds"), &record.seconds)) return false;
  const std::vector<std::string_view> on = Words(Of(value, "groups_on").as_string()), changed = Words(Of(value, "groups_changed").as_string());
  if (on.size() > kMostGroupBlocks * kGroupsInABlock || changed.size() % 2 != 0 || changed.size() > PlaceLog::kMostChanges * 2) return false;
  for (const std::string_view word : on) {
    MapGroup group;
    if (!GroupOf(word, &group) || !group.on() || (!record.on.empty() && !(record.on.back().key < group.key))) return false;
    record.on.push_back(group);
  }
  for (size_t i = 0; i < changed.size(); i += 2) {
    PlaceRecord::Change change;
    if (!ThousandthsOf(changed[i], &change.seconds) || !GroupOf(changed[i + 1], &change.now)) return false;
    if (!record.changes.empty() && change.seconds < record.changes.back().seconds) return false;
    record.changes.push_back(change);
  }
  for (const json::Value& entry : Of(value, "insides").items()) {
    if (record.insides.size() >= PlaceLog::kMostInsides || !ReadInside(entry, &record.insides.emplace_back())) return false;
  }
  if (record.on.empty() && record.changes.empty() && record.insides.empty()) return false;
  place->kept = std::make_shared<const PlaceRecord>(std::move(record));
  WorldSky as_sky;
  as_sky.by = place->by;
  place->by = SkyBy(shot, as_sky);
  return HasPlace(shot, *place);
}

// --- against the game as it is now ----------------------------------------------------------------------------------------------------

GroupsApart GroupsApartFrom(const std::vector<WorldPlace>& places, const std::vector<MapGroup>& now) {
  std::vector<uint64_t> then, here;
  for (const WorldPlace& place : places) {
    for (const MapGroup& group : place.kept->on) then.push_back(group.key);
    for (const PlaceRecord::Change& change : place.kept->changes) {
      if (change.now.on()) then.push_back(change.now.key);
    }
  }
  for (const MapGroup& group : now) {
    if (group.on()) here.push_back(group.key);
  }
  std::sort(here.begin(), here.end());
  std::sort(then.begin(), then.end());
  then.erase(std::unique(then.begin(), then.end()), then.end());
  GroupsApart apart;
  std::set_difference(then.begin(), then.end(), here.begin(), here.end(), std::back_inserter(apart.off_now));
  std::set_difference(here.begin(), here.end(), then.begin(), then.end(), std::back_inserter(apart.on_now));
  return apart;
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
  std::string first, others;
  for (const auto& [keys, sign] : {std::make_pair(&apart.off_now, '-'), std::make_pair(&apart.on_now, '+')}) {
    for (const uint64_t key : *keys) {
      char one[24];
      std::snprintf(one, sizeof one, " %c%llx%s", sign, static_cast<unsigned long long>(key), holds(key) ? "*" : "");
      held += holds(key);
      (holds(key) ? first : others) += one;
    }
  }
  const std::string all = first + others;
  size_t end = 0;
  while (end < all.size() && said < kMostKeysSaid) {
    end = std::min(all.find(' ', end + 1), all.size());
    ++said;
  }
  char counts[200];
  std::snprintf(counts, sizeof counts,
                "%zu groups of map pieces were on in the recording and are off now, %zu the other way round, %zu of them hold pieces of insides this film is in",
                apart.off_now.size(), apart.on_now.size(), held);
  return counts + (said > 0 ? ":" + all.substr(0, end) : std::string());
}

std::string AsRecordedText(const std::vector<WorldPlace>& places, const float place[3], const InsideSeen& now) {
  const InsideSeen* other = nullptr;
  for (const WorldPlace& one : places) {
    for (const PlaceRecord::Inside& seen : one.kept->insides) {
      const float* middle = seen.inside.middle;
      const float away = std::hypot(middle[0] - place[0], middle[1] - place[1], middle[2] - place[2]);
      if (seen.inside.name == 0 || away > seen.inside.reach) continue;
      if (StandsAlike(seen.inside, now)) return ", as in the recording";
      if (!other || other->name != now.name || seen.inside.name == now.name) other = &seen.inside;
    }
  }
  if (!other) return {};
  return "; the recording had " + (other->name == now.name && now.name != 0 ? std::string("it") : DoorIdText(other->name)) + " here with " +
         FurnitureText(other->sets) + (other->off ? ", switched off" : "");
}

}  // namespace gta6d
