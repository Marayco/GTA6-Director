#include "smoke.hlsli"

V main(uint id : SV_VertexID) {
  V v;
  v.q = float2(id & 1, id >> 1) * 2 - 1;
  v.pos = float4((puff.xy + v.q * puff.z) * float2(2 / aspect, -2), 0, 1);
  return v;
}
