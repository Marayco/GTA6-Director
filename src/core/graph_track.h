#pragma once

// One value of the film over time, as the graph editor draws and changes it: whatever has keys with a number in them is
// read and edited the same way here, whether it is where a camera looks, a look's contrast, a light's reach or an elbow.
// Values are told as the editor tells them (angles in degrees), slopes a frame.

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/film.h"

namespace gta6d {

enum class GraphKind : uint8_t { Camera, Look, Speed, Light, Pose, Overlay };

struct GraphTrack {
  GraphKind kind = GraphKind::Camera;
  int item = 0;        // the camera, light, actor or overlay; 0 for the look and the speed
  int value = 0;       // ViewValue, LookChannel, LightValue, or one of a joint's six numbers
  std::string joint;   // of a pose
  bool operator==(const GraphTrack& other) const {
    return kind == other.kind && item == other.item && value == other.value && joint == other.joint;
  }
  bool operator!=(const GraphTrack& other) const { return !(*this == other); }
};

struct GraphKey {
  int frame = 0;
  double value = 0;
  KeyEase ease = KeyEase::Smooth;
  bool bent = false;   // it has handles of its own
  KeyBend own;         // those
  KeyBend handles;     // as the curve runs at it now; no reach on a side it does not run to
};

// What a value can be, and the least height a graph of it is drawn over, so that a value that hardly moves looks so.
struct GraphLimits {
  double least = 0, most = 1;
  double narrowest = 1;
  const char* format = "%.2f";
};

// Every value with keys, in the timeline's order: camera `camera`'s seven (those its rig follows), the look's, the speed's,
// each overlay's amount, each light's, and each posed joint's. A light's colour is none: it is no one number.
std::vector<GraphTrack> GraphTracks(const Shot& shot, int camera);
GraphLimits LimitsOf(const GraphTrack& track);
// "Tilt", "Reach", "Turn X". A look's value is named by the page it is on.
const char* GraphValueName(const GraphTrack& track);

std::vector<GraphKey> GraphKeys(const Shot& shot, const GraphTrack& track, int fps);
// The value at a frame, for as long as the shot stays as it is: made once, asked for every point drawn.
std::function<double(double)> GraphCurve(const Shot& shot, const GraphTrack& track, int fps);

// Edits, one step of Undo each; those with the same `gesture` are one. False (or 0) when nothing changed.
struct GraphValueAt {
  int frame = 0;
  double value = 0;
};
bool SetGraphValues(Document* doc, const GraphTrack& track, const std::vector<GraphValueAt>& values, std::string_view gesture = {});
// The same number for that value of a camera's keys at `frames`, as a slider sets it: no neighbour holds it back, and nothing
// else of the keys changes. Not for a player's view.
bool SetCameraKeys(Document* doc, int camera, ViewValue value, const std::vector<int>& frames, double number,
                   std::string_view gesture = {});
// `bend`: a side without reach has no handle, and runs as the key's ease says.
bool SetGraphBend(Document* doc, const GraphTrack& track, int frame, const KeyBend& bend, std::string_view gesture = {});
// How the keys at `frames` are come to and left, their handles on this value let go of.
bool SetGraphEase(Document* doc, const GraphTrack& track, const std::vector<int>& frames, KeyEase ease);
// Together, as far as the shot lets them all go, and never onto a key that stays. The frames they moved by.
int MoveGraphKeys(Document* doc, const GraphTrack& track, const std::vector<int>& frames, int delta, std::string_view gesture = {});
int RemoveGraphKeys(Document* doc, const GraphTrack& track, const std::vector<int>& frames);
// A key on the curve where it runs at `frame`.
bool AddGraphKey(Document* doc, const GraphTrack& track, int frame);

}  // namespace gta6d
