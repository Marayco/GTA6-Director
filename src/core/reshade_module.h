#pragma once

// ReShade among the libraries of this process, and the real objects behind the ones it hands out.
//
// ReShade stands in front of DXGI and Direct3D 12 under the name of one of their libraries (dxgi.dll, d3d12.dll) or its
// own, so it is told by what it exports, never by its file's name. The factory, device, queue, command list and swap chain
// asked for while it is there are its own objects, each with the real one behind it. It draws its effects in its own
// Present and then calls the real one: what is drawn there is drawn after them.

#include <cstdint>
#include <string>

struct IUnknown;
struct _GUID;

namespace gta6d {

struct ReShadeModule {
  uintptr_t base = 0;     // 0: it is not there
  std::string file;       // dxgi.dll, ...
  std::string version;    // as it says itself; empty when it cannot be read
};

// The first loaded library that has `exported`, which in ReShade is a `const char*` with its version.
ReShadeModule FindReShade(const char* exported = "ReShadeVersion");

// Whether an address is in the library loaded at `base`.
bool InsideModule(uintptr_t base, uintptr_t address);

// The real object behind `object`, as `kind`, with a reference that has to be given back; null when `object` is none of
// ReShade's or what is behind it was not found. ReShade gives it out itself since 6.6; in the versions before it is
// looked for among the first words of the object, where ReShade keeps it.
IUnknown* BehindReShade(uintptr_t base, IUnknown* object, const _GUID& kind);

}  // namespace gta6d
