#include "core/film_projects.h"

#include <windows.h>

#include <filesystem>
#include <fstream>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/scene_preview.h"
#include "core/scene_work.h"
#include "core/text_file.h"

using namespace gta6d;
namespace fs = std::filesystem;

namespace {

// Two Films folders of its own in the temporary folder, gone again at the end.
struct Folders {
  fs::path root = fs::temp_directory_path() / ("gta6d-projects-tests-" + std::to_string(GetCurrentProcessId()));
  std::string films = (root / "Films").u8string(), other = (root / "Other" / "Films").u8string();
  std::vector<std::string> all{films, other};
  std::string error;

  Folders() {
    std::error_code ignored;
    fs::remove_all(root, ignored);
    fs::create_directories(films);
    fs::create_directories(other);
  }
  ~Folders() {
    std::error_code ignored;
    fs::remove_all(root, ignored);
  }

  std::string Path(const std::string& name) const { return films + "\\" + name; }
  // A film of its own at "Military\Night watch", saved `ago` seconds ago, with a preview of `picture`.
  std::string Film(const std::string& name, int ago = 0, const std::string& lut = {}, const std::string& picture = {}) {
    const std::string path = Path(name) + kFilmExtension;
    fs::create_directories(fs::u8path(path).parent_path());
    gta6d::Film film = GameFilm();
    film.title = fs::u8path(path).stem().u8string();
    film.look.lut = lut;
    Put(path, FilmToText(film));
    fs::last_write_time(fs::u8path(path), fs::file_time_type::clock::now() - std::chrono::seconds(ago));
    if (!picture.empty()) Put(PreviewPathOf(path), picture);
    return path;
  }
  void Put(const std::string& path, const std::string& text) {
    fs::create_directories(fs::u8path(path).parent_path());
    CHECK(WriteText(path, text, &error));
  }
  bool Move(const std::string& from, const std::string& to, FilmChange* done, const std::string& title = {}) {
    FilmMove move;
    move.from = from;
    move.to = to;
    move.title = title;
    move.luts_else = Path("LUTs");
    error.clear();
    return MoveFilm(move, done, &error);
  }
};

std::string TextOf(const std::string& path) {
  std::string text, error;
  return ReadText(path, &text, &error) ? text : "(" + error + ")";
}
std::string TitleOf(const std::string& path) {
  gta6d::Film film;
  std::string error;
  return FilmFromText(TextOf(path), &film, &error) ? film.title + "|" + film.look.lut : "(" + error + ")";
}
std::string Names(const FilmList& list) {
  std::string all;
  for (const SavedFilm& film : list.films) all += (all.empty() ? "" : ", ") + SceneName(film.project, film.name);
  all += " in";
  for (const std::string& project : list.projects) all += " " + project;
  return all;
}

void TheFoldersAreTheProjects() {
  Folders at;
  at.Film("Loose", 50);
  at.Film("Military\\Night watch", 10, {}, "picture");
  at.Film("Military\\Dawn", 30);
  at.Film("Scene 10\\Loose", 20);
  at.Film("Military\\Deeper\\Not listed", 0);
  at.Put(at.Path("Previews\\Loose.preview"), "picture");
  at.Film("Previews\\No scene");
  at.Film("luts\\No scene");
  at.Film("Hidden\\No scene");
  SetFileAttributesW(WideText(at.Path("Hidden")).c_str(), FILE_ATTRIBUTE_HIDDEN);
  fs::create_directories(at.Path("Scene 9"));
  at.Put(at.Path("Military\\Night watch.gta6film.saving"), "half a film");
  at.Put(at.Path("Military\\notes.txt"), "no film");
  FilmList list = ListFilms({at.films});
  CHECK(Names(list) == "Military/Night watch, Scene 10/Loose, Military/Dawn, Loose in Military Scene 9 Scene 10");
  CHECK(list.films[0].path == at.Path("Military\\Night watch.gta6film") && list.films[0].modified == FileWritten(list.films[0].path));
  // The other home folder's come with them, and a project both have is one.
  const std::string first = at.films;
  at.films = at.other;
  at.Film("Loose", 5);
  at.Film("MILITARY\\Dusk", 1);
  list = ListFilms({first, at.other});
  CHECK(Names(list) == "Military/Dusk, Loose, Military/Night watch, Scene 10/Loose, Military/Dawn, Loose in Military Scene 9 Scene 10");
  CHECK(list.films[0].folder == 1 && list.films[0].path == at.other + "\\MILITARY\\Dusk.gta6film");
  CHECK(Names(ListFilms({})) == " in" && Names(ListFilms({"", at.Path("Nowhere")})) == " in");
}

void AFilmIsFoundByItsName() {
  Folders at;
  at.Film("Loose", 50);
  at.Film("Military\\Loose", 10);
  at.Film("Military\\Night watch", 10);
  at.Film("Miami\\Dawn", 10);
  at.Film("Harbour\\Dawn", 10);
  const FilmList list = ListFilms(at.all);
  SavedFilm film;
  std::string error;
  CHECK(FindFilm(list, "Loose", &film, &error) && film.path == at.Path("Loose.gta6film"));          // directly in Films first
  CHECK(FindFilm(list, "military/loose", &film, &error) && film.path == at.Path("Military\\Loose.gta6film"));
  CHECK(FindFilm(list, "Military\\Loose", &film, &error) && film.project == "Military");
  CHECK(FindFilm(list, "night WATCH", &film, &error) && film.project == "Military");
  CHECK(!FindFilm(list, "Dawn", &film, &error) && error.find("Miami/Dawn") != std::string::npos && error.find("Harbour/Dawn") != std::string::npos);
  CHECK(film.name == "Night watch");
  CHECK(!FindFilm(list, "Miami/Loose", &film, &error) && error == "there is no scene Miami/Loose");
  CHECK(!FindFilm(list, "", &film, &error) && !FindFilm(list, "Military/", &film, &error));
  // Of two that are called the same, the one films are saved beside.
  FilmList two;
  for (const int folder : {1, 0}) two.films.push_back({"Twice", "p" + std::to_string(folder), 0, "", folder});
  CHECK(FindFilm(two, "Twice", &film, &error) && film.path == "p0");
  // Where a path is.
  CHECK(PlaceOf(at.Path("Military\\Loose.gta6film"), at.all).project == "Military");
  CHECK(PlaceOf(at.Path("Loose.gta6film"), at.all).folder == 0 && PlaceOf(at.Path("Loose.gta6film"), at.all).project.empty());
  CHECK(PlaceOf(at.Path("A\\B\\Loose.gta6film"), at.all).folder == -1 && PlaceOf("D:\\Loose.gta6film", at.all).folder == -1);
  CHECK(PlaceOf(at.Path("Military\\Loose.gta6film"), at.all).name == "Loose" && PlaceOf("", at.all).name.empty());
}

void ProjectsHaveNamesWindowsTakes() {
  std::string name, error;
  CHECK(ProjectName("  Military ", &name, &error) && name == "Military");
  CHECK(ProjectName("Act 1: the/harbour?", &name, &error) && name == "Act 1 the harbour");
  CHECK(ProjectName("con", &name, &error) && name == "con_");
  CHECK(ProjectName("Untitled film", &name, &error) && name == "Untitled film");
  name = "as before";
  for (const char* no : {"", "   ", "...", "???", "previews", "LUTs"}) CHECK(!ProjectName(no, &name, &error) && !error.empty());
  CHECK(!ProjectName(std::string(200, 'a'), &name, &error) && name == "as before");
  CHECK(NameBefore("Scene 2", "scene 10") && !NameBefore("Scene 10", "Scene 2") && NameBefore("a", "B") && !NameBefore("a", "a"));
}

void WithAFilmGoesWhatBelongsToIt() {
  Folders at;
  const std::string from = at.Film("Night watch", 1000, "Dusk.cube", "picture");
  const std::string neighbour = at.Film("Dawn", 1000, "Dusk.cube");
  at.Put(at.Path("LUTs\\Dusk.cube"), "dusk");
  CHECK(MakeProject(at.all, "Military", &at.error) && !MakeProject(at.all, "military", &at.error));
  const std::string to = FilmPath(at.films, "Military", "Night watch");
  const std::string was = TextOf(from);
  const int64_t saved = FileWritten(from);
  FilmChange done;
  CHECK(at.Move(from, to, &done) && done.from == from && done.to == to && done.luts.empty());
  CHECK(!FileExists(from) && TextOf(to) == was && FileWritten(to) == saved);
  CHECK(!FileExists(PreviewPathOf(from)) && TextOf(PreviewPathOf(to)) == "picture");
  // Its LUT is beside it, and still there for the film that stayed.
  CHECK(TextOf(at.Path("Military\\LUTs\\Dusk.cube")) == "dusk" && TextOf(at.Path("LUTs\\Dusk.cube")) == "dusk" && FileExists(neighbour));

  // In the next project another LUT has that name: the film's own gets another, and the film says so.
  at.Put(at.Path("Miami\\LUTs\\Dusk.cube"), "another");
  const std::string there = FilmPath(at.films, "Miami", "Night watch");
  CHECK(at.Move(to, there, &done) && done.luts.size() == 1 && done.luts[0].first == "Dusk.cube" && done.luts[0].second == "Dusk 2.cube");
  CHECK(TitleOf(there) == "Night watch|Dusk 2.cube" && TextOf(at.Path("Miami\\LUTs\\Dusk 2.cube")) == "dusk" && FileWritten(there) == saved);

  // The LUT the open film has now, though its file does not say so, and one kept in the Films folder's own.
  FilmMove move;
  move.from = there;
  move.to = to;
  move.luts = {"Later.cube", "Missing.cube", "..\\..\\x.cube"};
  move.luts_else = at.Path("LUTs");
  at.Put(at.Path("LUTs\\Later.cube"), "later");
  CHECK(MoveFilm(move, &done, &at.error) && TextOf(at.Path("Military\\LUTs\\Later.cube")) == "later" && done.luts.empty());

  // A preview of a film that was there once is not this one's.
  const std::string plain = at.Film("Plain");
  at.Put(PreviewPathOf(FilmPath(at.films, "Miami", "Plain")), "of another");
  CHECK(at.Move(plain, FilmPath(at.films, "Miami", "Plain"), &done) && !FileExists(PreviewPathOf(FilmPath(at.films, "Miami", "Plain"))));
}

void ARenamedFilmIsCalledThat() {
  Folders at;
  const std::string from = at.Film("Military\\Night watch", 1000, {}, "picture");
  const int64_t saved = FileWritten(from);
  FilmChange done;
  const std::string to = FilmPath(at.films, "Military", "Night the 2nd");
  CHECK(at.Move(from, to, &done, "Night: the 2nd") && done.title == "Night: the 2nd");
  CHECK(TitleOf(to) == "Night: the 2nd|" && FileWritten(to) == saved && TextOf(PreviewPathOf(to)) == "picture" && !FileExists(from));
  // Only larger letters: Windows takes it for the same file.
  const std::string large = FilmPath(at.films, "Military", "NIGHT THE 2ND");
  CHECK(at.Move(to, large, &done, "NIGHT THE 2ND") && ListFilms(at.all).films[0].name == "NIGHT THE 2ND");
  CHECK(TitleOf(large) == "NIGHT THE 2ND|" && TextOf(PreviewPathOf(large)) == "picture");
  // A file that is no film can still be put in its place.
  at.Put(at.Path("Broken.gta6film"), "no film");
  CHECK(at.Move(at.Path("Broken.gta6film"), at.Path("Whole.gta6film"), &done, "Whole") && TextOf(at.Path("Whole.gta6film")) == "no film");
}

void WhatCannotBeDoneIsNotDoneByHalf() {
  Folders at;
  const std::string from = at.Film("Night watch", 1000, "Dusk.cube", "picture");
  at.Put(at.Path("LUTs\\Dusk.cube"), "dusk");
  const std::string was = TextOf(from);
  const auto stays = [&] {
    return TextOf(from) == was && TextOf(PreviewPathOf(from)) == "picture" && !at.error.empty() && !FolderExists(at.Path("Military\\Previews"));
  };
  FilmChange done;
  // A name that is taken: neither film is touched.
  const std::string taken = at.Film("Military\\Night watch", 5);
  const std::string other = TextOf(taken);
  CHECK(!at.Move(from, taken, &done) && stays() && TextOf(taken) == other && !FileExists(at.Path("Military\\LUTs\\Dusk.cube")));
  // No such project; not there any more; a name no file can have.
  CHECK(!at.Move(from, FilmPath(at.films, "Nowhere", "x"), &done) && stays() && !FolderExists(at.Path("Nowhere")));
  CHECK(!at.Move(at.Path("Gone.gta6film"), at.Path("x.gta6film"), &done) && at.error == "it is not there any more");
  CHECK(!at.Move(from, FilmPath(at.films, "Military", std::string(250, 'x')), &done) && stays());
  // Held by another program, which lets nobody move it: the LUT copied for it goes again.
  HANDLE held = CreateFileW(WideText(from).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  CHECK(!at.Move(from, FilmPath(at.films, "Military", "Later"), &done) && at.error == "another program has it open");
  CHECK(!FileExists(at.Path("Military\\LUTs\\Dusk.cube")));
  CloseHandle(held);
  CHECK(stays());
  // One that can be moved but not read, as a cloud drive without its program has them: nobody knows which LUT it needs.
  held = CreateFileW(WideText(from).c_str(), GENERIC_READ, FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
  CHECK(!at.Move(from, FilmPath(at.films, "Military", "Later"), &done) && at.error.find("it could not be read (") == 0);
  CloseHandle(held);
  CHECK(stays());
  // Moved, but what it is called cannot be written into it: it goes back.
  const std::string half = FilmPath(at.films, "Military", "Half way");
  fs::create_directories(half + ".saving");
  CHECK(!at.Move(from, half, &done, "Half way") && stays() && !FileExists(half) && !FileExists(at.Path("Military\\LUTs\\Dusk.cube")));
  // Held only for a moment.
  held = CreateFileW(WideText(from).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  const HANDLE late = CreateThread(nullptr, 0, [](LPVOID file) -> DWORD { Sleep(90); CloseHandle(file); return 0; }, held, 0, nullptr);
  CHECK(at.Move(from, FilmPath(at.films, "Military", "Later"), &done) && !FileExists(from));
  WaitForSingleObject(late, INFINITE);
  CloseHandle(late);
}

void ADuplicateHasTheNextNumber() {
  Folders at;
  const std::string from = at.Film("Military\\Night watch", 1000, "Dusk.cube", "picture");
  std::string to;
  CHECK(DuplicateFilm(from, &to, &at.error) && to == at.Path("Military\\Night watch 2.gta6film"));
  CHECK(TitleOf(to) == "Night watch 2|Dusk.cube" && TextOf(PreviewPathOf(to)) == "picture" && TitleOf(from) == "Night watch|Dusk.cube");
  CHECK(FileWritten(to) > FileWritten(from) + 900);
  at.Film("Military\\Night watch 3");
  CHECK(DuplicateFilm(to, &to, &at.error) && to == at.Path("Military\\Night watch 4.gta6film"));
  CHECK(DuplicateFilm(at.Film("Miami 2026"), &to, &at.error) && to == at.Path("Miami 2026 2.gta6film"));   // a year is no number of it
  CHECK(!DuplicateFilm(at.Path("Gone.gta6film"), &to, &at.error));
}

void DeletedIsInTheBin() {
  Folders at;
  const std::string film = at.Film("Military\\Night watch", 0, {}, "picture"), other = at.Film("Military\\Dawn");
  std::vector<std::string> binned;
  const ToBin bin = [&](const std::vector<std::string>& paths, std::string*) {
    for (const std::string& path : paths) {
      binned.push_back(path);
      fs::remove_all(fs::u8path(path));
    }
    return true;
  };
  const ToBin full = [&](const std::vector<std::string>&, std::string* error) {
    *error = "the bin is full";
    return false;
  };
  CHECK(!DeleteFilm(film, full, &at.error) && at.error == "the bin is full" && FileExists(film) && FileExists(PreviewPathOf(film)));
  CHECK(!DeleteProject(at.all, "Military", bin, &at.error) && binned.empty());   // never its scenes
  CHECK(DeleteFilm(film, bin, &at.error) && binned.size() == 2 && binned[0] == film && binned[1] == PreviewPathOf(film));
  CHECK(!DeleteFilm(film, bin, &at.error) && DeleteFilm(other, bin, &at.error) && binned.size() == 3);
  // What else a person keeps in it holds it there too; the editor's own folders do not.
  at.Put(at.Path("Military\\notes.txt"), "mine");
  CHECK(!DeleteProject(at.all, "Military", bin, &at.error) && at.error == "there are other files in its folder");
  fs::remove(at.Path("Military\\notes.txt"));
  CHECK(DeleteProject(at.all, "Military", bin, &at.error) && binned.back() == at.Path("Military") && !FolderExists(at.Path("Military")));
  // Nothing in it at all: nothing for the bin.
  CHECK(MakeProject(at.all, "Empty", &at.error) && DeleteProject(at.all, "Empty", full, &at.error) && !FolderExists(at.Path("Empty")));
}

void RecordedMovementGoesAlong() {
  Folders at;
  const std::string film = at.Film("Night watch"), walk = "\\0123456789abcdef.g6move", run = "\\fedcba9876543210.g6move";
  const auto beside = [&](const std::string& name) { return at.Path(name + " movement"); };
  at.Put(beside("Night watch") + walk, "walk");
  at.Put(beside("Night watch") + run, "run");
  at.Film("Slow movement\\Dawn");   // a project may be called so: it is a person's when there is anything else in it
  fs::create_directories(at.Path("No movement"));
  const FilmList list = ListFilms(at.all);
  CHECK((list.projects == std::vector<std::string>{"No movement", "Slow movement"}) && list.films.size() == 2);

  FilmChange done;
  const std::string moved = at.Path("Military\\Dusk.gta6film");
  fs::create_directories(at.Path("Military"));
  at.Put(beside("Military\\Dusk") + walk, "wal");   // half of one, from a copy that was broken off
  CHECK(at.Move(film, moved, &done) && !FolderExists(beside("Night watch")));
  CHECK(TextOf(beside("Military\\Dusk") + walk) == "walk" && TextOf(beside("Military\\Dusk") + run) == "run");

  // Of the copy it is its own: what becomes of one is nothing to the other.
  std::string copy;
  CHECK(DuplicateFilm(moved, &copy, &at.error) && TextOf(beside("Military\\Dusk 2") + run) == "run");
  std::vector<std::string> binned;
  const ToBin bin = [&binned](const std::vector<std::string>& paths, std::string*) {
    binned = paths;
    for (const std::string& path : paths) fs::remove_all(fs::u8path(path));
    return true;
  };
  CHECK(DeleteFilm(copy, bin, &at.error) && (binned == std::vector<std::string>{copy, beside("Military\\Dusk 2")}));
  CHECK(TextOf(beside("Military\\Dusk") + run) == "run");

  // A film that stays keeps it, and nothing is left where it was to go.
  at.Film("Taken");
  CHECK(!at.Move(moved, at.Path("Taken.gta6film"), &done) && !FolderExists(beside("Taken")) && FolderExists(beside("Military\\Dusk")));
  {
    const HANDLE held = CreateFileW(WideText(moved).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(!at.Move(moved, at.Path("Held.gta6film"), &done) && !FolderExists(beside("Held")) && TextOf(beside("Military\\Dusk") + walk) == "walk");
    CloseHandle(held);
  }
  // Left without its film it holds no project.
  fs::remove(fs::u8path(moved));
  CHECK(DeleteProject(at.all, "Military", bin, &at.error) && binned.size() == 1 && binned[0] == at.Path("Military"));
}

void ARenamedProjectTakesItsScenesAlong() {
  Folders at;
  const std::string film = at.Film("Military\\Night watch", 100, {}, "picture");
  at.Film("Miami\\Dawn");
  at.Put(at.other + "\\Military\\Far.gta6film", "distant");
  std::vector<FilmChange> changes;
  CHECK(!RenameProject(at.all, "Military", "miami", &changes, &at.error) && FileExists(film) && changes.empty());
  CHECK(!RenameProject(at.all, "Gone", "New", &changes, &at.error));
  CHECK(RenameProject(at.all, "Military", "Navy", &changes, &at.error) && changes.size() == 2);
  CHECK(changes[0].from == film && changes[0].to == at.Path("Navy\\Night watch.gta6film") && FileExists(changes[0].to));
  CHECK(FileExists(at.other + "\\Navy\\Far.gta6film") && TextOf(PreviewPathOf(changes[0].to)) == "picture");
  CHECK(RenameProject(at.all, "Navy", "NAVY", &changes, &at.error) && Names(ListFilms({at.films})).find("NAVY") != std::string::npos);
  // One of the two folders is held: the other goes back.
  const HANDLE held = CreateFileW(WideText(at.other + "\\NAVY\\Far.gta6film").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  changes.clear();
  CHECK(!RenameProject(at.all, "NAVY", "Army", &changes, &at.error) && changes.empty() && !at.error.empty());
  CloseHandle(held);
  CHECK(FileExists(at.Path("NAVY\\Night watch.gta6film")) && !FolderExists(at.Path("Army")) && !FolderExists(at.other + "\\Army"));
}

// A film is saved while others are moved: what became of it is known before it is written.
void TheThreadsShareTheFiles() {
  FilmFiles files;
  CHECK(files.Take().empty());
  files.Do([](std::vector<FilmChange>* changes) { changes->push_back({"a", "b", {}, {}}); });
  files.Do([&](std::vector<FilmChange>* changes) {
    changes->push_back({"b", "c", {}, {}});
  });
  std::unique_lock<std::mutex> lock;
  const std::vector<FilmChange> changes = files.Take(&lock);
  CHECK(changes.size() == 2 && changes[1].to == "c" && lock.owns_lock());
  lock.unlock();
  CHECK(files.Take().empty());
  try {
    files.Do([](std::vector<FilmChange>* changes) {
      changes->push_back({"d", "e", {}, {}});
      throw std::runtime_error("no memory");
    });
  } catch (const std::exception&) {
  }
  CHECK(files.Take().size() == 1);
  // What a film saved a moment ago still gets beside it is waited for before each piece of work, and others can save meanwhile.
  std::string order;
  FilmFiles* asked = nullptr;
  FilmFiles later([&] {
    std::unique_lock<std::mutex> free;
    asked->Take(&free);
    order += free.owns_lock() ? "saved " : "held ";
  });
  asked = &later;
  for (int i = 0; i < 2; ++i) later.Do([&](std::vector<FilmChange>*) { order += "moved "; });
  CHECK(order == "saved moved saved moved ");
}

void NothingIsWrittenOver() {
  Folders at;
  const std::string path = at.Path("One.txt");
  CHECK(WriteText(path, "one", &at.error, false) && !WriteText(path, "two", &at.error, false) && TextOf(path) == "one");
  CHECK(WriteText(path, "two", &at.error) && TextOf(path) == "two" && !FileExists(path + ".saving"));
}

// The films of a view, as Names tells a list.
std::string Shown(const FilmList& list, const FilmView& view) {
  std::string all;
  for (const int at : view.films) {
    const SavedFilm& film = list.films[static_cast<size_t>(at)];
    all += (all.empty() ? "" : ", ") + SceneName(film.project, film.name);
  }
  return all;
}

void AListShowsWhatIsLookedFor() {
  FilmList list;
  list.projects = {"Military", "Miami"};
  const auto add = [&list](const char* project, const char* name) { list.films.push_back({name, "", 0, project, 0}); };
  add("", "Scene 10");
  add("Military", "Night watch 2");
  add("Miami", "night watch");
  add("Military", "\xC3\x9C" "berfall");
  add("", "scene 2");
  FilmView view = ViewFilms(list, kAllProjects, "", false);
  CHECK(view.films.size() == 5 && view.all == 5 && view.without == 2 && view.counts == (std::vector<int>{2, 1}));
  CHECK(Shown(list, ViewFilms(list, kAllProjects, "", true)) ==
        "Miami/night watch, Military/Night watch 2, scene 2, Scene 10, Military/\xC3\x9C" "berfall");
  CHECK(Shown(list, ViewFilms(list, "Military", "", false)) == "Military/Night watch 2, Military/\xC3\x9C" "berfall");
  CHECK(Shown(list, ViewFilms(list, "", "", true)) == "scene 2, Scene 10");
  // Each word, wherever it is; the counts say where the others are.
  view = ViewFilms(list, "Military", " watch  NIGHT ", false);
  CHECK(Shown(list, view) == "Military/Night watch 2" && view.all == 2 && view.without == 0 && view.counts == (std::vector<int>{1, 1}));
  CHECK(Shown(list, ViewFilms(list, kAllProjects, "uberfall", false)) == "Military/\xC3\x9C" "berfall");
  CHECK(ViewFilms(list, kAllProjects, "watch dawn", false).films.empty() && ViewFilms(FilmList(), "Gone", "", true).films.empty());
}

// A film kept for after a crash says which it was, and one kept by a director without projects is found as it was.
void AKeptFilmKnowsItsProject() {
  Folders at;
  const std::string military = at.Film("Military\\Night watch", 5), loose = at.Film("Night watch", 10);
  const FilmList list = ListFilms(at.all);
  CHECK(RecoveryName(military, at.all) == "Military/Night watch.gta6film" && RecoveryName(loose, at.all) == "Night watch.gta6film");
  CHECK(RecoveryName("", at.all).empty() && RecoveryName("D:\\Films\\Night watch.gta6film", at.all) == "Night watch.gta6film");
  const SavedFilm* found = FindRecovered(list, "Military/Night watch.gta6film");
  CHECK(found && found->path == military);
  found = FindRecovered(list, "Night watch.gta6film");
  CHECK(found && found->path == loose);
  found = FindRecovered(list, "MILITARY/night watch.gta6film");   // a project can be typed with other letters large
  CHECK(found && found->path == military);
  CHECK(!FindRecovered(list, "Dawn.gta6film") && !FindRecovered(list, "") && !FindRecovered(list, "../Night watch.gta6film"));
  CHECK(RecoveryProject(list, "Military/Gone.gta6film") == "Military" && RecoveryProject(list, "Military.gta6film").empty());
  CHECK(RecoveryProject(list, "Gone/Night watch.gta6film").empty() && RecoveryProject(list, "").empty());
  // The text a crash leaves carries it, and a film without one says nothing of it.
  const std::string name = "Military/Night watch.gta6film";
  CHECK(ReadRecoveryFile(FilmToText(GameFilm(), &name)) == name && ReadRecoveryFile(FilmToText(GameFilm())).empty());
  CHECK(ReadRecoveryFileNewer(FilmToText(GameFilm(), &name, true)) && !ReadRecoveryFileNewer(FilmToText(GameFilm(), &name)));
}

void SeveralAreMovedAndToldOf() {
  Folders at;
  const std::string a = at.Film("A"), b = at.Film("B"), c = at.Film("Military\\C"), taken = at.Film("Military\\B");
  FilmFiles files;
  const ScenesAt where{at.all, {}, {}};
  ScenesDone done = MoveScenes(&files, where, {a, b}, "Military");
  CHECK(!done.well && done.said == "A is in Military now. B was not moved: there is a scene of that name already.");
  CHECK(done.chosen == (std::vector<std::string>{at.Path("Military\\A.gta6film"), b}) && FileExists(b) && files.Take().size() == 1);
  done = MoveScenes(&files, where, {c}, "military");
  CHECK(done.well && done.said == "It is there already." && files.Take().empty());
  done = MoveScenes(&files, where, {c, taken, "D:\\Else.gta6film"}, "");
  CHECK(done.said.find("C is in no project now.") == 0 && done.said.find("2 scenes were not moved (B: there is") != std::string::npos);
  CHECK(files.Take().size() == 1);
  // A new project with them in it, and one in a name Windows does not take.
  done = MakeScenesProject(&files, where, {b}, " Miami: night ");
  CHECK(done.well && done.to == "Miami night" && FileExists(at.Path("Miami night\\B.gta6film")));
  CHECK(!MakeScenesProject(&files, where, {}, "military").well && MakeScenesProject(&files, where, {}, "Empty").said == "Empty is a project now.");
  // What is in the other home folder stays in that one.
  const std::string distant = at.other + "\\Far.gta6film";
  at.Put(distant, FilmToText(GameFilm()));
  done = MoveScenes(&files, where, {distant}, "Military");
  CHECK(done.well && FileExists(at.other + "\\Military\\Far.gta6film") && !FileExists(distant));
}

void AProjectGoesAndItsScenesStay() {
  Folders at;
  const std::string film = at.Film("Military\\Night watch"), loose = at.Film("Night watch");
  FilmFiles files;
  const ScenesAt where{at.all, {}, {}};
  const ToBin bin = [](const std::vector<std::string>& paths, std::string*) {
    for (const std::string& path : paths) fs::remove_all(fs::u8path(path));
    return true;
  };
  ScenesDone done = DeleteScenesProject(&files, where, {film}, "Military", bin);   // one of that name is there already
  CHECK(!done.well && FileExists(film) && done.said == "Military was not deleted: there is another scene Night watch without a project." && done.from.empty());
  // Told before anything is moved: no scene loses its project for one that stays.
  const std::string second = at.Film("Military\\Second");
  done = DeleteScenesProject(&files, where, {second, film}, "Military", bin);
  CHECK(!done.well && FileExists(film) && FileExists(second) && files.Take().empty());
  at.Put(at.Path("Harbour\\notes.txt"), "mine");
  const std::string kept = at.Film("Harbour\\Kept");
  done = DeleteScenesProject(&files, where, {kept}, "Harbour", bin);
  CHECK(!done.well && FileExists(kept) && files.Take().empty() && done.said == "Harbour was not deleted: there are other files in its folder.");
  fs::remove(fs::u8path(second));
  CHECK(RenameScene(&files, where, loose, "Dawn").well && !FileExists(loose) && TitleOf(at.Path("Dawn.gta6film")) == "Dawn|");
  done = DeleteScenesProject(&files, where, {film}, "Military", bin);
  CHECK(done.well && done.from == "Military" && FileExists(loose) && !FolderExists(at.Path("Military")));
  CHECK(done.said == "Military is deleted. 1 scene is in no project now.");
  done = DuplicateScenes(&files, {loose, at.Path("Gone.gta6film")});
  CHECK(!done.well && done.chosen == (std::vector<std::string>{at.Path("Night watch 2.gta6film")}));
  done = DeleteScenes(&files, where, {loose, at.Path("Dawn.gta6film")}, bin);
  CHECK(done.well && done.said == "2 scenes are in the recycle bin." && !FileExists(loose));
  CHECK(!RenameScene(&files, where, at.Path("Night watch 2.gta6film"), "  ").well);
}

// The film that is open goes where its file goes, with what was changed and not saved, and undo leads to no other film's LUT.
void TheOpenFilmFollowsItsFile() {
  Folders at;
  const std::string film = at.Film("Night watch", 0, "Dusk.cube");
  at.Put(at.Path("LUTs\\Dusk.cube"), "one");
  at.Put(at.Path("Military\\LUTs\\Dusk.cube"), "another");
  gta6d::Film read;
  CHECK(FilmFromText(TextOf(film), &read, &at.error));
  Document doc(read);
  doc.SetFilePath(film);
  doc.MarkSaved();
  FilmFiles files;
  CHECK(MoveScenes(&files, {at.all, film, "Dusk.cube"}, {film}, "Military").well);
  for (const FilmChange& change : files.Take()) FollowFilm(&doc, change);
  const std::string moved = at.Path("Military\\Night watch.gta6film");
  CHECK(doc.file_path() == moved && doc.film().look.lut == "Dusk 2.cube" && !doc.dirty() && !doc.CanUndo());
  CHECK(TextOf(at.Path("Military\\LUTs\\Dusk 2.cube")) == "one" && TitleOf(moved) == "Night watch|Dusk 2.cube");
  // Changed, with a LUT no saved film knows of: both go along.
  at.Put(at.Path("Military\\LUTs\\Dawn.cube"), "a third");
  doc.EditFilm("LUT")->look.lut = "Dawn.cube";
  CHECK(MoveScenes(&files, {at.all, moved, "Dawn.cube"}, {moved}, "Miami").well);
  for (const FilmChange& change : files.Take()) FollowFilm(&doc, change);
  CHECK(doc.dirty() && doc.film().look.lut == "Dawn.cube" && TextOf(at.Path("Miami\\LUTs\\Dawn.cube")) == "a third");
  CHECK(TextOf(at.Path("Miami\\LUTs\\Dusk 2.cube")) == "one");
  const std::string there = at.Path("Miami\\Night watch.gta6film");
  CHECK(RenameScene(&files, {at.all, there, "Dawn.cube"}, there, "Morning").well);
  for (const FilmChange& change : files.Take()) FollowFilm(&doc, change);
  CHECK(doc.film().title == "Morning" && doc.dirty() && doc.Undo() && doc.film().title == "Morning" && doc.film().look.lut == "Dusk 2.cube" && !doc.dirty());
  // Another film's change is none of its own, and deleted it is a film that no file has.
  FollowFilm(&doc, {there, "", {}, {}});
  CHECK(doc.file_path() == at.Path("Miami\\Morning.gta6film") && !doc.dirty());
  FollowFilm(&doc, {doc.file_path(), "", {}, {}});
  CHECK(doc.file_path().empty() && doc.dirty());
}

}  // namespace

int main() {
  TheFoldersAreTheProjects();
  AFilmIsFoundByItsName();
  ProjectsHaveNamesWindowsTakes();
  WithAFilmGoesWhatBelongsToIt();
  ARenamedFilmIsCalledThat();
  WhatCannotBeDoneIsNotDoneByHalf();
  ADuplicateHasTheNextNumber();
  DeletedIsInTheBin();
  RecordedMovementGoesAlong();
  ARenamedProjectTakesItsScenesAlong();
  TheThreadsShareTheFiles();
  NothingIsWrittenOver();
  AListShowsWhatIsLookedFor();
  AKeptFilmKnowsItsProject();
  SeveralAreMovedAndToldOf();
  AProjectGoesAndItsScenesStay();
  TheOpenFilmFollowsItsFile();
  return test::Finish("film_projects_tests");
}
