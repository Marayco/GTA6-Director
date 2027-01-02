#pragma once

// The game's image inside the layer's process.
//
// GTA VI's Xbox Series executable does not run as a process of its own: a compatibility layer
// (Vodka, larp, VIctory, darner) maps it, relocated, into its own process through the Windows
// loader, as `<layer>-image-<hash>.dll`. The plugin is loaded into that process and finds the game
// there: the module whose debug record names `game_scarlett_master.pdb`, or the largest module with
// a layer's image name. Every address the plugin uses is an offset into that image, and belongs to
// one build of it (core/game_build.h).

#include <cstdint>
#include <string>
#include "core/game_hosts.h"

namespace gta6d::game_image {

HostLayout Layout();

struct Image {
  uintptr_t base = 0;
  uint32_t size = 0;          // SizeOfImage
  uint32_t build_size = 0;    // original SizeOfImage before any native wrapper sections
  uint32_t timestamp = 0;     // the PE header's: 1794606036 is Xbox Series 1.0.2.1
  uintptr_t text_begin = 0;   // the .text section, as addresses
  uintptr_t text_end = 0;
  uintptr_t nvi_begin = 0;    // scarlett-gut .nvi thunk section, when present (Larp More Better v0.9+)
  uintptr_t nvi_end = 0;
  std::string name;           // the module's file name
};

// Looks for the game's image among the process's modules. False while there is none (the layer
// has not mapped the title yet, or this is not a layer's process).
bool Find(Image* out);

// The image Find last found (base 0 before that).
const Image& Get();
// Whether `address` lies in it.
bool Contains(uintptr_t address);

// If `address` has a scarlett-gut `.nvi` detour (`E9 <rel32>` into `.nvi` -> `FF 25 <disp32>`
// reading a non-null pointer slot inside the image) and the bytes right after the 5-byte jump
// match `after_jump[0..after_size)`, returns that pointer slot; otherwise nullptr.
void** NativeDetourSlot(uintptr_t address, const uint8_t* after_jump, size_t after_size);

}  // namespace gta6d::game_image
