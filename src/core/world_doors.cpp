#include "core/world_doors.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <tuple>
#include <utility>

#include "core/take_marks.h"

namespace gta6d {
namespace {

constexpr double kUnseenFor = 1.0;   // seconds without a look: it moved at the end of them
constexpr double kMoves = 0.25;      // ... in so long
constexpr double kStood = 0.1;       // seconds: for longer than this it stood before it moved
constexpr double kRestsFor = 0.5;    // seconds: a stop of less is a part of its movement
constexpr double kNoneIsSlower = 0.01;   // of the whole way in a second: the slowest gate takes less than 100 seconds for it

float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

bool Moved(float from, float to) {
  return std::fabs(from - to) >= kWorldDoorStep || (from == 0) != (to == 0) || (std::fabs(from) == 1) != (std::fabs(to) == 1);
}
// One that rattles in its lock is shut.
float Told(float open) {
  if (!(std::fabs(open) >= kDoorIsShut)) return 0;
  return std::fabs(open) > 1 - kDoorIsShut ? std::copysign(1.0f, open) : open;
}

float At(const std::vector<WorldDoorKey>& keys, double frame) {
  const auto after = std::upper_bound(keys.begin(), keys.end(), frame, [](double at, const WorldDoorKey& key) { return at < key.frame; });
  if (after == keys.begin()) return keys.front().open;
  if (after == keys.end()) return keys.back().open;
  const WorldDoorKey& a = *(after - 1);
  return a.open + (after->open - a.open) * static_cast<float>((frame - a.frame) / (after->frame - a.frame));
}

float At(const std::vector<RecordedDoor::Sample>& samples, double seconds) {
  const auto after = std::upper_bound(samples.begin(), samples.end(), seconds, [](double at, const RecordedDoor::Sample& one) { return at < one.seconds; });
  if (after == samples.begin()) return samples.front().open;
  if (after == samples.end()) return samples.back().open;
  const RecordedDoor::Sample& a = *(after - 1);
  return a.open + (after->open - a.open) * static_cast<float>((seconds - a.seconds) / (after->seconds - a.seconds));
}

// In the order of the frames; of several on one frame the last counts.
void Settle(std::vector<WorldDoorKey>* keys) {
  std::stable_sort(keys->begin(), keys->end(), [](const WorldDoorKey& a, const WorldDoorKey& b) { return a.frame < b.frame; });
  std::vector<WorldDoorKey> kept;
  for (const WorldDoorKey& key : *keys) {
    if (!kept.empty() && kept.back().frame == key.frame) kept.pop_back();
    kept.push_back(key);
  }
  *keys = std::move(kept);
}

// Before it moves first and after it moved last a door is where At has it anyway, and a take counts only while the door moves in it
// (Counts): the keys go from the last at which it stands as in the beginning to the first at which it stands as in the end. A look
// may be off by less than a step. One that does not move at all keeps one key.
void KeepTheMovement(WorldDoor* door) {
  std::vector<WorldDoorKey>& keys = door->keys;
  if (keys.empty()) return;
  const auto stands_at = [](float open) { return [open](const WorldDoorKey& key) { return std::fabs(key.open - open) < kWorldDoorStep; }; };
  const float first = keys.front().open, last = keys.back().open;
  const auto ends = std::find_if_not(keys.rbegin(), keys.rend(), stands_at(last)).base();
  if (!door->broke) {   // one that broke off did so at its last key, however long it stood before
    ends->open = last;
    keys.erase(ends + 1, keys.end());
  }
  const auto moves = std::find_if_not(keys.begin(), keys.end(), stands_at(first));
  if (moves == keys.end()) {
    keys.erase(keys.begin(), keys.end() - 1);
  } else {
    (moves - 1)->open = first;
    keys.erase(keys.begin(), moves - 1);
  }
  door->stood = keys.size() == 1 && !door->broke;
}

// Whether it rests between two keys, one right after the other. A slow gate has moved by less than a step as well from one of its
// looks to the next, but it moves.
bool Rests(const WorldDoorKey& from, const WorldDoorKey& to, double rate) {
  const double seconds = (to.frame - from.frame) / rate;
  return seconds >= kRestsFor && std::fabs(to.open - from.open) < std::min<double>(kWorldDoorStep, kNoneIsSlower * seconds);
}

// While it rests between two movements of one take, somebody of another take may go through it: each movement is an entry of its own.
void AddByMovement(const WorldDoor& door, double rate, std::vector<WorldDoor>* out) {
  const std::vector<WorldDoorKey>& keys = door.keys;
  const auto part = [&](size_t from, size_t end) {
    WorldDoor one = door;
    one.keys.assign(keys.begin() + static_cast<std::ptrdiff_t>(from), keys.begin() + static_cast<std::ptrdiff_t>(end));
    one.broke = door.broke && end == keys.size();
    KeepTheMovement(&one);
    return one;
  };
  size_t from = 0, before = 0, moves = 0;
  for (size_t i = 1; i < keys.size(); ++i) {
    if (!Rests(keys[i - 1], keys[i], rate)) continue;
    // Up to the end of the rest, where the next begins: so it stands where that finds it. What did not move yet goes to the next.
    WorldDoor one = part(from, i + 1);
    if (one.stood) continue;
    out->push_back(std::move(one));
    ++moves;
    before = std::exchange(from, i);
  }
  WorldDoor last = part(from, keys.size());
  if (moves == 0 || !last.stood) {
    out->push_back(std::move(last));
    return;
  }
  // It has not moved again since: it came to rest where it is seen last. Should that make nothing of the movement before it, this last
  // bit is an entry as well.
  WorldDoor whole = part(before, keys.size());
  if (!whole.stood) {
    out->back() = std::move(whole);
    return;
  }
  last.stood = false;
  out->push_back(std::move(last));
}

// Those of the walks of `by`: what belongs to a ride goes with its drive.
bool OnFoot(const WorldDoor& door, int by) { return door.by == by && door.ride == 0; }

std::vector<int> FramesOf(const std::vector<WorldDoor>& doors, int by) {
  std::vector<int> frames;
  for (const WorldDoor& door : doors) {
    if (!OnFoot(door, by)) continue;
    for (const WorldDoorKey& key : door.keys) frames.push_back(key.frame);
  }
  return frames;
}
// `frames` as FramesOf gave them, each where it is now.
void PutFrames(std::vector<WorldDoor>* doors, int by, const std::vector<int>& frames, size_t from = 0) {
  size_t next = from;
  for (WorldDoor& door : *doors) {
    if (!OnFoot(door, by)) continue;
    std::vector<WorldDoorKey> keys;
    for (WorldDoorKey key : door.keys) {
      key.frame = frames[next++];
      if (key.frame != kFrameGone) keys.push_back(key);
    }
    Settle(&keys);
    door.keys = std::move(keys);
  }
  doors->erase(std::remove_if(doors->begin(), doors->end(), [](const WorldDoor& door) { return door.keys.empty(); }), doors->end());
}

bool SameDoors(const std::vector<WorldDoor>& a, const std::vector<WorldDoor>& b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const WorldDoor& x, const WorldDoor& y) {
    return x.id == y.id && x.by == y.by && x.broke == y.broke && std::equal(x.keys.begin(), x.keys.end(), y.keys.begin(), y.keys.end(), [](const WorldDoorKey& k, const WorldDoorKey& l) {
             return k.frame == l.frame && k.open == l.open;
           });
  });
}
bool HasAny(const Document& doc, int by) {
  const std::vector<WorldDoor>& doors = doc.shot().doors;
  return by != 0 && std::any_of(doors.begin(), doors.end(), [&](const WorldDoor& one) { return one.by == by; });
}
void Keep(Document* doc, std::vector<WorldDoor> now, const char* label, const char* gesture) {
  if (SameDoors(now, doc->shot().doors)) return;
  if (Shot* shot = doc->EditShot(label, gesture)) shot->doors = std::move(now);
}

using Places = std::vector<size_t>;   // of entries in Shot::doors

// Those of the entries that the shot has: door by door in the order of their numbers, the takes of one as they are in the list.
Places ByDoor(const Shot& shot) {
  Places places;
  for (size_t i = 0; i < shot.doors.size(); ++i) {
    if (!shot.doors[i].keys.empty() && HasDoor(shot, shot.doors[i])) places.push_back(i);
  }
  std::stable_sort(places.begin(), places.end(), [&](size_t a, size_t b) { return shot.doors[a].id < shot.doors[b].id; });
  return places;
}
// Where the takes end that have the same door as the one at `from`, the first of them.
Places::const_iterator EndOf(const std::vector<WorldDoor>& doors, const Places& places, Places::const_iterator from) {
  return std::find_if(from, places.end(), [&](size_t at) { return doors[at].id != doors[*from].id; });
}
// Of the takes that have one door, those at `from` up to `end`, the one that counts at a frame.
const WorldDoor* Counts(const std::vector<WorldDoor>& doors, Places::const_iterator from, Places::const_iterator end, double frame) {
  const WorldDoor* best = nullptr;
  // Under way there, over by then, or yet to come; and of each kind the one that is nearest. Of two that end on one frame the one that
  // began last, as while both were under way.
  using Rank = std::tuple<int, double, double>;
  const auto rank = [&](const WorldDoor& door) {
    const double from = door.keys.front().frame, to = door.keys.back().frame;
    if (from <= frame && frame <= to) return Rank{3, from, 0.0};
    return to < frame ? Rank{2, to, from} : Rank{1, -from, 0.0};
  };
  const bool moves = std::any_of(from, end, [&](size_t at) { return !doors[at].stood; });
  for (auto at = from; at != end; ++at) {
    const WorldDoor& door = doors[*at];
    if (moves && door.stood) continue;
    if (!best || rank(door) >= rank(*best)) best = &door;   // of two alike the later in the list, the newer
  }
  return best;
}
// Of the takes that have one door, those at `from` up to `end`: when a script had put it out of the way (DoorAside). Whoever opens a
// door takes a while over it. A script that has something else stand in the doorway, as in front of the vault that is drilled open,
// has it wide open to its far side from one frame to the next, and shut again so as it is given back; then it is opened the right way.
void AddAside(const std::vector<WorldDoor>& doors, Places::const_iterator from, Places::const_iterator end, std::vector<DoorAside>* aside) {
  constexpr float kShut = 0.05f, kFarSide = -0.9f, kOpens = 0.3f;
  constexpr int kAtOnce = 4, kByHand = 10;   // frames
  std::vector<size_t> takes(from, end);
  takes.erase(std::remove_if(takes.begin(), takes.end(), [&](size_t at) { return doors[at].stood; }), takes.end());
  std::stable_sort(takes.begin(), takes.end(), [&](size_t a, size_t b) { return doors[a].keys.front().frame < doors[b].keys.front().frame; });
  std::vector<WorldDoorKey> keys;
  for (const size_t at : takes) {
    for (const WorldDoorKey& key : doors[at].keys) {
      if (keys.empty() || key.frame >= keys.back().frame) keys.push_back(key);
    }
  }
  const auto shut = [&](size_t i) { return std::fabs(keys[i].open) < kShut; };
  const auto away = [&](size_t i) { return keys[i].open <= kFarSide; };
  for (size_t i = 0; i < keys.size(); ++i) {
    if (!shut(i)) continue;
    size_t j = i + 1;
    while (j < keys.size() && !away(j) && !shut(j) && keys[j].frame - keys[i].frame <= kAtOnce) ++j;
    if (j == keys.size() || !away(j) || keys[j].frame - keys[i].frame > kAtOnce) continue;
    size_t last = j;
    while (last + 1 < keys.size() && away(last + 1)) ++last;
    size_t back = last + 1;
    while (back < keys.size() && !shut(back) && keys[back].frame - keys[last].frame <= kAtOnce) ++back;
    if (back == keys.size() || !shut(back) || keys[back].frame - keys[last].frame > kAtOnce) continue;
    const auto opens = std::find_if(keys.begin() + static_cast<std::ptrdiff_t>(back), keys.end(), [&](const WorldDoorKey& key) { return std::fabs(key.open) > kOpens; });
    if (opens == keys.end() || opens->open < 0 || opens->frame - keys[back].frame < kByHand) continue;
    aside->push_back({doors[*from].id, keys[i].frame, keys[back].frame});
    i = back - 1;
  }
}
std::vector<DoorAside> AsideOf(const std::vector<WorldDoor>& doors, const Places& by_door) {
  std::vector<DoorAside> aside;
  for (auto from = by_door.begin(); from != by_door.end();) {
    const auto end = EndOf(doors, by_door, from);
    AddAside(doors, from, end, &aside);
    from = end;
  }
  return aside;
}

void PutWanted(const std::vector<WorldDoor>& doors, const Places& by_door, const std::vector<DoorAside>& aside, double frame,
               const std::vector<DoorBreak>& breaks, std::vector<DoorWanted>* wanted) {
  wanted->clear();
  for (auto from = by_door.begin(); from != by_door.end();) {
    const auto end = EndOf(doors, by_door, from);
    const WorldDoor& door = *Counts(doors, from, end, frame);
    DoorWanted& one = wanted->emplace_back();
    one.id = door.id;
    std::copy_n(door.at, 3, one.at);
    const bool put_aside = std::any_of(aside.begin(), aside.end(), [&](const DoorAside& its) { return its.id == one.id && frame > its.from && frame < its.until; });
    one.open = put_aside ? 0.0f : At(door.keys, frame);
    one.breaks = std::any_of(breaks.begin(), breaks.end(), [&](const DoorBreak& its) { return its.id == one.id; });
    const auto off = std::find_if(breaks.begin(), breaks.end(), [&](const DoorBreak& its) { return its.id == one.id && frame >= its.frame; });
    if (off != breaks.end()) {
      one.off = true;
      std::copy_n(off->push, 3, one.push);
    }
    from = end;
  }
}

}  // namespace

namespace {
constexpr float kDrivesThrough = 5.0f;        // metres a second: slower it opens a door, and does not break it
constexpr float kDoorsVehicleWithin = 6.0f;   // metres from the middle of the vehicle to the joint of the door it breaks
constexpr float kBesideItsWay = 2.0f;         // ... and from its way to the joint of one that only stood
constexpr double kThroughWithin = 1.0;        // seconds

// Where a vehicle's recorded drives have it at a frame, and how fast it goes there. False where none does.
bool DrivesAt(const Item& vehicle, double frame, double rate, float at[3], float speed[3]) {
  for (const Drive& drive : vehicle.drives) {
    if (drive.take.size() < 2) continue;
    const float seconds = static_cast<float>((frame - drive.start) / rate);
    if (seconds < drive.take.front().seconds || seconds > drive.take.back().seconds) continue;
    auto after = std::upper_bound(drive.take.begin(), drive.take.end(), seconds, [](float is, const BodyKey& key) { return is < key.seconds; });
    if (after == drive.take.end()) --after;
    if (after == drive.take.begin()) ++after;
    const BodyKey &a = *(after - 1), &b = *after;
    const float long_ = b.seconds - a.seconds;
    if (!(long_ > 0)) continue;
    const float part = (seconds - a.seconds) / long_;
    for (size_t i = 0; i < 3; ++i) {
      at[i] = a.place[i] + (b.place[i] - a.place[i]) * part;
      speed[i] = (b.place[i] - a.place[i]) / long_;
    }
    return true;
  }
  return false;
}

// Whether a door that swings was still doing so at the last look at it, away from where it is shut and neither as slowly as one that
// comes to rest nor as fast as a script's.
bool SwingsToTheLast(const WorldDoor& door, double rate) {
  constexpr size_t kLooks = 4;
  constexpr float kAjar = 0.05f, kWide = 0.97f, kSlowest = 0.25f, kFastest = 6.0f;   // of the whole way, and in a second
  if (door.type != 1 || door.stood || door.keys.size() < kLooks) return false;
  const float last = std::fabs(door.keys.back().open);
  if (last < kAjar || last > kWide) return false;
  for (size_t i = door.keys.size() - kLooks + 1; i < door.keys.size(); ++i) {
    const WorldDoorKey &a = door.keys[i - 1], &b = door.keys[i];
    if (b.frame <= a.frame || (a.open != 0 && (a.open > 0) != (b.open > 0))) return false;
    const double pace = (std::fabs(b.open) - std::fabs(a.open)) * rate / (b.frame - a.frame);
    if (pace < kSlowest || pace > kFastest) return false;
  }
  return true;
}

// The vehicle that is within `within` metres of a place at a frame and goes fast; `speed` is its.
const Item* VehicleAt(const Shot& shot, const float place[3], float within, double frame, double rate, float speed[3]) {
  const Item* nearest = nullptr;
  for (const Item& item : shot.items) {
    float at[3] = {}, goes[3] = {};
    if (item.kind != ItemKind::Vehicle || item.hidden || !DrivesAt(item, frame, rate, at, goes)) continue;
    const float apart = Apart(at, place);
    if (!(apart <= within) || std::hypot(goes[0], goes[1], goes[2]) < kDrivesThrough) continue;
    within = apart;
    nearest = &item;
    std::copy_n(goes, 3, speed);
  }
  return nearest;
}
}  // namespace

std::vector<DoorBreak> DoorBreaks(const Shot& shot, int fps) {
  const double rate = std::max(1, fps);
  std::vector<DoorBreak> breaks;
  const Places by_door = ByDoor(shot);
  struct Through {
    const Item* vehicle;
    double frame;
  };
  std::vector<Through> through;
  const bool kept = std::any_of(shot.doors.begin(), shot.doors.end(), [](const WorldDoor& door) { return door.broke; });
  for (auto from = by_door.begin(); from != by_door.end();) {
    const auto end = EndOf(shot.doors, by_door, from);
    // Its last movement: what was held after it was not broken by it.
    const WorldDoor* last = nullptr;
    for (auto at = from; at != end; ++at) {
      const WorldDoor& door = shot.doors[*at];
      if (!door.stood && (!last || door.keys.back().frame >= last->keys.back().frame)) last = &door;
    }
    from = end;
    if (!last || !(last->broke || (!kept && SwingsToTheLast(*last, rate)))) continue;
    DoorBreak one;
    one.id = last->id;
    one.frame = last->keys.back().frame;
    const Item* const by = VehicleAt(shot, last->at, kDoorsVehicleWithin, one.frame, rate, one.push);
    if (!by && !last->broke) continue;
    if (by) {
      one.vehicle = by->id;
      through.push_back({by, one.frame});
    }
    breaks.push_back(one);
  }
  if (kept) return breaks;
  for (auto from = by_door.begin(); from != by_door.end();) {
    const auto end = EndOf(shot.doors, by_door, from);
    const WorldDoor& door = shot.doors[*from];
    const bool stands = std::all_of(from, end, [&](size_t at) { return shot.doors[at].stood; });
    from = end;
    if (!stands || door.type != 1) continue;
    DoorBreak one;
    float nearest = kBesideItsWay;
    for (const Through& way : through) {
      for (double frame = way.frame; frame <= way.frame + kThroughWithin * rate; ++frame) {
        float at[3] = {}, goes[3] = {};
        if (!DrivesAt(*way.vehicle, frame, rate, at, goes) || std::hypot(goes[0], goes[1], goes[2]) < kDrivesThrough) continue;
        if (std::fabs(at[1] - door.at[1]) > 3.0f) continue;
        const float apart = std::hypot(at[0] - door.at[0], at[2] - door.at[2]);
        if (!(apart < nearest)) continue;
        nearest = apart;
        one.id = door.id;
        one.frame = way.frame;
        one.vehicle = way.vehicle->id;
        std::copy_n(goes, 3, one.push);
      }
    }
    if (one.id != 0) breaks.push_back(one);
  }
  return breaks;
}

std::string DoorIdText(uint64_t id) {
  std::string text(16, '0');
  for (size_t i = 16; i-- > 0; id >>= 4) text[i] = "0123456789abcdef"[id & 15];
  return text;
}

bool DoorIdOf(std::string_view text, uint64_t* id) {
  if (text.size() != 16) return false;
  uint64_t read = 0;
  for (const char c : text) {
    const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (digit < 0) return false;
    read = read << 4 | static_cast<uint64_t>(digit);
  }
  *id = read;
  return read != 0;
}

std::vector<WorldDoorLook> WorldDoorLog::ToLookAt(const std::vector<WorldDoorLook>& all, const float* person, const float* picture) const {
  std::vector<WorldDoorLook> out;
  for (const WorldDoorLook& door : all) {
    const auto near_to = [&](const float* place) { return place && Apart(place, door.at) <= kDoorsSeenWithin; };
    bool looks = near_to(person) || near_to(picture);
    if (!looks) {
      const auto had = seen_.find(door.id);
      looks = had != seen_.end() && had->second.moved;
    }
    if (looks) out.push_back(door);
  }
  return out;
}

void WorldDoorLog::MakeRoom(double seconds) {
  std::vector<std::pair<double, uint64_t>> idle;
  for (const auto& [id, one] : seen_) {
    if (!one.kept() && one.last.seconds < seconds - kUnseenFor) idle.emplace_back(one.last.seconds, id);
  }
  const size_t go = std::min(idle.size(), kMostSeen / 8);   // some at once: to look for them takes a while
  std::partial_sort(idle.begin(), idle.begin() + static_cast<std::ptrdiff_t>(go), idle.end());
  for (size_t i = 0; i < go; ++i) seen_.erase(idle[i].second);
}

void WorldDoorLog::Look(double seconds, const std::vector<WorldDoorLook>& doors, const std::vector<DoorPasser>& people) {
  for (const WorldDoorLook& look : doors) {
    if (look.id == 0 || !std::isfinite(look.open)) continue;
    auto found = seen_.find(look.id);
    if (found == seen_.end()) {
      if (seen_.size() >= kMostSeen) MakeRoom(seconds);
      if (seen_.size() >= kMostSeen) {
        came_ = true;
        continue;
      }
      found = seen_.emplace(look.id, Seen{}).first;
    }
    Seen& one = found->second;
    std::vector<RecordedDoor::Sample>& kept = one.door.samples;
    const RecordedDoor::Sample now{seconds, Told(std::clamp(look.open, -1.0f, 1.0f))};
    if (kept.empty()) {
      one.door.id = look.id;
      one.door.type = look.type;
      std::copy_n(look.at, 3, one.door.at);
      kept.push_back(now);
      one.whole = !look.broken;
    } else if (!(seconds > one.last.seconds) || one.door.broke) {
      continue;   // broken off it is nowhere any more
    } else if (look.broken && one.whole) {
      if (!one.full) {
        if (one.last.seconds > kept.back().seconds) kept.push_back(one.last);
        if (now.open != kept.back().open) kept.push_back(now);
        kept.back().seconds = std::max(kept.back().seconds, seconds);
        one.full = one.door.broke = one.moved = true;
      }
    } else if (!one.full && Moved(kept.back().open, now.open) && kept.size() + 1 >= kMostSamples) {
      one.full = true;
    } else if (!one.full && Moved(kept.back().open, now.open)) {
      // It stood as it was until the last look; what moved while nobody looked did at the end of that.
      if (seconds - one.last.seconds > kUnseenFor) one.last.seconds = seconds - kMoves;
      if (one.last.seconds > kept.back().seconds + kStood) kept.push_back(one.last);
      kept.push_back(now);
      one.moved = true;
    }
    one.whole = one.whole || !look.broken;
    one.last = now;
    for (const DoorPasser& who : people) {
      if (one.by_lead || (one.passed >= 0 && !who.lead) || Apart(who.at, look.at) > kDoorPassedWithin) continue;
      if (one.passed < 0) {
        one.passed = seconds;
        one.passed_open = now.open;
      }
      one.by_lead = who.lead;
    }
  }
}

std::vector<RecordedDoor> WorldDoorLog::Kept() const {
  std::vector<RecordedDoor> kept;
  for (const int turn : {0, 1, 2}) {
    for (const auto& [id, one] : seen_) {
      if (!one.kept() || turn != (one.moved ? 0 : one.by_lead ? 1 : 2) || kept.size() >= kMostKept) continue;
      RecordedDoor& door = kept.emplace_back(one.door);
      if (one.moved) {
        // Where it came to rest; with no room for all it did, where the last there was room for has it.
        if (!one.full && one.last.seconds > door.samples.back().seconds) door.samples.push_back(one.last);
      } else {
        door.stood = true;
        door.samples = {{one.passed, one.passed_open}};
      }
    }
  }
  return kept;
}

WorldDoorLog::LeftOut WorldDoorLog::left_out() const {
  LeftOut out;
  out.came = came_;
  for (const auto& [id, one] : seen_) {
    out.kept += one.kept();
    out.moves += one.full;
  }
  out.kept -= std::min(out.kept, kMostKept);
  return out;
}

std::vector<WorldDoor> DoorsOfTake(const std::vector<RecordedDoor>& doors, int fps, int by) {
  const double rate = std::max(1, fps);
  std::vector<WorldDoor> out;
  for (const RecordedDoor& door : doors) {
    if (door.samples.empty()) continue;
    WorldDoor one;
    one.id = door.id;
    one.type = door.type;
    std::copy_n(door.at, 3, one.at);
    one.by = by;
    one.broke = door.broke;
    const auto key = [&](double frame) {
      const int whole = static_cast<int>(std::max(0.0, frame));
      if (one.keys.empty() || whole > one.keys.back().frame) one.keys.push_back({whole, At(door.samples, whole / rate)});
    };
    // On each side of every sample: between them it is straight.
    for (const RecordedDoor::Sample& sample : door.samples) {
      key(std::floor(sample.seconds * rate));
      if (door.samples.size() > 1) key(std::ceil(sample.seconds * rate));
    }
    AddByMovement(one, rate, &out);
  }
  return out;
}

std::vector<WorldDoor> DoorsByRide(const std::vector<WorldDoor>& doors, const std::vector<Ride>& rides) {
  std::vector<WorldDoor> out;
  for (const WorldDoor& door : doors) {
    if (door.keys.empty()) continue;
    const int first = door.keys.front().frame, last = door.keys.back().frame;
    if (first == last) {
      out.emplace_back(door).ride = RideOf(first, rides);
      continue;
    }
    // What it does from one frame to another, in the vehicle `ride`; nothing where it does not move yet, or no more.
    const auto part = [&](int from, int until, int ride) {
      from = std::max(from, first);
      until = std::min(until, last);
      if (from >= until) return;
      WorldDoor& one = out.emplace_back(door);
      one.ride = ride;
      one.broke = door.broke && until == last;
      one.keys = {{from, At(door.keys, from)}};
      for (const WorldDoorKey& key : door.keys) {
        if (key.frame > from && key.frame < until) one.keys.push_back(key);
      }
      one.keys.push_back({until, At(door.keys, until)});
      KeepTheMovement(&one);
    };
    int out_at = 0;
    for (const Ride& ride : rides) {
      const int until = ride.until < 0 ? INT_MAX : ride.until;
      part(out_at, ride.from, 0);
      part(ride.from, until, ride.vehicle);
      out_at = until;
    }
    part(out_at, INT_MAX, 0);
  }
  return out;
}

bool HasDoor(const Shot& shot, const WorldDoor& door) { return HasWhose(shot, door.by, door.ride); }

std::vector<DoorWanted> DoorsWanted(const Shot& shot, double frame, int fps) {
  std::vector<DoorWanted> wanted;
  const Places by_door = ByDoor(shot);
  PutWanted(shot.doors, by_door, AsideOf(shot.doors, by_door), frame, DoorBreaks(shot, fps), &wanted);
  return wanted;
}

const std::vector<DoorWanted>& FilmsDoors::Wanted(const Document& doc, double frame) {
  const bool same = made_ > 0 && serial_ == doc.serial() && revision_ == doc.revision() && shot_ == doc.shot_index();
  if (same && frame_ == frame) return wanted_;
  if (!same) {
    by_door_ = ByDoor(doc.shot());
    aside_ = AsideOf(doc.shot().doors, by_door_);
    breaks_ = DoorBreaks(doc.shot(), std::max(1, doc.film().fps));
    serial_ = doc.serial();
    revision_ = doc.revision();
    shot_ = doc.shot_index();
    ++made_;
  }
  frame_ = frame;
  PutWanted(doc.shot().doors, by_door_, aside_, frame, breaks_, &wanted_);
  return wanted_;
}

void CarryDoors(std::vector<WorldDoor>* doors, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps) {
  if (by == 0) return;
  const std::vector<int> frames = FramesOf(*doors, by);
  if (!frames.empty()) PutFrames(doors, by, CarryFrames(frames, was, now, fps));
}

void PlaceDoors(std::vector<WorldDoor>* doors, const Item& before, const Walk& take, const std::vector<WorldDoor>& taken, int fps, const GaitTable& gaits,
                const WalkRestart* restart) {
  std::vector<WorldDoor> brought = taken;
  for (WorldDoor& door : brought) door.by = before.id;
  const std::vector<int> theirs = FramesOf(*doors, before.id), its = FramesOf(brought, before.id);
  if (theirs.empty() && its.empty()) return;
  const std::vector<int> now = PlaceFrames(before, theirs, take, its, fps, gaits, restart);
  PutFrames(doors, before.id, now);
  PutFrames(&brought, before.id, now, theirs.size());
  doors->insert(doors->end(), brought.begin(), brought.end());
}

void ShiftDoors(std::vector<WorldDoor>* doors, int by, int frames) {
  for (WorldDoor& door : *doors) {
    if (by == 0 || !OnFoot(door, by)) continue;
    for (WorldDoorKey& key : door.keys) key.frame = std::max(0, key.frame + frames);
    Settle(&door.keys);
  }
}

void CarryRideDoors(std::vector<WorldDoor>* doors, int vehicle, const std::vector<Drive>& was, const std::vector<Drive>& now) {
  const DriveMoved moved = RecordedDriveMoved(was, now);
  if (vehicle == 0) return;
  if (moved.gone) {
    doors->erase(std::remove_if(doors->begin(), doors->end(), [&](const WorldDoor& door) { return door.ride == vehicle; }), doors->end());
    return;
  }
  for (WorldDoor& door : *doors) {
    if (door.ride != vehicle) continue;
    for (WorldDoorKey& key : door.keys) key.frame = std::max(0, key.frame + moved.by);
    Settle(&door.keys);
  }
}

void CarryDoors(Document* doc, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, const char* label, const char* gesture) {
  if (!HasAny(*doc, by)) return;
  std::vector<WorldDoor> doors = doc->shot().doors;
  CarryDoors(&doors, by, was, now, std::max(1, doc->film().fps));
  Keep(doc, std::move(doors), label, gesture);
}

void ShiftDoors(Document* doc, int by, int frames, const char* label, const char* gesture) {
  if (!HasAny(*doc, by)) return;
  std::vector<WorldDoor> doors = doc->shot().doors;
  ShiftDoors(&doors, by, frames);
  Keep(doc, std::move(doors), label, gesture);
}

void CarryRideDoors(Document* doc, int vehicle, const std::vector<Drive>& was, const std::vector<Drive>& now, const char* label, const char* gesture) {
  std::vector<WorldDoor> doors = doc->shot().doors;
  CarryRideDoors(&doors, vehicle, was, now);
  Keep(doc, std::move(doors), label, gesture);
}

void TrimDoors(Shot* shot, int first, int end) {
  if (shot->doors.empty()) return;
  const Places by_door = ByDoor(*shot);
  // Those under way at the cut all begin with it then: of two such the later in the list counts, which is the one that began last.
  std::vector<const WorldDoor*> order;
  for (const WorldDoor& door : shot->doors) {
    if (!door.keys.empty()) order.push_back(&door);
  }
  std::stable_sort(order.begin(), order.end(), [](const WorldDoor* a, const WorldDoor* b) { return a->keys.front().frame < b->keys.front().frame; });
  std::vector<WorldDoor> kept;
  for (const WorldDoor* one : order) {
    const WorldDoor& door = *one;
    const auto takes = std::lower_bound(by_door.begin(), by_door.end(), door.id, [&](size_t at, uint64_t id) { return shot->doors[at].id < id; });
    if (takes == by_door.end() || shot->doors[*takes].id != door.id) continue;
    const WorldDoor* const counts = Counts(shot->doors, takes, EndOf(shot->doors, by_door, takes), first);
    const bool over = door.keys.back().frame < first;
    if (over && counts != &door) continue;   // a later take has the door by then
    if (door.keys.front().frame >= end && counts != &door) continue;
    WorldDoor cut = door;
    cut.keys.clear();
    if (door.keys.front().frame <= first) cut.keys.push_back({0, At(door.keys, first)});
    for (const WorldDoorKey& key : door.keys) {
      if (key.frame > first && key.frame < end) cut.keys.push_back({key.frame - first, key.open});
    }
    if (door.keys.front().frame < end - 1 && door.keys.back().frame >= end && cut.keys.back().frame < end - 1 - first) cut.keys.push_back({end - 1 - first, At(door.keys, end - 1)});
    if (cut.keys.empty()) cut.keys.push_back({0, door.keys.front().open});   // it stands as it does before its take
    cut.broke = door.broke && door.keys.back().frame < end;
    kept.push_back(std::move(cut));
  }
  shot->doors = std::move(kept);
}

namespace {
constexpr uint32_t kSomeScript = ~0u;   // its number is not known
}

WorldDoorNow NowOf(const WorldDoorRecord& record) {
  constexpr uint32_t kLocked = 1u, kGone = 1u << 19, kNobodys = 1u << 20, kBusy = 1u << 21;
  WorldDoorNow now;
  const float open = HalfFloat(record.open);
  now.kept = std::isfinite(open);
  now.there = now.kept && record.object;
  now.open = now.kept ? std::clamp(open, -1.0f, 1.0f) : 0.0f;
  now.locked = (record.is & kLocked) != 0;
  // Broken off it does not move, nor with what comes with that; something that holds it says so with a bit of its own.
  now.off = (record.is & (kGone | kBusy)) == kGone;
  now.broken = (record.is & kNobodys) != 0 || now.off;
  now.held = !now.broken && (record.is & kBusy) != 0;
  now.told = (record.use & 2) != 0;
  now.script_says = (record.scripts.which & kLocked) != 0;
  now.script_locks = now.script_says && (record.scripts.what & kLocked) != 0;
  // What scripts have said of it besides stays: it counts as somebody's then.
  now.script = record.script == 0 && (record.scripts.which & ~kLocked) != 0 ? kSomeScript : record.script;
  for (const WorldDoorRecord::Said& over : record.over) {
    if ((over.which & kLocked) == 0) continue;
    now.over_says = true;
    now.over_locks = (over.what & kLocked) != 0;   // the highest counts
  }
  return now;
}

bool DoorRoom::Take(bool told) {
  if (told) return true;
  if (records <= kLeftForTheGame || places <= kLeftForTheGame) return false;
  --records;
  --places;
  return true;
}

HeldWorldDoor::Tell HeldWorldDoor::Film(float wanted, const WorldDoorNow& now, const std::function<bool()>& may) {
  Tell tell;
  if (!now.there) return tell;
  const bool shut = std::fabs(wanted) < kDoorIsShut;
  if (!touched_) {
    const bool is_so = shut ? std::fabs(now.open) < kDoorIsShut : std::fabs(now.open - wanted) < kDoorIsShut;
    if (is_so || !may()) return tell;
    before_ = now;
    touched_ = true;
  }
  if (now.held || now.broken) {
    if (refused_++ % kRefusedTellEvery != 0) return tell;
  } else {
    refused_ = 0;
  }
  // The game shuts a locked one, and opens none. The lock may come back while the film has the door, or come then first: our word
  // goes with the script that was told of it, and the game may say something over it.
  if (now.locked && !shut) {
    tell.unlock = true;
    Unlocks(now);
  }
  tell.open = true;
  tell.to = wanted;
  return tell;
}

// Right before it is unlocked. What scripts say of its lock is given back later, and that is not what we said ourselves the last time.
void HeldWorldDoor::Unlocks(const WorldDoorNow& now) {
  if (!unlocked_ || !now.script_says || now.script_locks) {
    before_.script_says = now.script_says;
    before_.script_locks = now.script_locks;
    before_.script = now.script;
  }
  wiped_ = wiped_ || now.over_locks;
  unlocked_ = true;
}

HeldWorldDoor::Tell HeldWorldDoor::Back(const WorldDoorNow& now) {
  Tell tell;
  lock_again_ = false;
  if (!touched_ || (now.kept && now.held)) return tell;
  touched_ = false;
  refused_ = 0;
  if (now.kept && !now.broken) {
    // One that stood open and locked is unlocked for that. A lock that came since is the game's wish: it stays, and the door with it.
    const bool in_the_way = now.locked && std::fabs(before_.open) >= kDoorIsShut;
    tell.open = !in_the_way || before_.locked;
    tell.to = before_.open;
    tell.unlock = tell.open && in_the_way;
    if (tell.unlock) Unlocks(now);
  }
  const bool unlocked = std::exchange(unlocked_, false), wiped = std::exchange(wiped_, false);
  if (!now.kept || !unlocked) return tell;
  // What was said over the scripts' word since we said ours counts, and would be wiped with one more.
  const bool over = now.over_says && !tell.unlock;
  lock_again_ = wiped && !over;
  // Our word is taken back where it stands yet: whoever said that it is locked since is heard. The word of a script that has ended
  // went with it, and is not said again in our name.
  if (!tell.unlock && (!now.script_says || now.script_locks)) return tell;
  const bool ended = before_.script != 0 && before_.script != kSomeScript && now.script != before_.script;
  if (ended || (before_.script == 0 && !before_.script_says)) tell.lock = Lock::NobodySays;
  else if (!before_.script_says || (before_.script_locks && over)) tell.lock = Lock::Unsaid;
  else if (before_.script_locks) tell.lock = Lock::Says;
  return tell;
}

LeftDoor HeldWorldDoor::Leave(uint64_t id) const {
  const uint32_t how = (before_.locked ? LeftDoor::kLocked : 0) | (before_.script_says ? LeftDoor::kSaid : 0) |
                       (before_.script_locks ? LeftDoor::kSaidLocked : 0) | (unlocked_ ? LeftDoor::kUnlocked : 0) |
                       (wiped_ ? LeftDoor::kWiped : 0);
  return {id, before_.open, how, before_.script};
}

HeldWorldDoor HeldWorldDoor::Left(const LeftDoor& door) {
  HeldWorldDoor held;
  held.touched_ = true;
  held.unlocked_ = (door.how & LeftDoor::kUnlocked) != 0;
  held.wiped_ = (door.how & LeftDoor::kWiped) != 0;
  held.before_.there = held.before_.kept = true;
  held.before_.open = door.open;
  held.before_.locked = (door.how & LeftDoor::kLocked) != 0;
  held.before_.script_says = (door.how & LeftDoor::kSaid) != 0;
  held.before_.script_locks = (door.how & LeftDoor::kSaidLocked) != 0;
  held.before_.script = door.script;
  return held;
}

void DoorsAskedAgain::Begin(double now) {
  until_ = now + kFor;
  next_ = now + kEvery;
}

bool DoorsAskedAgain::Due(double now) {
  if (!on() || now < next_) return false;
  next_ = now + kEvery;
  if (now >= until_) Stop();
  return true;
}

float HalfFloat(uint16_t bits) {
  const int power = bits >> 10 & 31, part = bits & 1023;
  const float size = power == 0 ? std::ldexp(static_cast<float>(part), -24)
                     : power == 31 ? (part ? NAN : INFINITY)
                                   : std::ldexp(static_cast<float>(1024 + part), power - 25);
  return bits & 0x8000 ? -size : size;
}

}  // namespace gta6d
