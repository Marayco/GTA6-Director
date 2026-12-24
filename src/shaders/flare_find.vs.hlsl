// The lens flare's first step looks for the lights in the frame that is shown (choose_frame.hlsli).
#include "choose_frame.hlsli"

struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; nointerpolation uint useFrame : TEXCOORD1; };
V main(uint id : SV_VertexID) {
  V o;
  o.useFrame = chooseFrame();
  o.uv = float2((id << 1) & 2, id & 2);
  o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
  return o;
}
