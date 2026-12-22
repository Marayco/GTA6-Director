// One triangle over the whole picture, and which of the last frames it is of.
cbuffer G : register(b0) { float4 k0; float4 k1; float4 k2; float4 k3; float portrait; float magnification; float badgePosition; float history; float4 opt; float fisheye; float contrast; float saturation; float temperature; };
Texture2D currentFrame : register(t0);
Texture2D previousFrame : register(t1);
Texture2D olderFrame : register(t2);
SamplerState s0 : register(s0);
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; nointerpolation uint useFrame : TEXCOORD1; };
// A script light lasts one game tick. A present can land between submissions.
// Compare a sparse grid once per vertex, then select a whole picture, never
// a per-pixel maximum (which leaves bright trails on moving vehicles).
uint chooseFrame() {
  if (history < 1) return 0;
  float3 sums = 0;
  const float3 weights = float3(.21,.72,.07);
  [loop] for (uint i = 0; i < 64; ++i) {
    float2 p = (float2(i % 8u, i / 8u) + .5) / 8;
    if (portrait > 0) p.x = (p.x - .5) / max(1., k3.z * (16./9.)) + .5;
    sums.x += dot(currentFrame.SampleLevel(s0,p,0).rgb, weights);
    sums.y += dot(previousFrame.SampleLevel(s0,p,0).rgb, weights);
    if (history > 1) sums.z += dot(olderFrame.SampleLevel(s0,p,0).rgb, weights);
  }
  float peak = max(sums.y, sums.z);
  if (sums.x >= peak * .70 || peak - sums.x < 1.28) return 0;
  return sums.y >= .74 * peak ? 1 : 2;
}
V main(uint id : SV_VertexID) {
  V o;
  o.useFrame = chooseFrame();
  o.uv = float2((id << 1) & 2, id & 2);
  o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
  return o;
}
