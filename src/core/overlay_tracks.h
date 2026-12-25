#pragma once

// A film's overlays as layers of their own beside a still or a video (core/layers.h): each alone, to be laid over the
// picture without them in another program.
//
// An overlay changes each place of the picture by itself, unless it moves the picture. Drawn over black and over white it
// says all of what it does there: what it adds, and how much it leaves of what is under it. So one of light alone is a
// picture over black, one that only takes away a picture over white, and any other a picture that says how much it covers.
//
// Nothing here knows the game or a file: plugin/director.cpp draws them, and it and plugin/video_layers.inl write the files.

#include <string>
#include <vector>

#include "core/overlays.h"
#include "core/render_samples.h"
#include "core/video_layers.h"

namespace gta6d {

enum class OverlayGround {
  None,    // it moves or changes the picture itself: there is nothing to lay over another
  Black,   // laid over the picture with its own way of laying, Add or Screen
  White,   // the same for Multiply
  Cut,     // laid over it as it is
};
struct OverlayTrack {
  Overlay overlay;               // as it is drawn alone
  OverlayGround ground = OverlayGround::None;
  std::string title;             // what the film calls it
  std::string word;              // its file's, after the picture's name: "overlay 2 Low sun (Screen)"
  std::string says;              // None: why it has no layer; else what is not in it, "" when nothing is missing
};
// What it can be as a layer.
OverlayGround GroundOf(const OverlayLook& look, std::string* says);
inline TrackKind KindOf(OverlayGround ground) { return ground == OverlayGround::Cut ? TrackKind::Cut : TrackKind::Picture; }

// A video's files are open side by side, and each is as large as the video.
inline constexpr size_t kMostOverlayTracks = 8;
// Those that show at some frame from `first` to `last`, the lowest first. More than kMostOverlayTracks have no layer.
std::vector<OverlayTrack> OverlayTracksOf(const Shot& shot, int first, int last);
// Its layer at a frame: nothing in it where the film does not show it there (core/overlays.h kOverlaysAtOnce).
OverlayLayers OverlayTrackAt(const Shot& shot, const OverlayTrack& track, double frame, int fps, float dark);
// How After Effects lays it over what is under it: "SCREEN"; "" as it is.
const char* BlendOf(const OverlayTrack& track);
// What is said of them, "" for nothing. `without`: of those that have no layer, "Glitch has no layer, it tears the picture
// itself"; else what is not in the others', in sentences.
std::string OverlayTracksNote(const std::vector<OverlayTrack>& tracks, bool without);

// The picture without any of them.
inline constexpr char kBareWord[] = "without overlays";
// Whether `word` is one of these.
bool IsOverlayWord(const std::string& word);
// "C:\x\Shot overlay 2 Low sun (Screen).png" beside the still "C:\x\Shot.png".
std::string OverlayStillPath(const std::string& still, const std::string& word);

// An overlay drawn over black and over white: its colour (which takes `black`'s place) and how much it covers. What it
// leaves of red, green and blue is one number in a picture file; where the three differ it is right on a middle grey.
// False when the two are not of one size.
bool CutOfOverlay(Picture16* black, const Picture16& white, Plane* cover);

}  // namespace gta6d
