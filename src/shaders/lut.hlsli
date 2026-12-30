// A LUT over the finished colours: the same steps as core/cube_lut.cpp ApplyLut, in the same order. The table is read point
// by point and never by the sampler, whose blend of eight points takes greys off grey. Domain scale/bias (`low`/`per`) are
// loaded once per fullscreen-triangle vertex in grade.vs.hlsl (supporting both 16-bit UNORM tables with bit-exact packed
// float32 metadata and 32-bit float tables) so the pixel shader performs only the 4 tetrahedral lookups.
#ifndef LUT
#define LUT

Texture3D<float4> lutTable : register(t8);

float3 lutPoint(int3 at) { return lutTable.Load(int4(at, 0)).rgb; }
float lutNumber(int x, int y, int z) { return lutTable.Load(int4(x, y, z, 0)).a; }

float lutPackedFloat(int x, int y) {
  uint lo = (uint)(lutTable.Load(int4(x, y, 0, 0)).a * 65535.0 + 0.5);
  uint hi = (uint)(lutTable.Load(int4(x, y, 1, 0)).a * 65535.0 + 0.5);
  return asfloat(lo | (hi << 16));
}

void lutLoadDomain(out float3 low, out float3 per) {
  low = 0;
  per = 0;
  uint w, h, d;
  lutTable.GetDimensions(w, h, d);
  [branch] if (w >= 2u) {
    [branch] if (w >= 3u && lutTable.Load(int4(2, 2, 2, 0)).a > 0.5) {
      low = float3(lutPackedFloat(0, 0), lutPackedFloat(1, 0), lutPackedFloat(2, 0));
      per = float3(lutPackedFloat(0, 1), lutPackedFloat(1, 1), lutPackedFloat(2, 1));
    } else {
      low = float3(lutNumber(0, 0, 0), lutNumber(1, 0, 0), lutNumber(0, 1, 0));
      per = float3(lutNumber(1, 1, 0), lutNumber(0, 0, 1), lutNumber(1, 0, 1));
    }
  }
}

float3 lutColour(float3 c, float3 low, float3 per, float size, float strength) {
  float last = size - 1;
  float3 at = clamp((c - low) * per, 0, last);
  int3 cell = min(int3(at), int(last) - 1);
  float3 part = at - float3(cell);
  float r = part.r, g = part.g, b = part.b;
  int3 first, second;
  float most, middle, least;
  if (r >= g) {
    if (g >= b) { first = int3(1,0,0); second = int3(1,1,0); most = r; middle = g; least = b; }
    else if (r >= b) { first = int3(1,0,0); second = int3(1,0,1); most = r; middle = b; least = g; }
    else { first = int3(0,0,1); second = int3(1,0,1); most = b; middle = r; least = g; }
  }
  else if (b >= g) { first = int3(0,0,1); second = int3(0,1,1); most = b; middle = g; least = r; }
  else if (b >= r) { first = int3(0,1,0); second = int3(0,1,1); most = g; middle = b; least = r; }
  else { first = int3(0,1,0); second = int3(1,1,0); most = g; middle = r; least = b; }
  float3 made = lutPoint(cell) * (1 - most) + lutPoint(cell + first) * (most - middle) +
                lutPoint(cell + second) * (middle - least) + lutPoint(cell + 1) * least;
  return saturate(c + (made - c) * strength);
}
#endif
