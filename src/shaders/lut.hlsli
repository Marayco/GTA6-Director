// A LUT over the finished colours: the same steps as core/cube_lut.cpp ApplyLut, in the same order. The table is read point
// by point and never by the sampler, whose blend of eight points takes greys off grey. lutSize is its points along a side,
// lutStrength how much of it shows. The first colour it is made for, and what a colour is multiplied by to be counted in
// points, lie in the fourth number of its first corner's points (LutPoints).
#ifndef LUT
#define LUT

Texture3D<float4> lutTable : register(t8);

float3 lutPoint(int3 at) { return lutTable.Load(int4(at, 0)).rgb; }
float lutNumber(int x, int y, int z) { return lutTable.Load(int4(x, y, z, 0)).a; }

float3 lutColour(float3 c) {
  float3 low = float3(lutNumber(0,0,0), lutNumber(1,0,0), lutNumber(0,1,0));
  float3 per = float3(lutNumber(1,1,0), lutNumber(0,0,1), lutNumber(1,0,1));
  float last = lutSize - 1;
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
  return saturate(c + (made - c) * lutStrength);
}
#endif
