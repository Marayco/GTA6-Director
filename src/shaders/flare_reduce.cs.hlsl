// Reduces the 80x45 flare_find cell grid into the top FLARE_LIGHTS lights in a single 144-thread workgroup (one thread per
// 5x5 block), eliminating the 3,750-load / 1,728-byte-spill vertex shader loop.
// Output layout matches a 256-byte-row-pitch copy into a FLARE_LIGHTS x 2 R32G32B32A32_FLOAT texture:
//   outLights[0..5]   = float4(best.xy, power, few)
//   outLights[16..21] = float4(tint.rgb, 0)
#include "flare.hlsli"

StructuredBuffer<float4> cells : register(t0);
RWStructuredBuffer<float4> outLights : register(u0);

groupshared float3 gsBlocks[144];
groupshared float3 gsColour[144];
groupshared float gsAll[144];
groupshared float gsScore[144];

[numthreads(16, 9, 1)]
void main(uint3 gid : SV_GroupThreadID) {
  static const int2 kBlocks = int2(16, 9);
  const uint block = gid.y * 16u + gid.x;
  const uint2 corner = gid.xy * 5u;
  const float2 invCells = 1.0 / kFlareCells;

  float3 one = 0;
  float3 colour = 0;
  [loop] for (uint ny = 0; ny < 5u; ++ny) {
    uint rowBase = (corner.y + ny) * 80u + corner.x;
    [unroll] for (uint nx = 0; nx < 5u; ++nx) {
      float4 c = cells[rowBase + nx];
      colour += c.rgb;
      float much = dot(c.rgb, float3(.2126, .7152, .0722));
      float ax = floor(c.a * (1.0 / 4096.0));
      float ay = c.a - ax * 4096.0;
      float2 pos = (float2(corner.x + nx, corner.y + ny) + float2(ax, ay) * (1.0 / 4095.0)) * invCells;
      one += float3(pos, 1.0) * much;
    }
  }
  gsAll[block] = one.z;
  gsColour[block] = colour;
  gsBlocks[block] = float3(one.xy / max(one.z, .000001), one.z * (1.0 / 25.0));

  GroupMemoryBarrierWithGroupSync();

  float3 self = gsBlocks[block];
  float score = self.z;
  if (score > 0) {
    // A light is small: what goes on into the blocks around it is a white wall or sky.
    float beside_it = 0;
    [unroll] for (int dy = -1; dy <= 1; ++dy) {
      [unroll] for (int dx = -1; dx <= 1; ++dx) {
        if (dx == 0 && dy == 0) continue;
        int2 beside = clamp(int2(gid.xy) + int2(dx, dy), 0, kBlocks - 1);
        beside_it += gsBlocks[beside.y * 16 + beside.x].z * 0.125;
      }
    }
    score *= smoothstep(.2, .7, 1.0 - 3.0 * max(0.0, beside_it - .1) / score);
  }
  gsScore[block] = score;

  GroupMemoryBarrierWithGroupSync();

  if (block != 0u) return;

  float all = 0;
  float4 best[FLARE_LIGHTS + 1];
  int i, j;
  [unroll] for (i = 0; i <= FLARE_LIGHTS; ++i) best[i] = 0;
  [loop] for (uint b = 0; b < 144u; ++b) {
    all += gsAll[b];
    float s = gsScore[b];
    if (s <= best[FLARE_LIGHTS].z) continue;
    float4 put = float4(gsBlocks[b].xy, s, (float)b);
    [unroll] for (j = 0; j <= FLARE_LIGHTS; ++j) {
      if (put.z > best[j].z) {
        float4 was = best[j];
        best[j] = put;
        put = was;
      }
    }
  }
  // The more of the picture is white, the less it flares.
  float few = 1.0 - smoothstep(.25, .60, all * (1.0 / 3600.0));
  [unroll] for (i = 0; i < FLARE_LIGHTS; ++i) {
    // Less the first that is left out, so that one comes and goes without a jump.
    float power = max(0.0, best[i].z - best[FLARE_LIGHTS].z);
    float3 col = gsColour[(uint)best[i].w];
    col /= max(.0001, max(col.r, max(col.g, col.b)));
    outLights[i] = float4(best[i].xy, power, few);
    outLights[16 + i] = float4(col * col, 0.0);
  }
}
