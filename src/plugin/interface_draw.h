#pragma once

// The game's own draw that lays its interface (money, small map, messages, prompts, subtitles, phone, menus) over its picture.
//
// The game draws all of its interface into a picture of its own. Where its host takes two pictures, the host lays that one
// over the scene, and plugin/interface_layer.h leaves the host's draw out. Where the host takes one, the game does it itself,
// with one routine and one draw, once a frame, before anything of it comes to the window. The game jumps over that routine
// while its host does it. The plugin's hook on it (a KinHook inline hook, in memory only) does nothing in its place while it
// is told to: the scene is left as it is, and the interface itself goes on as ever. Nothing of the game's is read or
// written for it.
//
// It is the second way to have a picture without the interface: plugin/interface_layer.h decides when, and nobody else
// calls Hide. Everything goes with it, the pause menu too.

#include <cstdint>
#include <string>

namespace gta6d::interface_draw {

// Hooks the routine. False, with the reason, when it could not be: somebody else's hook there keeps the plugin's out.
bool Install(std::string* error);
// Gives it back, and the interface is laid over the picture. False when a call may still lead into the plugin: it must then
// stay mapped.
bool Remove();
// The plugin leaves: gives it back, and it is not hooked again.
bool Leave();
// From here on it is left out, or is not any more. Any thread; does nothing while the hook is not in.
void Hide(bool hide);
bool Hiding();
bool In();
// How often the routine was called since it was hooked first, and how often of that it did nothing.
void Count(uint64_t* calls, uint64_t* skipped);

// Who lays the interface over the scene: 1 the game's host, which is given a picture of its own for it, 0 the game itself.
// -1 where that is not known. Only read.
int PictureOfItsOwn();

}  // namespace gta6d::interface_draw
