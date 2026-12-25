#pragma once

// The overlays of a film: where each is on the timeline, how much of it shows, and what the shader is given for a moment
// of the film (src/shaders/overlays.hlsli). What there is to lay over a picture is in core/overlay_kinds.h. Everything
// comes from the film's own time, so a frame has the same picture in the editor, in a still and in a video of any rate.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/json.h"
#include "core/look_track.h"
#include "core/overlay_kinds.h"

namespace gta6d {

struct Shot;

inline constexpr int kOverlaysAtOnce = 4;     // of those at a frame, the lowest so many show
inline constexpr size_t kMostOverlays = 200;  // of a shot

struct Overlay {
  int id = 0;                 // the shot's only one with it
  OverlayLook look = StartOverlayLook(OverlayKind::FilmBurn);
  std::string ready;          // the look it was made from: a ready-made one's id, or the name of one of the person's own
  bool ready_own = false;
  int first = 0, length = 24;
  bool to_end = false;        // its length is what the film has room for (KeepClipsToTheEnd)
  int fade_in = 0, fade_out = 0;   // frames
  float amount = 100.0f;      // 0..100, without keys
  std::vector<LookKey> amount_keys;   // at frames of the shot
  bool mirror_x = false, mirror_y = false;
  int variation = 0;          // 0..65535
  // Of one that was cut: the frames of its run gone from its front, and the frames of its whole run. 0 and 0 otherwise.
  // Both halves of a cut go on as the one did.
  int skip = 0, whole = 0;
};

Overlay* OverlayOf(Shot* shot, int id);
const Overlay* OverlayOf(const Shot& shot, int id);
// What it is called: its look's name, or its kind's.
std::string OverlayTitle(const Overlay& overlay);

// A new one of a look, its first frame at `first`, `seconds` long (0: to the end), and as long as the shot has room for.
// Not in the shot yet.
Overlay NewOverlay(const Shot& shot, int fps, const OverlayLook& look, float seconds, int first);
// Into the shot above those there, with an id of its own; 0 when the shot has as many as it may.
int AddOverlay(Shot* shot, Overlay overlay);
bool RemoveOverlay(Shot* shot, int id);
// Its place among those it shares a frame with: 1 up, -1 down.
bool RaiseOverlay(Shot* shot, int id, int by);
void MoveOverlay(Overlay* overlay, int first);
// From `first` to `end` (the frame after its last). An end that was cut off can be pulled out again.
void SetOverlaySpan(Overlay* overlay, int first, int end);
// Each fade as long as is asked for, and both no longer than its run.
void SetOverlayFades(Overlay* overlay, int in, int out);
// In two at `frame`, which the second begins with. Its id, or 0 when the overlay does not run there.
int SplitOverlay(Shot* shot, int id, int frame);
int NextVariation(int variation);
// A key of its amount away. After the last one it keeps what that had.
bool RemoveOverlayKey(Overlay* overlay, int frame);

// What a shot made longer or shorter, or trimmed to [first, end), makes of them.
bool OverlaysToTheEnd(Shot* shot);
void TrimOverlays(Shot* shot, int first, int end);

int OverlayRun(const Overlay& overlay);   // frames of its whole run
float OverlayAmountAt(const Overlay& overlay, double frame);     // 0..100, with its keys
float OverlayStrengthAt(const Overlay& overlay, double frame);   // 0..1, with its fades; 0 where it is not
// Those that are too many at `frame`: kOverlaysAtOnce under them show there already.
std::vector<int> OverlaysWaiting(const Shot& shot, double frame);

// The rows the timeline draws them in: for each overlay, in the shot's order, the first row with room for it.
std::vector<int> OverlayRows(const Shot& shot);

// What the shader reads: `count` layers, the lowest first.
struct OverlayLayers {
  int count = 0;
  float layer[kOverlaysAtOnce][32] = {};
};
// `dark`: the picture's fade to black, 0..1.
OverlayLayers OverlayLayersAt(const Shot& shot, double frame, int fps, float dark);

// In a film's file. An overlay of a kind this director does not know is passed over (false).
json::Value OverlayToJson(const Overlay& overlay);
bool OverlayFromJson(const json::Value& value, Overlay* overlay);

// The looks the person kept under a name of their own, in a file beside settings.json.
struct OwnOverlay {
  std::string name;
  OverlayLook look = StartOverlayLook(OverlayKind::FilmBurn);
  float seconds = 0;   // 0: to the end
};
inline constexpr size_t kMostOwnOverlays = 200;
// One kept under a name that is there already takes its place. False for no name, or too many.
bool KeepOwnOverlay(std::vector<OwnOverlay>* own, OwnOverlay one);
const OwnOverlay* FindOwnOverlay(const std::vector<OwnOverlay>& own, std::string_view name);
std::string OwnOverlaysToText(const std::vector<OwnOverlay>& own);
// What of the file can be read; false when it is none.
bool OwnOverlaysFromText(std::string_view text, std::vector<OwnOverlay>* own);

// The look an overlay goes back to: that of its ready-made one, of the person's own, or its kind's first.
OverlayLook ReadyLookOf(const Overlay& overlay, const std::vector<OwnOverlay>& own);

}  // namespace gta6d
