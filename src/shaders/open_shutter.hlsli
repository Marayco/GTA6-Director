// The window's motion blur: what a video's open shutter (core/open_shutter.h) makes of the picture, from one of the game's frames, its
// depth and how far each of its pixels went since the frame before (plugin/scene_motion.inl). Lengths are in heights of the picture.
#ifndef OPEN_SHUTTER
#define OPEN_SHUTTER
#include "depth_of_field.hlsli"

Texture2D<float2> sceneMotion : register(t9);
Texture2D<float2> partsMost : register(t10);     // plugin/motion_reach.h
Texture2D<float2> partsSpread : register(t11);
static const float2 kParts = float2(64, 36);

// The way something goes while the shutter is open, of what it goes in a frame; none is longer than the most that is shown.
float2 shown(float2 motion) {
  float2 way = motion*shutter;
  float far = length(way);
  return far > shutterMost ? way*(shutterMost/far) : way;
}
struct Surface { float near; float2 way; };   // one over its metres, 0 with no depth there is; how far it goes
// The nearest of the four around a place: the game's depth is of fewer pixels than its picture, and the outline of what is in front must
// not be taken for what is behind it.
Surface nearestAt(float2 uv) {
  float4 near = zparams.x + sceneDepth.Gather(s0, uv)*zparams.y;
  float4 across = sceneMotion.GatherRed(s0, uv), down = sceneMotion.GatherGreen(s0, uv);
  float2 way = float2(across.x, down.x);
  Surface s;
  s.near = near.x;
  if (near.y > s.near) { s.near = near.y; way = float2(across.y, down.y); }
  if (near.z > s.near) { s.near = near.z; way = float2(across.z, down.z); }
  if (near.w > s.near) { s.near = near.w; way = float2(across.w, down.w); }
  s.way = shown(way);
  return s;
}
// The middle of the pixel there: between two, one of what is in front would shine through.
float2 pixelAt(float2 uv) { return (floor(uv/k3.xy) + .5)*k3.xy; }
// Whether something with a way of that length comes over a place that far from it, soft by a pixel.
float reaches(float way, float far) { return saturate((way*.5 - far)*1080 + .5); }
// How much of it goes along `dir`, a direction, and none of what goes another way.
float going(float2 way, float2 dir) {
  float along = abs(dot(way, dir)), beside = abs(dir.x*way.y - dir.y*way.x);
  return along*saturate(2 - beside/max(along*.25, 1e-5));
}
float3 seenAt(float2 uv, uint pick) {
  float3 c = pick == 1 ? t1.SampleLevel(s0, uv, 0).rgb : pick == 2 ? t2.SampleLevel(s0, uv, 0).rgb : t0.SampleLevel(s0, uv, 0).rgb;
  // What is out of focus is smeared as it is shown (2-tap half-res lookup avoids 49-fetch spiral per tap).
  if (lens.w < 0) c = fastBlur(uv, c);
  return c*c;
}

float3 throughShutter(float2 uv, float3 original, uint2 at, uint pick) {
  float2 unit = float2(1/max(.1, k3.z), 1);
  float noise = frac(52.9829189 * frac(dot(float2(at), float2(.06711056, .00583715))));
  float other = frac(52.9829189 * frac(dot(float2(at) + 47.3, float2(.00583715, .06711056))));
  Surface here = nearestAt(uv);
  // What comes over this place from beside it; which part's, a little at random, so that no edge of a part shows.
  int2 part = clamp(int2(floor(uv*kParts + (float2(noise, other) - .5)*.5)), 0, int2(kParts) - 1);
  float2 over = partsSpread.Load(int3(part, 0));
  float ownFar = length(here.way), overFar = length(over);
  float most = max(ownFar, overFar);
  if (most*1080 < .75) return original;
  bool moves = ownFar*1080 >= .75, comes = length(over - here.way)*1080 > 1.5;
  float2 hereDir = here.way/max(ownFar, 1e-6);
  float2 overDir = over/max(overFar, 1e-6);
  int cap = shutterOpen > 1.5 ? int(shutterOpen + 0.5) : 20;
  if (lens.w < 0) cap = min(cap, 12);
  int count = clamp(3 + int(most*1080), 3, cap);
  float3 own2 = original*original, sum = 0;
  [loop] for (int i=0; i<count; ++i) {
    float t = (i + noise)/count - .5;
    // This place's own surface at that moment, or what is behind it where it has gone.
    float3 c = own2;
    [branch] if (moves) {
      float2 where = pixelAt(uv + here.way*t*unit);
      if (all(where > 0) && all(where < 1)) {
        Surface there = nearestAt(where);
        // What is in front of it, and does not go with it, does not come along here.
        float front = here.near > 0 ? smoothstep(1.03, 1.1, there.near/here.near) : 0;
        float share = lerp(1, reaches(going(there.way, hereDir), ownFar*abs(t)), front);
        [branch] if (share > 0) c = lerp(own2, seenAt(where, pick), share);
      }
    }
    // Something that goes another way, or farther, and is not behind it, is over it then.
    [branch] if (comes) {
      float2 where = pixelAt(uv + over*t*unit);
      if (all(where > 0) && all(where < 1)) {
        Surface there = nearestAt(where);
        float share = reaches(going(there.way, overDir), overFar*abs(t))*(here.near > 0 ? smoothstep(.9, .97, there.near/here.near) : 1);
        // What goes with this place's own surface is in it already.
        share *= saturate(length(there.way - here.way)*1080 - .5);
        [branch] if (share > 0) c = lerp(c, seenAt(where, pick), share);
      }
    }
    sum += c;
  }
  return sqrt(sum/count);
}

#endif
