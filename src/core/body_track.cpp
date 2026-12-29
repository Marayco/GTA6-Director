#include "core/body_track.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

#include "core/leaps.h"

namespace gta6d {

struct BodyReader::Moment {
  const BodyBlock* block = nullptr;
  size_t from = 0, to = 0;   // the samples on both sides of it, or twice the same
  double ticks = 0;
};

namespace {

using Moment = BodyReader::Moment;

// What a key may leave out: a movement this small is not seen, not even at the end of a whole limb.
constexpr float kTurnSlack = 0.03f;      // degrees
constexpr float kPlaceSlack = 0.0002f;   // metres
constexpr float kSizeSlack = 0.0005f;

constexpr float kPlaceStep = 0.0001f;    // of a place in 16 bits, metres
constexpr float kSizeStep = 1.0f / 4096.0f;
constexpr float kMostNumber = 100000.0f; // nothing in the world is further away or larger
constexpr float kDegrees = 57.2957795f;

// How a value goes through a block, two bits each in the byte a bone begins with: a bone is quiet for most of them.
enum Way : uint8_t { kRests = 0, kStays = 1, kMoves = 2, kMovesAndRests = 3 };
constexpr int kPlaceShift = 2, kSizeShift = 4;
constexpr uint8_t kPlaceWide = 0x40, kSizeWide = 0x80;

uint32_t Bits(size_t count) { return count >= 32 ? 0xFFFFFFFFu : (1u << count) - 1u; }
bool Has(uint32_t mask, size_t i) { return (mask >> i & 1u) != 0; }

int CountBits(uint32_t mask) {
  int count = 0;
  for (; mask; mask &= mask - 1) ++count;
  return count;
}

template <typename T>
void Append(std::vector<uint8_t>* out, const T& value) {
  const size_t at = out->size();
  out->resize(at + sizeof(T));
  std::memcpy(out->data() + at, &value, sizeof(T));
}

// One of a bone's values as numbers: three for a place or a size, four for a turn.
struct Kind {
  int numbers;
  float slack;
  float step;    // of the 16-bit form
};
constexpr Kind kTurnKind{4, kTurnSlack, 0}, kPlaceKind{3, kPlaceSlack, kPlaceStep}, kSizeKind{3, kSizeSlack, kSizeStep};

size_t SizeOf(const Kind& kind, bool wide) { return kind.numbers == 4 ? 6 : wide ? 12 : 6; }

void Pack(const Kind& kind, bool wide, const float* value, uint8_t* out) {
  if (kind.numbers == 4) {
    PackTurn(value, out);
  } else if (wide) {
    std::memcpy(out, value, 12);
  } else {
    int16_t small[3];
    for (int i = 0; i < 3; ++i) small[i] = static_cast<int16_t>(std::lround(value[i] / kind.step));
    std::memcpy(out, small, sizeof small);
  }
}

void Unpack(const Kind& kind, bool wide, const uint8_t* in, float* value) {
  if (kind.numbers == 4) {
    UnpackTurn(in, value);
  } else if (wide) {
    std::memcpy(value, in, 12);
  } else {
    int16_t small[3];
    std::memcpy(small, in, sizeof small);
    for (int i = 0; i < 3; ++i) value[i] = static_cast<float>(small[i]) * kind.step;
  }
}

void Mix(const Kind& kind, const float* a, const float* b, float part, float* out) {
  if (kind.numbers == 4) {
    MixTurns(a, b, part, out);
    return;
  }
  for (int i = 0; i < 3; ++i) out[i] = a[i] + (b[i] - a[i]) * part;
}

bool Near(const Kind& kind, const float* a, const float* b) {
  if (kind.numbers == 4) return DegreesApart(a, b) <= kind.slack;
  for (int i = 0; i < 3; ++i) {
    if (!(std::fabs(a[i] - b[i]) <= kind.slack)) return false;
  }
  return true;
}

bool FitsSmall(const Kind& kind, const float* value) {
  for (int i = 0; i < 3; ++i) {
    if (std::fabs(value[i] / kind.step) > 32700.0f) return false;
  }
  return true;
}

// One value of one bone in all the samples of a block, written after the byte its bone begins with.
struct Written {
  Way way = kRests;
  bool wide = false;
};
struct Samples {
  const float* values[kBodyBlock];
  uint32_t rests = 0;
  size_t count = 0;
  const uint32_t* times = nullptr;
};

Written WriteValue(const Kind& kind, const Samples& samples, std::vector<uint8_t>* out) {
  Written written;
  const uint32_t all = Bits(samples.count);
  if ((samples.rests & all) == all) return written;
  for (size_t i = 0; i < samples.count; ++i) {
    if (kind.numbers == 3 && !Has(samples.rests, i) && !FitsSmall(kind, samples.values[i])) written.wide = true;
  }
  const size_t size = SizeOf(kind, written.wide);
  // As they will be read again.
  float read[kBodyBlock][4];
  uint8_t packed[kBodyBlock][12];
  for (size_t i = 0; i < samples.count; ++i) {
    if (Has(samples.rests, i)) continue;
    Pack(kind, written.wide, samples.values[i], packed[i]);
    Unpack(kind, written.wide, packed[i], read[i]);
  }
  const auto put = [&](size_t i) { out->insert(out->end(), packed[i], packed[i] + size); };
  if ((samples.rests & all) == 0) {
    bool stays = true;
    for (size_t i = 1; i < samples.count && stays; ++i) stays = Near(kind, read[0], samples.values[i]);
    if (stays) {
      written.way = kStays;
      put(0);
      return written;
    }
  }
  uint32_t keys = 0;
  for (size_t first = 0; first < samples.count;) {
    if (Has(samples.rests, first)) {
      ++first;
      continue;
    }
    size_t last = first;
    while (last + 1 < samples.count && !Has(samples.rests, last + 1)) ++last;
    size_t key = first;
    keys |= 1u << key;
    while (key < last) {
      // As far as a straight way between two keys stays with every sample.
      size_t next = key + 1;
      while (next < last) {
        const size_t further = next + 1;
        bool good = true;
        for (size_t i = key + 1; i < further && good; ++i) {
          const float part = static_cast<float>(samples.times[i] - samples.times[key]) / static_cast<float>(samples.times[further] - samples.times[key]);
          float there[4];
          Mix(kind, read[key], read[further], part, there);
          good = Near(kind, there, samples.values[i]);
        }
        if (!good) break;
        next = further;
      }
      key = next;
      keys |= 1u << key;
    }
    first = last + 1;
  }
  written.way = (samples.rests & all) == 0 ? kMoves : kMovesAndRests;
  Append(out, keys);
  if (written.way == kMovesAndRests) Append(out, static_cast<uint32_t>(samples.rests & all));
  for (size_t i = 0; i < samples.count; ++i) {
    if (Has(keys, i)) put(i);
  }
  return written;
}

// The same as it lies in a block's bytes.
struct Laid {
  Way way = kRests;
  bool wide = false;
  uint32_t keys = 0;
  uint32_t rests = 0;
  const uint8_t* values = nullptr;
};

// Steps over one value; false when the bytes end before it does or say what no writer says.
bool Step(const Kind& kind, Way way, bool wide, size_t count, const uint8_t** at, const uint8_t* end, Laid* laid) {
  laid->way = way;
  laid->wide = wide;
  laid->keys = 0;
  laid->rests = 0;
  laid->values = *at;
  if (way == kRests) {
    laid->rests = Bits(count);
    return true;
  }
  const size_t masks = way == kStays ? 0 : way == kMoves ? 4 : 8;
  if (static_cast<size_t>(end - *at) < masks) return false;
  if (way != kStays) std::memcpy(&laid->keys, *at, 4);
  if (way == kMovesAndRests) std::memcpy(&laid->rests, *at + 4, 4);
  laid->values = *at + masks;
  const size_t bytes = SizeOf(kind, wide) * (way == kStays ? 1 : static_cast<size_t>(CountBits(laid->keys)));
  if (static_cast<size_t>(end - laid->values) < bytes) return false;
  *at = laid->values + bytes;
  return true;
}

// The keys a value that moves has at the samples or beside them.
void KeysAround(const Laid& laid, size_t count, size_t from, size_t to, size_t* a, size_t* b) {
  *a = from;
  *b = to;
  while (*a > 0 && !Has(laid.keys, *a)) --*a;
  while (*b + 1 < count && !Has(laid.keys, *b)) ++*b;
}

void ReadKey(const Kind& kind, const Laid& laid, size_t key, float* value) {
  Unpack(kind, laid.wide, laid.values + SizeOf(kind, laid.wide) * static_cast<size_t>(CountBits(laid.keys & Bits(key))), value);
}

void MixKeys(const Kind& kind, uint32_t from, uint32_t to, const float* a, const float* b, double ticks, float* out) {
  const double way = static_cast<double>(to) - from;
  const float part = way > 0 ? static_cast<float>(std::clamp((ticks - from) / way, 0.0, 1.0)) : 0.0f;
  Mix(kind, a, b, part, out);
}

// A value at a sample (`from` == `to`) or between two that both have one.
struct ReadValue {
  const Kind& kind;
  const Laid& laid;
  void operator()(const std::vector<uint32_t>& times, size_t from, size_t to, double ticks, float* out) const {
    if (laid.way == kStays) {
      Unpack(kind, laid.wide, laid.values, out);
      return;
    }
    size_t a = 0, b = 0;
    KeysAround(laid, times.size(), from, to, &a, &b);
    if (a == b) {
      ReadKey(kind, laid, a, out);
      return;
    }
    float one[4], other[4];
    ReadKey(kind, laid, a, one);
    ReadKey(kind, laid, b, other);
    MixKeys(kind, times[a], times[b], one, other, ticks, out);
  }
};

// The same of a value that moves, with the two keys kept that it was last between.
struct Moves {
  const Kind* kind = nullptr;
  size_t bone = 0;
  uint8_t bit = 0;           // kTurnMissing and the like
  Laid laid;
  size_t a = kBodyBlock, b = kBodyBlock;
  float one[4] = {}, other[4] = {};

  void operator()(const std::vector<uint32_t>& times, size_t from, size_t to, double ticks, float* out) {
    size_t now_a = 0, now_b = 0;
    KeysAround(laid, times.size(), from, to, &now_a, &now_b);
    if (now_a != a) {
      if (now_a == b) std::memcpy(one, other, sizeof one);
      else ReadKey(*kind, laid, now_a, one);
      a = now_a;
    }
    if (now_b != b) {
      if (now_b == a) std::memcpy(other, one, sizeof other);
      else ReadKey(*kind, laid, now_b, other);
      b = now_b;
    }
    if (a == b) std::memcpy(out, one, sizeof(float) * static_cast<size_t>(kind->numbers));
    else MixKeys(*kind, times[a], times[b], one, other, ticks, out);
  }
};

// What the value is at the moment, `value` one of the two above. `missing`: a sample beside it was made with few of the
// bones and has none.
template <typename Value>
BodyIs Tell(const Laid& laid, const Moment& moment, bool* missing, float* out, Value&& value) {
  const std::vector<uint32_t>& times = moment.block->times;
  const bool from_rests = Has(laid.rests, moment.from), to_rests = Has(laid.rests, moment.to);
  *missing = (from_rests && Has(moment.block->low, moment.from)) || (to_rests && Has(moment.block->low, moment.to));
  if (from_rests && to_rests) return BodyIs::Rest;
  if (!from_rests && !to_rests) {
    value(times, moment.from, moment.to, moment.ticks, out);
    return BodyIs::Value;
  }
  const bool nearer_from = moment.ticks - times[moment.from] <= times[moment.to] - moment.ticks;
  if (!*missing && (nearer_from ? from_rests : to_rests)) return BodyIs::Rest;
  const size_t one = from_rests ? moment.to : moment.from;
  value(times, one, one, times[one], out);
  return BodyIs::Value;
}

constexpr uint8_t kTurnMissing = 1, kPlaceMissing = 2, kSizeMissing = 4;

// Steps over the three values of a block's next bone.
bool StepBone(size_t count, const uint8_t** at, const uint8_t* end, Laid* turn, Laid* place, Laid* size) {
  if (*at >= end) return false;
  const uint8_t code = *(*at)++;
  return Step(kTurnKind, static_cast<Way>(code & 3), false, count, at, end, turn) &&
         Step(kPlaceKind, static_cast<Way>(code >> kPlaceShift & 3), (code & kPlaceWide) != 0, count, at, end, place) &&
         Step(kSizeKind, static_cast<Way>(code >> kSizeShift & 3), (code & kSizeWide) != 0, count, at, end, size);
}

// The first `most` bones at the moment, the body's own place before them.
bool ReadMoment(const BodyTrack& track, const Moment& moment, size_t most, std::vector<BodyBone>* out, std::vector<uint8_t>* missing) {
  const BodyBlock& block = *moment.block;
  const size_t bones = std::min(most, track.layouts[block.layout].bones() + 1);
  out->resize(bones);
  missing->assign(bones, 0);
  const uint8_t* at = block.data.data();
  const uint8_t* const end = at + block.data.size();
  bool any = false;
  for (size_t i = 0; i < bones; ++i) {
    BodyBone& bone = (*out)[i];
    bone = BodyBone{};
    Laid turn, place, size;
    if (!StepBone(block.times.size(), &at, end, &turn, &place, &size)) return false;
    bool gone = false;
    bone.turn_is = Tell(turn, moment, &gone, bone.turn, ReadValue{kTurnKind, turn});
    if (gone) (*missing)[i] |= kTurnMissing;
    bone.place_is = Tell(place, moment, &gone, bone.place, ReadValue{kPlaceKind, place});
    if (gone) (*missing)[i] |= kPlaceMissing;
    bone.size_is = Tell(size, moment, &gone, bone.size, ReadValue{kSizeKind, size});
    if (gone) (*missing)[i] |= kSizeMissing;
    any = any || (*missing)[i] != 0;
  }
  if (!any) missing->clear();
  return true;
}

Moment SampleOf(const BodyBlock& block, size_t index) { return {&block, index, index, static_cast<double>(block.times[index])}; }

// The last block that begins at a moment or before it, or else the first.
size_t BlockAt(const BodyTrack& track, double ticks) {
  const auto after = std::upper_bound(track.blocks.begin(), track.blocks.end(), ticks,
                                      [](double at, const BodyBlock& block) { return at < static_cast<double>(block.times.front()); });
  return after == track.blocks.begin() ? 0 : static_cast<size_t>(after - track.blocks.begin()) - 1;
}

// The sample made at a time of the track, and its block.
Moment SampleAt(const BodyTrack& track, uint32_t time, size_t* in) {
  *in = BlockAt(track, time);
  const std::vector<uint32_t>& times = track.blocks[*in].times;
  const auto found = std::lower_bound(times.begin(), times.end(), time);
  return SampleOf(track.blocks[*in], std::min(static_cast<size_t>(found - times.begin()), times.size() - 1));
}

// The leap a moment lies in, between its two ends; null for none.
const BodyLeap* LeapOver(const std::vector<BodyLeap>& leaps, double ticks) {
  const auto leap = std::upper_bound(leaps.begin(), leaps.end(), ticks, [](double at, const BodyLeap& one) { return at < one.after; });
  return leap != leaps.end() && leap->before < ticks ? &*leap : nullptr;
}

// The nearest sample before (`step` -1) or after (1) one that was made with all of the bones, among those of the same
// groups; never one that lies in a leap. False when there is none.
bool WholeSample(const BodyTrack& track, size_t block, size_t index, int step, Moment* out) {
  const uint16_t layout = track.blocks[block].layout;
  for (;;) {
    const BodyBlock& here = track.blocks[block];
    if (!Has(here.low, index) && !LeapOver(track.leaps, here.times[index])) {
      *out = SampleOf(here, index);
      return true;
    }
    if (step < 0 ? index > 0 : index + 1 < here.times.size()) {
      index = step < 0 ? index - 1 : index + 1;
      continue;
    }
    if (step < 0 ? block == 0 : block + 1 >= track.blocks.size()) return false;
    block = step < 0 ? block - 1 : block + 1;
    if (track.blocks[block].layout != layout) return false;
    index = step < 0 ? track.blocks[block].times.size() - 1 : 0;
  }
}

constexpr float kHeldElsewhere = 0.02f;   // metres

// A value that is missing, from the whole samples before and after it. `holds`: a place where a thing is held, which has no
// way from one hold to another.
void Fill(const Kind& kind, BodyIs* is, float* value, const BodyIs* before_is, const float* before, const BodyIs* after_is, const float* after,
          float part, bool holds = false) {
  if (!before_is && !after_is) {
    // It was never seen with all its bones: what the game does with them is as good as anything.
    if (*is != BodyIs::Value) *is = BodyIs::Live;
    return;
  }
  const bool nearer_before = before_is && (!after_is || part <= 0.5f);
  const auto elsewhere = [&] {
    float apart = 0;
    for (int i = 0; i < kind.numbers; ++i) apart += (after[i] - before[i]) * (after[i] - before[i]);
    return apart > kHeldElsewhere * kHeldElsewhere;
  };
  if (before_is && after_is && *before_is == BodyIs::Value && *after_is == BodyIs::Value && !(holds && elsewhere())) {
    Mix(kind, before, after, part, value);
    *is = BodyIs::Value;
    return;
  }
  *is = nearer_before ? *before_is : *after_is;
  std::memcpy(value, nearer_before ? before : after, sizeof(float) * static_cast<size_t>(kind.numbers));
}

// The whole samples before and after a moment, null where there is none.
struct Around {
  const std::vector<BodyBone>* before = nullptr;
  const std::vector<BodyBone>* behind = nullptr;
  double before_ticks = 0, behind_ticks = 0;
};

// Every value `missing` names, from those. `holding`: BodyReader::HoldsWith, of the bones after the body's own place.
template <typename BoneOf>
void FillIn(const std::vector<uint8_t>& missing, const Around& around, const std::vector<uint8_t>* holding, double ticks, const BoneOf& bone_of) {
  const double way = around.before && around.behind ? around.behind_ticks - around.before_ticks : 0;
  const float part = way > 0 ? static_cast<float>(std::clamp((ticks - around.before_ticks) / way, 0.0, 1.0)) : 0.0f;
  for (size_t i = 0; i < missing.size(); ++i) {
    if (missing[i] == 0) continue;
    BodyBone& bone = bone_of(i);
    const BodyBone* a = around.before ? &(*around.before)[i] : nullptr;
    const BodyBone* b = around.behind ? &(*around.behind)[i] : nullptr;
    if (missing[i] & kTurnMissing) {
      Fill(kTurnKind, &bone.turn_is, bone.turn, a ? &a->turn_is : nullptr, a ? a->turn : nullptr, b ? &b->turn_is : nullptr, b ? b->turn : nullptr, part);
    }
    if (missing[i] & kPlaceMissing) {
      const bool holds = holding && i > 0 && i <= holding->size() && (*holding)[i - 1] != 0;
      Fill(kPlaceKind, &bone.place_is, bone.place, a ? &a->place_is : nullptr, a ? a->place : nullptr, b ? &b->place_is : nullptr, b ? b->place : nullptr,
           part, holds);
    }
    if (missing[i] & kSizeMissing) {
      Fill(kSizeKind, &bone.size_is, bone.size, a ? &a->size_is : nullptr, a ? a->size : nullptr, b ? &b->size_is : nullptr, b ? b->size : nullptr, part);
    }
  }
}

// Which samples a second lies between, and their block. In a leap it is the nearer end of it, whatever lies between the two.
Moment MomentOf(const BodyTrack& track, double seconds, size_t* in) {
  const double ticks = seconds * kBodyTicks;
  if (const BodyLeap* const leap = LeapOver(track.leaps, ticks)) {
    return SampleAt(track, ticks - leap->before <= leap->after - ticks ? leap->before : leap->after, in);
  }
  *in = BlockAt(track, ticks);
  const BodyBlock& here = track.blocks[*in];
  if (ticks <= here.times.front()) return SampleOf(here, 0);
  if (ticks >= here.times.back()) {
    // Between two blocks that do not touch there is no pose of its own: the nearer one's.
    if (*in + 1 < track.blocks.size() && track.blocks[*in + 1].times.front() - ticks < ticks - here.times.back()) {
      ++*in;
      return SampleOf(track.blocks[*in], 0);
    }
    return SampleOf(here, here.times.size() - 1);
  }
  const auto next = std::upper_bound(here.times.begin(), here.times.end(), ticks, [](double at, uint32_t time) { return at < time; });
  const size_t to = static_cast<size_t>(next - here.times.begin());
  if (ticks == here.times[to - 1]) return SampleOf(here, to - 1);
  return {&here, to - 1, to, ticks};
}

// How much a pose is another one a sample later, in degrees a bone, by the bones that have a turn in both; the first is the
// body's own place and does not count. Below 0 with too few of them.
float PoseChange(const std::vector<BodyBone>& a, const std::vector<BodyBone>& b) {
  float sum = 0;
  size_t bones = 0;
  for (size_t i = 1; i < a.size() && i < b.size(); ++i) {
    if (a[i].turn_is != BodyIs::Value || b[i].turn_is != BodyIs::Value) continue;
    sum += DegreesApart(a[i].turn, b[i].turn);
    ++bones;
  }
  return bones < kPoseLeapFewest ? -1.0f : sum / static_cast<float>(bones);
}

// Whether the last sample before the leap to roots[to] has the pose of the new place already (kPoseLeapAtLeast), and the one
// before that is one to be shown instead.
bool PoseCameFirst(const BodyTrack& track, const std::vector<BodyRoot>& roots, size_t to) {
  size_t in = 0;
  const uint16_t layout = SampleAt(track, roots[to].at, &in).block->layout;
  const std::vector<BodyGroup>& groups = track.layouts[layout].groups;
  if (groups.empty()) return false;
  const size_t most = 1 + std::min<size_t>(kPoseLeapBones, groups.front().bones);
  // By how many samples each is before roots[to].
  std::vector<BodyBone> poses[4];
  std::vector<uint8_t> missing;
  const auto read = [&](size_t back) {
    if (to < back || (back > 0 && (roots[to - back + 1].at - roots[to - back].at) / kBodyTicks > kBodyGap)) return false;
    const Moment sample = SampleAt(track, roots[to - back].at, &in);
    return sample.block->layout == layout && ReadMoment(track, sample, most, &poses[back], &missing);
  };
  if (!read(0) || !read(1) || !read(2) || roots[to - 2].body.place_is != BodyIs::Value) return false;
  const float before_it = PoseChange(poses[2], poses[1]);
  // How much it changes in the step to roots[to - back]. Of one that is shorter than the step before the leap: how much it would
  // in as long a time.
  const auto beside = [&](size_t back) {
    const float lasts = static_cast<float>(roots[to - back].at - roots[to - back - 1].at);
    return PoseChange(poses[back + 1], poses[back]) * std::max(1.0f, static_cast<float>(roots[to - 1].at - roots[to - 2].at) / lasts);
  };
  const float with_it = beside(0);
  // With no look before those the step to the new place tells how they move.
  const float usual = read(3) ? beside(2) : with_it;
  return with_it >= 0 && usual >= 0 && before_it >= kPoseLeapAtLeast && before_it > with_it && before_it >= kPoseLeapTimes * usual;
}

}  // namespace

// The block last read from: what is the same in all of its moments, and the values that move. And the whole samples the
// last moment was filled in from.
struct BodyReader::Kept {
  const BodyBlock* block = nullptr;
  std::vector<BodyBone> bones;   // the body's own place first
  std::vector<uint8_t> rests;    // kTurnMissing and the like: the values that rest all through
  std::vector<Moves> moves;

  struct Whole {
    const BodyBlock* block = nullptr;
    size_t sample = 0;
    std::vector<BodyBone> bones;
  };
  Whole before, behind;

  bool TakeApart(const BodyTrack& track, const BodyBlock& from) {
    block = nullptr;
    bones.assign(track.layouts[from.layout].bones() + 1, BodyBone{});
    rests.assign(bones.size(), 0);
    moves.clear();
    const uint8_t* at = from.data.data();
    const uint8_t* const end = at + from.data.size();
    for (size_t i = 0; i < bones.size(); ++i) {
      Laid turn, place, size;
      if (!StepBone(from.times.size(), &at, end, &turn, &place, &size)) return false;
      const auto take = [&](const Kind& kind, uint8_t bit, const Laid& laid, BodyIs* is, float* value) {
        if (laid.way == kRests) {
          rests[i] |= bit;
        } else if (laid.way == kStays) {
          Unpack(kind, laid.wide, laid.values, value);
          *is = BodyIs::Value;
        } else {
          Moves one;
          one.kind = &kind;
          one.bone = i;
          one.bit = bit;
          one.laid = laid;
          moves.push_back(one);
        }
      };
      take(kTurnKind, kTurnMissing, turn, &bones[i].turn_is, bones[i].turn);
      take(kPlaceKind, kPlaceMissing, place, &bones[i].place_is, bones[i].place);
      take(kSizeKind, kSizeMissing, size, &bones[i].size_is, bones[i].size);
    }
    block = &from;
    return true;
  }
};

BodyReader::BodyReader() = default;
BodyReader::~BodyReader() = default;
void BodyReader::Forget() {
  kept_.reset();
  holding_.clear();
  lies_.clear();
}

void BodyReader::HoldsWith(int layout, std::vector<uint8_t> bones) {
  if (layout < 0 || static_cast<size_t>(layout) >= kBodyMostLayouts) return;
  if (holding_.size() <= static_cast<size_t>(layout)) holding_.resize(static_cast<size_t>(layout) + 1);
  holding_[static_cast<size_t>(layout)] = std::move(bones);
}
const std::vector<uint8_t>* BodyReader::Holding(int layout) const {
  return static_cast<size_t>(layout) < holding_.size() ? &holding_[static_cast<size_t>(layout)] : nullptr;
}

void BodyReader::LiesAt(size_t fall, const float lies[4]) {
  Lies one;
  one.fall = fall;
  std::memcpy(one.turn, lies, sizeof one.turn);
  lies_.push_back(one);
}

// The lean of the body in a fall that was recorded without it.
void BodyReader::Lean(const BodyTrack& track, double ticks, const BodyBone& body, BodyBone* root) const {
  const OldFall* const fall = OldFallAt(track.falls, ticks);
  if (!fall) return;
  if (fall->known) {
    LeanOver(*fall, fall->lies, ticks, body, root);
    return;
  }
  const size_t which = static_cast<size_t>(fall - track.falls.data());
  for (const Lies& one : lies_) {
    if (one.fall == which) return LeanOver(*fall, one.turn, ticks, body, root);
  }
}

size_t BodyLayout::bones() const {
  size_t count = 0;
  for (const BodyGroup& group : groups) count += group.bones;
  return count;
}

double BodyTrack::first() const { return blocks.empty() ? 0 : blocks.front().times.front() / kBodyTicks; }
double BodyTrack::last() const { return blocks.empty() ? 0 : blocks.back().times.back() / kBodyTicks; }

size_t BodyTrack::bytes() const {
  size_t bytes = 64;
  for (const BodyLayout& layout : layouts) bytes += 8 + layout.groups.size() * 8;
  for (const BodyBlock& block : blocks) bytes += sizeof(BodyBlock) + block.times.size() * 4 + block.data.size();
  return bytes + held.size() * sizeof(HeldSpan) + back.size() * sizeof(BackGunSpan);
}

uint32_t BodyGroupKey(const uint32_t* words, size_t bones, size_t stride) {
  // The rest turn and place of every bone. The fourth number of either says nothing of its own.
  uint32_t key = 2166136261u;
  for (size_t bone = 0; bone < bones; ++bone) {
    for (const size_t word : {0u, 1u, 2u, 4u, 5u, 6u}) {
      key ^= words[bone * stride + word];
      key *= 16777619u;
    }
  }
  return key;
}

int LongestTrackOf(const std::vector<BodyTrack>& tracks, uint64_t model, const std::vector<int>& but) {
  int longest = -1;
  double most = 0;
  for (size_t i = 0; i < tracks.size(); ++i) {
    if (tracks[i].model != model || std::find(but.begin(), but.end(), static_cast<int>(i)) != but.end()) continue;
    double seen = 0;
    for (const BodyStretch& stretch : tracks[i].seen) seen += stretch.until - stretch.from;
    if (longest < 0 || seen > most) {
      longest = static_cast<int>(i);
      most = seen;
    }
  }
  return longest;
}

std::vector<int> TracksOfOne(const std::vector<BodyTrack>& tracks, uint64_t model, const std::vector<int>& but) {
  std::vector<int> out, asked = but;
  size_t layouts = 0;
  for (int next = 0; (next = LongestTrackOf(tracks, model, asked)) >= 0;) {
    asked.push_back(next);
    const BodyTrack& track = tracks[static_cast<size_t>(next)];
    const bool apart = std::all_of(out.begin(), out.end(), [&](int had) {
      const BodyTrack& other = tracks[static_cast<size_t>(had)];
      return track.last() <= other.first() || track.first() >= other.last();
    });
    if (track.empty() || !apart || layouts + track.layouts.size() > kBodyMostLayouts) continue;
    layouts += track.layouts.size();
    out.push_back(next);
  }
  return out;
}

void JoinTracks(std::vector<BodyTrack>* tracks, const std::vector<int>& of_one) {
  if (of_one.size() < 2) return;
  std::vector<int> order = of_one;
  std::sort(order.begin(), order.end(), [&](int a, int b) { return (*tracks)[static_cast<size_t>(a)].first() < (*tracks)[static_cast<size_t>(b)].first(); });
  std::vector<BodyLayout> layouts;
  std::vector<BodyBlock> blocks;
  std::vector<HeldSpan> held;
  const bool to_the_end = (*tracks)[static_cast<size_t>(order.back())].to_the_end;
  std::vector<BackGunSpan> back;
  for (const int part : order) {
    BodyTrack& track = (*tracks)[static_cast<size_t>(part)];
    std::vector<uint16_t> now;   // where each of its layouts is among all
    for (BodyLayout& layout : track.layouts) {
      const auto known = std::find(layouts.begin(), layouts.end(), layout);
      now.push_back(static_cast<uint16_t>(known - layouts.begin()));
      if (known == layouts.end()) layouts.push_back(std::move(layout));
    }
    for (BodyBlock& block : track.blocks) {
      block.layout = now[block.layout];
      blocks.push_back(std::move(block));
    }
    held.insert(held.end(), track.held.begin(), track.held.end());
    back.insert(back.end(), track.back.begin(), track.back.end());
    track.back.clear();
    track.layouts.clear();
    track.blocks.clear();
    track.held.clear();
    track.leaps.clear();
    track.falls.clear();
    track.seen.clear();
    track.ends = BodyEnd::Moves;
    track.to_the_end = track.lies_down = false;
  }
  BodyTrack& joined = (*tracks)[static_cast<size_t>(of_one.front())];
  joined.layouts = std::move(layouts);
  joined.blocks = std::move(blocks);
  CutToRoom(&held);
  if (back.size() > kMostBackGuns) back.resize(kMostBackGuns);
  joined.back = std::move(back);
  joined.held = std::move(held);
  joined.to_the_end = to_the_end;
  WorkOut(&joined);
}

bool FewBones(const BodyBone* bones, size_t count) {
  if (count < 300) return false;
  size_t rests = 0;
  for (size_t i = 0; i < count; ++i) rests += bones[i].turn_is == BodyIs::Rest ? 1 : 0;
  return rests * 100 > count * 45;
}

void MixTurns(const float a[4], const float b[4], float part, float out[4]) {
  const float same = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0 ? -1.0f : 1.0f;
  float mixed[4], length = 0;
  for (int i = 0; i < 4; ++i) {
    mixed[i] = a[i] * (1.0f - part) + b[i] * same * part;
    length += mixed[i] * mixed[i];
  }
  length = std::sqrt(length);
  if (!(length > 1e-6f)) {
    std::memcpy(out, part < 0.5f ? a : b, 4 * sizeof(float));
    return;
  }
  for (int i = 0; i < 4; ++i) out[i] = mixed[i] / length;
}

float DegreesApart(const float a[4], const float b[4]) {
  // By the difference, not the product: an arc cosine near one is no better than a hundredth of a degree.
  const float same = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0 ? -1.0f : 1.0f;
  float apart = 0;
  for (int i = 0; i < 4; ++i) apart += (a[i] - b[i] * same) * (a[i] - b[i] * same);
  return 4.0f * std::asin(std::min(1.0f, std::sqrt(apart) * 0.5f)) * kDegrees;
}

void PackTurn(const float turn[4], uint8_t out[6]) {
  int largest = 0;
  for (int i = 1; i < 4; ++i) {
    if (std::fabs(turn[i]) > std::fabs(turn[largest])) largest = i;
  }
  const float sign = turn[largest] < 0 ? -1.0f : 1.0f;
  uint64_t bits = static_cast<uint64_t>(largest);
  int shift = 2;
  for (int i = 0; i < 4; ++i) {
    if (i == largest) continue;
    const float whole = std::clamp(turn[i] * sign * 1.41421356f, -1.0f, 1.0f) * 16383.0f;
    bits |= static_cast<uint64_t>(std::lround(whole) + 16383) << shift;
    shift += 15;
  }
  std::memcpy(out, &bits, 6);
}

void UnpackTurn(const uint8_t in[6], float turn[4]) {
  uint64_t bits = 0;
  std::memcpy(&bits, in, 6);
  const int largest = static_cast<int>(bits & 3);
  float rest = 1.0f;
  int shift = 2;
  for (int i = 0; i < 4; ++i) {
    if (i == largest) continue;
    turn[i] = static_cast<float>(static_cast<int>(bits >> shift & 0x7FFF) - 16383) / (16383.0f * 1.41421356f);
    rest -= turn[i] * turn[i];
    shift += 15;
  }
  turn[largest] = std::sqrt(std::max(0.0f, rest));
  // Three numbers no turn has are possible in a damaged file.
  const float length = std::sqrt(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2] + turn[3] * turn[3]);
  for (int i = 0; i < 4; ++i) turn[i] /= length;
}

bool BodyWriter::Add(double seconds, const BodyLayout& layout, const BodyBone& body, const BodyBone* bones, size_t count) {
  if (!(seconds >= 0) || seconds * kBodyTicks > 4.0e9 || count == 0 || count > kBodyMostBones || layout.groups.size() > kBodyMostGroups ||
      layout.bones() != count) {
    return false;
  }
  const uint32_t tick = static_cast<uint32_t>(std::llround(seconds * kBodyTicks));
  if (!times_.empty() && tick <= times_.back()) return false;
  if (times_.empty() && !track_->blocks.empty() && tick <= track_->blocks.back().times.back()) return false;
  if (layout_ < 0 || !(track_->layouts[static_cast<size_t>(layout_)] == layout)) {
    const auto known = std::find(track_->layouts.begin(), track_->layouts.end(), layout);
    if (known == track_->layouts.end() && track_->layouts.size() >= kBodyMostLayouts) return false;
    Flush(false);
    layout_ = static_cast<int>(known - track_->layouts.begin());
    if (known == track_->layouts.end()) track_->layouts.push_back(layout);
    bones_ = count + 1;
  }
  if (!times_.empty() && (tick - times_.back()) / kBodyTicks > kBodyGap) Flush(false);
  if (times_.size() >= kBodyBlock) Flush(true);
  if (times_.empty()) {
    low_ = 0;
    carried_ = false;
    held_.clear();
  }
  const size_t at = times_.size() * bones_;
  held_.resize(at + bones_);
  for (size_t i = 0; i < bones_; ++i) {
    BodyBone bone = i == 0 ? body : bones[i - 1];
    const auto settle = [](BodyIs* is, const float* value, int numbers, bool turn) {
      if (*is != BodyIs::Value) {
        *is = BodyIs::Rest;
        return;
      }
      float length = 0;
      for (int k = 0; k < numbers; ++k) {
        if (!std::isfinite(value[k]) || std::fabs(value[k]) > kMostNumber) *is = BodyIs::Rest;
        length += value[k] * value[k];
      }
      if (turn && !(length > 0.25f && length < 4.0f)) *is = BodyIs::Rest;
    };
    settle(&bone.turn_is, bone.turn, 4, true);
    settle(&bone.place_is, bone.place, 3, false);
    settle(&bone.size_is, bone.size, 3, false);
    if (bone.turn_is == BodyIs::Value) {
      const float length = std::sqrt(bone.turn[0] * bone.turn[0] + bone.turn[1] * bone.turn[1] + bone.turn[2] * bone.turn[2] + bone.turn[3] * bone.turn[3]);
      for (float& v : bone.turn) v /= length;
    }
    held_[at + i] = bone;
  }
  if (FewBones(bones, count)) low_ |= 1u << times_.size();
  times_.push_back(tick);
  ++samples_;
  return true;
}

void BodyWriter::Rest() {
  if (!(carried_ && times_.size() == 1)) Flush(true);
  if (times_.empty()) held_.clear();
  held_.shrink_to_fit();
}

void BodyWriter::Flush(bool goes_on) {
  if (times_.empty() || (carried_ && times_.size() == 1)) {
    times_.clear();
    carried_ = false;
    return;
  }
  BodyBlock block;
  block.layout = static_cast<uint16_t>(layout_);
  block.times = times_;
  block.low = low_;
  const size_t count = times_.size();
  std::vector<uint8_t> value;
  for (size_t i = 0; i < bones_; ++i) {
    Samples turn, place, size;
    turn.count = place.count = size.count = count;
    turn.times = place.times = size.times = times_.data();
    for (size_t k = 0; k < count; ++k) {
      const BodyBone& bone = held_[k * bones_ + i];
      turn.values[k] = bone.turn;
      place.values[k] = bone.place;
      size.values[k] = bone.size;
      if (bone.turn_is != BodyIs::Value) turn.rests |= 1u << k;
      if (bone.place_is != BodyIs::Value) place.rests |= 1u << k;
      if (bone.size_is != BodyIs::Value) size.rests |= 1u << k;
    }
    value.clear();
    const Written a = WriteValue(kTurnKind, turn, &value);
    const Written b = WriteValue(kPlaceKind, place, &value);
    const Written c = WriteValue(kSizeKind, size, &value);
    block.data.push_back(static_cast<uint8_t>(a.way | b.way << kPlaceShift | c.way << kSizeShift | (b.wide ? kPlaceWide : 0) | (c.wide ? kSizeWide : 0)));
    block.data.insert(block.data.end(), value.begin(), value.end());
  }
  block.data.shrink_to_fit();
  track_->blocks.push_back(std::move(block));
  if (!goes_on) {
    times_.clear();
    carried_ = false;
    return;
  }
  // The next block begins with this one's last sample, so every moment lies between two samples of one block.
  std::copy(held_.begin() + static_cast<ptrdiff_t>((count - 1) * bones_), held_.begin() + static_cast<ptrdiff_t>(count * bones_), held_.begin());
  held_.resize(bones_);
  low_ = low_ >> (count - 1) & 1u;
  times_.assign(1, times_.back());
  carried_ = true;
}

void BodyWriter::Finish() {
  Flush(false);
  WorkOut(track_);
}

std::vector<BodyRoot> RootsOf(const BodyTrack& track) {
  std::vector<BodyRoot> out;
  size_t samples = 0;
  for (const BodyBlock& block : track.blocks) samples += block.times.size();
  out.reserve(samples);
  std::vector<BodyBone> bones;
  std::vector<uint8_t> missing;
  for (const BodyBlock& block : track.blocks) {
    for (size_t i = 0; i < block.times.size(); ++i) {
      // A block may begin with the last sample of the one before.
      if (!out.empty() && block.times[i] <= out.back().at) continue;
      if (!ReadMoment(track, SampleOf(block, i), 2, &bones, &missing)) break;
      BodyRoot one;
      one.at = block.times[i];
      one.few = Has(block.low, i);
      one.body = bones[0];
      if (bones.size() > 1) one.root = bones[1];
      out.push_back(one);
    }
  }
  return out;
}

void WorkOut(BodyTrack* track) {
  const std::vector<BodyRoot> roots = RootsOf(*track);
  track->falls = OldFallsOf(roots);
  std::vector<WayPoint> way;
  way.reserve(roots.size());
  for (const BodyRoot& one : roots) {
    way.push_back({one.at / kBodyTicks, {one.body.place[0], one.body.place[1], one.body.place[2]}, one.body.place_is == BodyIs::Value});
  }
  std::vector<bool> leapt(roots.size(), false);
  for (const size_t at : LeapsOf(way, kBodyGap)) leapt[at] = true;
  track->leaps.clear();
  size_t fall = 0;
  for (size_t i = 1; i < roots.size(); ++i) {
    while (fall < track->falls.size() && track->falls[fall].until < roots[i - 1].at) ++fall;
    const bool fell = fall < track->falls.size() && track->falls[fall].until == roots[i - 1].at;
    bool leaps = leapt[i] || fell;
    if (!leaps && way[i].seconds - way[i - 1].seconds > kBodyGap && way[i].placed && way[i - 1].placed) {
      float apart = 0;
      for (int k = 0; k < 3; ++k) apart += (way[i].place[k] - way[i - 1].place[k]) * (way[i].place[k] - way[i - 1].place[k]);
      leaps = apart > kLeapAtLeast * kLeapAtLeast;
    }
    if (!leaps) continue;
    BodyLeap leap;
    leap.before = roots[i - 1].at;
    leap.after = roots[i].at;
    // The first sample at one place is not the odd one before the next.
    const bool just_there = !track->leaps.empty() && track->leaps.back().after == leap.before;
    if (leapt[i] && !fell && !just_there && PoseCameFirst(*track, roots, i)) {
      leap.before = roots[i - 2].at;
      leap.pose_first = true;
    }
    track->leaps.push_back(leap);
  }
  track->seen = SeenStretches(*track);
  track->ends = EndOf(*track);
  track->lies_down = LiesAtTheEnd(*track);
}

std::string LeapsSaid(const std::vector<BodyTrack>& tracks, const std::vector<int>& leads) {
  struct Named {
    double second = 0, metres = 0;
    bool pose_first = false;
  };
  std::vector<Named> named;
  size_t times = 0, pose_first = 0;
  BodyReader reader;
  for (size_t i = 0; i < tracks.size(); ++i) {
    const BodyTrack& track = tracks[i];
    const bool lead = std::find(leads.begin(), leads.end(), static_cast<int>(i)) != leads.end();
    for (const BodyLeap& leap : track.leaps) {
      // Not who was seen elsewhere after a while, and not the end of a fall.
      const bool in_a_step = leap.pose_first || (leap.after - leap.before) / kBodyTicks <= kBodyGap;
      if (!in_a_step || std::any_of(track.falls.begin(), track.falls.end(), [&](const OldFall& fall) { return fall.until == leap.before; })) continue;
      ++times;
      if (leap.pose_first) ++pose_first;
      BodyBone was, is;
      if (!lead || !reader.BodyAt(track, leap.before / kBodyTicks, &was) || !reader.BodyAt(track, leap.after / kBodyTicks, &is)) continue;
      const double metres = std::hypot(is.place[0] - was.place[0], is.place[1] - was.place[1], is.place[2] - was.place[2]);
      named.push_back({leap.after / kBodyTicks, metres, leap.pose_first});
    }
  }
  if (times == 0) return {};
  char text[160];
  std::snprintf(text, sizeof text, "movement: %zu times somebody was put elsewhere from one tick to the next, %zu with the pose a tick before the place",
                times, pose_first);
  std::string said = text;
  std::stable_sort(named.begin(), named.end(), [](const Named& a, const Named& b) { return a.second < b.second; });
  for (size_t i = 0; i < std::min(named.size(), kLeapsNamed); ++i) {
    std::snprintf(text, sizeof text, "%s%.2f s %.1f m%s", i == 0 ? "; the leads: " : ", ", named[i].second, named[i].metres,
                  named[i].pose_first ? " (pose first)" : "");
    said += text;
  }
  if (named.size() > kLeapsNamed) said += " and " + std::to_string(named.size() - kLeapsNamed) + " more";
  return said;
}

void SayWhoIsSeenToTheEnd(std::vector<BodyTrack>* tracks) {
  double last = 0;
  for (const BodyTrack& track : *tracks) last = std::max(last, track.last());
  for (BodyTrack& track : *tracks) track.to_the_end = !track.empty() && track.last() >= last - kSeenToTheEnd;
}

bool BodyReader::Read(const BodyTrack& track, double seconds, size_t most, Moment* moment) {
  if (track.blocks.empty() || !std::isfinite(seconds)) return false;
  size_t index = 0;
  *moment = MomentOf(track, seconds, &index);
  if (!ReadMoment(track, *moment, most, &now_, &missing_)) return false;
  if (missing_.empty()) {
    if (now_.size() > 1) Lean(track, moment->ticks, now_[0], &now_[1]);
    return true;
  }
  Moment one, other;
  Around around;
  if (WholeSample(track, index, moment->from, -1, &one) && ReadMoment(track, one, most, &before_, &unused_)) around.before = &before_;
  if (WholeSample(track, index, moment->to, 1, &other) && ReadMoment(track, other, most, &after_, &unused_)) around.behind = &after_;
  around.before_ticks = one.ticks;
  around.behind_ticks = other.ticks;
  FillIn(missing_, around, Holding(moment->block->layout), moment->ticks, [&](size_t i) -> BodyBone& { return now_[i]; });
  if (now_.size() > 1) Lean(track, moment->ticks, now_[0], &now_[1]);
  return true;
}

bool BodyReader::At(const BodyTrack& track, double seconds, BodyPose* pose) {
  Moment moment;
  if (!Read(track, seconds, kBodyMostBones + 1, &moment)) return false;
  pose->layout = moment.block->layout;
  pose->body = now_[0];
  pose->bones.assign(now_.begin() + 1, now_.end());
  return true;
}

bool BodyReader::BodyAt(const BodyTrack& track, double seconds, BodyBone* body) {
  Moment moment;
  if (!Read(track, seconds, 1, &moment)) return false;
  *body = now_[0];
  return true;
}

bool BodyReader::AtKept(const BodyTrack& track, double seconds, BodyPose* pose) {
  if (track.blocks.empty() || !std::isfinite(seconds)) return false;
  size_t index = 0;
  const Moment moment = MomentOf(track, seconds, &index);
  if (!kept_) kept_ = std::make_unique<Kept>();
  Kept& kept = *kept_;
  if (kept.block != moment.block && !kept.TakeApart(track, *moment.block)) return false;
  pose->layout = moment.block->layout;
  pose->body = kept.bones[0];
  pose->bones.assign(kept.bones.begin() + 1, kept.bones.end());
  const auto bone_of = [&](size_t i) -> BodyBone& { return i == 0 ? pose->body : pose->bones[i - 1]; };
  // Of the values that rest none is missing where the game made all the bones.
  const bool few = Has(moment.block->low, moment.from) || Has(moment.block->low, moment.to);
  if (few) missing_ = kept.rests;
  for (Moves& one : kept.moves) {
    BodyBone& bone = bone_of(one.bone);
    BodyIs* const is = one.bit == kTurnMissing ? &bone.turn_is : one.bit == kPlaceMissing ? &bone.place_is : &bone.size_is;
    float* const value = one.bit == kTurnMissing ? bone.turn : one.bit == kPlaceMissing ? bone.place : bone.size;
    bool gone = false;
    *is = Tell(one.laid, moment, &gone, value, one);
    if (gone) missing_[one.bone] |= one.bit;
  }
  const auto lean = [&] {
    if (!pose->bones.empty()) Lean(track, moment.ticks, pose->body, &pose->bones.front());
    return true;
  };
  if (!few || std::all_of(missing_.begin(), missing_.end(), [](uint8_t one) { return one == 0; })) return lean();
  Around around;
  const auto whole = [&](size_t sample, int step, Kept::Whole* had, double* ticks) -> const std::vector<BodyBone>* {
    Moment one;
    if (!WholeSample(track, index, sample, step, &one)) return nullptr;
    if (had->block != one.block || had->sample != one.from) {
      had->block = nullptr;
      if (!ReadMoment(track, one, kBodyMostBones + 1, &had->bones, &unused_)) return nullptr;
      had->block = one.block;
      had->sample = one.from;
    }
    *ticks = one.ticks;
    return &had->bones;
  };
  around.before = whole(moment.from, -1, &kept.before, &around.before_ticks);
  around.behind = whole(moment.to, 1, &kept.behind, &around.behind_ticks);
  FillIn(missing_, around, Holding(pose->layout), moment.ticks, bone_of);
  return lean();
}

namespace {

constexpr double kLiesStill = 0.3;          // seconds
constexpr float kLiesStillWithin = 0.35f;   // metres a second
constexpr float kLeansOver = 0.7f;          // the height of the upright axis of one who lies, at most
constexpr float kDrops = 0.4f;              // metres
constexpr double kDropsWithin = 10.0;       // seconds
constexpr float kDropsNear = 2.5f;          // metres
constexpr double kLookedAtEvery = 0.1;      // seconds

bool Placed(const BodyPose& pose) { return pose.body.place_is == BodyIs::Value && pose.body.turn_is == BodyIs::Value; }

bool LeansOver(const BodyPose& pose) {
  if (pose.bones.empty()) return false;
  const BodyBone& root = pose.bones.front();
  return root.turn_is == BodyIs::Value && 1 - 2 * (root.turn[0] * root.turn[0] + root.turn[1] * root.turn[1]) < kLeansOver;
}

// Whether the skeleton's first bone leans over, or is well below the middle of an upright body.
bool Lies(const BodyPose& pose) {
  if (pose.bones.empty()) return false;
  const BodyBone& root = pose.bones.front();
  return LeansOver(pose) || (root.place_is == BodyIs::Value && root.place[2] < -kDrops);
}

// How one who is limp to the end lies is not in the pose (core/old_falls.h).
bool LimpToTheEnd(const BodyTrack& track) {
  return !track.falls.empty() && !track.falls.back().known && track.falls.back().until == track.blocks.back().times.back();
}

constexpr float kStaysWithin = 0.05f;       // metres
constexpr float kStaysTurned = 5.0f;        // degrees
constexpr float kNotUpright = 0.9f;         // the height of the upright axis of one who stands, at least
constexpr float kStandsUpTo = 0.1f;         // metres the first bone of one who stands is over its place at rest, at most

// Whether they sit or lie: the skeleton's first bone leans, or is higher or much lower than when they stand.
bool OffTheirFeet(const BodyPose& pose) {
  if (pose.bones.empty()) return false;
  const BodyBone& root = pose.bones.front();
  const bool leans = root.turn_is == BodyIs::Value && 1 - 2 * (root.turn[0] * root.turn[0] + root.turn[1] * root.turn[1]) < kNotUpright;
  return leans || (root.place_is == BodyIs::Value && (root.place[2] > kStandsUpTo || root.place[2] < -kDrops));
}

// Whether somebody who was not seen for a while was still there all the time: they sit or lie at the same place after it.
// Without a movement they would get up on the spot, inside a bench. The game may have made other bones of them since: the
// first is the same one.
bool StaysThrough(const BodyTrack& track, double from, double until) {
  BodyReader reader;
  BodyPose before, after;
  if (!reader.At(track, from, &before) || !reader.At(track, until, &after) || !Placed(before) || !Placed(after)) return false;
  float apart = 0;
  for (int i = 0; i < 3; ++i) apart = std::max(apart, std::fabs(after.body.place[i] - before.body.place[i]));
  return apart < kStaysWithin && DegreesApart(before.body.turn, after.body.turn) < kStaysTurned && OffTheirFeet(before) && OffTheirFeet(after);
}

}  // namespace

std::vector<BodyStretch> SeenStretches(const BodyTrack& track) {
  std::vector<BodyStretch> out;
  // Who fell and is seen lying there at the next look has not moved meanwhile, however long that was.
  const auto lay_there = [&](uint32_t left) {
    return std::any_of(track.falls.begin(), track.falls.end(), [&](const OldFall& fall) { return fall.known && fall.until == left; });
  };
  uint32_t left = 0;
  for (const BodyBlock& block : track.blocks) {
    const double from = block.times.front() / kBodyTicks, until = block.times.back() / kBodyTicks;
    if (!out.empty() && (from - out.back().until <= kBodyGap || lay_there(left) || StaysThrough(track, out.back().until, from))) {
      out.back().until = until;
    } else {
      out.push_back({from, until});
    }
    left = block.times.back();
  }
  out.erase(std::remove_if(out.begin(), out.end(), [](const BodyStretch& one) { return one.until - one.from < kBodyShortest; }), out.end());
  return out;
}

BodyEnd EndOf(const BodyTrack& track) {
  BodyReader reader;
  BodyPose pose;
  const double last = track.last();
  if (!reader.At(track, last, &pose) || !Placed(pose)) return BodyEnd::Moves;
  const bool lies = LimpToTheEnd(track) || Lies(pose);
  const BodyBone end = pose.body;
  const double before = std::max(track.first(), last - kLiesStill);
  if (!(before < last) || !reader.At(track, before, &pose) || !Placed(pose)) return BodyEnd::Moves;
  const auto down = [&] { return pose.body.place[1] - end.place[1]; };
  const auto across = [&] { return std::hypot(pose.body.place[0] - end.place[0], pose.body.place[2] - end.place[2]); };
  if (std::hypot(across(), down()) > kLiesStillWithin * (last - before)) return BodyEnd::Moves;
  if (lies) return BodyEnd::Lies;
  for (double at = before; at >= std::max(track.first(), last - kDropsWithin); at -= kLookedAtEvery) {
    if (reader.BodyAt(track, at, &pose.body) && Placed(pose) && across() < kDropsNear && down() > kDrops) return BodyEnd::Fell;
  }
  return BodyEnd::Moves;
}

bool CameDownSince(const BodyTrack& track, double second) {
  BodyReader reader;
  BodyBone body;
  const auto placed = [&](double at) { return reader.BodyAt(track, at, &body) && body.place_is == BodyIs::Value && body.turn_is == BodyIs::Value; };
  if (!placed(second)) return false;
  const float was = body.place[1];
  if (!placed(track.last())) return false;
  if (was - body.place[1] > kDrops) return true;
  for (double at = second; at < std::min(track.last(), second + kDropsWithin); at += kLookedAtEvery) {
    if (placed(at) && was - body.place[1] > kDrops) return true;
  }
  return false;
}

bool LiesAtTheEnd(const BodyTrack& track) {
  if (track.ends != BodyEnd::Lies) return false;
  if (LimpToTheEnd(track)) return true;
  BodyReader reader;
  BodyPose pose;
  return reader.At(track, track.last(), &pose) && LeansOver(pose);
}

bool BlockHolds(const BodyBlock& block, size_t bones) {
  const size_t count = block.times.size();
  if (count == 0 || count > kBodyBlock || bones == 0 || bones > kBodyMostBones || (block.low & ~Bits(count)) != 0) return false;
  for (size_t i = 1; i < count; ++i) {
    if (block.times[i] <= block.times[i - 1] || (block.times[i] - block.times[i - 1]) / kBodyTicks > kBodyGap) return false;
  }
  const uint8_t* at = block.data.data();
  const uint8_t* const end = at + block.data.size();
  const uint32_t all = Bits(count);
  const auto holds = [&](const Kind& kind, Way way, bool wide) {
    Laid laid;
    if (!Step(kind, way, wide, count, &at, end, &laid)) return false;
    if (way == kRests) return true;
    if (way != kStays) {
      if ((laid.keys & ~all) != 0 || (laid.rests & ~all) != 0 || (laid.keys & laid.rests) != 0) return false;
      // Every run of samples with a value begins and ends with a key.
      for (size_t i = 0; i < count; ++i) {
        const bool edge = i == 0 || i + 1 == count || Has(laid.rests, i - 1) || Has(laid.rests, i + 1);
        if (!Has(laid.rests, i) && edge && !Has(laid.keys, i)) return false;
      }
    }
    if (wide) {
      const size_t values = way == kStays ? 1 : static_cast<size_t>(CountBits(laid.keys));
      for (size_t i = 0; i < values * 3; ++i) {
        float number = 0;
        std::memcpy(&number, laid.values + i * sizeof number, sizeof number);
        if (!std::isfinite(number) || std::fabs(number) > kMostNumber) return false;
      }
    }
    return true;
  };
  for (size_t i = 0; i < bones + 1; ++i) {
    if (at >= end) return false;
    const uint8_t code = *at++;
    if (!holds(kTurnKind, static_cast<Way>(code & 3), false) ||
        !holds(kPlaceKind, static_cast<Way>(code >> kPlaceShift & 3), (code & kPlaceWide) != 0) ||
        !holds(kSizeKind, static_cast<Way>(code >> kSizeShift & 3), (code & kSizeWide) != 0)) {
      return false;
    }
  }
  return at == end;
}

}  // namespace gta6d
