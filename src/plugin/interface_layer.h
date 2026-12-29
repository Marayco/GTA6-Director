#pragma once

// The game's own interface (map, messages, mission text, ammo, crosshair, subtitles) left out of the picture: of a still
// or a video while it is made, and of the picture on the screen while the View menu's switch has it (on, unless the person
// chose otherwise: Settings::hide_hud).
//
// The runner lays the interface over the finished frame with one draw into the window's picture (core/interface_layer.h).
// The transitions of the window's pictures are seen in the graphics runtime's barrier calls; between the one that makes a
// picture a target and the one that hands it to the window, that one command list's calls go through the plugin (a table
// of its own, put back at the end). When exactly one draw has been the interface's for a while, it is known; then, and
// only while it is wanted, that draw is left out.
//
// A game that hands over one picture has laid its interface over the scene before that comes to the window: there is no such
// draw, and none is ever known. For that there is a second way: the game's own draw of it is left out
// (plugin/interface_draw.h). It is used once the first was looked for in vain for some time (core/interface_layer.h
// ChooseHideWay), and by the same rules.

#include <cstdint>
#include <string>

#include "core/interface_layer.h"

struct ID3D12GraphicsCommandList7;
struct D3D12_BARRIER_GROUP;
struct IDXGISwapChain;

namespace gta6d::interface_layer {

// --- for the editor, the exports and the commands: any thread -----------------------------------

// Whether it can be left out, in the one way or the other, and that left the picture whole.
bool Known();
// The same, and that it does go is more than believed: the runner's draw is told by what it is, and of the second way it was
// seen in the picture.
bool Works();
// The View menu's switch, for as long as the plugin is in; it hides while the editor is shown and its camera is on.
void HideInView(bool hide);
bool HiddenInView();
// Whether leaving it out leaves the picture whole, found out once for the switch that was on from the start: until then the
// interface stays in view. Called now and then by a thread that may wait; reads the picture some times when it is due. The
// second way's hook goes in here too, when that is due.
void ProveForView();
// Whether the second way may be used, for as long as the plugin is in (`hud draw`): its hook goes in or comes out at once.
// False, with the reason, when it could not.
bool UseDrawing(bool may, std::string* error);
// What was seen, as JSON.
std::string State();

// The interface stays out of the picture while one of these lives, if `wanted` and it is known; if not `wanted` it is in
// the picture, whatever the View menu's switch says. The first one of a
// session compares the picture with and without it: when the picture itself goes, it is never done again. Not on the
// presenting thread. `compares`: only that comparison is wanted, and no line of how many frames it was left out of.
class LeftOut {
 public:
  explicit LeftOut(bool wanted, bool compares = false);
  ~LeftOut();
  LeftOut(const LeftOut&) = delete;
  LeftOut& operator=(const LeftOut&) = delete;

 private:
  bool on_ = false, kept_ = false, compares_ = false;
  HideWay way_{};   // the one it began with, to its end but for a layer that is lost
  uint64_t frames_ = 0, left_out_ = 0, more_ = 0, notices_ = 0;
  uint64_t drawn_ = 0, not_drawn_ = 0;   // the same for the second way
};

// --- for the overlay --------------------------------------------------------------------------

// `resource_barrier`: ID3D12GraphicsCommandList::ResourceBarrier, 0 when it was not found. Without its hook the
// feature works with a runner that uses the newer Barrier call alone.
void Start(uintptr_t resource_barrier);
// After each Barrier call of the runner's.
void Barriers(ID3D12GraphicsCommandList7* list, uint32_t count, const D3D12_BARRIER_GROUP* groups);
// A frame is about to be presented, before anything of the editor is drawn into it.
void Presents(IDXGISwapChain* swap, bool editor_shown, bool camera_on);
// Everything back as it was; false when a call may still come through the plugin.
bool Stop();

}  // namespace gta6d::interface_layer
