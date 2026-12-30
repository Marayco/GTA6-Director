// One triangle over the whole picture, which of the last frames it is of, the pre-reduced flare lights, and the LUT domain.
#include "choose_frame.hlsli"
#include "flare.hlsli"
#include "lut.hlsli"

Texture2D<float4> lightCells : register(t7);
struct V {
  float4 pos : SV_Position;
  float2 uv : TEXCOORD0;
  nointerpolation uint useFrame : TEXCOORD1;
  nointerpolation float3 lightAt[FLARE_LIGHTS] : LIGHT;
  nointerpolation float3 lightTint[FLARE_LIGHTS] : TINT;
  nointerpolation float3 lutLow : LUTLOW;
  nointerpolation float3 lutPer : LUTPER;
};

// Finishes combining the FLARE_LIGHTS lights already reduced by flare_reduce.cs.hlsl (12 loads total, 0 register spill).
void finishLights(out float3 at[FLARE_LIGHTS], out float3 tint[FLARE_LIGHTS]) {
  float2 bestPos[FLARE_LIGHTS];
  float power[FLARE_LIGHTS], near[FLARE_LIGHTS];
  float few = 0;
  int i, j;
  [unroll] for (i = 0; i < FLARE_LIGHTS; ++i) {
    float4 meta = lightCells.Load(int3(i, 0, 0));
    bestPos[i] = meta.xy;
    power[i] = meta.z;
    if (i == 0) few = meta.w;
    tint[i] = lightCells.Load(int3(i, 1, 0)).rgb;
  }
  float most = .000001;
  [unroll] for (i = 0; i < FLARE_LIGHTS; ++i) {
    near[i] = 0;
    float3 middle = 0;
    [unroll] for (j = 0; j < FLARE_LIGHTS; ++j) {
      float2 apart = (bestPos[i] - bestPos[j]) * float2(k3.z, 1);
      near[i] += power[j] * exp(-dot(apart, apart) * 60);
      // Two parts of one light flare from the middle of both.
      middle += float3(bestPos[j], 1) * (power[j] * (1 - smoothstep(.03, .07, length(apart))));
    }
    at[i] = float3(middle.z > 0 ? middle.xy / middle.z : bestPos[i], 0);
    most = max(most, near[i]);
  }
  [unroll] for (i = 0; i < FLARE_LIGHTS; ++i) {
    // The strongest leads: a glint on a roof does not flare like the sun.
    at[i].z = few * power[i] / (near[i] + .006) * sqrt(near[i] / most);
  }
}

V main(uint id : SV_VertexID) {
  V o;
  [unroll] for (int i = 0; i < FLARE_LIGHTS; ++i) o.lightAt[i] = o.lightTint[i] = 0;
  [branch] if (split.w > 0) finishLights(o.lightAt, o.lightTint);
  lutLoadDomain(o.lutLow, o.lutPer);
  o.useFrame = chooseFrame();
  o.uv = float2((id << 1) & 2, id & 2);
  o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
  return o;
}
