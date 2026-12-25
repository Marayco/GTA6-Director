#pragma once

// A key's own handles: how steeply its value goes into the key and out of it, and how far that reaches. A key without them
// is come to and left as its ease says (core/key_ease.h). With them the stretch between two keys is the curve a graph
// editor draws: from the one key along its handle, into the next along that one's.

#include <cstdint>

namespace gta6d {

// The values of a camera's view, in the order their handles are kept in: where it stands (Y is up), where it looks, its lens.
enum class ViewValue : uint8_t { X, Y, Z, Yaw, Pitch, Roll, Fov };
inline constexpr int kViewValueCount = 7;

struct KeyBend {
  float in_slope = 0;    // how much the value changes in a frame, coming into the key
  float in_reach = 0;    // how much of the way back to the key before the handle reaches, 0 to 1; 0: no handle here
  float out_slope = 0;   // and leaving it, towards the key after
  float out_reach = 0;

  bool bent() const { return in_reach > 0 || out_reach > 0; }
  bool operator==(const KeyBend& other) const {
    return in_slope == other.in_slope && in_reach == other.in_reach && out_slope == other.out_slope && out_reach == other.out_reach;
  }
  bool operator!=(const KeyBend& other) const { return !(*this == other); }
};

// The reach of a handle nobody has drawn: with it on both sides the stretch is the plain cubic through the two keys.
inline constexpr float kPlainReach = 1.0f / 3.0f;
inline constexpr float kLeastReach = 0.01f;

// Within what the curve can be: numbers that are numbers, reaches of 0 or from kLeastReach to 1.
KeyBend CleanBend(KeyBend bend);

// A stretch from one key to the next, both ends' handles known.
struct BendSpan {
  double from = 0, to = 0;   // the two keys' values
  double length = 1;         // the time between them, in what the slopes are told in
  double out_slope = 0, out_reach = kPlainReach;
  double in_slope = 0, in_reach = kPlainReach;
};
// Its value `at` along, 0 to `length`. Time never runs backwards along it, whatever the handles.
double BendAt(const BendSpan& span, double at);
// The same stretch as two, met at `at`: laid end to end they are the curve they were cut from.
void CutBend(const BendSpan& span, double at, BendSpan* before, BendSpan* after);

}  // namespace gta6d
