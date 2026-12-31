#pragma once

// The picture's grade: what the Look page does to the game's finished frame in a pass of the
// editor's own (plugin/overlay.cpp), in a game whose own exposure, vignette and grain the director
// does not reach. It is done to the frame
// before the editor is drawn over it and before a still or a video takes it, so the monitor, the
// stills and the videos all show the same picture.
//
// This says what the grade is, by which numbers the pass works (GradeConstants: the pixel shader's
// sixteen floats), and what the pass makes of a pixel (GradedPixel: the shader's own arithmetic, for
// the tests; the grain is left out of it, being noise). Nothing here touches the game.

#include <algorithm>
#include <cmath>

#include "core/blur_plan.h"
#include "core/cube_lut.h"

namespace gta6d {

struct Grade {
  float contrast = 0, saturation = 0, temperature = 0;   // signed changes from neutral (-1..1)
  float shadow_tint = 0;        // the darks' colour: -1 teal to 1 amber
  float highlight_tint = 0;     // the lights' colour: -1 blue to 1 cream
  float matte = 0;              // 0 none to 1: blacks lifted and whites softened, as on faded film
  float exposure = 0.0f;        // EV: +1 is twice the light, -1 half
  float brightness = 0.0f;      // -1 darker to 1 brighter in the middle tones; black and white stay
  float fade = 0.0f;            // 0 none to 1 black
  float sharpness = 1.0f;       // 1 as the game draws it; 0 soft, 3 crisp
  bool vignette = false;
  float vignette_amount = 1.0f; // 0 none, 1 the corners half as bright, 2 the corners black
  bool grain = false;
  float grain_amount = 3.0f;    // 0 none; 3 is a fine film's, 12 a rough one's
  float grain_size = 1.0f;      // pixels of a 1080-line picture a speck is across
  float grain_saturation = 0.0f;// percent: 0 grey grain to 100 the colour below
  float grain_hue = 0.0f;       // degrees
  bool grain_moving = true;     // a new grain every frame
  bool grain_soft = true;       // smoothed from speck to speck
  float halation = 0.0f;        // 0..1: red/amber halo & glow on bright taillights/flames
  float chromatic = 0.0f;       // 0..1: subtle radial edge chromatic aberration
  float fisheye = 0.0f;         // 0..1: wide-angle barrel / fisheye lens distortion
  float flare = 0.0f;           // 0..1: a lens's ghosts, ring and rays from the brightest lights (src/shaders/flare.hlsli)
  float streak = 0.0f;          // 0..1: the line of light an anamorphic lens draws through them
  bool motion_blur_on = false;  // Look page Motion Blur On/Off toggle
  float motion_blur = 0.0f;     // 0..1: motion blur intensity (0.5 = 180-degree film shutter, 1.0 = 360-degree)
  MotionBlurQuality motion_blur_quality = MotionBlurQuality::High;
  CubeLutPtr lut;               // the film's LUT (core/cube_lut.h), null for none
  float lut_strength = 1.0f;    // 0 none of it to 1
  float af_blur = 0.0f;         // 0..1: transient phone auto-focus hunt blur
  float ae_ev = 0.0f;           // transient phone auto-exposure shift in EV
};

inline constexpr float kGradeExposureMost = 3.0f;   // EV either way
// How far a speck of grain takes a middle tone, as a share of full white, for each 1 of the amount
// (seen in the game, 2026-12-15: 0.012 made an amount of 8 a blotchy mess; at 0.005 an amount of 3 is
// a fine grain and 12 a rough one).
inline constexpr float kGrainStrength = 0.005f;

// How much of a LUT shows: none without one.
inline float LutShows(const Grade& g) { return g.lut && g.lut_strength > 0.001f ? std::min(g.lut_strength, 1.0f) : 0.0f; }

// Effective motion blur intensity (0 when switched off).
inline float EffectiveMotionBlur(const Grade& g) { return g.motion_blur_on ? std::clamp(g.motion_blur, 0.0f, 1.0f) : 0.0f; }

// Whether the pass has anything to do: a grade that changes nothing costs nothing.
inline bool GradeActive(const Grade& g) {
  return std::fabs(g.contrast) > .001f || std::fabs(g.saturation) > .001f || std::fabs(g.temperature) > .001f ||
         std::fabs(g.exposure) > 0.001f || std::fabs(g.brightness) > 0.001f || g.fade > 0.0005f ||
         std::fabs(g.sharpness - 1.0f) > 0.001f || (g.vignette && g.vignette_amount > 0.001f) ||
         (g.grain && g.grain_amount > 0.001f) || g.halation > 0.001f || g.chromatic > 0.001f ||
         g.fisheye > 0.001f || g.flare > 0.001f || g.streak > 0.001f || EffectiveMotionBlur(g) > 0.001f || g.af_blur > 0.001f || std::fabs(g.ae_ev) > 0.001f ||
         std::fabs(g.shadow_tint) > 0.001f || std::fabs(g.highlight_tint) > 0.001f || g.matte > 0.001f ||
         LutShows(g) > 0;
}

// The pass's numbers:
//  0 gain (the exposure, on the frame's display-coded values: 2^(EV / 2.2), which is 2^EV of light)
//  1 gamma (the brightness: 2^-brightness; below 1 lifts the middle tones)
//  2 sharpening (sharpness - 1: how much of the difference to the four neighbours is added)
//  3 what the fade leaves (1 - fade)
//  4 the vignette's strength at the corners (0 to 1)
//  5 the grain's strength (a share of full white either way)
//  6 a speck's size in pixels of this picture
//  7 the grain's seed (the frame's number while it moves)
//  8..10 the grain's colour (1, 1, 1 grey)
//  11 soft grain (1) or crisp (0)
//  12, 13 one pixel of the picture, as shares of its width and its height
//  14 the picture's width over its height
//  15 spare
inline constexpr int kGradeFloats = 16;
inline void GradeConstants(const Grade& g, unsigned width, unsigned height, unsigned frame, float out[kGradeFloats]) {
  const float ev = std::clamp(g.exposure, -kGradeExposureMost, kGradeExposureMost);
  out[0] = std::pow(2.0f, ev / 2.2f);
  out[1] = std::pow(2.0f, -std::clamp(g.brightness, -1.0f, 1.0f));
  out[2] = std::clamp(g.sharpness, 0.0f, 3.0f) - 1.0f;
  out[3] = 1.0f - std::clamp(g.fade, 0.0f, 1.0f);
  out[4] = g.vignette ? std::clamp(g.vignette_amount * 0.5f, 0.0f, 1.0f) : 0.0f;
  out[5] = g.grain ? std::clamp(g.grain_amount, 0.0f, 12.0f) * kGrainStrength : 0.0f;
  out[6] = std::max(1.0f, std::clamp(g.grain_size, 0.5f, 8.0f) * static_cast<float>(height) / 1080.0f);
  out[7] = g.grain_moving ? static_cast<float>(frame % 1021u) : 0.0f;
  // The grain's colour: its hue at full strength, mixed with grey by the saturation, and as bright
  // as grey in the sum so that coloured grain is no stronger.
  const float saturation = std::clamp(g.grain_saturation, 0.0f, 100.0f) / 100.0f;
  const float hue = std::fmod(std::fmod(g.grain_hue, 360.0f) + 360.0f, 360.0f) / 60.0f;
  const float x = 1.0f - std::fabs(std::fmod(hue, 2.0f) - 1.0f);
  float rgb[3] = {0, 0, 0};
  switch (static_cast<int>(hue) % 6) {
    case 0: rgb[0] = 1; rgb[1] = x; break;
    case 1: rgb[0] = x; rgb[1] = 1; break;
    case 2: rgb[1] = 1; rgb[2] = x; break;
    case 3: rgb[1] = x; rgb[2] = 1; break;
    case 4: rgb[0] = x; rgb[2] = 1; break;
    default: rgb[0] = 1; rgb[2] = x; break;
  }
  const float sum = rgb[0] + rgb[1] + rgb[2];
  for (int i = 0; i < 3; ++i) out[8 + i] = (1.0f - saturation) + saturation * rgb[i] * 3.0f / sum;
  out[11] = g.grain_soft ? 1.0f : 0.0f;
  out[12] = width ? 1.0f / static_cast<float>(width) : 0.0f;
  out[13] = height ? 1.0f / static_cast<float>(height) : 0.0f;
  out[14] = height ? static_cast<float>(width) / static_cast<float>(height) : 1.0f;
  out[15] = 0.0f;
}

// Optical post-process parameters uploaded as float4 opt (after the 20 base floats):
//  0 halation (0..1)
//  1 chromatic aberration (0..1)
//  2 auto-focus hunt blur (0..1)
//  3 auto-exposure gain (2^(ae_ev / 2.2), 1.0 when idle)
inline void GradeOptics(const Grade& g, float out[4]) {
  out[0] = std::clamp(g.halation, 0.0f, 1.0f);
  out[1] = std::clamp(g.chromatic, 0.0f, 1.0f);
  out[2] = std::clamp(g.af_blur, 0.0f, 1.0f);
  out[3] = std::pow(2.0f, std::clamp(g.ae_ev, -1.5f, 1.5f) / 2.2f);
}

// The LUT's numbers for the pass: its points along a side, and how much of it shows. Both 0 without one. The table brings
// the rest (core/cube_lut.h LutPoints).
inline void GradeLut(const Grade& g, float out[2]) {
  out[1] = LutShows(g);
  out[0] = out[1] > 0 ? static_cast<float>(g.lut->size) : 0.0f;
}

// Both of the flare's amounts in one number: whole steps of 255 for the ghosts, what is behind the point for the streaks. 0: none.
inline float FlarePacked(const Grade& g) {
  return std::round(std::clamp(g.flare, 0.0f, 1.0f) * 255.0f) + std::clamp(g.streak, 0.0f, 1.0f) * 0.99f;
}

// The colours of the darks and the lights, and the faded film's black and white (float4 split): the same sums as the
// shader's. A black stays black and only its lift is grey, so a tint colours what is seen in the dark, never the void.
inline constexpr float kMatteBlack = 0.16f, kMatteWhite = 0.20f;   // at 1: black is this bright, white this much less
inline void TintColour(const Grade& g, float c[3]) {
  if (std::fabs(g.shadow_tint) <= 0.001f && std::fabs(g.highlight_tint) <= 0.001f) return;
  static constexpr float kTeal[3] = {-0.42f, 0.02f, 0.10f}, kAmber[3] = {0.22f, 0.02f, -0.34f};
  static constexpr float kBlue[3] = {-0.20f, -0.05f, 0.05f}, kCream[3] = {0.02f, -0.01f, -0.24f};
  const float luma = std::clamp(0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2], 0.0f, 1.0f);
  const float dark = (1.0f - luma) * (1.0f - luma) * std::clamp(std::fabs(g.shadow_tint), 0.0f, 1.0f);
  const float light = luma * (2.0f - luma) * std::clamp(std::fabs(g.highlight_tint), 0.0f, 1.0f);
  for (int i = 0; i < 3; ++i) {
    c[i] *= 1.0f + dark * (g.shadow_tint < 0 ? kTeal[i] : kAmber[i]) + light * (g.highlight_tint < 0 ? kBlue[i] : kCream[i]);
  }
}
inline float Matted(float value, float matte) {
  const float m = std::clamp(matte, 0.0f, 1.0f);
  return m * kMatteBlack + value * (1.0f - m * (kMatteBlack + kMatteWhite));
}

// Radial barrel / fisheye lens warp (matches src/shaders/grade.ps.hlsl): maps an
// output frame coordinate (u, v) in [0, 1]^2 to the source sample coordinate. Corners stay pinned to
// [0, 1]^2 so black borders never creep in; the center magnifies and edges bow outward.
inline void FisheyeWarp(float u, float v, float fisheye, float aspect, float* out_u, float* out_v) {
  const float f = std::clamp(fisheye, 0.0f, 1.0f);
  if (f <= 0.001f) {
    *out_u = u;
    *out_v = v;
    return;
  }
  const float a = std::max(0.1f, aspect);
  const float px = u - 0.5f, py = v - 0.5f;
  const float ax = a >= 1.0f ? px * a : px;
  const float ay = a >= 1.0f ? py : py / a;
  const float max_r2 = a >= 1.0f ? (0.25f * a * a + 0.25f) : (0.25f + 0.25f / (a * a));
  const float r2 = (ax * ax + ay * ay) / max_r2;
  const float k = f * 1.6f;
  const float scale = (1.0f + k * r2) / (1.0f + k);
  *out_u = px * scale + 0.5f;
  *out_v = py * scale + 0.5f;
}

// How dark the vignette makes a place of the picture: 0 in the middle and out to a third of the way,
// 1 at the corners; an oval that follows the picture's shape (u, v from the top left, 0 to 1).
inline float VignetteShade(float u, float v) {
  const float dx = (u - 0.5f) * 2.0f, dy = (v - 0.5f) * 2.0f;
  const float d = std::sqrt(dx * dx + dy * dy) / 1.41421356f;
  const float t = std::clamp((d - 0.35f) / (1.0f - 0.35f), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

// What the pass makes of one pixel, the grain left out: `colour` is the pixel and `around` the mean
// of its four neighbours, both as the frame has them (0 to 1); (u, v) is where it is.
inline void GradedPixel(const float k[kGradeFloats], const float colour[3], const float around[3], float u, float v,
                        float out[3]) {
  const float shade = 1.0f - k[4] * VignetteShade(u, v);
  for (int i = 0; i < 3; ++i) {
    float c = colour[i] + (colour[i] - around[i]) * k[2];
    c = std::clamp(c * k[0], 0.0f, 1.0f);
    c = std::pow(c, k[1]);
    c *= shade;
    c *= k[3];
    out[i] = std::clamp(c, 0.0f, 1.0f);
  }
}

}  // namespace gta6d
