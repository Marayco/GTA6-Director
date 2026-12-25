#include "core/film_projects.h"

#include <windows.h>

#include <algorithm>
#include <filesystem>

#include "core/body_store.h"
#include "core/cube_lut.h"
#include "core/file_names.h"
#include "core/film_io.h"
#include "core/scene_preview.h"
#include "core/text_file.h"

namespace gta6d {
namespace {

constexpr size_t kExtension = sizeof(kFilmExtension) - 1;
constexpr size_t kMostProjectBytes = 60;

std::string FolderOf(const std::string& path) { return path.substr(0, path.find_last_of("\\/")); }
std::string FileOf(const std::string& path) { return path.substr(path.find_last_of("\\/") + 1); }
std::string LutsBeside(const std::string& film) { return FolderOf(film) + "\\LUTs"; }

// The folders the editor keeps things of its own in, beside the films.
bool OwnFolder(std::string_view name) { return SameName(name, "Previews") || SameName(name, "LUTs"); }

// Everything in a folder that has a name like `pattern`.
template <typename Each>
void EachIn(const std::string& folder, const std::string& pattern, Each&& each) {
  WIN32_FIND_DATAW found{};
  const HANDLE search = FindFirstFileExW(WideText(folder + "\\" + pattern).c_str(), FindExInfoBasic, &found, FindExSearchNameMatch,
                                         nullptr, 0);
  if (search == INVALID_HANDLE_VALUE) return;
  do {
    const std::string name = NarrowText(found.cFileName);
    if (name != "." && name != "..") each(name, found);
  } while (FindNextFileW(search, &found));
  FindClose(search);
}

// The movement of bodies recorded for a film lies beside it, in "Night watch movement" (core/body_store.h). A file of it never
// changes and is named after what is in it, so one that is there under its name is the right one.
constexpr std::string_view kMovement = " movement", kMovementFile = kBodyExtension;

std::string MovementOf(const std::string& film) { return MovementBeside(std::filesystem::u8path(film)).u8string(); }
bool EndsWith(std::string_view text, std::string_view end) {
  return text.size() > end.size() && SameName(text.substr(text.size() - end.size()), end);
}

// Whether a folder is such a one: with nothing of a person's in it.
bool IsMovement(const std::string& folder) {
  if (!EndsWith(folder, kMovement)) return false;
  bool some = false, other = false;
  EachIn(folder, "*", [&](const std::string& file, const WIN32_FIND_DATAW& found) {
    const bool movement = !(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && file.find(kMovementFile) != std::string::npos;
    if (movement) some = true;
    else if (!(found.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)) other = true;
  });
  return some && !other;
}

// Puts a film's movement beside another one too. `made`: the files that were not there.
bool ShareMovement(const std::string& from_film, const std::string& to_film, std::vector<std::string>* made, std::string* error) {
  const std::string from = MovementOf(from_film), to = MovementOf(to_film);
  if (SameName(from, to)) return true;
  bool whole = true;
  EachIn(from, "*" + std::string(kMovementFile), [&](const std::string& file, const WIN32_FIND_DATAW& found) {
    if (!whole || (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return;
    const std::string now = to + "\\" + file;
    const bool had = FileExists(now);
    std::string why;
    whole = ShareFile(std::filesystem::u8path(from + "\\" + file), std::filesystem::u8path(now), &why);
    if (!whole) *error = "its recorded movement could not be copied (" + why + ")";
    else if (!had) made->push_back(now);
  });
  return whole;
}

// Copies that nobody needs after all, and the folder they were made for.
void TakeBack(const std::vector<std::string>& made) {
  for (const std::string& path : made) {
    DeleteFileW(WideText(path).c_str());
    if (EndsWith(path, kMovementFile)) RemoveDirectoryW(WideText(FolderOf(path)).c_str());   // only an empty one goes
  }
}

// The film is somewhere else, and its movement is there: what is left where it was goes. What cannot, stays and harms nothing.
void DropMovement(const std::string& from_film, const std::string& to_film) {
  const std::string from = MovementOf(from_film), to = MovementOf(to_film);
  if (SameName(from, to) || !FolderExists(from)) return;
  std::vector<std::string> left;
  EachIn(from, "*" + std::string(kMovementFile), [&](const std::string& file, const WIN32_FIND_DATAW&) {
    if (FileExists(to + "\\" + file)) left.push_back(from + "\\" + file);
  });
  TakeBack(left);
}

void AddFilmsIn(const std::string& films_folder, const std::string& project, int number, std::vector<SavedFilm>* films) {
  const std::string folder = project.empty() ? films_folder : films_folder + "\\" + project;
  EachIn(folder, std::string("*") + kFilmExtension, [&](const std::string& file, const WIN32_FIND_DATAW& found) {
    if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || file.size() <= kExtension) return;
    if (!SameName(std::string_view(file).substr(file.size() - kExtension), kFilmExtension)) return;
    SavedFilm film;
    film.name = file.substr(0, file.size() - kExtension);
    film.path = folder + "\\" + file;
    film.modified = UnixSeconds((static_cast<uint64_t>(found.ftLastWriteTime.dwHighDateTime) << 32) | found.ftLastWriteTime.dwLowDateTime);
    film.project = project;
    film.folder = number;
    films->push_back(std::move(film));
  });
}

std::vector<std::string> ProjectsIn(const std::string& films_folder) {
  std::vector<std::string> projects;
  EachIn(films_folder, "*", [&](const std::string& name, const WIN32_FIND_DATAW& found) {
    if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || OwnFolder(name)) return;
    if (found.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) return;
    if (IsMovement(films_folder + "\\" + name)) return;
    projects.push_back(name);
  });
  return projects;
}

// Windows opens no longer path in a program such as the game, and a film is written beside its file first.
bool PathFits(const std::string& path, std::string* error) {
  if (WideText(path + ".saving").size() < MAX_PATH) return true;
  *error = "its name is too long for Windows there";
  return false;
}

// To a name that is free. A file is often held for a moment by whatever looks at new ones (a virus scan, a sync client).
bool Rename(const std::string& from, const std::string& to, std::string* error) {
  for (int again = 0;; ++again) {
    if (MoveFileExW(WideText(from).c_str(), WideText(to).c_str(), MOVEFILE_WRITE_THROUGH)) return true;
    const DWORD code = GetLastError();
    const bool held = code == ERROR_SHARING_VIOLATION || code == ERROR_ACCESS_DENIED || code == ERROR_LOCK_VIOLATION;
    if (held && again < 4) {
      Sleep(60);
      continue;
    }
    *error = code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION ? "another program has it open" : WindowsMessage(code);
    return false;
  }
}

bool WrittenTime(const std::string& path, FILETIME* time) {
  WIN32_FILE_ATTRIBUTE_DATA found{};
  if (!GetFileAttributesExW(WideText(path).c_str(), GetFileExInfoStandard, &found)) return false;
  *time = found.ftLastWriteTime;
  return true;
}

void SetWrittenTime(const std::string& path, const FILETIME& time) {
  const HANDLE file = CreateFileW(WideText(path).c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return;
  SetFileTime(file, nullptr, nullptr, &time);
  CloseHandle(file);
}

// Other names in a saved film. Saved when it was before: it is the same film.
bool NameFilm(const std::string& path, const std::string& title, const std::string& lut, std::string* error) {
  FILETIME written{};
  const bool timed = WrittenTime(path, &written);
  std::string text, named;
  if (!ReadText(path, &text, error)) return false;
  if (!WithFilmNames(text, title, lut, &named) || named == text) return true;   // no film of ours: it keeps what it says
  if (!WriteText(path, named, error)) return false;
  if (timed) SetWrittenTime(path, written);
  return true;
}

// The picture of a film that was there before is not this one's.
void MovePreview(const std::string& from, const std::string& to) {
  const std::string old = PreviewPathOf(from), now = PreviewPathOf(to);
  if (!FileExists(old)) {
    DeleteFileW(WideText(now).c_str());
    return;
  }
  CreateDirectoryW(WideText(FolderOf(now)).c_str(), nullptr);
  MoveFileExW(WideText(old).c_str(), WideText(now).c_str(), MOVEFILE_REPLACE_EXISTING);
}

}  // namespace

bool SameName(std::string_view a, std::string_view b) {
  const std::wstring x = WideText(std::string(a)), y = WideText(std::string(b));
  return CompareStringOrdinal(x.data(), static_cast<int>(x.size()), y.data(), static_cast<int>(y.size()), TRUE) == CSTR_EQUAL;
}

bool NameBefore(const std::string& a, const std::string& b) {
  const std::wstring x = WideText(a), y = WideText(b);
  const int order = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS, x.data(),
                                    static_cast<int>(x.size()), y.data(), static_cast<int>(y.size()), nullptr, nullptr, 0);
  return order == CSTR_LESS_THAN || (order != CSTR_GREATER_THAN && a < b);
}

FilmList ListFilms(const std::vector<std::string>& folders) {
  FilmList list;
  for (size_t i = 0; i < folders.size(); ++i) {
    if (folders[i].empty()) continue;
    const int number = static_cast<int>(i);
    AddFilmsIn(folders[i], {}, number, &list.films);
    for (const std::string& project : ProjectsIn(folders[i])) {
      const auto known = std::find_if(list.projects.begin(), list.projects.end(),
                                      [&](const std::string& other) { return SameName(other, project); });
      const std::string name = known == list.projects.end() ? project : *known;
      if (known == list.projects.end()) list.projects.push_back(project);
      const size_t first = list.films.size();
      AddFilmsIn(folders[i], project, number, &list.films);
      for (size_t at = first; at < list.films.size(); ++at) list.films[at].project = name;
    }
  }
  std::stable_sort(list.films.begin(), list.films.end(), [](const SavedFilm& a, const SavedFilm& b) { return a.modified > b.modified; });
  std::sort(list.projects.begin(), list.projects.end(), NameBefore);
  return list;
}

namespace {

// Whether every word of `search` is somewhere in the name, whatever letters are large and without a look at accents.
bool HasWords(const std::string& name, const std::vector<std::wstring>& words) {
  const std::wstring wide = WideText(name);
  return std::all_of(words.begin(), words.end(), [&wide](const std::wstring& word) {
    return FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, FIND_FROMSTART | LINGUISTIC_IGNORECASE | LINGUISTIC_IGNOREDIACRITIC, wide.data(),
                           static_cast<int>(wide.size()), word.data(), static_cast<int>(word.size()), nullptr, nullptr, nullptr, 0) >= 0;
  });
}

}  // namespace

FilmView ViewFilms(const FilmList& list, const std::string& project, const std::string& search, bool by_name) {
  std::vector<std::wstring> words;
  for (size_t at = 0; (at = search.find_first_not_of(' ', at)) != std::string::npos;) {
    const size_t end = std::min(search.size(), search.find(' ', at));
    words.push_back(WideText(search.substr(at, end - at)));
    at = end;
  }
  FilmView view;
  view.counts.resize(list.projects.size());
  for (size_t i = 0; i < list.films.size(); ++i) {
    const SavedFilm& film = list.films[i];
    if (!words.empty() && !HasWords(film.name, words)) continue;
    ++view.all;
    if (film.project.empty()) ++view.without;
    for (size_t p = 0; p < list.projects.size(); ++p) view.counts[p] += list.projects[p] == film.project;
    if (project == kAllProjects || film.project == project) view.films.push_back(static_cast<int>(i));
  }
  if (by_name) {
    std::stable_sort(view.films.begin(), view.films.end(), [&list](int a, int b) {
      return NameBefore(list.films[static_cast<size_t>(a)].name, list.films[static_cast<size_t>(b)].name);
    });
  }
  return view;
}

std::string SceneName(const std::string& project, const std::string& name) { return project.empty() ? name : project + "/" + name; }

std::string FilmPath(const std::string& folder, const std::string& project, const std::string& name) {
  return folder + "\\" + (project.empty() ? std::string() : project + "\\") + name + kFilmExtension;
}

SavedFilm PlaceOf(const std::string& path, const std::vector<std::string>& folders) {
  SavedFilm film;
  film.path = path;
  film.folder = -1;
  film.name = FileOf(path);
  if (film.name.size() > kExtension && SameName(std::string_view(film.name).substr(film.name.size() - kExtension), kFilmExtension)) {
    film.name.resize(film.name.size() - kExtension);
  }
  for (size_t i = 0; i < folders.size(); ++i) {
    const std::string& folder = folders[i];
    if (folder.empty() || path.size() <= folder.size() + 1 || (path[folder.size()] != '\\' && path[folder.size()] != '/')) continue;
    if (!SameName(std::string_view(path).substr(0, folder.size()), folder)) continue;
    const std::string rest = path.substr(folder.size() + 1);
    const size_t slash = rest.find_first_of("\\/");
    if (slash != std::string::npos && rest.find_first_of("\\/", slash + 1) != std::string::npos) continue;
    film.folder = static_cast<int>(i);
    if (slash != std::string::npos) film.project = rest.substr(0, slash);
    break;
  }
  return film;
}

bool FindFilm(const FilmList& list, const std::string& named, SavedFilm* film, std::string* error) {
  const size_t slash = named.find_last_of("\\/");
  const std::string name = slash == std::string::npos ? named : named.substr(slash + 1);
  const std::string project = slash == std::string::npos ? std::string() : named.substr(0, slash);
  std::vector<const SavedFilm*> found;
  for (const SavedFilm& one : list.films) {
    if (SameName(one.name, name) && SameName(one.project, project)) found.push_back(&one);
  }
  if (found.empty() && slash == std::string::npos) {
    std::string where;
    for (const SavedFilm& one : list.films) {
      if (!SameName(one.name, name)) continue;
      const bool other = std::none_of(found.begin(), found.end(), [&](const SavedFilm* seen) { return seen->project == one.project; });
      if (other && !found.empty()) where += ", ";
      if (other) where += SceneName(one.project, one.name);
      found.push_back(&one);
    }
    if (where.find(", ") != std::string::npos) {
      *error = "several projects have a scene of that name, say which: " + where;
      return false;
    }
  }
  if (found.empty()) {
    *error = "there is no scene " + named;
    return false;
  }
  // Both home folders can have it: the one films are saved to counts.
  *film = **std::min_element(found.begin(), found.end(), [](const SavedFilm* a, const SavedFilm* b) { return a->folder < b->folder; });
  return true;
}

std::string RecoveryName(const std::string& path, const std::vector<std::string>& folders) {
  if (path.empty()) return {};
  const SavedFilm film = PlaceOf(path, folders);
  return film.project.empty() ? FileOf(path) : film.project + "/" + FileOf(path);
}

const SavedFilm* FindRecovered(const FilmList& list, const std::string& recovery_name) {
  for (const SavedFilm& film : list.films) {
    if (SameName(SceneName(film.project, film.name) + kFilmExtension, recovery_name)) return &film;
  }
  return nullptr;
}

std::string RecoveryProject(const FilmList& list, const std::string& recovery_name) {
  const std::string project = recovery_name.substr(0, std::min(recovery_name.size(), recovery_name.find('/')));
  for (const std::string& one : list.projects) {
    if (project.size() < recovery_name.size() && SameName(one, project)) return one;
  }
  return {};
}

bool ProjectName(std::string_view typed, std::string* name, std::string* error) {
  const std::string safe = SafeFileName(typed);
  if (safe == SafeFileName({}) && typed.find(safe) == std::string_view::npos) {   // nothing was left of it
    *error = "a project needs a name";
    return false;
  }
  if (OwnFolder(safe)) {
    *error = "the editor keeps things of its own in a folder of that name";
    return false;
  }
  if (safe.size() > kMostProjectBytes) {
    *error = "that name is too long";
    return false;
  }
  *name = safe;
  return true;
}

bool KeepLut(const std::string& text, const std::string& folder, const std::string& file, std::string* name, bool* made,
             std::string* error) {
  CreateDirectoryW(WideText(folder).c_str(), nullptr);   // what fails here, the writing says
  const std::string stem = file.substr(0, file.find_last_of('.'));
  std::string there, ignored;
  for (int number = 1; number < 1000; ++number) {
    const std::string own = (number == 1 ? stem : stem + " " + std::to_string(number)) + ".cube";
    if (!IsLutName(own)) {
      *error = "its name is too long, or not one a film can keep";
      return false;
    }
    const std::string path = folder + "\\" + own;
    if (FileExists(path)) {
      if (!ReadText(path, &there, &ignored) || there != text) continue;
      *made = false;
    } else {
      if (!WriteText(path, text, error, false)) return false;
      *made = true;
    }
    *name = own;
    return true;
  }
  *error = "there are too many LUTs of that name in the film's folder";
  return false;
}

bool MoveFilm(const FilmMove& move, FilmChange* done, std::string* error) {
  *done = FilmChange{move.from, move.to, move.title, {}};
  if (!FileExists(move.from)) {
    *error = "it is not there any more";
    return false;
  }
  if (!PathFits(move.to, error)) return false;
  if (!SameName(move.from, move.to) && FileExists(move.to)) {   // the same file can change which of its letters are large
    *error = "there is a scene of that name already";
    return false;
  }

  // Its LUTs and its movement first: a copy nobody uses yet harms nothing, and is taken away again when the film stays.
  std::vector<std::string> made;
  const auto give_up = [&] {
    TakeBack(made);
    return false;
  };
  std::string film_lut, new_lut;
  if (const std::string beside = LutsBeside(move.from), there = LutsBeside(move.to); !SameName(beside, there)) {
    std::string text, unread, title;
    if (!ReadText(move.from, &text, &unread)) {   // it would leave its LUT behind
      *error = "it could not be read (" + unread + ")";
      return false;
    }
    ReadFilmNames(text, &title, &film_lut);
    std::vector<std::string> luts = move.luts;
    luts.push_back(film_lut);
    for (const std::string& lut : luts) {
      if (!IsLutName(lut)) continue;
      std::string from = beside + "\\" + lut;
      if (!FileExists(from)) from = move.luts_else + "\\" + lut;
      if (SameName(FolderOf(from), there) || !FileExists(from)) continue;   // there already; or missing before as well
      std::string bytes, name, why;
      bool written = false;
      if (!ReadText(from, &bytes, &why) || !KeepLut(bytes, there, lut, &name, &written, &why)) {
        *error = "its LUT could not be copied (" + why + ")";
        return give_up();
      }
      if (written) made.push_back(there + "\\" + name);
      if (SameName(name, lut)) continue;
      if (lut == film_lut) new_lut = name;
      if (std::find(done->luts.begin(), done->luts.end(), std::make_pair(lut, name)) == done->luts.end()) done->luts.emplace_back(lut, name);
    }
  }

  if (!ShareMovement(move.from, move.to, &made, error) || !Rename(move.from, move.to, error)) return give_up();
  if ((!move.title.empty() || !new_lut.empty()) && !NameFilm(move.to, move.title, new_lut, error)) {
    std::string stays;
    if (Rename(move.to, move.from, &stays)) return give_up();
    // It is whole, and it is there: only what it is called inside is as it was.
    done->title.clear();
    error->clear();
  }
  MovePreview(move.from, move.to);
  DropMovement(move.from, move.to);
  return true;
}

bool DuplicateFilm(const std::string& from, std::string* to, std::string* error) {
  std::string text, title, lut, named;
  if (!ReadText(from, &text, error)) return false;
  std::string stem = FileOf(from);
  stem.resize(stem.size() - std::min(stem.size(), kExtension));
  // "Night watch 2" is followed by "Night watch 3", not by "Night watch 2 2".
  int number = 2;
  if (const size_t space = stem.find_last_of(' '); space != std::string::npos && space > 0 && stem.size() - space <= 4) {
    const std::string end = stem.substr(space + 1);
    if (!end.empty() && end[0] != '0' && end.find_first_not_of("0123456789") == std::string::npos) {
      number = std::stoi(end) + 1;
      stem.resize(space);
    }
  }
  for (const int last = number + 1000; number < last; ++number) {
    const std::string name = stem + " " + std::to_string(number);
    const std::string path = FolderOf(from) + "\\" + name + kFilmExtension;
    if (!PathFits(path, error)) return false;
    if (FileExists(path)) continue;
    std::vector<std::string> made;
    if (!ShareMovement(from, path, &made, error) || !WriteText(path, WithFilmNames(text, name, {}, &named) ? named : text, error, false)) {
      TakeBack(made);
      return false;
    }
    const std::string preview = PreviewPathOf(path);
    if (!CopyFileW(WideText(PreviewPathOf(from)).c_str(), WideText(preview).c_str(), FALSE)) DeleteFileW(WideText(preview).c_str());
    *to = path;
    return true;
  }
  *error = "there are too many scenes of that name";
  return false;
}

bool DeleteFilm(const std::string& path, const ToBin& bin, std::string* error) {
  if (!FileExists(path)) {
    *error = "it is not there any more";
    return false;
  }
  std::vector<std::string> paths{path};
  if (const std::string preview = PreviewPathOf(path); FileExists(preview)) paths.push_back(preview);
  if (const std::string movement = MovementOf(path); IsMovement(movement)) paths.push_back(movement);
  return bin(paths, error);
}

bool MakeProject(const std::vector<std::string>& folders, const std::string& name, std::string* error) {
  for (const std::string& folder : folders) {
    if (!folder.empty() && FolderExists(folder + "\\" + name)) {
      *error = "there is a project of that name already";
      return false;
    }
  }
  if (folders.empty() || folders[0].empty()) {
    *error = "Windows does not let the game write to your Documents folder";
    return false;
  }
  if (CreateDirectoryW(WideText(folders[0] + "\\" + name).c_str(), nullptr)) return true;
  *error = WindowsMessage(GetLastError());
  return false;
}

bool RenameProject(const std::vector<std::string>& folders, const std::string& from, const std::string& to,
                   std::vector<FilmChange>* changes, std::string* error) {
  if (from == to) return true;
  std::vector<std::string> in;
  for (const std::string& folder : folders) {
    if (folder.empty()) continue;
    if (!SameName(from, to) && FolderExists(folder + "\\" + to)) {
      *error = "there is a project of that name already";
      return false;
    }
    if (FolderExists(folder + "\\" + from)) in.push_back(folder);
  }
  if (in.empty()) {
    *error = "it is not there any more";
    return false;
  }
  std::vector<SavedFilm> films;
  std::vector<FilmChange> moved;
  for (const std::string& folder : in) AddFilmsIn(folder, from, 0, &films);
  for (const SavedFilm& film : films) {
    moved.push_back({film.path, FolderOf(FolderOf(film.path)) + "\\" + to + "\\" + FileOf(film.path), {}, {}});
    if (!PathFits(moved.back().to, error)) return false;
  }
  for (size_t i = 0; i < in.size(); ++i) {
    if (Rename(in[i] + "\\" + from, in[i] + "\\" + to, error)) continue;
    std::string ignored;
    while (i-- > 0) Rename(in[i] + "\\" + to, in[i] + "\\" + from, &ignored);
    return false;
  }
  changes->insert(changes->end(), moved.begin(), moved.end());
  return true;
}

namespace {

// Whether a project's folder has something of a person's in it that is no scene; `own`: something of the editor's or of Explorer's.
bool HasOtherFiles(const std::string& folder, bool* own) {
  bool other = false;
  EachIn(folder, "*", [&](const std::string& file, const WIN32_FIND_DATAW& found) {
    const bool inside = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (!inside && EndsWith(file, kFilmExtension)) return;
    const bool hidden = (found.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0;
    ((inside ? OwnFolder(file) || IsMovement(folder + "\\" + file) : hidden) ? *own : other) = true;
  });
  return other;
}

}  // namespace

bool ProjectCanGo(const std::vector<std::string>& folders, const std::string& name, std::string* error) {
  for (const std::string& films : folders) {
    bool own = false;
    if (films.empty()) continue;
    if (HasOtherFiles(films + "\\" + name, &own)) {
      *error = "there are other files in its folder";
      return false;
    }
    std::vector<SavedFilm> scenes;
    AddFilmsIn(films, name, 0, &scenes);
    for (const SavedFilm& scene : scenes) {
      if (!FileExists(FilmPath(films, {}, scene.name))) continue;
      *error = "there is another scene " + scene.name + " without a project";
      return false;
    }
  }
  return true;
}

bool DeleteProject(const std::vector<std::string>& folders, const std::string& name, const ToBin& bin, std::string* error) {
  std::vector<std::string> empty, kept;   // the kept ones have only the editor's own files left in them
  for (const std::string& films : folders) {
    const std::string folder = films + "\\" + name;
    if (films.empty() || !FolderExists(folder)) continue;
    std::vector<SavedFilm> scenes;
    AddFilmsIn(films, name, 0, &scenes);
    bool own = false;
    if (HasOtherFiles(folder, &own) || !scenes.empty()) {
      *error = scenes.empty() ? "there are other files in its folder" : "there are scenes in it";
      return false;
    }
    (own ? kept : empty).push_back(folder);
  }
  if (!kept.empty() && !bin(kept, error)) return false;
  for (const std::string& folder : empty) {
    if (RemoveDirectoryW(WideText(folder).c_str())) continue;
    *error = WindowsMessage(GetLastError());
    return false;
  }
  return true;
}

void FilmFiles::Do(const std::function<void(std::vector<FilmChange>*)>& work) {
  if (first_) first_();
  std::lock_guard<std::mutex> lock(mutex_);
  changed_ = true;   // before it: work that breaks off can have moved a file already
  work(&changes_);
}

std::vector<FilmChange> FilmFiles::Take(std::unique_lock<std::mutex>* lock) {
  std::unique_lock<std::mutex> own(mutex_, std::defer_lock);
  if (lock) {
    own.lock();
  } else if (!changed_ || !own.try_lock()) {
    return {};
  }
  std::vector<FilmChange> changes;
  changes.swap(changes_);
  changed_ = false;
  if (lock) *lock = std::move(own);
  return changes;
}

}  // namespace gta6d
