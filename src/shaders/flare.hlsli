// The lens flare: the lights of the picture, found in cells of it (flare_find.ps.hlsl), reduced in compute
// (flare_reduce.cs.hlsl), finished by the grade's vertices (grade.vs.hlsl), and drawn in grade.ps.hlsl.
#ifndef FLARE
#define FLARE

static const float2 kFlareCells = float2(80, 45);   // plugin/flare_lights.h has the same
#define FLARE_LIGHTS 6

// Where a light is (the picture's uv), how strongly it flares, and its colour.
struct FlareLight { float3 at; float3 tint; };

float2 hexagon(float2 p) {   // the distance to a six-sided stop's edge as a share, and round
  float2 q = abs(p);
  return float2(max(q.x * .8660254 + q.y * .5, q.y), length(p));
}

// `uv` in the picture, `aspect` its width over its height; `ghosts` and `streak` how much of each, 0 to 1.
float3 lensFlare(float2 uv, float aspect, float ghosts, float streak, FlareLight lights[FLARE_LIGHTS]) {
  // How far along the line from the light through the middle, how large, how bright; and each one's own coating's colour.
  static const float3 kGhosts[7] = {
    float3(-.42, .020, .20), float3(.32, .034, .15), float3(.58, .075, .070), float3(.92, .024, .22),
    float3(1.22, .115, .050), float3(1.55, .048, .11), float3(2.05, .19, .032)};
  static const float3 kCoats[7] = {
    float3(.55, .75, 1.), float3(.35, 1., .80), float3(1., .70, .35), float3(.95, .85, .55),
    float3(.55, .50, 1.), float3(1., .45, .35), float3(.40, .85, .75)};
  float2 p = (uv - .5) * float2(aspect, 1);
  float3 sum = 0;
  [loop] for (int i = 0; i < FLARE_LIGHTS; ++i) {
    float much = lights[i].at.z;
    if (much <= .002) continue;
    float2 light = (lights[i].at.xy - .5) * float2(aspect, 1);
    float2 away = p - light;
    float far = length(away);
    float3 own = 0;
    [branch] if (ghosts > 0) {
      // The veil and the rays round the light itself (algebraic triple-angle cos(3*theta + 0.35) avoids atan2/cos/pow).
      float rays = 0;
      if (far < .72) {
        float2 u = away / max(far, 1e-6);
        float c3 = u.x * (4.0 * u.x * u.x - 3.0);
        float s3 = u.y * (3.0 - 4.0 * u.y * u.y);
        float r = abs(c3 * 0.93937271 - s3 * 0.34289781);
        r *= r; r *= r; r *= r; r *= r;
        rays = r * r * r * exp(-far * 13);
      }
      own += lights[i].tint * (.42 * exp(-far * 6) + .75 * rays) * ghosts;
      [unroll] for (int g = 0; g < 7; ++g) {
        float2 to = p + light * kGhosts[g].x;
        float maxR = kGhosts[g].y * 1.15;
        if (dot(to, to) < maxR * maxR) {
          // Red bends least: each colour's ghost is a little larger than the last.
          float2 hex = hexagon(to);
          float3 across = lerp(hex.x, hex.y, .45) / (kGhosts[g].y * float3(1.035, 1., .965));
          float3 disc = (1 - smoothstep(.90, 1., across)) * (.45 + .55 * smoothstep(.45, 1., across));
          own += lights[i].tint * kCoats[g] * disc * (kGhosts[g].z * 2.6 * ghosts);
        }
      }
      // The ring opposite the light, its colours apart.
      float opp = saturate(dot(p, -light) * 5 + .25);
      if (opp > 0) {
        float ring = length(p + light * .25);
        float3 bands = (ring - float3(.500, .485, .470)) * 38;
        own += exp(-bands * bands) * lights[i].tint * (.143 * ghosts * opp);
      }
    }
    [branch] if (streak > 0) {
      float2 line2 = abs(away);
      if (line2.y < .20) {
        float thin = exp(-line2.y * 300) * exp(-line2.x * 2.0) * 1.5;
        float wide = exp(-line2.y * 55) * exp(-line2.x * 3.2) * .34;
        own += lerp(lights[i].tint, float3(.30, .55, 1.), .72) * (thin + wide) * streak;
      }
    }
    sum += own * much;
  }
  return sum;
}

#endif
