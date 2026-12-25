#include "core/scene_work.h"

#include <algorithm>

#include "core/file_names.h"
#include "core/render_queue.h"
#include "core/text_file.h"

namespace gta6d {
namespace {

std::string Scenes(size_t count) { return std::to_string(count) + (count == 1 ? " scene" : " scenes"); }
std::string Trimmed(std::string text) {
  text.erase(0, std::min(text.size(), text.find_first_not_of(' ')));
  while (!text.empty() && text.back() == ' ') text.pop_back();
  return text;
}

// What happened to several films: how many it was done with, which was the last, and why the first of the others was not.
struct Tally {
  size_t done = 0, not_done = 0;
  std::string last, not_name, why;

  void Add(bool ok, const std::string& name, const std::string& error) {
    if (ok) {
      ++done;
      last = name;
    } else if (++not_done == 1) {
      not_name = name;
      why = error;
    }
  }
  // "Night watch is ... . Dawn was not: another program has it open."
  std::string Said(const std::string& one, const std::string& many, const std::string& not_one, const std::string& not_many) const {
    std::string said;
    if (done) said = (done == 1 ? last + " " + one : Scenes(done) + " " + many) + ".";
    if (!not_done) return said;
    if (!said.empty()) said += " ";
    said += not_done == 1 ? not_name + " " + not_one + ": " + why + "." : Scenes(not_done) + " " + not_many + " (" + not_name + ": " + why + ").";
    return said;
  }
};

FilmMove MoveOf(const ScenesAt& at, const std::string& from, const std::string& to) {
  FilmMove move;
  move.from = from;
  move.to = to;
  if (!at.folders.empty()) move.luts_else = at.folders[0] + "\\LUTs";
  if (SamePath(from, at.open_film) && !at.open_lut.empty()) move.luts.push_back(at.open_lut);
  return move;
}

}  // namespace

ScenesDone MoveScenes(FilmFiles* files, const ScenesAt& at, const std::vector<std::string>& films, const std::string& project) {
  ScenesDone out;
  Tally tally;
  size_t there = 0;
  for (const std::string& path : films) {
    const SavedFilm film = PlaceOf(path, at.folders);
    std::string error;
    if (film.folder < 0) {
      tally.Add(false, film.name, "it is not in the Films folder");
      continue;
    }
    out.chosen.push_back(path);
    if (SameName(film.project, project)) {
      ++there;
      continue;
    }
    files->Do([&](std::vector<FilmChange>* changes) {
      // It stays in the Films folder it is in: with two of them, the project is made in the other one as well.
      const std::string& folder = at.folders[static_cast<size_t>(film.folder)];
      const bool made = !project.empty() && !FolderExists(folder + "\\" + project);
      FilmChange change;
      const bool ok = (!made || MakeProject({folder}, project, &error)) &&
                      MoveFilm(MoveOf(at, path, FilmPath(folder, project, film.name)), &change, &error);
      tally.Add(ok, film.name, error);
      if (!ok) return;
      out.chosen.back() = change.to;
      changes->push_back(std::move(change));
    });
  }
  const std::string where = project.empty() ? "in no project now" : "in " + project + " now";
  out.said = tally.Said("is " + where, "are " + where, "was not moved", "were not moved");
  if (out.said.empty() && there) out.said = there == 1 ? "It is there already." : "They are there already.";
  out.well = tally.not_done == 0;
  return out;
}

ScenesDone MakeScenesProject(FilmFiles* files, const ScenesAt& at, const std::vector<std::string>& films, const std::string& typed) {
  std::string name, error;
  bool ok = ProjectName(typed, &name, &error);
  if (ok) files->Do([&](std::vector<FilmChange>*) { ok = MakeProject(at.folders, name, &error); });
  ScenesDone out;
  if (ok && !films.empty()) out = MoveScenes(files, at, films, name);
  else if (ok) out.said = name + " is a project now.";
  else out.said = "The project was not made: " + error + ".";
  if (ok) out.to = name;
  else out.well = false;
  return out;
}

ScenesDone RenameScene(FilmFiles* files, const ScenesAt& at, const std::string& path, const std::string& title) {
  ScenesDone out;
  const SavedFilm film = PlaceOf(path, at.folders);
  const std::string name = Trimmed(title), folder = path.substr(0, path.find_last_of("\\/"));
  std::string error = "a scene needs a name";
  const std::string to = folder + "\\" + SafeFileName(name) + kFilmExtension;
  bool ok = !name.empty();
  out.chosen = {path};
  if (ok && to == path) return out;
  if (ok) {
    files->Do([&](std::vector<FilmChange>* changes) {
      FilmMove move = MoveOf(at, path, to);
      move.title = name;
      FilmChange change;
      ok = MoveFilm(move, &change, &error);
      if (ok) changes->push_back(std::move(change));
    });
  }
  if (ok) out.chosen = {to};
  out.well = ok;
  out.said = ok ? film.name + " is called " + SafeFileName(name) + " now." : film.name + " was not renamed: " + error + ".";
  return out;
}

ScenesDone DuplicateScenes(FilmFiles* files, const std::vector<std::string>& films) {
  ScenesDone out;
  Tally tally;
  for (const std::string& path : films) {
    files->Do([&](std::vector<FilmChange>*) {
      std::string to, error;
      const bool ok = DuplicateFilm(path, &to, &error);
      tally.Add(ok, PlaceOf(ok ? to : path, {}).name, error);
      if (ok) out.chosen.push_back(to);
    });
  }
  out.said = tally.Said("is the copy", "were copied", "was not copied", "were not copied");
  out.well = tally.not_done == 0;
  return out;
}

ScenesDone DeleteScenes(FilmFiles* files, const ScenesAt& at, const std::vector<std::string>& films, const ToBin& bin) {
  ScenesDone out;
  Tally tally;
  for (const std::string& path : films) {
    files->Do([&](std::vector<FilmChange>* changes) {
      std::string error;
      const bool ok = DeleteFilm(path, bin, &error);
      tally.Add(ok, PlaceOf(path, {}).name, error);
      if (!ok) {
        out.chosen.push_back(path);
        return;
      }
      FilmChange change{path, {}, {}, {}};
      const std::string folder = path.substr(0, path.find_last_of("\\/")) + "\\LUTs", all = at.folders.empty() ? folder : at.folders[0] + "\\LUTs";
      if (SamePath(path, at.open_film) && !at.open_lut.empty() && !SamePath(folder, all)) {
        std::string bytes, name, ignored;
        bool made = false;
        if (ReadText(folder + "\\" + at.open_lut, &bytes, &ignored) && KeepLut(bytes, all, at.open_lut, &name, &made, &ignored) &&
            !SameName(name, at.open_lut)) {
          change.luts.emplace_back(at.open_lut, name);
        }
      }
      changes->push_back(std::move(change));
    });
  }
  out.said = tally.Said("is in the recycle bin", "are in the recycle bin", "was not deleted", "were not deleted");
  out.well = tally.not_done == 0;
  return out;
}

ScenesDone RenameScenesProject(FilmFiles* files, const ScenesAt& at, const std::string& project, const std::string& typed) {
  ScenesDone out;
  std::string name, error;
  bool ok = ProjectName(typed, &name, &error);
  if (ok) files->Do([&](std::vector<FilmChange>* changes) { ok = RenameProject(at.folders, project, name, changes, &error); });
  if (ok) {
    out.from = project;
    out.to = name;
  }
  out.well = ok;
  if (!ok) out.said = project + " was not renamed: " + error + ".";
  else if (name != project) out.said = project + " is called " + name + " now.";
  return out;
}

ScenesDone DeleteScenesProject(FilmFiles* files, const ScenesAt& at, const std::vector<std::string>& films, const std::string& project,
                               const ToBin& bin) {
  ScenesDone out;
  std::string error;
  if (!films.empty()) {
    if (!ProjectCanGo(at.folders, project, &error)) {
      out.well = false;
      out.said = project + " was not deleted: " + error + ".";
      return out;
    }
    out = MoveScenes(files, at, films, {});
    if (!out.well) {
      out.said = project + " was not deleted. " + out.said;
      return out;
    }
  }
  bool ok = false;
  files->Do([&](std::vector<FilmChange>*) { ok = DeleteProject(at.folders, project, bin, &error); });
  out.well = ok;
  if (ok) out.from = project;
  out.said = !ok            ? project + " was not deleted: " + error + "."
             : films.empty() ? project + " is deleted."
                             : project + " is deleted. " + Scenes(films.size()) + (films.size() == 1 ? " is" : " are") + " in no project now.";
  return out;
}

void FollowFilm(Document* doc, const FilmChange& change) {
  if (doc->file_path().empty() || !SamePath(doc->file_path(), change.from)) return;
  const bool saved = !doc->dirty();
  doc->SetFilePath(change.to);
  if (!change.title.empty() || !change.luts.empty()) {
    // In what undo goes back to as well: there may be another LUT of the old name now.
    doc->AmendFilm([&change](Film* film) {
      if (!change.title.empty()) film->title = change.title;
      for (const auto& [before, now] : change.luts) {
        if (film->look.lut != before) continue;
        film->look.lut = now;
        break;
      }
    });
    if (saved) doc->MarkSaved();
  }
  if (change.to.empty()) doc->MarkRecovered();   // it is in no file: not to be closed without a question
}

}  // namespace gta6d
