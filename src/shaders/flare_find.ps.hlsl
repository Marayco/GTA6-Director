// The lens flare's first step: what is bright enough to flare in each cell of the picture. rgb is the light in the cell, a the
// middle of it within the cell (its two twelve bits in one number, which a 32 bit float holds exactly).
#include "depth_of_field.hlsli"
#include "flare.hlsli"
Texture2D t1 : register(t1);
Texture2D t2 : register(t2);

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0, nointerpolation uint useFrame : TEXCOORD1) : SV_Target {
  float2 cell = floor(pos.xy);
  float3 light = 0;
  float2 middle = 0;
  float bright = 0;
  // Twelve by twelve looks of two pixels each way: at 1080 lines every pixel counts, at 2160 every other one.
  [loop] for (uint i = 0; i < 144; ++i) {
    float2 within = (float2(i % 12u, i / 12u) + .5) / 12;
    float2 at = (cell + within) / kFlareCells;
    float3 c;
    [branch] if (useFrame == 1) c = t1.SampleLevel(s0, at, 0).rgb;
    else if (useFrame == 2) c = t2.SampleLevel(s0, at, 0).rgb;
    else c = t0.SampleLevel(s0, at, 0).rgb;
    // The sun and lamps reach white; the game keeps clouds and lit walls a little under it.
    float much = smoothstep(.972, 1., max(c.r, max(c.g, c.b)));
    light += c * much;
    middle += within * much;
    bright += much;
  }
  if (bright <= 0) return 0;
  float2 place = floor(saturate(middle / bright) * 4095);
  return float4(light / 144, place.x * 4096 + place.y);
}
