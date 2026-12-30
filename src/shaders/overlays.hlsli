// Overlays over the finished picture: film burns, light leaks, dust, tape, glitches, waves, ink, paper and a
// scope, drawn from numbers alone (core/overlay_kinds.h says what the numbers are called).
//
// The shader that includes this has, before the include:
//   float3 beneath(float2 uv)   the finished picture, display-coded, read with SampleLevel
//   overlayLayer[32]            float4, in a constant buffer: eight to a layer, the lowest layer first
//   overlayCount                how many layers there are, 0 to 4
// and calls overlaid(uv, the picture's width over its height, one pixel as shares of its width and height).
//
// Nothing here knows a clock or a frame's number: the same time gives the same picture, at any size.

struct OvLayer {
  int kind, blend, mirror;
  float amount, time, through, light;   // through: how far on it is, 0..1; light: what the picture's fade to black leaves
  uint seed;
  float4 a, b;                          // its eight values
  float3 first, second;                 // its colours
};

// Where a pixel is, seen by one layer (mirrored as the layer is).
struct OvPlace {
  float2 uv;       // 0..1
  float2 p;        // from the middle; the picture's smaller side is 1
  float2 halfSize; // the picture's half width and half height in the same unit
  float pixel;     // one pixel in the same unit
};

OvLayer ovLayer(int index) {
  float4 k0 = overlayLayer[index * 8], k1 = overlayLayer[index * 8 + 1];
  OvLayer l;
  l.kind = (int)(k0.x + 0.5);
  l.amount = saturate(k0.y);
  l.time = k0.z;
  l.through = saturate(k0.w);
  l.seed = ((uint)(k1.x + 0.5) + 1) * 0x2545F491u + (uint)l.kind * 0x3C6EF372u;
  l.blend = (int)(k1.y + 0.5);
  l.mirror = (int)(k1.z + 0.5);
  l.light = 1 - saturate(k1.w);
  l.a = overlayLayer[index * 8 + 2];
  l.b = overlayLayer[index * 8 + 3];
  l.first = overlayLayer[index * 8 + 4].rgb;
  l.second = overlayLayer[index * 8 + 5].rgb;
  return l;
}

float2 ovMirrored(float2 uv, int mirror) {
  if (mirror & 1) uv.x = 1 - uv.x;
  if (mirror & 2) uv.y = 1 - uv.y;
  return uv;
}

OvPlace ovPlace(float2 uv, OvLayer l, float aspect, float2 pixel) {
  float2 whole = float2(aspect, 1) / min(aspect, 1);
  OvPlace at;
  at.uv = ovMirrored(uv, l.mirror);
  at.p = (at.uv - 0.5) * whole;
  at.halfSize = whole * 0.5;
  at.pixel = pixel.y * whole.y;
  return at;
}

// --- Chance and noise ---------------------------------------------------------------------------

uint4 ovStir(uint4 n) {
  n = (n ^ (n >> 16)) * 0x6B43A9B5u;
  n = (n ^ (n >> 14)) * 0x51D7348Du;
  return n ^ (n >> 15);
}

// Four chances (0 to just under 1) that belong to a place in a grid.
float4 ovChance(int x, int y, uint seed) {
  uint n = (uint)x * 0x1D8AF5A3u + (uint)y * 0x6F4F2A35u + seed;
  uint2 h = ovStir(uint4(n, n + 0x5A1D3C97u, 0, 0)).xy;
  return float4(h & 0xFFFFu, h >> 16) * (1.0 / 65536.0);
}
float4 ovChance(int x, uint seed) { return ovChance(x, 0, seed); }

uint4 ovCorners(float2 cell, uint seed) {
  uint x = (uint)(int)cell.x, y = (uint)(int)cell.y;
  return ovStir((x + uint4(0, 1, 0, 1)) * 0x1D8AF5A3u + (y + uint4(0, 0, 1, 1)) * 0x6F4F2A35u + seed);
}
float ovBetween(float4 corner, float2 f) {
  f = f * f * f * (f * (f * 6 - 15) + 10);
  float2 r = lerp(corner.xz, corner.yw, f.x);
  return lerp(r.x, r.y, f.y);
}

// Smooth noise about 0, seldom beyond -1..1.
float ovNoise(float2 p, uint seed) {
  float2 cell = floor(p), f = p - cell;
  uint4 h = ovCorners(cell, seed);
  float4 gx = (h & 0xFFFFu) * (2.0 / 65535.0) - 1, gy = (h >> 16) * (2.0 / 65535.0) - 1;
  return ovBetween(gx * (f.x - float4(0, 1, 0, 1)) + gy * (f.y - float4(0, 0, 1, 1)), f) * 1.7;
}

// The same noise as it changes with time without going anywhere: every slope turns at its own pace.
float ovTurning(float2 p, float time, uint seed) {
  float2 cell = floor(p), f = p - cell;
  uint4 h = ovCorners(cell, seed);
  float4 angle = (h & 0xFFFFu) * (6.2831853 / 65535.0), pace = (h >> 16) * (1.6 / 65535.0) - 0.8, gx, gy;
  sincos(angle + time * (pace + (pace < 0 ? -0.4 : 0.4)), gy, gx);
  return ovBetween(gx * (f.x - float4(0, 1, 0, 1)) + gy * (f.y - float4(0, 0, 1, 1)), f) * 1.4;
}

// Noise of several sizes; each is turned against the last, so that no grid shows.
static const float2x2 ovTurn = float2x2(0.788, 0.616, -0.616, 0.788);
float ovCloud(float2 p, uint seed, int sizes) {
  float sum = 0, part = 0.55;
  [loop] for (int i = 0; i < sizes; ++i) {
    sum += part * ovNoise(p, seed + (uint)i * 0x4D2C6DFDu);
    part *= 0.5;
    p = mul(ovTurn, p) * 2.07 + 11.3;
  }
  return sum;
}

// Noise along a line, -1..1.
float ovSway(float x, uint seed) {
  float cell = floor(x), f = x - cell;
  float a = ovChance((int)cell, seed).x, b = ovChance((int)cell + 1, seed).x;
  return lerp(a, b, f * f * (3 - 2 * f)) * 2 - 1;
}

// The film's own pictures, 24 to a second of the layer's time.
int ovPicture(float time) { return (int)floor(time * 24 + 0.02); }

// --- Light and colour ---------------------------------------------------------------------------

float3 ovLinear(float3 c) { return pow(max(c, 0), 2.2); }
float3 ovShown(float3 c) { return pow(max(c, 0), 1 / 2.2); }

float3 ovLaid(float3 below, float3 colour, float cover, int blend) {
  if (blend == 0) return saturate(below + colour * cover);
  if (blend == 1) return 1 - (1 - below) * (1 - saturate(colour * cover));
  if (blend == 2) return below * lerp(1, colour, cover);
  return lerp(below, colour, cover);
}
// Light as it is shown: its colour, and how much it covers is how bright it is.
float3 ovLit(float3 below, float3 light, OvLayer l) {
  float cover = max(max(light.r, light.g), max(light.b, 0.0001));
  return ovLaid(below, light / cover, saturate(cover) * l.amount, l.blend);
}

// How much something is going on at a time (0..1): nothing for a while, then a spell of it. often 0..1.
float ovSpell(float time, float often, uint seed) {
  float a = ovSway(time * 0.55 + 3.7, seed) * 0.6 + ovSway(time * 1.93, seed + 0x51u) * 0.4;
  float from = lerp(0.78, -1.15, often);
  return smoothstep(from, from + 0.28, a);
}

// The side a light comes from: how far into the picture a point is (0..1 of the way across) and where along that side.
float2 ovFromSide(OvPlace at, float angle) {
  float2 into;
  sincos(angle, into.y, into.x);
  return float2(dot(at.p, into) / (2 * dot(abs(into), at.halfSize)) + 0.5, dot(at.p, float2(-into.y, into.x)));
}

// --- Film burn ----------------------------------------------------------------------------------
// a: size, heat, softness, unevenness   b: side (degrees), travel, flicker, jumps

float3 ovFilmBurn(float3 below, OvLayer l, OvPlace at) {
  float size = l.a.x * 0.01, heat = l.a.y * 0.01, soft = l.a.z * 0.01, uneven = l.a.w * 0.01;
  float travel = l.b.y * 0.01, flicker = l.b.z * 0.01, jumps = l.b.w * 0.01;
  int picture = ovPicture(l.time);
  float4 r = ovChance(picture, l.seed), r2 = ovChance(picture, l.seed + 77u);
  float jump = r.x < jumps * 0.85 ? 1 : 0;
  float2 side = ovFromSide(at, l.b.x * 0.0174533 + jump * (r.y - 0.5) * 1.1);
  float s = side.x, q = side.y;

  // It comes up fast and dies slowly.
  float shows = smoothstep(0, 0.32, l.through) * (1 - smoothstep(0.40, 1, l.through));
  shows = lerp(shows, sqrt(shows) * (0.35 + 0.9 * r.w), jump);
  if (jump > 0 && r2.x < 0.22) shows *= 0.15;

  float2 wide = float2(q, s * 1.3);
  float t = l.time * 1.6;
  float shape = ovTurning(wide * 1.15 + 3.1, t, l.seed + 1u) * 0.75 + ovTurning(wide * 2.9 + 7.7, t * 1.4, l.seed + 2u) * 0.28;
  // It runs out towards places along the side, the more uneven the more.
  float reach = size * (0.25 + 0.75 * shows) * 1.05;
  reach *= lerp(1, 1.25 * smoothstep(-0.45, 0.65, ovSway(q * 1.7 + t * 0.35, l.seed + 5u)), uneven * uneven * 0.85);
  float centre = travel * (l.through * 1.35 - 0.2);
  float d = abs(s - max(centre, 0)) - reach + shape * uneven * 0.45 * (0.35 + 0.65 * reach) + jump * (r.z - 0.5) * 0.5;
  // More of it in front of and behind the first, as far out of focus as each happens to be.
  float edge = 0.010 + soft * soft * 1.15, g = saturate(0.5 - d / (2 * edge)), more = 0;
  [branch] if (uneven > 0 && soft > 0.35 && jumps < 0.9) {
    [loop] for (int i = 0; i < 4; ++i) {
      float4 h = ovChance(i, l.seed + 91u), h2 = ovChance(i, l.seed + 92u);
      float2 middle = float2(max(centre, 0) + (h.x - 0.25) * (0.35 + size) + 0.12 * ovSway(t * 0.5 + h.w * 9, l.seed + 93u + i), (h.y - 0.5) * 1.5 + 0.22 * ovSway(t * 0.4 + h.z * 9, l.seed + 97u + i));
      float2 away = (float2(s, q) - middle) * float2(1.7, 0.45 + 0.7 * h2.x);
      float big = (0.12 + 0.34 * h.z) * (0.3 + size) * shows, blur = big * (0.18 + 1.2 * h2.y * (0.3 + soft));
      more = max(more, (1 - smoothstep(big - blur, big + blur, length(away) + 0.10 * shape)) * (0.40 + 0.60 * h2.z) * smoothstep(0.05, 0.22, big));
    }
  }
  // Some of the jumps are cut off along the side as well, at a rounded corner.
  if (jump > 0 && r2.z < 0.45) {
    float2 out2 = float2(d, (r2.w < 0.5 ? q : -q) - (r2.z * 1.4 - 0.25));
    d = min(max(out2.x, out2.y) + 0.03, 0) + length(max(out2 + 0.03, 0)) - 0.03;
  }

  // How much light falls on the film, in stops, and what the film makes of it: red first, then the others.
  g = saturate(0.5 - d / (2 * edge));
  g = g * g * (3 - 2 * g) * smoothstep(0, 0.12, size);
  g = 1 - (1 - g) * (1 - more * uneven * (1 - jump) * smoothstep(0.35, 0.60, soft));
  float inner = ovTurning(wide * float2(1.3, 1.0) - 5.3, t * 0.8, l.seed + 3u) + 0.45 * ovTurning(wide * 2.6 + 1.9, t * 1.1, l.seed + 4u);
  float stops = (1.5 + 9.0 * heat) * max(1 + uneven * (0.95 * inner - 0.12), 0.04) * shows;
  stops *= 1 + flicker * (r2.y - 0.5) * 0.9;
  float exposure = (exp2(g * stops) - 1) * (0.35 + 0.65 * g);
  exposure += 0.35 * shows * heat * exp(-max(d, 0) / (0.03 + 0.7 * edge));   // the glow within the film around it
  float3 colour = ovLinear(l.first);
  colour = colour / max(max(colour.r, colour.g), max(colour.b, 0.001)) + float3(0.004, 0.015, 0.016);   // no film keeps its colours wholly apart
  float grain = ovNoise(at.p * 610 + r.yz * 90, l.seed + 6u) * 0.07;
  float3 light = 1 - exp(-exposure * (1 + grain) * colour);
  light = ovShown(light) * lerp(1, l.second, smoothstep(0.45, 1, light.g));
  return ovLit(below, light * l.light, l);
}

// --- Light leak ---------------------------------------------------------------------------------
// a: size, strength, softness, side (degrees)   b: travel, breathing, glints, haze

float3 ovLightLeak(float3 below, OvLayer l, OvPlace at) {
  float size = l.a.x * 0.01, strength = l.a.y * 0.01, soft = l.a.z * 0.01;
  float travel = l.b.x * 0.01, breath = l.b.y * 0.01, glints = l.b.z * 0.01, haze = l.b.w * 0.01;
  float3 one = ovLinear(l.first), two = ovLinear(l.second);
  float t = l.time;
  float2 side = ovFromSide(at, l.a.w * 0.0174533);
  float across = travel * (l.through * 1.9 - 0.45);   // where the light has got to
  float comes = smoothstep(0, 0.1, l.through) * (1 - smoothstep(0.86, 1, l.through));

  // Light from the side itself, uneven along it, and then shapes far out of focus: discs, not clouds.
  float uneven = 1 + 0.55 * ovTurning(float2(side.y * 0.9, side.x * 0.5) + 2.3, t * 0.5, l.seed + 1u);
  float off = side.x - across, deep = 0.05 + 0.55 * size * uneven;
  off = off < 0 ? off * 0.45 : off;
  float fall = (sqrt(off * off + deep * deep * 0.10) - 0.32 * deep) / deep;
  float3 light = lerp(two, one, exp(-fall * 0.8)) * exp(-fall * 1.5) * 1.3 * smoothstep(0, 0.25, size);
  [loop] for (int i = 0; i < 5; ++i) {
    float4 r = ovChance(i, l.seed + 11u), r2 = ovChance(i, l.seed + 23u);
    float2 centre = float2(across + size * (r.x * 1.0 - 0.2), (r.y - 0.5) * 1.3);
    centre += float2(ovSway(t * (0.10 + 0.12 * r2.x), l.seed + 31u + i), ovSway(t * (0.09 + 0.13 * r2.y), l.seed + 41u + i)) * float2(0.10, 0.16);
    float2 to = (side - centre) * float2(1.6, 1);
    to = float2(to.x + to.y * (r2.z - 0.5) * 0.7, to.y * (0.7 + 0.6 * r2.w));
    float radius = (0.14 + 0.34 * r.z) * (0.45 + 0.75 * size), blur = radius * (0.10 + 1.15 * soft);
    float disc = 1 - smoothstep(radius - blur, radius + blur, length(to));
    float swell = 1 + breath * 1.1 * ovSway(t * (0.35 + 0.5 * r2.x) + 5 * r.w, l.seed + 53u + i);
    light += lerp(one, two, r.w) * disc * disc * max(swell, 0) * (0.25 + 0.75 * r2.y) * 0.9;
  }
  light *= 1 + breath * 0.45 * ovSway(t * 0.9, l.seed + 61u);
  light += haze * 0.22 * lerp(one, two, 0.5 + 0.4 * ovTurning(at.p * 0.8, t * 0.4, l.seed + 2u)) * (1 + breath * 0.5 * ovSway(t * 0.5, l.seed + 62u));

  // Glints: light that a glass edge has split, thin and slightly bent, each with its own time to show.
  [branch] if (glints > 0) {
    [loop] for (int g = 0; g < 4; ++g) {
      float4 r = ovChance(g, l.seed + 71u), r2 = ovChance(g, l.seed + 83u);
      float2 centre = float2(across + size * (0.1 + 0.7 * r.x), (r.y - 0.5) * 0.9) + 0.06 * float2(ovSway(t * 0.3, l.seed + 91u + g), ovSway(t * 0.24, l.seed + 95u + g));
      float2 to = (side - centre) * float2(1.6, 1), way;
      sincos(r.z * 2.4 - 0.4 + 0.25 * ovSway(t * 0.2, l.seed + 99u + g), way.y, way.x);
      float along = dot(to, way), wide = 0.003 + 0.010 * r2.x * r2.x + 0.007 * soft;
      float aside = dot(to, float2(-way.y, way.x)) + along * along * (r2.y - 0.5) * 1.3;
      float3 split = aside / wide + float3(-0.9, 0, 0.9) * (0.15 + 0.5 * r2.z);
      float shows = saturate(ovSway(t * (0.3 + 0.3 * r2.w) + 9 * r.w, l.seed + 103u + g) * 1.4 + 0.25);
      light += exp(-split * split) * exp(-along * along / (0.004 + 0.022 * r2.y)) * shows * glints * (0.35 + 0.65 * r.w) * lerp(1, one + 0.25, 0.5);
    }
  }
  // Bright light keeps its colour for long and then pales.
  light *= strength * strength * 4.5 * comes;
  float most = max(max(light.r, light.g), max(light.b, 0.0001)), shown = 1 - exp(-most);
  light = lerp(lerp(light / most, 1, 0.2 * shown * shown * shown) * shown, 1 - exp(-light), 0.5);
  return ovLit(below, ovShown(light) * l.light, l);
}

// --- Dust and scratches -------------------------------------------------------------------------
// a: specks, hairs, scratches, size   b: softness, dark marks, flicker, gate weave

// A mark's edge: 1 within, 0 beyond.
float ovMark(float distance, float radius, float blur) { return 1 - smoothstep(radius - blur, radius + blur, distance); }

// Specks strewn over the picture, never more than one in a cell: x light ones, y dark ones.
float2 ovSpecks(float2 p, float cell, float many, float radius, float soft, float dark, float pixel, uint seed) {
  float4 throwOf = ovChance(3, seed);
  float2 turn;
  sincos(throwOf.z * 6.28, turn.y, turn.x);
  p = float2(dot(p, turn), dot(p, float2(-turn.y, turn.x))) / cell + throwOf.xy * 190;
  float2 at = floor(p), f = p - at;
  float4 r = ovChance((int)at.x, (int)at.y, seed + 5u);
  if (r.x >= many) return 0;
  float4 r2 = ovChance((int)at.x, (int)at.y, seed + 9u);
  float2 to = (f - 0.5 - (r.yz - 0.5) * 0.5) * cell;
  to = float2(to.x + to.y * (r2.x - 0.5) * 1.6, to.y * (0.55 + 0.45 * r2.y));
  float size = radius * (0.35 + 1.9 * r.w * r.w * r.w);
  float shape = length(to) * (1 + 0.55 * ovNoise(to / size * 0.8 + r2.xy * 40, seed));
  float blur = max(pixel * 0.7, size * (0.15 + soft * 1.1 * r2.z));
  float mark = ovMark(shape, size, blur) * (0.35 + 0.65 * r2.w) * min(size / (pixel * 0.7), 1);
  return frac(r2.x * 7.31 + r2.y) < dark ? float2(0, mark) : float2(mark, 0);
}

float3 ovDust(float3 below, OvLayer l, OvPlace at) {
  float specks = l.a.x * 0.01, hairs = l.a.y * 0.01, scratches = l.a.z * 0.01, size = l.a.w * 0.01;
  float soft = l.b.x * 0.01, dark = l.b.y * 0.01, flicker = l.b.z * 0.01, weave = l.b.w * 0.01;
  int picture = ovPicture(l.time);
  uint now = l.seed + (uint)picture * 0x2F6E2B1u;
  float t = picture / 24.0;
  float4 r = ovChance(picture, l.seed);
  float2 marks = 0;   // light, dark

  // Specks: another set on each film picture; some pictures are nearly clean, and they lie in drifts.
  [branch] if (specks > 0) {
    float many = specks * (0.12 + 1.5 * r.x * r.x) * saturate(0.45 + 1.3 * ovNoise(at.p * 1.3 + r.yz * 50, now));
    static const float3 kinds[3] = {float3(0.055, 0.0009, 0.50), float3(0.13, 0.0022, 0.42), float3(0.47, 0.0060, 0.36)};   // cell, radius, how many
    [loop] for (int k = 0; k < 3; ++k) marks += ovSpecks(at.p, kinds[k].x, many * kinds[k].z, kinds[k].y * size, soft, dark, at.pixel, now + 1u + k);
  }

  [branch] if (hairs > 0) {
    // Hairs that lie on a single picture.
    [loop] for (int i = 0; i < 3; ++i) {
      float4 h = ovChance(i, now + 21u), h2 = ovChance(i, now + 22u);
      if (h.x > hairs * 0.30) continue;
      float2 way, to = at.p - (h.yz - 0.5) * at.halfSize * 2;
      sincos(h.w * 6.28, way.y, way.x);
      to = float2(dot(to, way), dot(to, float2(-way.y, way.x))) / size;
      float reach = 0.02 + 0.07 * h2.x, k = (h2.y - 0.5) * 14, w = 30 + 50 * h2.z, wave = 0.004 * h2.w;
      float bend = k * to.x * to.x + wave * sin(to.x * w), slope = 2 * k * to.x + wave * w * cos(to.x * w);
      float off = abs(to.y - bend) / sqrt(1 + slope * slope) * size;
      float thin = 0.0008 * size * (0.6 + 0.7 * h2.z), blur = max(at.pixel * 0.7, thin * (0.4 + 2.5 * soft * h2.w));
      float mark = ovMark(off, thin, blur) * (1 - smoothstep(reach * 0.85, reach, abs(to.x))) * min(thin / (at.pixel * 0.5), 1) * (0.45 + 0.5 * h2.x);
      marks += frac(h2.z * 9.7 + h.w) < dark ? float2(0, mark) : float2(mark, 0);
    }
    // Hairs caught in the gate: they hang in from an edge for some seconds and quiver.
    [loop] for (int j = 0; j < 3; ++j) {
      float4 g = ovChance(j, l.seed + 31u);
      float stay = 2.2 + 4 * g.x;
      int turnOf = (int)floor(l.time / stay + g.y);
      float4 h = ovChance(j, turnOf, l.seed + 32u), h2 = ovChance(j, turnOf, l.seed + 33u);
      if (h.x > hairs * 0.75) continue;
      float2 near = h.y < 0.4 ? float2(at.p.x, at.halfSize.y - at.p.y) : h.y < 0.7 ? float2(at.p.x, at.halfSize.y + at.p.y)
                  : h.y < 0.85 ? float2(at.p.y, at.halfSize.x - at.p.x) : float2(at.p.y, at.halfSize.x + at.p.x);
      float from = (h.z - 0.5) * 2 * (h.y < 0.7 ? at.halfSize.x : at.halfSize.y), length1 = (0.04 + 0.16 * h.w * h.w) * size;
      float quiver = (0.05 + 0.10 * weave) * (ovSway(t * 11, l.seed + 35u + j) + 0.5 * (ovChance(picture, l.seed + 36u + j).x - 0.5));
      float deep = near.y / length1, k = (h2.x - 0.5) * 1.9, w = 3 + 5 * h2.y, wave = 0.10 * h2.z;
      float bend = ((h2.y - 0.5) * 1.2 + quiver) * deep + k * deep * deep + wave * sin(deep * w);
      float slope = (h2.y - 0.5) * 1.2 + quiver + 2 * k * deep + wave * w * cos(deep * w);
      float off = abs((near.x - from) / length1 - bend) / sqrt(1 + slope * slope) * length1;
      float thin = 0.0011 * size * (0.7 + 0.6 * h2.w), blur = max(at.pixel * 0.7, thin * (0.5 + 2.2 * soft));
      float mark = ovMark(off, thin * (1.15 - 0.6 * saturate(deep)), blur) * (1 - smoothstep(0.93, 1, deep)) * 0.85;
      marks += frac(h2.w * 7.7 + h.x * 3) < dark ? float2(0, mark) : float2(mark, 0);
    }
  }

  // Scratches run down the film: they stay for a while, tremble, and break off where the film is unhurt.
  [branch] if (scratches > 0) {
    [loop] for (int i = 0; i < 7; ++i) {
      float4 g = ovChance(i, l.seed + 41u);
      float stay = 0.25 + 3.5 * g.x * g.x;
      int turnOf = (int)floor(l.time / stay + g.y);
      float4 h = ovChance(i, turnOf, l.seed + 42u), h2 = ovChance(i, turnOf, l.seed + 43u);
      if (h.x > scratches * 0.8) continue;
      float x = (h.y - 0.5) * 2 * at.halfSize.x + (0.0012 + 0.004 * weave) * ovSway(t * 7, l.seed + 45u + i) + 0.007 * ovSway(t * 0.8 + at.p.y * (0.4 + 1.6 * h2.z), l.seed + 55u + i);
      if (abs(at.p.x - x) > 0.02) continue;
      float whole = ovSway(at.p.y * (1.2 + 5 * h2.x * h2.x) + picture * (1.7 + h2.y), l.seed + 65u + i) + 0.35 * ovSway(at.p.y * 23 + picture * 5.1, l.seed + 85u + i);
      float thin = 0.0006 * size * (0.6 + 1.6 * h.w * h.w), blur = max(at.pixel * 0.7, thin * (0.4 + 1.8 * soft));
      float mark = ovMark(abs(at.p.x - x), thin, blur) * smoothstep(h2.z * 1.2 - 0.8, h2.z * 1.2 - 0.1, whole) * min(thin / (at.pixel * 0.5), 1);
      mark *= (0.18 + 0.6 * h2.w * h2.w) * (0.75 + 0.5 * ovChance(picture, l.seed + 75u + i).x);
      marks += h.z < dark ? float2(0, mark) : float2(mark, 0);
    }
  }

  marks = saturate(marks);
  float tremble = (r.w - 0.5) * 0.09 + ovSway(t * 2.3, l.seed + 81u) * 0.05;
  below = saturate(below * (1 + flicker * tremble * l.amount));
  below = lerp(below, l.second * l.light, marks.y * l.amount);
  return ovLaid(below, l.first * l.light, marks.x * l.amount, l.blend);
}

// --- Video tape ---------------------------------------------------------------------------------
// a: tracking bars, how often, noise, colour smear   b: wobble, dropouts, worn, lines

struct OvTape { float shift, snow, trouble; };   // shift: sideways, as a share of the width

OvTape ovTapeAt(float y, OvLayer l) {
  float tracking = l.a.x * 0.01, wobble = l.b.x * 0.01;
  int field = ovPicture(l.time);
  float t = l.time, line1 = floor(y * 480);
  OvTape o;
  o.trouble = ovSpell(t, l.a.y * 0.01, l.seed + 1u);
  o.snow = 0;
  float4 r = ovChance((int)line1, field, l.seed + 2u);
  float calm = ovSway(y * 2.6 + t * 1.3, l.seed + 3u) + 0.5 * ovSway(y * 9.3 - t * 2.4, l.seed + 4u);
  o.shift = wobble * (0.0022 * calm + 0.0010 * (r.x - 0.5));
  o.shift += wobble * o.trouble * (0.010 * ovSway(y * 31 + field * 3.1, l.seed + 5u) * ovSway(y * 2.3 + t * 4, l.seed + 6u) + 0.004 * (r.x - 0.5));
  o.shift += (0.25 + wobble) * exp(-y * 26) * (0.012 * ovSway(t * 3.7, l.seed + 7u) + 0.03 * o.trouble * ovSway(t * 9, l.seed + 8u));
  // Bars of lost tracking: each comes for its own time, at its own height, and rolls.
  [loop] for (int i = 0; i < 3; ++i) {
    float4 g = ovChance(i, l.seed + 11u);
    float stay = 0.9 + 2.6 * g.x, turnTime = t / stay + g.y;
    int turnOf = (int)floor(turnTime);
    float4 h = ovChance(i, turnOf, l.seed + 12u), h2 = ovChance(i, turnOf, l.seed + 13u);
    if (h.x > tracking * (0.25 + 0.85 * o.trouble)) continue;
    float middle = h.y + (turnTime - turnOf - 0.5) * (h.z - 0.5) * 1.5, tall = 0.010 + 0.055 * h.w * h.w * (0.5 + tracking);
    float within = 1 - smoothstep(tall * 0.35, tall, abs(y - middle) + tall * 1.1 * (r.y - 0.5) * r.w);
    o.shift += within * (0.010 + 0.045 * h2.x) * (h2.y < 0.5 ? -1 : 1) * (0.7 + 0.6 * ovSway(y * 60 + field * 1.7, l.seed + 14u));
    o.snow = max(o.snow, within * (0.35 + 0.65 * tracking));
  }
  // The last lines, where the heads change over.
  float last = smoothstep(0.978, 0.985, y + 0.002 * ovSway(t * 6, l.seed + 9u));
  o.shift += last * (0.25 + wobble) * (0.05 + 0.05 * ovSway(y * 90 + field * 2.3, l.seed + 10u));
  o.snow = max(o.snow, last * (0.15 + 0.5 * l.a.z * 0.01));
  return o;
}

// Dashes on a line of the tape, each with a head and a tail to the right.
float ovDashes(float2 uv, float lines, float cells, float many, int field, uint seed) {
  float y = floor(uv.y * lines);
  float x = uv.x * cells + ovChance((int)y, field, seed).x * 7;
  float4 r = ovChance((int)floor(x), (int)y, seed + 1u + (uint)field * 0x1D3u);
  if (r.x >= many) return 0;
  float from = r.y * 0.6, along = (frac(x) - from) / (0.03 + (1 - from) * r.z * r.z);
  return along < 0 || along > 1 ? 0 : (1 - along * along) * (0.4 + 0.6 * r.w);
}

float3 ovTape(float3 below, OvLayer l, OvPlace at, float2 cached) {
  float noise = l.a.z * 0.01, dropouts = l.b.y * 0.01, worn = l.b.z * 0.01, lines = l.b.w * 0.01;
  int field = ovPicture(l.time);
  uint now = l.seed + (uint)field * 0x35A7u;
  float snowAmt = cached.x, trouble = cached.y;
  float grey = dot(below, float3(0.30, 0.59, 0.11));
  // A bar of lost tracking is denser in some places along its lines than in others.
  snowAmt *= saturate(0.62 + 0.95 * ovNoise(float2(at.uv.x * 2.3 + ovChance((int)floor(at.uv.y * 160), field, l.seed + 24u).x * 1.6 + field * 3.7, at.uv.y * 21), l.seed + 28u));
  // A worn copy: paler, its darks lifted, its lights soft; no colour at all where the tracking is lost.
  float3 c = lerp(below, grey, saturate(0.30 * worn + 0.8 * snowAmt));
  c = lerp(c, 0.86 * c + float3(0.059, 0.055, 0.067) * l.light, worn);
  // Noise: fine and drawn out along the lines, and large pale stains of colour.
  float2 fine = float2(at.uv.x * 300 * at.halfSize.x, floor(at.uv.y * 480));
  float along = frac(fine.x);
  float4 r = ovChance((int)fine.x, (int)fine.y, now), r2 = ovChance((int)fine.x + 1, (int)fine.y, now);
  float speckle = lerp(r.x, r2.x, along * along * (3 - 2 * along)) - 0.5;
  float2 stain = float2(ovNoise(at.p * float2(5, 34) + field * 5.3, l.seed + 21u), ovNoise(at.p * float2(6, 41) - field * 3.7, l.seed + 22u));
  c += noise * l.light * (speckle * 0.20 * (1.15 - 0.6 * grey) + float3(1, -0.45, 0.1) * stain.x * 0.030 + float3(-0.1, -0.35, 1) * stain.y * 0.035);
  // Snow in the bars, and dashes where the tape's coat has gone.
  float snow = ovDashes(at.uv, 240, 9, 0.75 * snowAmt, field, l.seed + 23u) + ovDashes(at.uv, 480, 26, 0.55 * snowAmt, field, l.seed + 25u);
  snow += snowAmt * (r.z - 0.35) * 0.55;
  float gone = ovDashes(at.uv, 240, 3, dropouts * (0.006 + 0.030 * trouble), field, l.seed + 27u);
  c = saturate(c);
  float light = saturate(max(snow, gone * (0.65 + 0.7 * r.w)));
  c = lerp(c, 0.10 * l.light, 0.22 * snowAmt);
  float3 white = float3(0.88, 0.90, 0.92) * l.light;
  c = ovLaid(c, white, light * 0.85, l.blend);
  // The lines of the screen, as long as the picture has room for them.
  float tall = 2 * at.halfSize.y / (240 * at.pixel);   // pixels to a line
  float line1 = 0.5 + 0.5 * cos(at.uv.y * 240 * 6.2831853);
  c *= 1 - lines * 0.38 * line1 * saturate((tall - 2.2) / 1.6);
  return lerp(below, saturate(c), l.amount);
}

// --- Glitch -------------------------------------------------------------------------------------
// a: tearing, blocks, colour split, streaks   b: broken bands, band height, how often, changes a second

struct OvGlitch { float2 uv; float split, broken, strength; float4 block; int step1; };

// Bands of uneven height: which one a height lies in.
int ovBand(float y, float many, uint seed) {
  y = (y + 0.16 * ovSway(y * 2.3, seed) + 3) * many;
  int cell = (int)floor(y);
  return y - cell < 0.1 + 0.8 * ovChance(cell, seed + 1u).x ? cell - 1 : cell;
}

OvGlitch ovGlitchAt(OvPlace at, OvLayer l) {
  float tear = l.a.x * 0.01, blocks = l.a.y * 0.01, brokenBands = l.b.x * 0.01, tall = l.b.y * 0.01, often = l.b.z * 0.01;
  OvGlitch o;
  o.step1 = (int)floor(l.time * l.b.w + 0.02);
  uint now = l.seed + (uint)o.step1 * 0x6A09E5u;
  float4 r = ovChance(o.step1, l.seed + 1u);
  // Now and then nothing breaks; now and then a state stays for another step.
  float spell = ovSpell(l.time * 1.7, often, l.seed + 2u);
  if (often > 0) spell = max(spell, saturate(1.3 - l.time * 4));   // it breaks as it begins
  o.strength = r.x < 0.15 + 0.85 * often || (o.step1 == 0 && often > 0) ? spell * (0.25 + 0.75 * r.y) : 0;
  o.uv = at.uv;
  o.split = l.a.z * 0.01 * o.strength * (r.z < 0.5 ? -1 : 1) * (0.3 + r.w);
  o.broken = 0;
  o.block = 0;
  if (o.strength <= 0) return o;
  float many = lerp(3.4, 0.7, tall);
  float zone = smoothstep(-0.35, 0.55, ovSway(at.uv.y * 2.7 + r.w * 50, now + 3u));   // they gather in one or two places
  [loop] for (int i = 0; i < 3; ++i) {
    int band = ovBand(at.uv.y, many * (i == 0 ? 2.5 : i == 1 ? 9 : 34), now + (uint)i * 7u);
    float4 b = ovChance(band, i, now + 31u);
    if (b.x > (i == 0 ? 0.30 : (i == 1 ? 0.42 : 0.34) * zone) * (0.4 + o.strength)) continue;
    float far = (b.y - 0.5) * 2;
    o.uv.x += tear * o.strength * far * abs(far) * (i == 0 ? 0.10 : i == 1 ? 0.26 : 0.34);
    o.split += l.a.z * 0.01 * (b.z - 0.5) * 1.6 * o.strength;
    if (i > 0 && b.w < brokenBands * 0.75) o.broken = 0.35 + 0.65 * b.z;
  }
  // Blocks: a row of them is lost from one place on, as in a damaged file.
  [branch] if (blocks > 0) {
    float2 size = 32.0 / 1080;
    float2 where = at.p / size + 400;
    int row = (int)floor(where.y);
    float4 b = ovChance(row, now + 41u);
    float gather = 0.5 + 0.5 * ovSway(row * 0.21 + r.x * 60, now + 42u);
    if (b.x < blocks * (0.3 + o.strength) * gather * gather * 1.9) {
      float from = (b.y * 1.2 - 0.2), to = from + 0.05 + 0.7 * b.z * b.z * (0.4 + blocks);
      int2 cell = (int2)floor(where);
      float4 c = ovChance(cell.x, cell.y, now + 43u);
      if (at.uv.x > from && at.uv.x < to && c.x < 0.88) {
        float2 inside = frac(where);
        o.block = float4(1, c.y - 0.5, c.z - 0.5, b.w - 0.5);
        float2 step2 = b.w < 0.5 ? 0.25 : 0.125;
        float2 held = c.w < 0.55 ? floor(inside / step2) * step2 - inside : 0;
        float2 whole = at.halfSize * 2;
        o.uv += held * size / whole + float2((b.w - 0.5) * 0.5, (c.y < 0.3 ? (b.z - 0.5) * 0.12 : 0));
      }
    }
  }
  if (o.broken > 0) o.uv.x = 0.5 + (o.uv.x - 0.5) * 0.02 + (r.y - 0.5) * 0.7;
  o.uv.x = frac(o.uv.x + 4);
  o.uv.y = saturate(o.uv.y);
  return o;
}

float3 ovGlitch(float3 below, OvLayer l, OvPlace at, float4 cachedBlock, float cachedBroken) {
  float streaks = l.a.w * 0.01;
  int step1 = (int)floor(l.time * l.b.w + 0.02);
  float3 c = below;
  uint now = l.seed + (uint)step1 * 0x6A09E5u;
  // A lost block keeps wrong colours.
  if (cachedBlock.x > 0) c = saturate(c * (1 + cachedBlock.w * 0.7) + l.light * (float3(1, -0.5, -0.4) * cachedBlock.y * 0.13 + float3(-0.4, -0.5, 1) * cachedBlock.z * 0.16));
  // A broken band: its lines are dashes, with one or two of the colours missing.
  [branch] if (cachedBroken > 0) {
    float row = floor(at.uv.y * 540);
    float4 r = ovChance((int)row, now + 61u), g = ovChance((int)floor(row / 5), now + 62u);
    float cellAt = at.uv.x * (3 + 9 * g.y) + g.x * 9;
    float4 piece = ovChance((int)floor(cellAt), (int)floor(row / 5), now + 63u);
    float grey = lerp(dot(c, float3(0.30, 0.59, 0.11)), (0.25 + 0.5 * piece.y) * l.light, 0.45);
    float dash = ovChance((int)floor(at.uv.x * (piece.z < 0.4 ? 480 : 90)), piece.w < 0.5 ? 0 : (int)row, now + 64u + (uint)(piece.z * 5)).x;
    float3 line1 = grey * (0.80 + 0.35 * r.y);
    if (piece.x < 0.45 && dash < 0.42) line1 *= 0.25;
    if (r.x < 0.11) line1 = line1 * 0.5 + 0.55 * l.light * float3(g.w < 0.5, frac(g.w * 3.7) < 0.5, frac(g.w * 7.9) < 0.6);   // one line in nine keeps a colour
    c = lerp(c, line1, saturate(0.30 + 0.7 * cachedBroken));
  }
  // Streaks of a bad signal: each lives for a moment, near where others are, bright at its head.
  float3 light = 0;
  [branch] if (streaks > 0) {
    float many = streaks * (0.25 + 0.7 * ovSpell(l.time, l.b.z * 0.01, l.seed + 74u));
    int pic = ovPicture(l.time);
    [loop] for (int i = 0; i < 12; ++i) {
      float4 g = ovChance(i, l.seed + 71u);
      float stay = 0.10 + 0.75 * g.x * g.x, turnTime = l.time / stay + g.y;
      int turnOf = (int)floor(turnTime);
      float4 h = ovChance(i, turnOf, l.seed + 72u), h2 = ovChance(i, turnOf, l.seed + 73u);
      if (h.x > many) continue;
      float home = ovChance(i & 3, (int)floor(l.time * 0.45 + g.w), l.seed + 75u).x;
      float y = lerp(home, h.y, h.z * h.z) , age = turnTime - turnOf;
      float dy = abs(at.uv.y - y - (h2.x - 0.5) * 0.01 * age) * at.halfSize.y * 2, thin = 0.0011 + 0.0042 * h2.y * h2.y * h2.y;
      if (dy > 0.18) continue;
      float head = h2.z + (h2.w - 0.5) * 0.35 * age, along = (h2.w < 0.5 ? 1 : -1) * (at.uv.x - head), lasting = 0.08 + 0.8 * h.w;
      float tail = (along < 0 ? exp(along * 45) : exp(-along / lasting * 3.2)) * (0.65 + 0.9 * ovNoise(float2(at.uv.x * 7 + 13 * i, turnOf), l.seed + 77u));
      float lit = exp(-dy * dy / (thin * thin)) + 0.16 * exp(-dy / (thin * 6)) + 0.035 * exp(-dy / 0.035) * (1 - dy / 0.18);
      float flick = 0.55 + 0.45 * ovChance(pic, i, l.seed + 76u).x;
      light += lerp(l.first, l.second, h.z) * lit * tail * flick * sin(3.14159 * saturate(age));
    }
    light *= 0.9 + 0.8 * streaks;
    light += dot(light, 0.33) * dot(light, 0.33) * 0.5;   // the brightest go white
  }
  c = lerp(below, c, l.amount);
  float cover = saturate(max(light.r, max(light.g, light.b)));
  return ovLaid(c, light / max(max(light.r, max(light.g, light.b)), 0.0001) * l.light, cover * l.amount, l.blend == 3 ? 1 : l.blend);
}

// --- Waves --------------------------------------------------------------------------------------
// a: lines, bend, wave size, thickness   b: rainbow, colour change, angle, follow picture

float3 ovWaves(float3 below, OvLayer l, OvPlace at) {
  float lines = l.a.x, bend = l.a.y * 0.01, large = l.a.z * 0.01, thick = l.a.w * 0.01;
  float rainbow = l.b.x * 0.01, turn = l.b.y * 0.01, follow = l.b.w * 0.01, t = l.time;
  float2 way;
  sincos(l.b.z * 0.0174533, way.y, way.x);
  float2 p = float2(dot(at.p, way), dot(at.p, float2(-way.y, way.x)));
  float2 q = p * lerp(5.0, 0.9, large);
  float2 drift = float2(ovTurning(q * float2(0.7, 0.55), t * 0.7, l.seed + 1u), ovTurning(q * float2(0.6, 0.8) + 9.1, t * 0.6, l.seed + 2u));
  float shape = ovTurning(q + drift * 0.9, t * 0.9, l.seed + 3u) + 0.4 * ovTurning(q * float2(3.1, 1.7) + drift * 1.6 + 5, t * 1.3, l.seed + 4u);
  float grey = dot(below, float3(0.30, 0.59, 0.11));
  float phase = p.y * lines + shape * bend * bend * 0.16 * lines * lerp(0.35, 1, large) + shape * bend * 2.0 - follow * grey * 7 + t * 0.35;
  float across = abs(frac(phase) - 0.5) * 2;   // 0 in the middle of a line, 1 halfway to the next
  float width = saturate(thick + 0.22 * ovTurning(q * 1.4 + 20, t * 0.8, l.seed + 5u) * (1 - abs(2 * thick - 1)));
  // Here and there a second set crosses them and breaks them into dashes.
  float crossed = 0.5 + 0.5 * cos(6.2831853 * (p.x * lines * 0.45 + shape * bend * 3 + drift.y * 2 - t * 0.2));
  width = lerp(width, width * (0.15 + 1.5 * crossed), (0.8 - 0.6 * large) * smoothstep(0.05, 0.45, ovTurning(q * 0.9 + 31, t * 0.5, l.seed + 7u)));
  // They gather in places and leave others calm; the thicker they are the less.
  float there = smoothstep(-0.42, 0.22, ovTurning(q * 0.6 + 47, t * 0.4, l.seed + 8u) + 1.7 * (thick - 0.45));
  width *= 0.35 + 0.65 * there;
  float edge = max(0.18, lines * at.pixel * (1.6 + 2.5 * bend));
  float line1 = 1 - smoothstep(width - edge, width + edge, across);
  line1 = lerp(line1, width, saturate(edge - 0.8));   // finer than the picture can show: an even tone
  float hue = 0.35 * shape + 0.30 * p.x + 0.22 * p.y + 0.5 * drift.x + turn * t * 0.35 + ovChance(5, l.seed).x + 0.12 * (frac(phase) - 0.5);
  float3 many = 0.5 + 0.5 * cos(6.2831853 * (hue + float3(0, 0.36, 0.67)));
  many = lerp(many, many * many * (3 - 2 * many), 0.35);
  many = lerp(many, 1, 0.16) * 0.92;
  float3 pair = lerp(l.first, l.second, 0.5 - 0.5 * cos(6.2831853 * hue));
  float3 colour = lerp(pair, many, rainbow);
  float middle = dot(colour, 0.3333);   // halfway between the two would be grey
  colour = saturate(middle + (colour - middle) * (1 + 3 * rainbow * (1 - rainbow)));
  float lit = line1 * there * (0.75 + 0.35 * ovTurning(q * 0.8 - 4, t * 0.5, l.seed + 6u));
  colour = colour + 0.25 * pow(saturate(line1), 6) * (1 - across) * rainbow;
  return ovLaid(below, saturate(colour) * l.light, saturate(lit) * l.amount, l.blend);
}

// --- Ink ----------------------------------------------------------------------------------------
// a: uncover, size, across, down   b: drops, fingers, islands, softness

float3 ovInk(float3 below, OvLayer l, OvPlace at) {
  float size = l.a.y * 0.01, fingers = l.b.y * 0.01, islands = l.b.z * 0.01, soft = l.b.w * 0.01;
  float2 start = (l.a.zw * 0.01 - 0.5) * at.halfSize * 2;
  int drops = (int)(l.b.x + 0.5);
  float2 p = at.p + 0.030 * float2(ovNoise(at.p * 3.1, l.seed + 1u), ovNoise(at.p * 3.3 + 7, l.seed + 2u));
  float farthest = length(at.halfSize + abs(start));
  float best = -10;
  float2 to = 0;
  float reachOf = 1;
  [loop] for (int i = 0; i < drops; ++i) {
    float4 r = ovChance(i, l.seed + 11u), r2 = ovChance(i, l.seed + 12u);
    float2 centre = start + (i == 0 ? 0 : (r.xy - 0.5) * at.halfSize * 1.7);
    float late = i == 0 ? 0 : 0.45 * r.z, age = saturate((l.through - late) / (1 - late));
    float grown = 1 - pow(1 - age, lerp(2.8, 1.5, size));
    grown = 0.85 * grown + 0.15 * age;
    float full = i == 0 ? lerp(0.10, farthest + 0.32, size * size) : lerp(0.03, 0.45, size) * (0.3 + r2.x) + (size > 0.999 ? farthest : 0);
    float inside = age > 0 ? full * grown - length(p - centre) : -10;
    if (inside > best) { best = inside; to = p - centre; reachOf = full * grown; }
  }
  // Fingers: tongues of several sizes that run away from the drop's middle; each grows and ends for itself.
  float away = length(to) + 0.0001, turnOf = atan2(to.y, to.x);
  float2 dir = to / away;
  float2 polar = float2(turnOf * (1 / 6.2831853), log(away * 6 + 0.25));
  polar += float2(0.016, 0.12) * ovNoise(at.p * 6, l.seed + 3u) + float2(0.0045, 0.05) * ovNoise(at.p * 19, l.seed + 4u);
  static const uint around[4] = {7, 17, 41, 101};
  static const float tall[4] = {0.50, 0.44, 0.34, 0.20}, often[4] = {1.2, 1.6, 2.4, 3.8};
  float shape = 0;
  [loop] for (int k = 0; k < 4; ++k) {
    float2 q = float2(polar.x * around[k], polar.y * often[k]);
    float2 cell = floor(q), f = q - cell;
    int x = (int)((uint)(cell.x + 2 * around[k]) % around[k]);
    float a = ovChance(x, (int)cell.y, l.seed + 21u + k).x, b = ovChance(x, (int)cell.y + 1, l.seed + 21u + k).x;
    float v = lerp(a, b, f.y * f.y * (3 - 2 * f.y)), round1 = 1 - abs(2 * f.x - 1);
    shape += tall[k] * v * v * 1.6 * round1 * round1 * (3 - 2 * round1);
  }
  // It soaks in: its outline creeps along the grain of what it lies on, in every size.
  float creep = ovCloud(at.p * 9 + 3.7, l.seed + 31u, 6);
  float wide = min(0.03 + reachOf * 0.35, 0.22);
  float edge = best + wide * fingers * (1.15 * shape - 0.95) + (0.006 + wide * (0.10 + 0.30 * fingers)) * creep - 0.02;
  // Islands ahead of the ink and gaps within it, drawn out the way it runs.
  float spots = ovNoise(polar * float2(43, 6.5) + 0.7 * ovNoise(at.p * 23, l.seed + 42u), l.seed + 41u) + 0.8 * ovNoise(at.p * 37, l.seed + 43u);
  float near = exp(-abs(edge) / (0.015 + 0.10 * islands)) * smoothstep(0, 0.08, reachOf);
  edge += islands * near * (edge < 0 ? 0.20 * max(spots - 0.34, 0) : -0.36 * max(-spots - 0.30, 0));
  float blur = max(at.pixel * 0.8, 0.0009 + 0.09 * soft * soft);
  float ink = best < -5 ? 0 : smoothstep(-blur, blur, edge);
  // Ahead of it what it lies on is wet, unevenly far, and the ink pales out there.
  float wet = (0.010 + 0.13 * soft) * (0.35 + 0.65 * smoothstep(-0.5, 0.5, ovNoise(at.p * 7, l.seed + 32u) + 0.6 * creep)) * smoothstep(0, 0.10, reachOf);
  float ahead = best < -5 ? 0 : saturate(1 + edge / wet), thin1 = ahead * ahead * (0.45 + 0.25 * ahead) + 0.12 * smoothstep(0, 0.4, ahead);
  ink += (1 - ink) * thin1;
  float3 colour = lerp(l.first, l.second, exp(-max(edge, 0) / 0.012));
  float cover = l.a.x > 0.5 ? 1 - ink : ink;
  if (l.a.x > 0.5) colour = lerp(l.first, l.second, exp(-max(-edge, 0) / 0.012));
  return ovLaid(below, colour * l.light, cover * l.amount, l.blend);
}

// --- Paper --------------------------------------------------------------------------------------
// a: folds, creases, light, wear   b: torn edge, photocopy, fibres, new sheets a second

// A crumpled sheet: one crease after another is folded into it, so each breaks where it meets an earlier one. x: how it
// lies to the light beside them, one side of a crease bright and the other dark; y: the creases themselves.
float2 ovCrumpled(float2 p, float2 from, uint seed) {
  float2 o = 0, q = p, middle = 0;
  [loop] for (int i = 0; i < 11; ++i) {
    float4 r = ovChance(i, seed);
    float size = 0.62 * exp2(-0.30 * i), side;
    float2 way;
    sincos(r.x * 3.14159 + 1.9 * i, way.y, way.x);
    float d = dot(q - middle, way) - (r.y - 0.5) * size;
    float strong = smoothstep(-0.25, 0.45, ovNoise(p * (1.6 + 0.35 * i) + 5.1 * i, seed + 20u + i)) * (0.35 + 0.65 * r.z);
    side = d < 0 ? -1 : 1;
    o.x += 0.17 * strong * dot(from, way) * side * exp(-abs(d) / (size * (0.08 + 0.35 * r.w)));
    o.y = max(o.y, strong * exp(-d * d / 0.0000016));
    if (d < 0) { q -= 2 * d * way; from -= 2 * dot(from, way) * way; }
    middle += way * size * 0.45;
  }
  return o;
}

float3 ovPaper(float3 below, OvLayer l, OvPlace at) {
  int folds = (int)(l.a.x + 0.5);
  float creases = l.a.y * 0.01, shine = l.a.z * 0.01, wear = l.a.w * 0.01;
  float torn = l.b.x * 0.01, copy = l.b.y * 0.01, fibre = l.b.z * 0.01;
  int sheet = l.b.w > 0 ? (int)floor(l.time * l.b.w + 0.02) : 0;
  uint seed = l.seed + (uint)sheet * 0x1F83D9u;
  float2 p = at.p + 0.010 * float2(ovNoise(at.p * 5, seed + 1u), ovNoise(at.p * 5 + 3, seed + 2u)) + 0.0010 * ovNoise(at.p * 75, seed + 3u) * float2(1, -1);
  float4 any = ovChance(1, seed + 5u);
  float2 from = normalize(float2(-0.8 + 0.5 * any.x, -0.7));   // where the light comes from
  float rough = ovCloud(at.p * 24, seed + 6u, 3);

  float light = 0, bare = 0;   // light: brighter or darker than the flat sheet; bare: where the print has come off
  static const float3 places[6] = {float3(1, 0, 0), float3(0, 1, 0), float3(1, 0, -0.5), float3(1, 0, 0.5), float3(0, 1, -0.5), float3(0, 1, 0.5)};
  [loop] for (int i = 0; i < folds; ++i) {
    float4 r = ovChance(i, seed + 11u);
    float2 across = places[i].xy + (r.x - 0.5) * 0.02 * places[i].yx;
    float d = dot(p, across) - (places[i].z + (r.y - 0.5) * 0.03) * dot(at.halfSize, places[i].xy);
    float up = r.z < 0.5 ? -1 : 1, lit = dot(from, places[i].xy) * up;
    light += 0.16 * lit * (d > 0 ? 1 : -1) * exp(-abs(d) / (0.10 + 0.12 * r.w));
    light += 0.22 * (0.8 + 1.2 * rough) * exp(-d * d / 0.0000040) - 0.18 * exp(-(d - 0.0035) * (d - 0.0035) / 0.0000060);
    bare = max(bare, wear * (0.55 + 0.45 * r.w) * exp(-abs(d) / (0.0016 + 0.0075 * wear)) * (1 + 1.4 * rough));
  }
  // Crumpled: creases that meet, and some long ones across them.
  int many = 0;
  [branch] if (creases > 0) {
    float2 lies = ovCrumpled(p, from, seed + 61u);
    light += sqrt(creases) * (lies.x + 0.10 * lies.y * (0.5 + 1.5 * rough));
    bare = max(bare, creases * wear * lies.y * (0.7 + 1.5 * rough));
    many = 2 + (int)(5 * creases);
  }
  [loop] for (int k = 0; k < many; ++k) {
    float4 r = ovChance(k, seed + 21u);
    float2 to = p - (r.xy - 0.5) * at.halfSize * 2.2, way;
    float reach = k < 4 ? 0.30 + 0.70 * r.w : 0.06 + 0.34 * r.w * r.w, along;
    if (dot(to, to) >= reach * reach) continue;
    float4 r2 = ovChance(k, seed + 22u);
    sincos(r.z * 3.14159, way.y, way.x);
    along = dot(to, way) / reach;
    float ends = (1 - along * along) * (1 - along * along);
    float d = dot(to, float2(-way.y, way.x)) + reach * ((r2.x - 0.5) * 0.35 * along * along + 0.05 * ovSway(along * 3.1 + r2.y * 9, seed + 23u + k));
    float lit = dot(from, float2(-way.y, way.x)) * (r2.y < 0.5 ? -1 : 1), strong = sqrt(creases) * (0.45 + 0.85 * r2.z);
    light += strong * 0.13 * lit * clamp(d / (at.pixel + 0.004), -1, 1) * exp(-abs(d) / (reach * (0.05 + 0.22 * r2.w))) * ends;
    float thin = 0.0010 + 0.0012 * r2.w, ridge = exp(-d * d / (thin * thin));
    light += strong * ends * (0.12 * ridge * (0.7 + 1.5 * rough) - 0.07 * exp(-(d - 2 * thin) * (d - 2 * thin) / (thin * thin)));
    bare = max(bare, strong * wear * ends * exp(-abs(d) / (0.0012 + 0.0040 * wear)) * (0.7 + 1.5 * rough));
  }
  light *= 2 * shine;
  float fine = ovNoise(at.p * float2(210, 330), seed + 31u) * 0.5 + ovNoise(at.p * 700, seed + 32u) * 0.4;
  float grain = fibre * (0.055 * fine + 0.035 * rough);
  bare = smoothstep(0.30, 0.62, bare);

  // A bad copy: dirt from the glass in drifts and streaks, toner dust, and spots where none has stuck.
  float ink = 0;
  [branch] if (copy > 0) {
    float broad = ovCloud(at.p * float2(1.1, 2.3) + any.xy * 9, seed + 41u, 4), spots = ovCloud(at.p * 38, seed + 43u, 4);
    float2 pulled = at.p * float2(2.3, 23) + 1.6 * broad;
    float streak = 0.6 * ovNoise(pulled, seed + 42u) + 0.4 * ovNoise(pulled * float2(2.2, 3.1), seed + 47u);
    float border = 1 - min(at.halfSize.x - abs(at.p.x), at.halfSize.y - abs(at.p.y)) / 0.5;
    float dirt = broad * 0.85 + 0.26 * streak + 0.50 * spots + 0.28 * border * border - lerp(1.05, 0.14, copy);
    ink = smoothstep(0, 0.05 + at.pixel * 12, dirt) * (0.82 + 0.3 * streak);
    [loop] for (int s = 0; s < 2; ++s) ink = max(ink, ovSpecks(at.p, s ? 0.15 : 0.045, (s ? 0.35 : 0.5) * copy, s ? 0.0030 : 0.0012, 0.1, 1, at.pixel, seed + 44u + s).y);
    ink = max(ink, 0.35 * copy * smoothstep(0.55, 0.8, ovNoise(float2(at.p.x * 23, at.p.y * 0.4), seed + 46u)));
    float missing = spots * 0.6 + streak * 0.45 + broad * -0.4 - lerp(1.0, 0.30, copy);
    bare = max(bare, 0.8 * smoothstep(0, 0.08, missing));
  }

  float3 white = l.first * l.light, black = l.second * l.light;
  float3 c;
  float shade = saturate(1 + min(light, 0) + min(grain, 0) * 2);
  float glow = max(light, 0) + max(grain, 0);
  if (l.blend == 3) {
    c = saturate(white * (shade - 0.04 + 0.35 * glow));
    c = lerp(c, black, saturate(ink));
    c = lerp(below, c, l.amount);
  } else if (l.blend == 2) {
    float grey = dot(below, float3(0.30, 0.59, 0.11));   // a copy has only greys, and hard ones
    c = lerp(below, smoothstep(0.10, 0.88, grey), saturate(copy * 1.5) * 0.85 * l.amount);
    // The picture is printed on the sheet: a dark one gives it its tint and leaves it about as bright.
    float3 sheetOf = l.first + max(0, 0.90 - max(l.first.r, max(l.first.g, l.first.b)));
    c *= lerp(1, sheetOf * shade, l.amount);
    c = lerp(c, black, saturate(ink) * l.amount);
    c = 1 - (1 - c) * (1 - saturate(white * glow * 0.55) * l.amount);
    c = lerp(c, saturate(white * (shade - 0.03 + 0.3 * glow)), saturate(bare) * l.amount);
  } else {
    float lit = saturate(glow * 0.9 + 0.75 * bare + 0.5 * max(rough - 0.5, 0) * fibre);
    c = ovLaid(below, white, lit * l.amount, l.blend);
  }

  // The torn edge: a sheet with a hole torn in it lies on the picture, its white core showing where it tore.
  float2 d = at.halfSize - abs(at.p);
  [branch] if (torn > 0 && min(d.x, d.y) < 0.36 * torn + 0.1) {
    float2 sideOf = sign(at.p);
    float4 r1 = ovChance((int)sideOf.x + 5, 1, seed + 51u), r2 = ovChance((int)sideOf.y + 5, 2, seed + 51u);
    float wavy1 = ovSway(at.p.y * 2.1 + sideOf.x * 9, seed + 52u) + 0.45 * ovSway(at.p.y * 7.3 + sideOf.x * 9, seed + 53u), wavy2 = ovSway(at.p.x * 1.7 + sideOf.y * 9, seed + 54u) + 0.45 * ovSway(at.p.x * 6.1 + sideOf.y * 9, seed + 55u);
    float small1 = 0.35 * ovCloud(at.p * 13, seed + 56u, 4);
    float2 reach = torn * float2(0.09 + 0.05 * r1.x + 0.045 * wavy1, 0.09 + 0.05 * r2.x + 0.045 * wavy2) + torn * 0.05 * small1;
    float2 in2 = d - reach;
    float open = min(in2.x, in2.y);   // above 0: within the hole
    float core = 0.004 + 0.016 * saturate(0.5 + 0.9 * ovCloud(at.p * 5, seed + 57u, 2)), fray = 0.004 * ovCloud(at.p * float2(70, 60), seed + 58u, 3);
    float cover = smoothstep(at.pixel, -at.pixel, open + fray), top = smoothstep(0.0015, -0.0015, open + core + fray * 0.6);
    float shadow = 0.55 * exp(-max(open, 0) / 0.016) * saturate((0.09 - open) * 40) * (1 - cover);
    c *= 1 - shadow * l.amount;
    float3 face = saturate(l.first * (0.93 + 0.5 * light + grain)) * l.light, torn1 = saturate(0.35 + 0.65 * l.first) * (0.94 + 0.10 * rough + 1.2 * grain - 0.10 * top) * l.light;
    c = lerp(c, lerp(torn1, face, top), cover * l.amount);
  }
  return saturate(c);
}

// --- Scope --------------------------------------------------------------------------------------
// a: size, softness, two lenses, reticle   b: around, sway, glass, magnify
//
// The glass sits in a tube that is out of focus, and past the tube the scene goes on, blurred and darker. The reticle is lit
// and stands in the middle: a dot, a horseshoe open to below, and short bars for the drop under it.

static const float ovTube = 1.17;   // where the tube ends, in radii of the glass

// x: how far out in the glass a point is (1 at its rim), yz: from the middle of the view, w: the glass's radius.
float4 ovScopeAt(OvPlace at, OvLayer l) {
  float sway = l.b.y * 0.01, t = l.time;
  float2 to = at.p - sway * 0.035 * float2(ovSway(t * 0.55, l.seed + 1u) + 0.35 * ovSway(t * 1.9, l.seed + 2u), ovSway(t * 0.48, l.seed + 3u) + 0.35 * ovSway(t * 2.2, l.seed + 4u));
  float radius = l.a.x * 0.005;
  float far = length(to);
  if (l.a.z > 0.5) {
    radius *= 0.86;
    far = length(float2(abs(to.x) - radius * 0.78, to.y));
  }
  return float4(far / radius, to, radius);
}
// How far out of focus what lies past the tube is, as a share of the picture's smaller side.
float ovScopeBlur(OvLayer l) { return (0.004 + 0.020 * l.a.y * 0.01) * l.amount; }

// How much of a point the lit marks cover (x), and of the light about them (y). `to` in radii of the glass.
float2 ovReticle(float2 to, float size, float blur) {
  float2 q = to / size;
  blur /= size;
  float away = length(q), thin = 0.0062 / size;   // as thin however large the marks are
  float cover = ovMark(away, 0.0135 / size, blur), nearest = away - 0.0135 / size;
  // The horseshoe, its ends thinner.
  float turn = atan2(q.x, -q.y) / 3.1415927;   // 0 at the top, 1 at the bottom, either way round
  float open = smoothstep(0.70, 0.66, abs(turn)), ring = abs(away - 0.30);
  cover = max(cover, ovMark(ring, thin * (1.25 - 0.5 * abs(turn)), blur) * open);
  nearest = min(nearest, ring + 0.2 * (1 - open));
  // The drop: four bars, each narrower than the one above.
  [unroll] for (int i = 0; i < 4; ++i) {
    float2 off = abs(q - float2(0, 0.43 + 0.135 * i + 0.012 * i * i)) - float2(0.105 - 0.021 * i, 0);
    float bar = length(max(off, 0));
    cover = max(cover, ovMark(bar, thin * 0.72, blur));
    nearest = min(nearest, bar);
  }
  return float2(cover, exp(-max(nearest, 0) * size / 0.022));
}

float3 ovScope(float3 below, OvLayer l, OvPlace at, float4 s) {
  float soft = l.a.y * 0.01, reticle = l.a.w * 0.01, around = l.b.x * 0.01, glass = l.b.z * 0.01;
  float3 c = below;
  float2 up = s.yz / max(length(s.yz), 0.0001);
  // Near its rim the glass gives less light, more on the side the eye has moved away from.
  float2 eye = l.b.y * 0.0009 * float2(ovSway(l.time * 0.55 + 0.4, l.seed + 1u), ovSway(l.time * 0.48 + 0.4, l.seed + 3u));
  // Two views that meet have no rim between them.
  float rim = smoothstep(l.a.z > 0.5 ? 0.82 : 0.55, 1.02, s.x + dot(up, eye) * smoothstep(0.3, 1.0, s.x));
  c *= 1 - (0.25 + 0.75 * glass) * rim * rim;
  // Its coat catches a little violet above and green below.
  float coat = l.light * glass * smoothstep(0.80, 0.97, s.x) * smoothstep(1.0, 0.97, s.x);
  c = saturate(c + coat * (0.10 * float3(0.55, 0.30, 1.0) * pow(saturate(-up.y * 0.8 - up.x * 0.6), 4) + 0.05 * float3(0.30, 1.0, 0.55) * pow(saturate(up.y * 0.8 + up.x * 0.6), 4)));
  [branch] if (reticle > 0 && s.x < 1) {
    float2 lit = ovReticle(s.yz / s.w, 0.45 + 1.1 * reticle, max(at.pixel / s.w * 0.75, 0.0012));
    c = saturate(c + l.second * l.light * lit.y * 0.22);
    c = lerp(c, saturate(l.second * 1.05 + 0.10 * lit.x) * l.light, lit.x * 0.96);
  }
  // The tube: dark inside, a lit bevel where it turns outward, then away from the light.
  float blur = 0.006 + 0.075 * soft, tube = (s.x - 1) / (ovTube - 1);
  float face = smoothstep(0.10 - blur * 2, 0.30 + blur * 2, tube) * smoothstep(1.05 + blur * 2, 0.55 - blur, tube);
  float edge = exp(-pow((tube - 0.36) / (0.09 + blur * 1.6), 2));
  float above = 0.5 - 0.5 * dot(up, float2(0.42, 0.91));
  float3 metal = l.first * (0.35 + 1.9 * face * above) + edge * (0.02 + 0.55 * above * above * above) * lerp(0.6, l.first * 6, 0.6) * around;
  float covers = smoothstep(1 - blur * 0.35, 1 + blur * 0.35 + at.pixel / s.w, s.x);
  // Past it the scene, or as much of it as is wanted.
  float past = smoothstep(ovTube - blur * 0.9, ovTube + blur * 0.9 + at.pixel / s.w, s.x);
  float shade = 0.72 + 0.28 * smoothstep(ovTube, ovTube + 0.55, s.x);
  float3 far = lerp(l.first * 0.35 * l.light, below * shade, around);
  float3 outside = lerp(saturate(metal) * l.light, far, past);
  c = lerp(below, c, l.amount);
  return ovLaid(c, outside, covers * l.amount, l.blend);
}

// --- All layers ---------------------------------------------------------------------------------

// The picture where it has been moved: red and blue apart by split, colour drawn out to the right by smear (to
// the left below 0, for a mirrored layer), the whole softened along its lines; all as shares of the width.
float3 ovPicked(float2 uv, float split, float smear, float soft, float wide, float2 whole) {
  static const float3 weigh = float3(0.30, 0.59, 0.11);
  float3 c = beneath(saturate(uv));
  [branch] if (split != 0) c = float3(beneath(saturate(uv + float2(split, 0))).r, c.g, beneath(saturate(uv - float2(split, 0))).b);
  [branch] if (abs(smear) + soft > 0) {
    float2 near = float2(smear < 0 ? -soft : soft, 0);
    float left = dot(beneath(saturate(uv - near)), weigh), right = dot(beneath(saturate(uv + near)), weigh), grey = dot(c, weigh);
    float blurred = (left + right) * 0.27 + grey * 0.46;
    float3 colour = c - grey;
    float sum = 1;
    [unroll] for (int i = 1; i <= 5; ++i) {
      float3 s = beneath(saturate(uv - float2(smear * i * 0.2, 0)));
      float w = 1 - i * 0.13;
      colour += (s - dot(s, weigh)) * w;
      sum += w;
    }
    c = saturate(blurred + 0.35 * (blurred - left) + colour / sum);
  }
  // Far out of focus: a compact 16-tap golden-angle Vogel disc with incremental rotation (3x fewer samples than 48).
  [branch] if (wide > 0.0001) {
    static const float kScopeR[15] = {
      0.3061862, 0.3952847, 0.4677072, 0.5303301, 0.5863020,
      0.6373774, 0.6846532, 0.7288690, 0.7705518, 0.8100926,
      0.8477912, 0.8838835, 0.9185587, 0.9519716, 0.9842510
    };
    float4 r = ovChance((int)(uv.x * 7919), (int)(uv.y * 6841), 0x51u);
    float2 dir;
    sincos(r.x * 6.2831853, dir.y, dir.x);
    float2 scale = wide / whole;
    float3 sum = c * c;
    [loop] for (int i = 0; i < 15; ++i) {
      dir = float2(-0.73736888 * dir.x - 0.67549029 * dir.y, 0.67549029 * dir.x - 0.73736888 * dir.y);
      float3 p = beneath(saturate(uv + dir * (kScopeR[i] * scale)));
      sum += p * p;
    }
    c = sqrt(sum * (1.0 / 16.0));
  }
  return c;
}

float3 overlaid(float2 uv, float aspect, float2 pixel) {
  int count = min((int)(overlayCount + 0.5), 4), i;
  // From the highest layer down: tape, glitch and scope move what lies under them.
  // Cache their per-layer spatial evaluation so pass 2 reuses it without calling ovTapeAt/ovGlitchAt/ovScopeAt twice.
  float4 seenB[4] = {float4(uv, 0, 0), float4(uv, 0, 0), float4(uv, 0, 0), float4(uv, 0, 0)};
  float4 cacheA[4] = {float4(0,0,0,0), float4(0,0,0,0), float4(0,0,0,0), float4(0,0,0,0)};
  float2 where = uv;
  float split = 0, smear = 0, soft = 0, wide = 0;
  [loop] for (i = count - 1; i >= 0; --i) {
    seenB[i].xy = where;
    int kind = (int)(overlayLayer[i * 8].x + 0.5);
    [branch] if (kind == 3 || kind == 4 || kind == 8) {
      OvLayer l = ovLayer(i);
      OvPlace at = ovPlace(where, l, aspect, pixel);
      float2 to = at.uv;
      float way = (l.mirror & 1) ? -1 : 1;
      [branch] if (kind == 3) {
        OvTape t = ovTapeAt(at.uv.y, l);
        cacheA[i] = float4(t.snow, t.trouble, 0, 0);
        to.x -= t.shift;
        smear += way * 0.048 * l.a.w * 0.01 * l.amount;
        soft += 0.0034 * l.b.z * 0.01 * l.amount;
      } else [branch] if (kind == 4) {
        OvGlitch o = ovGlitchAt(at, l);
        cacheA[i] = o.block;
        seenB[i].z = o.broken;
        to = o.uv;
        split += way * 0.014 * o.split * l.amount;
        if (l.amount < 1) to = lerp(at.uv, to, l.amount);
      } else {
        float4 s = ovScopeAt(at, l);
        cacheA[i] = s;
        float glass = l.b.z * 0.01;
        // Only the glass makes larger and bends; what is seen past the tube lies as it is.
        [branch] if (s.x < (1 + ovTube) * 0.5) {
          float far = min(s.x, 1);
          to += s.yz * ((1 + 0.22 * glass * far * far * far) / max(l.b.w, 1) - 1) / (2 * at.halfSize);
        } else if (l.b.x > 0) {
          float tubeBlur = 0.006 + 0.075 * l.a.y * 0.01;
          if (l.amount < 0.999 || l.blend != 3 || s.x >= ovTube - tubeBlur * 0.9) {
            wide = max(wide, ovScopeBlur(l));
          }
        }
      }
      to = lerp(at.uv, to, kind == 4 ? 1 : l.amount);
      where = ovMirrored(to, l.mirror);
    }
  }
  float3 c = ovPicked(where, split, smear, soft, wide, float2(aspect, 1) / min(aspect, 1));
  float3 plain = c;
  [loop] for (i = 0; i < count; ++i) {
    OvLayer l = ovLayer(i);
    if (l.amount <= 0) continue;
    OvPlace at = ovPlace(seenB[i].xy, l, aspect, pixel);
    [branch] switch (l.kind) {
      case 0: c = ovFilmBurn(c, l, at); break;
      case 1: c = ovLightLeak(c, l, at); break;
      case 2: c = ovDust(c, l, at); break;
      case 3: c = ovTape(c, l, at, cacheA[i].xy); break;
      case 4: c = ovGlitch(c, l, at, cacheA[i], seenB[i].z); break;
      case 5: c = ovWaves(c, l, at); break;
      case 6: c = ovInk(c, l, at); break;
      case 7: c = ovPaper(c, l, at); break;
      case 8: c = ovScope(c, l, at, cacheA[i]); break;
      default: break;
    }
  }
  // Soft light in few steps of grey would show its steps: where a layer has changed the picture, half a step of noise.
  // Black stays black.
  [branch] if (count > 0) {
    float3 changed = saturate(abs(c - plain) * 40) * saturate(c * 128);
    float2 spot = floor(uv / pixel);
    float4 r = ovChance((int)spot.x, (int)spot.y, 0x77u);
    c = saturate(c + changed * (r.x + r.y - 1) / 255.0);
  }
  return c;
}
