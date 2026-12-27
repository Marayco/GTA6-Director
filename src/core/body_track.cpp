#include "core/body_track.h"

#include <algorithm>
#include <cmath>
#include <cstring>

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

// A value at a sample (`from` == `to`) or between two that both have one.
void ValueAt(const Kind& kind, const Laid& laid, const std::vector<uint32_t>& times, size_t from, size_t to, double ticks, float* out) {
  if (laid.way == kStays) {
    Unpack(kind, laid.wide, laid.values, out);
    return;
  }
  size_t a = from, b = to;
  while (a > 0 && !Has(laid.keys, a)) --a;
  while (b + 1 < times.size() && !Has(laid.keys, b)) ++b;
  const size_t size = SizeOf(kind, laid.wide);
  const auto read = [&](size_t i, float* value) {
    Unpack(kind, laid.wide, laid.values + size * static_cast<size_t>(CountBits(laid.keys & Bits(i))), value);
  };
  read(a, out);
  if (a == b) return;
  float other[4];
  read(b, other);
  const double way = static_cast<double>(times[b]) - times[a];
  const float part = way > 0 ? static_cast<float>(std::clamp((ticks - times[a]) / way, 0.0, 1.0)) : 0.0f;
  float mixed[4];
  Mix(kind, out, other, part, mixed);
  std::memcpy(out, mixed, sizeof(float) * static_cast<size_t>(kind.numbers));
}

// What the value is at the moment. `missing`: a sample beside it was made with few of the bones and has none.
BodyIs Tell(const Kind& kind, const Laid& laid, const Moment& moment, bool* missing, float* out) {
  const std::vector<uint32_t>& times = moment.block->times;
  const bool from_rests = Has(laid.rests, moment.from), to_rests = Has(laid.rests, moment.to);
  *missing = (from_rests && Has(moment.block->low, moment.from)) || (to_rests && Has(moment.block->low, moment.to));
  if (from_rests && to_rests) return BodyIs::Rest;
  if (!from_rests && !to_rests) {
    ValueAt(kind, laid, times, moment.from, moment.to, moment.ticks, out);
    return BodyIs::Value;
  }
  const bool nearer_from = moment.ticks - times[moment.from] <= times[moment.to] - moment.ticks;
  if (!*missing && (nearer_from ? from_rests : to_rests)) return BodyIs::Rest;
  const size_t one = from_rests ? moment.to : moment.from;
  ValueAt(kind, laid, times, one, one, times[one], out);
  return BodyIs::Value;
}

constexpr uint8_t kTurnMissing = 1, kPlaceMissing = 2, kSizeMissing = 4;

bool ReadMoment(const BodyTrack& track, const Moment& moment, std::vector<BodyBone>* out, std::vector<uint8_t>* missing) {
  const BodyBlock& block = *moment.block;
  const size_t bones = track.layouts[block.layout].bones() + 1;
  out->resize(bones);
  missing->assign(bones, 0);
  const uint8_t* at = block.data.data();
  const uint8_t* const end = at + block.data.size();
  bool any = false;
  for (size_t i = 0; i < bones; ++i) {
    if (at >= end) return false;
    const uint8_t code = *at++;
    BodyBone& bone = (*out)[i];
    bone = BodyBone{};
    Laid turn, place, size;
    if (!Step(kTurnKind, static_cast<Way>(code & 3), false, block.times.size(), &at, end, &turn) ||
        !Step(kPlaceKind, static_cast<Way>(code >> kPlaceShift & 3), (code & kPlaceWide) != 0, block.times.size(), &at, end, &place) ||
        !Step(kSizeKind, static_cast<Way>(code >> kSizeShift & 3), (code & kSizeWide) != 0, block.times.size(), &at, end, &size)) {
      return false;
    }
    bool gone = false;
    bone.turn_is = Tell(kTurnKind, turn, moment, &gone, bone.turn);
    if (gone) (*missing)[i] |= kTurnMissing;
    bone.place_is = Tell(kPlaceKind, place, moment, &gone, bone.place);
    if (gone) (*missing)[i] |= kPlaceMissing;
    bone.size_is = Tell(kSizeKind, size, moment, &gone, bone.size);
    if (gone) (*missing)[i] |= kSizeMissing;
    any = any || (*missing)[i] != 0;
  }
  if (!any) missing->clear();
  return true;
}

Moment SampleOf(const BodyBlock& block, size_t index) { return {&block, index, index, static_cast<double>(block.times[index])}; }

// The nearest sample before (`step` -1) or after (1) one that was made with all of the bones, among those of the same
// groups. False when there is none.
bool WholeSample(const BodyTrack& track, size_t block, size_t index, int step, Moment* out) {
  const uint16_t layout = track.blocks[block].layout;
  for (;;) {
    const BodyBlock& here = track.blocks[block];
    if (!Has(here.low, index)) {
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

// A value that is missing, from the whole samples before and after it.
void Fill(const Kind& kind, BodyIs* is, float* value, const BodyIs* before_is, const float* before, const BodyIs* after_is, const float* after,
          float part) {
  if (!before_is && !after_is) {
    // It was never seen with all its bones: what the game does with them is as good as anything.
    if (*is != BodyIs::Value) *is = BodyIs::Live;
    return;
  }
  const bool nearer_before = before_is && (!after_is || part <= 0.5f);
  if (before_is && after_is && *before_is == BodyIs::Value && *after_is == BodyIs::Value) {
    Mix(kind, before, after, part, value);
    *is = BodyIs::Value;
    return;
  }
  *is = nearer_before ? *before_is : *after_is;
  std::memcpy(value, nearer_before ? before : after, sizeof(float) * static_cast<size_t>(kind.numbers));
}

}  // namespace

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
  return bytes;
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
    track.layouts.clear();
    track.blocks.clear();
    track.seen.clear();
    track.ends = BodyEnd::Moves;
  }
  BodyTrack& joined = (*tracks)[static_cast<size_t>(of_one.front())];
  joined.layouts = std::move(layouts);
  joined.blocks = std::move(blocks);
  joined.seen = SeenStretches(joined);
  joined.ends = EndOf(joined);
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
  track_->seen = SeenStretches(*track_);
  track_->ends = EndOf(*track_);
}

bool BodyReader::At(const BodyTrack& track, double seconds, BodyPose* pose) {
  if (track.blocks.empty() || !std::isfinite(seconds)) return false;
  const double ticks = seconds * kBodyTicks;
  const auto after = std::upper_bound(track.blocks.begin(), track.blocks.end(), ticks,
                                      [](double at, const BodyBlock& block) { return at < static_cast<double>(block.times.front()); });
  size_t index = after == track.blocks.begin() ? 0 : static_cast<size_t>(after - track.blocks.begin()) - 1;
  Moment moment;
  const BodyBlock& here = track.blocks[index];
  if (ticks <= here.times.front()) {
    moment = SampleOf(here, 0);
  } else if (ticks >= here.times.back()) {
    moment = SampleOf(here, here.times.size() - 1);
    // Between two blocks that do not touch there is no pose of its own: the nearer one's.
    if (index + 1 < track.blocks.size() && track.blocks[index + 1].times.front() - ticks < ticks - here.times.back()) {
      ++index;
      moment = SampleOf(track.blocks[index], 0);
    }
  } else {
    const auto next = std::upper_bound(here.times.begin(), here.times.end(), ticks, [](double at, uint32_t time) { return at < time; });
    const size_t to = static_cast<size_t>(next - here.times.begin());
    moment = {&here, to - 1, to, ticks};
    if (ticks == here.times[to - 1]) moment.to = to - 1;
  }
  if (!ReadMoment(track, moment, &now_, &missing_)) return false;
  pose->layout = moment.block->layout;
  if (!missing_.empty()) FillIn(track, index, moment);
  pose->body = now_[0];
  pose->bones.assign(now_.begin() + 1, now_.end());
  return true;
}

void BodyReader::FillIn(const BodyTrack& track, size_t index, const Moment& moment) {
  const double ticks = moment.ticks;
  Moment one, other;
  const bool before = WholeSample(track, index, moment.from, -1, &one) && ReadMoment(track, one, &before_, &unused_);
  const bool behind = WholeSample(track, index, moment.to, 1, &other) && ReadMoment(track, other, &after_, &unused_);
  const double way = before && behind ? other.ticks - one.ticks : 0;
  const float part = way > 0 ? static_cast<float>(std::clamp((ticks - one.ticks) / way, 0.0, 1.0)) : 0.0f;
  for (size_t i = 0; i < missing_.size(); ++i) {
    if (missing_[i] == 0) continue;
    BodyBone& bone = now_[i];
    const BodyBone* a = before ? &before_[i] : nullptr;
    const BodyBone* b = behind ? &after_[i] : nullptr;
    if (missing_[i] & kTurnMissing) {
      Fill(kTurnKind, &bone.turn_is, bone.turn, a ? &a->turn_is : nullptr, a ? a->turn : nullptr, b ? &b->turn_is : nullptr, b ? b->turn : nullptr, part);
    }
    if (missing_[i] & kPlaceMissing) {
      Fill(kPlaceKind, &bone.place_is, bone.place, a ? &a->place_is : nullptr, a ? a->place : nullptr, b ? &b->place_is : nullptr, b ? b->place : nullptr, part);
    }
    if (missing_[i] & kSizeMissing) {
      Fill(kSizeKind, &bone.size_is, bone.size, a ? &a->size_is : nullptr, a ? a->size : nullptr, b ? &b->size_is : nullptr, b ? b->size : nullptr, part);
    }
  }
}

std::vector<BodyStretch> SeenStretches(const BodyTrack& track) {
  std::vector<BodyStretch> out;
  for (const BodyBlock& block : track.blocks) {
    const double from = block.times.front() / kBodyTicks, until = block.times.back() / kBodyTicks;
    if (!out.empty() && from - out.back().until <= kBodyGap) {
      out.back().until = until;
    } else {
      out.push_back({from, until});
    }
  }
  out.erase(std::remove_if(out.begin(), out.end(), [](const BodyStretch& one) { return one.until - one.from < kBodyShortest; }), out.end());
  return out;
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

// Whether the skeleton's first bone leans over, or is well below the middle of an upright body.
bool Lies(const BodyPose& pose) {
  if (pose.bones.empty()) return false;
  const BodyBone& root = pose.bones.front();
  const bool leans = root.turn_is == BodyIs::Value && 1 - 2 * (root.turn[0] * root.turn[0] + root.turn[1] * root.turn[1]) < kLeansOver;
  return leans || (root.place_is == BodyIs::Value && root.place[2] < -kDrops);
}

}  // namespace

BodyEnd EndOf(const BodyTrack& track) {
  BodyReader reader;
  BodyPose pose;
  const double last = track.last();
  if (!reader.At(track, last, &pose) || !Placed(pose)) return BodyEnd::Moves;
  const bool lies = Lies(pose);
  const BodyBone end = pose.body;
  const double before = std::max(track.first(), last - kLiesStill);
  if (!(before < last) || !reader.At(track, before, &pose) || !Placed(pose)) return BodyEnd::Moves;
  const auto down = [&] { return pose.body.place[1] - end.place[1]; };
  const auto across = [&] { return std::hypot(pose.body.place[0] - end.place[0], pose.body.place[2] - end.place[2]); };
  if (std::hypot(across(), down()) > kLiesStillWithin * (last - before)) return BodyEnd::Moves;
  if (lies) return BodyEnd::Lies;
  for (double at = before; at >= std::max(track.first(), last - kDropsWithin); at -= kLookedAtEvery) {
    if (reader.At(track, at, &pose) && Placed(pose) && across() < kDropsNear && down() > kDrops) return BodyEnd::Fell;
  }
  return BodyEnd::Moves;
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
