#pragma once

// The reading and writing of the files the editor keeps: films, settings, LUTs. Paths are UTF-8 strings, as the rest of
// the editor keeps text. Each says why it could not, in words a person can act on.

#include <cstdint>
#include <string>

namespace gta6d {

std::wstring WideText(const std::string& text);
std::string NarrowText(const std::wstring& text);
// What Windows says of one of its error codes, without the full stop.
std::string WindowsMessage(uint32_t code);

// The whole of a file as text. None larger than a film may be (core/film_io.h kMostFilmBytes) is read, nor written.
bool ReadText(const std::string& path, std::string* text, std::string* error);
// Writes a file whole: to a file beside it first, then into its place, so that a crash halfway never leaves half a film.
// When it cannot, the file there before is as it was. Without `replace` a file that is there is never written over.
bool WriteText(const std::string& path, const std::string& text, std::string* error, bool replace = true);
// Has Windows put what was written to a file on the disk, before the file gets its place or a film names it: a PC that stops
// then would leave a file of the right name and size without its bytes. False only when the disk did not take it. A file that
// something else keeps shut for longer than a moment (a virus scanner) is left as it is: it is whole.
bool FlushFile(const std::wstring& path);
// Gives a file or a folder another name, one that is not taken.
bool RenameFile(const std::string& from, const std::string& to, std::string* error);
bool FileExists(const std::string& path);
bool FolderExists(const std::string& path);
// Whether the folder is there now: made when it was not. Not the folders it is in.
bool MakeFolder(const std::string& path);
// Whether a file can be made in it, by making one: a folder Windows keeps the game out of is there all the same. The folder
// is made when it is not there. Asked again before the answer is no, for that sends everything elsewhere until the game closes.
bool CanWriteIn(const std::string& folder);
// When it was last written, in seconds since 1970 (UTC); 0 when it is not there.
int64_t FileWritten(const std::string& path);
// Seconds since 1970 from the 100 ns steps since 1601 that Windows counts in.
int64_t UnixSeconds(uint64_t windows_time);

}  // namespace gta6d
