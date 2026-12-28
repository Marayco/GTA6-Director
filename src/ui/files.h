#pragma once

// Where the editor keeps what it saves, and the reading and writing of it. Everything goes
// under Documents\GTA6 Director: films in its Films folder, the settings beside them. Where Windows
// does not let the game write there, it goes under AppData\Local\GTA6 Director for as long as the game
// runs. Paths are UTF-8 strings, as the rest of the editor keeps text.

#include <cstdint>
#include <string>
#include <vector>

#include "core/film_projects.h"
#include "core/text_file.h"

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
// Where diagnostics go: `chosen`, or Documents\GTA6 Director\Diagnostics when that is empty. Made when it is not there;
// empty when it cannot be, or takes no files.
std::string DiagnosticsFolder(const std::string& chosen);
std::string PickDiagnosticsFolder();
// A .cube file the person chooses, or empty: in the same window, on a thread of its own as well.
std::string PickCubeFile();
// A file of scenes (core/share_scenes.h) the person chooses, in the same way: one to import when `name` is empty, else where
// those called `name` are exported to.
std::string PickScenesFile(const std::string& name);
// The plugin goes: the picker is closed as its cross would, and none opens after it. False when it is still open after
// `wait_ms`: its thread runs in this code, which has to stay then.
bool CloseFolderPicker(uint32_t wait_ms);
// Films and other text files: core/text_file.h and core/film_projects.h, which need no window and no game.
using gta6d::FileExists;
using gta6d::FileWritten;
using gta6d::kFilmExtension;
using gta6d::ReadText;
using gta6d::RenameFile;
using gta6d::SavedFilm;
using gta6d::WriteText;

// The folders films are in: the Films folder, then that of the other home folder when there is one.
std::vector<std::string> FilmsFolders();
// All of them, the one saved last first.
std::vector<SavedFilm> SavedFilms();
// Takes files and folders to the recycle bin. One that does not fit in there stays where it is: nothing is ever deleted for good.
bool ToRecycleBin(const std::vector<std::string>& paths, std::string* error);

// When a film was saved, as a person reads it: "Today 14:05", "Yesterday 09:12", "3 Dec 2026".
std::string WhenText(int64_t seconds);

// Opens a folder in Explorer. Explorer is started as a program of its own, so nothing here
// waits on it.
bool ShowFolder(const std::string& folder, std::string* error);
// The folder a file is in, with the file chosen in it.
bool ShowFile(const std::string& path, std::string* error);

// When the process `pid` was started, seconds since 1970 (UTC); 0 when nothing runs with that number.
int64_t ProcessStarted(uint32_t pid);

}  // namespace gta6d::ui
