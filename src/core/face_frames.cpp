#include "core/face_frames.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gta6d {
namespace {

constexpr uint32_t kFaceBinaryMagic = 0x43414647u;   // "GFAC"
constexpr uint8_t kFaceBinaryVersion = 1u;
constexpr double kFaceMinInterval = 0.030;           // ~33 Hz max capture rate
constexpr double kFaceForceKeyframeGap = 0.35;       // force sample if idle for 350 ms
constexpr float kFaceDeltaEpsilon = 0.0015f;         // ignore sub-0.15% noise

void AppendBytes(std::vector<uint8_t>* out, const void* src, size_t count) {
  if (count == 0) return;
  const size_t at = out->size();
  out->resize(at + count);
  std::memcpy(out->data() + at, src, count);
}

template <class T>
void AppendOne(std::vector<uint8_t>* out, const T& value) {
  AppendBytes(out, &value, sizeof(T));
}

template <class T>
bool ReadOne(const uint8_t* bytes, size_t size, size_t* cursor, T* out) {
  if (size - *cursor < sizeof(T)) return false;
  std::memcpy(out, bytes + *cursor, sizeof(T));
  *cursor += sizeof(T);
  return true;
}

bool ValuesDiffer(uint16_t a, uint16_t b) {
  if (a == b) return false;
  if (a == kFaceUnset || b == kFaceUnset) return true;
  return std::fabs(FaceUnpackFloat(a) - FaceUnpackFloat(b)) > kFaceDeltaEpsilon;
}

}  // namespace

uint16_t FacePackFloat(float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  if (bits == 0xFFFFFFFFu || !std::isfinite(value)) return kFaceUnset;
  const uint32_t sign = (bits >> 16) & 0x8000u;
  int32_t exp = static_cast<int32_t>((bits >> 23) & 0xFFu) - 127 + 15;
  uint32_t mant = bits & 0x007FFFFFu;
  if (exp <= 0) {
    if (exp < -10) return static_cast<uint16_t>(sign);
    mant = (mant | 0x00800000u) >> static_cast<uint32_t>(1 - exp);
    const uint32_t rounded = (mant + 0x00001000u) >> 13;
    return static_cast<uint16_t>(sign | rounded);
  }
  if (exp >= 31) {
    // Clamp finite overflow to max finite binary16 (never collide with kFaceUnset = 0xFFFF).
    return static_cast<uint16_t>(sign | 0x7BFFu);
  }
  uint32_t half = sign | (static_cast<uint32_t>(exp) << 10) | ((mant + 0x00001000u) >> 13);
  if ((half & 0x7FFFu) >= 0x7C00u) half = sign | 0x7BFFu;
  return static_cast<uint16_t>(half);
}

float FaceUnpackFloat(uint16_t packed) {
  if (packed == kFaceUnset) {
    float nan_bits = 0.0f;
    const uint32_t raw = 0xFFFFFFFFu;
    std::memcpy(&nan_bits, &raw, sizeof(nan_bits));
    return nan_bits;
  }
  const uint32_t sign = static_cast<uint32_t>(packed & 0x8000u) << 16;
  const uint32_t exp = (packed >> 10) & 0x1Fu;
  const uint32_t mant = packed & 0x03FFu;
  uint32_t out = 0;
  if (exp == 0) {
    if (mant == 0) {
      out = sign;
    } else {
      uint32_t m = mant;
      int32_t e = -14;
      while ((m & 0x0400u) == 0) {
        m <<= 1;
        --e;
      }
      m &= 0x03FFu;
      out = sign | (static_cast<uint32_t>(e + 127) << 23) | (m << 13);
    }
  } else if (exp == 31) {
    out = 0xFFFFFFFFu;
  } else {
    out = sign | ((exp + 112u) << 23) | (mant << 13);
  }
  float result = 0.0f;
  std::memcpy(&result, &out, sizeof(result));
  return result;
}

size_t FaceTimeline::total_floats() const {
  size_t total = 0;
  for (const FaceChannelId& ch : channels) total += ch.floats;
  return total;
}

size_t FaceTimeline::bytes() const {
  return channels.size() * sizeof(FaceChannelId) + times.size() * sizeof(uint32_t) + is_key.size() +
         offsets.size() * sizeof(uint32_t) + data.size() * sizeof(uint16_t);
}

bool FaceTimeline::DecodeSample(size_t idx, std::vector<uint16_t>* out_values) const {
  if (!out_values || empty() || idx >= times.size() || offsets.size() != times.size() + 1 ||
      is_key.size() != times.size()) {
    return false;
  }
  const size_t n = total_floats();
  if (n == 0 || n > kFaceMaxFloats) return false;
  // Walk back to the nearest keyframe at or before idx.
  size_t key = idx;
  while (key > 0 && !is_key[key]) --key;
  if (!is_key[key]) return false;
  out_values->assign(n, kFaceUnset);
  const uint32_t k0 = offsets[key];
  const uint32_t k1 = offsets[key + 1];
  if (k1 < k0 || k1 > data.size()) return false;
  const size_t klen = std::min<size_t>(n, k1 - k0);
  if (klen > 0) std::memcpy(out_values->data(), data.data() + k0, klen * sizeof(uint16_t));
  for (size_t s = key + 1; s <= idx; ++s) {
    const uint32_t d0 = offsets[s];
    const uint32_t d1 = offsets[s + 1];
    if (d1 < d0 || d1 > data.size()) return false;
    if (is_key[s]) {
      out_values->assign(n, kFaceUnset);
      const size_t len = std::min<size_t>(n, d1 - d0);
      if (len > 0) std::memcpy(out_values->data(), data.data() + d0, len * sizeof(uint16_t));
    } else {
      for (uint32_t p = d0; p + 1 < d1; p += 2) {
        const uint16_t slot = data[p];
        const uint16_t val = data[p + 1];
        if (slot < n) (*out_values)[slot] = val;
      }
    }
  }
  return true;
}

bool FaceTimeline::Sample(double seconds, std::vector<uint16_t>* out_values) const {
  if (!out_values || empty() || !std::isfinite(seconds)) return false;
  const double clamped = std::max(0.0, seconds);
  const uint32_t target = clamped * kFaceTicks >= static_cast<double>(0xFFFFFFFFu)
                              ? 0xFFFFFFFFu
                              : static_cast<uint32_t>(std::llround(clamped * kFaceTicks));
  if (times.size() == 1 || target <= times.front()) return DecodeSample(0, out_values);
  if (target >= times.back()) return DecodeSample(times.size() - 1, out_values);

  const auto it = std::lower_bound(times.begin(), times.end(), target);
  const size_t b = static_cast<size_t>(it - times.begin());
  if (b == 0) return DecodeSample(0, out_values);
  if (times[b] == target) return DecodeSample(b, out_values);
  const size_t a = b - 1;
  const uint32_t ta = times[a];
  const uint32_t tb = times[b];
  if (tb <= ta) return DecodeSample(a, out_values);
  // Don't interpolate across a long recording gap (> 0.5 s).
  const double dt = static_cast<double>(tb - ta) / kFaceTicks;
  const float u = static_cast<float>(static_cast<double>(target - ta) / static_cast<double>(tb - ta));
  if (dt > 0.5) return DecodeSample(u < 0.5f ? a : b, out_values);

  if (!DecodeSample(a, out_values)) return false;
  // Decode b incrementally from a if b is a delta frame (fast path: O(changed slots)).
  if (!is_key[b]) {
    const uint32_t d0 = offsets[b];
    const uint32_t d1 = offsets[b + 1];
    if (d1 < d0 || d1 > data.size()) return false;
    const size_t n = out_values->size();
    for (uint32_t p = d0; p + 1 < d1; p += 2) {
      const uint16_t slot = data[p];
      const uint16_t vb = data[p + 1];
      if (slot >= n) continue;
      const uint16_t va = (*out_values)[slot];
      if (va == kFaceUnset || vb == kFaceUnset) {
        (*out_values)[slot] = u < 0.5f ? va : vb;
      } else {
        const float fa = FaceUnpackFloat(va);
        const float fb = FaceUnpackFloat(vb);
        (*out_values)[slot] = FacePackFloat(fa + (fb - fa) * u);
      }
    }
    return true;
  }

  // b is a keyframe: blend slot by slot.
  const uint32_t k0 = offsets[b];
  const uint32_t k1 = offsets[b + 1];
  if (k1 < k0 || k1 > data.size()) return false;
  const size_t n = out_values->size();
  const size_t klen = std::min<size_t>(n, k1 - k0);
  for (size_t i = 0; i < n; ++i) {
    const uint16_t va = (*out_values)[i];
    const uint16_t vb = i < klen ? data[k0 + i] : kFaceUnset;
    if (va == vb) continue;
    if (va == kFaceUnset || vb == kFaceUnset) {
      (*out_values)[i] = u < 0.5f ? va : vb;
    } else {
      const float fa = FaceUnpackFloat(va);
      const float fb = FaceUnpackFloat(vb);
      (*out_values)[i] = FacePackFloat(fa + (fb - fa) * u);
    }
  }
  return true;
}

void FaceTimeline::AppendFrom(const FaceTimeline& other) {
  if (other.empty()) return;
  if (empty()) {
    *this = other;
    return;
  }
  // Re-encode other's samples through FaceTimelineWriter so channel tables merge cleanly.
  FaceTimeline merged = *this;
  FaceTimelineWriter writer(&merged);
  std::vector<uint16_t> vals;
  const uint32_t min_t = times.back();
  for (size_t i = 0; i < other.times.size(); ++i) {
    if (other.times[i] <= min_t) continue;
    if (!other.DecodeSample(i, &vals)) continue;
    writer.Add(static_cast<double>(other.times[i]) / kFaceTicks, other.channels.data(), other.channels.size(),
               vals.data(), vals.size());
  }
  *this = std::move(merged);
}

void FaceTimeline::WriteBinary(std::vector<uint8_t>* out) const {
  if (!out) return;
  out->clear();
  if (empty()) return;
  AppendOne(out, kFaceBinaryMagic);
  AppendOne(out, kFaceBinaryVersion);
  const uint8_t pad[3] = {};
  AppendBytes(out, pad, sizeof(pad));
  const uint32_t ch_count = static_cast<uint32_t>(channels.size());
  const uint32_t sample_count = static_cast<uint32_t>(times.size());
  const uint32_t data_count = static_cast<uint32_t>(data.size());
  AppendOne(out, ch_count);
  AppendOne(out, sample_count);
  AppendOne(out, data_count);
  for (const FaceChannelId& ch : channels) {
    AppendOne(out, ch.id);
    AppendOne(out, ch.floats);
    AppendOne(out, ch.second);
    const uint16_t ch_pad = 0;
    AppendOne(out, ch_pad);
  }
  // Delta-encode timestamps for high compressibility.
  AppendOne(out, times[0]);
  for (size_t i = 1; i < times.size(); ++i) {
    const uint32_t dt = times[i] - times[i - 1];
    AppendOne(out, dt);
  }
  AppendBytes(out, is_key.data(), is_key.size());
  for (size_t i = 0; i < sample_count; ++i) {
    const uint32_t len = offsets[i + 1] - offsets[i];
    AppendOne(out, static_cast<uint16_t>(std::min<uint32_t>(len, 0xFFFFu)));
  }
  if (!data.empty()) AppendBytes(out, data.data(), data.size() * sizeof(uint16_t));
}

bool FaceTimeline::ReadBinary(const uint8_t* bytes, size_t size) {
  channels.clear();
  times.clear();
  is_key.clear();
  offsets.clear();
  data.clear();
  if (size == 0) return true;
  if (!bytes) return false;
  size_t cursor = 0;
  uint32_t magic = 0;
  uint8_t ver = 0;
  uint8_t pad[3] = {};
  uint32_t ch_count = 0, sample_count = 0, data_count = 0;
  if (!ReadOne(bytes, size, &cursor, &magic) || magic != kFaceBinaryMagic ||
      !ReadOne(bytes, size, &cursor, &ver) || ver != kFaceBinaryVersion ||
      size - cursor < 3) {
    return false;
  }
  std::memcpy(pad, bytes + cursor, 3);
  cursor += 3;
  if (pad[0] != 0 || pad[1] != 0 || pad[2] != 0) return false;
  if (!ReadOne(bytes, size, &cursor, &ch_count) || !ReadOne(bytes, size, &cursor, &sample_count) ||
      !ReadOne(bytes, size, &cursor, &data_count)) {
    return false;
  }
  if (ch_count == 0 || ch_count > kFaceMaxChannels || sample_count == 0 || sample_count > 1000000u ||
      data_count > 32u * 1024u * 1024u) {
    return false;
  }
  channels.resize(ch_count);
  size_t float_sum = 0;
  for (uint32_t i = 0; i < ch_count; ++i) {
    uint16_t ch_pad = 0;
    if (!ReadOne(bytes, size, &cursor, &channels[i].id) || !ReadOne(bytes, size, &cursor, &channels[i].floats) ||
        !ReadOne(bytes, size, &cursor, &channels[i].second) || !ReadOne(bytes, size, &cursor, &ch_pad)) {
      return false;
    }
    if ((channels[i].floats != 1 && channels[i].floats != 2) || channels[i].second > 1 || ch_pad != 0) return false;
    float_sum += channels[i].floats;
  }
  if (float_sum == 0 || float_sum > kFaceMaxFloats) return false;

  times.resize(sample_count);
  if (!ReadOne(bytes, size, &cursor, &times[0])) return false;
  for (uint32_t i = 1; i < sample_count; ++i) {
    uint32_t dt = 0;
    if (!ReadOne(bytes, size, &cursor, &dt) || dt == 0 || times[i - 1] > 0xFFFFFFFFu - dt) return false;
    times[i] = times[i - 1] + dt;
  }

  if (size - cursor < sample_count) return false;
  is_key.assign(bytes + cursor, bytes + cursor + sample_count);
  cursor += sample_count;
  if (is_key[0] != 1) return false;
  for (uint8_t k : is_key) {
    if (k > 1) return false;
  }

  offsets.resize(static_cast<size_t>(sample_count) + 1, 0);
  uint32_t running = 0;
  for (uint32_t i = 0; i < sample_count; ++i) {
    uint16_t len = 0;
    if (!ReadOne(bytes, size, &cursor, &len)) return false;
    if (is_key[i]) {
      if (len > float_sum) return false;
    } else if ((len & 1u) != 0) {
      return false;
    }
    if (running > data_count - len) return false;
    running += len;
    offsets[i + 1] = running;
  }
  if (running != data_count) return false;

  const size_t data_bytes = static_cast<size_t>(data_count) * sizeof(uint16_t);
  if (size - cursor != data_bytes) return false;
  data.resize(data_count);
  if (data_bytes > 0) std::memcpy(data.data(), bytes + cursor, data_bytes);
  return true;
}

bool FaceTimelineWriter::Add(double seconds, const FaceChannelId* ids, size_t id_count, const uint16_t* values,
                             size_t value_count) {
  if (!timeline_ || !ids || !values || id_count == 0 || value_count == 0 || !std::isfinite(seconds) || seconds < 0.0) {
    return false;
  }
  if (!timeline_->times.empty() && seconds <= last_seconds_) return false;
  if (last_seconds_ >= 0.0 && seconds - last_seconds_ < kFaceMinInterval) return false;

  const uint32_t tick = seconds * kFaceTicks >= static_cast<double>(0xFFFFFFFFu)
                            ? 0xFFFFFFFFu
                            : static_cast<uint32_t>(std::llround(seconds * kFaceTicks));
  if (!timeline_->times.empty() && tick <= timeline_->times.back()) return false;

  // Map incoming channel table onto timeline_->channels (appending unseen channels up to limits).
  size_t total_f = timeline_->total_floats();
  cur_values_.assign(total_f, kFaceUnset);
  size_t src_off = 0;
  for (size_t i = 0; i < id_count; ++i) {
    const FaceChannelId& ch = ids[i];
    if (ch.floats != 1 && ch.floats != 2) return false;
    if (src_off + ch.floats > value_count) return false;
    size_t dst_off = 0;
    bool found = false;
    for (const FaceChannelId& existing : timeline_->channels) {
      if (existing == ch) {
        found = true;
        break;
      }
      dst_off += existing.floats;
    }
    if (!found) {
      if (timeline_->channels.size() < kFaceMaxChannels && total_f + ch.floats <= kFaceMaxFloats) {
        dst_off = total_f;
        timeline_->channels.push_back(ch);
        total_f += ch.floats;
        cur_values_.resize(total_f, kFaceUnset);
        last_values_.resize(total_f, kFaceUnset);
        found = true;
      }
    }
    if (found) {
      for (uint8_t f = 0; f < ch.floats; ++f) cur_values_[dst_off + f] = values[src_off + f];
    }
    src_off += ch.floats;
  }
  if (total_f == 0) return false;

  const size_t idx = timeline_->times.size();
  bool keyframe = (idx == 0) || (idx % kFaceKeyframeStride == 0) || (last_values_.size() != total_f);

  // Skip completely redundant frames unless we've waited long enough for a clean hold anchor.
  if (!keyframe && last_seconds_ >= 0.0 && seconds - last_seconds_ < kFaceForceKeyframeGap) {
    bool any_change = false;
    for (size_t i = 0; i < total_f; ++i) {
      if (ValuesDiffer(last_values_[i], cur_values_[i])) {
        any_change = true;
        break;
      }
    }
    if (!any_change) return false;
  }

  if (timeline_->offsets.empty()) timeline_->offsets.push_back(0);
  if (!keyframe) {
    // Emit delta pairs if strictly smaller than a full keyframe; otherwise promote to keyframe.
    size_t changed = 0;
    for (size_t i = 0; i < total_f; ++i) {
      if (ValuesDiffer(last_values_[i], cur_values_[i])) ++changed;
    }
    if (changed * 2 >= total_f) keyframe = true;
  }

  timeline_->times.push_back(tick);
  timeline_->is_key.push_back(keyframe ? 1u : 0u);
  if (keyframe) {
    timeline_->data.insert(timeline_->data.end(), cur_values_.begin(), cur_values_.end());
  } else {
    for (size_t i = 0; i < total_f; ++i) {
      if (ValuesDiffer(last_values_[i], cur_values_[i])) {
        timeline_->data.push_back(static_cast<uint16_t>(i));
        timeline_->data.push_back(cur_values_[i]);
      }
    }
  }
  timeline_->offsets.push_back(static_cast<uint32_t>(timeline_->data.size()));
  last_values_ = cur_values_;
  last_seconds_ = seconds;
  return true;
}

}  // namespace gta6d
