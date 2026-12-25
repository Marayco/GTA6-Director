#pragma once

// The marks that lie on the ground under the film's actors, vehicles and props, and how they look: one list, drawn by the
// card with the game's depth, so that what stands in front of a mark hides it (src/shaders/marks.ps.hlsl), or as triangles
// where there is no depth (MarkMesh). Both take every width, strength and colour from here.

#include <cstdint>
#include <vector>

#include "core/film.h"

namespace gta6d {

enum class MarkState : uint8_t {
  Quiet,     // not picked
  Hovered,   // what a click would take
  Picked,
  Faint,     // where a driven vehicle sets off from
};

struct GroundMark {
  int item = 0;                 // whose it is
  float middle[3] = {0, 0, 0};
  float slope[2] = {0, 0};      // how much the ground rises for each metre to its right and ahead
  float bend[2] = {0, 0};       // ... and how much more for each metre times itself: a hump falls to both sides
  float heading = 0;            // radians: it points along (-sin h, 0, -cos h)
  float half[2] = {0, 0};       // metres from the middle to its line, to the side and ahead
  float corner = 0;             // the radius of its corners; as large as both halves it is a ring
  MarkState state = MarkState::Quiet;
  bool open = false;            // not picked, only its corners are drawn: what is large would fill the picture
  bool red = false;
  bool arrow = true;
};

// Around somebody's feet, and around a thing so wide and long.
GroundMark RingMark(const float middle[3], float radius, float heading);
GroundMark BoxMark(const float middle[3], float width, float length, float heading);
inline constexpr float kActorRing = 0.46f;   // metres

// How a mark is drawn: strengths 0 to 1, metres on the ground and, for the line, points of the picture.
struct MarkLook {
  float rgb[3] = {1, 1, 1};
  float line = 0;                             // strength of the line
  float line_metres = 0;                      // half its width on the ground, but never thinner or thicker than
  float line_least = 0, line_most = 0;        // these points in the picture
  float sides = 1;                            // strength of what lies between its corners
  float inside = 0, inside_metres = 1;        // the glow falls away over so many metres
  float outside = 0, outside_metres = 1;
  float reach = 0;                            // and has gone this far inwards
  float shade = 0, shade_metres = 1;          // the ground is darkened along the line
  float arrow = 0, arrow_size = 0, arrow_at = 0;   // its foot, metres ahead of the middle
  float uneven = 0.03f;                       // the ground is up to so many metres off: what stands higher hides the mark
};
// `accent`: 0xRRGGBB. `point`: a point of the editor in pixels.
MarkLook LookOfMark(const GroundMark& mark, uint32_t accent, float point);

// The picture a mark is seen in, its axes taken once for all marks.
struct MarkCamera {
  // `aspect`: the shape it is shown in, where its pixels are not square; 0: they are.
  MarkCamera(const CameraView& view, float width, float height, float aspect = 0);
  // A place relative to the camera, and its depth along the view; the pixel of the picture that shows what is so far to
  // the right, above and ahead.
  void Relative(const float world[3], float out[3]) const;
  float Depth(const float relative[3]) const;
  void Pixel(float to_right, float above, float depth, float* x, float* y) const;
  CameraView view;
  float width = 0, height = 0;              // of the picture, in pixels
  float aspect = 1;                         // its width to its height as it is shown
  float right[3] = {}, up[3] = {}, ahead[3] = {};   // of length 1
  float tall = 1, wide = 1;                 // tangents of half the lens
};
inline constexpr float kMarkNearest = 0.12f;   // metres in front of the camera

// The triangles of a mark in the picture, pixels from its top left corner.
struct MarkVertex {
  float x = 0, y = 0;
  uint32_t rgba = 0;                        // red in the lowest byte
};
struct MarkMesh {
  std::vector<MarkVertex> vertices;
  std::vector<uint32_t> indices;            // three a triangle
  void Clear() { vertices.clear(); indices.clear(); }
};
// Adds the mark's; nothing when it is not in the picture.
void AddMark(const MarkCamera& camera, const GroundMark& mark, const MarkLook& look, MarkMesh* mesh);
// The same line as a circle on the picture itself, `radius` pixels around x, y: for what does not stand on the ground
// (a light, a place on a vehicle). `look`: an actor's ring's.
void AddRoundMark(float x, float y, float radius, const MarkLook& look, MarkMesh* mesh);

// All marks of a picture, for whoever draws them.
struct MarksFrame {
  CameraView view;                 // the picture's camera
  float picture[4] = {0, 0, 0, 0}; // where the picture is drawn: left, top, width, height
  uint32_t accent = 0xFFFFFF;
  float point = 1;                 // of the editor, in pixels
  bool depth = false;              // the game's depth is of this picture
  std::vector<GroundMark> marks;   // the ones drawn over others last
};

// The part of the picture (pixels: left, top, right, bottom) all of a mark is in; false when none of it is.
bool MarkBounds(const MarkCamera& camera, const GroundMark& mark, const MarkLook& look, float out[4]);

// How strongly a mark is drawn that is so small in the picture: many far away would be a row of dots.
float MarkFade(const MarkCamera& camera, const GroundMark& mark);

// What the shader is given (src/shaders/marks.hlsli, the cbuffer there in this order).
struct MarkPass {
  float right[4];     // the camera's right, as long as half the picture is wide 1 m ahead of it; the fisheye (core/grade.h)
  float up[4];        // ... and up; the bent picture's aspect
  float ahead[4];     // ...; how much wider the whole picture is than the upright one in its middle, 1 for one that is not
  float picture[4];   // the picture's left and top on the target, and 1 over its width and height
  float depth[4];     // the depth's width and height, 1 / near - 1 / far, 1 / far; width 0: none
};
struct MarkConstants {
  float middle[4];    // from the camera; the corners' radius
  float turn[4];      // the slope to its right and ahead, the sine and cosine of the heading
  float half[4];      // to the side, ahead; the line's half width in metres; its strength
  float line[4];      // least and most points; the inner glow's strength and metres
  float glow[4];      // the outer glow's strength and metres; the inner reach; the strength between the corners
  float shade[4];     // strength, metres; the arrow's strength and size
  float colour[4];    // rgb; where the arrow begins
  float bounds[4];    // on the target, -1 to 1: left, top, right, bottom
  float bend[4];      // to its right, ahead; how uneven the ground is
};
static_assert(sizeof(MarkPass) + sizeof(MarkConstants) <= 63 * 4, "one root signature holds 64");
// `left`, `top`: where the picture is on a target of target_width x target_height, all in its pixels.
MarkPass PassOf(const MarkCamera& camera, float left, float top);
bool ConstantsOf(const MarkCamera& camera, const GroundMark& mark, const MarkLook& look, float left, float top,
                 float target_width, float target_height, MarkConstants* out);

}  // namespace gta6d
