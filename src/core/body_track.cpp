#include "core/body_track.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#ifdef _MSC_VER
#include <intrin.h>
#endif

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
// 4 * asin(sqrt(apart) * 0.5) * kDegrees <= kTurnSlack  <=>  apart <= (2 * sin(kTurnSlack / (4 * kDegrees)))^2
constexpr float kTurnSlackSq = 6.8538919e-8f;

// How a value goes through a block, two bits each in the byte a bone begins with: a bone is quiet for most of them.
enum Way : uint8_t { kRests = 0, kStays = 1, kMoves = 2, kMovesAndRests = 3 };
constexpr int kPlaceShift = 2, kSizeShift = 4;
constexpr uint8_t kPlaceWide = 0x40, kSizeWide = 0x80;

uint32_t Bits(size_t count) { return count >= 32 ? 0xFFFFFFFFu : (1u << count) - 1u; }
bool Has(uint32_t mask, size_t i) { return (mask >> i & 1u) != 0; }

int CountBits(uint32_t mask) {
#ifdef _MSC_VER
  return static_cast<int>(__popcnt(mask));
#else
  mask = mask - ((mask >> 1) & 0x55555555u);
  mask = (mask & 0x33333333u) + ((mask >> 2) & 0x33333333u);
  return static_cast<int>((((mask + (mask >> 4)) & 0x0F0F0F0Fu) * 0x01010101u) >> 24);
#endif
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
  float slack;   // for turns (numbers == 4): squared chord threshold; for place/size: linear slack
  float step;    // of the 16-bit form
};
constexpr Kind kTurnKind{4, kTurnSlackSq, 0}, kPlaceKind{3, kPlaceSlack, kPlaceStep}, kSizeKind{3, kSizeSlack, kSizeStep};

float TurnSlackSq(float degrees) {
  if (degrees == kTurnSlack) return kTurnSlackSq;
  const double clamped = std::max(0.0, static_cast<double>(degrees));
  const double chord = 2.0 * std::sin(clamped / (4.0 * static_cast<double>(kDegrees)));
  return static_cast<float>(chord * chord);
}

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
  if (kind.numbers == 4) {
    const float same = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0 ? -1.0f : 1.0f;
    float apart = 0;
    for (int i = 0; i < 4; ++i) {
      const float d = a[i] - b[i] * same;
      apart += d * d;
    }
    return apart <= kind.slack;
  }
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
  // As they will be read again.
  float read[kBodyBlock][4];
  uint8_t packed[kBodyBlock][12];
  bool packed_first = false;
  bool first_wide = false;
  if ((samples.rests & all) == 0) {
    first_wide = kind.numbers == 3 && !FitsSmall(kind, samples.values[0]);
    Pack(kind, first_wide, samples.values[0], packed[0]);
    Unpack(kind, first_wide, packed[0], read[0]);
    packed_first = true;
    bool stays = true;
    for (size_t i = 1; i < samples.count && stays; ++i) stays = Near(kind, read[0], samples.values[i]);
    if (stays) {
      written.way = kStays;
      written.wide = first_wide;
      const size_t size = SizeOf(kind, written.wide);
      out->insert(out->end(), packed[0], packed[0] + size);
      return written;
    }
  }
  if (kind.numbers == 3) {
    written.wide = first_wide;
    for (size_t i = packed_first ? 1 : 0; i < samples.count && !written.wide; ++i) {
      if (!Has(samples.rests, i) && !FitsSmall(kind, samples.values[i])) written.wide = true;
    }
  }
  const size_t size = SizeOf(kind, written.wide);
  const size_t start_pack = (packed_first && written.wide == first_wide) ? 1 : 0;
  for (size_t i = start_pack; i < samples.count; ++i) {
    if (Has(samples.rests, i)) continue;
    Pack(kind, written.wide, samples.values[i], packed[i]);
    Unpack(kind, written.wide, packed[i], read[i]);
  }
  const auto put = [&](size_t i) { out->insert(out->end(), packed[i], packed[i] + size); };
  const auto fits = [&](size_t from_k, size_t to_k) {
    const float inv_span = 1.0f / static_cast<float>(samples.times[to_k] - samples.times[from_k]);
    const auto ok = [&](size_t i) {
      const float part = static_cast<float>(samples.times[i] - samples.times[from_k]) * inv_span;
      float there[4];
      Mix(kind, read[from_k], read[to_k], part, there);
      return Near(kind, there, samples.values[i]);
    };
    const size_t mid = from_k + (to_k - from_k) / 2;
    if (!ok(mid)) return false;
    for (size_t i = from_k + 1; i < to_k; ++i) {
      if (i != mid && !ok(i)) return false;
    }
    return true;
  };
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
      if (key + 1 == last || fits(key, last)) {
        key = last;
      } else {
        size_t lo = key + 1;
        size_t hi = last;
        size_t step = 1;
        while (lo + step < hi) {
          const size_t probe = lo + step;
          if (fits(key, probe)) {
            lo = probe;
            step <<= 1;
          } else {
            hi = probe;
            break;
          }
        }
        while (lo + 1 < hi) {
          const size_t mid = lo + (hi - lo) / 2;
          if (fits(key, mid)) lo = mid;
          else hi = mid;
        }
        key = lo;
      }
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
  const uint32_t low_mask = laid.keys & Bits(from + 1);
  if (low_mask != 0) {
#ifdef _MSC_VER
    unsigned long idx = 0;
    _BitScanReverse(&idx, low_mask);
    *a = static_cast<size_t>(idx);
#else
    *a = static_cast<size_t>(31 - __builtin_clz(low_mask));
#endif
  } else {
    *a = 0;
  }
  const uint32_t high_mask = to < count ? (laid.keys & (Bits(count) & ~Bits(to))) : 0u;
  if (high_mask != 0) {
#ifdef _MSC_VER
    unsigned long idx = 0;
    _BitScanForward(&idx, high_mask);
    *b = static_cast<size_t>(idx);
#else
    *b = static_cast<size_t>(__builtin_ctz(high_mask));
#endif
  } else {
    *b = to + 1 < count ? count - 1 : to;
  }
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
  const uint8_t* at = nullptr;
  const uint8_t* end = nullptr;
  std::shared_ptr<const BodyDecodedChunk> pin;
  if (!block.data.empty()) {
    at = block.data.data();
    end = at + block.data.size();
  } else if (most <= 2 && block.root_size > 0 &&
             static_cast<size_t>(block.root_offset) + block.root_size <= track.root_data.size()) {
    at = track.root_data.data() + block.root_offset;
    end = at + block.root_size;
  } else if (track.pager) {
    pin = track.pager->GetChunk(track.pager_track, block.pager_chunk);
    if (!pin || block.pager_slot >= pin->count) return false;
    at = pin->data(block.pager_slot);
    end = at + pin->size(block.pager_slot);
  } else {
    return false;
  }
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

constexpr double kSameTick = 1e-3;   // of a track's ticks: a sample's own second, made into ticks again

// Which samples a second lies between, and their block. In a leap it is the end of it that the body is at (BodyLeap::goes),
// whatever lies between the two.
Moment MomentOf(const BodyTrack& track, double seconds, size_t* in) {
  const double ticks = seconds * kBodyTicks;
  if (const BodyLeap* const leap = LeapOver(track.leaps, ticks)) {
    return SampleAt(track, ticks < leap->goes - kSameTick ? leap->before : leap->after, in);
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
  std::shared_ptr<const BodyDecodedChunk> chunk_pin;   // keeps demand-paged chunk bytes alive while moves point into them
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
    chunk_pin.reset();
    bones.assign(track.layouts[from.layout].bones() + 1, BodyBone{});
    rests.assign(bones.size(), 0);
    moves.clear();
    const uint8_t* at = nullptr;
    const uint8_t* end = nullptr;
    if (!from.data.empty()) {
      at = from.data.data();
      end = at + from.data.size();
    } else if (track.pager) {
      chunk_pin = track.pager->GetChunk(track.pager_track, from.pager_chunk);
      if (!chunk_pin || from.pager_slot >= chunk_pin->count) {
        chunk_pin.reset();
        return false;
      }
      at = chunk_pin->data(from.pager_slot);
      end = at + chunk_pin->size(from.pager_slot);
    } else {
      return false;
    }
    for (size_t i = 0; i < bones.size(); ++i) {
      Laid turn, place, size;
      if (!StepBone(from.times.size(), &at, end, &turn, &place, &size)) {
        chunk_pin.reset();
        return false;
      }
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
  if (blocks_counted_ != blocks.size()) {
    size_t block_bytes = 0;
    for (const BodyBlock& block : blocks) block_bytes += sizeof(BodyBlock) + block.times.size() * 4 + block.data.size();
    blocks_bytes_ = block_bytes;
    blocks_counted_ = blocks.size();
  }
  size_t bytes = 64 + blocks_bytes_ + root_data.size();
  for (const BodyLayout& layout : layouts) bytes += 8 + layout.groups.size() * 8;
  return bytes + held.size() * sizeof(HeldSpan) + back.size() * sizeof(BackGunSpan) + face.bytes();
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
  FaceTimeline joined_face;
  for (const int part : order) {
    BodyTrack& track = (*tracks)[static_cast<size_t>(part)];
    std::vector<uint16_t> now;   // where each of its layouts is among all
    for (BodyLayout& layout : track.layouts) {
      const auto known = std::find(layouts.begin(), layouts.end(), layout);
      now.push_back(static_cast<uint16_t>(known - layouts.begin()));
      if (known == layouts.end()) layouts.push_back(std::move(layout));
    }
    for (BodyBlock& block : track.blocks) {
      if (block.data.empty() && track.pager) {
        if (const auto pin = track.pager->GetChunk(track.pager_track, block.pager_chunk); pin && block.pager_slot < pin->count) {
          const uint8_t* ptr = pin->data(block.pager_slot);
          block.data.assign(ptr, ptr + pin->size(block.pager_slot));
        }
      }
      block.pager_chunk = 0;
      block.pager_slot = 0;
      block.root_offset = 0;
      block.root_size = 0;
      block.layout = now[block.layout];
      blocks.push_back(std::move(block));
    }
    held.insert(held.end(), track.held.begin(), track.held.end());
    back.insert(back.end(), track.back.begin(), track.back.end());
    joined_face.AppendFrom(track.face);
    track.face = {};
    track.back.clear();
    track.layouts.clear();
    track.blocks.clear();
    track.pager.reset();
    track.pager_track = 0;
    track.pager_uncompressed_bytes = 0;
    track.root_data.clear();
    track.blocks_bytes_ = 0;
    track.blocks_counted_ = 0;
    track.held.clear();
    track.leaps.clear();
    track.falls.clear();
    track.seen.clear();
    track.ends = BodyEnd::Moves;
    track.to_the_end = track.lies_down = false;
  }
  BodyTrack& joined = (*tracks)[static_cast<size_t>(of_one.front())];
  joined.layouts = std::move(layouts);
  size_t joined_bytes = 0;
  for (const BodyBlock& block : blocks) joined_bytes += sizeof(BodyBlock) + block.times.size() * 4 + block.data.size();
  joined.blocks = std::move(blocks);
  joined.blocks_bytes_ = joined_bytes;
  joined.blocks_counted_ = joined.blocks.size();
  joined.face = std::move(joined_face);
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
  BodyLayout compact_layout;
  const BodyLayout* use_layout = &layout;
  size_t use_count = count;
  if (profile_.drop_secondary_groups && layout.groups.size() > 1 && layout.groups.front().bones > 0) {
    compact_layout.groups.push_back(layout.groups.front());
    use_layout = &compact_layout;
    use_count = layout.groups.front().bones;
  }
  const uint32_t tick = static_cast<uint32_t>(std::llround(seconds * kBodyTicks));
  if (!times_.empty() && tick <= times_.back()) return false;
  if (times_.empty() && !track_->blocks.empty() && tick <= track_->blocks.back().times.back()) return false;
  if (layout_ < 0 || !(track_->layouts[static_cast<size_t>(layout_)] == *use_layout)) {
    const auto known = std::find(track_->layouts.begin(), track_->layouts.end(), *use_layout);
    if (known == track_->layouts.end() && track_->layouts.size() >= kBodyMostLayouts) return false;
    Flush(false);
    layout_ = static_cast<int>(known - track_->layouts.begin());
    if (known == track_->layouts.end()) track_->layouts.push_back(*use_layout);
    bones_ = use_count + 1;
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
  if (FewBones(bones, use_count)) low_ |= 1u << times_.size();
  times_.push_back(tick);
  ++samples_;
  return true;
}

void BodyWriter::Rest() {
  if (!(carried_ && times_.size() == 1)) Flush(true);
  if (times_.empty()) held_.clear();
  held_.shrink_to_fit();
  block_scratch_.clear();
  block_scratch_.shrink_to_fit();
  value_scratch_.clear();
  value_scratch_.shrink_to_fit();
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
  const auto& groups = track_->layouts[static_cast<size_t>(layout_)].groups;
  const size_t group0_bones = groups.empty() ? (bones_ - 1) : static_cast<size_t>(groups.front().bones);
  const Kind body_turn_kind{4, TurnSlackSq(std::min(0.08f, profile_.group0_turn_deg)), 0};
  const Kind body_place_kind{3, std::min(0.0005f, profile_.group0_place_m), kPlaceStep};
  const Kind g0_turn_kind{4, TurnSlackSq(profile_.group0_turn_deg), 0};
  const Kind g0_place_kind{3, profile_.group0_place_m, kPlaceStep};
  const Kind sec_turn_kind{4, TurnSlackSq(profile_.secondary_turn_deg), 0};
  const Kind sec_place_kind{3, profile_.secondary_place_m, kPlaceStep};
  block_scratch_.clear();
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
    const Kind& tk = i == 0 ? body_turn_kind : (i <= group0_bones ? g0_turn_kind : sec_turn_kind);
    const Kind& pk = i == 0 ? body_place_kind : (i <= group0_bones ? g0_place_kind : sec_place_kind);
    value_scratch_.clear();
    const Written a = WriteValue(tk, turn, &value_scratch_);
    const Written b = WriteValue(pk, place, &value_scratch_);
    const Written c = WriteValue(kSizeKind, size, &value_scratch_);
    block_scratch_.push_back(static_cast<uint8_t>(a.way | b.way << kPlaceShift | c.way << kSizeShift | (b.wide ? kPlaceWide : 0) | (c.wide ? kSizeWide : 0)));
    block_scratch_.insert(block_scratch_.end(), value_scratch_.begin(), value_scratch_.end());
  }
  block.data.assign(block_scratch_.begin(), block_scratch_.end());
  const size_t added_bytes = sizeof(BodyBlock) + block.times.size() * 4 + block.data.size();
  if (track_->blocks_counted_ == track_->blocks.size()) {
    track_->blocks_bytes_ += added_bytes;
    ++track_->blocks_counted_;
  } else {
    track_->blocks_counted_ = static_cast<size_t>(-1);
  }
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
    const double last_tick = roots[i].at - roots[i - 1].at;
    leap.goes = leap.pose_first ? roots[i - 1].at : roots[i].at;
    if (fell || last_tick / kBodyTicks > kBodyGap) leap.goes = 0.5 * (static_cast<double>(leap.before) + leap.after);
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

bool BodyReader::RootAt(const BodyTrack& track, double seconds, BodyBone* body, BodyBone* root) {
  Moment moment;
  if (!Read(track, seconds, 2, &moment)) return false;
  if (body) *body = now_[0];
  if (root) *root = now_.size() > 1 ? now_[1] : BodyBone{};
  return true;
}

bool BodyReader::AtKept(const BodyTrack& track, double seconds, BodyPose* pose, BodyPose* raw_out) {
  if (raw_out) {
    raw_out->layout = -1;
    raw_out->bones.clear();
  }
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
    if (raw_out && !raw_out->bones.empty()) Lean(track, moment.ticks, raw_out->body, &raw_out->bones.front());
    return true;
  };
  if (!few || std::all_of(missing_.begin(), missing_.end(), [](uint8_t one) { return one == 0; })) return lean();
  if (raw_out) *raw_out = *pose;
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

bool PlacedBone(const BodyBone& body) { return body.place_is == BodyIs::Value && body.turn_is == BodyIs::Value; }

bool LeansOverRoot(const BodyBone& root) {
  return root.turn_is == BodyIs::Value && 1 - 2 * (root.turn[0] * root.turn[0] + root.turn[1] * root.turn[1]) < kLeansOver;
}

// Whether the skeleton's first bone leans over, or is well below the middle of an upright body.
bool LiesRoot(const BodyBone& root) {
  return LeansOverRoot(root) || (root.place_is == BodyIs::Value && root.place[2] < -kDrops);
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
bool OffTheirFeetRoot(const BodyBone& root) {
  const bool leans = root.turn_is == BodyIs::Value && 1 - 2 * (root.turn[0] * root.turn[0] + root.turn[1] * root.turn[1]) < kNotUpright;
  return leans || (root.place_is == BodyIs::Value && (root.place[2] > kStandsUpTo || root.place[2] < -kDrops));
}

// Whether somebody who was not seen for a while was still there all the time: they sit or lie at the same place after it.
// Without a movement they would get up on the spot, inside a bench. The game may have made other bones of them since: the
// first is the same one.
bool StaysThrough(const BodyTrack& track, double from, double until) {
  BodyReader reader;
  BodyBone before_body, before_root, after_body, after_root;
  if (!reader.RootAt(track, from, &before_body, &before_root) || !reader.RootAt(track, until, &after_body, &after_root) ||
      !PlacedBone(before_body) || !PlacedBone(after_body)) {
    return false;
  }
  float apart = 0;
  for (int i = 0; i < 3; ++i) apart = std::max(apart, std::fabs(after_body.place[i] - before_body.place[i]));
  return apart < kStaysWithin && DegreesApart(before_body.turn, after_body.turn) < kStaysTurned &&
         OffTheirFeetRoot(before_root) && OffTheirFeetRoot(after_root);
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
  BodyBone end, end_root, body;
  const double last = track.last();
  if (!reader.RootAt(track, last, &end, &end_root) || !PlacedBone(end)) return BodyEnd::Moves;
  const bool lies = LimpToTheEnd(track) || LiesRoot(end_root);
  const double before = std::max(track.first(), last - kLiesStill);
  if (!(before < last) || !reader.BodyAt(track, before, &body) || !PlacedBone(body)) return BodyEnd::Moves;
  const auto down = [&] { return body.place[1] - end.place[1]; };
  const auto across = [&] { return std::hypot(body.place[0] - end.place[0], body.place[2] - end.place[2]); };
  if (std::hypot(across(), down()) > kLiesStillWithin * (last - before)) return BodyEnd::Moves;
  if (lies) return BodyEnd::Lies;
  for (double at = before; at >= std::max(track.first(), last - kDropsWithin); at -= kLookedAtEvery) {
    if (reader.BodyAt(track, at, &body) && PlacedBone(body) && across() < kDropsNear && down() > kDrops) return BodyEnd::Fell;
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
  BodyBone body, root;
  return reader.RootAt(track, track.last(), &body, &root) && LeansOverRoot(root);
}

bool BlockPrefixHolds(size_t time_count, const uint8_t* data, size_t data_size, size_t prefix_bones) {
  if (time_count == 0 || time_count > kBodyBlock || prefix_bones == 0 || prefix_bones > kBodyMostBones + 1 || (!data && data_size > 0)) {
    return false;
  }
  const uint8_t* at = data;
  const uint8_t* const end = at + data_size;
  const uint32_t all = Bits(time_count);
  const auto holds = [&](const Kind& kind, Way way, bool wide) {
    Laid laid;
    if (!Step(kind, way, wide, time_count, &at, end, &laid)) return false;
    if (way == kRests) return true;
    if (way != kStays) {
      if ((laid.keys & ~all) != 0 || (laid.rests & ~all) != 0 || (laid.keys & laid.rests) != 0) return false;
      // Every run of samples with a value begins and ends with a key.
      for (size_t i = 0; i < time_count; ++i) {
        const bool edge = i == 0 || i + 1 == time_count || Has(laid.rests, i - 1) || Has(laid.rests, i + 1);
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
  for (size_t i = 0; i < prefix_bones; ++i) {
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

bool BlockDataHolds(size_t time_count, const uint8_t* data, size_t data_size, size_t bones) {
  return bones > 0 && bones <= kBodyMostBones && BlockPrefixHolds(time_count, data, data_size, bones + 1);
}

bool BlockHolds(const BodyBlock& block, size_t bones) {
  const size_t count = block.times.size();
  if (count == 0 || count > kBodyBlock || bones == 0 || bones > kBodyMostBones || (block.low & ~Bits(count)) != 0) return false;
  for (size_t i = 1; i < count; ++i) {
    if (block.times[i] <= block.times[i - 1] || (block.times[i] - block.times[i - 1]) / kBodyTicks > kBodyGap) return false;
  }
  return BlockDataHolds(count, block.data.data(), block.data.size(), bones);
}

bool BlockBonePrefixBytes(size_t time_count, const uint8_t* data, size_t data_size, size_t max_bones, size_t* prefix_bytes) {
  if (time_count == 0 || time_count > kBodyBlock || !prefix_bytes || (!data && data_size > 0)) return false;
  const uint8_t* at = data;
  const uint8_t* const end = at + data_size;
  for (size_t i = 0; i < max_bones; ++i) {
    Laid turn, place, size;
    if (!StepBone(time_count, &at, end, &turn, &place, &size)) return false;
  }
  *prefix_bytes = static_cast<size_t>(at - data);
  return true;
}

namespace {

struct SoaHeader {
  uint32_t flags = 0;       // bit 0: same_layout across all blocks in chunk
  uint32_t codes_size = 0;
  uint32_t mask_count = 0;
  uint32_t turn_count = 0;
  uint32_t small_count = 0;
  uint32_t wide_count = 0;
};
static_assert(sizeof(SoaHeader) == 24);

struct PrevTurn {
  bool has = false;
  uint8_t meta = 0;
  uint16_t c[3] = {};
};

struct PrevSmall {
  bool has = false;
  uint16_t v[3] = {};
};

uint16_t ZigZag15(uint16_t prev, uint16_t cur) {
  int32_t d = static_cast<int32_t>(cur) - static_cast<int32_t>(prev);
  if (d > 16383) d -= 32768;
  else if (d < -16384) d += 32768;
  return static_cast<uint16_t>(d >= 0 ? (static_cast<uint32_t>(d) << 1) : ((static_cast<uint32_t>(-d) << 1) - 1u));
}

uint16_t UnZigZag15(uint16_t prev, uint16_t zz) {
  const int32_t d = (zz & 1u) ? -static_cast<int32_t>((static_cast<uint32_t>(zz) + 1u) >> 1)
                              : static_cast<int32_t>(static_cast<uint32_t>(zz) >> 1);
  return static_cast<uint16_t>(static_cast<uint32_t>(static_cast<int32_t>(prev) + d) & 0x7FFFu);
}

uint16_t ZigZag16(uint16_t prev, uint16_t cur) {
  const int32_t d = static_cast<int32_t>(static_cast<int16_t>(static_cast<uint16_t>(cur - prev)));
  return static_cast<uint16_t>(d >= 0 ? (static_cast<uint32_t>(d) << 1) : ((static_cast<uint32_t>(-d) << 1) - 1u));
}

uint16_t UnZigZag16(uint16_t prev, uint16_t zz) {
  const int32_t d = (zz & 1u) ? -static_cast<int32_t>((static_cast<uint32_t>(zz) + 1u) >> 1)
                              : static_cast<int32_t>(static_cast<uint32_t>(zz) >> 1);
  return static_cast<uint16_t>(static_cast<uint32_t>(prev) + static_cast<uint32_t>(d));
}

}  // namespace

bool EncodeBodyChunkSoA(const BodyChunkBlockRef* blocks, size_t count, std::vector<uint8_t>* out) {
  if (!blocks || !out || count == 0 || count > kBodyChunkBlocks) return false;
  bool same_layout = count > 1;
  size_t max_bones = 0;
  size_t total_codes = 0;
  for (size_t b = 0; b < count; ++b) {
    if (blocks[b].time_count == 0 || blocks[b].time_count > kBodyBlock || blocks[b].bones == 0 || blocks[b].bones > kBodyMostBones ||
        !blocks[b].data || blocks[b].size == 0) {
      return false;
    }
    if (b > 0 && (blocks[b].layout != blocks[0].layout || blocks[b].bones != blocks[0].bones)) same_layout = false;
    const size_t total_b = blocks[b].bones + 1;
    max_bones = std::max(max_bones, total_b);
    total_codes += total_b;
  }

  std::vector<uint8_t> block_codes[kBodyChunkBlocks];
  std::vector<uint32_t> masks;
  std::vector<uint8_t> turn_hi, turn_lo, small_hi, small_lo;
  std::vector<uint8_t> wide_b3, wide_b2, wide_b1, wide_b0;
  std::vector<PrevTurn> prev_turn(max_bones);
  std::vector<PrevSmall> prev_place(max_bones);
  std::vector<PrevSmall> prev_size(max_bones);

  const auto push_masks = [&](const Laid& laid) {
    if (laid.way == kMoves) {
      masks.push_back(laid.keys);
    } else if (laid.way == kMovesAndRests) {
      masks.push_back(laid.keys);
      masks.push_back(laid.rests);
    }
  };
  const auto push_vec3 = [&](const Laid& laid, PrevSmall* prev) {
    const size_t n = laid.way == kRests ? 0 : laid.way == kStays ? 1 : static_cast<size_t>(CountBits(laid.keys));
    if (!laid.wide) {
      for (size_t k = 0; k < n; ++k) {
        uint16_t v[3];
        std::memcpy(v, laid.values + k * 6, 6);
        for (int j = 0; j < 3; ++j) {
          const uint16_t w = prev->has ? ZigZag16(prev->v[j], v[j]) : v[j];
          small_hi.push_back(static_cast<uint8_t>(w >> 8));
          small_lo.push_back(static_cast<uint8_t>(w & 0xFFu));
          prev->v[j] = v[j];
        }
        prev->has = true;
      }
    } else {
      for (size_t k = 0; k < n; ++k) {
        const uint8_t* p = laid.values + k * 12;
        for (int j = 0; j < 3; ++j) {
          wide_b3.push_back(p[j * 4 + 3]);
          wide_b2.push_back(p[j * 4 + 2]);
          wide_b1.push_back(p[j * 4 + 1]);
          wide_b0.push_back(p[j * 4 + 0]);
        }
      }
    }
  };

  for (size_t b = 0; b < count; ++b) {
    if (!same_layout) {
      prev_turn.assign(max_bones, PrevTurn{});
      prev_place.assign(max_bones, PrevSmall{});
      prev_size.assign(max_bones, PrevSmall{});
    }
    const size_t total_b = blocks[b].bones + 1;
    block_codes[b].resize(total_b);
    const uint8_t* at = blocks[b].data;
    const uint8_t* const end = at + blocks[b].size;
    for (size_t i = 0; i < total_b; ++i) {
      if (at >= end) return false;
      block_codes[b][i] = *at;
      Laid turn, place, size;
      if (!StepBone(blocks[b].time_count, &at, end, &turn, &place, &size)) return false;

      push_masks(turn);
      const size_t tn = turn.way == kRests ? 0 : turn.way == kStays ? 1 : static_cast<size_t>(CountBits(turn.keys));
      PrevTurn& pt = prev_turn[i];
      for (size_t k = 0; k < tn; ++k) {
        uint64_t bits = 0;
        std::memcpy(&bits, turn.values + k * 6, 6);
        const uint8_t meta = static_cast<uint8_t>((bits & 3u) | ((bits >> 45) & 4u));
        const uint16_t c[3] = {
            static_cast<uint16_t>((bits >> 2) & 0x7FFFu),
            static_cast<uint16_t>((bits >> 17) & 0x7FFFu),
            static_cast<uint16_t>((bits >> 32) & 0x7FFFu),
        };
        const uint8_t meta_xor = pt.has ? static_cast<uint8_t>(meta ^ pt.meta) : meta;
        uint16_t w[3];
        if (pt.has && meta_xor == 0) {
          for (int j = 0; j < 3; ++j) w[j] = ZigZag15(pt.c[j], c[j]);
        } else {
          for (int j = 0; j < 3; ++j) w[j] = c[j];
        }
        w[0] |= static_cast<uint16_t>((meta_xor & 1u) << 15);
        w[1] |= static_cast<uint16_t>(((meta_xor >> 1) & 1u) << 15);
        w[2] |= static_cast<uint16_t>(((meta_xor >> 2) & 1u) << 15);
        for (int j = 0; j < 3; ++j) {
          turn_hi.push_back(static_cast<uint8_t>(w[j] >> 8));
          turn_lo.push_back(static_cast<uint8_t>(w[j] & 0xFFu));
          pt.c[j] = c[j];
        }
        pt.meta = meta;
        pt.has = true;
      }

      push_masks(place);
      push_vec3(place, &prev_place[i]);
      push_masks(size);
      push_vec3(size, &prev_size[i]);
    }
    if (at != end) return false;
  }

  SoaHeader hdr;
  hdr.flags = same_layout ? 1u : 0u;
  hdr.codes_size = static_cast<uint32_t>(total_codes);
  hdr.mask_count = static_cast<uint32_t>(masks.size());
  hdr.turn_count = static_cast<uint32_t>(turn_hi.size() / 3);
  hdr.small_count = static_cast<uint32_t>(small_hi.size() / 3);
  hdr.wide_count = static_cast<uint32_t>(wide_b3.size() / 3);

  out->clear();
  out->reserve(sizeof(SoaHeader) + count * 4 + total_codes + masks.size() * 4 + turn_hi.size() * 2 +
               small_hi.size() * 2 + wide_b3.size() * 4);
  Append(out, hdr);
  for (size_t b = 0; b < count; ++b) Append(out, static_cast<uint32_t>(blocks[b].size));
  if (same_layout) {
    const size_t total_b = blocks[0].bones + 1;
    for (size_t i = 0; i < total_b; ++i) {
      for (size_t b = 0; b < count; ++b) out->push_back(block_codes[b][i]);
    }
  } else {
    for (size_t b = 0; b < count; ++b) out->insert(out->end(), block_codes[b].begin(), block_codes[b].end());
  }
  for (int lane = 0; lane < 4; ++lane) {
    const int shift = lane * 8;
    for (const uint32_t m : masks) out->push_back(static_cast<uint8_t>((m >> shift) & 0xFFu));
  }
  out->insert(out->end(), turn_hi.begin(), turn_hi.end());
  out->insert(out->end(), turn_lo.begin(), turn_lo.end());
  out->insert(out->end(), small_hi.begin(), small_hi.end());
  out->insert(out->end(), small_lo.begin(), small_lo.end());
  out->insert(out->end(), wide_b3.begin(), wide_b3.end());
  out->insert(out->end(), wide_b2.begin(), wide_b2.end());
  out->insert(out->end(), wide_b1.begin(), wide_b1.end());
  out->insert(out->end(), wide_b0.begin(), wide_b0.end());
  return true;
}

bool DecodeBodyChunkSoA(const uint8_t* src, size_t src_size, const BodyChunkBlockRef* expected, size_t count,
                        BodyDecodedChunk* out) {
  if (!src || !expected || !out || count == 0 || count > kBodyChunkBlocks) return false;
  if (src_size < sizeof(SoaHeader) + count * sizeof(uint32_t)) return false;
  SoaHeader hdr;
  std::memcpy(&hdr, src, sizeof(SoaHeader));
  if ((hdr.flags & ~1u) != 0) return false;
  const bool same_layout = (hdr.flags & 1u) != 0;
  if (same_layout && count <= 1) return false;

  uint32_t block_sizes[kBodyChunkBlocks] = {};
  std::memcpy(block_sizes, src + sizeof(SoaHeader), count * sizeof(uint32_t));
  size_t expected_codes = 0;
  size_t max_bones = 0;
  uint64_t total_out = 0;
  for (size_t b = 0; b < count; ++b) {
    if (expected[b].time_count == 0 || expected[b].time_count > kBodyBlock || expected[b].bones == 0 ||
        expected[b].bones > kBodyMostBones || block_sizes[b] == 0) {
      return false;
    }
    if (same_layout && b > 0 && expected[b].bones != expected[0].bones) return false;
    const size_t total_b = expected[b].bones + 1;
    expected_codes += total_b;
    max_bones = std::max(max_bones, total_b);
    total_out += block_sizes[b];
  }
  if (hdr.codes_size != expected_codes || total_out > (64ull << 20)) return false;

  const uint64_t need = static_cast<uint64_t>(sizeof(SoaHeader)) + static_cast<uint64_t>(count) * 4ull +
                        static_cast<uint64_t>(hdr.codes_size) +
                        static_cast<uint64_t>(hdr.mask_count) * 4ull +
                        static_cast<uint64_t>(hdr.turn_count) * 6ull +
                        static_cast<uint64_t>(hdr.small_count) * 6ull +
                        static_cast<uint64_t>(hdr.wide_count) * 12ull;
  if (need != src_size) return false;

  const uint8_t* p = src + sizeof(SoaHeader) + count * 4;
  const uint8_t* const codes_ptr = p;
  p += hdr.codes_size;
  const uint8_t* const mask_b0 = p;
  const uint8_t* const mask_b1 = mask_b0 + hdr.mask_count;
  const uint8_t* const mask_b2 = mask_b1 + hdr.mask_count;
  const uint8_t* const mask_b3 = mask_b2 + hdr.mask_count;
  p = mask_b3 + hdr.mask_count;
  const uint8_t* const turn_hi = p;
  p += static_cast<size_t>(hdr.turn_count) * 3;
  const uint8_t* const turn_lo = p;
  p += static_cast<size_t>(hdr.turn_count) * 3;
  const uint8_t* const small_hi = p;
  p += static_cast<size_t>(hdr.small_count) * 3;
  const uint8_t* const small_lo = p;
  p += static_cast<size_t>(hdr.small_count) * 3;
  const uint8_t* const wide_b3 = p;
  p += static_cast<size_t>(hdr.wide_count) * 3;
  const uint8_t* const wide_b2 = p;
  p += static_cast<size_t>(hdr.wide_count) * 3;
  const uint8_t* const wide_b1 = p;
  p += static_cast<size_t>(hdr.wide_count) * 3;
  const uint8_t* const wide_b0 = p;

  out->storage.resize(static_cast<size_t>(total_out));
  out->count = static_cast<uint8_t>(count);
  uint32_t offset = 0;
  for (size_t b = 0; b < count; ++b) {
    out->offsets[b] = offset;
    out->sizes[b] = block_sizes[b];
    offset += block_sizes[b];
  }

  size_t mask_idx = 0, turn_idx = 0, small_idx = 0, wide_idx = 0;
  std::vector<PrevTurn> prev_turn(max_bones);
  std::vector<PrevSmall> prev_place(max_bones);
  std::vector<PrevSmall> prev_size(max_bones);

  const auto read_mask = [&](uint32_t* val) -> bool {
    if (mask_idx >= hdr.mask_count) return false;
    *val = static_cast<uint32_t>(mask_b0[mask_idx]) | (static_cast<uint32_t>(mask_b1[mask_idx]) << 8) |
           (static_cast<uint32_t>(mask_b2[mask_idx]) << 16) | (static_cast<uint32_t>(mask_b3[mask_idx]) << 24);
    ++mask_idx;
    return true;
  };

  size_t seq_code_offset = 0;
  for (size_t b = 0; b < count; ++b) {
    if (!same_layout) {
      prev_turn.assign(max_bones, PrevTurn{});
      prev_place.assign(max_bones, PrevSmall{});
      prev_size.assign(max_bones, PrevSmall{});
    }
    const size_t total_b = expected[b].bones + 1;
    uint8_t* dst = out->storage.data() + out->offsets[b];
    uint8_t* const dst_end = dst + out->sizes[b];

    const auto emit_bytes = [&](const void* from, size_t n) -> bool {
      if (static_cast<size_t>(dst_end - dst) < n) return false;
      std::memcpy(dst, from, n);
      dst += n;
      return true;
    };
    const auto decode_vec3 = [&](Way way, bool wide, PrevSmall* prev) -> bool {
      if (way == kRests) return true;
      uint32_t keys = 0, rests = 0;
      size_t n = 1;
      if (way == kMoves || way == kMovesAndRests) {
        if (!read_mask(&keys) || !emit_bytes(&keys, 4)) return false;
        if (way == kMovesAndRests) {
          if (!read_mask(&rests) || !emit_bytes(&rests, 4)) return false;
        }
        n = static_cast<size_t>(CountBits(keys));
      }
      if (!wide) {
        if (n > hdr.small_count - small_idx || static_cast<size_t>(dst_end - dst) < n * 6) return false;
        for (size_t k = 0; k < n; ++k) {
          const size_t base = small_idx * 3;
          uint16_t v[3];
          for (int j = 0; j < 3; ++j) {
            const uint16_t w = static_cast<uint16_t>((static_cast<uint16_t>(small_hi[base + j]) << 8) | small_lo[base + j]);
            v[j] = prev->has ? UnZigZag16(prev->v[j], w) : w;
            prev->v[j] = v[j];
          }
          prev->has = true;
          std::memcpy(dst, v, 6);
          dst += 6;
          ++small_idx;
        }
      } else {
        if (n > hdr.wide_count - wide_idx || static_cast<size_t>(dst_end - dst) < n * 12) return false;
        for (size_t k = 0; k < n; ++k) {
          const size_t base = wide_idx * 3;
          for (int j = 0; j < 3; ++j) {
            dst[j * 4 + 0] = wide_b0[base + j];
            dst[j * 4 + 1] = wide_b1[base + j];
            dst[j * 4 + 2] = wide_b2[base + j];
            dst[j * 4 + 3] = wide_b3[base + j];
          }
          dst += 12;
          ++wide_idx;
        }
      }
      return true;
    };

    for (size_t i = 0; i < total_b; ++i) {
      const uint8_t code = same_layout ? codes_ptr[i * count + b] : codes_ptr[seq_code_offset + i];
      if (!emit_bytes(&code, 1)) return false;

      // Turn
      const Way turn_way = static_cast<Way>(code & 3);
      if (turn_way != kRests) {
        uint32_t keys = 0, rests = 0;
        size_t n = 1;
        if (turn_way == kMoves || turn_way == kMovesAndRests) {
          if (!read_mask(&keys) || !emit_bytes(&keys, 4)) return false;
          if (turn_way == kMovesAndRests) {
            if (!read_mask(&rests) || !emit_bytes(&rests, 4)) return false;
          }
          n = static_cast<size_t>(CountBits(keys));
        }
        if (n > hdr.turn_count - turn_idx || static_cast<size_t>(dst_end - dst) < n * 6) return false;
        PrevTurn& pt = prev_turn[i];
        for (size_t k = 0; k < n; ++k) {
          const size_t base = turn_idx * 3;
          uint16_t w[3];
          for (int j = 0; j < 3; ++j) {
            w[j] = static_cast<uint16_t>((static_cast<uint16_t>(turn_hi[base + j]) << 8) | turn_lo[base + j]);
          }
          const uint8_t meta_xor = static_cast<uint8_t>(((w[0] >> 15) & 1u) | (((w[1] >> 15) & 1u) << 1) | (((w[2] >> 15) & 1u) << 2));
          for (int j = 0; j < 3; ++j) w[j] &= 0x7FFFu;
          const uint8_t meta = pt.has ? static_cast<uint8_t>(meta_xor ^ pt.meta) : meta_xor;
          uint16_t c[3];
          if (pt.has && meta_xor == 0) {
            for (int j = 0; j < 3; ++j) c[j] = UnZigZag15(pt.c[j], w[j]);
          } else {
            for (int j = 0; j < 3; ++j) c[j] = w[j];
          }
          const uint64_t bits = static_cast<uint64_t>(meta & 3u) | (static_cast<uint64_t>(c[0]) << 2) |
                                (static_cast<uint64_t>(c[1]) << 17) | (static_cast<uint64_t>(c[2]) << 32) |
                                (static_cast<uint64_t>((meta >> 2) & 1u) << 47);
          std::memcpy(dst, &bits, 6);
          dst += 6;
          for (int j = 0; j < 3; ++j) pt.c[j] = c[j];
          pt.meta = meta;
          pt.has = true;
          ++turn_idx;
        }
      }

      // Place & Size
      if (!decode_vec3(static_cast<Way>(code >> kPlaceShift & 3), (code & kPlaceWide) != 0, &prev_place[i])) return false;
      if (!decode_vec3(static_cast<Way>(code >> kSizeShift & 3), (code & kSizeWide) != 0, &prev_size[i])) return false;
    }
    if (dst != dst_end) return false;
    seq_code_offset += total_b;
  }
  return mask_idx == hdr.mask_count && turn_idx == hdr.turn_count && small_idx == hdr.small_count && wide_idx == hdr.wide_count;
}

}  // namespace gta6d
