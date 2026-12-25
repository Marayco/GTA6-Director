#pragma once

// The kinds of overlay a film can lay over its picture: film burns, light leaks, dust, tape, glitches,
// waves, ink, paper and a scope. Each is drawn by the shader (src/shaders/overlays.hlsli), so nothing is
// read from a file. This says what each kind is called, which values of its own it has and between which
// ends, which colours, and the ready-made looks. No game, no interface.

#include <cstdint>

namespace gta6d {

// In the shader's order: a kind's number is a layer's first float. New kinds go at the end.
enum class OverlayKind : uint8_t { FilmBurn, LightLeak, Dust, Tape, Glitch, Waves, Ink, Paper, Scope };
inline constexpr int kOverlayKinds = 9;

// How a layer is laid over the picture, in the shader's order.
enum class OverlayBlend : uint8_t { Add, Screen, Multiply, Cover };
inline constexpr int kOverlayBlends = 4;

inline constexpr int kOverlayValues = 8;
inline constexpr float kOverlaySpeedLow = 0.0f;   // 0 holds it still
inline constexpr float kOverlaySpeedHigh = 4.0f;

// One value of a kind's own. A value with low 0, high 1 and no decimals is a switch.
struct OverlayValue {
  const char* id;
  const char* label;
  const char* tip;
  float low, high, start;
  int decimals;
  const char* unit;   // "" for none
};

struct OverlayKindInfo {
  OverlayKind kind;
  const char* id;      // as it is saved
  const char* label;
  const char* tip;
  OverlayBlend blend;  // its normal way
  float seconds;       // its usual length; 0: to the end of the film
  const char* colour_label[2];   // null: not used
  float colour[2][3];  // as shown on the screen, 0..1
  int values;          // how many of value[] are used
  OverlayValue value[kOverlayValues];
};

const OverlayKindInfo& OverlayInfo(OverlayKind kind);
// The kind of a saved id; false when no kind has it.
bool OverlayKindFromId(const char* id, OverlayKind& kind);

const char* OverlayBlendId(OverlayBlend blend);
const char* OverlayBlendLabel(OverlayBlend blend);
bool OverlayBlendFromId(const char* id, OverlayBlend& blend);

// What an overlay looks like, apart from where it is in the film, how much of it shows and its variation.
struct OverlayLook {
  OverlayKind kind;
  OverlayBlend blend;
  float value[kOverlayValues];
  float colour[2][3];
  float speed;
};

// A new overlay of a kind: every value where it starts.
OverlayLook StartOverlayLook(OverlayKind kind);
// Every value between its ends, whole where it has no decimals; what is no number starts over. The only
// place this is done.
void ClampOverlayLook(OverlayLook& look);

struct ReadyOverlay {
  const char* id;
  const char* label;
  OverlayLook look;
  float seconds;   // its length; 0: to the end of the film
};

struct ReadyOverlayList {
  const ReadyOverlay* first;
  int count;
  const ReadyOverlay* begin() const { return first; }
  const ReadyOverlay* end() const { return first + count; }
};

// The ready-made looks of a kind; the first is the one a new overlay starts with.
ReadyOverlayList ReadyOverlays(OverlayKind kind);

}  // namespace gta6d
