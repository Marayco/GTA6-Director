// The longest way in each of the picture's parts (plugin/motion_reach.h).
#include "open_shutter.hlsli"

float2 main(float4 pos : SV_Position) : SV_Target {
  float2 size;
  sceneMotion.GetDimensions(size.x, size.y);
  int2 from = int2(floor(pos.xy)*size/kParts), to = int2(ceil((floor(pos.xy) + 1)*size/kParts));
  int step = max(1, int(uint(to.y - from.y)/24u));   // of a very large picture, every second or third
  float2 most = 0;
  float longest = 0;
  [loop] for (int y=from.y; y<to.y; y+=step) {
    [loop] for (int x=from.x; x<to.x; x+=step) {
      float2 way = shown(sceneMotion.Load(int3(min(int2(x, y), int2(size) - 1), 0)));
      float far = dot(way, way);
      if (far > longest) { longest = far; most = way; }
    }
  }
  return most;
}
