#include "core/share_scenes.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <system_error>
#include <utility>

#include "core/body_file.h"
#include "core/body_play.h"
#include "core/body_store.h"
#include "core/cube_lut.h"
#include "core/file_names.h"
#include "core/film_io.h"
#include "core/guarded_work.h"
#include "core/json.h"
#include "core/png_writer.h"
#include "core/scene_preview.h"
#include "core/scene_props.h"
#include "core/screen_video.h"
#include "core/stored_zip.h"
#include "core/text_file.h"

namespace gta6d {
namespace {

namespace fs = std::filesystem;

constexpr char kFormat[] = "gta6-director-scenes";
constexpr char kList[] = "scenes.json";
constexpr std::string_view kScenes = "scenes/", kVideos = "videos/", kLuts = "LUTs", kPreviews = "Previews", kMovement = " movement",
                           kLutEnd = ".cube", kPreviewEnd = ".preview", kVideoEnd = ".bk2", kMoveEnd = kBodyExtension, kFilmEnd = kFilmExtension;
constexpr char kMovementFolder[] = "Movement";      // of the home folder (plugin/film_movement.cpp)
constexpr char kHalfDone[] = ".import-";            // the folder an import is written into, then the number of the process
constexpr uint64_t kMostList = 4u << 20;
constexpr uint64_t kMostPreview = 32u << 20;
constexpr uint64_t kSpareRoom = 64ull << 20;        // left free on the disk
constexpr size_t kAtOnce = 1u << 20;
constexpr size_t kCacheBudget = 64u << 20;          // max bytes cached in RAM to avoid re-reading verified files
constexpr size_t kCacheSingleMax = 32u << 20;
constexpr char kNotWhole[] = "it is damaged, or not all of it is there";

struct NoCase {
  bool operator()(const std::wstring& a, const std::wstring& b) const {
    return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_LESS_THAN;
  }
};
using Names = std::set<std::wstring, NoCase>;       // that Windows takes for different files
template <typename T>
using Named = std::map<std::wstring, T, NoCase>;

bool EndsWith(std::string_view text, std::string_view end) {
  return text.size() > end.size() && text.substr(text.size() - end.size()) == end;
}
std::string FolderOf(const std::string& path) { return path.substr(0, path.find_last_of("\\/")); }
std::string FileOf(const std::string& path) { return path.substr(path.find_last_of("\\/") + 1); }
fs::path PathOf(const std::string& path) { return fs::u8path(path); }
bool Taken(const std::string& path) { return GetFileAttributesW(WideText(path).c_str()) != INVALID_FILE_ATTRIBUTES; }
std::string Counted(size_t count, const char* one, const char* many) { return std::to_string(count) + " " + (count == 1 ? one : many); }

// What is there of a name without its end, "Dusk" of "Dusk.cube", and the name with a number: "Dusk 2.cube".
std::string Numbered(const std::string& stem, int number, std::string_view end = {}) {
  return (number == 1 ? stem : stem + " " + std::to_string(number)) + std::string(end);
}

// A name that is one file's or folder's on every Windows: none that leads elsewhere, none of a device, none that Windows would
// make another of.
bool PlainName(const std::string& name) {
  if (name.empty() || NarrowText(WideText(name)) != name || SafeFileName(name) != name) return false;
  std::string stem = name.substr(0, name.find('.'));
  while (!stem.empty() && stem.back() == ' ') stem.pop_back();
  if (stem.empty()) return true;
  if (SafeFileName(stem) != stem) return false;
  for (const char* device : {"CONIN$", "CONOUT$"}) {
    if (SameName(stem, device)) return false;
  }
  // The small raised digits count as digits there.
  for (const char* digit : {"\xC2\xB9", "\xC2\xB2", "\xC2\xB3"}) {
    if (SameName(stem, std::string("COM") + digit) || SameName(stem, std::string("LPT") + digit)) return false;
  }
  return true;
}

// The first of "Dusk.cube", "Dusk 2.cube"... that is not in `names`, which has it afterwards.
std::string NewName(const std::string& wanted, std::string_view end, Names* names) {
  std::string stem = SafeFileName(wanted);
  if (!PlainName(stem)) stem = "Scene";
  for (int number = 1;; ++number) {
    std::string name = Numbered(stem, number);
    while (!PlainName(name)) {   // with its number it is longer than a name may be, and no import would take it
      do stem.pop_back();
      while (!stem.empty() && (NarrowText(WideText(stem)) != stem || stem.back() == ' ' || stem.back() == '.'));
      if (stem.empty()) stem = "Scene";
      name = Numbered(stem, number);
    }
    name += end;
    if (names->insert(WideText(name)).second) return name;
  }
}

// How many of each kind are not there.
struct Missing {
  std::set<std::string> luts, videos, movement;

  std::string Said(const char* before) const {
    std::string said;
    const auto add = [&](const std::string& what) { said += (said.empty() ? "" : ", ") + what; };
    if (!videos.empty()) add(Counted(videos.size(), "video", "videos"));
    if (!luts.empty()) add(Counted(luts.size(), "LUT", "LUTs"));
    if (!movement.empty()) add("the recorded movement of " + Counted(movement.size(), "take", "takes"));
    return said.empty() ? said : " " + std::string(before) + ": " + said + ".";
  }
};

// The name of the person's own video in what a film says of a screen; empty for one of the game's.
std::string OwnVideo(const std::string& written) {
  std::string movie;
  return ScreenMovieFromText(written, &movie) ? CustomScreenMovieFile(movie) : std::string();
}

// A film may only name a video. One that has a path all the same (no director writes it, but a person can) keeps the last part
// of it; empty when that is no name either.
std::string WithoutPath(const std::string& written, std::string* video) {
  std::string movie;
  if (ScreenMovieFromText(written, &movie) || written.find_first_of(":\\/") == std::string::npos) return written;
  const std::string last = written.substr(written.find_last_of(":\\/") + 1);
  if (!ScreenMovieFromText("file:" + last, &movie)) return {};
  *video = CustomScreenMovieFile(movie);
  return movie;
}

uint64_t SizeOf(const std::string& path) {
  std::error_code code;
  const uintmax_t size = fs::file_size(PathOf(path), code);
  return code ? 0 : static_cast<uint64_t>(size);
}

void FlushPath(const std::string& path) {
  if (const HANDLE made = CreateFileW(WideText(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
      made != INVALID_HANDLE_VALUE) {
    FlushFileBuffers(made);
    CloseHandle(made);
  }
}

bool WriteBytesToFile(const std::string& path, std::string_view bytes, std::string* error) {
  std::vector<char> io_buf(std::clamp<size_t>(bytes.size(), 4096, kAtOnce));
  std::ofstream out;
  out.rdbuf()->pubsetbuf(io_buf.data(), static_cast<std::streamsize>(io_buf.size()));
  out.open(PathOf(path), std::ios::binary | std::ios::trunc);
  if (out && !bytes.empty()) out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  out.close();
  if (!out.good()) {
    *error = "Windows did not write all of it";
    return false;
  }
  FlushPath(path);
  return true;
}

// The next bytes of a file on the disk, buffered and counted for whoever waits. `why` when they are not to be had.
class FileBytes {
 public:
  FileBytes(const std::string& path, ShareWork* work, std::string* why) : work_(work), why_(why) {
    const uint64_t size = SizeOf(path);
    buf_.resize(static_cast<size_t>(std::clamp<uint64_t>(size, 4096, kAtOnce)));
    in_.rdbuf()->pubsetbuf(buf_.data(), static_cast<std::streamsize>(buf_.size()));
    in_.open(PathOf(path), std::ios::binary);
  }
  bool operator()(void* to, size_t count) {
    if (work_->Stopped()) return false;
    if (!in_ || !in_.read(static_cast<char*>(to), static_cast<std::streamsize>(count))) {
      *why_ = "a file of it changed, or cannot be read any more";
      return false;
    }
    work_->done += count;
    return true;
  }

 private:
  std::vector<char> buf_;   // declared before `in_` so it outlives the stream buffer
  std::ifstream in_;
  ShareWork* work_;
  std::string* why_;
};

// Verifies a movement file on disk in a single buffered pass. If `cached` is non-null, captures the
// verified bytes so the caller can pack them without reading the file from disk a second time.
bool WholeMovement(const std::string& path, uint64_t size, const std::string& id, ShareWork* work, std::string* cached) {
  if (!FileExists(path)) return false;
  std::string found, why, unread;
  FileBytes bytes(path, work, &unread);
  if (!cached) {
    return CheckBodyFile(size, [&](void* to, size_t count) { return bytes(to, count); }, &found, &why) && found == id;
  }
  std::string kept;
  kept.reserve(static_cast<size_t>(size));
  const bool ok = CheckBodyFile(
      size,
      [&](void* to, size_t count) {
        if (!bytes(to, count)) return false;
        kept.append(static_cast<const char*>(to), count);
        return true;
      },
      &found, &why);
  if (!ok || found != id) return false;
  *cached = std::move(kept);
  return true;
}

bool SameBytesAsFile(std::string_view bytes, const std::string& path, ShareWork* work) {
  if (SizeOf(path) != bytes.size()) return false;
  std::vector<char> io_buf(std::clamp<size_t>(bytes.size(), 4096, kAtOnce));
  std::ifstream in;
  in.rdbuf()->pubsetbuf(io_buf.data(), static_cast<std::streamsize>(io_buf.size()));
  in.open(PathOf(path), std::ios::binary);
  if (!in) return false;
  std::vector<char> there(std::min<size_t>(bytes.size(), kAtOnce));
  for (size_t at = 0; at < bytes.size();) {
    const size_t count = std::min(there.size(), bytes.size() - at);
    if (work->Stopped() || !in.read(there.data(), static_cast<std::streamsize>(count))) return false;
    if (std::memcmp(bytes.data() + at, there.data(), count) != 0) return false;
    at += count;
  }
  return true;
}

ScenesDone Said(std::string said, bool well) {
  ScenesDone done;
  done.said = std::move(said);
  done.well = well;
  return done;
}

// --- writing one -------------------------------------------------------------------------------

struct PackedScene {
  std::string path, name, lut;   // the film's file, its name in there, and its LUT's when that is another
  uint32_t sum = 0;   // of its text as it was looked at
  bool has_screen_movie = false;
};
struct PackedFile {
  std::string path, name;
  uint64_t size = 0;
  std::string cached;            // populated when already read & verified in memory
};

class Export {
 public:
  Export(const std::vector<std::string>& folders, ShareWork* work) : folders_(folders), work_(work) {}

  // What goes in.
  bool Look(const std::vector<std::string>& films, std::string* error) {
    // What is to be read is counted first, by the films' own sizes: the rest comes to it as it is found.
    for (const std::string& film : films) work_->all += 2 * SizeOf(film);
    for (const std::string& film : films) {
      if (work_->Stopped()) return false;
      LookAt(film);
    }
    if (scenes_.empty()) *error = unread_.empty() ? "there are no scenes in it" : "no scene could be read";
    else if (scenes_.size() > kMostShareScenes) *error = "more than " + std::to_string(kMostShareScenes) + " scenes do not go into one file";
    else if (scenes_.size() + rest_.size() + 1 > kMostShareFiles) *error = "there is more in it than one file can hold";
    return error->empty();
  }

  bool Write(const std::string& to, const std::string& project, const std::string& version, std::string* error) {
    ZipWriter zip;
    if (!zip.Open(PathOf(to), error)) return false;
    json::Value list = json::Value::Object(), names = json::Value::Array();
    list.Set("format", json::Value::String(kFormat));
    list.Set("version", json::Value::Number(kShareFormat));
    list.Set("director", json::Value::String(version));
    if (!project.empty()) list.Set("project", json::Value::String(ProjectIn(project)));
    for (const PackedScene& scene : scenes_) names.Push(json::Value::String(scene.name));
    list.Set("scenes", std::move(names));
    if (!zip.Add(kList, json::Write(list), error)) return false;
    for (const PackedScene& scene : scenes_) {
      if (work_->Stopped()) return false;
      std::string text, named;
      if (!ReadText(scene.path, &text, error)) return false;
      if (Crc32(reinterpret_cast<const uint8_t*>(text.data()), text.size()) != scene.sum) {
        *error = "a scene of it was saved meanwhile. Export it again";   // what it names now may not be in the file
        return false;
      }
      work_->done += text.size();
      if (scene.has_screen_movie && WithScreenVideos(text, [](const std::string& written) {
            std::string ignored;
            return WithoutPath(written, &ignored);
          }, &named)) {
        text = std::move(named);
      }
      if (!scene.lut.empty() && WithFilmNames(text, {}, scene.lut, &named)) text = std::move(named);
      if (!zip.Add(std::string(kScenes) + scene.name + kFilmExtension, text, error)) return false;
    }
    for (const PackedFile& file : rest_) {
      if (work_->Stopped()) return false;
      if (!file.cached.empty()) {
        if (!zip.Add(file.name, file.cached, error)) return false;
        continue;
      }
      FileBytes bytes(file.path, work_, error);
      if (!zip.Add(file.name, file.size, [&](void* out, size_t count) { return bytes(out, count); }, error)) return false;
    }
    return !work_->Stopped() && zip.Close(error);
  }

  size_t scenes() const { return scenes_.size(); }
  const std::string& first() const { return scenes_.front().name; }
  // What is not in it, and why.
  std::string Rest() const {
    std::string said = missing_.Said("Not in it, because not found or damaged");
    if (!unread_.empty()) said += " " + Counted(unread_.size(), "scene", "scenes") + " could not be read (" + unread_.front() + ").";
    return said;
  }

 private:
  // A folder made in Explorer can have a longer name than a project here.
  static std::string ProjectIn(std::string wanted) {
    std::string name, ignored;
    while (!ProjectName(wanted, &name, &ignored) || !PlainName(name)) {
      if (wanted.empty()) return "Scenes";
      do wanted.pop_back();
      while (NarrowText(WideText(wanted)) != wanted);   // not in the middle of a letter
    }
    return name;
  }

  void LookAt(const std::string& path) {
    std::string text, why, title, lut;
    Film film;
    const std::string stem = PlaceOf(path, {}).name;
    if (!ReadText(path, &text, &why) || !FilmFromText(text, &film, &why)) {
      unread_.push_back(stem + ": " + why);
      return;
    }
    work_->done += text.size();
    PackedScene scene{path, NewName(stem, {}, &scene_names_), {}, Crc32(reinterpret_cast<const uint8_t*>(text.data()), text.size()),
                      text.find("\"screen_movie\"") != std::string::npos};
    if (const std::string preview = PreviewPathOf(path); FileExists(preview)) {
      std::string bytes;
      ScenePreview read;
      if (SizeOf(preview) <= kMostPreview && ReadText(preview, &bytes, &why) && ReadPreview(bytes, &read, &why)) {
        AddCached(preview, std::string(kScenes) + std::string(kPreviews) + "/" + scene.name + std::string(kPreviewEnd), std::move(bytes));
      }
    }
    for (const std::string& id : MovementFilesOf(film)) {
      std::string from, cached;
      const std::string file = id + kBodyExtension;
      std::vector<std::string> places{MovementBeside(PathOf(path)).u8string()};
      for (const std::string& films : folders_) {
        if (!films.empty()) places.push_back(FolderOf(films) + "\\" + kMovementFolder);
      }
      for (const std::string& place : places) {
        if (work_->Stopped()) return;
        const std::string here = place + "\\" + file;
        if (!FileExists(here)) continue;
        const uint64_t size = SizeOf(here);
        work_->all += size;
        const bool can_cache = size > 0 && size <= kCacheSingleMax && size <= cache_left_;
        if (WholeMovement(here, size, id, work_, can_cache ? &cached : nullptr)) {
          from = here;
          break;
        }
      }
      if (from.empty()) {
        missing_.movement.insert(id);
      } else if (!cached.empty()) {
        cache_left_ -= cached.size();
        // Already read and counted once during WholeMovement; Write packs directly from memory.
        rest_.push_back({from, std::string(kScenes) + scene.name + std::string(kMovement) + "/" + file, cached.size(), std::move(cached)});
      } else {
        Add(from, std::string(kScenes) + scene.name + std::string(kMovement) + "/" + file);
      }
    }
    if (ReadFilmNames(text, &title, &lut) && !lut.empty()) scene.lut = Lut(path, lut);
    if (scene.has_screen_movie) {
      std::string ignored;
      WithScreenVideos(text, [&](const std::string& written) {
        std::string led_out, video = OwnVideo(written);
        const std::string now = WithoutPath(written, &led_out);
        if (!led_out.empty()) missing_.videos.insert(led_out);
        else if (now.empty()) missing_.videos.insert(written);
        else if (!video.empty()) Video(video);
        return written;
      }, &ignored);
    }
    scenes_.push_back(std::move(scene));
  }

  // The film's LUT goes in. What the film is to call it there, when that is another name.
  std::string Lut(const std::string& film, const std::string& lut) {
    std::string from = FolderOf(film) + "\\" + std::string(kLuts) + "\\" + lut, text, why;
    if (!IsLutName(lut)) {   // one with a path, as no director writes it: only a name goes out
      const std::string last = lut.substr(lut.find_last_of(":\\/") + 1), name = IsLutName(last) ? last : std::string("LUT.cube");
      missing_.luts.insert(name);
      return name;
    }
    if (!FileExists(from) && !folders_.empty()) from = folders_[0] + "\\" + std::string(kLuts) + "\\" + lut;
    CubeLut read;
    if (SizeOf(from) > kMostLutBytes || !ReadText(from, &text, &why) || !ReadCubeLut(text, &read, &why)) {
      missing_.luts.insert(lut);
      return {};
    }
    for (const auto& [path, name] : luts_) {
      std::string other;
      if (SameName(path, from) || (SizeOf(path) == text.size() && ReadText(path, &other, &why) && other == text)) return name == lut ? std::string() : name;
    }
    const std::string name = NewName(lut.substr(0, lut.size() - kLutEnd.size()), kLutEnd, &lut_names_);
    luts_.emplace_back(from, name);
    AddCached(from, std::string(kScenes) + std::string(kLuts) + "/" + name, std::move(text));
    return name == lut ? std::string() : name;
  }

  void Video(const std::string& name) {
    if (!video_names_.insert(WideText(name)).second) return;
    std::vector<std::string> homes;
    for (const std::string& films : folders_) homes.push_back(films.empty() ? std::string() : FolderOf(films));
    ScreenVideoFile file;
    std::string why;
    const std::string stem = name.substr(0, name.size() - kVideoEnd.size());
    if (!PlainName(stem) || !ReadScreenVideo(homes, name, kMostScreenVideoBytes + kScreenVideoPadding, &file, &why)) {
      missing_.videos.insert(name);
      return;
    }
    for (const std::string& home : homes) {
      const std::string path = home + "\\" + kScreensFolder + "\\" + name;
      if (home.empty() || !FileExists(path)) continue;
      Add(path, std::string(kVideos) + stem + std::string(kVideoEnd));   // one that ends in .BK2 too
      return;
    }
  }

  void Add(const std::string& path, const std::string& name) {
    rest_.push_back({path, name, SizeOf(path), {}});
    work_->all += rest_.back().size;
  }

  void AddCached(const std::string& path, const std::string& name, std::string bytes) {
    if (!bytes.empty() && bytes.size() <= kCacheSingleMax && bytes.size() <= cache_left_) {
      cache_left_ -= bytes.size();
      rest_.push_back({path, name, bytes.size(), std::move(bytes)});
    } else {
      Add(path, name);
    }
  }

  const std::vector<std::string>& folders_;
  ShareWork* const work_;
  size_t cache_left_ = kCacheBudget;
  std::vector<PackedScene> scenes_;
  std::vector<PackedFile> rest_;
  std::vector<std::pair<std::string, std::string>> luts_;   // the files, and their names in there
  Names scene_names_, lut_names_, video_names_;
  std::vector<std::string> unread_;
  Missing missing_;
};

// --- reading one -------------------------------------------------------------------------------

bool Runs(uint32_t process) {
  const HANDLE handle = OpenProcess(SYNCHRONIZE, FALSE, process);
  if (!handle) return GetLastError() == ERROR_ACCESS_DENIED;
  const bool runs = WaitForSingleObject(handle, 0) == WAIT_TIMEOUT;
  CloseHandle(handle);
  return runs;
}

// A folder of the import's own, beside the films but not in sight. It goes with all that is still in it.
class HalfDone {
 public:
  ~HalfDone() { Remove(); }
  bool Make(const std::string& films, std::string* error) {
    // What an import that was ended with the game left behind goes first.
    WIN32_FIND_DATAW found{};
    const HANDLE search = FindFirstFileW(WideText(films + "\\" + kHalfDone + "*").c_str(), &found);
    if (search != INVALID_HANDLE_VALUE) {
      do {
        const std::string name = NarrowText(found.cFileName), number = name.substr(std::min(name.size(), sizeof kHalfDone - 1));
        if (number.empty() || number.size() > 9 || number.find_first_not_of("0123456789") != std::string::npos) continue;
        const uint32_t process = static_cast<uint32_t>(std::stoul(number));
        std::error_code ignored;
        const DWORD own = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN;
        if ((found.dwFileAttributes & own) == own && (process == GetCurrentProcessId() || !Runs(process))) fs::remove_all(PathOf(films + "\\" + name), ignored);
      } while (FindNextFileW(search, &found));
      FindClose(search);
    }
    const std::string path = films + "\\" + kHalfDone + std::to_string(GetCurrentProcessId());
    if (!CreateDirectoryW(WideText(path).c_str(), nullptr)) {
      *error = WindowsMessage(GetLastError());
      return false;
    }
    path_ = path;
    SetFileAttributesW(WideText(path).c_str(), FILE_ATTRIBUTE_HIDDEN);
    return true;
  }
  const std::string& path() const { return path_; }

 private:
  void Remove() {
    // A file is often held for a moment by whatever looks at new ones (a virus scan).
    for (int again = 0; !path_.empty() && again < 20; ++again) {
      std::error_code code;
      fs::remove_all(PathOf(path_), code);
      if (!Taken(path_)) return;
      Sleep(50);
    }
  }
  std::string path_;
};

struct NewScene {
  std::string name, now;            // what it is called in the file, and here
  const ZipFile* film = nullptr;
  const ZipFile* preview = nullptr;
  std::vector<const ZipFile*> movement;
  std::string lut;
  std::vector<std::string> videos;
  std::string text;                 // cached verified film text when within memory budget
};

class Import {
 public:
  Import(const std::vector<std::string>& folders, ShareWork* work) : folders_(folders), work_(work) {}
  ~Import() {
    if (placed_) return;
    // Copies that nobody has seen yet, the last first.
    for (auto path = made_.rbegin(); path != made_.rend(); ++path) {
      std::error_code ignored;
      fs::remove_all(PathOf(*path), ignored);
    }
    if (!made_luts_.empty()) RemoveDirectoryW(WideText(made_luts_).c_str());   // only an empty one goes
  }

  // Metadata and structure check before touching disk.
  bool Look(const std::string& from, std::string* error) {
    if (!zip_.Open(PathOf(from), kMostShareFiles, error)) return false;
    total_bytes_ = 0;
    for (const ZipFile& file : zip_.files()) total_bytes_ += file.size;
    work_->all = total_bytes_;
    return TakeList(error) && TakeNames(error);
  }

  // Single-pass verification and staging into a hidden folder of its own.
  bool Write(const std::string& into, std::string* error) {
    if (folders_.empty() || folders_[0].empty()) {
      *error = "Windows does not let the game write to your Documents folder";
      return false;
    }
    films_ = folders_[0];
    if (project_.empty() && !into.empty()) {
      for (const std::string& folder : folders_) {   // the project can be in the other home folder alone
        if (folder.empty() || !FolderExists(folder + "\\" + into)) continue;
        films_ = folder;
        break;
      }
    }
    std::error_code code;
    const fs::space_info room = fs::space(PathOf(films_), code);
    if (!code && room.available < total_bytes_ + kSpareRoom) {
      *error = "there is not enough free space on the disk";
      return false;
    }
    target_ = !project_.empty() ? films_ + "\\" + FreeProject() : into.empty() ? films_ : films_ + "\\" + into;
    if (project_.empty() && !FolderExists(target_)) {
      *error = "the project " + into + " is not there any more";
      return false;
    }
    if (!half_.Make(films_, error)) return false;
    if (!NameScenes(error)) return false;
    if (!MakeFolder(Scenes()) || !MakeFolder(half_.path() + "\\v")) return NoFolder(error);
    return VerifyAndStage(error);
  }

  // Where they belong, with the films' files held.
  bool Place(std::string* error) {
    if (!videos_.empty()) MakeFolder(Screens());
    for (const auto& [file, video] : videos_) {
      if (video.there) continue;
      if (!Put(half_.path() + "\\v\\" + video.now, Screens() + "\\" + video.now, error)) return false;
    }
    if (!project_.empty()) {
      target_ = films_ + "\\" + FreeProject();
      if (!Put(Scenes(), target_, error)) return false;
    } else {
      for (const NewScene& scene : scenes_) {
        const std::string film = "\\" + scene.now + kFilmExtension, movement = "\\" + scene.now + std::string(kMovement);
        if (!scene.movement.empty() && !Put(Scenes() + movement, target_ + movement, error)) return false;
        // The picture of a film that was there before is not this one's.
        const std::string preview = PreviewPathOf(target_ + film);
        DeleteFileW(WideText(preview).c_str());
        if (scene.preview && MakeFolder(FolderOf(preview)) && !Put(PreviewPathOf(Scenes() + film), preview, error)) return false;
        if (!Put(Scenes() + film, target_ + film, error)) return false;
      }
    }
    placed_ = true;
    return true;
  }

  ScenesDone Done() const {
    ScenesDone done;
    if (!project_.empty()) {
      done.to = FileOf(target_);
      done.said = done.to + " is imported, with " + Counted(scenes_.size(), "scene", "scenes") + ".";
    } else {
      done.said = (scenes_.size() == 1 ? scenes_.front().now + " is" : Counted(scenes_.size(), "scene", "scenes") + " are") + " imported.";
      for (const NewScene& scene : scenes_) done.chosen.push_back(target_ + "\\" + scene.now + kFilmExtension);
    }
    done.said += missing_.Said("Not in the file");
    if (newer_) done.said += " A newer GTA6 Director made it, and some of it may be missing here.";
    return done;
  }

 private:
  struct NewVideo {
    std::string now;      // its name in the Screens folder here
    bool there = false;   // the same one is there already
  };

  std::string Scenes() const { return half_.path() + "\\s"; }
  std::string Screens() const { return FolderOf(films_) + "\\" + kScreensFolder; }

  bool Next(void* to, size_t count) {
    if (work_->Stopped() || !zip_.Read(to, count)) return false;
    work_->done += count;
    return true;
  }
  // The whole of one of its files. It is never larger than the file it is in.
  bool All(const ZipFile& file, std::string* bytes, std::string* error) {
    bytes->assign(static_cast<size_t>(file.size), '\0');
    bool ok = zip_.Begin(file);
    for (size_t at = 0; ok && at < bytes->size();) {
      const size_t count = std::min(kAtOnce, bytes->size() - at);
      ok = Next(bytes->data() + at, count);
      at += count;
    }
    if (ok && zip_.End()) return true;
    *error = kNotWhole;
    return false;
  }

  // What it says of itself: first of all whether this director knows the format.
  bool TakeList(std::string* error) {
    const ZipFile* list = nullptr;
    for (const ZipFile& file : zip_.files()) {
      if (file.name == kList && !file.packed && file.size <= kMostList) list = &file;
    }
    std::string text;
    json::Value read;
    if (!list) {
      *error = "it is not a file of scenes";
      return false;
    }
    if (!All(*list, &text, error)) return false;
    const json::Value* format = json::Parse(text, &read, nullptr) ? read.Find("format") : nullptr;
    const json::Value* version = read.Find("version");
    if (!format || format->as_string() != kFormat || !version || version->as_int() < 1) {
      *error = "it is not a file of scenes";
      return false;
    }
    if (version->as_number() > kShareFormat) {
      *error = "a newer GTA6 Director made it. Update yours to import it";
      return false;
    }
    if (const json::Value* project = read.Find("project")) {
      if (!ProjectName(project->as_string(), &project_, error) || !PlainName(project_)) {
        *error = "its project has a name no folder can have";
        return false;
      }
    }
    const json::Value* scenes = read.Find("scenes");
    for (const json::Value& name : scenes ? scenes->items() : std::vector<json::Value>()) listed_.insert(WideText(name.as_string()));
    return true;
  }

  // Every file in it is one that belongs there, under a name that can lead nowhere else, and no larger than such a file is.
  bool TakeNames(std::string* error) {
    Names names;
    Named<size_t> scenes;
    std::vector<std::pair<std::string, const ZipFile*>> movement, previews;
    const auto fits = [&](const ZipFile& file, uint64_t most) {
      if (file.size <= most) return true;
      *error = "a file in it is larger than it may be";
      return false;
    };
    for (const ZipFile& file : zip_.files()) {
      if (file.packed || !names.insert(WideText(file.name)).second) {
        *error = file.packed ? kNotWhole : "it has two files of one name";
        return false;
      }
      if (file.name == kList) continue;
      std::string rest = file.name, folder;
      const bool video = rest.compare(0, kVideos.size(), kVideos) == 0, scene = rest.compare(0, kScenes.size(), kScenes) == 0;
      if (video || scene) rest.erase(0, video ? kVideos.size() : kScenes.size());
      if (const size_t slash = rest.find('/'); scene && slash != std::string::npos) {
        folder = rest.substr(0, slash);
        rest.erase(0, slash + 1);
      }
      const auto stem = [&](std::string_view end) { return rest.substr(0, rest.size() - end.size()); };
      if (!PlainName(rest.substr(0, rest.rfind('.'))) || (!folder.empty() && !PlainName(folder) && !EndsWith(folder, kMovement))) {
        *error = "it has a file in it with a name that is not allowed";
        return false;
      }
      if (video && EndsWith(rest, kVideoEnd) && OwnVideo("file:" + rest) == rest) {
        if (!fits(file, kMostScreenVideoBytes)) return false;
        video_files_[WideText(rest)] = {rest, &file};
      } else if (scene && folder.empty() && EndsWith(rest, kFilmEnd) && PlainName(stem(kFilmEnd))) {
        if (!fits(file, kMostFilmBytes)) return false;
        scenes[WideText(stem(kFilmEnd))] = scenes_.size();
        scenes_.push_back({stem(kFilmEnd), stem(kFilmEnd), &file, nullptr, {}, {}, {}, {}});
      } else if (scene && folder == kLuts && EndsWith(rest, kLutEnd) && IsLutName(rest)) {
        if (!fits(file, kMostLutBytes)) return false;
        luts_[WideText(rest)] = {rest, &file};
      } else if (scene && folder == kPreviews && EndsWith(rest, kPreviewEnd)) {
        if (!fits(file, kMostPreview)) return false;
        previews.emplace_back(stem(kPreviewEnd), &file);
      } else if (scene && EndsWith(folder, kMovement) && EndsWith(rest, kMoveEnd) && IsBodyId(stem(kMoveEnd))) {
        if (!fits(file, kBodyMostFile * 2 + 64)) return false;
        movement.emplace_back(folder.substr(0, folder.size() - kMovement.size()), &file);
      } else {
        *error = "it has a file in it that does not belong there";
        return false;
      }
    }
    // Every movement and every picture is a scene's, and the scenes are those it says it has.
    const auto of = [&](const std::string& name) {
      const auto at = scenes.find(WideText(name));
      return at == scenes.end() ? nullptr : &scenes_[at->second];
    };
    bool whole = !scenes_.empty() && scenes_.size() <= kMostShareScenes && listed_.size() == scenes_.size();
    for (const NewScene& scene : scenes_) whole = whole && listed_.count(WideText(scene.name));
    for (const auto& [name, file] : movement) {
      NewScene* const scene = of(name);
      if (scene) scene->movement.push_back(file);
      whole = whole && scene;
    }
    for (const auto& [name, file] : previews) {
      NewScene* const scene = of(name);
      if (scene) scene->preview = file;
      whole = whole && scene;
    }
    if (!whole) *error = scenes_.empty() ? "there are no scenes in it" : kNotWhole;
    return whole;
  }

  // Streams one .g6move from the zip in a single buffered pass, verifying CheckBodyFile + ZIP CRC
  // while simultaneously writing to the hidden staging path.
  bool StageBodyFile(const ZipFile& file, const std::string& dest_path, const std::string& expected_name,
                     const std::string& scene_name, std::string* id_out, std::string* error) {
    std::vector<char> io_buf(static_cast<size_t>(std::clamp<uint64_t>(file.size, 4096, kAtOnce)));
    std::ofstream out;
    out.rdbuf()->pubsetbuf(io_buf.data(), static_cast<std::streamsize>(io_buf.size()));
    out.open(PathOf(dest_path), std::ios::binary | std::ios::trunc);
    if (!out) {
      *error = "Windows did not write all of it";
      return false;
    }
    bool write_ok = true;
    std::string why;
    const bool ok =
        zip_.Begin(file) &&
        CheckBodyFile(
            file.size,
            [&](void* to, size_t count) {
              if (!Next(to, count)) return false;
              out.write(static_cast<const char*>(to), static_cast<std::streamsize>(count));
              write_ok = out.good();
              return write_ok;
            },
            id_out, &why) &&
        zip_.End();
    out.close();
    if (work_->Stopped()) return false;
    if (!write_ok || !out.good()) {
      *error = "Windows did not write all of it";
      return false;
    }
    if (!ok || *id_out + kBodyExtension != expected_name) {
      *error = "the recorded movement of " + scene_name + " cannot be used (" + (why.empty() ? kNotWhole : why) + ")";
      return false;
    }
    FlushPath(dest_path);
    return true;
  }

  // Verifies every entry and stages movement, previews, and videos in a single pass.
  bool VerifyAndStage(std::string* error) {
    std::string bytes, why;
    size_t film_cache_left = kCacheBudget;
    for (NewScene& scene : scenes_) {
      if (work_->Stopped()) return false;
      if (!All(*scene.film, &bytes, error)) return false;
      Film film;
      bool newer = false;
      if (!FilmFromText(bytes, &film, &why, nullptr, &newer)) {
        *error = "its scene " + scene.name + " cannot be read (" + why + ")";
        return false;
      }
      newer_ = newer_ || newer;
      scene.lut = film.look.lut;
      if (!scene.lut.empty() && !luts_.count(WideText(scene.lut))) missing_.luts.insert(scene.lut);
      if (bytes.find("\"screen_movie\"") != std::string::npos) {
        std::string ignored;
        WithScreenVideos(bytes, [&](const std::string& written) {
          if (const std::string video = OwnVideo(written); !video.empty()) scene.videos.push_back(video);
          return written;
        }, &ignored);
      }
      for (const std::string& video : scene.videos) {
        if (!video_files_.count(WideText(video))) missing_.videos.insert(video);
      }
      const std::string staged_film = Scenes() + "\\" + scene.now + kFilmExtension;
      std::set<std::string> have;
      if (!scene.movement.empty()) {
        const std::string movement = MovementBeside(PathOf(staged_film)).u8string();
        if (!MakeFolder(movement)) return NoFolder(error);
        for (const ZipFile* file : scene.movement) {
          std::string id;
          const std::string name = FileOf(file->name);
          if (!StageBodyFile(*file, movement + "\\" + name, name, scene.name, &id, error)) return false;
          have.insert(std::move(id));
        }
      }
      for (const std::string& id : MovementFilesOf(film)) {
        if (!have.count(id)) missing_.movement.insert(id);
      }
      if (scene.preview) {
        std::string pbytes;
        ScenePreview preview;
        if (!All(*scene.preview, &pbytes, error) || !ReadPreview(pbytes, &preview, error)) return false;
        const std::string preview_path = PreviewPathOf(staged_film);
        if (!MakeFolder(FolderOf(preview_path))) return NoFolder(error);
        if (!WriteBytesToFile(preview_path, pbytes, error)) return false;
      }
      if (bytes.size() <= film_cache_left) {
        film_cache_left -= bytes.size();
        scene.text = std::move(bytes);
      } else {
        work_->all += scene.film->size;
      }
    }
    Named<std::string> lut_texts;
    for (const auto& [key, lut] : luts_) {
      if (work_->Stopped()) return false;
      CubeLut read;
      std::string text;
      if (!All(*lut.second, &text, error)) return false;
      if (!ReadCubeLut(text, &read, &why)) {
        *error = "its LUT " + lut.first + " cannot be used (" + why + ")";
        return false;
      }
      lut_texts[key] = std::move(text);
    }
    Names video_names;
    for (const auto& [key, video] : video_files_) {
      if (work_->Stopped()) return false;
      ScreenVideoFile read;
      std::string vbytes;
      if (!All(*video.second, &vbytes, error)) return false;
      if (!WholeScreenVideo(reinterpret_cast<const uint8_t*>(vbytes.data()), vbytes.size(), &read, &why)) {
        *error = "its video " + video.first + " is damaged";
        return false;
      }
      const std::string stem = video.first.substr(0, video.first.size() - kVideoEnd.size());
      NewVideo one;
      for (int number = 1; one.now.empty(); ++number) {
        const std::string name = Numbered(stem, number, kVideoEnd), path = Screens() + "\\" + name;
        if (OwnVideo("file:" + name) != name || WideText(path).size() >= MAX_PATH) {
          *error = "its video " + video.first + " has too long a name";
          return false;
        }
        const bool taken = Taken(path);
        // In each home folder: the game is given the first one's, whichever of them the scene is in.
        const bool another = std::any_of(folders_.begin(), folders_.end(), [&](const std::string& films) {
          const std::string there = FolderOf(films) + "\\" + kScreensFolder + "\\" + name;
          return !films.empty() && Taken(there) && !SameBytesAsFile(vbytes, there, work_);
        });
        if (another || video_names.count(WideText(name))) continue;
        video_names.insert(WideText(name));
        one = {name, taken};
      }
      if (work_->Stopped()) return false;
      if (!one.there && !WriteBytesToFile(half_.path() + "\\v\\" + one.now, vbytes, error)) return false;
      videos_[key] = std::move(one);
    }
    // Everything in the archive is verified; now persist LUTs and finalized film JSONs.
    const std::string luts_dir = (project_.empty() ? target_ : Scenes()) + "\\" + std::string(kLuts);
    Named<std::string> lut_names;
    if (!luts_.empty() && project_.empty() && !Taken(luts_dir)) made_luts_ = luts_dir;
    for (const auto& [key, lut] : luts_) {
      if (work_->Stopped()) return false;
      std::string name;
      bool made = false;
      if (!KeepLut(lut_texts[key], luts_dir, lut.first, &name, &made, error)) return false;
      if (made && project_.empty()) made_.push_back(luts_dir + "\\" + name);
      lut_names[key] = std::move(name);
    }
    for (NewScene& scene : scenes_) {
      if (work_->Stopped()) return false;
      const std::string film = Scenes() + "\\" + scene.now + kFilmExtension;
      std::string text, named;
      if (!scene.text.empty()) {
        text = std::move(scene.text);
      } else if (!All(*scene.film, &text, error)) {
        return false;
      }
      const bool video_renamed = std::any_of(scene.videos.begin(), scene.videos.end(), [this](const std::string& v) {
        const auto found = videos_.find(WideText(v));
        return found != videos_.end() && !SameName(v, found->second.now);
      });
      if (video_renamed && WithScreenVideos(text, [this](const std::string& written) {
            const auto video = videos_.find(WideText(OwnVideo(written)));
            return video == videos_.end() || SameName(OwnVideo(written), video->second.now) ? written : "file:" + video->second.now;
          }, &named)) {
        text = std::move(named);
      }
      const auto lut = lut_names.find(WideText(scene.lut));
      const std::string new_lut = lut == lut_names.end() || lut->second == scene.lut ? std::string() : lut->second;
      const std::string new_title = scene.now == scene.name ? std::string() : scene.now;
      if ((!new_title.empty() || !new_lut.empty()) && WithFilmNames(text, new_title, new_lut, &named)) text = std::move(named);
      if (!WriteText(film, text, error, false)) return false;
    }
    return true;
  }

  std::string FreeProject() const {
    for (int number = 1;; ++number) {
      const std::string name = Numbered(project_, number);
      if (std::none_of(folders_.begin(), folders_.end(), [&](const std::string& films) { return !films.empty() && Taken(films + "\\" + name); })) return name;
    }
  }

  // Each scene's name here: free, and short enough for Windows with all that lies beside the film.
  bool NameScenes(std::string* error) {
    const size_t folder = std::max(WideText(target_).size(), WideText(Scenes()).size());
    Names names;
    for (NewScene& scene : scenes_) {
      // The longest path of it: a movement file while it is written, or the preview while it is.
      const size_t beside = scene.movement.empty() ? sizeof("\\Previews\\.preview.saving") : sizeof("\\ movement\\0123456789abcdef.g6move.saving");
      std::string stem = scene.name;
      bool found = false;
      for (int number = 1; !found; ++number) {
        std::string name = Numbered(stem, number);
        while (folder + WideText(name).size() + beside >= MAX_PATH || SafeFileName(name) != name) {   // or longer than a name may be, with its number
          if (stem.empty()) break;
          do stem.pop_back();
          while (!stem.empty() && NarrowText(WideText(stem)) != stem);   // not in the middle of a letter
          while (!stem.empty() && (stem.back() == ' ' || stem.back() == '.')) stem.pop_back();
          name = Numbered(stem, number);
        }
        if (stem.empty() || !PlainName(name)) {
          *error = "the folder it would go to has too long a name for Windows";
          return false;
        }
        const bool taken = project_.empty() && (Taken(target_ + "\\" + name + kFilmExtension) || Taken(target_ + "\\" + name + std::string(kMovement)));
        found = !taken && names.insert(WideText(name)).second;
        if (found) scene.now = name;
      }
    }
    return true;
  }

  bool NoFolder(std::string* error) const {
    *error = "Windows does not let the game make a folder there";
    return false;
  }

  // To a name that is free. New files are often held for a moment by whatever looks at them (a virus scan, a sync client).
  bool Put(const std::string& from, const std::string& to, std::string* error) {
    for (int again = 0;; ++again) {
      if (MoveFileExW(WideText(from).c_str(), WideText(to).c_str(), MOVEFILE_WRITE_THROUGH)) break;
      const DWORD code = GetLastError();
      if (Taken(to) || again == 20 || (code != ERROR_SHARING_VIOLATION && code != ERROR_ACCESS_DENIED && code != ERROR_LOCK_VIOLATION)) {
        *error = Taken(to) ? "there is one of that name already" : WindowsMessage(code);
        return false;
      }
      Sleep(60);
    }
    made_.push_back(to);
    return true;
  }

  const std::vector<std::string>& folders_;
  ShareWork* const work_;
  ZipReader zip_;
  uint64_t total_bytes_ = 0;
  std::string project_;                     // what the file calls it; empty: single scenes
  Names listed_;
  std::vector<NewScene> scenes_;
  Named<std::pair<std::string, const ZipFile*>> luts_, video_files_;
  Named<NewVideo> videos_;                  // by their names in the file
  Missing missing_;
  bool newer_ = false;
  std::string films_, target_;              // the Films folder, and where the scenes go
  std::vector<std::string> made_;           // what is in place already, to be taken back
  std::string made_luts_;
  bool placed_ = false;
  HalfDone half_;
};

}  // namespace

int ShareWork::Percent() const {
  const uint64_t whole = all, so_far = done;
  return whole == 0 ? 0 : static_cast<int>(std::min<uint64_t>(99, so_far * 100 / whole));
}

ScenesDone ExportScenes(FilmFiles* files, const std::vector<std::string>& folders, const std::vector<std::string>& films,
                        const std::string& project, const std::string& version, const std::string& to, ShareWork* work) {
  files->Do([](std::vector<FilmChange>*) {});   // what a film saved a moment ago is to have beside it is there after this
  const std::string what = !project.empty() ? project : films.size() == 1 ? PlaceOf(films.front(), {}).name : Counted(films.size(), "scene", "scenes");
  Export out(folders, work);
  const std::string beside = to + ".saving";
  std::string error;
  bool ok = false;
  AtEnd no_half([&] {
    if (!ok) DeleteFileW(WideText(beside).c_str());
  });
  ok = out.Look(films, &error) && out.Write(beside, project, version, &error);
  // A new file is often held for a moment by whatever looks at it (a virus scan, a sync client).
  for (int again = 0; ok && !MoveFileExW(WideText(beside).c_str(), WideText(to).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH); ++again) {
    const DWORD code = GetLastError();
    ok = again < 20 && (code == ERROR_SHARING_VIOLATION || code == ERROR_ACCESS_DENIED || code == ERROR_LOCK_VIOLATION);
    if (ok) Sleep(60);
    else error = WindowsMessage(code);
  }
  if (ok) {
    const std::string said = !project.empty()     ? project + " is exported, with " + Counted(out.scenes(), "scene", "scenes") + "."
                             : out.scenes() == 1 ? out.first() + " is exported."
                                                 : Counted(out.scenes(), "scene", "scenes") + " are exported.";
    return Said(said + out.Rest(), true);
  }
  if (work->Stopped()) return Said("The export was stopped.", true);
  return Said(what + (project.empty() && films.size() > 1 ? " were" : " was") + " not exported: " + error + ".", false);
}

ScenesDone ImportScenes(FilmFiles* files, const std::vector<std::string>& folders, const std::string& from, const std::string& into,
                        ShareWork* work) {
  Import in(folders, work);
  std::string error;
  bool ok = in.Look(from, &error) && in.Write(into, &error) && !work->Stopped();
  if (ok) files->Do([&](std::vector<FilmChange>*) { ok = in.Place(&error); });
  if (ok) return in.Done();
  if (work->Stopped()) return Said("The import was stopped. Nothing was added.", true);
  return Said(FileOf(from) + " was not imported: " + error + ".", false);
}

}  // namespace gta6d
