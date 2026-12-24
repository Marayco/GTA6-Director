#pragma once

// An address in a loaded library's table as the library's own file has it.
//
// An overlay may put its own function into a table of dxgi.dll and go on to the one that was there. The file still says
// which one that was.

#include <cstdint>

namespace gta6d {

// `cell`: where the address stands, inside a library Windows has loaded. False when it stands in none, when the file is
// no longer the one that was loaded, or when what it has there is not code of that library.
bool CellAsInFile(const void* cell, uintptr_t* value);

}  // namespace gta6d
