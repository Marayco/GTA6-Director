// The editor's depth of field (plugin/depth_blur.h): what its passes and the grade's share. A place's disc, the blur made
// pixel by pixel, and the one joined from the passes' layers.
#ifndef DEPTH_OF_FIELD
#define DEPTH_OF_FIELD

cbuffer G : register(b0) { float4 k0; float4 k1; float4 k2; float4 k3; float portrait; float magnification; float badgePosition; float history; float4 opt; float fisheye; float contrast; float saturation; float temperature; float4 zparams; float4 lens; float4 axis; float4 iris; float4 split; float lutSize; float lutStrength; float2 shutter; float shutterMost; float shutterOpen; };
Texture2D<float> sceneDepth : register(t3);
Texture2D t0 : register(t0);
Texture2D t1 : register(t1);
Texture2D t2 : register(t2);
Texture2D t4 : register(t4);
Texture2D t5 : register(t5);
Texture2D t6 : register(t6);
SamplerState s0 : register(s0);
// Signed disc radius in pixels at 1080p (core/lens.h DiscOf). The nearest of the depths around a place, never their
// mean: the depth is coarser than the picture (720 lines for 1080), and an edge of someone in focus taken for the
// blurred street behind them left dark crumbs along their outline.
float disk(float2 uv) {
  float4 near4 = zparams.x + sceneDepth.GatherRed(s0, uv) * zparams.y;
  float power = max(max(near4.x, near4.y), max(near4.z, near4.w));
  float ahead = max(.1, dot(axis.xyz, float3(1, uv.x*2-1, 1-uv.y*2)));
  return clamp((lens.y - power/ahead) * lens.z, -lens.x, lens.x) * ahead * sqrt(ahead);
}
// How much more a bright place counts, and how much of light that is counted so already (c*c*shine(c), as the passes have
// it) is that: inverted analytically via a closed-form initial guess and two branchless Newton steps (max error < 3e-6,
// replacing the 6-step binary search).
float shine(float3 c) { return 1 + 5 * iris.x * smoothstep(.75,1.,max(c.r,max(c.g,c.b))); }
float shineIn(float3 light) {
  float k = 5.0 * iris.x;
  float most = max(light.r, max(light.g, light.b));
  if (most <= .5625 || k <= 0.0) return 1.0;
  if (most >= 1.0 + k) return 1.0 + k;
  float u = saturate((most - .5625) / (.4375 + k));
  float tLin = u + 0.055 * u * (1.0 - u);
  float su = sqrt(u);
  float s1u = sqrt(1.0 - u);
  float tHi = saturate(0.5 + 0.5 * (su - s1u) + 0.22 * su * (1.0 - u));
  float t = lerp(tLin, tHi, k / (k + 0.9));
  [unroll] for (int n = 0; n < 2; ++n) {
    float c = 0.75 + 0.25 * t;
    float s = 1.0 + k * t * t * (3.0 - 2.0 * t);
    float ds = 6.0 * k * t * (1.0 - t);
    float f = c * c * s;
    float df = 0.5 * c * s + c * c * ds;
    t = saturate(t + (most - f) / df);
  }
  return 1.0 + k * t * t * (3.0 - 2.0 * t);
}
float2 turned(float2 dir) { return float2(-.73736888*dir.x-.67549029*dir.y, .67549029*dir.x-.73736888*dir.y); }

// How much a pixel counts of its own light among `count` looks spread `span` wide around it: as many of them as would fall
// on it. A whole look for itself, whatever the disc, left a light's own shape bright in the middle of its disc. `area`: a
// pixel's, in pixels at 1080p.
float ownShare(float span, int count, float area) {
  float radius = max(.5, span);
  return min(1, count*area/(3.14159265*radius*radius));
}

// How much of a pixel what lies over its surface takes, `cover` of it by the looks alone. Both count by how bright they are,
// as places on one surface do (the weights of their looks, and how many looks the surface's are): without that a light's
// disc was darker, with a straight edge, wherever a pixel's own surface is a little farther than the light.
float taken(float cover, float over, float under, float looks) {
  float all = min(1, cover);
  over *= all/max(1e-6, cover);
  under *= (1-all)/max(1e-6, looks);
  return cover > 0 ? over/max(1e-6, over+under) : 0;
}

// How alike two places' discs are: 1 the same surface, 0 another one. Light is never taken across an outline.
float alike(float a, float b) { return saturate(2 - 2*abs(a-b)/(1+.2*abs(b))); }

// Pixel by pixel, up to lens.w looks for each.
float3 depthBlur(float2 uv, float3 original) {
  float center = disk(uv);
  float span = abs(center);
  float2 pixel = float2(1 / (1080.0 * max(.1, k3.z)), 1 / 1080.0);
  // Look for foreground discs covering this pixel even when its own surface is sharp, each frame as far round as the next.
  float2 searchDir;
  sincos(6.2831853 * (iris.z - .5), searchDir.y, searchDir.x);
  [unroll] for (int j=0; j<16; ++j) {
    float reach = lens.x * sqrt((j+.5)/16.);
    float front = -disk(uv + searchDir*pixel*reach);
    searchDir = turned(searchDir);
    if (front > reach) span = max(span, front);
  }
  if (span < .5) return original;
  // As many looks as the disc has room for: too few show as dots in a small light's disc.
  int count = int(clamp(span*span, 24, lens.w));
  // Two layers: this surface with what is behind it, and what is nearer, whose discs lie over it.
  float looks = ownShare(span, count, 1166400*k3.y*k3.y), backWeight = shine(original) * looks;
  float3 back = original * original * backWeight;
  float3 front = 0;
  float frontWeight = 0, cover = 0;
  float2 dir;
  sincos(axis.w, dir.y, dir.x);
  bool shaped = iris.y >= 3;
  float sector = 6.2831853/max(3, iris.y);
  float invSector = 1.0 / sector;
  float cosHalfSector = cos(.5 * sector);
  float each = 1.0 / count;
  float spanSqEach = span * span * each;
  [loop] for (int i=0; i<count; ++i) {
    float dist = sqrt((i+iris.z)*each) * span;
    float shape = 1;
    if (shaped) {
      float theta = (frac((i*2.39996323+axis.w)*invSector+.5)-.5)*sector;
      shape = cosHalfSector/cos(theta);
    }
    float2 where = uv + dir*dist*shape*pixel;
    dir = turned(dir);
    float other = disk(where);
    bool nearer = other < center-.5;
    // In front of the focus this surface's own disc says how far the outline is soft, and what is behind shows through
    // it, however sharp that is: counted by the disc behind, a blurred shoulder ended in a step.
    float coverage = !nearer && center < 0 ? 1 : saturate(abs(other)-dist+.5);
    // A sharp foreground can't be painted with a more distant surface.
    if (!nearer) coverage *= saturate(abs(center)-dist+.5);
    if (coverage > 0) {
      float3 light = t0.SampleLevel(s0,where,0).rgb;
      float w = coverage * shine(light);
      light *= light;
      if (nearer) {
        // Its light is spread over its own disc: that much of it is here.
        float share = spanSqEach/max(.25,other*other);
        cover += coverage*share;
        front += w*share*light;
        frontWeight += w*share;
      } else {
        back += w*light;
        backWeight += w;
        looks += coverage;
      }
    }
  }
  // What is in focus stays as it is, also where something blurred lies over it.
  back = lerp(original, sqrt(back/backWeight), smoothstep(.5,1.5,abs(center)));
  return sqrt(lerp(back*back, front/max(1e-6, frontWeight), taken(cover, frontWeight, backWeight, looks) * smoothstep(.5,1.5,span)));
}

// From the layers: t5 the surfaces, t6 what lies over them.
float3 joinedBlur(float2 uv, float3 original) {
  float center = disk(uv), span = abs(center);
  float2 size;
  t5.GetDimensions(size.x, size.y);
  float2 at = uv*size - .5, part = frac(at);
  int2 corner = int2(floor(at));
  float3 back = 0;
  float4 front = 0;
  float all = 0;
  [unroll] for (int j=0; j<4; ++j) {
    int2 o = int2(j&1, j>>1);
    int3 texel = int3(clamp(corner+o, 0, int2(size)-1), 0);
    float4 b = t5.Load(texel);
    float w = (o.x ? part.x : 1-part.x) * (o.y ? part.y : 1-part.y) * (1e-3 + alike(b.a, center));
    back += b.rgb*w;
    front += t6.Load(texel)*w;
    all += w;
  }
  front /= all;
  float3 light = original*original;
  [branch] if (span > .5) {
    float3 blurred = back/all;
    [branch] if (span < 4.5) {
      // A small disc is finer than the half-size layers have it: from the picture itself.
      float weight = shine(original) * ownShare(span, 20, 1166400*k3.y*k3.y);
      float3 sum = light*weight;
      float2 pixel = float2(1 / (1080.0 * max(.1, k3.z)), 1 / 1080.0), dir = float2(1,0);
      [loop] for (int i=0; i<20; ++i) {
        float dist = sqrt((i+.5)/20)*span;
        float2 where = uv + dir*dist*pixel;
        dir = turned(dir);
        float other = disk(where);
        if (other >= center-.5) {
          float3 c = t0.SampleLevel(s0,where,0).rgb;
          float w = (center < 0 ? 1 : saturate(abs(other)-dist+.5)) * saturate(span-dist+.5) * shine(c);
          sum += c*c*w;
          weight += w;
        }
      }
      blurred = lerp(sum/weight, blurred, smoothstep(3,4.5,span));
    }
    light = lerp(light, blurred, smoothstep(.5,1.5,span));
  }
  return sqrt(light*(1-front.a) + front.rgb);
}

// Lightweight 2-tap half-resolution DoF lookup for motion-blur taps (OPT-07): avoids invoking the
// 20-tap full-res spiral and 8-tap bilateral filter up to 24x per pixel inside throughShutter().
float3 fastBlur(float2 uv, float3 original) {
  float span = abs(disk(uv));
  float3 light = original * original;
  float4 front = t6.SampleLevel(s0, uv, 0);
  [branch] if (span > .5) {
    float3 blurred = t5.SampleLevel(s0, uv, 0).rgb;
    light = lerp(light, blurred, smoothstep(.5, 1.5, span));
  }
  return sqrt(max(0, light * (1 - front.a) + front.rgb));
}

#endif
