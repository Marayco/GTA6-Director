#pragma once

// A light of the film's own (LightKind::Own): not one of the level's lamps, but a light the host
// draws where the film has it, for as long as the film has it on (plugin/lights.h). It is on before its first key,
// since nothing else
// would say what it is there; its keys switch it as they do a lamp of the level's (core/light_track.h).
// This says what such a light is like and where the editor puts and moves one. Nothing here touches
// the game.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string_view>
#include <vector>

#include "core/cast.h"
#include "core/film.h"
#include "core/light_track.h"

namespace gta6d {

inline constexpr float kLightReachLeast = 1.0f;    // metres
inline constexpr float kLightReachMost = 60.0f;
// A new light is this far in front of the camera: in the picture's middle, close enough to see what
// it lights and to take hold of its marker.
inline constexpr float kNewLightMetres = 3.5f;

// Whether the film has one of its own lights on at `frame`: on before its first key and from a key
// that says on, off from one that says off, and never while it is hidden.
inline bool OwnLightOn(const Item& item, int frame) {
  if (item.kind != ItemKind::Light || item.light != LightKind::Own || item.hidden) return false;
  return LightAt(item, frame) != 0;
}

// The game's own measure of a light's strength for how bright the film has it (measured 2026-12-15: 30 is a glow on
// the ground at night, some hundreds light a person at night,
// tens of thousands show in daylight, 300,000 floods it): each tenth of the way is two and a half
// times as much, as an eye takes brightness.
inline constexpr float kLightPowerLeast = 30.0f;
inline float LightPower(float bright) {
  return kLightPowerLeast * std::pow(10.0f, 4.0f * std::clamp(bright, 0.0f, 1.0f));
}
inline float LightBrightOfPower(float power) {
  if (!(power > kLightPowerLeast)) return 0.0f;
  return std::clamp(std::log10(power / kLightPowerLeast) / 4.0f, 0.0f, 1.0f);
}

// One track follows the active lens. Ordinary switch keys keep each flash editable and frame accurate.
inline void CameraLightCue(Item& light, int frame, int fps, int length, bool flash) {
  const auto put = [&](int at, bool on) {
    const auto key = std::lower_bound(light.keys.begin(), light.keys.end(), at);
    const auto index = key - light.keys.begin();
    light.switches.resize(light.keys.size(), 1);
    if (key != light.keys.end() && *key == at) {
      light.switches[static_cast<size_t>(index)] = on;
    } else {
      light.keys.insert(key, at);
      light.switches.insert(light.switches.begin() + index, on);
    }
  };
  if (!flash) {
    put(frame, LightAt(light, frame) != 1);
    return;
  }
  put(frame, true);
  const int end = frame + std::max(1, static_cast<int>(std::lround(fps * 0.12)));
  // Never overwrite a nearby cue or extend the shot when flashing on its last frame.
  const auto next = std::upper_bound(light.keys.begin(), light.keys.end(), frame);
  if (end < length && (next == light.keys.end() || *next > end)) put(end, false);
}

// The colours a light is offered in: lamps a film set has, and gels.
struct LightColour {
  const char* name;
  uint32_t rgb;
};
inline constexpr LightColour kLightColours[] = {
    {"White", 0xFFFFFF},  {"Warm", 0xFFD6A5}, {"Cool", 0xC9DEFF},   {"Red", 0xFF3B30},
    {"Orange", 0xFF8A1E}, {"Green", 0x3CD35A}, {"Blue", 0x2F6BFF}, {"Pink", 0xFF3FA4},
};
inline constexpr int kLightColourCount = static_cast<int>(sizeof(kLightColours) / sizeof(kLightColours[0]));

// "#FFD6A5" or "FFD6A5", or a colour's name ("warm"), as a file or a command has it. False, and
// `*rgb` as it was, for anything else.
inline bool LightColourFromText(std::string_view text, uint32_t* rgb) {
  for (const LightColour& colour : kLightColours) {
    std::string_view name = colour.name;
    if (name.size() != text.size()) continue;
    bool same = true;
    for (size_t i = 0; i < name.size() && same; ++i) {
      const char a = name[i] >= 'A' && name[i] <= 'Z' ? static_cast<char>(name[i] + 32) : name[i];
      const char b = text[i] >= 'A' && text[i] <= 'Z' ? static_cast<char>(text[i] + 32) : text[i];
      same = a == b;
    }
    if (same) {
      if (rgb) *rgb = colour.rgb;
      return true;
    }
  }
  if (!text.empty() && text[0] == '#') text.remove_prefix(1);
  if (text.size() != 6) return false;
  uint32_t value = 0;
  for (const char c : text) {
    uint32_t digit = 0;
    if (c >= '0' && c <= '9') {
      digit = static_cast<uint32_t>(c - '0');
    } else if (c >= 'a' && c <= 'f') {
      digit = static_cast<uint32_t>(c - 'a' + 10);
    } else if (c >= 'A' && c <= 'F') {
      digit = static_cast<uint32_t>(c - 'A' + 10);
    } else {
      return false;
    }
    value = value * 16 + digit;
  }
  if (rgb) *rgb = value;
  return true;
}

// What of a light can change over the film: each has keys of its own on the light (the diamonds before
// the Light page's rows).
enum class LightValue : uint8_t { Bright, Reach, Colour };
inline constexpr int kLightValueCount = 3;

inline const char* LightValueName(LightValue value) {
  return value == LightValue::Bright ? "bright" : value == LightValue::Reach ? "reach" : "colour";
}
inline const char* LightValueTitle(LightValue value) {
  return value == LightValue::Bright ? "Brightness" : value == LightValue::Reach ? "Reach" : "Colour";
}
inline bool LightValueFromName(std::string_view name, LightValue* out) {
  for (int i = 0; i < kLightValueCount; ++i) {
    if (name != LightValueName(static_cast<LightValue>(i))) continue;
    if (out) *out = static_cast<LightValue>(i);
    return true;
  }
  return false;
}
inline std::vector<LookKey>& LightKeysOf(Item& item, LightValue value) {
  return value == LightValue::Bright ? item.light_bright_keys : value == LightValue::Reach ? item.light_reach_keys : item.light_colour_keys;
}
inline const std::vector<LookKey>& LightKeysOf(const Item& item, LightValue value) {
  return LightKeysOf(const_cast<Item&>(item), value);
}
// A key's value kept to what the light can be.
inline float ClampLightValue(LightValue value, float number) {
  if (!std::isfinite(number)) number = 0.0f;
  if (value == LightValue::Bright) return std::clamp(number, 0.0f, 1.0f);
  if (value == LightValue::Reach) return std::clamp(number, kLightReachLeast, kLightReachMost);
  return std::round(std::clamp(number, 0.0f, 16777215.0f));
}

// A colour `t` of the way from one to another, each of red, green and blue on its own.
inline uint32_t MixColours(uint32_t from, uint32_t to, float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  uint32_t mixed = 0;
  for (int shift = 16; shift >= 0; shift -= 8) {
    const float a = static_cast<float>((from >> shift) & 0xFF);
    const float b = static_cast<float>((to >> shift) & 0xFF);
    mixed |= static_cast<uint32_t>(std::lround(a + (b - a) * t)) << shift;
  }
  return mixed;
}

// A light as the film has it at `frame`: what its keys make of it there, or what it is without keys.
inline float LightBrightAt(const Item& item, double frame) {
  float keyed = 0;
  return SampleLookCurve(item.light_bright_keys, frame, &keyed) ? std::clamp(keyed, 0.0f, 1.0f) : std::clamp(item.light_bright, 0.0f, 1.0f);
}
inline float LightReachAt(const Item& item, double frame) {
  float keyed = 0;
  return std::clamp(SampleLookCurve(item.light_reach_keys, frame, &keyed) ? keyed : item.light_reach, kLightReachLeast, kLightReachMost);
}
// The colour goes evenly from a key to the next (a key that holds keeps its own until the next).
inline uint32_t LightColourAt(const Item& item, double frame) {
  const std::vector<LookKey>& keys = item.light_colour_keys;
  const auto colour = [](const LookKey& key) { return static_cast<uint32_t>(ClampLightValue(LightValue::Colour, key.value)); };
  if (keys.empty()) return item.light_colour & 0xFFFFFFu;
  if (frame <= keys.front().frame) return colour(keys.front());
  for (size_t i = 0; i + 1 < keys.size(); ++i) {
    if (frame >= keys[i + 1].frame) continue;
    if (keys[i].ease == KeyEase::Hold) return colour(keys[i]);
    const double span = std::max(1, keys[i + 1].frame - keys[i].frame);
    return MixColours(colour(keys[i]), colour(keys[i + 1]), static_cast<float>((frame - keys[i].frame) / span));
  }
  return colour(keys.back());
}

// Where a new light goes: kNewLightMetres along the middle of what the camera sees.
inline void NewLightPlace(const CameraView& view, float out[3]) {
  float origin[3], forward[3];
  RayThrough(view, 1.0f, 0.5f, 0.5f, origin, forward);
  for (int i = 0; i < 3; ++i) out[i] = origin[i] + forward[i] * kNewLightMetres;
}

// A light dragged in the picture stays as far in front of the camera as it was: the point shown at
// (u, v) of the plane through `from` that faces the camera. Flown round to the side, the same drag
// moves it nearer and farther. False when `from` is not in front of the camera.
inline bool DragLight(const CameraView& view, float aspect, float u, float v, const float from[3], float out[3]) {
  float origin[3], forward[3], ray[3];
  RayThrough(view, aspect, 0.5f, 0.5f, origin, forward);
  RayThrough(view, aspect, u, v, origin, ray);
  float depth = 0, along = 0;
  for (int i = 0; i < 3; ++i) {
    depth += (from[i] - origin[i]) * forward[i];
    along += ray[i] * forward[i];
  }
  if (depth < 0.2f || along < 1e-4f) return false;
  for (int i = 0; i < 3; ++i) out[i] = origin[i] + ray[i] * (depth / along);
  return true;
}

}  // namespace gta6d
