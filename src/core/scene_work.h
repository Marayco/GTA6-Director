#pragma once

// What a person does with saved scenes and their projects, several at once, in words: the list of scenes (ui/scenes_ui.h) and the
// commands both do it with this. The files themselves are seen to by core/film_projects.h.

#include <string>
#include <vector>

#include "core/film.h"
#include "core/film_projects.h"

namespace gta6d {

// What work on the films' files came to.
struct ScenesDone {
  std::string said;                   // a sentence; empty when there is nothing to say
  bool well = true;
  std::vector<std::string> chosen;    // the files to be chosen in the list afterwards
  std::string from, to;               // a project that is called something else now: gone when `to` is empty, new when `from` is
};

// Each one goes on with the rest when one film cannot be moved, and says how many went and why the first did not.
// `open_film` and `open_lut`: the file and the LUT of the film that is open, which may not be saved yet.
struct ScenesAt {
  std::vector<std::string> folders;   // the Films folders
  std::string open_film, open_lut;
};
ScenesDone MoveScenes(FilmFiles* files, const ScenesAt& at, const std::vector<std::string>& films, const std::string& project);
// Makes a project, and moves the films to it when there are any.
ScenesDone MakeScenesProject(FilmFiles* files, const ScenesAt& at, const std::vector<std::string>& films, const std::string& name);
ScenesDone RenameScene(FilmFiles* files, const ScenesAt& at, const std::string& film, const std::string& title);
ScenesDone DuplicateScenes(FilmFiles* files, const std::vector<std::string>& films);
// Of the film that is open the LUT is kept where one without a file has it.
ScenesDone DeleteScenes(FilmFiles* files, const ScenesAt& at, const std::vector<std::string>& films, const ToBin& bin);
ScenesDone RenameScenesProject(FilmFiles* files, const ScenesAt& at, const std::string& project, const std::string& name);
// Its scenes, when it has any, go to no project first; it stays when one of them cannot.
ScenesDone DeleteScenesProject(FilmFiles* files, const ScenesAt& at, const std::vector<std::string>& films, const std::string& project,
                               const ToBin& bin);

// The film that is open follows its file. Its changes stay as they are, saved or not.
void FollowFilm(Document* doc, const FilmChange& change);

}  // namespace gta6d
