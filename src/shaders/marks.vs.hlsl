#include "marks.hlsli"

// The part of the picture the mark is in.
float4 main(uint id : SV_VertexID) : SV_Position {
  return float4(id & 1 ? bounds.z : bounds.x, id & 2 ? bounds.w : bounds.y, 0, 1);
}
