#pragma once

// The saved films and the projects they are sorted into. A project is a folder in the Films folder: the file
// Films\Military\Night watch.gta6film is the scene "Night watch" of the project "Military", and one directly in Films has
// no project. Nothing about it is in the film's file. The folders of the previews, the LUTs and a film's recorded movement
// ("Night watch movement") are no projects, nor are hidden ones, nor anything deeper.
//
// A film's preview (core/scene_preview.h) and movement go where the film goes, and a copy of its LUT lies beside it there.
// Nothing here writes over a film, and what cannot be done whole is not done: the film is then where it was. Every reason given
// is the end of a sentence ("Night watch was not moved: ...").

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gta6d {

// The extension of a film's file.
constexpr char kFilmExtension[] = ".gta6film";

struct SavedFilm {
  std::string name;        // the file's name without its extension
  std::string path;
  int64_t modified = 0;    // seconds since 1970 (UTC)
  std::string project;     // empty: none
  int folder = 0;          // which of the Films folders it is in
};
struct FilmList {
  std::vector<SavedFilm> films;        // the one saved last first
  std::vector<std::string> projects;   // by name, those with no scene in them too
};
// What is in the Films folders: the one films are saved to first, then that of the other home folder. A project both have is one.
FilmList ListFilms(const std::vector<std::string>& folders);

// What a list shows of them: the scenes of one project (empty: those without one; kAllProjects: all) that have every word of
// `search` in their name, the one saved last first or by name. The counts are of what the search finds.
inline constexpr char kAllProjects[] = "*";   // no project can be called that
struct FilmView {
  std::vector<int> films;       // places in FilmList::films
  std::vector<int> counts;      // for each of FilmList::projects
  int without = 0, all = 0;
};
FilmView ViewFilms(const FilmList& list, const std::string& project, const std::string& search, bool by_name);

// Two names that are one to Windows, whatever letters are large.
bool SameName(std::string_view a, std::string_view b);
// Whether `a` comes before `b` in a list by name, "Scene 2" before "Scene 10".
bool NameBefore(const std::string& a, const std::string& b);

// "Military/Night watch", or "Night watch" for a film without a project.
std::string SceneName(const std::string& project, const std::string& name);
std::string FilmPath(const std::string& folder, const std::string& project, const std::string& name);
// Where a film is: which of the Films folders it is in (-1: in none, as one chosen elsewhere), its project and its name.
SavedFilm PlaceOf(const std::string& path, const std::vector<std::string>& folders);

// The film a person names: "Military/Night watch" is that one; "Night watch" alone is the one without a project, else the only
// one of that name in the projects.
bool FindFilm(const FilmList& list, const std::string& named, SavedFilm* film, std::string* error);

// What a film kept for after a crash says of its file: "Military/Night watch.gta6film", or the name alone for one without a
// project, as it always was. Never a path: what the text says is only ever looked for among the films there are.
std::string RecoveryName(const std::string& path, const std::vector<std::string>& folders);
// The film of exactly that name and project; null for none.
const SavedFilm* FindRecovered(const FilmList& list, const std::string& recovery_name);
// Its project, when that is still there: where such a film is put when it is not opened.
std::string RecoveryProject(const FilmList& list, const std::string& recovery_name);

// A project's name as a person typed it, made into one a folder can have.
bool ProjectName(std::string_view typed, std::string* name, std::string* error);

// What became of a film's file, for whoever has that film open or waits to make its video.
struct FilmChange {
  std::string from;
  std::string to;          // empty: deleted
  std::string title;       // what the film is called now; empty: as before
  std::vector<std::pair<std::string, std::string>> luts;   // LUTs that had to take another name there: the old, the new
};

struct FilmMove {
  std::string from, to;             // paths; another project, another name, or both
  std::string title;                // what the film is called from now on; empty: as before
  std::vector<std::string> luts;    // LUTs to take along besides the one the file names: that of the film as it is open
  std::string luts_else;            // the folder of LUTs that are not beside the film
};
bool MoveFilm(const FilmMove& move, FilmChange* done, std::string* error);
// A copy beside it, with the first number after its name that is free: "Night watch 2".
bool DuplicateFilm(const std::string& from, std::string* to, std::string* error);

// Takes files and folders to where a person can get them back from: the recycle bin.
using ToBin = std::function<bool(const std::vector<std::string>& paths, std::string* error)>;
bool DeleteFilm(const std::string& path, const ToBin& bin, std::string* error);

bool MakeProject(const std::vector<std::string>& folders, const std::string& name, std::string* error);
bool RenameProject(const std::vector<std::string>& folders, const std::string& from, const std::string& to,
                   std::vector<FilmChange>* changes, std::string* error);
// Whether its scenes can go to no project and its folder then be deleted: known before any of them is moved.
bool ProjectCanGo(const std::vector<std::string>& folders, const std::string& name, std::string* error);
// Only one with no scenes and nothing else of a person's in it.
bool DeleteProject(const std::vector<std::string>& folders, const std::string& name, const ToBin& bin, std::string* error);

// Puts a LUT into a folder of them, `file` being the name it had. `name`: what it is called there, with a number when another LUT
// has its name. `made`: whether a file was written; one with the same bytes is used as it is.
bool KeepLut(const std::string& text, const std::string& folder, const std::string& file, std::string* name, bool* made,
             std::string* error);

// The films' files as the threads share them: one thing is done with them at a time, and what became of them is kept until it is
// taken by the thread that has a film open. A film is saved with the lock held, so none is saved to where it was before.
class FilmFiles {
 public:
  // `first` is done before each piece of work, while others may still save: what a film saved a moment ago is to have beside it
  // is waited for there, and goes along.
  explicit FilmFiles(std::function<void()> first = {}) : first_(std::move(first)) {}
  void Do(const std::function<void(std::vector<FilmChange>*)>& work);
  // What changed since it was last taken. With `lock` it waits for what is being done and nothing more is begun until that goes;
  // without, it gives nothing while something is.
  std::vector<FilmChange> Take(std::unique_lock<std::mutex>* lock = nullptr);

 private:
  const std::function<void()> first_;
  std::mutex mutex_;
  std::vector<FilmChange> changes_;
  std::atomic<bool> changed_{false};
};

}  // namespace gta6d
