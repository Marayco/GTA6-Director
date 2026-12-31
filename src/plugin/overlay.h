#pragma once

// The editor's place in the host's picture.
//
// The host presents its frames through a DXGI swap chain on Direct3D 12. This finds the
// present call (in dxgi.dll, by making a swap chain of its own for a moment and reading
// where its present call is), routes it through the plugin, and draws Dear ImGui into each
// frame on its way out, on the host's own command queue.
//
// Nothing in the host's executable is patched: the detour sits in dxgi.dll, where there is
// free memory nearby for it (near the campaign executable there is none).
//
// Everything Dear ImGui is touched on one thread only, the one that presents.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/grade.h"
#include "core/lens.h"
#include "core/overlays.h"
#include "core/render_samples.h"
#include "core/tire_smoke.h"

namespace gta6d::overlay {

// How long a part of the editor's work takes (Cost, below), in milliseconds.
struct Timing {
  double average_ms = 0;     // over about the last second; 0 when it did not run in that time
  double worst_ms = 0;       // the longest in about the last second
  double last_ms = 0;        // the last time it ran, however long ago
  uint64_t runs = 0;         // since the plugin came
};

struct State {
  bool hooked = false;       // the host's present calls pass through the plugin
  bool bound = false;        // a swap chain has been seen and can be drawn on
  bool visible = false;
  bool recording = false;    // record mode: only the take's timer is drawn
  bool recording_shown = false;   // or the whole editor, listening to nothing (Show director)
  uint64_t presents = 0;     // frames presented since the detour went in
  uint64_t frames = 0;       // frames the interface was drawn into
  uint64_t skipped = 0;      // frames it should have been drawn into and was not
  uint32_t editor_faults = 0;   // times the editor faulted and a new one was made (director::Frame)
  uint32_t editor_fault = 0;    // the last fault's code
  uintptr_t swap_chain = 0;
  uintptr_t queue = 0;       // the command queue it presents with, which the frames are drawn on
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t buffers = 0;
  uint32_t format = 0;       // DXGI_FORMAT of the picture
  uint32_t thread = 0;       // the thread that presented last
  uint32_t dpi = 0;          // the game's window's, as Windows gives it (96 at 100 percent)
  float ui_scale = 0;        // the editor's scale: the DPI's times the editor size, held to the room
  float monitor[4] = {};     // where the editor showed the game's picture: x, y, width, height
  // The editor's pointer in the last frame drawn: "mouse" (moved by the mouse's own
  // movement, while the free camera is on), "cursor" (the system cursor), "flying" (none:
  // the right mouse button flies the camera), "away" (none: the game is not in front).
  std::string pointer = "away";
  float pointer_at[2] = {};  // pixels of the picture
  std::string problem;       // why nothing is drawn, when something is in the way
  std::string marks;         // how many of the marks on the ground the card drew last, and whether by the game's depth
  // What the editor's work costs on the game's threads, part by part (Cost, below).
  Timing frame;              // director::Frame: one frame of the editor
  Timing reads;              // of that, reading the game's values for the frame
  Timing render;             // ImGui::Render and the backend's RenderDrawData
  Timing tick_wait;          // the flight's tick taking the director's lock (it never waits)
  Timing scale;              // a new scale: the fonts and the device objects made again
  Timing card;               // on the graphics card, not on a thread: the grade's pass, the depth of field in it
  uint64_t ticks_skipped = 0;   // ticks that found that lock taken and left their time to the next
};

// The game's frame as presented, before the interface is drawn over it.
struct Stats {
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t format = 0;       // DXGI_FORMAT
  float mean[3] = {};        // red, green, blue, 0 to 1, over every other pixel of every other row
  uint64_t samples = 0;
  uint64_t ticks = 0;        // how often the game's scripts had run as it was taken (script_tick::State::ticks)
  // Only where Measure is asked to compare. How much the picture differs from one pixel to the next to its right (brightness, 0 to
  // 1, averaged): film grain raises it, a blur lowers it.
  float detail = 0;
  // How much it differs, pixel by pixel, from the picture measured before (same scale), or
  // -1 when there was none of the same size: what a switch changed, wherever on the screen.
  float change = -1;
};

// Installs the present and barrier hooks ahead of showing the interface, while the editor is still
// hidden and the free camera has not yet started spawning or taking input. Safe to call more than once.
bool Prepare(std::string* error);
// Shows or hides the interface. The first time it is shown the present call is found and
// routed through the plugin; after that hiding only stops the drawing.
bool Show(bool visible, std::string* error);
// Record mode: while on (and the interface is shown), only the take's timer is drawn, at the top
// right of the picture; the editor takes no input and the cursor is the game's. With `editor_shown`
// (Show director) the whole editor is drawn, the game in its picture and the timer over it, and still
// takes no input.
void SetRecording(bool on, bool editor_shown = false);
uint64_t PresentCount();
// The Windows thread of the last present call; 0 before the first.
uint32_t PresentThread();
// Whether this thread is in the host's present call: what is drawn now is not the host's.
bool InPresent();
// The moment of the game in the picture being presented, in its frames (game_clock::FrameOfTick): a whole number, or
// between two for a picture of frame generation's (core/shown_frame.h).
double MomentInPicture();
// How many pictures it takes for each frame, and whether the frames are counted where the host hands them over.
int PicturesEach(bool* by_host = nullptr);
// Whether the game's picture is made for an HDR screen (core/hdr_picture.h): what is kept of it is grey then.
bool PictureIsHdr();
// The DXGI swap chain's output HWND (the actual visible game window), or 0 before binding.
uintptr_t OutputWindow();
// The picture's grade (core/grade.h): done to each of the game's frames from the next one on, before
// the editor is drawn over it and before a still or a video takes it. One that changes nothing costs
// nothing. From any thread.
// True once the post-process has an aligned depth copy. Otherwise leave the native lens on.
bool DepthLensReady();
// The lens was given a while ago and there is still no such copy (core/scene_depth.h DepthIsLate).
bool DepthLensLate();
// Why the scene has no depth, as one sentence.
std::string WhyNoDepth();
// Whether the picture graded last has the focus view's tint in it. On the presenting thread.
bool FocusInPicture();
// The editor's own lens (core/lens.h) as the grade pass does it. `most` 0 turns it off.
struct EditorLens {
  BokehLens seen;
  float highlights = 0;
  int blades = 0;         // below 3 is a round iris
  bool blurs = true;      // false: the game's own lens blurs, and this one only says where it is sharp
  bool shows_focus = false;   // tint what is out of focus (the editor's focus view)
  static constexpr int kFinest = 256;   // looks for a pixel of a still or a video
  int looks = 128;        // the most samples of the picture for a pixel
  int sample = 0;         // several frames make one picture: which of them this one is, and of how many. Each looks
  int samples = 1;        // in other places (core/lens.h LookPatternOf)
  // Made in small passes, for a quarter of the card's time: what is watched, and a still or a video whose frames have too
  // few looks for its largest discs (core/lens.h TooFewLooks). The passes show a light's disc evenly in one frame, but
  // its edge and a blurred outline are softer.
  bool passes = false;
  bool alone = false;     // the game's own lens has been told to be sharp: until then both blur, and no frame is read
};
bool DepthLens(const EditorLens& lens);
// What is watched too pixel by pixel, as a still is (false), to compare the two and what they cost (Timing card).
void SmallPasses(bool on);
bool SmallPassesOn();
// `overlays`: what the film lays over the graded picture (plugin/overlay_pass.h); null when it has nothing to lay over any.
// How long a video's shutter would be open at this moment (0: not at all): the window smears what moves by as much, by the way of each
// of its pixels.
void OpenShutterFor(float seconds, int preview_taps = 20);
void SetGrade(const Grade& grade, std::vector<DriftTrail> smoke, int phone_seconds, bool portrait, double export_time, uint64_t light_key,
              const OverlayLayers* overlays);
struct GradeNow {
  Grade grade;
  bool active = false;       // it changes the picture
  uint64_t frames = 0;       // frames it was done to since the plugin came
  std::string problem;       // why it is not done, when it should be
};
GradeNow GetGrade();
// Why the film's overlays are not drawn, when they should be.
std::string OverlaysProblem();
// The same overlays over a picture that is not on the screen: a still's or a video's of several of the game's frames, once
// it is graded. LayOverReady first, which may wait some seconds for the graphics driver; LayOverDone at the end. The phone's
// viewfinder goes over them, with the zoom of `phone_fov`, or of the view now for 0. Not on the presenting thread. False with the reason; the picture is as it was then, unless it
// is `spoiled`: not to be used.
bool LayOverReady(std::string* why);
bool LayOver(const OverlayLayers& overlays, int phone_seconds, bool portrait, double export_time, float phone_fov, Picture16* picture, std::string* why,
             bool* spoiled);
void LayOverDone();
State Get();   // takes the film's lock for a moment (director::Monitor): never with it held, as the editor is drawn
bool Shown();   // State::visible alone, from any thread and under any lock
// The size of the game's picture alone, from any thread and under any lock.
void PictureSize(uint32_t* width, uint32_t* height);

// The editor's hands (core/hands.h): a script of pointer and key steps carried out a frame at a
// time, in place of the machine's mouse and keyboard, which are not read while the hands are on.
// They stay on until HandsOff, or until nothing was asked of them for two minutes.
struct HandsNow {
  bool on = false;
  size_t waiting = 0;        // steps not yet carried out
  uint64_t done = 0;         // steps carried out since the plugin came
};
bool HandsDo(const std::string& script, std::string* error);
void HandsOff();
HandsNow Hands();

// The parts of the editor's work that are timed, for `ui state`.
enum class Cost {
  Frame,      // director::Frame, the reading of the game's values in it included
  Reads,      // the game's values read once for a frame: the settings, the flight, the world's time
  Render,     // ImGui::Render and the Direct3D 12 backend's RenderDrawData
  TickWait,   // the flight's tick taking the director's lock: 2 ms at most
  Scale,      // a new scale of the interface: the fonts and the renderer's device objects made again
  Card,       // the graphics card on the grade: the look, the smoke and the depth of field
  Count,
};
// A moment to time from: QueryPerformanceCounter's count.
int64_t Now();
// `cost` ran from `since` (a Now) until now. From any thread, under any lock: it takes only a
// lock of its own.
void Took(Cost cost, int64_t since);
// The flight's tick found the director's lock taken and left its time to the next tick.
void TickSkipped();

// What Measure and MeasureDeep say when the game drew nothing in the time they wait: a stall, which may pass.
inline constexpr char kNoFrameCame[] = "no frame was presented within 3 s";
// The other reason a later try may help: with little memory free the card stands as well.
inline constexpr char kCardStood[] = "the graphics card did not copy the picture in time";

// Measures the next frame the host presents. Puts the detour in if it is not yet; waits up
// to 3 s for a frame. Not to be called on the presenting thread. With `pixels`, the frame's
// pixels come back too (8 bits a channel: red, green, blue, rows top to bottom); with
// `with_editor`, the frame is taken after the editor has been drawn into it (when it is up).
// `plain`: the frame as the game drew it, that one without the film's look. `compare`: Stats' detail and change too, which
// take their time. The memory `pixels` brings is used again.
bool Measure(Stats* out, std::string* error, std::vector<uint8_t>* pixels = nullptr, bool with_editor = false, bool plain = false,
             bool compare = false);
// The same with the game's frame at 16 bits a channel (red, green, blue, rows top to bottom): its
// own 10 bits each, widened (core/export_settings.h Widen10), none rounded away. For a still or a
// video's frames at their best.
bool MeasureDeep(Stats* out, std::string* error, std::vector<uint16_t>* rgb16 = nullptr);

// Director's copy of the game camera depth plane.
struct DepthStats {
  uint32_t width = 0;          // of the part in use (the tag's extent)
  uint32_t height = 0;
  uint64_t resource_width = 0;
  uint32_t resource_height = 0;
  uint32_t format = 0;         // DXGI_FORMAT of the resource
  uint32_t state = 0;          // D3D12_RESOURCE_STATES, as tagged
  uint32_t lifecycle = 0;
  uint32_t frame = 0;
  float min = 0;               // raw values over the part in use
  float max = 0;
  float centre = 0;            // raw value of the middle pixel
  float zero_share = 0;        // of the pixels, the share exactly 0 and exactly 1: where nothing
  float one_share = 0;         // was drawn, depending on which way the depth runs
  float near_plane = 0;        // camera calibration for the supported build
  float far_plane = 0;
  int inverted = 2;            // 0 no, 1 yes, 2 not said
  float centre_metres = -1;    // the middle pixel's distance along the view; -1 unknown
};

// Copies the depth of the next frame presented and measures it. With `pixels`, a picture of
// it (8 bits a channel, grey: near is light, far is dark, nothing drawn is black). With `raw`, its
// own numbers (core/scene_depth.h DepthRange makes metres of them), rows top to bottom. Waits up
// to 3 s. Not to be called on the presenting thread.
bool MeasureDepth(DepthStats* out, std::string* error, std::vector<uint8_t>* pixels = nullptr, std::vector<float>* raw = nullptr);

// A soldier's portrait for the editor's catalog (core/portrait.h): one cell's pixels (kPortraitWidth
// by kPortraitHeight, red, green, blue, alpha). Kept here, and copied into the sheet the editor
// draws its cards from when a later frame is drawn, one cell a frame. From any thread. False for a
// cell there is none of, or pixels of another size.
bool SetPortrait(int cell, const std::vector<uint8_t>& rgba);
// The cell's portrait is in the sheet on the graphics card: the editor may draw it.
bool PortraitReady(int cell);
// How many cells have a portrait, and how many of them are in the sheet on the graphics card.
void Portraits(size_t* kept, size_t* uploaded);
// The pictures of the kinds of soldier that came inside the plugin's own file (its resource
// kPortraitPackResource; core/portrait_pack.h reads them): where their bytes are and how many,
// for as long as the plugin is loaded. False for a plugin built without them.
bool PackedPortraits(const uint8_t** data, size_t* size);

// Landscape studio previews for the vehicle picker (core/portrait.h kVehiclePreview*): mirrored
// from the soldier portrait sheet above, on its own GPU texture slot.
bool SetVehiclePreview(int cell, const std::vector<uint8_t>& rgba);
bool VehiclePreviewReady(int cell);
bool PackedVehiclePreviews(const uint8_t** data, size_t* size);

// Metadata paired with a zero-stall async GPU downscale + readback for the passive BC1 scrub cache.
struct ScrubCaptureMeta {
  uint64_t doc_serial = 0;
  uint64_t doc_revision = 0;
  int camera_id = 0;
  int frame = -1;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t dxgi_format = 0;
  uint64_t pass_id = 0;
  int sweep_from = -1;
};

using ScrubCaptureCallback = void (*)(const ScrubCaptureMeta& meta, std::vector<uint8_t>&& raw, size_t row_pitch);

// Registers the callback invoked on the presenting thread once a per-backbuffer GPU readback has
// already finished naturally on its fence (zero GPU stall). Pass nullptr before shutting down.
void SetScrubCaptureCallback(ScrubCaptureCallback cb);

// Passive BC1 (DXT1) scrub cache frame presented directly into the editor monitor via a dedicated
// DXGI_FORMAT_BC1_UNORM texture slot with per-backbuffer upload buffers (zero CPU decode, zero stalls).
void SetRamPreviewFrame(std::shared_ptr<const std::vector<uint8_t>> bc1, uint32_t width, uint32_t height, uint64_t tag);
void ClearRamPreviewFrame();
// The sheet of a list's small pictures (core/scene_preview.h), the same way: another one has another tag.
void SetStillSheet(std::shared_ptr<const std::vector<uint8_t>> bc1, uint32_t width, uint32_t height, uint64_t tag);

// Takes the detour out and lets go of everything. False when it could not be taken out
// cleanly: the plugin must then stay mapped.
bool Shutdown();

}  // namespace gta6d::overlay
