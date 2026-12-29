#include "core/world_doors.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/take_marks.h"

namespace gta6d {
namespace {

constexpr double kUnseenFor = 1.0;   // seconds without a look: it moved at the end of them
constexpr double kMoves = 0.25;      // ... in so long
constexpr double kStood = 0.1;       // seconds: for longer than this it stood before it moved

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

std::vector<int> FramesOf(const std::vector<WorldDoor>& doors, int by) {
  std::vector<int> frames;
  for (const WorldDoor& door : doors) {
    if (door.by != by) continue;
    for (const WorldDoorKey& key : door.keys) frames.push_back(key.frame);
  }
  return frames;
}
// `frames` as FramesOf gave them, each where it is now.
void PutFrames(std::vector<WorldDoor>* doors, int by, const std::vector<int>& frames, size_t from = 0) {
  size_t next = from;
  for (WorldDoor& door : *doors) {
    if (door.by != by) continue;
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
    return x.id == y.id && x.by == y.by && std::equal(x.keys.begin(), x.keys.end(), y.keys.begin(), y.keys.end(), [](const WorldDoorKey& k, const WorldDoorKey& l) {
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

// Of the takes that have one door, the one that counts at a frame.
const WorldDoor* Counts(const std::vector<const WorldDoor*>& takes, double frame) {
  const WorldDoor* best = nullptr;
  // Under way there, over by then, or yet to come; and of each kind the one that is nearest.
  const auto rank = [&](const WorldDoor& door) {
    const double from = door.keys.front().frame, to = door.keys.back().frame;
    if (from <= frame && frame <= to) return std::pair<int, double>{3, from};
    return to < frame ? std::pair<int, double>{2, to} : std::pair<int, double>{1, -from};
  };
  const bool moves = std::any_of(takes.begin(), takes.end(), [](const WorldDoor* door) { return !door->stood; });
  for (const WorldDoor* door : takes) {
    if (moves && door->stood) continue;
    if (!best || rank(*door) >= rank(*best)) best = door;   // of two alike the later in the list, the newer
  }
  return best;
}
std::map<uint64_t, std::vector<const WorldDoor*>> ByDoor(const Shot& shot) {
  std::map<uint64_t, std::vector<const WorldDoor*>> doors;
  for (const WorldDoor& door : shot.doors) {
    if (!door.keys.empty() && HasDoor(shot, door)) doors[door.id].push_back(&door);
  }
  return doors;
}

}  // namespace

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

void WorldDoorLog::Look(double seconds, const std::vector<WorldDoorLook>& doors, const std::vector<std::array<float, 3>>& people) {
  for (const WorldDoorLook& look : doors) {
    if (look.id == 0 || !std::isfinite(look.open)) continue;
    auto found = seen_.find(look.id);
    if (found == seen_.end()) {
      if (seen_.size() >= kMostSeen) continue;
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
    } else if (!(seconds > one.last.seconds)) {
      continue;
    } else if (Moved(kept.back().open, now.open) && kept.size() + 1 < kMostSamples) {
      // It stood as it was until the last look; what moved while nobody looked did at the end of that.
      if (seconds - one.last.seconds > kUnseenFor) one.last.seconds = seconds - kMoves;
      if (one.last.seconds > kept.back().seconds + kStood) kept.push_back(one.last);
      kept.push_back(now);
      one.moved = true;
    }
    one.last = now;
    if (one.passed < 0 && std::any_of(people.begin(), people.end(), [&](const std::array<float, 3>& at) { return Apart(at.data(), look.at) <= kDoorPassedWithin; })) {
      one.passed = seconds;
      one.passed_open = now.open;
    }
  }
}

std::vector<RecordedDoor> WorldDoorLog::Kept() const {
  std::vector<RecordedDoor> kept;
  for (const bool moved : {true, false}) {
    for (const auto& [id, one] : seen_) {
      if (one.moved != moved || (!moved && one.passed < 0) || kept.size() >= kMostKept) continue;
      RecordedDoor& door = kept.emplace_back(one.door);
      if (moved) {
        if (one.last.seconds > door.samples.back().seconds) door.samples.push_back(one.last);   // where it came to rest
      } else {
        door.stood = true;
        door.samples = {{one.passed, one.passed_open}};
      }
    }
  }
  return kept;
}

std::vector<WorldDoor> DoorsOfTake(const std::vector<RecordedDoor>& doors, int fps, int by) {
  const double rate = std::max(1, fps);
  std::vector<WorldDoor> out;
  for (const RecordedDoor& door : doors) {
    if (door.samples.empty()) continue;
    WorldDoor& one = out.emplace_back();
    one.id = door.id;
    one.type = door.type;
    std::copy_n(door.at, 3, one.at);
    one.stood = door.stood;
    one.by = by;
    const auto key = [&](double frame) {
      const int whole = static_cast<int>(std::max(0.0, frame));
      if (one.keys.empty() || whole > one.keys.back().frame) one.keys.push_back({whole, At(door.samples, whole / rate)});
    };
    // On each side of every sample: between them it is straight.
    for (const RecordedDoor::Sample& sample : door.samples) {
      key(std::floor(sample.seconds * rate));
      if (door.samples.size() > 1) key(std::ceil(sample.seconds * rate));
    }
  }
  return out;
}

bool HasDoor(const Shot& shot, const WorldDoor& door) {
  return door.by == 0 ||
         std::any_of(shot.items.begin(), shot.items.end(), [&](const Item& item) { return item.id == door.by && item.kind == ItemKind::Actor; });
}

std::vector<DoorWanted> DoorsWanted(const Shot& shot, double frame) {
  std::vector<DoorWanted> wanted;
  if (shot.doors.empty()) return wanted;
  for (const auto& [id, takes] : ByDoor(shot)) {
    const WorldDoor* door = Counts(takes, frame);
    DoorWanted& one = wanted.emplace_back();
    one.id = id;
    std::copy_n(door->at, 3, one.at);
    one.open = At(door->keys, frame);
  }
  return wanted;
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
    if (by == 0 || door.by != by) continue;
    for (WorldDoorKey& key : door.keys) key.frame = std::max(0, key.frame + frames);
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

void TrimDoors(Shot* shot, int first, int end) {
  if (shot->doors.empty()) return;
  const std::map<uint64_t, std::vector<const WorldDoor*>> by_door = ByDoor(*shot);
  std::vector<WorldDoor> kept;
  for (const WorldDoor& door : shot->doors) {
    const auto takes = by_door.find(door.id);
    if (door.keys.empty() || takes == by_door.end()) continue;
    const bool over = door.keys.back().frame < first;
    if (over && Counts(takes->second, first) != &door) continue;   // a later take has the door by then
    if (door.keys.front().frame >= end && Counts(takes->second, first) != &door) continue;
    WorldDoor cut = door;
    cut.keys.clear();
    if (door.keys.front().frame <= first) cut.keys.push_back({0, At(door.keys, first)});
    for (const WorldDoorKey& key : door.keys) {
      if (key.frame > first && key.frame < end) cut.keys.push_back({key.frame - first, key.open});
    }
    if (door.keys.front().frame < end - 1 && door.keys.back().frame >= end && cut.keys.back().frame < end - 1 - first) cut.keys.push_back({end - 1 - first, At(door.keys, end - 1)});
    if (cut.keys.empty()) cut.keys.push_back({0, door.keys.front().open});   // it stands as it does before its take
    kept.push_back(std::move(cut));
  }
  shot->doors = std::move(kept);
}

HeldWorldDoor::Tell HeldWorldDoor::Film(float wanted, const WorldDoorNow& now, bool may) {
  Tell tell;
  if (!now.there) return tell;
  const bool shut = std::fabs(wanted) < kDoorIsShut;
  if (!touched_) {
    const bool is_so = shut ? std::fabs(now.open) < kDoorIsShut : std::fabs(now.open - wanted) < kDoorIsShut;
    if (is_so || !may) return tell;
    before_ = now;
    touched_ = true;
  }
  if (now.refuses) {
    if (refused_++ % kRefusedTellEvery != 0) return tell;
  } else {
    refused_ = 0;
  }
  // The game shuts a locked one, and opens none. The lock may come back while the film has the door: it goes with the script that
  // was told of ours.
  if (now.locked && !shut) {
    tell.lock = Lock::Open;
    if (before_.locked) unlocked_ = true;
  }
  tell.open = true;
  tell.to = wanted;
  return tell;
}

HeldWorldDoor::Tell HeldWorldDoor::Back(const WorldDoorNow& now) {
  Tell tell;
  ours_was_locked_ = false;
  if (!touched_) return tell;
  const bool unlocked = std::exchange(unlocked_, false);
  touched_ = false;
  refused_ = 0;
  if (!now.kept) return tell;
  tell.open = true;
  tell.to = before_.open;
  // Locked again only where the film unlocked it, and not for a script that has ended since: the game took its word back with it.
  if (!unlocked || (before_.script != 0 && now.script == 0)) return tell;
  tell.lock = before_.script_says ? (before_.script_locks ? Lock::Says : Lock::SaysOpen) : before_.script == 0 ? Lock::NobodySays : Lock::Unsaid;
  ours_was_locked_ = true;
  return tell;
}

HeldWorldDoor HeldWorldDoor::Left(const WorldDoorNow& before, bool unlocked) {
  HeldWorldDoor door;
  door.touched_ = true;
  door.unlocked_ = unlocked;
  door.before_ = before;
  return door;
}

float HalfFloat(uint16_t bits) {
  const int power = bits >> 10 & 31, part = bits & 1023;
  const float size = power == 0 ? std::ldexp(static_cast<float>(part), -24)
                     : power == 31 ? (part ? NAN : INFINITY)
                                   : std::ldexp(static_cast<float>(1024 + part), power - 25);
  return bits & 0x8000 ? -size : size;
}

}  // namespace gta6d
