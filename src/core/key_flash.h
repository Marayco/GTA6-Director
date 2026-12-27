#pragma once

// How a key on the timeline answers the pointer and the person: the size it is drawn at, the ring around a picked one, and
// the short flash of one just added or updated. Only numbers; the editor draws them (ui/ui_parts.h).

namespace gta6d {

// The size of a key against its whole size: at rest, under the pointer, picked. It goes from one to the other in
// kKeySizeSeconds.
inline constexpr float kKeyAtRest = 0.82f;
inline constexpr float kKeyHovered = 1.05f;
inline constexpr float kKeyPicked = 1.15f;
inline constexpr float kKeySizeSeconds = 0.1f;

// Half the side of a key at its whole size. The widths below are told against it, so they are the same share of a key of
// any size.
inline constexpr float kKeyHalf = 4.5f;
inline constexpr float kKeyRing = 1.5f;       // the white ring of a picked key
inline constexpr float kKeySeam = 2.5f;       // the dark seam around that ring: where it ends
inline constexpr float kKeyFlashReach = 7.0f; // how far the ring of a flash comes

inline constexpr float kKeyFlashSeconds = 0.9f;
inline constexpr float kKeyFlashPeak = 0.4f;      // the share of it after which the ring is gone and the key is all lit
inline constexpr float kKeyRowFlashSeconds = 1.2f;   // of its row in the list of keys

// A picked key stays at its size under the pointer.
inline float KeySize(bool hovered, bool picked) { return picked ? kKeyPicked : hovered ? kKeyHovered : kKeyAtRest; }

// From the middle of a key to its corners: at `size`, for one of `rest` at rest; and of a rim `width` wide around one.
inline float KeyRadius(float rest, float size) { return rest / kKeyAtRest * size; }
inline float KeyRimRadius(float radius, float width) { return radius * (1.0f + width / kKeyHalf); }

// The share of the way at the share `t` of the time: quick at first, settling (the curve through (0, 0) and (0.58, 1)).
inline float KeyFlashEase(float t) {
  if (!(t > 0)) return 0;
  if (t >= 1) return 1;
  float low = 0, high = 1;
  for (int i = 0; i < 24; ++i) {
    const float s = (low + high) * 0.5f;
    (s * s * (1.74f - 0.74f * s) < t ? low : high) = s;
  }
  const float s = (low + high) * 0.5f;
  return s * s * (3.0f - 2.0f * s);
}

struct KeyFlash {
  float reach = 0;   // how wide its ring is around the key, against kKeyHalf
  float ring = 0;    // how solid the ring is, 0 to 1
  float lit = 0;     // how much of the key's own colour the accent has taken, 0 to 1
  bool shown() const { return ring > 0 || lit > 0; }
};

// The flash `seconds` after the key was set. The ring spreads and fades while the key takes the accent; then the key goes
// back to its colour. Nothing before it and from kKeyFlashSeconds on.
inline KeyFlash KeyFlashAt(float seconds) {
  KeyFlash flash;
  if (!(seconds >= 0) || seconds >= kKeyFlashSeconds) return flash;
  const float t = seconds / kKeyFlashSeconds;
  if (t < kKeyFlashPeak) {
    const float gone = KeyFlashEase(t / kKeyFlashPeak);
    flash.reach = kKeyFlashReach * gone;
    flash.ring = 1.0f - gone;
    flash.lit = gone;
  } else {
    flash.lit = 1.0f - KeyFlashEase((t - kKeyFlashPeak) / (1.0f - kKeyFlashPeak));
  }
  return flash;
}

// How solid the accent lies over the key's row in the list, 0 to 1.
inline float KeyRowFlashAt(float seconds) {
  if (!(seconds >= 0) || seconds >= kKeyRowFlashSeconds) return 0;
  return 1.0f - KeyFlashEase(seconds / kKeyRowFlashSeconds);
}

}  // namespace gta6d
