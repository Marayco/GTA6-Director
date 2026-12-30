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
float3 afBlurOf(Texture2D src, float2 uv, float3 c, float2 blurRad) {
  float2 diag = blurRad * 0.7071;
  float3 b = c * 0.20;
  b += src.SampleLevel(s0, uv + float2( blurRad.x, 0), 0).rgb * 0.10;
  b += src.SampleLevel(s0, uv + float2(-blurRad.x, 0), 0).rgb * 0.10;
  b += src.SampleLevel(s0, uv + float2(0,  blurRad.y), 0).rgb * 0.10;
  b += src.SampleLevel(s0, uv + float2(0, -blurRad.y), 0).rgb * 0.10;
  b += src.SampleLevel(s0, uv + float2( diag.x,  diag.y), 0).rgb * 0.10;
  b += src.SampleLevel(s0, uv + float2(-diag.x,  diag.y), 0).rgb * 0.10;
  b += src.SampleLevel(s0, uv + float2( diag.x, -diag.y), 0).rgb * 0.10;
  b += src.SampleLevel(s0, uv + float2(-diag.x, -diag.y), 0).rgb * 0.10;
  return b;
}
float3 sharpenOf(Texture2D src, float2 uv, float3 c, float2 px, float amount) {
  float3 around = (src.SampleLevel(s0, uv + float2(px.x, 0), 0).rgb + src.SampleLevel(s0, uv - float2(px.x, 0), 0).rgb +
                   src.SampleLevel(s0, uv + float2(0, px.y), 0).rgb + src.SampleLevel(s0, uv - float2(0, px.y), 0).rgb) * 0.25;
  return c + (c - around) * amount;
}
float3 motionBlurOf(Texture2D src, float2 uv, float3 center, float2 vel) {
  // 9-tap centered shutter kernel along screen-space velocity (clamped to avoid edge smear).
  static const float kOffsets[8] = {-1.0, -0.75, -0.5, -0.25, 0.25, 0.5, 0.75, 1.0};
  static const float kWeights[8] = {0.06, 0.09, 0.12, 0.15, 0.15, 0.12, 0.09, 0.06};
  float3 acc = center * 0.16;
  [unroll] for (int i = 0; i < 8; ++i) {
    acc += src.SampleLevel(s0, clamp(uv + vel * kOffsets[i], 0.0005, 0.9995), 0).rgb * kWeights[i];
  }
  return acc;
}
float3 halationOf(Texture2D src, float2 uv, float2 unit) {
  // Two staggered 6-tap hexagonal rings (12 taps covering 30-degree steps, 25% fewer fetches than 16 taps).
  static const float2 kInner[6] = {
    float2(1.0, 0.0), float2(0.5, 0.8660254), float2(-0.5, 0.8660254),
    float2(-1.0, 0.0), float2(-0.5, -0.8660254), float2(0.5, -0.8660254)
  };
  static const float2 kOuter[6] = {
    float2(0.8660254, 0.5), float2(0.0, 1.0), float2(-0.8660254, 0.5),
    float2(-0.8660254, -0.5), float2(0.0, -1.0), float2(0.8660254, -0.5)
  };
  float2 u7 = unit * 7.0;
  float2 u20 = unit * 20.0;
  float3 inner = 0, outer = 0;
  [unroll] for (int i = 0; i < 6; ++i) {
    float3 s1 = src.SampleLevel(s0, uv + kInner[i] * u7, 0).rgb;
    float m1 = max(s1.r, max(s1.g, s1.b));
    float w1 = smoothstep(0.56, 1.0, m1);
    float warm1 = saturate((s1.r - s1.b) * 1.4);
    inner += s1 * (w1 * (0.65 + 0.85 * warm1));

    float3 s2 = src.SampleLevel(s0, uv + kOuter[i] * u20, 0).rgb;
    float m2 = max(s2.r, max(s2.g, s2.b));
    float w2 = smoothstep(0.52, 1.0, m2);
    float warm2 = saturate((s2.r - s2.b) * 1.6);
    outer += s2 * (w2 * (0.40 + 1.10 * warm2));
  }
  inner *= (1.0 / 6.0);
  outer *= (1.0 / 6.0);
  return inner * float3(1.0, 0.86, 0.78) * 0.55 + outer * float3(1.0, 0.36, 0.14) * 0.68;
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
            nointerpolation float3 lightAt[FLARE_LIGHTS] : LIGHT, nointerpolation float3 lightTint[FLARE_LIGHTS] : TINT,
            nointerpolation float3 lutLow : LUTLOW, nointerpolation float3 lutPer : LUTPER) : SV_Target {
  // The editor and the game's camera keep their normal coordinates. Fit
  // the same centred crop as ShrinkRgb, with a pixel for its filter taps.
  float2 frameUV = uv;
  float2 cropScale = float2(1.0, 1.0);
  [branch] if (portrait > 0) {
    float ratio = k3.z * (16.0 / 9.0);
    cropScale = max(float2(ratio, 1 / ratio), 1.0);
    frameUV = (uv - 0.5) * cropScale + 0.5;
    if (any(abs(frameUV - 0.5) > 0.5 + k3.xy * cropScale)) return float4(0,0,0,1);
  }
  float2 sampleUV = uv;
  [branch] if (fisheye > 0.001) {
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
  [branch] if (opt.y > 0.001) {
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
  // Real-time shutter motion blur: directional + radial camera velocity blur plus temporal multi-frame blend for moving objects.
  [branch] if (abs(mbPanX) + abs(mbPanY) + abs(mbZoom) > 0.0003) {
    float2 vel = float2(mbPanX, mbPanY) + (frameUV - 0.5) * mbZoom;
    float vlen = length(vel);
    if (vlen > 0.06) vel *= (0.06 / vlen);
    [branch] if (pick == 1) c = motionBlurOf(t1, sampleUV, c, vel);
    else if (pick == 2) c = motionBlurOf(t2, sampleUV, c, vel);
    else c = motionBlurOf(t0, sampleUV, c, vel);
  }
  [branch] if (mbTemporal > 0.001 && pick == 0) {
    float2 back1 = clamp(sampleUV - float2(mbPanX, mbPanY) * 0.5, 0.0005, 0.9995);
    float2 back2 = clamp(sampleUV - float2(mbPanX, mbPanY), 0.0005, 0.9995);
    float3 p1 = t1.SampleLevel(s0, back1, 0).rgb;
    float3 p2 = t2.SampleLevel(s0, back2, 0).rgb;
    float d1 = saturate(length(c - p1) * 3.5);
    float d2 = saturate(length(c - p2) * 3.5);
    float w1 = mbTemporal * 0.34 * d1;
    float w2 = mbTemporal * 0.18 * d2;
    c = (c + p1 * w1 + p2 * w2) / (1.0 + w1 + w2);
  }
  [branch] if (opt.z > 0.001) {
    float2 blurRad = k3.xy * (opt.z * 3.8);
    [branch] if (pick == 1) c = afBlurOf(t1, sampleUV, c, blurRad);
    else if (pick == 2) c = afBlurOf(t2, sampleUV, c, blurRad);
    else c = afBlurOf(t0, sampleUV, c, blurRad);
  }
  [branch] if (k0.z != 0) {
    [branch] if (pick == 1) c = sharpenOf(t1, sampleUV, c, k3.xy, k0.z);
    else if (pick == 2) c = sharpenOf(t2, sampleUV, c, k3.xy, k0.z);
    else c = sharpenOf(t0, sampleUV, c, k3.xy, k0.z);
  }
  [branch] if (iris.w > 0) {
    // The focus view: sharp keeps its colour, warm is in front of it and cool behind. From a disc of iris.w pixels on
    // (kFocusTintFrom in core/lens.h).
    float off = disk(sampleUV);
    float grey = dot(c, float3(.2126,.7152,.0722)) * .8 + .04;
    float3 tint = off < 0 ? float3(1.25,.92,.62) : float3(.66,.92,1.28);
    c = lerp(c, grey*tint, smoothstep(iris.w,iris.w*4,abs(off)) * .85);
  }
  [branch] if (opt.x > 0.001) {
    float2 unit = float2(1.0 / (1080.0 * max(0.1, k3.z)), 1.0 / 1080.0);
    float3 halo;
    [branch] if (pick == 1) halo = halationOf(t1, sampleUV, unit);
    else if (pick == 2) halo = halationOf(t2, sampleUV, unit);
    else halo = halationOf(t0, sampleUV, unit);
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
  [branch] if (abs(k0.y - 1.0) > 0.0001) c = pow(max(c, 0.000001), k0.y);
  [branch] if (abs(temperature) > 0.0001) c *= float3(1.0 + temperature * 0.18, 1.0, 1.0 - temperature * 0.18);
  [branch] if (abs(saturation) > 0.0001) {
    float grey = dot(c, float3(0.2126, 0.7152, 0.0722));
    c = lerp(grey.xxx, c, 1.0 + saturation);
  }
  [branch] if (abs(contrast) > 0.0001) c = saturate((c - 0.5) * (1.0 + contrast) + 0.5);
  else c = saturate(c);
  [branch] if (any(split.xy != 0)) {   // core/grade.h TintColour
    float light = saturate(dot(c, float3(0.2126, 0.7152, 0.0722)));
    float3 tint = (1.0 - light) * (1.0 - light) * abs(split.x) * (split.x < 0 ? float3(-0.42, 0.02, 0.10) : float3(0.22, 0.02, -0.34));
    tint += light * (2.0 - light) * abs(split.y) * (split.y < 0 ? float3(-0.20, -0.05, 0.05) : float3(0.02, -0.01, -0.24));
    c = saturate(c * (1.0 + tint));
  }
  [branch] if (lutStrength > 0) c = lutColour(c, lutLow, lutPer, lutSize, lutStrength);   // core/cube_lut.cpp ApplyLut
  [branch] if (k1.x > 0.0001) {
    float2 d = (frameUV - 0.5) * 2.0;
    float t = saturate(length(d) * 1.0878566 - 0.53846154);
    c *= 1.0 - k1.x * t * t * (3.0 - 2.0 * t);
  }
  [branch] if (split.z > 0.0001) c = split.z * 0.16 + c * (1.0 - split.z * 0.36);   // Matted
  [branch] if (k1.y > 0.0001) {
    float2 cell = pos.xy / k1.z;
    float n;
    [branch] if (k2.w > 0.5) {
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
  [branch] if (k3.w > 0) c = phoneUI(c, frameUV);
  return float4(saturate(c), 1.0);
}
