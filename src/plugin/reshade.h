#pragma once

// ReShade beside the game (core/reshade_module.h). Without it nothing here does anything.
//
// The editor is drawn in the real present call behind ReShade's own, so its effects are in the picture by then. So are its
// menu and its texts (frame rate, clock, messages): where ReShade tells what it does, as it does to any add-on, the picture
// is copied before those are drawn, for the stills, the videos and the editor's monitor. "reshade" in switched-off.txt
// leaves that out.

#include <cstdint>
#include <string>

#include "core/keymap.h"
#include "core/reshade_picture.h"

struct ID3D12GraphicsCommandList;
struct IUnknown;
struct _GUID;

namespace gta6d::reshade {

// --- any thread

// Looks for it among the loaded libraries: before the present call is looked for.
void Look();
bool Loaded();
// "ReShade 6.7.0 (dxgi.dll)"
std::string Name();
bool Inside(uintptr_t address);
// The real object behind one of ReShade's, with a reference of its own; else null.
IUnknown* Behind(IUnknown* object, const _GUID& kind);
// The real present call was not found, and frames are drawn on before ReShade's effects: it is not listened to.
void DrawnBefore();

// Whether it tells what it does now.
bool Tells();
// Whether its effects are in the pictures; where it does not tell, that they may be.
bool Effects();
// Its menu is open: the mouse and the keys are the menu's.
bool MenuOpen();
// This thread is in its present call, before the real one: what is drawn now is ReShade's.
bool Drawing();

// Nothing of the plugin's is called by it any more. False when no picture came in that time: it may still call.
bool Leave(uint32_t ms);

// --- the presenting thread

// Copies the picture on ReShade's own command list, its effects drawn and nothing else of its own yet. `swap_chain`: the
// real one. True when that was done; `wanted` says whether it should have been.
using Copy = bool (*)(uintptr_t swap_chain, ID3D12GraphicsCommandList* list, bool* wanted);
// Is told on the same list that the effects are about to be drawn: the picture is still the game's own.
using Before = void (*)(uintptr_t swap_chain, ID3D12GraphicsCommandList* list);
// At the beginning of the real present call: what is in this picture.
ReShadePicture::Frame Presents(Copy copy, Before before);
// What opens its menu; no key while it does not tell.
Chord MenuKey();

}  // namespace gta6d::reshade
