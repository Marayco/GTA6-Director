// The grade of a pixel: core/grade.h GradedPixel, the depth of field, the lens's faults, the grain and the phone's
// viewfinder. k0 to k3 are GradeConstants' sixteen floats.
#include "depth_of_field.hlsli"
#include "flare.hlsli"
#include "lut.hlsli"
#include "phone_ui.hlsli"

Texture2D t1 : register(t1);
Texture2D t2 : register(t2);
float3 picture(float2 uv, uint pick) {
  float3 c;
  [branch] if (pick == 1) c = t1.SampleLevel(s0,uv,0).rgb;
  else if (pick == 2) c = t2.SampleLevel(s0,uv,0).rgb;
  else c = t0.SampleLevel(s0,uv,0).rgb;
  return c;
}
// From "Hash without Sine" by Dave Hoskins (MIT, see THIRD_PARTY_NOTICES.md).
float speck(float2 p, float seed) {
  float3 p3 = frac(float3(p.xyx) * 0.1031 + seed * 0.0137);
  p3 += dot(p3, p3.yzx + 33.33);
  return frac((p3.x + p3.y) * p3.z);
}
float smooth(float2 cell, float seed) {
  float2 i = floor(cell);
  float2 f = frac(cell);
  f = f * f * (3.0 - 2.0 * f);
  return lerp(lerp(speck(i, seed), speck(i + float2(1, 0), seed), f.x),
              lerp(speck(i + float2(0, 1), seed), speck(i + float2(1, 1), seed), f.x), f.y);
}
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0, nointerpolation uint pick : TEXCOORD1,
            nointerpolation float3 lightAt[FLARE_LIGHTS] : LIGHT, nointerpolation float3 lightTint[FLARE_LIGHTS] : TINT) : SV_Target {
  // The editor and the game's camera keep their normal coordinates. Fit
  // the same centred crop as ShrinkRgb, with a pixel for its filter taps.
  float2 frameUV = uv;
  float2 cropScale = float2(1.0, 1.0);
  if (portrait > 0) {
    float ratio = k3.z * (16.0 / 9.0);
    cropScale = max(float2(ratio, 1 / ratio), 1.0);
    frameUV = (uv - 0.5) * cropScale + 0.5;
    if (any(abs(frameUV - 0.5) > 0.5 + k3.xy * cropScale)) return float4(0,0,0,1);
  }
  float2 sampleUV = uv;
  if (fisheye > 0.001) {
    float aspect = portrait > 0 ? (9.0 / 16.0) : max(0.1, k3.z);
    float2 p = frameUV - 0.5;
    float2 a = aspect >= 1.0 ? float2(p.x * aspect, p.y) : float2(p.x, p.y / aspect);
    float maxR2 = aspect >= 1.0 ? (0.25 * aspect * aspect + 0.25) : (0.25 + 0.25 / (aspect * aspect));
    float r2 = dot(a, a) / maxR2;
    float k = fisheye * 1.6;
    float2 warped = p * ((1.0 + k * r2) / (1.0 + k));
    sampleUV = warped / cropScale + 0.5;
  }
  float3 c;
  if (opt.y > 0.001) {
    float2 rad = frameUV - 0.5;
    float r2 = dot(rad, rad);
    float2 shift = rad * (r2 * opt.y * 0.009);
    c = float3(picture(sampleUV + shift, pick).r, picture(sampleUV, pick).g, picture(sampleUV - shift, pick).b);
  } else {
    c = picture(sampleUV, pick);
  }
  // The looks for a pixel; below 0 the blur is there already, in layers.
  [branch] if (lens.w < 0) c = joinedBlur(sampleUV,c);
  else if (lens.w > 0) c = depthBlur(sampleUV,c);
  if (opt.z > 0.001) {
    float2 blurRad = k3.xy * (opt.z * 3.8);
    float3 b = c * 0.20;
    b += picture(sampleUV + float2( blurRad.x, 0), pick) * 0.10;
    b += picture(sampleUV + float2(-blurRad.x, 0), pick) * 0.10;
    b += picture(sampleUV + float2(0,  blurRad.y), pick) * 0.10;
    b += picture(sampleUV + float2(0, -blurRad.y), pick) * 0.10;
    b += picture(sampleUV + float2( blurRad.x,  blurRad.y) * 0.7071, pick) * 0.10;
    b += picture(sampleUV + float2(-blurRad.x,  blurRad.y) * 0.7071, pick) * 0.10;
    b += picture(sampleUV + float2( blurRad.x, -blurRad.y) * 0.7071, pick) * 0.10;
    b += picture(sampleUV + float2(-blurRad.x, -blurRad.y) * 0.7071, pick) * 0.10;
    c = b;
  }
  if (k0.z != 0) {
    float3 around = (picture(sampleUV + float2(k3.x, 0), pick) + picture(sampleUV - float2(k3.x, 0), pick) +
                     picture(sampleUV + float2(0, k3.y), pick) + picture(sampleUV - float2(0, k3.y), pick)) * 0.25;
    c += (c - around) * k0.z;
  }
  [branch] if (iris.w > 0) {
    // The focus view: sharp keeps its colour, warm is in front of it and cool behind. Full from a disc of about one
    // pixel on: at f/2.8 and 5 m the farthest there is comes to no more than that.
    float off = disk(sampleUV);
    float grey = dot(c, float3(.2126,.7152,.0722)) * .8 + .04;
    float3 tint = off < 0 ? float3(1.25,.92,.62) : float3(.66,.92,1.28);
    c = lerp(c, grey*tint, smoothstep(.3,1.2,abs(off)) * .85);
  }
  if (opt.x > 0.001) {
    float2 unit = float2(1.0 / (1080.0 * max(0.1, k3.z)), 1.0 / 1080.0);
    float3 inner = 0, outer = 0;
    static const float2 dirs[8] = {
      float2(1, 0), float2(0.7071, 0.7071), float2(0, 1), float2(-0.7071, 0.7071),
      float2(-1, 0), float2(-0.7071, -0.7071), float2(0, -1), float2(0.7071, -0.7071)
    };
    [unroll] for (int i = 0; i < 8; ++i) {
      float3 s1 = picture(sampleUV + dirs[i] * unit * 7.0, pick);
      float m1 = max(s1.r, max(s1.g, s1.b));
      float w1 = smoothstep(0.56, 1.0, m1);
      float warm1 = saturate((s1.r - s1.b) * 1.4);
      inner += s1 * (w1 * (0.65 + 0.85 * warm1));

      float2 d2 = float2(dirs[i].x * 0.9239 - dirs[i].y * 0.3827, dirs[i].x * 0.3827 + dirs[i].y * 0.9239);
      float3 s2 = picture(sampleUV + d2 * unit * 20.0, pick);
      float m2 = max(s2.r, max(s2.g, s2.b));
      float w2 = smoothstep(0.52, 1.0, m2);
      float warm2 = saturate((s2.r - s2.b) * 1.6);
      outer += s2 * (w2 * (0.40 + 1.10 * warm2));
    }
    inner *= 0.125;
    outer *= 0.125;
    float3 halo = inner * float3(1.0, 0.86, 0.78) * 0.55 + outer * float3(1.0, 0.36, 0.14) * 0.68;
    c = c + halo * opt.x * (1.0 - c * 0.45);
  }
  [branch] if (split.w > 0) {
    FlareLight lights[FLARE_LIGHTS];
    [unroll] for (int l = 0; l < FLARE_LIGHTS; ++l) {
      lights[l].at = lightAt[l];
      lights[l].tint = lightTint[l];
    }
    // core/grade.h FlarePacked. Light on light: what is white already stays white. The speck keeps the soft slopes from banding.
    float3 flare = lensFlare(sampleUV, k3.z, floor(split.w) / 255, frac(split.w) / .99, lights);
    if (any(flare > 0)) flare += (speck(pos.xy, 7) - .5) / 255;
    c = 1 - (1 - saturate(c)) * (1 - saturate(flare));
  }
  c = saturate(c * (k0.x * opt.w));
  c = pow(max(c, 0.000001), k0.y);
  c *= float3(1.0 + temperature * 0.18, 1.0, 1.0 - temperature * 0.18);
  float grey = dot(c, float3(0.2126, 0.7152, 0.0722));
  c = lerp(grey.xxx, c, 1.0 + saturation);
  c = saturate((c - 0.5) * (1.0 + contrast) + 0.5);
  if (any(split.xy != 0)) {   // core/grade.h TintColour
    float light = saturate(dot(c, float3(0.2126, 0.7152, 0.0722)));
    float3 tint = (1.0 - light) * (1.0 - light) * abs(split.x) * (split.x < 0 ? float3(-0.42, 0.02, 0.10) : float3(0.22, 0.02, -0.34));
    tint += light * (2.0 - light) * abs(split.y) * (split.y < 0 ? float3(-0.20, -0.05, 0.05) : float3(0.02, -0.01, -0.24));
    c = saturate(c * (1.0 + tint));
  }
  [branch] if (lutStrength > 0) c = lutColour(c);   // core/cube_lut.cpp ApplyLut
  float2 d = (frameUV - 0.5) * 2.0;
  float t = saturate((length(d) / 1.41421356 - 0.35) / 0.65);
  c *= 1.0 - k1.x * t * t * (3.0 - 2.0 * t);
  c = split.z * 0.16 + c * (1.0 - split.z * 0.36);   // Matted
  if (k1.y > 0) {
    float2 cell = pos.xy / k1.z;
    float n;
    if (k2.w > 0.5) {
      // Smoothed from speck to speck, with finer specks over them: one size alone reads as blotches.
      n = (smooth(cell, k1.w) - 0.5) * 1.1 + (smooth(cell * 2.0 + 17.0, k1.w + 3.0) - 0.5) * 0.7;
    } else {
      n = speck(floor(cell), k1.w) - 0.5;
    }
    float luma = dot(c, float3(0.2126, 0.7152, 0.0722));
    // Less of it in the lights, as on film, and in the deep shadows, which it would lift.
    c += n * 2.0 * k1.y * (1.0 - 0.6 * luma) * lerp(0.35, 1.0, saturate(luma * 5.0)) * k2.rgb;
  }
  c *= k0.w;
  if (k3.w > 0) c = phoneUI(c, frameUV);
  return float4(saturate(c), 1.0);
}
