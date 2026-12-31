// The longest way that comes over each of the picture's parts, from itself or from beside it (plugin/motion_reach.h).
#include "open_shutter.hlsli"

float2 main(float4 pos : SV_Position) : SV_Target {
  int2 at = int2(pos.xy);
  float2 part = float2(max(.1, k3.z), 1)/kParts;   // its size, in heights
  int2 around = min(int2(12, 8), int2(ceil(shutterMost*.5/part)) + 1);
  float2 most = partsMost.Load(int3(at, 0));
  float longest = dot(most, most);
  [loop] for (int y=-around.y; y<=around.y; ++y) {
    [loop] for (int x=-around.x; x<=around.x; ++x) {
      int2 there = at + int2(x, y);
      if (any(there < 0) || any(there >= int2(kParts))) continue;
      float2 way = partsMost.Load(int3(there, 0));
      float far = dot(way, way);
      if (far <= longest) continue;
      // Half of it to each side of where it is: whether that meets this part.
      float2 off = float2(x, y)*part;
      float2 left = abs(off - way*clamp(dot(off, way)/far, -.5, .5));
      if (all(left <= part)) { longest = far; most = way; }
    }
  }
  return most;
}
