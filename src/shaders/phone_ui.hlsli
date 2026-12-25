// The phone's viewfinder over a picture. The shader that includes this has k3 (one pixel as shares of the picture, its width
// over its height, the viewfinder's seconds + 1), `portrait`, `magnification` and `badgePosition` in a constant buffer.
// Phone viewfinder, in logical pixels at 1080p. Use distance fields for
// smooth edges at the actual capture resolution, independent of editor DPI.
float edge(float d) {
  float unit = portrait > 0 ? max(1080 * k3.x, 1920 * k3.y) : 1080 * k3.y;
  return saturate(0.5 - d / unit);
}
float boxDistance(float2 p, float2 halfSize, float corner) {
  float2 d = abs(p) - halfSize + corner;
  return length(max(d, 0)) + min(max(d.x, d.y), 0) - corner;
}
float stroke(float2 p, float2 a, float2 b) {
  float2 delta = b - a;
  return length(p - a - delta * saturate(dot(p - a, delta) / dot(delta, delta)));
}
// Rounded numerals on a 12 by 21 unit face.
float numeral(float2 p, int digit) {
  if (digit == 0) return abs(boxDistance(p, float2(6,10.5), 6));
  if (digit == 1) return min(stroke(p, float2(-4,-7), float2(1,-10.5)), stroke(p, float2(1,-10.5), float2(1,10.5)));
  if (digit == 2) {
    float arc = abs(length(p - float2(0,-4.5)) - 6);
    return min(min(max(arc, min(p.y + 4.5, -p.x + p.y - 4.0 + 4.5)),
                   stroke(p, float2(4.5,-0.5), float2(-6,10.5))),
                   stroke(p, float2(-6,10.5), float2(6,10.5)));
  }
  if (digit == 3 || digit == 8) {
    float2 q = float2(p.x, abs(p.y) - 5.25);
    float ring = abs(length(q) - 5.25);
    if (digit == 8) return ring;
    // Leave the left side open after the stroke width is applied.
    float arc = max(ring, -q.x);
    float cap = stroke(float2(q.x, abs(q.y)), float2(0,5.25), float2(-4,3.7));
    return min(arc, cap);
  }
  if (digit == 4) {
    return min(stroke(p, float2(3,-10.5), float2(3,10.5)),
               min(stroke(p, float2(3,-10.5), float2(-7,4)), stroke(p, float2(-7,4), float2(6,4))));
  }
  if (digit == 5) {
    float loopD = abs(length(p - float2(0,4.3)) - 6.2);
    return min(max(loopD, min(-p.x, 3.4 - abs(p.y - 4.3))),
               min(stroke(p, float2(-5,-10.5), float2(5,-10.5)), stroke(p, float2(-5,-10.5), float2(-5.8,1))));
  }
  if (digit == 7) return min(stroke(p, float2(-6,-10.5), float2(6,-10.5)), stroke(p, float2(6,-10.5), float2(-3,10.5)));
  if (digit == 9) p = -p;
  return min(abs(length(p - float2(0,4.5)) - 6), stroke(p, float2(-5.2,1.5), float2(2,-10.5)));
}
float3 phoneUI(float3 c, float2 uv) {
  bool upright = portrait > 0;
  float2 p = (uv - 0.5) * (upright ? float2(1080,1920) : float2(1080 * k3.z, 1080));
  float2 clockPos = p + float2(0, upright ? 864 : 476);
  if (abs(clockPos.x) < 115 && abs(clockPos.y) < 32) {
    c = lerp(c, 0, 0.56 * edge(boxDistance(clockPos, float2(106,27), 27)));
    c = lerp(c, float3(1,0.17,0.2), edge(length(clockPos + float2(79,0)) - 8.5));
    float2 q = clockPos - float2(13,0);
    uint sec = (uint)k3.w - 1u;
    uint pair = q.x < -24 ? (sec / 3600u) % 100u : q.x > 24 ? sec % 60u : (sec / 60u) % 60u;
    float dots = length(float2(abs(q.x) - 24, abs(q.y) - 5.2));
    q.x -= q.x < -24 ? -48 : q.x > 24 ? 48 : 0;
    float glyph = numeral(float2(q.x - (q.x < 0 ? -9 : 9), q.y), q.x < 0 ? pair / 10u : pair % 10u);
    c = lerp(c, 1, edge(min(dots - 1.95, glyph - 1.65)));
  }
  // Stop, pause, and still shutter. They are graphics in the recording,
  // never hit targets for the editor.
  float2 buttons = p - (upright ? float2(0,780) : float2(540 * k3.z - 100, 0));
  float2 offset = upright ? float2(282,0) : float2(0,177);
  if (all(abs(buttons) < offset + 81)) {
    float r = length(buttons);
    c = lerp(c, 0, edge(r - 74) * 0.30);
    c = lerp(c, 1, edge(abs(r - 69) - 3.6));
    c = lerp(c, float3(1,0.18,0.20), edge(boxDistance(buttons, float2(31,31), 8)));
    float2 pausePos = buttons + offset;
    c = lerp(c, 0, edge(length(pausePos) - 45) * 0.52);
    c = lerp(c, 1, edge(boxDistance(float2(abs(pausePos.x) - 9,pausePos.y), float2(5.2,17), 2.5)));
    float photo = length(buttons - offset);
    c = lerp(c, 0, edge(photo - 45) * 0.34);
    c = lerp(c, 1, edge(min(photo - 37, abs(photo - 43) - 1.8)));
  }
  float2 zoom = p - float2(0, upright ? 584 : 452);
  if (abs(zoom.x) < 163 && abs(zoom.y) < 46) {
    c = lerp(c, 0, 0.44 * edge(boxDistance(zoom, float2(156,40), 40)));
    int lens = (int)clamp(floor(zoom.x / 75) + 2, 0, 3);
    float2 tick = zoom - float2((lens - 1.5) * 75,0);
    zoom.x -= (badgePosition - 1.5) * 75;
    float visibility = smoothstep(0.36, 0.86, abs(lens - badgePosition));
    float digit = numeral(tick - float2(lens == 0 ? 3 : 0,0), lens == 0 ? 5 : lens) - 1.55;
    if (lens == 0) digit = min(digit, length(tick - float2(-8,9)) - 1.9);
    c = lerp(c, 1, visibility * edge(digit));
    if (abs(zoom.x) < 37) {
      c = lerp(c, 0.18, 0.93 * edge(length(zoom) - 34));
      uint tenths = (uint)clamp(round(magnification * 10), 1, 999);
      bool decimal = tenths < 100;
      bool wide = !decimal;
      float2 z = zoom / 0.87;
      float2 x = z - float2(decimal ? 21 : wide ? 18 : 8,3);
      float symbol = max(abs(abs(x.x) - abs(x.y)) * 0.707 - 1.5, max(abs(x.x) - 6,abs(x.y) - 7));
      float digits = numeral(z + float2(decimal ? 19 : wide ? 17 : 8,0), wide ? tenths / 100 : tenths / 10);
      if (decimal || wide) digits = min(digits, numeral(z - float2(decimal ? 4 : 1,0), decimal ? tenths % 10 : (tenths / 10) % 10));
      if (decimal) digits = min(digits, length(z - float2(-7,9)) - 0.55);
      c = lerp(c, float3(1,0.82,0.1), edge(min(symbol, digits - 1.65)));
    }
  }
  return c;
}
