#pragma once

// Where the editor keeps what it saves, and the reading and writing of it. Everything goes
// under Documents\GTA6 Director: films in its Films folder, the settings beside them. Where Windows
// does not let the game write there, it goes under AppData\Local\GTA6 Director for as long as the game
// runs. Paths are UTF-8 strings, as the rest of the editor keeps text.

#include <cstdint>
#include <string>
#include <vector>

namespace gta6d::ui {

// Documents\GTA6 Director, made when missing; AppData\Local\GTA6 Director when that cannot be written in.
// The same for as long as the game runs, once there is one. Empty when neither can be written in: asked again a
// few seconds later.
std::string HomeFolder();
// Whether that is the one in Documents.
bool HomeIsDocuments();
// The other of the two, when it is there: a game that could not write to Documents left its films in it. Empty else.
std::string OtherHomeFolder();
// Its Films folder, made when missing; empty as above.
std::string FilmsFolder();
// Its Stills folder, where File > Export still writes, made when missing; empty as above.
std::string StillsFolder();
// The Render Queue folder, with the queue's list and the films it keeps, made when missing; empty as above.
std::string QueueFolder();
// Where videos go: Documents\GTA6 Director\Videos, made when it is not there. Empty when it cannot be.
std::string VideosFolder();
std::string PickVideoFolder();
// A .cube file the person chooses, or empty: in the same window, on a thread of its own as well.
std::string PickCubeFile();
// The plugin goes: the picker is closed as its cross would, and none opens after it. False when it is still open after
// `wait_ms`: its thread runs in this code, which has to stay then.
bool CloseFolderPicker(uint32_t wait_ms);
// The extension of a film's file.
constexpr char kFilmExtension[] = ".gta6film";

// The whole of a file as text. False with a reason a person can act on. None larger than a film may be
// (core/film_io.h kMostFilmBytes) is read, nor written.
bool ReadText(const std::string& path, std::string* text, std::string* error);
// Writes a file whole: to a file beside it first, then into its place, so that a crash
// halfway never leaves half a film. False with a reason, and the file there before is as it was.
bool WriteText(const std::string& path, const std::string& text, std::string* error);
// Gives a file another name, one that is not taken. False with a reason.
bool RenameFile(const std::string& from, const std::string& to, std::string* error);
bool FileExists(const std::string& path);
// When it was last written, in seconds since 1970 (UTC); 0 when it is not there.
int64_t FileWritten(const std::string& path);

struct SavedFilm {
  std::string name;        // the file's name without its extension
  std::string path;
  int64_t modified = 0;    // seconds since 1970 (UTC)
};
// The films in the Films folder, and in that of the other home folder, the one saved last first.
std::vector<SavedFilm> SavedFilms();

// When a film was saved, as a person reads it: "Today 14:05", "Yesterday 09:12", "3 Dec 2026".
std::string WhenText(int64_t seconds);

// Opens a folder in Explorer. Explorer is started as a program of its own, so nothing here
// waits on it.
bool ShowFolder(const std::string& folder, std::string* error);

// When the process `pid` was started, seconds since 1970 (UTC); 0 when nothing runs with that number.
int64_t ProcessStarted(uint32_t pid);

}  // namespace gta6d::ui
