#include "core/transform_track.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

struct Span {
  double a, b, c, d;
};

struct Leg {
  Span t;
  bool straight_out = false;
  bool straight_in = false;
  bool from_a = false;
  bool on_to_d = false;
};

struct Ends {
  double out_of_b, into_c;
};

double Clean(float v) { return std::isfinite(v) ? static_cast<double>(v) : 0.0; }

double Hermite(const Span& v, const Ends& ends, double u) {
  const double u2 = u * u, u3 = u2 * u;
  return (2.0 * u3 - 3.0 * u2 + 1.0) * v.b + (u3 - 2.0 * u2 + u) * ends.out_of_b + (-2.0 * u3 + 3.0 * u2) * v.c +
         (u3 - u2) * ends.into_c;
}

Ends PlaceEnds(const Span& v, const Leg& leg) {
  const Span& t = leg.t;
  const double span = t.c - t.b;
  return {leg.straight_out ? v.c - v.b : (v.c - v.a) / (t.c - t.a) * span,
          leg.straight_in ? v.c - v.b : (v.d - v.b) / (t.d - t.b) * span};
}

double Within(double speed, double before, double after) {
  if (before * after <= 0.0) return 0.0;
  const double most = 3.0 * std::min(std::fabs(before), std::fabs(after));
  return std::clamp(speed, -most, most);
}

Ends AngleEnds(const Span& v, const Leg& leg) {
  const Span& t = leg.t;
  const double span = t.c - t.b, there = v.c - v.b;
  Ends ends = PlaceEnds(v, leg);
  if (leg.from_a && !leg.straight_out) ends.out_of_b = Within(ends.out_of_b, (v.b - v.a) / (t.b - t.a) * span, there);
  if (leg.on_to_d && !leg.straight_in) ends.into_c = Within(ends.into_c, there, (v.d - v.c) / (t.d - t.c) * span);
  return ends;
}

double Eased(double u, bool rests_on_b, bool rests_on_c) {
  const double out_of_b = rests_on_b ? 0.0 : 1.0;
  const double into_c = rests_on_c ? 0.0 : 1.0;
  const double u2 = u * u, u3 = u2 * u;
  return (u3 - 2.0 * u2 + u) * out_of_b + (-2.0 * u3 + 3.0 * u2) + (u3 - u2) * into_c;
}

bool RestsBeforeLeaving(KeyEase ease) { return ease == KeyEase::Ease || ease == KeyEase::EaseOut; }
bool RestsOnArriving(KeyEase ease) { return ease == KeyEase::Ease || ease == KeyEase::EaseIn || ease == KeyEase::Hold; }

double FieldOf(const TransformKey& k, int ch) {
  switch (ch) {
    case 0: return Clean(k.position[0]);
    case 1: return Clean(k.position[1]);
    case 2: return Clean(k.position[2]);
    case 3: return Clean(k.heading);
    case 4: return Clean(k.pitch);
    case 5: return Clean(k.roll);
  }
  return 0.0;
}

void SetFieldOf(TransformKey* k, int ch, float val) {
  const float c = std::isfinite(val) ? val : 0.0f;
  switch (ch) {
    case 0: k->position[0] = c; break;
    case 1: k->position[1] = c; break;
    case 2: k->position[2] = c; break;
    case 3: k->heading = c; break;
    case 4: k->pitch = c; break;
    case 5: k->roll = c; break;
  }
}

double FieldOfSample(const TransformSample& s, int ch) {
  switch (ch) {
    case 0: return Clean(s.position[0]);
    case 1: return Clean(s.position[1]);
    case 2: return Clean(s.position[2]);
    case 3: return Clean(s.heading);
    case 4: return Clean(s.pitch);
    case 5: return Clean(s.roll);
  }
  return 0.0;
}

TransformSample SampleOfKey(const TransformKey& k) {
  TransformSample s;
  for (int i = 0; i < 3; ++i) s.position[i] = static_cast<float>(Clean(k.position[i]));
  s.heading = static_cast<float>(Clean(k.heading));
  s.pitch = static_cast<float>(Clean(k.pitch));
  s.roll = static_cast<float>(Clean(k.roll));
  return s;
}

}  // namespace

void SettleTransformKeys(std::vector<TransformKey>* keys) {
  if (!keys) return;
  for (TransformKey& k : *keys) {
    k.frame = std::max(0, k.frame);
    for (float& p : k.position) {
      if (!std::isfinite(p)) p = 0.0f;
    }
    if (!std::isfinite(k.heading)) k.heading = 0.0f;
    if (!std::isfinite(k.pitch)) k.pitch = 0.0f;
    if (!std::isfinite(k.roll)) k.roll = 0.0f;
    k.mask &= kTransformAxisAll;
  }
  std::stable_sort(keys->begin(), keys->end(), [](const TransformKey& a, const TransformKey& b) { return a.frame < b.frame; });
  std::vector<TransformKey> kept;
  kept.reserve(keys->size());
  for (const TransformKey& k : *keys) {
    if (k.mask == 0) continue;
    if (!kept.empty() && kept.back().frame == k.frame) {
      kept.back() = k;
    } else {
      kept.push_back(k);
    }
  }
  *keys = std::move(kept);
}

void SetTransformKey(std::vector<TransformKey>* keys, const TransformKey& key) {
  if (!keys) return;
  TransformKey clean = key;
  clean.frame = std::max(0, clean.frame);
  clean.mask &= kTransformAxisAll;
  if (clean.mask == 0) return;
  for (float& p : clean.position) {
    if (!std::isfinite(p)) p = 0.0f;
  }
  if (!std::isfinite(clean.heading)) clean.heading = 0.0f;
  if (!std::isfinite(clean.pitch)) clean.pitch = 0.0f;
  if (!std::isfinite(clean.roll)) clean.roll = 0.0f;
  auto it = std::lower_bound(keys->begin(), keys->end(), clean.frame,
                             [](const TransformKey& k, int f) { return k.frame < f; });
  if (it != keys->end() && it->frame == clean.frame) {
    *it = clean;
  } else {
    keys->insert(it, clean);
  }
}

bool HasAxisKeys(const std::vector<TransformKey>& keys, int axis) {
  if (axis < 0 || axis >= 6) return false;
  const uint8_t bit = TransformAxisBit(axis);
  for (const TransformKey& k : keys) {
    if ((k.mask & bit) != 0) return true;
  }
  return false;
}

bool HasAxisKeyAt(const std::vector<TransformKey>& keys, int frame, int axis) {
  if (axis < 0 || axis >= 6) return false;
  const TransformKey* k = FindTransformKey(keys, frame);
  return k != nullptr && (k->mask & TransformAxisBit(axis)) != 0;
}

void SetTransformAxisKey(std::vector<TransformKey>* keys, int frame, int axis, float value,
                         const TransformSample& fallback) {
  if (!keys || axis < 0 || axis >= 6) return;
  frame = std::max(0, frame);
  const uint8_t bit = TransformAxisBit(axis);
  auto it = std::lower_bound(keys->begin(), keys->end(), frame,
                             [](const TransformKey& k, int f) { return k.frame < f; });
  if (it != keys->end() && it->frame == frame) {
    SetFieldOf(&*it, axis, value);
    it->mask |= bit;
  } else {
    TransformKey k;
    k.frame = frame;
    for (int i = 0; i < 3; ++i) k.position[i] = fallback.position[i];
    k.heading = fallback.heading;
    k.pitch = fallback.pitch;
    k.roll = fallback.roll;
    SetFieldOf(&k, axis, value);
    k.mask = bit;
    keys->insert(it, k);
  }
}

bool RemoveTransformAxisKey(std::vector<TransformKey>* keys, int frame, int axis) {
  if (!keys || axis < 0 || axis >= 6) return false;
  auto it = std::lower_bound(keys->begin(), keys->end(), frame,
                             [](const TransformKey& k, int f) { return k.frame < f; });
  if (it == keys->end() || it->frame != frame) return false;
  const uint8_t bit = TransformAxisBit(axis);
  if ((it->mask & bit) == 0) return false;
  it->mask = static_cast<uint8_t>(it->mask & ~bit);
  if (it->mask == 0) keys->erase(it);
  return true;
}

void ClearTransformAxisKeys(std::vector<TransformKey>* keys, int axis) {
  if (!keys || axis < 0 || axis >= 6) return;
  const uint8_t bit = TransformAxisBit(axis);
  for (TransformKey& k : *keys) k.mask = static_cast<uint8_t>(k.mask & ~bit);
  keys->erase(std::remove_if(keys->begin(), keys->end(), [](const TransformKey& k) { return k.mask == 0; }),
              keys->end());
}

int PrevTransformAxisKey(const std::vector<TransformKey>& keys, int frame, int axis) {
  if (axis < 0 || axis >= 6) return -1;
  const uint8_t bit = TransformAxisBit(axis);
  int prev = -1;
  for (const TransformKey& k : keys) {
    if (k.frame >= frame) break;
    if ((k.mask & bit) != 0) prev = k.frame;
  }
  return prev;
}

int NextTransformAxisKey(const std::vector<TransformKey>& keys, int frame, int axis) {
  if (axis < 0 || axis >= 6) return -1;
  const uint8_t bit = TransformAxisBit(axis);
  for (const TransformKey& k : keys) {
    if (k.frame > frame && (k.mask & bit) != 0) return k.frame;
  }
  return -1;
}

bool RemoveTransformKey(std::vector<TransformKey>* keys, int frame) {
  if (!keys) return false;
  auto it = std::lower_bound(keys->begin(), keys->end(), frame,
                             [](const TransformKey& k, int f) { return k.frame < f; });
  if (it == keys->end() || it->frame != frame) return false;
  keys->erase(it);
  return true;
}

bool MoveTransformKey(std::vector<TransformKey>* keys, int from, int to) {
  if (!keys || from == to || to < 0) return false;
  if (FindTransformKey(*keys, to) != nullptr) return false;
  auto it = std::lower_bound(keys->begin(), keys->end(), from,
                             [](const TransformKey& k, int f) { return k.frame < f; });
  if (it == keys->end() || it->frame != from) return false;
  TransformKey moved = *it;
  moved.frame = to;
  keys->erase(it);
  SetTransformKey(keys, moved);
  return true;
}

const TransformKey* FindTransformKey(const std::vector<TransformKey>& keys, int frame) {
  auto it = std::lower_bound(keys.begin(), keys.end(), frame,
                             [](const TransformKey& k, int f) { return k.frame < f; });
  if (it == keys.end() || it->frame != frame) return nullptr;
  return &*it;
}

int PrevTransformKey(const std::vector<TransformKey>& keys, int frame) {
  auto it = std::lower_bound(keys.begin(), keys.end(), frame,
                             [](const TransformKey& k, int f) { return k.frame < f; });
  if (it == keys.begin()) return -1;
  return (it - 1)->frame;
}

int NextTransformKey(const std::vector<TransformKey>& keys, int frame) {
  auto it = std::upper_bound(keys.begin(), keys.end(), frame,
                             [](int f, const TransformKey& k) { return f < k.frame; });
  if (it == keys.end()) return -1;
  return it->frame;
}

namespace {
double SampleChannel(const std::vector<const TransformKey*>& sub, int ch, double frame, double fallback) {
  if (sub.empty()) return fallback;
  if (!std::isfinite(frame) || frame <= sub.front()->frame) return FieldOf(*sub.front(), ch);
  if (frame >= sub.back()->frame) return FieldOf(*sub.back(), ch);
  const auto next = std::upper_bound(sub.begin(), sub.end(), frame,
                                     [](double f, const TransformKey* k) { return f < static_cast<double>(k->frame); });
  const size_t seg = static_cast<size_t>(next - sub.begin()) - 1;
  const TransformKey& b = *sub[seg];
  const TransformKey& c = *sub[seg + 1];
  if (b.ease == KeyEase::Hold) return FieldOf(b, ch);
  const double span = std::max(static_cast<double>(c.frame - b.frame), 1e-6);
  const double raw_u = std::clamp((frame - static_cast<double>(b.frame)) / span, 0.0, 1.0);
  const double u = Eased(raw_u, RestsBeforeLeaving(b.ease), RestsOnArriving(c.ease));
  Leg leg;
  leg.from_a = seg > 0 && sub[seg - 1]->ease != KeyEase::Hold;
  leg.on_to_d = seg + 2 < sub.size() && c.ease != KeyEase::Hold;
  leg.t.b = static_cast<double>(b.frame);
  leg.t.c = leg.t.b + span;
  leg.t.a = leg.from_a ? std::min(static_cast<double>(sub[seg - 1]->frame), leg.t.b - 1e-6) : leg.t.b - span;
  leg.t.d = leg.on_to_d ? std::max(static_cast<double>(sub[seg + 2]->frame), leg.t.c + 1e-6) : leg.t.c + span;
  leg.straight_out = b.ease == KeyEase::Linear;
  leg.straight_in = c.ease == KeyEase::Linear;
  Span v;
  v.b = FieldOf(b, ch);
  v.c = FieldOf(c, ch);
  v.a = leg.from_a ? FieldOf(*sub[seg - 1], ch) : v.b;
  v.d = leg.on_to_d ? FieldOf(*sub[seg + 2], ch) : v.c;
  const Ends ends = ch < 3 ? PlaceEnds(v, leg) : AngleEnds(v, leg);
  return Hermite(v, ends, u);
}
}  // namespace

bool SampleTransformTrack(const std::vector<TransformKey>& keys, double frame, TransformSample* out,
                          const TransformSample* base) {
  if (keys.empty() || !out) return false;
  bool all_full = true;
  for (const TransformKey& k : keys) {
    if (k.mask != kTransformAxisAll) {
      all_full = false;
      break;
    }
  }
  if (!all_full) {
    std::vector<const TransformKey*> sub;
    sub.reserve(keys.size());
    double vals[6] = {};
    for (int ch = 0; ch < 6; ++ch) {
      sub.clear();
      const uint8_t bit = TransformAxisBit(ch);
      for (const TransformKey& k : keys) {
        if ((k.mask & bit) != 0) sub.push_back(&k);
      }
      vals[ch] = SampleChannel(sub, ch, frame, base ? FieldOfSample(*base, ch) : 0.0);
    }
    for (int i = 0; i < 3; ++i) out->position[i] = static_cast<float>(vals[i]);
    out->heading = static_cast<float>(vals[3]);
    out->pitch = static_cast<float>(vals[4]);
    out->roll = static_cast<float>(vals[5]);
    return true;
  }
  if (!std::isfinite(frame) || frame <= keys.front().frame) {
    *out = SampleOfKey(keys.front());
    return true;
  }
  if (frame >= keys.back().frame) {
    *out = SampleOfKey(keys.back());
    return true;
  }
  const auto next = std::upper_bound(keys.begin(), keys.end(), frame,
                                     [](double f, const TransformKey& k) { return f < static_cast<double>(k.frame); });
  const size_t seg = static_cast<size_t>(next - keys.begin()) - 1;
  const TransformKey& b = keys[seg];
  const TransformKey& c = keys[seg + 1];
  if (b.ease == KeyEase::Hold) {
    *out = SampleOfKey(b);
    return true;
  }
  const double span = std::max(static_cast<double>(c.frame - b.frame), 1e-6);
  const double raw_u = std::clamp((frame - static_cast<double>(b.frame)) / span, 0.0, 1.0);
  const double u = Eased(raw_u, RestsBeforeLeaving(b.ease), RestsOnArriving(c.ease));

  Leg leg;
  leg.from_a = seg > 0 && keys[seg - 1].ease != KeyEase::Hold;
  leg.on_to_d = seg + 2 < keys.size() && c.ease != KeyEase::Hold;
  leg.t.b = static_cast<double>(b.frame);
  leg.t.c = leg.t.b + span;
  leg.t.a = leg.from_a ? std::min(static_cast<double>(keys[seg - 1].frame), leg.t.b - 1e-6) : leg.t.b - span;
  leg.t.d = leg.on_to_d ? std::max(static_cast<double>(keys[seg + 2].frame), leg.t.c + 1e-6) : leg.t.c + span;
  leg.straight_out = b.ease == KeyEase::Linear;
  leg.straight_in = c.ease == KeyEase::Linear;

  double vals[6] = {};
  for (int ch = 0; ch < 6; ++ch) {
    Span v;
    v.b = FieldOf(b, ch);
    v.c = FieldOf(c, ch);
    v.a = leg.from_a ? FieldOf(keys[seg - 1], ch) : v.b;
    v.d = leg.on_to_d ? FieldOf(keys[seg + 2], ch) : v.c;
    const Ends ends = ch < 3 ? PlaceEnds(v, leg) : AngleEnds(v, leg);
    vals[ch] = Hermite(v, ends, u);
  }
  for (int i = 0; i < 3; ++i) out->position[i] = static_cast<float>(vals[i]);
  out->heading = static_cast<float>(vals[3]);
  out->pitch = static_cast<float>(vals[4]);
  out->roll = static_cast<float>(vals[5]);
  return true;
}

void TrimTransformKeys(std::vector<TransformKey>* keys, int first, int end) {
  if (!keys || keys->empty()) return;
  const bool cut_before = keys->front().frame < first;
  const bool cut_after = keys->back().frame >= end;
  TransformSample at_first{}, at_last{};
  SampleTransformTrack(*keys, first, &at_first);
  SampleTransformTrack(*keys, end - 1, &at_last);
  KeyEase ease_first = KeyEase::Smooth;
  for (const TransformKey& k : *keys) {
    if (k.frame < first) ease_first = k.ease;
  }
  std::vector<TransformKey> kept;
  for (const TransformKey& k : *keys) {
    if (k.frame < first || k.frame >= end) continue;
    TransformKey moved = k;
    moved.frame -= first;
    kept.push_back(moved);
  }
  if (cut_before && (kept.empty() || kept.front().frame != 0)) {
    TransformKey k;
    k.frame = 0;
    for (int i = 0; i < 3; ++i) k.position[i] = at_first.position[i];
    k.heading = at_first.heading;
    k.pitch = at_first.pitch;
    k.roll = at_first.roll;
    k.ease = ease_first;
    kept.insert(kept.begin(), k);
  }
  if (cut_after && (kept.empty() || kept.back().frame != end - 1 - first)) {
    TransformKey k;
    k.frame = end - 1 - first;
    for (int i = 0; i < 3; ++i) k.position[i] = at_last.position[i];
    k.heading = at_last.heading;
    k.pitch = at_last.pitch;
    k.roll = at_last.roll;
    k.ease = KeyEase::Smooth;
    kept.push_back(k);
  }
  *keys = std::move(kept);
}

}  // namespace gta6d
