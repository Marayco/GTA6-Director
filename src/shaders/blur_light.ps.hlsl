// Four pixels meet in one: the light of those on the nearest surface, and its disc.
#include "depth_of_field.hlsli"

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
  float2 px = k3.xy * .5;
  float2 at[4] = {uv - px, uv + float2(px.x,-px.y), uv + float2(-px.x,px.y), uv + px};
  float4 d;
  [unroll] for (int i=0; i<4; ++i) d[i] = disk(at[i]);
  float nearest = min(min(d.x,d.y),min(d.z,d.w));
  float3 sum = 0;
  float all = 0;
  [unroll] for (int j=0; j<4; ++j) {
    float3 c = t0.SampleLevel(s0,at[j],0).rgb;
    float w = shine(c) * (d[j] < nearest + 1 ? 1 : .01);
    sum += c*c*w;
    all += w;
  }
  return float4(sum/all, nearest);
}
