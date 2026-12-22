// What a cell's pixels found, together. A window four pixels wide has each of the sixteen once; one of five with its rim
// counted half has too, and it is centred: one from -2 to 1 put all that is out of focus a pixel to the right and down.
#include "depth_of_field.hlsli"

struct Layers { float4 back : SV_Target0; float4 front : SV_Target1; };
Layers main(float4 pos : SV_Position, float2 uv : TEXCOORD0) {
  int2 me = int2(pos.xy), size;
  t5.GetDimensions(size.x, size.y);
  float4 mine = t5.Load(int3(me,0));
  float3 back = 0;
  float4 front = 0;
  float all = 0;
  [unroll] for (int y=-2; y<=2; ++y) [unroll] for (int x=-2; x<=2; ++x) {
    int3 at = int3(clamp(me+int2(x,y), 0, size-1), 0);
    float4 b = t5.Load(at);
    float w = alike(b.a, mine.a) * (abs(x) == 2 ? .5 : 1) * (abs(y) == 2 ? .5 : 1);
    back += b.rgb*w;
    front += t6.Load(at)*w;
    all += w;
  }
  Layers o;
  o.back = float4(lerp(mine.rgb, back/max(all,1e-3), smoothstep(6,12,abs(mine.a))), mine.a);
  o.front = front/max(all,1e-3);
  return o;
}
