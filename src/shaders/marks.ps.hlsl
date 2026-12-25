#include "marks.hlsli"

// The game's depth, reversed: 1 at the nearest, 0 at the farthest.
Texture2D<float> depthTexture : register(t0);

// The place of the straight picture that a bent one shows at uv (grade.ps.hlsl).
float2 straight(float2 uv) {
  if (right.w <= 0) return uv;
  float2 crop = max(float2(ahead.w, 1 / ahead.w), 1.0);
  float aspect = up.w;
  float2 p = (uv - 0.5) * crop;
  float2 a = aspect >= 1.0 ? float2(p.x * aspect, p.y) : float2(p.x, p.y / aspect);
  float most = aspect >= 1.0 ? 0.25 * aspect * aspect + 0.25 : 0.25 + 0.25 / (aspect * aspect);
  float k = right.w * 1.6;
  return p * ((1.0 + k * dot(a, a) / most) / (1.0 + k)) / crop + 0.5;
}
float3 rayTo(float2 uv) { return ahead.xyz + right.xyz * (2 * uv.x - 1) + up.xyz * (1 - 2 * uv.y); }
// In the mark's own axes: x to its right, y ahead.
float2 own(float2 xz) { return float2(turn.w * xz.x - turn.z * xz.y, -turn.z * xz.x - turn.w * xz.y); }

// The place on the ground seen at a pixel; false where there is none.
bool placeAt(float2 pixel, float level, out float2 p) {
  float3 ray = rayTo(straight((pixel - picture.xy) * picture.zw));
  float2 r = own(ray.xz);
  float t = level / (ray.y - dot(turn.xy, r));
  p = r * t - own(middle.xz);
  // From there on along the ray to where the ground bends away: a s^2 + b s + c = 0, the nearer place of both.
  float a = dot(bend.xy, r * r), b = dot(turn.xy, r) + 2 * dot(bend.xy, p * r) - ray.y, c = dot(bend.xy, p * p);
  float root = b * b - 4 * a * c;
  p -= r * (2 * c / (b + (b < 0 ? -1 : 1) * sqrt(max(root, 0))));
  return t > 0 && root >= 0;
}
// Metres outside its line.
float outside(float2 p) {
  float2 q = abs(p) - halves.xy + middle.w;
  return length(max(q, 0)) + min(max(q.x, q.y), 0) - middle.w;
}
// Metres outside the arrow, a triangle with round corners.
float arrow(float2 p) {
  float size = shade.w, r = size * 0.16, w = size * 0.80 - r, h = size * 0.95 - 2 * r;
  p = float2(abs(p.x), p.y - colour.w - r);
  float2 along = float2(w, -h), q = p - float2(0, h);
  float side = dot(q, float2(h, w)) / length(along);
  if (side < 0 && p.y > 0) return max(side, -p.y) - r;
  return min(length(q - along * saturate(dot(q, along) / dot(along, along))), length(p - float2(clamp(p.x, 0, w), 0))) - r;
}
// How much of the mark shows past what the game drew: what stands higher over the ground than that is uneven hides it.
// The depth is smaller than the picture and trembles by a part of a texel, so each edge is as soft as three.
float shown(float2 uv, float level) {
  float2 at = uv * depth.xy;
  float2 base = floor(at), f = at - base;
  float2 w[3] = {0.5 * (1 - f) * (1 - f), 0.75 - (f - 0.5) * (f - 0.5), 0.5 * f * f};
  float seen = 0;
  [unroll] for (int y = 0; y < 3; ++y) {
    [unroll] for (int x = 0; x < 3; ++x) {
      float2 texel = clamp(base + float2(x - 1, y - 1), 0, depth.xy - 1);
      float metres = 1 / (depthTexture.Load(int3(texel, 0)) * depth.z + depth.w);
      float3 place = rayTo((texel + 0.5) / depth.xy) * metres - middle.xyz;
      float2 p = own(place.xz), near = clamp(p, -halves.xy - 1, halves.xy + 1);
      float height = place.y - dot(turn.xy, p) - dot(bend.xy, near * near);
      float uneven = bend.z + 0.004 * metres;
      seen += w[x].x * w[y].y * (1 - smoothstep(uneven, uneven * 2, level < 0 ? height : -height));
    }
  }
  return seen;
}

float4 main(float4 pos : SV_Position) : SV_Target {
  float2 uv = straight((pos.xy - picture.xy) * picture.zw);
  // The mark's plane at the camera, from the camera: below 0 when it is over it.
  float level = middle.y - dot(turn.xy, own(middle.xz));
  float2 p, px, py;
  if (!placeAt(pos.xy, level, p)) discard;   // over the horizon
  if (!placeAt(pos.xy + float2(1, 0), level, px)) px = p;
  if (!placeAt(pos.xy + float2(0, 1), level, py)) py = p;
  float d = outside(p);
  // At the horizon the next pixel is as far again, as if its line were there.
  if (d > 4 * (halves.x + halves.y) + length(middle.xyz)) discard;
  float metres = max(length(float2(outside(px), outside(py)) - d), 1e-5);   // a pixel's, across the line

  float2 share = abs(p) / halves.xy;
  float sides = lerp(glow.w, 1, smoothstep(0.36, 0.62, share.x) * smoothstep(0.66, 0.79, share.y));
  float a = halves.w * (1 - smoothstep(-0.5, 0.5, abs(d) / metres - clamp(halves.z / metres, lineAt.x, lineAt.y)));
  float end = exp(-glow.z / lineAt.w);
  a = max(a, d >= 0 ? glow.x * exp(-d / glow.y) : lineAt.z * max(0, exp(d / lineAt.w) - end) / max(1e-3, 1 - end));
  a *= sides;
  float dark = shade.x * sides * (1 - smoothstep(0, d < 0 ? min(shade.y, glow.z) : shade.y, abs(d)));
  if (shade.z > 0) {
    float to = arrow(p);
    float pixel = max(length(float2(arrow(px), arrow(py)) - to), 1e-5);
    a = max(a, shade.z * (1 - smoothstep(-0.5, 0.5, to / pixel)));
    dark = max(dark, shade.x * (1 - smoothstep(0, shade.w * 0.6, max(to, 0))));
  }
  [branch] if (depth.x > 0 && a + dark > 0.002) {
    float seen = shown(uv, level);
    a *= seen;
    dark *= seen;
  }
  return float4(colour.rgb * a, 1 - (1 - dark) * (1 - a));
}
