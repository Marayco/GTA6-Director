#pragma once

// By the name of its own file the plugin knows how it came into the game: Director's own tool loads a copy it made, under
// a name of its own (gta6director-<process>-<moment>.dll); every other file was put into a mods folder, whatever its
// ending, by hand or as the one shipped for that (gta6director.asi). The tool goes by the same name for which files are
// its own to delete.

#include <cstdint>
#include <string>
#include <string_view>

namespace gta6d {

// The name of such a copy; `tag` (small letters and digits) may be empty.
std::wstring CopyName(uint32_t process, uint64_t moment, std::wstring_view tag);
// Whether the file at `path` is one of those.
bool IsCopyOfTheTool(std::wstring_view path);
// Whether the plugin's file at `path` was loaded by a mod loader. One of no known name (a program of the tests that loads
// the file itself) was not.
bool IsLoadedAsMod(std::wstring_view path);

}  // namespace gta6d
