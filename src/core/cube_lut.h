#pragma once

// A LUT: a table of colours that turns the finished picture's into others, read from a 3D .cube file as colour programs
// write them. Every colour of the picture has a place between the table's points, and what it becomes is told from the four
// of them around it (the tetrahedron it is in), the way that keeps greys grey. The same sums are in src/shaders/lut.hlsli
// for the live picture; core/render_samples.cpp does them for stills and videos.

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

inline constexpr int kLutLeast = 2, kLutMost = 65;            // points along each side
inline constexpr size_t kMostLutBytes = size_t{48} << 20;     // of a file: 65 points with long numbers are about 12 MB

struct CubeLut {
  int size = 0;
  float low[3] = {0, 0, 0};    // the colours the table begins and ends at (DOMAIN_MIN and DOMAIN_MAX)
  float high[3] = {1, 1, 1};
  std::string title;
  std::vector<float> table;    // size * size * size colours of three, red running fastest, then green, then blue
  uint64_t id = 0;             // another for every one read
};
using CubeLutPtr = std::shared_ptr<const CubeLut>;

// A name a film may keep its LUT under: a .cube file's alone, without a folder, so that a film from elsewhere names nothing
// outside its own.
bool IsLutName(std::string_view name);

// False with a reason a person can act on: a 1D LUT, one with too many points, a line that is no colour, a file cut short.
bool ReadCubeLut(std::string_view text, CubeLut* out, std::string* error);

// What a colour is found in the table by: the first it is made for, and what a colour is multiplied by to be counted in points.
struct LutScale {
  float low[3];
  float per[3];
};
LutScale ScaleOf(const CubeLut& lut);
// The table as the graphics card has it, four numbers for each point: its colour, and in the fourth of the first corner's
// points the scale (low at 0,0,0, 1,0,0 and 0,1,0; per at 1,1,0, 0,0,1 and 1,0,1). Empty for a table that is not whole.
std::vector<float> LutPoints(const CubeLut& lut);

// `colour` (0 to 1 as shown on a screen) taken `strength` of the way (0 to 1) to what the table makes of it.
void ApplyLut(const CubeLut& lut, float strength, float colour[3]);

}  // namespace gta6d
