#include "core/camera_path.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace gta6d {
namespace {

constexpr float kShortestSegment = 0.1f;   // seconds
constexpr float kTurn = 6.28318530718f;
constexpr float kSteepest = 1.553f;       // radians: 89 degrees, as far as the fly camera looks up
constexpr float kSameTime = 0.0005f;       // seconds: two keys this close are one key

// One value of the four keys around a segment, with the times of all four.
struct Span {
  float a, b, c, d;
};

// The segment from b to c: the times of the four keys around it, and whether b is left, and c
// come to, in a straight line (a linear key) rather than along the curve.
struct Leg {
  Span t;
  bool straight_out = false;
  bool straight_in = false;
  bool from_a = false;   // a and d are keys of the flight, not the ends standing in for them
  bool on_to_d = false;
};

// What a value changes by over the segment, going on as it leaves b and as it comes to c.
struct Ends {
  float out_of_b, into_c;
};

// The curve from b to c, `u` of the way along it.
float Between(const Span& v, const Ends& ends, float u) {
  const float u2 = u * u, u3 = u2 * u;
  return (2.0f * u3 - 3.0f * u2 + 1.0f) * v.b + (u3 - 2.0f * u2 + u) * ends.out_of_b + (-2.0f * u3 + 3.0f * u2) * v.c +
         (u3 - u2) * ends.into_c;
}

// It leaves b and arrives at c with the speed the neighbours give (from a to c, and from b to d, each over the time between
// them), or straight for the other key where the leg says so. With evenly spaced keys and no straight ends this is the
// Catmull-Rom curve.
Ends PlaceEnds(const Span& v, const Leg& leg) {
  const Span& t = leg.t;
  const float span = t.c - t.b;
  return {leg.straight_out ? v.c - v.b : (v.c - v.a) / (t.c - t.a) * span,
          leg.straight_in ? v.c - v.b : (v.d - v.b) / (t.d - t.b) * span};
}

// The change over the segment that a value's speed at a key makes, held so that the curve never swings past the key:
// none where the value turns back there, and at most three times what it changes by to either side (the bound for a
// cubic that only rises or only falls). `before` and `after`: that change over the segment's time, to each side.
float Within(float speed, float before, float after) {
  if (before * after <= 0) return 0;
  const float most = 3.0f * std::min(std::fabs(before), std::fabs(after));
  return std::max(-most, std::min(most, speed));
}

// The same for where the camera looks and how far it is zoomed in. Along a line through space a swing past a key makes a
// round bend; an aim that does it looks over what was framed: tilted up from the ground to a row of cars in two seconds,
// it went on up to 13 degrees between two keys at 7 and 5, and the cars were out of the picture.
Ends AimEnds(const Span& v, const Leg& leg) {
  const Span& t = leg.t;
  const float span = t.c - t.b, there = v.c - v.b;
  Ends ends = PlaceEnds(v, leg);
  if (leg.from_a && !leg.straight_out) ends.out_of_b = Within(ends.out_of_b, (v.b - v.a) / (t.b - t.a) * span, there);
  if (leg.on_to_d && !leg.straight_in) ends.into_c = Within(ends.into_c, there, (v.d - v.c) / (t.d - t.c) * span);
  return ends;
}

// How far along a segment the camera is, `u` of the way through its time. Between keys it
// passes at speed that is u itself. A key it rests on has it slow to nothing there: the same
// line through space, flown late out of that key or early into it, and at the other key the
// speed is what it would have been, so nothing jumps there. It never runs backwards.
float Eased(float u, bool rests_on_b, bool rests_on_c) {
  const float out_of_b = rests_on_b ? 0.0f : 1.0f;
  const float into_c = rests_on_c ? 0.0f : 1.0f;
  const float u2 = u * u, u3 = u2 * u;
  return (u3 - 2.0f * u2 + u) * out_of_b + (-2.0f * u3 + 3.0f * u2) + (u3 - u2) * into_c;
}

bool RestsBeforeLeaving(KeyEase ease) { return ease == KeyEase::Ease || ease == KeyEase::EaseOut; }
bool RestsOnArriving(KeyEase ease) {
  return ease == KeyEase::Ease || ease == KeyEase::EaseIn || ease == KeyEase::Hold;
}

// `angle` moved by whole turns to within half a turn of `near`.
float Beside(float angle, float near) { return near + std::remainder(angle - near, kTurn); }

float ValueOf(const PathKey& key, ViewValue value) {
  switch (value) {
    case ViewValue::X: return key.pose.position[0];
    case ViewValue::Y: return key.pose.position[1];
    case ViewValue::Z: return key.pose.position[2];
    case ViewValue::Yaw: return key.pose.yaw;
    case ViewValue::Pitch: return key.pose.pitch;
    case ViewValue::Roll: return key.pose.roll;
    case ViewValue::Fov: return key.fov;
  }
  return 0;
}

// The leg from the key at `segment` to the next. The four keys around it: where a flight begins or ends, the end key stands
// in for its missing neighbour, a segment's length away, which eases the flight in and out: at the ends of the path, at a
// held key (the flight ends there) and at the key after one (the view was cut to, so a new flight begins).
Leg LegAt(const std::vector<PathKey>& keys, size_t segment) {
  const PathKey& b = keys[segment];
  const PathKey& c = keys[segment + 1];
  const float span = std::max(c.time - b.time, 1e-6f);
  Leg leg;
  leg.from_a = segment > 0 && keys[segment - 1].ease != KeyEase::Hold;
  leg.on_to_d = segment + 2 < keys.size() && c.ease != KeyEase::Hold;
  leg.t.b = b.time;
  leg.t.c = b.time + span;
  leg.t.a = leg.from_a ? std::min(keys[segment - 1].time, leg.t.b - 1e-6f) : leg.t.b - span;
  leg.t.d = leg.on_to_d ? std::max(keys[segment + 2].time, leg.t.c + 1e-6f) : leg.t.c + span;
  leg.straight_out = b.ease == KeyEase::Linear;
  leg.straight_in = c.ease == KeyEase::Linear;
  return leg;
}

// One value at the four keys around a segment. A turn is the short one: its neighbours are unwound around the segment's start.
Span ValuesAt(const std::vector<PathKey>& keys, size_t segment, const Leg& leg, ViewValue value) {
  Span v;
  v.b = ValueOf(keys[segment], value);
  v.c = ValueOf(keys[segment + 1], value);
  v.a = leg.from_a ? ValueOf(keys[segment - 1], value) : v.b;
  v.d = leg.on_to_d ? ValueOf(keys[segment + 2], value) : v.c;
  if (value == ViewValue::Yaw || value == ViewValue::Roll) {
    v.a = Beside(v.a, v.b);
    v.c = Beside(v.c, v.b);
    v.d = Beside(v.d, v.c);
  }
  return v;
}

Ends EndsOf(const Span& v, const Leg& leg, ViewValue value) { return value <= ViewValue::Z ? PlaceEnds(v, leg) : AimEnds(v, leg); }

}  // namespace

void CameraPath::Add(const FlyPose& pose, float fov) {
  PathKey key;
  key.time = keys_.empty() ? 0.0f : keys_.back().time + segment_seconds_;
  key.pose = pose;
  key.fov = fov;
  keys_.push_back(key);
}

void CameraPath::Set(float time, const FlyPose& pose, float fov, KeyEase ease) {
  if (!std::isfinite(time)) return;
  PathKey key;
  key.time = time;
  key.pose = pose;
  key.fov = fov;
  key.ease = ease;
  auto at = std::lower_bound(keys_.begin(), keys_.end(), time - kSameTime,
                             [](const PathKey& other, float value) { return other.time < value; });
  if (at != keys_.end() && std::fabs(at->time - time) <= kSameTime) {
    *at = key;
  } else {
    keys_.insert(at, key);
  }
}

void CameraPath::Bend(float time, ViewValue value, const KeyBend& bend) {
  for (PathKey& key : keys_) {
    if (std::fabs(key.time - time) <= kSameTime) key.bends[static_cast<size_t>(value)] = CleanBend(bend);
  }
}

bool CameraPath::BentAfter(size_t index, ViewValue value) const {
  if (index + 1 >= keys_.size() || keys_[index].ease == KeyEase::Hold) return false;
  const size_t i = static_cast<size_t>(value);
  return keys_[index].bends[i].out_reach > 0 || keys_[index + 1].bends[i].in_reach > 0;
}

BendSpan CameraPath::SpanAt(size_t index, ViewValue value) const {
  BendSpan span;
  if (index + 1 >= keys_.size()) return span;
  const PathKey& b = keys_[index];
  const PathKey& c = keys_[index + 1];
  const Leg leg = LegAt(keys_, index);
  const Span v = ValuesAt(keys_, index, leg, value);
  const Ends ends = EndsOf(v, leg, value);
  const KeyBend& out = b.bends[static_cast<size_t>(value)];
  const KeyBend& in = c.bends[static_cast<size_t>(value)];
  span.from = v.b;
  span.to = v.c;
  span.length = leg.t.c - leg.t.b;
  span.out_slope = out.out_reach > 0 ? out.out_slope : RestsBeforeLeaving(b.ease) ? 0.0 : ends.out_of_b / span.length;
  span.in_slope = in.in_reach > 0 ? in.in_slope : RestsOnArriving(c.ease) ? 0.0 : ends.into_c / span.length;
  if (out.out_reach > 0) span.out_reach = out.out_reach;
  if (in.in_reach > 0) span.in_reach = in.in_reach;
  return span;
}

KeyBend CameraPath::HandlesAt(size_t index, ViewValue value) const {
  KeyBend out;
  if (index >= keys_.size()) return out;
  if (index > 0 && keys_[index - 1].ease != KeyEase::Hold) {
    const BendSpan span = SpanAt(index - 1, value);
    out.in_slope = static_cast<float>(span.in_slope);
    out.in_reach = static_cast<float>(span.in_reach);
  }
  if (index + 1 < keys_.size() && keys_[index].ease != KeyEase::Hold) {
    const BendSpan span = SpanAt(index, value);
    out.out_slope = static_cast<float>(span.out_slope);
    out.out_reach = static_cast<float>(span.out_reach);
  }
  return out;
}

bool CameraPath::RemoveLast() {
  if (keys_.empty()) return false;
  keys_.pop_back();
  return true;
}

void CameraPath::Clear() { keys_.clear(); }

float CameraPath::duration() const { return keys_.empty() ? 0.0f : keys_.back().time - keys_.front().time; }
float CameraPath::start() const { return keys_.empty() ? 0.0f : keys_.front().time; }
// What a key says of the lens, brought to what the game shows: a key of an older film can be wider.
static float LensOf(float fov) { return std::max(kLongestLens, std::min(kWidestLens, fov)); }

float CameraPath::end() const { return keys_.empty() ? 0.0f : keys_.back().time; }

void CameraPath::SetSegmentSeconds(float seconds) {
  if (!std::isfinite(seconds)) return;
  segment_seconds_ = std::max(kShortestSegment, seconds);
  for (size_t i = 0; i < keys_.size(); ++i) keys_[i].time = segment_seconds_ * static_cast<float>(i);
}

bool CameraPath::Sample(float time, FlyPose* pose, float* fov) const {
  if (keys_.empty()) return false;
  const int last = static_cast<int>(keys_.size()) - 1;
  if (last == 0 || !(time > keys_.front().time)) {
    *pose = keys_.front().pose;
    *fov = LensOf(keys_.front().fov);
    return true;
  }
  if (time >= keys_.back().time) {
    *pose = keys_.back().pose;
    *fov = LensOf(keys_.back().fov);
    return true;
  }
  // The segment `time` is in: from the last key at or before it to the next.
  const auto next = std::upper_bound(keys_.begin(), keys_.end(), time,
                                     [](float value, const PathKey& key) { return value < key.time; });
  const int segment = std::max(0, std::min(last - 1, static_cast<int>(next - keys_.begin()) - 1));

  const PathKey& b = keys_[segment];
  const PathKey& c = keys_[segment + 1];
  // A held key keeps its view until the next key's time, and then the view is that key's: a cut.
  if (b.ease == KeyEase::Hold) {
    *pose = b.pose;
    *fov = LensOf(b.fov);
    return true;
  }

  const Leg leg = LegAt(keys_, static_cast<size_t>(segment));
  const float through = std::max(0.0f, std::min(1.0f, (time - b.time) / (leg.t.c - leg.t.b)));
  const float u = Eased(through, RestsBeforeLeaving(b.ease), RestsOnArriving(c.ease));
  const auto at = [&](ViewValue value) {
    if (BentAfter(static_cast<size_t>(segment), value)) {
      const BendSpan span = SpanAt(static_cast<size_t>(segment), value);
      return static_cast<float>(BendAt(span, through * span.length));
    }
    const Span v = ValuesAt(keys_, static_cast<size_t>(segment), leg, value);
    return Between(v, EndsOf(v, leg, value), u);
  };
  FlyPose out;
  out.position[0] = at(ViewValue::X);
  out.position[1] = at(ViewValue::Y);
  out.position[2] = at(ViewValue::Z);
  out.yaw = at(ViewValue::Yaw);
  out.roll = at(ViewValue::Roll);
  // Between keys as they are it stays between them; a handle can take it over the top, where the view would turn over.
  out.pitch = at(ViewValue::Pitch);
  if (BentAfter(static_cast<size_t>(segment), ViewValue::Pitch)) out.pitch = std::max(-kSteepest, std::min(kSteepest, out.pitch));
  *pose = out;
  *fov = LensOf(at(ViewValue::Fov));
  return true;
}

PathChange ChangeOf(const CameraPath& before, const CameraPath& now) {
  PathChange change;
  if (before.size() != now.size()) {
    change.flight = change.lens = change.roll = true;
    return change;
  }
  for (size_t i = 0; i < now.size(); ++i) {
    const PathKey& a = before.keys()[i];
    const PathKey& b = now.keys()[i];
    if (a.time != b.time || a.ease != b.ease || a.pose.yaw != b.pose.yaw || a.pose.pitch != b.pose.pitch ||
        !std::equal(std::begin(a.pose.position), std::end(a.pose.position), std::begin(b.pose.position)) ||
        !std::equal(std::begin(a.bends), std::end(a.bends), std::begin(b.bends))) {
      change.flight = true;
    }
    if (a.fov != b.fov) change.lens = true;
    if (a.pose.roll != b.pose.roll) change.roll = true;
  }
  return change;
}

}  // namespace gta6d
