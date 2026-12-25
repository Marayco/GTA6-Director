#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "check.h"
#include "core/body_file.h"
#include "core/body_store.h"

using namespace gta6d;
namespace fs = std::filesystem;

namespace {

fs::path Fresh(const char* name) {
  const fs::path folder = fs::temp_directory_path() / "gta6d-body-store" / name;
  std::error_code code;
  fs::remove_all(folder, code);
  fs::create_directories(folder, code);
  return folder;
}

std::shared_ptr<BodyFile> Made(float degrees, int samples = 60) {
  auto file = std::make_shared<BodyFile>();
  file->tracks.resize(2);
  for (size_t t = 0; t < 2; ++t) {
    BodyTrack& track = file->tracks[t];
    track.model = 1000 + t;
    track.feet_below = 0.98f;
    BodyWriter writer(&track);
    BodyLayout layout;
    layout.groups = {{11, 2}, {12, 1}};
    for (int i = 0; i < samples; ++i) {
      BodyBone bones[3];
      for (BodyBone& bone : bones) {
        const float half = (degrees + static_cast<float>(i)) * 0.0087f;
        bone.turn[0] = std::sin(half);
        bone.turn[3] = std::cos(half);
        bone.turn_is = BodyIs::Value;
      }
      writer.Add(i / 30.0, layout, BodyBone{}, bones, 3);
    }
    writer.Finish();
  }
  return file;
}

bool Same(const BodyFile& a, const BodyFile& b) { return BodyIdOf(a) == BodyIdOf(b); }

std::string Read(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}
void Write(const fs::path& path, const std::string& text) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << text;
}

void TestAFileComesBack() {
  const fs::path folder = Fresh("file");
  const auto file = Made(3);
  std::string id, error;
  CHECK(WriteBodyFile(folder / "new" / "folder", *file, &id, &error));
  CHECK(IsBodyId(id) && id == BodyIdOf(*file));
  const fs::path path = BodyPathIn(folder / "new" / "folder", id);
  CHECK(fs::exists(path) && !fs::exists(path.u8string() + ".saving"));
  BodyFile back;
  CHECK(ReadBodyFile(path, &back, &error));
  CHECK(back.tracks.size() == 2 && back.tracks[1].model == 1001 && back.tracks[1].feet_below == 0.98f);
  CHECK(Same(back, *file));
  CHECK(!Same(*Made(4), *file));
  CHECK(!IsBodyId("") && !IsBodyId("0123456789abcdeF") && !IsBodyId("../../0123456789") && !IsBodyId("0123456789abcdef0"));
  // None at all is a file too.
  CHECK(WriteBodyFile(folder, BodyFile{}, &id, &error) && ReadBodyFile(BodyPathIn(folder, id), &back, &error) && back.tracks.empty());
}

void TestDamagedFiles() {
  const fs::path folder = Fresh("damaged");
  std::string id, error;
  CHECK(WriteBodyFile(folder, *Made(3), &id, &error));
  const fs::path path = BodyPathIn(folder, id);
  const std::string good = Read(path);
  BodyFile back;
  const auto bad = [&](const std::string& text) {
    Write(path, text);
    error.clear();
    return !ReadBodyFile(path, &back, &error) && back.tracks.empty() && !error.empty();
  };
  CHECK(bad(""));
  CHECK(bad(good.substr(0, 20)));
  CHECK(bad(good.substr(0, good.size() - 1)));
  CHECK(bad(good + "x"));
  std::string newer = good;
  newer[8] = 2;
  CHECK(bad(newer) && error == "a newer GTA6 Director made it");
  // Every byte counts, wherever it is: no change goes through, and none takes the reader out of the file.
  for (size_t at = 12; at < good.size(); at += at < 200 ? 1 : 7) {
    std::string changed = good;
    changed[at] = static_cast<char>(changed[at] ^ 0x55);
    CHECK(bad(changed));
  }
  Write(path, good);
  CHECK(ReadBodyFile(path, &back, &error));
  CHECK(!ReadBodyFile(folder / "none.g6move", &back, &error));
}

void TestARecordingIsKeptAndSaved() {
  const fs::path home = Fresh("kept"), work = home / "Movement", films = home / "Films";
  fs::create_directories(films);
  const std::string film = (films / fs::u8path(u8"Nachtfahrt \u00FC.gta6film")).u8string();
  const auto one = Made(1), two = Made(2);
  std::string first, second, error;
  {
    BodyStore store;
    store.SetWorkFolder([&] { return work; });
    first = store.Keep(one);
    second = store.Keep(two);
    CHECK(store.Get(first) == one && store.StateOf(first) == BodyStore::State::There);
    CHECK(store.SaveBeside(film, {first, second}, &error));
    CHECK(fs::exists(BodyPathIn(work, first)) && fs::exists(BodyPathIn(MovementBeside(fs::u8path(film)), first)));
    // A take is deleted and the film saved again: its file leaves the film's folder and stays for an undo.
    CHECK(store.SaveBeside(film, {second}, &error));
    CHECK(!fs::exists(BodyPathIn(MovementBeside(fs::u8path(film)), first)) && fs::exists(BodyPathIn(work, first)));
    CHECK(store.SaveBeside(film, {first, second}, &error));
    // Under a second name the film has its own.
    CHECK(store.SaveBeside((films / "Second.gta6film").u8string(), {first}, &error));
    CHECK(fs::exists(BodyPathIn(films / "Second movement", first)));
  }
  // Another day, and the movement folder is gone.
  fs::remove_all(work);
  {
    BodyStore store;
    store.SetWorkFolder([&] { return work; });
    store.Want({first}, film);
    store.WaitUntilDone();
    CHECK(store.StateOf(first) == BodyStore::State::There && store.Get(first) && Same(*store.Get(first), *one));
    CHECK(fs::exists(BodyPathIn(work, first)));   // an autosave of this film finds it there
    // What the film no longer uses leaves the memory, and comes back when it does.
    store.Want({second}, film);
    store.WaitUntilDone();
    CHECK(!store.Get(first) && store.Get(second));
    store.Want({first, second}, std::string());
    store.WaitUntilDone();
    CHECK(store.Get(first) && store.Get(second));
  }
  // The film was given another name by hand.
  fs::remove_all(work);
  fs::rename(fs::u8path(film).parent_path() / "Second movement", films / "Third movement");
  {
    BodyStore store;
    store.SetWorkFolder([&] { return work; });
    store.Want({first, "0123456789abcdef"}, (films / "Renamed.gta6film").u8string());
    store.WaitUntilDone();
    CHECK(store.StateOf(first) == BodyStore::State::There);
    std::string why;
    CHECK(store.StateOf("0123456789abcdef", &why) == BodyStore::State::Missing && !why.empty());
    CHECK(!store.SaveBeside((films / "Fourth.gta6film").u8string(), {first, "0123456789abcdef"}, &error) && !error.empty());
    CHECK(fs::exists(BodyPathIn(films / "Fourth movement", first)));
  }
}

void TestNothingIsLeftBehindOrLost() {
  const fs::path home = Fresh("behind"), work = home / "Movement";
  const std::string film = (home / "Film.gta6film").u8string();
  std::string error;
  BodyStore store;
  store.SetWorkFolder([&] { return work; });
  CHECK(store.SaveBeside(film, {}, &error) && !fs::exists(home / "Film movement"));
  const std::string id = store.Keep(Made(1));
  CHECK(store.SaveBeside(film, {id}, &error));
  // The only file of it is the film's: it goes to the movement folder, not away.
  store.WaitUntilDone();
  fs::remove_all(work);
  CHECK(store.SaveBeside(film, {}, &error));
  CHECK(!fs::exists(home / "Film movement") && fs::exists(BodyPathIn(work, id)));
  // Something else in the film's folder stays there.
  CHECK(store.SaveBeside(film, {id}, &error));
  Write(home / "Film movement" / "notes.txt", "mine");
  CHECK(store.SaveBeside(film, {}, &error));
  CHECK(fs::exists(home / "Film movement" / "notes.txt") && !fs::exists(BodyPathIn(home / "Film movement", id)));
}

void TestSavingInTheBackground() {
  const fs::path home = Fresh("later");
  BodyStore store;
  store.SetWorkFolder([&] { return home / "Movement"; });
  std::vector<std::string> failed;
  const auto fail = [&](const std::string& error) { failed.push_back(error); };
  const std::string id = store.Keep(Made(1));   // still on its way to the disk as the film is saved
  store.SaveBesideLater((home / "Film.gta6film").u8string(), {id}, fail);
  store.WaitUntilDone();
  CHECK(failed.empty() && fs::exists(BodyPathIn(home / "Film movement", id)));
  store.SaveBesideLater((home / "Film.gta6film").u8string(), {id, "0123456789abcdef"}, fail);
  store.WaitUntilDone();
  CHECK(failed.size() == 1);
}

void TestNoFolderToWriteIn() {
  BodyStore store;
  store.SetWorkFolder([] { return fs::path(); });
  const auto file = Made(1);
  const std::string id = store.Keep(file);
  store.WaitUntilDone();
  std::string why, error;
  CHECK(store.StateOf(id, &why) == BodyStore::State::There && !why.empty());
  store.Want({}, std::string());
  CHECK(store.Get(id) == file);   // it is nowhere else
  const fs::path films = Fresh("nowhere");
  CHECK(store.SaveBeside((films / "Film.gta6film").u8string(), {id}, &error) && fs::exists(BodyPathIn(films / "Film movement", id)));
  store.Want({}, std::string());
  CHECK(!store.Get(id));
}

void TestTidy() {
  const fs::path home = Fresh("tidy"), work = home / "Movement";
  std::string old_used, old_unused, young;
  std::string error;
  WriteBodyFile(work, *Made(1), &old_used, &error);
  WriteBodyFile(work, *Made(2), &old_unused, &error);
  WriteBodyFile(work, *Made(3), &young, &error);
  const auto long_ago = fs::file_time_type::clock::now() - std::chrono::hours(24 * 40);
  fs::last_write_time(BodyPathIn(work, old_used), long_ago);
  fs::last_write_time(BodyPathIn(work, old_unused), long_ago);
  fs::create_directories(home / "Films");
  Write(home / "Films" / "a.gta6film", "{\"movement\":\"" + old_used + "\"}");
  std::string said;
  BodyStore store([&](const std::string& line) { said += line; });
  store.SetWorkFolder([&] { return work; });
  store.Tidy(home, 30);
  store.WaitUntilDone();
  CHECK(fs::exists(BodyPathIn(work, old_used)) && !fs::exists(BodyPathIn(work, old_unused)) && fs::exists(BodyPathIn(work, young)));
  CHECK(said.find(old_unused) != std::string::npos);
}

}  // namespace

int main() {
  TestAFileComesBack();
  TestDamagedFiles();
  TestARecordingIsKeptAndSaved();
  TestNothingIsLeftBehindOrLost();
  TestSavingInTheBackground();
  TestNoFolderToWriteIn();
  TestTidy();
  std::error_code code;
  fs::remove_all(fs::temp_directory_path() / "gta6d-body-store", code);
  return test::Finish("body_store_tests");
}
