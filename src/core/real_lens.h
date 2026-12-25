#pragma once

// The depth of field of a real lens, for stills and exported videos.
//
// The editor's own blur spreads the light of one finished picture by its depth. That picture was taken through a
// pinhole: what stands behind the edge of a near, blurred thing is not in it, so such an edge stays harder than a
// lens would have it. A lens sees the scene from every point of its glass at once. Here a picture is the mean of
// many of the game's frames, each taken from another point of the glass and turned so that what is in focus stays
// where it is: everything nearer or farther moves by as much as it is out of focus, and the mean is the blur, with
// what is behind the edges in it.
//
// - How wide the glass is comes from the film's own blur (core/lens.h BokehOf), so its keys, its focus and the
//   largest disc allowed mean the same as in the editor's picture.
// - The points are few (64 to 256). The disc between two of them is filled by the editor's blur, left on at the
//   share of its strength that a point has of the glass.
// - A camera turned toward the focus point sees the plane in focus a little askew, more toward the edges of a wide
//   view. Each frame is drawn a little wider and put straight before it is added.
//
// Nothing here touches the game: plugin/director.cpp puts the camera there and reads the frames.

#include <cstdint>
#include <string_view>
#include <vector>

#include "core/fly_camera.h"
#include "core/lens.h"

namespace gta6d {

inline constexpr int kLeastGlassFrames = 32;    // fewer show as separate pictures
inline constexpr int kUsualGlassFrames = 64;
inline constexpr int kMostGlassFrames = 256;

// The open glass and what it is focused on, in metres. A radius of 0 is no blur: every frame from the middle.
struct Glass {
  float radius = 0;
  float focus = 0;   // along the shot's axis
};

// The glass that gives the discs of `lens` in a shot of `fov` degrees from top to bottom, `lens` being the shot's own
// as BokehOf makes it. Where it has a largest disc, the glass is no wider than what lies far behind the focus needs.
Glass GlassOf(const BokehLens& lens, float fov, float focus);

// The frames through the glass from "off", "0" or a number from kLeastGlassFrames to kMostGlassFrames. False for anything else.
bool ParseGlassFrames(std::string_view text, int* frames);

// A point of the glass, -1 to 1 across and up, within its circle.
struct GlassPoint {
  float across = 0, up = 0;
};
// The `index`th of `count` points that share the glass evenly. Two that follow each other lie far apart, so in a video,
// where they also follow each other in time, no side of the glass sees an earlier moment than another. `blades`: the
// iris's, 3 or more straight edges as the editor's blur has them; fewer are a round one.
GlassPoint GlassPointOf(int index, int count, int blades = 0);

// The share of the editor's blur that is left on to fill the disc between `count` points.
float GlassGap(int count);

// How one of the frames is taken.
struct GlassLook {
  FlyPose pose;
  float fov = 0;
  bool askew = false;       // whether the frame has to be put straight (PutStraight)
  double back[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};   // from a place in the picture wanted to its place in the frame:
                                                  // right, up and 1 in tangents of each one's own view
};
// `view` (the shot itself, or one of the narrower views a large still is joined from) seen from `point` of the glass.
// `aspect` is the picture's width over its height, `height` its pixels.
GlassLook LookThroughGlass(const LensView& shot, const LensView& view, const Glass& glass, GlassPoint point, float aspect, uint32_t height);

// `pose` as it stands to `from`, standing so to `to`: a view taken aside of one, taken aside of the other.
FlyPose CarriedTo(const FlyPose& pose, const FlyPose& from, const FlyPose& to);

// The frame taken for `look`, as the picture wanted: `view_fov` is the view's own. 16 bits a channel, `width` pixels to a row.
void PutStraight(const GlassLook& look, float view_fov, const uint16_t* rgb, uint32_t width, uint32_t height, std::vector<uint16_t>* out);

}  // namespace gta6d
