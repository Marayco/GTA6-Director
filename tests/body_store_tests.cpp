#include <windows.h>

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

// Whose track goes on to the end of the recording is in no file: it follows from all of them, and is there as they are read.
void TestWhoWasSeenToTheEndIsKnown() {
  BodyFile file = *Made(1, 90);
  file.tracks.push_back(Made(2, 84)->tracks.front());
  file.tracks.push_back(Made(3, 70)->tracks.front());
  for (const BodyTrack& track : file.tracks) CHECK(!track.to_the_end);
  std::string id, error;
  BodyFile back;
  const fs::path folder = Fresh("ends");
  CHECK(WriteBodyFile(folder, file, &id, &error) && ReadBodyFile(BodyPathIn(folder, id), &back, &error) && back.tracks.size() == 4);
  if (back.tracks.size() == 4) CHECK(back.tracks[0].to_the_end && back.tracks[1].to_the_end && back.tracks[2].to_the_end && !back.tracks[3].to_the_end);
}

void TestDamagedFiles() {
  const fs::path folder = Fresh("damaged");
  std::string id, error;
  CHECK(WriteBodyFile(folder, *Made(3), &id, &error));
  const fs::path path = BodyPathIn(folder, id);
  const std::string good = Read(path);
  BodyFile back;
  // CheckBodyFile sees every changed byte as well, without reading them into anything.
  const auto checked = [&](const std::string& text, std::string* name) {
    size_t at = 0;
    return CheckBodyFile(text.size(), [&](void* to, size_t count) {
      if (count > text.size() - at) return false;
      std::memcpy(to, text.data() + at, count);
      at += count;
      return true;
    }, name, &error);
  };
  std::string name;
  CHECK(checked(good, &name) && name == id);
  const auto bad = [&](const std::string& text, bool sum_is_right = false) {
    Write(path, text);
    if (checked(text, &name) != sum_is_right || error.empty() != sum_is_right) return false;
    error.clear();
    return !ReadBodyFile(path, &back, &error) && back.tracks.empty() && !error.empty();
  };
  CHECK(bad(""));
  CHECK(bad(good.substr(0, 20)));
  CHECK(bad(good.substr(0, good.size() - 1)));
  CHECK(bad(good + "x"));
  std::string newer = good;
  newer[8] = static_cast<char>(kBodyFileVersion + 1);
  CHECK(bad(newer) && error == "a newer GTA6 Director made it");
  // One that says it has more in it than it does.
  newer[8] = static_cast<char>(kBodyFileVersion);
  CHECK(bad(newer, true));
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
    const uint64_t before = store.came();
    store.Want({first}, film);
    store.WaitUntilDone();
    CHECK(store.came() == before + 1);   // what was worked out without it is worked out anew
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
  store.Tidy({home}, 30);
  store.WaitUntilDone();
  CHECK(fs::exists(BodyPathIn(work, old_used)) && !fs::exists(BodyPathIn(work, old_unused)) && fs::exists(BodyPathIn(work, young)));
  CHECK(said.find(old_unused) != std::string::npos);
}

const auto kLongAgo = std::chrono::hours(24 * 40);

// Nothing is removed that a film may name: not that of a saved film, wherever it is now, nor while a film cannot be read.
void TestTidyIsCareful() {
  const fs::path home = Fresh("careful"), work = home / "Movement", away = Fresh("away");
  std::string error;
  const auto age = [&](const std::string& id) { fs::last_write_time(BodyPathIn(work, id), fs::file_time_type::clock::now() - kLongAgo); };
  // Saved outside the home folder, and the film then carried off without the folder beside it.
  {
    BodyStore store;
    store.SetWorkFolder([&] { return work; });
    const std::string id = store.Keep(Made(1)), taken_out = store.Keep(Made(2));
    CHECK(store.SaveBeside((away / "Film.gta6film").u8string(), {id, taken_out}, &error));
    fs::copy_file(BodyPathIn(work, id), BodyPathIn(work, "0123456789abcdef"));   // what no film was ever saved with
    CHECK(store.SaveBeside((away / "Film.gta6film").u8string(), {id}, &error));   // an older copy of the film may have it still
    age(id);
    age(taken_out);
    age("0123456789abcdef");
    fs::remove_all(away);
    store.Want({}, std::string());
    store.Tidy({home, home / "none"}, 30);
    store.WaitUntilDone();
    CHECK(fs::exists(BodyPathIn(work, id)) && fs::exists(BodyPathIn(work, taken_out)) && !fs::exists(BodyPathIn(work, "0123456789abcdef")));
  }
  // Opened from elsewhere.
  fs::remove_all(work);
  {
    BodyStore store;
    store.SetWorkFolder([&] { return work; });
    std::string id;
    CHECK(WriteBodyFile(away / "Film movement", *Made(3), &id, &error));
    store.Want({id}, (away / "Film.gta6film").u8string());
    store.WaitUntilDone();
    CHECK(store.Get(id));
    age(id);
    store.Want({}, std::string());
    store.Tidy({home}, 30);
    store.WaitUntilDone();
    CHECK(fs::exists(BodyPathIn(work, id)));
  }
  // A film that is there and does not let itself be read may name any of them; a kept film in the second folder counts too.
  std::string kept, other;
  CHECK(WriteBodyFile(work, *Made(4), &kept, &error) && WriteBodyFile(work, *Made(5), &other, &error));
  age(kept);
  age(other);
  Write(away / "kept-film.json", "{\"movement\":\"" + kept + "\"}");
  const fs::path locked = home / "locked.gta6film";
  Write(locked, "{\"movement\":\"" + other + "\"}");
  BodyStore store;
  store.SetWorkFolder([&] { return work; });
  {
    const HANDLE held = CreateFileW(locked.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    store.Tidy({home, away}, 30);
    store.WaitUntilDone();
    CloseHandle(held);
  }
  CHECK(fs::exists(BodyPathIn(work, kept)) && fs::exists(BodyPathIn(work, other)));
  fs::remove(locked);
  // Half a file that a crash left goes; one that is being written stays.
  Write(work / "0123456789abcdef.g6move.saving", "half");
  Write(work / "1123456789abcdef.g6move.saving", "half");
  fs::last_write_time(work / "0123456789abcdef.g6move.saving", fs::file_time_type::clock::now() - kLongAgo);
  store.Tidy({home, away}, 30);
  store.WaitUntilDone();
  CHECK(fs::exists(BodyPathIn(work, kept)) && !fs::exists(BodyPathIn(work, other)));
  CHECK(!fs::exists(work / "0123456789abcdef.g6move.saving") && fs::exists(work / "1123456789abcdef.g6move.saving"));
}

// The game could not write to Documents the last time: what it recorded then is in the other home folder.
void TestTheOtherFolder() {
  const fs::path work = Fresh("home") / "Movement", other = Fresh("other home") / "Movement";
  std::string id, error;
  CHECK(WriteBodyFile(other, *Made(1), &id, &error));
  BodyStore store;
  store.SetWorkFolder([&] { return work; }, [&] { return other; });
  store.Want({id}, std::string());
  store.WaitUntilDone();
  CHECK(store.StateOf(id) == BodyStore::State::There && store.Get(id));
  CHECK(fs::exists(BodyPathIn(work, id)) && fs::exists(BodyPathIn(other, id)));
}

// A folder whose name Windows takes and no text can hold, beside the film.
void TestAStrangeName() {
  const fs::path films = Fresh("strange"), work = films / "Movement";
  fs::create_directories(films / L"a\xD800" L"b movement");
  std::string id, error;
  CHECK(WriteBodyFile(films / "Other movement", *Made(1), &id, &error));
  Write(films / L"\xD800.g6move", "x");
  BodyStore store;
  store.SetWorkFolder([&] { return work; });
  store.Want({id}, (films / "Film.gta6film").u8string());
  store.Tidy({films}, 30);
  store.WaitUntilDone();
  CHECK(store.StateOf(id) == BodyStore::State::There);
}

void TestNoRoomInTheMemory() {
  const fs::path work = Fresh("room");
  std::string id, error, why;
  CHECK(WriteBodyFile(work, *Made(1), &id, &error));
  uint64_t room = fs::file_size(BodyPathIn(work, id)) - 1;
  BodyStore store;
  store.SetWorkFolder([&] { return work; });
  store.SetRoom([&] { return room; });
  store.Want({id}, std::string());
  store.WaitUntilDone();
  CHECK(store.StateOf(id, &why) == BodyStore::State::Missing && !store.Get(id) && why.find("memory") != std::string::npos);
  room += 1;
  store.Want({id}, std::string());
  store.WaitUntilDone();
  CHECK(store.StateOf(id) == BodyStore::State::There && store.Get(id));
}

// The movement folder has half of it: that never takes the place of the film's own.
void TestAHalfCopy() {
  const fs::path home = Fresh("half"), work = home / "Movement";
  const std::string film = (home / "Film.gta6film").u8string(), second = (home / "Second.gta6film").u8string();
  std::string id, error;
  const auto file = Made(1);
  CHECK(WriteBodyFile(home / "Film movement", *file, &id, &error));
  const std::string whole = Read(BodyPathIn(home / "Film movement", id)), half = whole.substr(0, whole.size() / 2);
  fs::create_directories(work);
  BodyStore store;
  store.SetWorkFolder([&] { return work; });
  store.Want({id}, film);
  store.WaitUntilDone();
  Write(BodyPathIn(work, id) += ".new", half);
  fs::rename(BodyPathIn(work, id) += ".new", BodyPathIn(work, id));
  CHECK(store.SaveBeside(film, {id}, &error) && Read(BodyPathIn(home / "Film movement", id)) == whole);
  CHECK(store.SaveBeside(second, {id}, &error) && Read(BodyPathIn(home / "Second movement", id)) == whole);
  Write(BodyPathIn(work, id) += ".new", half);
  fs::rename(BodyPathIn(work, id) += ".new", BodyPathIn(work, id));
  CHECK(store.SaveBeside(second, {}, &error) && store.SaveBeside(film, {}, &error));
  CHECK(Read(BodyPathIn(work, id)) == whole);
}

// Large v3 recordings are written once by Keep, loaded demand-paged by Want, and stay readable after SaveBeside moves them.
void TestV3DemandPagedStoreFlow() {
  const fs::path home = Fresh("v3-store"), work = home / "Movement", films = home / "Films";
  fs::create_directories(films);
  const std::string film = (films / "City.gta6film").u8string();

  auto large = std::make_shared<BodyFile>();
  large->tracks.resize(2);
  for (size_t t = 0; t < 2; ++t) {
    BodyTrack& track = large->tracks[t];
    track.model = 5000 + t;
    track.feet_below = 0.95f;
    BodyWriter writer(&track);
    BodyLayout layout;
    layout.groups = {{77, 48}, {88, 16}};
    for (int i = 0; i < 160; ++i) {
      std::vector<BodyBone> bones(64);
      for (size_t b = 0; b < 64; ++b) {
        const float half = static_cast<float>(std::sin(i * 0.08 + static_cast<double>(b) * 0.3 + static_cast<double>(t))) * 0.5f;
        bones[b].turn[1] = std::sin(half);
        bones[b].turn[3] = std::cos(half);
        bones[b].turn_is = BodyIs::Value;
      }
      BodyBone body;
      body.place[0] = static_cast<float>(i) * 0.04f;
      body.place_is = body.turn_is = BodyIs::Value;
      writer.Add(i / 36.0, layout, body, bones.data(), bones.size());
    }
    writer.Finish();
  }

  std::string id, error;
  {
    BodyStore store;
    store.SetWorkFolder([&] { return work; });
    id = store.Keep(large);
    CHECK(store.SaveBeside(film, {id}, &error));
    store.WaitUntilDone();
    // Confirm v3 format was written.
    const std::string raw = Read(BodyPathIn(work, id));
    uint32_t ver = 0;
    CHECK(raw.size() >= 12);
    if (raw.size() >= 12) std::memcpy(&ver, raw.data() + 8, 4);
    CHECK(ver == 3);
  }

  // Reopen in a fresh store with a tight chunk cache, then move the film's copy back to work and still page chunks cleanly.
  {
    BodyStore store;
    store.SetWorkFolder([&] { return work; });
    store.SetChunkCacheLimit(16 * 1024);
    store.Want({id}, film);
    store.WaitUntilDone();
    const auto loaded = store.Get(id);
    CHECK(loaded && loaded->pager && loaded->tracks.size() == 2);
    if (loaded && loaded->tracks.size() == 2) {
      CHECK(loaded->tracks[0].blocks.front().data.empty());
      // Remove the copy beside the film so the pager must use the work fallback path.
      CHECK(store.SaveBeside(film, {}, &error));
      BodyReader r_orig, r_paged;
      BodyPose p_orig, p_paged;
      for (int i = 0; i < 160; i += 17) {
        CHECK(r_orig.At(large->tracks[0], i / 36.0, &p_orig));
        CHECK(r_paged.AtKept(loaded->tracks[0], i / 36.0, &p_paged));
        CHECK(p_orig.bones.size() == p_paged.bones.size());
        CHECK(std::memcmp(p_orig.bones.data(), p_paged.bones.data(), p_orig.bones.size() * sizeof(BodyBone)) == 0);
      }
      CHECK(Same(*loaded, *large));
    }
  }
}

}  // namespace

int main() {
  TestAFileComesBack();
  TestWhoWasSeenToTheEndIsKnown();
  TestDamagedFiles();
  TestARecordingIsKeptAndSaved();
  TestNothingIsLeftBehindOrLost();
  TestSavingInTheBackground();
  TestNoFolderToWriteIn();
  TestTidy();
  TestTidyIsCareful();
  TestTheOtherFolder();
  TestAStrangeName();
  TestNoRoomInTheMemory();
  TestAHalfCopy();
  TestV3DemandPagedStoreFlow();
  std::error_code code;
  fs::remove_all(fs::temp_directory_path() / "gta6d-body-store", code);
  return test::Finish("body_store_tests");
}
