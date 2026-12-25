// depthBlur's two layers, each on its own, from the half-size light. The sixteen pixels of a cell share one pattern of
// sixteen times the looks.
#include "depth_of_field.hlsli"

struct Layers { float4 back : SV_Target0; float4 front : SV_Target1; };
// The most looks of a pixel; its cell has sixteen times as many.
static const int most = 128;
static const uint order[16] = {0,8,2,10, 12,4,14,6, 3,11,1,9, 15,7,13,5};
Layers main(float4 pos : SV_Position, float2 uv : TEXCOORD0) {
  int2 me = int2(pos.xy);
  float2 size;
  t4.GetDimensions(size.x, size.y);
  float4 here = t4.Load(int3(me,0));
  float center = here.a, span = abs(center);
  float2 unit = float2(1 / (1080.0 * max(.1, k3.z)), 1 / 1080.0) * size;   // a pixel at 1080p, in this pass's
  [unroll] for (int j=0; j<16; ++j) {
    float a = j * 2.39996323 + 6.2831853*(iris.z-.5);
    float reach = lens.x * sqrt((j+.5)/16.);
    float over = -t4.Load(int3(clamp(int2(pos.xy + float2(cos(a),sin(a))*unit*reach), 0, int2(size)-1), 0)).a;
    if (over > reach) span = max(span, over);
  }
  Layers o;
  o.back = float4(here.rgb/shineIn(here.rgb), center);
  o.front = 0;
  if (span < .5) return o;
  uint mine = order[(me.x&3) + 4*(me.y&3)];
  int count = int(clamp(span*span, 16, most));
  float looks = ownShare(span, count, 1/(unit.x*unit.y)), backWeight = looks*shineIn(here.rgb), frontWeight = 0, cover = 0;
  float3 back = looks*here.rgb, front = 0;
  float start = axis.w + mine*(6.2831853*.61803399), inner = (mine+.5)/16;
  float2 dir;
  sincos(start, dir.y, dir.x);
  float sector = 6.2831853/max(3, iris.y);
  float each = 1.0/count, whole = span*span*each;
  [loop] for (int i=0; i<count; ++i) {
    float dist = sqrt((i+inner)*each) * span;
    float2 way = dir*dist;
    if (iris.y >= 3) {
      float theta = (frac((i*2.39996323+start)/sector+.5)-.5)*sector;
      way *= cos(.5*sector)/cos(theta);
    }
    dir = turned(dir);
    float4 there = t4.Load(int3(clamp(int2(pos.xy + way*unit), 0, int2(size)-1), 0));
    float other = there.a;
    bool nearer = other < center-.5;
    float coverage = !nearer && center < 0 ? 1 : saturate(abs(other)-dist+.5);
    if (!nearer) coverage *= saturate(abs(center)-dist+.5);
    float s = shineIn(there.rgb);
    float share = nearer ? coverage*whole/max(.25,other*other) : 0;
    cover += share;
    front += share*there.rgb;
    frontWeight += share*s;
    float w = nearer ? 0 : coverage;
    back += w*there.rgb;
    backWeight += w*s;
    looks += w;
  }
  o.back.rgb = back/backWeight;
  float over = taken(cover, frontWeight, backWeight, looks);
  o.front = float4(front/max(1e-6, frontWeight)*over, over);
  return o;
}
