#include "smoke.hlsli"

// From "Hash without Sine" by Dave Hoskins (MIT, see THIRD_PARTY_NOTICES.md).
float hash2(float2 p) {
  float3 h = frac(p.xyx * 0.1031);
  h += dot(h, h.yzx + 33.33);
  return frac((h.x + h.y) * h.z);
}
float noise2(float2 p) {
  float2 i = floor(p), f = frac(p);
  f = f * f * (3 - 2 * f);
  return lerp(lerp(hash2(i), hash2(i + float2(1,0)), f.x),
              lerp(hash2(i + float2(0,1)), hash2(i + 1), f.x), f.y);
}
float4 main(V v) : SV_Target {
  float2 q = v.q;
  float fade = saturate(1 - dot(q, q));
  fade *= smoothstep(-1.05, -0.45, dot(q, motion.zw));
  // Attenuate the whole cloud based on its centre. Cutting each pixel
  // against the projected hull stamps the same polygon into every puff.
  float2 p = puff.xy;
  float4 x = float4(1,.92388,.707107,.382683);
  float4 y = float4(0,.382683,.707107,.92388);
  float4 a = p.x * x + p.y * y;
  float4 b = p.y * x - p.x * y;
  float4 outside = max(max(lowA - a, a - highA), max(lowB - b, b - highB));
  float gap = max(max(outside.x, outside.y), max(outside.z, outside.w));
  float width = max(2.0 * feather, puff.z);
  fade *= lerp(0.045, 1.0, smoothstep(-0.25 * width, 0.85 * width, gap));
  if (fade <= 0) discard;
  float2 cell = q * 3.1 + motion.y + motion.x * float2(0.26, 0.58);
  float n = noise2(cell);
  n = 0.55 * n + 0.28 * noise2(cell * 2.17 + n) + 0.17 * noise2(cell * 5.6 + n);
  float density = puff.w * fade * fade * smoothstep(0.12, 0.86, n) * 2.1;
  return float4(float3(0.60, 0.62, 0.65) * (0.84 + 0.30 * n), 1 - exp(-density));
}
