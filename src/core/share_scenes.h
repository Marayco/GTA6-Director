#pragma once

// Saved scenes as one file to give to somebody else: "Military.g6scenes", a zip (core/stored_zip.h) with
//
//   scenes.json                              its format, the director that wrote it, the project's name, the scenes' names
//   scenes/Night watch.gta6film              the films, as they are in the Films folder
//   scenes/Night watch movement/<id>.g6move  their recorded movement
//   scenes/LUTs/Dusk.cube                    their LUTs
//   scenes/Previews/Night watch.preview      the pictures the list of scenes shows of them
//   videos/Clip.bk2                          the person's own videos on their screens
//
// so a zip program can take it apart too. No music, no settings, nothing of the game's, and no path of the person's disk goes
// into it: what a film names by a path is only its name in there. What was not found is said.
//
// A file from somebody else is looked through as a whole before anything is written: every name, every size, every film, LUT,
// picture and video with the reader that will read it later, and the movement's header and sum. Then it is written into a hidden folder beside the films and put
// in place by renaming, so that a half finished import is never seen, and nothing that was there is written over.

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "core/film_projects.h"
#include "core/scene_work.h"

namespace gta6d {

inline constexpr char kShareExtension[] = ".g6scenes";
inline constexpr int kShareFormat = 1;            // raised when a director from before could not read the file
inline constexpr size_t kMostShareScenes = 1000;
inline constexpr size_t kMostShareFiles = 20000;

// How far it is, for the thread that draws, and that thread's way to end it.
struct ShareWork {
  std::atomic<uint64_t> done{0}, all{0};          // bytes
  std::atomic<bool> stop{false};
  std::atomic<bool> over{false};                  // for whoever shows it
  const std::atomic<bool>* leaving = nullptr;     // stops it too
  bool Stopped() const { return stop || (leaving && *leaving); }
  int Percent() const;
};

// Writes the scenes into the file `to`, over one that is there. `folders`: the Films folders; the recorded movement and the
// videos are looked for in the home folders those are in. `project`: what they are called together; empty for single scenes.
// `version`: this director's.
ScenesDone ExportScenes(FilmFiles* files, const std::vector<std::string>& folders, const std::vector<std::string>& films,
                        const std::string& project, const std::string& version, const std::string& to, ShareWork* work);

// Takes the scenes out of the file `from`: a project becomes one of its name, "Military 2" when there is a Military; single
// scenes go into the project `into` (empty: none), with a number after the name of one that is there.
ScenesDone ImportScenes(FilmFiles* files, const std::vector<std::string>& folders, const std::string& from, const std::string& into,
                        ShareWork* work);

}  // namespace gta6d
