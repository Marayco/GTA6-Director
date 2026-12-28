// Saved scenes as one file for somebody else, and such a file from somebody else (core/share_scenes.h, core/stored_zip.h).

#include "core/share_scenes.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "core/body_file.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/json.h"
#include "core/png_writer.h"
#include "core/scene_preview.h"
#include "core/stored_zip.h"
#include "core/text_file.h"

using namespace gta6d;
namespace fs = std::filesystem;

namespace {

constexpr char kLut[] = "LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n";
constexpr char kOtherLut[] = "LUT_3D_SIZE 2\n0 0 0\n.5 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n";

std::string Bytes(const std::string& path) {
  std::ifstream in(fs::u8path(path), std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}
void Put(const std::string& path, const std::string& bytes) {
  fs::create_directories(fs::u8path(path).parent_path());
  std::ofstream out(fs::u8path(path), std::ios::binary | std::ios::trunc);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

// A Bink 2 file of three frames; `look` is what its pictures are made of.
std::string Video(char look) {
  const auto set = [](std::string* bytes, size_t at, uint32_t number) {
    for (int i = 0; i < 4; ++i) (*bytes)[at + static_cast<size_t>(i)] = static_cast<char>(number >> (8 * i));
  };
  constexpr uint32_t kFrames = 3, kTable = 44, kFrame = 100;
  std::string bytes(kTable + (kFrames + 1) * 4, '\0');
  const uint32_t first = static_cast<uint32_t>(bytes.size());
  std::memcpy(bytes.data(), "KB2g", 4);
  for (uint32_t i = 0; i <= kFrames; ++i) set(&bytes, kTable + i * 4, first + i * kFrame);
  bytes.resize(first + kFrames * kFrame, look);
  set(&bytes, 4, static_cast<uint32_t>(bytes.size() - 8));
  set(&bytes, 8, kFrames);
  set(&bytes, 12, kFrame);
  set(&bytes, 20, 640);
  set(&bytes, 24, 360);
  set(&bytes, 28, 30);
  set(&bytes, 32, 1);
  return bytes;
}

std::string Picture() {
  ScenePreview preview;
  preview.width = preview.height = 4;
  preview.seconds = 1;
  preview.frames.push_back(std::make_shared<const std::vector<uint8_t>>(8, uint8_t{7}));
  return PreviewBytes(preview);
}

BodyFile Movement(float degrees) {
  BodyFile file;
  file.tracks.resize(1);
  file.tracks[0].model = 77;
  BodyWriter writer(&file.tracks[0]);
  BodyLayout layout;
  layout.groups = {{11, 1}};
  for (int i = 0; i < 40; ++i) {
    BodyBone bone;
    const float half = (degrees + static_cast<float>(i)) * 0.0087f;
    bone.turn[0] = std::sin(half);
    bone.turn[3] = std::cos(half);
    bone.turn_is = BodyIs::Value;
    writer.Add(i / 30.0, layout, BodyBone{}, &bone, 1);
  }
  writer.Finish();
  return file;
}

// A person's home folder: Films, Screens, Movement.
struct Home {
  fs::path root;
  std::string films;
  std::vector<std::string> folders;
  FilmFiles files;
  ShareWork work;

  explicit Home(const char* name) : root(fs::temp_directory_path() / ("gta6d-share-tests-" + std::to_string(GetCurrentProcessId())) / name) {
    std::error_code ignored;
    fs::remove_all(root, ignored);
    films = (root / "Films").u8string();
    fs::create_directories(root / "Films");
    folders = {films};
  }
  ~Home() {
    std::error_code ignored;
    fs::remove_all(root, ignored);
  }
  std::string Path(const std::string& name) const { return films + "\\" + name; }
  std::string Screens(const std::string& name) const { return (root / "Screens").u8string() + "\\" + name; }

  struct Has {
    std::string lut, video, movement;
    bool picture = false;
  };
  static std::string FilmText(const std::string& title, const Has& has) {
    Film film = GameFilm();
    film.title = title;
    film.look.lut = has.lut;
    Shot& shot = film.shots.front();
    if (!has.video.empty()) {
      Item prop;
      prop.id = 900;
      prop.kind = ItemKind::Prop;
      prop.kit = "prop_tv_flat_01";
      prop.screen_movie = "file:" + has.video;
      shot.items.push_back(prop);
    }
    if (!has.movement.empty()) {
      Item car, driver;
      car.id = 901;
      car.kind = ItemKind::Vehicle;
      driver.id = 902;
      driver.kind = ItemKind::Actor;
      driver.rides = 901;
      driver.seat_body.file = has.movement;
      shot.items.push_back(car);
      shot.items.push_back(driver);
    }
    return FilmToText(film);
  }
  std::string AddFilm(const std::string& name, const Has& has = {}) {
    const std::string path = Path(name) + kFilmExtension;
    Put(path, FilmText(fs::u8path(path).stem().u8string(), has));
    if (has.picture) Put(PreviewPathOf(path), Picture());
    return path;
  }
  ScenesDone Out(const std::vector<std::string>& scenes, const std::string& project, const std::string& to) {
    return ExportScenes(&files, folders, scenes, project, "9.9.9", to, &work);
  }
  ScenesDone In(const std::string& from, const std::string& into = {}) { return ImportScenes(&files, folders, from, into, &work); }
  // Every file and folder there, to see that nothing changed.
  std::string All() const {
    std::vector<std::string> all;
    for (const auto& one : fs::recursive_directory_iterator(root)) {
      all.push_back(fs::relative(one.path(), root).generic_u8string() + (one.is_directory() ? "/" : ":" + std::to_string(Crc32(reinterpret_cast<const uint8_t*>(Bytes(one.path().u8string()).data()), static_cast<size_t>(one.file_size())))));
    }
    std::sort(all.begin(), all.end());
    std::string text;
    for (const std::string& one : all) text += one + "\n";
    return text;
  }
};

bool Reads(const std::string& path, Film* film) {
  std::string error;
  return FilmFromText(Bytes(path), film, &error);
}
std::string ScreenOf(const Film& film) {
  for (const Item& item : film.shots.front().items) {
    if (!item.screen_movie.empty()) return item.screen_movie;
  }
  return {};
}
std::string MovementOf(const Film& film) {
  for (const Item& item : film.shots.front().items) {
    if (item.seat_body.has()) return item.seat_body.file;
  }
  return {};
}
bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

void AProjectGoesThereAndComesBack() {
  Home from("from"), to("to");
  std::string id, second, error;
  CHECK(WriteBodyFile(fs::u8path(from.Path("Military\\Night watch movement")), Movement(3), &id, &error));
  // This one was never put beside its film: it is still in the movement folder of the home folder.
  CHECK(WriteBodyFile(from.root / "Movement", Movement(8), &second, &error));
  Put(from.Path("Military\\LUTs\\Dusk.cube"), kLut);
  Put(from.Screens("Clip one.bk2"), Video('a'));
  Put(from.Path("Military\\theme.mp3"), "music");
  Put(from.Path("Military\\notes.txt"), "notes");
  const std::string umlaut = "Military\\\xC3\x9C" "berfall am Hafen";
  const std::string film = from.AddFilm("Military\\Night watch", {"Dusk.cube", "Clip one.bk2", id, true}), other = from.AddFilm(umlaut, {"Dusk.cube", {}, second});
  const std::string file = (from.root / "Military.g6scenes").u8string();
  const std::string before = from.All();
  ScenesDone done = from.Out({film, other}, "Military", file);
  CHECK(done.well && done.said == "Military is exported, with 2 scenes.");
  CHECK(from.work.done == from.work.all && from.work.Percent() == 99);
  fs::copy_file(fs::u8path(file), to.root / "from a friend.g6scenes");
  fs::remove(fs::u8path(file));
  CHECK(from.All() == before);   // and nothing else is left there

  const std::string got = (to.root / "from a friend.g6scenes").u8string();
  const std::string bytes = Bytes(got);
  CHECK(!Has(bytes, "music") && !Has(bytes, "notes.txt") && !Has(bytes, from.root.u8string()) && !Has(bytes, from.root.filename().u8string() + "\\"));
  done = to.In(got);
  CHECK(done.well && done.said == "Military is imported, with 2 scenes." && done.to == "Military" && done.chosen.empty());
  CHECK(Bytes(to.Path("Military\\Night watch.gta6film")) == Bytes(film));   // letter for letter
  CHECK(Bytes(to.Path(umlaut + ".gta6film")) == Bytes(other));
  CHECK(Bytes(to.Path("Military\\LUTs\\Dusk.cube")) == kLut);
  CHECK(Bytes(to.Path("Military\\Previews\\Night watch.preview")) == Picture());
  CHECK(Bytes(to.Screens("Clip one.bk2")) == Video('a'));
  BodyFile body;
  CHECK(ReadBodyFile(fs::u8path(to.Path("Military\\Night watch movement\\" + id + ".g6move")), &body, &error) && BodyIdOf(body) == id);
  CHECK(ReadBodyFile(fs::u8path(to.Path(umlaut + " movement\\" + second + ".g6move")), &body, &error) && BodyIdOf(body) == second);
  const FilmList list = ListFilms(to.folders);
  CHECK(list.films.size() == 2 && list.projects == std::vector<std::string>{"Military"});
  CHECK(!(GetFileAttributesW(WideText(to.Path("Military")).c_str()) & FILE_ATTRIBUTE_HIDDEN));
  size_t top = 0;
  for (const auto& one : fs::directory_iterator(fs::u8path(to.films))) top += !one.path().empty();
  CHECK(top == 1);   // the folder it was written into is gone

  // Again: a project of that name is there, and stays as it is.
  Put(to.Path("Military\\Night watch.gta6film"), "changed here");
  to.work.done = 0;
  done = to.In(got);
  CHECK(done.well && done.to == "Military 2" && done.said == "Military 2 is imported, with 2 scenes.");
  CHECK(Bytes(to.Path("Military\\Night watch.gta6film")) == "changed here" && Bytes(to.Path("Military 2\\Night watch.gta6film")) == Bytes(film));
  CHECK(!FileExists(to.Screens("Clip one 2.bk2")));   // the same video is there already
}

void ScenesGoBesideOthers() {
  Home from("from"), to("to");
  std::string id, error;
  CHECK(WriteBodyFile(fs::u8path(from.Path("Miami\\Dawn movement")), Movement(5), &id, &error));
  Put(from.Path("Miami\\LUTs\\Dusk.cube"), kLut);
  Put(from.Path("LUTs\\Dusk.cube"), kOtherLut);
  Put(from.Screens("Clip.bk2"), Video('a'));
  // Two scenes of one name from two projects, with two LUTs of one name.
  const std::string one = from.AddFilm("Miami\\Dawn", {"Dusk.cube", "Clip.bk2", id, true}), two = from.AddFilm("Dawn", {"Dusk.cube"});
  const std::string file = (from.root / "two.g6scenes").u8string();
  ScenesDone done = from.Out({one, two}, {}, file);
  CHECK(done.well && done.said == "2 scenes are exported.");

  // There, everything has its name taken by something else.
  to.AddFilm("Mine\\Dawn");
  Put(to.Path("Mine\\LUTs\\Dusk.cube"), "another LUT");
  Put(to.Screens("clip.BK2"), Video('b'));
  Put(to.Path("Mine\\Previews\\Dawn 2.preview"), "of a film that is gone");
  const std::string mine = Bytes(to.Path("Mine\\Dawn.gta6film"));
  done = to.In(file, "Mine");
  CHECK(done.well && done.said == "2 scenes are imported." && done.to.empty());
  CHECK((done.chosen == std::vector<std::string>{to.Path("Mine\\Dawn 2.gta6film"), to.Path("Mine\\Dawn 2 2.gta6film")}));
  CHECK(Bytes(to.Path("Mine\\Dawn.gta6film")) == mine && Bytes(to.Path("Mine\\LUTs\\Dusk.cube")) == "another LUT" && Bytes(to.Screens("clip.BK2")) == Video('b'));
  Film film;
  CHECK(Reads(done.chosen[0], &film) && film.title == "Dawn 2" && ScreenOf(film) == "file:Clip 2.bk2" && MovementOf(film) == id);
  CHECK(film.look.lut != "Dusk.cube" && Bytes(to.Path("Mine\\LUTs\\" + film.look.lut)) == kLut && Bytes(to.Screens("Clip 2.bk2")) == Video('a'));
  CHECK(FileExists(to.Path("Mine\\Dawn 2 movement\\" + id + ".g6move")) && Bytes(to.Path("Mine\\Previews\\Dawn 2.preview")) == Picture());
  CHECK(Reads(done.chosen[1], &film) && Bytes(to.Path("Mine\\LUTs\\" + film.look.lut)) == kOtherLut);

  // A single one, into no project; and into one that went meanwhile.
  done = from.Out({one}, {}, file);
  CHECK(done.well && done.said == "Dawn is exported.");
  done = to.In(file);
  CHECK(done.well && done.said == "Dawn is imported." && FileExists(to.Path("Dawn.gta6film")) && FileExists(to.Path("LUTs\\Dusk.cube")));
  const std::string before = to.All();
  done = to.In(file, "Gone");
  CHECK(!done.well && Has(done.said, "the project Gone is not there any more") && to.All() == before);
}

void WhatIsMissingIsSaid() {
  Home from("from"), to("to");
  Put(from.Path("P\\LUTs\\Broken.cube"), "no LUT");
  Put(from.Screens("Cut.bk2"), Video('a').substr(0, 200));
  const std::string id = "0123456789abcdef", other = "fedcba9876543210";
  Put(from.Path("P\\One movement\\" + id + ".g6move"), "damaged");
  std::vector<std::string> films{from.AddFilm("P\\One", {"Broken.cube", "Cut.bk2", id}), from.AddFilm("P\\Two", {"Nowhere.cube", "Nowhere.bk2", other}),
                                 from.AddFilm("P\\Three", {{}, "Nowhere.bk2", {}})};
  Put(from.Path("P\\Four.gta6film"), "no film");
  films.push_back(from.Path("P\\Four.gta6film"));
  const std::string file = (from.root / "p.g6scenes").u8string();
  ScenesDone done = from.Out(films, "P", file);
  CHECK(done.well && Has(done.said, "P is exported, with 3 scenes. Not in it, because not found or damaged: 2 videos, 2 LUTs, the recorded movement of 2 takes."));
  CHECK(Has(done.said, "1 scene could not be read (Four: not a GTA6 Director film"));
  done = to.In(file);
  CHECK(done.well && done.said == "P is imported, with 3 scenes. Not in the file: 2 videos, 2 LUTs, the recorded movement of 2 takes.");
  Film film;
  CHECK(Reads(to.Path("P\\One.gta6film"), &film) && ScreenOf(film) == "file:Cut.bk2" && MovementOf(film) == id);

  done = from.Out({films[3]}, {}, file);
  CHECK(!done.well && done.said == "Four was not exported: no scene could be read." && !FileExists(file + ".saving"));
  CHECK(!from.Out({}, "Empty", file).well);
  CHECK(!from.Out({films[0]}, {}, from.Path("Nowhere\\x.g6scenes")).well);
}

void APathIsOnlyAName() {
  // No director writes a path into a film; one written by hand does not go out with it.
  Home from("from"), to("to");
  std::string text = Home::FilmText("Hand", {"Dusk.cube", "Clip.bk2", {}});
  text.replace(text.find("Dusk.cube"), 9, "D:\\\\somebody's\\\\Dusk.cube");
  const std::string named = "file:Clip.bk2";
  text.replace(text.find(named), named.size(), "file:C:\\\\Users\\\\somebody\\\\Clip.bk2");
  Put(from.Path("Hand.gta6film"), text);
  Put(from.Screens("Clip.bk2"), Video('a'));
  const std::string file = (from.root / "hand.g6scenes").u8string();
  const ScenesDone done = from.Out({from.Path("Hand.gta6film")}, {}, file);
  CHECK(done.well && done.said == "Hand is exported. Not in it, because not found or damaged: 1 video, 1 LUT." && !Has(Bytes(file), "somebody"));
  CHECK(to.In(file).well);
  Film film;
  CHECK(Reads(to.Path("Hand.gta6film"), &film) && ScreenOf(film) == named && film.look.lut == "Dusk.cube");
}

void NamesOfEveryKindGoIn() {
  Home from("from"), to("to");
  const std::string project = "Director showcase with all the scenes that were filmed on the boulevard";
  const std::string name(118, 'n');
  std::string id, error;
  CHECK(WriteBodyFile(from.root / "Movement", Movement(3), &id, &error));
  std::vector<std::string> films{from.AddFilm("A  double   space"), from.AddFilm("a double space"), from.AddFilm(name, {{}, "Upper.BK2", id})};
  Put(from.Screens("Upper.BK2"), Video('u'));
  const std::string file = (from.root / "names.g6scenes").u8string();
  CHECK(from.Out(films, project, file).well);
  const ScenesDone done = to.In(file);
  CHECK(done.well && done.said == done.to + " is imported, with 3 scenes." && project.compare(0, done.to.size(), done.to) == 0 && done.to.size() > 50);
  const FilmList list = ListFilms(to.folders);
  CHECK(list.films.size() == 3);
  for (const SavedFilm& film : list.films) {
    // Short enough for its movement to be read and written there.
    CHECK(WideText(film.path).size() < MAX_PATH);
    if (film.name[0] == 'n') CHECK(FileExists(to.films + "\\" + done.to + "\\" + film.name + " movement\\" + id + ".g6move"));
  }
  CHECK(Bytes(to.Screens("Upper.bk2")) == Video('u'));
}

// --- files nobody should have made ---------------------------------------------------------------

struct Entry {
  std::string name, bytes;
  int method = 0;
  int64_t claims = -1;        // its size, when it lies about it
  int64_t begins = -1;        // where it is, when it lies about that
  bool bad_sum = false;
};

std::string RawZip(const std::vector<Entry>& entries, uint32_t count_more = 0) {
  std::string out, list;
  const auto put = [](std::string* to, uint64_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) to->push_back(static_cast<char>(value >> (8 * i)));
  };
  for (const Entry& one : entries) {
    const uint32_t at = static_cast<uint32_t>(one.begins >= 0 ? one.begins : static_cast<int64_t>(out.size()));
    const uint32_t sum = Crc32(reinterpret_cast<const uint8_t*>(one.bytes.data()), one.bytes.size()) ^ (one.bad_sum ? 1u : 0u);
    const uint32_t size = static_cast<uint32_t>(one.claims >= 0 ? one.claims : static_cast<int64_t>(one.bytes.size()));
    const auto facts = [&](std::string* to) {
      put(to, 0x0800, 2);
      put(to, static_cast<uint32_t>(one.method), 2);
      put(to, 0, 4);
      put(to, sum, 4);
      put(to, one.method ? one.bytes.size() : size, 4);
      put(to, size, 4);
      put(to, one.name.size(), 2);
      put(to, 0, 2);
    };
    if (one.begins < 0) {
      put(&out, 0x04034B50, 4);
      put(&out, 20, 2);
      facts(&out);
      out += one.name + one.bytes;
    }
    put(&list, 0x02014B50, 4);
    put(&list, 20, 2);
    put(&list, 20, 2);
    facts(&list);
    put(&list, 0, 10);
    put(&list, at, 4);
    list += one.name;
  }
  const size_t at = out.size();
  out += list;
  put(&out, 0x06054B50, 4);
  put(&out, 0, 4);
  put(&out, entries.size() + count_more, 2);
  put(&out, entries.size() + count_more, 2);
  put(&out, list.size(), 4);
  put(&out, at, 4);
  put(&out, 0, 2);
  return out;
}

Entry ListOf(const std::vector<std::string>& scenes, const std::string& project = "Pack", int version = kShareFormat) {
  json::Value list = json::Value::Object(), names = json::Value::Array();
  list.Set("format", json::Value::String("gta6-director-scenes"));
  list.Set("version", json::Value::Number(version));
  if (!project.empty()) list.Set("project", json::Value::String(project));
  for (const std::string& name : scenes) names.Push(json::Value::String(name));
  list.Set("scenes", std::move(names));
  return {"scenes.json", json::Write(list)};
}

void NothingOfAHostileFileIsWritten() {
  Home to("to");
  to.AddFilm("Mine\\Dawn");
  Put(to.Screens("Clip.bk2"), Video('m'));
  const std::string file = (to.root / "hostile.g6scenes").u8string();
  const std::string film = Home::FilmText("One", {});
  const Entry one{"scenes/One.gta6film", film}, list = ListOf({"One"});
  Put(file, "");
  // Everything that is there but the file itself is as it was, and it says `why`.
  const auto refused = [&](const std::string& bytes, const std::string& why) {
    Put(file, "");
    const std::string before = to.All();
    Put(file, bytes);
    const ScenesDone done = to.In(file);
    Put(file, "");
    const bool ok = !done.well && Has(done.said, "hostile.g6scenes was not imported: ") && Has(done.said, why) && to.All() == before && !FileExists((to.root / "evil").u8string());
    if (!ok) std::printf("  said: %s (wanted: %s)\n", done.said.c_str(), why.c_str());
    return ok;
  };
  const std::string name = "with a name that is not allowed", place = "does not belong there", whole = "damaged";

  // The names.
  for (const char* bad : {"../evil", "scenes/../../evil.gta6film", "scenes/../evil.gta6film", "scenes/..\\..\\evil.gta6film", "/evil.gta6film", "C:\\evil.gta6film",
                          "C:/evil.gta6film", "scenes/C:evil.gta6film", "\\\\server\\share\\evil.gta6film", "//server/share/evil.gta6film", "scenes/CON.gta6film",
                          "scenes/nul.gta6film", "scenes/COM1.x.gta6film", "scenes/con .x.gta6film", "scenes/COM\xC2\xB9.gta6film", "scenes/conin$.gta6film",
                          "scenes/a\nb.gta6film", "scenes/a\x01.gta6film", "scenes/end .gta6film", "scenes/end..gta6film", "scenes/a:b.gta6film", "scenes/.gta6film",
                          "scenes/\xFF\xFE.gta6film", "videos/../evil.bk2", "videos/AUX.bk2", "scenes/One movement/../../0123456789abcdef.g6move",
                          "scenes/../0123456789abcdef.g6move", "scenes/LUTs/../../evil.cube", "scenes/Previews/..\\One.preview"}) {
    if (!refused(RawZip({list, one, {bad, film}}), "it has a file in it")) CHECK(!bad);
  }
  CHECK(refused(RawZip({list, one, {"scenes/One.exe", "MZ"}}), place));
  CHECK(refused(RawZip({list, one, {"scenes/theme.mp3", "music"}}), place));
  CHECK(refused(RawZip({list, one, {"settings.json", "{}"}}), place));
  CHECK(refused(RawZip({list, one, {"scenes/LUTs/One.gta6film", film}}), place));
  CHECK(refused(RawZip({list, one, {"scenes/One movement/evil.g6move", "x"}}), place));
  CHECK(refused(RawZip({list, one, {"scenes/Folder/", ""}}), name));
  CHECK(refused(RawZip({list, one, {"scenes/a\\b movement/0123456789abcdef.g6move", "x"}}), whole));
  CHECK(refused(RawZip({ListOf({"One"}, "..\\..\\evil"), one, one}), "it has two files of one name"));
  CHECK(refused(RawZip({list, one, {"scenes/ONE.gta6film", film}}), "it has two files of one name"));
  CHECK(refused(RawZip({ListOf({"One"}, "LUTs"), one}), "a name no folder can have"));
  CHECK(refused(RawZip({ListOf({"One"}, "..\\.."), one}), "a name no folder can have"));

  // The sizes.
  CHECK(refused(RawZip({list, {"scenes/One.gta6film", film, 0, 0xFFFFFFFF}}), whole));
  CHECK(refused(RawZip({list, {"scenes/One.gta6film", film, 0, 0x7FFFFFFF}}), whole));
  CHECK(refused(RawZip({list, {"scenes/One.gta6film", film, 0, 3}}), whole));
  CHECK(refused(RawZip({list, {"scenes/One.gta6film", std::string(20, 'x'), 8, 0xFFFFFFFE}}), whole));       // what it says it unpacks to
  CHECK(refused(RawZip({list, one, {"scenes/Two.gta6film", film, 0, -1, 0}}), whole));                       // the bytes of another one again
  std::vector<Entry> on_one{list, one};
  for (int i = 0; i < 500; ++i) on_one.push_back({"scenes/S" + std::to_string(i) + ".gta6film", film, 0, -1, static_cast<int64_t>(30 + list.name.size() + list.bytes.size())});
  CHECK(refused(RawZip(on_one), whole));
  CHECK(refused(RawZip({list, one}, 7), whole));
  std::vector<Entry> many{list, one};
  for (size_t i = 0; i < kMostShareFiles; ++i) many.push_back({"scenes/S" + std::to_string(i) + ".gta6film", ""});
  CHECK(refused(RawZip(many), "there are too many files in it"));
  CHECK(refused(RawZip({list, one, {"scenes/Previews/One.preview", std::string((32u << 20) + 1, 'x')}}), "larger than it may be"));

  // What is in them.
  CHECK(refused(RawZip({list, {"scenes/One.gta6film", film, 0, -1, -1, true}}), whole));
  CHECK(refused(RawZip({list, {"scenes/One.gta6film", "{}"}}), "its scene One cannot be read"));
  CHECK(refused(RawZip({list, one, {"scenes/One movement/0123456789abcdef.g6move", "G6DMOVE\nand then something else"}}), "the recorded movement of One cannot be used"));
  std::string id, error;
  CHECK(WriteBodyFile(to.root / "made", Movement(4), &id, &error));
  const std::string body = Bytes((to.root / "made").u8string() + "\\" + id + ".g6move");
  CHECK(refused(RawZip({list, one, {"scenes/One movement/0123456789abcdef.g6move", body}}), "the recorded movement of One cannot be used"));   // under another's name
  std::string changed = body;
  changed.back() ^= 1;
  CHECK(refused(RawZip({list, one, {"scenes/One movement/" + id + ".g6move", changed}}), "the recorded movement of One cannot be used"));
  CHECK(refused(RawZip({list, one, {"scenes/Two movement/" + id + ".g6move", body}}), whole));   // of no scene
  CHECK(refused(RawZip({list, one, {"scenes/LUTs/One.cube", "no LUT"}}), "its LUT One.cube cannot be used"));
  CHECK(refused(RawZip({list, one, {"videos/One.bk2", Video('x').substr(0, 150)}}), "its video One.bk2 is damaged"));
  CHECK(refused(RawZip({list, one, {"scenes/Previews/One.preview", "no picture"}}), "was not imported"));
  CHECK(refused(RawZip({one}), "it is not a file of scenes"));
  CHECK(refused(RawZip({ListOf({"One", "Two"}), one}), whole));
  CHECK(refused(RawZip({ListOf({}), {"videos/One.bk2", Video('x')}}), "there are no scenes in it"));
  CHECK(refused("", "it is not a file of scenes"));
  CHECK(refused(std::string(5000, '\0'), "it is not a file of scenes"));

  // A newer format, whatever else is in it and however that is packed.
  CHECK(refused(RawZip({ListOf({"One"}, "Pack", kShareFormat + 1), {"takes/new.bin", "?", 93, 5000}}), "a newer GTA6 Director made it. Update yours to import it."));

  // And as it should be, that same file is taken.
  Put(file, RawZip({list, one, {"scenes/One movement/" + id + ".g6move", body}, {"videos/One.bk2", Video('x')}}));
  CHECK(to.In(file).well && FileExists(to.Path("Pack\\One.gta6film")) && Bytes(to.Screens("One.bk2")) == Video('x'));
}

void ACutFileIsRefusedAtEveryPlace() {
  Home from("from"), to("to");
  const std::string film = from.AddFilm("One", {{}, "Clip.bk2", {}, true}), file = (from.root / "one.g6scenes").u8string();
  Put(from.Screens("Clip.bk2"), Video('a'));
  CHECK(from.Out({film}, "Pack", file).well);
  const auto as_it_was = [&] {
    const bool same = Bytes(to.Path("Pack\\One.gta6film")) == Bytes(film) && Bytes(to.Screens("Clip.bk2")) == Video('a') && Bytes(to.Path("Pack\\Previews\\One.preview")) == Picture();
    std::error_code ignored;
    fs::remove_all(fs::u8path(to.Path("Pack")), ignored);
    fs::remove_all(to.root / "Screens", ignored);
    return same;
  };
  const std::string whole = Bytes(file), before = to.All();
  const size_t step = std::max<size_t>(1, whole.size() / 150);
  bool refused = true;
  for (size_t size = 0; size < whole.size(); size += size + 60 > whole.size() ? 1 : step) {
    Put(file, whole.substr(0, size));
    if (to.In(file).well) refused = false;
  }
  // One letter wrong anywhere: where that harms nothing, as in a file's time, it brings what was put in.
  int taken = 0;
  for (size_t at = 0; at < whole.size(); at += at + 800 > whole.size() ? 3 : step) {
    std::string wrong = whole;
    wrong[at] ^= 0x20;
    Put(file, wrong);
    if (!to.In(file).well) continue;
    ++taken;
    if (!as_it_was()) refused = false;
  }
  CHECK(taken < 40);
  CHECK(refused && to.All() == before);
}

void StoppedItLeavesNothing() {
  Home from("from"), to("to");
  Put(from.Screens("Clip.bk2"), Video('a'));
  std::string id, error;
  CHECK(WriteBodyFile(from.root / "Movement", Movement(4), &id, &error));
  const std::string film = from.AddFilm("One", {{}, "Clip.bk2", id, true}), file = (from.root / "one.g6scenes").u8string();
  const std::string empty = from.All();
  from.work.stop = true;
  ScenesDone done = from.Out({film}, "Pack", file);
  CHECK(done.well && done.said == "The export was stopped." && from.All() == empty);
  from.work.stop = false;
  CHECK(from.Out({film}, "Pack", file).well);

  to.AddFilm("Mine\\Dawn");
  const std::string before = to.All();
  to.work.stop = true;
  done = to.In(file);
  CHECK(done.well && done.said == "The import was stopped. Nothing was added." && to.All() == before);
  // The game that closes stops it too, and so does the person at whatever moment they do.
  std::atomic<bool> leaving{true};
  to.work.stop = false;
  to.work.leaving = &leaving;
  CHECK(to.In(file).said == "The import was stopped. Nothing was added." && to.All() == before);
  to.work.leaving = nullptr;
  int stopped = 0;
  for (int after = 0; after < 40; ++after) {
    ShareWork work;
    std::thread person([&work, after] {
      for (int i = 0; i < after * 20; ++i) std::this_thread::yield();
      work.stop = true;
    });
    done = ImportScenes(&to.files, to.folders, file, {}, &work);
    person.join();
    if (done.to.empty()) {
      ++stopped;
      if (to.All() != before) CHECK(!"something was left");
    } else {
      std::error_code ignored;
      fs::remove_all(fs::u8path(to.Path(done.to)), ignored);
      fs::remove_all(to.root / "Screens", ignored);
    }
  }
  CHECK(stopped > 0);
}

void WhatFailsAtTheEndIsTakenBack() {
  Home from("from"), to("to");
  Put(from.Screens("A.bk2"), Video('a'));
  Put(from.Path("LUTs\\Dusk.cube"), kLut);
  const std::vector<std::string> films{from.AddFilm("One", {"Dusk.cube", "A.bk2", {}, true}), from.AddFilm("Two")};
  const std::string file = (from.root / "two.g6scenes").u8string();
  CHECK(from.Out(films, {}, file).well);
  to.AddFilm("Mine");
  fs::create_directories(to.root / "Screens");
  fs::create_directories(fs::u8path(to.Path("Previews")));
  const std::string before = to.All();
  // The person saves a film called Two just before the scenes are put in place.
  FilmFiles late([&] { Put(to.Path("Two.gta6film"), "just saved"); });
  ScenesDone done = ImportScenes(&late, to.folders, file, {}, &to.work);
  CHECK(!done.well && Has(done.said, "there is one of that name already") && Bytes(to.Path("Two.gta6film")) == "just saved");
  fs::remove(fs::u8path(to.Path("Two.gta6film")));
  CHECK(to.All() == before);

  // What a game that ended in the middle left behind goes with the next one; a person's own folder does not.
  const std::string left = to.Path(".import-" + std::to_string(GetCurrentProcessId())), own = to.Path(".import-7 of mine");
  Put(left + "\\s\\half.gta6film", "half");
  SetFileAttributesW(WideText(left).c_str(), FILE_ATTRIBUTE_HIDDEN);
  Put(own + "\\kept.txt", "kept");
  CHECK(ListFilms(to.folders).projects == std::vector<std::string>{".import-7 of mine"});
  done = to.In(file);
  CHECK(done.well && !FolderExists(left) && FileExists(own + "\\kept.txt") && FileExists(to.Path("Two.gta6film")));

  // Without a folder to write to.
  CHECK(Has(ImportScenes(&to.files, {""}, file, {}, &to.work).said, "Windows does not let the game write"));
  CHECK(Has(ImportScenes(&to.files, to.folders, to.Path("nothing.g6scenes"), {}, &to.work).said, "nothing.g6scenes was not imported: it is not there"));
}

void TheZipItself() {
  const fs::path path = fs::temp_directory_path() / ("gta6d-share-tests-" + std::to_string(GetCurrentProcessId()) + ".zip");
  std::string error;
  {
    ZipWriter zip;
    CHECK(zip.Open(path, &error) && zip.Add("a.txt", "123456789", &error) && zip.Add("empty", "", &error));
    CHECK(!zip.Add("large", 0xFFFFFFFF, [](void*, size_t) { return true; }, &error) && Has(error, "4 GB"));
    CHECK(zip.Add("folder/b.txt", std::string(700000, 'b'), &error) && zip.Close(&error));
  }
  {
    ZipReader zip;
    char some[9];
    CHECK(zip.Open(path, 3, &error) && zip.files().size() == 3 && zip.files()[0].crc == 0xCBF43926u && zip.files()[2].size == 700000);
    CHECK(zip.Begin(zip.files()[0]) && !zip.End() && zip.Read(some, 4) && zip.Read(some + 4, 5) && zip.End() && !zip.Read(some, 1) && std::memcmp(some, "123456789", 9) == 0);
    CHECK(zip.Begin(zip.files()[1]) && zip.End());
    CHECK(!ZipReader().Open(path, 2, &error) && error == "there are too many files in it");
  }
  std::error_code ignored;
  fs::remove(path, ignored);
}

}  // namespace

int main() {
  TheZipItself();
  AProjectGoesThereAndComesBack();
  ScenesGoBesideOthers();
  WhatIsMissingIsSaid();
  APathIsOnlyAName();
  NamesOfEveryKindGoIn();
  NothingOfAHostileFileIsWritten();
  ACutFileIsRefusedAtEveryPlace();
  StoppedItLeavesNothing();
  WhatFailsAtTheEndIsTakenBack();
  std::error_code ignored;
  fs::remove_all(fs::temp_directory_path() / ("gta6d-share-tests-" + std::to_string(GetCurrentProcessId())), ignored);
  return test::Finish("share_scenes_tests");
}
