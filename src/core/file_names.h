#pragma once

// Names for the files the editor saves.

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

// A film's title made into a name Windows takes for a file (the extension comes after it):
// characters Windows refuses in a name become spaces, runs of spaces one, and the ends lose
// their spaces and dots; a device name (CON, NUL, COM1...) gets a mark after it; at most 120
// bytes, never cut inside a UTF-8 character. "Untitled film" when nothing is left.
std::string SafeFileName(std::string_view title);

// Where the editor keeps what it saves: the first of these folders (the one in Documents, then the one of the
// person's own programs) that can be written in, an empty name never; empty for none. Windows can keep a game from
// writing to Documents (Controlled folder access), and Documents can be on a drive that is away.
std::string FirstWritable(const std::vector<std::string>& folders, const std::function<bool(const std::string&)>& can_write);

}  // namespace gta6d
