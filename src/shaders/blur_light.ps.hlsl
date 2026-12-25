// Four pixels meet in one: the light of those on the nearest surface, a bright place's already so much more (shine), and its
// disc. Between a pixel's middle and its neighbours', four times each, a small light has as much of it as looks that fall
// anywhere on the picture find; from the middles alone it had half as much again.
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
    float w = d[j] < nearest + 1 ? 1 : .01;
    all += 4*w;
    [unroll] for (int k=0; k<4; ++k) {
      float3 c = t0.SampleLevel(s0, at[j] + k3.xy * float2(k&1 ? .2113 : -.2113, k>>1 ? .2113 : -.2113), 0).rgb;
      sum += c*c*w*shine(c);
    }
  }
  return float4(sum/all, nearest);
}
