// What a cell's pixels found, together. A window four pixels wide has each of the sixteen once; one of five with its rim
// counted half has too, and it is centred: one from -2 to 1 put all that is out of focus a pixel to the right and down.
// Beside an outline it stays centred, with no place whose opposite is on another surface: the mean of one side alone put a
// hard line along a blurred foreground.
// Streams the 12 symmetric offset pairs (o, -o) around the center instead of caching all 25 float4s in VGPRs.
#include "depth_of_field.hlsli"

struct Layers { float4 back : SV_Target0; float4 front : SV_Target1; };
Layers main(float4 pos : SV_Position, float2 uv : TEXCOORD0) {
  static const int2 kPairs[12] = {
    int2(-2, -2), int2(-1, -2), int2( 0, -2), int2( 1, -2), int2( 2, -2),
    int2(-2, -1), int2(-1, -1), int2( 0, -1), int2( 1, -1), int2( 2, -1),
    int2(-2,  0), int2(-1,  0)
  };
  static const float kEdges[12] = {
    0.25, 0.5, 0.5, 0.5, 0.25,
    0.5,  1.0, 1.0, 1.0, 0.5,
    0.5,  1.0
  };
  int2 me = int2(pos.xy), size;
  t5.GetDimensions(size.x, size.y);
  int2 maxCoord = size - 1;
  float4 mine = t5.Load(int3(me, 0));
  float3 back = mine.rgb;
  float4 front = t6.Load(int3(me, 0));
  float all = 1.0;
  [loop] for (int i = 0; i < 12; ++i) {
    int2 o = kPairs[i];
    int2 pA = clamp(me + o, 0, maxCoord);
    int2 pB = clamp(me - o, 0, maxCoord);
    float4 a = t5.Load(int3(pA, 0));
    float4 b = t5.Load(int3(pB, 0));
    float w = alike(a.a, mine.a) * alike(b.a, mine.a) * kEdges[i];
    if (w > 0) {
      back += (a.rgb + b.rgb) * w;
      front += (t6.Load(int3(pA, 0)) + t6.Load(int3(pB, 0))) * w;
      all += 2.0 * w;
    }
  }
  float invAll = 1.0 / max(all, 1e-3);
  Layers o;
  o.back = float4(lerp(mine.rgb, back * invAll, smoothstep(6, 12, abs(mine.a))), mine.a);
  o.front = front * invAll;
  return o;
}
