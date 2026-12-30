#include "core/look_track.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

// What a curve through keys reads of them. `bend_scale` turns a slope of the key's own value into one of what the curve runs
// in (a focus pulled optically runs in one over the distance).
struct AsLook {
  static float Value(const LookKey& k) { return k.value; }
  static void SetValue(LookKey* k, double v) { k->value = static_cast<float>(v); }
  static double BendScale(const LookKey&) { return 1.0; }
};
struct AsFocus {
  static float Value(const LookKey& k) { return 1.0f / std::max(0.1f, k.value); }
  static void SetValue(LookKey* k, double v) { k->value = static_cast<float>(1.0 / std::max(1.0 / 500.0, v)); }   // a handle can take it past infinity
  static double BendScale(const LookKey& k) { return -1.0 / (std::max(0.1, static_cast<double>(k.value)) * std::max(0.1, static_cast<double>(k.value))); }
};
struct AsSpeed {
  static float Value(const SpeedKey& k) { return k.speed; }
  static void SetValue(SpeedKey* k, double v) { k->speed = ClampRampSpeed(static_cast<float>(v)); }
  static double BendScale(const SpeedKey&) { return 1.0; }
};

// The slope at a key that its neighbours give (Fritsch-Carlson monotone cubic Hermite): C1 smooth with zero overshoot.
template <typename As, typename Key>
double PlainSlope(const std::vector<Key>& keys, size_t idx) {
  if (idx == 0) {
    const double dx = keys[1].frame - keys[0].frame;
    return dx > 0 ? (As::Value(keys[1]) - As::Value(keys[0])) / dx : 0.0;
  }
  if (idx + 1 >= keys.size()) {
    const double dx = keys[idx].frame - keys[idx - 1].frame;
    return dx > 0 ? (As::Value(keys[idx]) - As::Value(keys[idx - 1])) / dx : 0.0;
  }
  const double dx0 = keys[idx].frame - keys[idx - 1].frame;
  const double dx1 = keys[idx + 1].frame - keys[idx].frame;
  if (dx0 <= 0 || dx1 <= 0) return 0.0;
  const double d0 = (As::Value(keys[idx]) - As::Value(keys[idx - 1])) / dx0;
  const double d1 = (As::Value(keys[idx + 1]) - As::Value(keys[idx])) / dx1;
  if (d0 * d1 <= 0.0) return 0.0;  // local extremum: flat tangent prevents overshoot
  const double w0 = 2.0 * dx1 + dx0;
  const double w1 = dx1 + 2.0 * dx0;
  return (w0 + w1) / (w0 / d0 + w1 / d1);
}

template <typename Key>
bool Bent(const Key& a, const Key& b) { return a.ease != KeyEase::Hold && (a.bend.out_reach > 0 || b.bend.in_reach > 0); }

// The stretch from key `i` to the next, with the handles its keys have and, on a side without one, the slope the curve has
// there anyway. In what the curve runs in.
template <typename As, typename Key>
BendSpan SpanOf(const std::vector<Key>& keys, size_t i) {
  const Key& a = keys[i];
  const Key& b = keys[i + 1];
  BendSpan span;
  span.from = As::Value(a);
  span.to = As::Value(b);
  span.length = b.frame - a.frame;
  const bool straight = a.ease == KeyEase::Linear || b.ease == KeyEase::Linear;
  const double chord = span.length > 0 ? (span.to - span.from) / span.length : 0.0;
  if (a.bend.out_reach > 0) {
    span.out_slope = a.bend.out_slope * As::BendScale(a);
    span.out_reach = a.bend.out_reach;
  } else {
    span.out_slope = straight ? chord : a.ease == KeyEase::Ease || a.ease == KeyEase::EaseOut ? 0.0 : PlainSlope<As>(keys, i);
  }
  if (b.bend.in_reach > 0) {
    span.in_slope = b.bend.in_slope * As::BendScale(b);
    span.in_reach = b.bend.in_reach;
  } else {
    span.in_slope = straight ? chord : b.ease == KeyEase::Ease || b.ease == KeyEase::EaseIn ? 0.0 : PlainSlope<As>(keys, i + 1);
  }
  return span;
}

// The key a frame comes after, of keys on both sides of it.
template <typename Key>
size_t Before(const std::vector<Key>& keys, double frame) {
  if (keys.size() <= 2) return 0;
  const auto after = std::upper_bound(keys.begin() + 1, keys.end() - 1, frame,
                                      [](double f, const Key& k) { return f < k.frame; });
  return static_cast<size_t>(after - keys.begin()) - 1;
}

template <typename As, typename Key>
bool SampleScalar(const std::vector<Key>& keys, double frame, float* out) {
  if (keys.empty() || !out) return false;
  if (keys.size() == 1 || frame <= keys.front().frame) {
    *out = As::Value(keys.front());
    return true;
  }
  if (frame >= keys.back().frame) {
    *out = As::Value(keys.back());
    return true;
  }
  const size_t i = Before(keys, frame);
  const Key& a = keys[i];
  const Key& b = keys[i + 1];
  const double span = static_cast<double>(b.frame - a.frame);
  if (span <= 0.0 || a.ease == KeyEase::Hold) {
    *out = As::Value(a);
    return true;
  }
  if (Bent(a, b)) {
    *out = static_cast<float>(BendAt(SpanOf<As>(keys, i), frame - a.frame));
    return true;
  }
  const double va = As::Value(a);
  const double vb = As::Value(b);
  const double u = std::clamp((frame - a.frame) / span, 0.0, 1.0);
  if (a.ease == KeyEase::Linear || b.ease == KeyEase::Linear) {
    *out = static_cast<float>(va + (vb - va) * u);
    return true;
  }
  const BendSpan plain = SpanOf<As>(keys, i);
  const double m0 = plain.out_slope * span;
  const double m1 = plain.in_slope * span;
  const double u2 = u * u;
  const double u3 = u2 * u;
  const double h00 = 2.0 * u3 - 3.0 * u2 + 1.0;
  const double h10 = u3 - 2.0 * u2 + u;
  const double h01 = -2.0 * u3 + 3.0 * u2;
  const double h11 = u3 - u2;
  *out = static_cast<float>(h00 * va + h10 * m0 + h01 * vb + h11 * m1);
  return true;
}

template <typename As, typename Key>
KeyBend HandlesOf(const std::vector<Key>& keys, size_t index) {
  KeyBend out;
  if (index >= keys.size()) return out;
  const double scale = As::BendScale(keys[index]);
  if (index > 0 && keys[index - 1].ease != KeyEase::Hold) {
    const BendSpan span = SpanOf<As>(keys, index - 1);
    out.in_slope = static_cast<float>(span.in_slope / scale);
    out.in_reach = static_cast<float>(span.in_reach);
  }
  if (index + 1 < keys.size() && keys[index].ease != KeyEase::Hold) {
    const BendSpan span = SpanOf<As>(keys, index);
    out.out_slope = static_cast<float>(span.out_slope / scale);
    out.out_reach = static_cast<float>(span.out_reach);
  }
  return out;
}

template <typename As, typename Key>
bool InsertOn(std::vector<Key>* keys, int frame) {
  if (!keys || keys->size() < 2 || frame <= keys->front().frame || frame >= keys->back().frame) return false;
  const size_t i = Before(*keys, frame);
  if ((*keys)[i].frame == frame) return false;
  float value = 0;
  if (!SampleScalar<As>(*keys, frame, &value)) return false;
  Key key;
  key.frame = frame;
  Key& a = (*keys)[i];
  Key& b = (*keys)[i + 1];
  if (a.ease == KeyEase::Hold || a.ease == KeyEase::Linear) key.ease = a.ease;   // what is cut stays straight
  if (a.ease == KeyEase::Hold) {
    As::SetValue(&key, value);
  } else if (Bent(a, b)) {
    BendSpan left, right;
    CutBend(SpanOf<As>(*keys, i), frame - a.frame, &left, &right);
    As::SetValue(&key, left.to);
    const double at_a = As::BendScale(a), at_key = As::BendScale(key), at_b = As::BendScale(b);
    a.bend.out_slope = static_cast<float>(left.out_slope / at_a);
    a.bend.out_reach = static_cast<float>(left.out_reach);
    key.bend = KeyBend{static_cast<float>(left.in_slope / at_key), static_cast<float>(left.in_reach),
                       static_cast<float>(right.out_slope / at_key), static_cast<float>(right.out_reach)};
    b.bend.in_slope = static_cast<float>(right.in_slope / at_b);
    b.bend.in_reach = static_cast<float>(right.in_reach);
  } else {
    As::SetValue(&key, value);
  }
  keys->insert(keys->begin() + static_cast<std::ptrdiff_t>(i) + 1, key);
  return true;
}

template <typename Key>
bool BentBetween(const std::vector<Key>& keys, int frame) {
  if (keys.size() < 2 || frame <= keys.front().frame || frame >= keys.back().frame) return false;
  const size_t i = Before(keys, frame);
  return keys[i].frame != frame && Bent(keys[i], keys[i + 1]);
}

}  // namespace

const char* LookChannelName(LookChannel channel) {
  switch (channel) {
    case LookChannel::DofFocus: return "dof-focus";
    case LookChannel::DofBlur: return "dof-blur";
    case LookChannel::Exposure: return "exposure";
    case LookChannel::Fade: return "fade";
    case LookChannel::Brightness: return "brightness";
    case LookChannel::Sharpness: return "sharpness";
    case LookChannel::Vignette: return "vignette";
    case LookChannel::Contrast: return "contrast";
    case LookChannel::Saturation: return "saturation";
    case LookChannel::Temperature: return "temperature";
    case LookChannel::Halation: return "halation";
    case LookChannel::Chromatic: return "chromatic";
    case LookChannel::Fisheye: return "fisheye";
    case LookChannel::ShadowTint: return "shadow-tint";
    case LookChannel::HighlightTint: return "highlight-tint";
    case LookChannel::Matte: return "matte";
    case LookChannel::Flare: return "flare";
    case LookChannel::Streak: return "streak";
    case LookChannel::Lut: return "lut";
    case LookChannel::Hour: return "hour";
    case LookChannel::Grain: return "grain";
    case LookChannel::MotionBlur: return "motion-blur";
  }
  return "dof-focus";
}

bool LookChannelFromName(std::string_view name, LookChannel* out) {
  if (!out) return false;
  for (int i = 0; i < kLookChannelCount; ++i) {
    const auto channel = static_cast<LookChannel>(i);
    if (name == LookChannelName(channel)) { *out = channel; return true; }
  }
  if (name == "dof-focus" || name == "focus") {
    *out = LookChannel::DofFocus;
    return true;
  }
  if (name == "dof-blur" || name == "blur") {
    *out = LookChannel::DofBlur;
    return true;
  }
  if (name == "exposure" || name == "exposure-shift") {
    *out = LookChannel::Exposure;
    return true;
  }
  if (name == "fade") {
    *out = LookChannel::Fade;
    return true;
  }
  if (name == "brightness") {
    *out = LookChannel::Brightness;
    return true;
  }
  if (name == "sharpness") {
    *out = LookChannel::Sharpness;
    return true;
  }
  if (name == "vignette" || name == "vignette-amount") {
    *out = LookChannel::Vignette;
    return true;
  }
  if (name == "grain" || name == "grain-amount") {
    *out = LookChannel::Grain;
    return true;
  }
  return false;
}

float ClampLookValue(LookChannel channel, float value) {
  if (!std::isfinite(value)) value = 0.0f;
  switch (channel) {
    case LookChannel::DofFocus: return std::clamp(value, 0.1f, 500.0f);
    case LookChannel::DofBlur: return std::clamp(value, 0.0f, 2.0f);
    case LookChannel::Exposure: return std::clamp(value, -6.0f, 6.0f);
    case LookChannel::Fade: return std::clamp(value, 0.0f, 1.0f);
    case LookChannel::Brightness: return std::clamp(value, -1.0f, 1.0f);
    case LookChannel::Sharpness: return std::clamp(value, 0.0f, 3.0f);
    case LookChannel::Vignette: return std::clamp(value, 0.0f, 2.0f);
    case LookChannel::Contrast:
    case LookChannel::Saturation:
    case LookChannel::Temperature:
    case LookChannel::ShadowTint:
    case LookChannel::HighlightTint: return std::clamp(value, -100.0f, 100.0f);
    case LookChannel::Halation:
    case LookChannel::Chromatic:
    case LookChannel::Fisheye:
    case LookChannel::Flare:
    case LookChannel::Streak:
    case LookChannel::Lut:
    case LookChannel::MotionBlur:
    case LookChannel::Matte: return std::clamp(value, 0.0f, 100.0f);
    case LookChannel::Grain: return std::clamp(value, 0.0f, 12.0f);
    case LookChannel::Hour: return std::clamp(value, 0.0f, 24.0f);
  }
  return value;
}

float ClampRampSpeed(float speed) {
  if (!std::isfinite(speed)) return 1.0f;
  return std::clamp(speed, kMinRampSpeed, kMaxRampSpeed);
}

void SetLookKey(std::vector<LookKey>* keys, int frame, float value) {
  if (!keys) return;
  KeyEase ease = KeyEase::Smooth;
  for (const LookKey& k : *keys) {
    if (k.frame == std::max(0, frame)) ease = k.ease;
  }
  SetLookKey(keys, frame, value, ease);
}

void SetLookKey(std::vector<LookKey>* keys, int frame, float value, KeyEase ease) {
  if (!keys) return;
  frame = std::max(0, frame);
  for (LookKey& k : *keys) {
    if (k.frame == frame) {
      k.value = value;
      k.ease = ease;
      return;
    }
  }
  keys->push_back(LookKey{frame, value, ease});
  std::sort(keys->begin(), keys->end(), [](const LookKey& a, const LookKey& b) { return a.frame < b.frame; });
}

bool RemoveLookKey(std::vector<LookKey>* keys, int frame) {
  if (!keys) return false;
  const auto it = std::find_if(keys->begin(), keys->end(), [frame](const LookKey& k) { return k.frame == frame; });
  if (it == keys->end()) return false;
  keys->erase(it);
  return true;
}

void SetSpeedKey(std::vector<SpeedKey>* keys, int frame, float speed, KeyEase ease) {
  if (!keys) return;
  frame = std::max(0, frame);
  speed = ClampRampSpeed(speed);
  for (SpeedKey& k : *keys) {
    if (k.frame == frame) {
      k.speed = speed;
      k.ease = ease;
      return;
    }
  }
  keys->push_back(SpeedKey{frame, speed, ease});
  std::sort(keys->begin(), keys->end(), [](const SpeedKey& a, const SpeedKey& b) { return a.frame < b.frame; });
}

bool RemoveSpeedKey(std::vector<SpeedKey>* keys, int frame) {
  if (!keys) return false;
  const auto it = std::find_if(keys->begin(), keys->end(), [frame](const SpeedKey& k) { return k.frame == frame; });
  if (it == keys->end()) return false;
  keys->erase(it);
  return true;
}

bool SampleLookCurve(const std::vector<LookKey>& keys, double frame, float* out) {
  return SampleScalar<AsLook>(keys, frame, out);
}

bool SampleFocusCurve(const std::vector<LookKey>& keys, double frame, bool optical, float* out) {
  if (!optical) return SampleLookCurve(keys, frame, out);
  if (!out || !SampleScalar<AsFocus>(keys, frame, out)) return false;
  *out = 1.0f / std::max(1e-4f, *out);   // a handle can take it past infinity
  return true;
}

float SampleSpeedRamp(const std::vector<SpeedKey>& keys, double frame) {
  float value = 1.0f;
  if (!SampleScalar<AsSpeed>(keys, frame, &value)) return 1.0f;
  return ClampRampSpeed(value);
}

KeyBend LookHandles(const std::vector<LookKey>& keys, size_t index, bool optical) {
  return optical ? HandlesOf<AsFocus>(keys, index) : HandlesOf<AsLook>(keys, index);
}
KeyBend SpeedHandles(const std::vector<SpeedKey>& keys, size_t index) { return HandlesOf<AsSpeed>(keys, index); }

bool InsertLookKey(std::vector<LookKey>* keys, int frame, bool optical) {
  return optical ? InsertOn<AsFocus>(keys, frame) : InsertOn<AsLook>(keys, frame);
}
bool InsertSpeedKey(std::vector<SpeedKey>* keys, int frame) { return InsertOn<AsSpeed>(keys, frame); }

bool BentAt(const std::vector<LookKey>& keys, int frame) { return BentBetween(keys, frame); }
bool BentAt(const std::vector<SpeedKey>& keys, int frame) { return BentBetween(keys, frame); }

std::vector<double> BuildRampedFrames(int first, int last, int film_fps, int out_fps, double base_speed,
                                      const std::vector<SpeedKey>& keys) {
  std::vector<double> frames;
  if (last <= first || film_fps <= 0 || out_fps <= 0 || !(base_speed > 0.0) || !std::isfinite(base_speed)) return frames;
  const double ratio = base_speed * static_cast<double>(film_fps) / static_cast<double>(out_fps);
  double f = static_cast<double>(first);
  frames.push_back(f);
  while (f < static_cast<double>(last) - 1e-6 && static_cast<int>(frames.size()) < kMaxRampedExportFrames) {
    const double s1 = SampleSpeedRamp(keys, f);
    const double step1 = ratio * s1;
    const double mid = std::min(static_cast<double>(last), f + 0.5 * step1);
    const double s2 = SampleSpeedRamp(keys, mid);
    const double step = std::max(1e-4, ratio * s2);
    f += step;
    if (f >= static_cast<double>(last) - 1e-6) {
      frames.push_back(static_cast<double>(last));
      break;
    }
    frames.push_back(f);
  }
  return frames;
}

}  // namespace gta6d
