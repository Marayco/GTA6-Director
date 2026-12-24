// One triangle over the whole picture, and which of the last frames it is of.
#include "choose_frame.hlsli"
#include "flare.hlsli"

Texture2D<float4> lightCells : register(t7);
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; nointerpolation uint useFrame : TEXCOORD1;
           nointerpolation float3 lightAt[FLARE_LIGHTS] : LIGHT; nointerpolation float3 lightTint[FLARE_LIGHTS] : TINT; };
// The strongest lights of the picture, from the light in its cells: each block of five by five cells is one, in the middle of its
// light. One across two blocks is two with a share each, side by side, and flares as one: nothing jumps as it goes over.
void findLights(out float3 at[FLARE_LIGHTS], out float3 tint[FLARE_LIGHTS]) {
  static const int2 kBlocks = int2(16, 9);
  float3 blocks[144];   // where its light is, and how much
  float4 best[FLARE_LIGHTS + 1];   // where, how much, and which block
  int i, j;
  [unroll] for (i = 0; i <= FLARE_LIGHTS; ++i) best[i] = 0;
  float all = 0;
  [loop] for (uint block = 0; block < 144; ++block) {
    uint2 corner = uint2(block % 16u, block / 16u) * 5;
    float3 one = 0;
    [loop] for (uint n = 0; n < 25; ++n) {
      uint2 cell = corner + uint2(n % 5u, n / 5u);
      float4 c = lightCells.Load(int3(cell, 0));
      float much = dot(c.rgb, float3(.2126, .7152, .0722));
      one += float3((cell + float2(floor(c.a / 4096), fmod(c.a, 4096)) / 4095) / kFlareCells, 1) * much;
    }
    all += one.z;
    blocks[block] = float3(one.xy / max(one.z, .000001), one.z / 25);
  }
  [loop] for (block = 0; block < 144; ++block) {
    float3 one = blocks[block];
    if (one.z <= 0) continue;
    // A light is small: what goes on into the blocks around it is a white wall or sky.
    float beside_it = 0;
    [loop] for (uint k = 0; k < 9; ++k) {
      int2 beside = clamp(int2(block % 16u, block / 16u) + int2(k % 3u, k / 3u) - 1, 0, kBlocks - 1);
      if (k != 4) beside_it += blocks[beside.y * kBlocks.x + beside.x].z / 8;
    }
    one.z *= smoothstep(.2, .7, 1 - 3 * max(0, beside_it - .1) / one.z);
    if (one.z <= best[FLARE_LIGHTS].z) continue;
    float4 put = float4(one, block);
    [loop] for (j = 0; j <= FLARE_LIGHTS; ++j) {
      if (put.z > best[j].z) {
        float4 was = best[j];
        best[j] = put;
        put = was;
      }
    }
  }
  // The more of the picture is white, the less it flares.
  float few = 1 - smoothstep(.25, .60, all / 3600);
  float power[FLARE_LIGHTS], near[FLARE_LIGHTS];
  float most = .000001;
  // Less the first that is left out, so that one comes and goes without a jump.
  [unroll] for (i = 0; i < FLARE_LIGHTS; ++i) power[i] = max(0, best[i].z - best[FLARE_LIGHTS].z);
  [loop] for (i = 0; i < FLARE_LIGHTS; ++i) {
    near[i] = 0;
    float3 middle = 0;
    [loop] for (j = 0; j < FLARE_LIGHTS; ++j) {
      float2 apart = (best[i].xy - best[j].xy) * float2(k3.z, 1);
      near[i] += power[j] * exp(-dot(apart, apart) * 60);
      // Two parts of one light flare from the middle of both.
      middle += float3(best[j].xy, 1) * (power[j] * (1 - smoothstep(.03, .07, length(apart))));
    }
    at[i] = float3(middle.z > 0 ? middle.xy / middle.z : best[i].xy, 0);
    most = max(most, near[i]);
  }
  [loop] for (i = 0; i < FLARE_LIGHTS; ++i) {
    // The strongest leads: a glint on a roof does not flare like the sun.
    at[i].z = few * power[i] / (near[i] + .006) * sqrt(near[i] / most);
    float3 colour = 0;
    uint2 from = uint2((uint)best[i].w % 16u, (uint)best[i].w / 16u) * 5;
    [loop] for (uint m = 0; m < 25; ++m) colour += lightCells.Load(int3(from + uint2(m % 5u, m / 5u), 0)).rgb;
    // The colour of what is white in the picture is seen in its rim: brought out a little.
    colour /= max(.0001, max(colour.r, max(colour.g, colour.b)));
    tint[i] = colour * colour;
  }
}
V main(uint id : SV_VertexID) {
  V o;
  [unroll] for (int i = 0; i < FLARE_LIGHTS; ++i) o.lightAt[i] = o.lightTint[i] = 0;
  [branch] if (split.w > 0) findLights(o.lightAt, o.lightTint);
  o.useFrame = chooseFrame();
  o.uv = float2((id << 1) & 2, id & 2);
  o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
  return o;
}
