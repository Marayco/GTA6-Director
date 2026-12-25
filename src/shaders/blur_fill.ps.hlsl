// What a cell's pixels found, together. A window four pixels wide has each of the sixteen once; one of five with its rim
// counted half has too, and it is centred: one from -2 to 1 put all that is out of focus a pixel to the right and down.
// Beside an outline it stays centred, with no place whose opposite is on another surface: the mean of one side alone put a
// hard line along a blurred foreground.
#include "depth_of_field.hlsli"

struct Layers { float4 back : SV_Target0; float4 front : SV_Target1; };
Layers main(float4 pos : SV_Position, float2 uv : TEXCOORD0) {
  int2 me = int2(pos.xy), size;
  t5.GetDimensions(size.x, size.y);
  float4 mine = t5.Load(int3(me,0));
  float4 there[25], front = 0;
  float3 back = 0;
  float all = 0;
  int i;
  [unroll] for (i=0; i<25; ++i) there[i] = t5.Load(int3(clamp(me + int2(i%5,i/5) - 2, 0, size-1), 0));
  [unroll] for (i=0; i<25; ++i) {
    int2 o = int2(i%5,i/5) - 2;
    float w = alike(there[i].a, mine.a) * alike(there[24-i].a, mine.a) * (abs(o.x) == 2 ? .5 : 1) * (abs(o.y) == 2 ? .5 : 1);
    back += there[i].rgb*w;
    front += t6.Load(int3(clamp(me+o, 0, size-1), 0))*w;
    all += w;
  }
  Layers o;
  o.back = float4(lerp(mine.rgb, back/max(all,1e-3), smoothstep(6,12,abs(mine.a))), mine.a);
  o.front = front/max(all,1e-3);
  return o;
}
