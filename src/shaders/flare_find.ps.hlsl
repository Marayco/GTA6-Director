// The lens flare's first step: what is bright enough to flare in each cell of the picture. rgb is the light in the cell, a the
// middle of it within the cell (its two twelve bits in one number, which a 32 bit float holds exactly).
#include "depth_of_field.hlsli"
#include "flare.hlsli"
Texture2D t1 : register(t1);
Texture2D t2 : register(t2);

float4 scanCell(Texture2D src, float2 cell) {
  float3 light = 0;
  float2 middle = 0;
  float bright = 0;
  static const float kInvGrid = 1.0 / 6.0;
  const float2 invCells = 1.0 / kFlareCells;
  // Six by six hardware bilinear taps per cell: 4x fewer fetches while preserving energy and smooth centroid tracking.
  [loop] for (uint y = 0; y < 6u; ++y) {
    float wy = (y + 0.5) * kInvGrid;
    float v = (cell.y + wy) * invCells.y;
    [unroll] for (uint x = 0; x < 6u; ++x) {
      float wx = (x + 0.5) * kInvGrid;
      float3 c = src.SampleLevel(s0, float2((cell.x + wx) * invCells.x, v), 0).rgb;
      // The sun and lamps reach white; the game keeps clouds and lit walls a little under it.
      float much = smoothstep(.972, 1., max(c.r, max(c.g, c.b)));
      light += c * much;
      middle += float2(wx, wy) * much;
      bright += much;
    }
  }
  if (bright <= 0) return 0;
  float2 place = floor(saturate(middle / bright) * 4095);
  return float4(light * (1.0 / 36.0), place.x * 4096 + place.y);
}

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0, nointerpolation uint useFrame : TEXCOORD1) : SV_Target {
  float2 cell = floor(pos.xy);
  [branch] if (useFrame == 1) return scanCell(t1, cell);
  [branch] if (useFrame == 2) return scanCell(t2, cell);
  return scanCell(t0, cell);
}
