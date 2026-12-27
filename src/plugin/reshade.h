#pragma once

// ReShade beside the game (core/reshade_module.h). Without it nothing here does anything.

#include <cstdint>
#include <string>

struct IUnknown;
struct _GUID;

namespace gta6d::reshade {

// Looks for it among the loaded libraries: before the present call is looked for.
void Look();
bool Loaded();
// "ReShade 6.7.0 (dxgi.dll)"
std::string Name();
bool Inside(uintptr_t address);
// The real object behind one of ReShade's, with a reference of its own; else null.
IUnknown* Behind(IUnknown* object, const _GUID& kind);

}  // namespace gta6d::reshade
