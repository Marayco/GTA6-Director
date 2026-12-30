#include "core/body_store.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <exception>
#include <fstream>
#include <new>
#include <set>
#include <string_view>
#include <system_error>

#include "core/text_file.h"

namespace gta6d {
namespace {

namespace fs = std::filesystem;

constexpr char kMovement[] = " movement";
constexpr char kSaved[] = ".saved";       // a film was saved with the file of this name
constexpr char kSaving[] = ".saving";     // half of a file, while it is written
constexpr uintmax_t kMostText = 256u * 1024 * 1024;   // of a film searched for names
constexpr size_t kMostTexts = 4000;

// Empty for a name that no text can hold: Windows takes any characters.
std::string Text(const fs::path& path) {
  try {
    return path.u8string();
  } catch (const std::system_error&) {
    return {};
  }
}

bool There(const fs::path& path) {
  std::error_code code;
  return !path.empty() && fs::is_regular_file(path, code);
}

// The movement files in a folder, by their names.
std::vector<std::string> IdsIn(const fs::path& folder) {
  std::vector<std::string> ids;
  std::error_code code;
  for (fs::directory_iterator it(folder, code), end; !code && it != end; it.increment(code)) {
    const std::string id = Text(it->path().stem());
    if (Text(it->path().extension()) == kBodyExtension && IsBodyId(id)) ids.push_back(id);
  }
  return ids;
}

bool EndsWith(const std::string& text, const std::string& end) {
  return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

// Takes out of `ids` those a text names, streaming in overlapping 64 KB chunks so large films never allocate whole-file buffers.
bool Drop(const fs::path& path, std::set<std::string>* ids) {
  std::error_code code;
  const uintmax_t size = fs::file_size(path, code);
  if (code || size > kMostText) return false;
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  if (size == 0 || ids->empty()) return true;
  constexpr size_t kChunk = 64 * 1024;
  constexpr size_t kOverlap = 15;   // body IDs are 16 ASCII hex digits
  std::vector<char> buf(kOverlap + kChunk);
  size_t carry = 0;
  while (in && !ids->empty()) {
    in.read(buf.data() + carry, static_cast<std::streamsize>(kChunk));
    const std::streamsize got_signed = in.gcount();
    if (got_signed < 0 || in.bad() || (!in && !in.eof())) return false;
    const size_t got = static_cast<size_t>(got_signed);
    if (got == 0) break;
    const size_t total = carry + got;
    const std::string_view window(buf.data(), total);
    for (auto id = ids->begin(); id != ids->end();) {
      id = window.find(*id) != std::string_view::npos ? ids->erase(id) : std::next(id);
    }
    carry = std::min(kOverlap, total);
    if (carry > 0) std::memmove(buf.data(), buf.data() + (total - carry), carry);
  }
  return true;
}

// Whether what a crash left while a file was written may go.
bool OldHalf(const fs::path& path) {
  std::error_code code;
  const auto written = fs::last_write_time(path, code);
  return !code && Text(path.extension()) == kSaving && Text(path.stem().extension()) == kBodyExtension &&
         written < fs::file_time_type::clock::now() - std::chrono::hours(24);
}

}  // namespace

fs::path MovementBeside(const fs::path& film) {
  fs::path name = film.stem();
  name += kMovement;
  return film.parent_path() / name;
}

bool ShareFile(const fs::path& from, const fs::path& to, std::string* error) {
  std::error_code code;
  if (There(to)) {
    if (fs::file_size(to, code) == fs::file_size(from, code)) return true;
    fs::remove(to, code);
  }
  fs::create_directories(to.parent_path(), code);
  code.clear();
  fs::create_hard_link(from, to, code);
  if (!code) return true;
  fs::path beside = to;
  beside += kSaving;
  code.clear();
  fs::copy_file(from, beside, fs::copy_options::overwrite_existing, code);
  const bool flushed = !code && FlushFile(beside.native());
  if (flushed) fs::rename(beside, to, code);
  if (flushed && !code) return true;
  if (error) *error = "Windows did not copy it";
  std::error_code ignored;
  fs::remove(beside, ignored);
  return false;
}

void BodyStore::SetWorkFolder(std::function<fs::path()> folder, std::function<fs::path()> other) {
  std::lock_guard<std::mutex> lock(mutex_);
  work_from_ = std::move(folder);
  other_from_ = std::move(other);
  work_known_ = false;
}

void BodyStore::SetRoom(std::function<uint64_t()> room) {
  std::lock_guard<std::mutex> lock(mutex_);
  room_ = std::move(room);
}

void BodyStore::SetChunkCacheLimit(size_t bytes) {
  std::lock_guard<std::mutex> lock(mutex_);
  chunk_cache_bytes_ = std::max<size_t>(bytes, 1);
}

fs::path BodyStore::Work() {
  std::function<fs::path()> from;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (work_known_) return work_;
    from = work_from_;
  }
  const fs::path folder = from ? from() : fs::path();
  std::lock_guard<std::mutex> lock(mutex_);
  // Asked again as long as there is none: Windows may let the game into the folder later.
  work_ = folder;
  work_known_ = !folder.empty();
  return work_;
}

void BodyStore::MarkSaved(const std::string& id) {
  const fs::path work = Work();
  std::error_code code;
  if (work.empty() || !fs::is_directory(work, code)) return;
  if (const fs::path mark = work / (id + kSaved); !There(mark)) std::ofstream(mark, std::ios::binary);
}

void BodyStore::Do(std::function<void()> job) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (closing_) return;
  jobs_.push_back(std::move(job));
  if (!thread_.joinable()) thread_ = std::thread([this] { Run(); });
  wake_.notify_one();
}

void BodyStore::Run() {
  std::unique_lock<std::mutex> lock(mutex_);
  for (;;) {
    wake_.wait(lock, [this] { return closing_ || !jobs_.empty(); });
    if (jobs_.empty()) return;
    const std::function<void()> job = std::move(jobs_.front());
    jobs_.pop_front();
    running_ = true;
    lock.unlock();
    try {
      job();
    } catch (const std::exception& error) {
      Say(std::string("movement: ") + error.what());
    }
    lock.lock();
    running_ = false;
    done_.notify_all();
  }
}

bool BodyStore::Busy() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return running_ || !jobs_.empty();
}

void BodyStore::WaitUntilDone() {
  std::unique_lock<std::mutex> lock(mutex_);
  done_.wait(lock, [this] { return !running_ && jobs_.empty(); });
}

void BodyStore::Close() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    closing_ = true;
    wake_.notify_all();
  }
  if (thread_.joinable()) thread_.join();
}

std::string BodyStore::Keep(std::shared_ptr<const BodyFile> file) {
  auto encoded = std::make_shared<EncodedBodyFile>();
  std::string enc_err;
  std::string id;
  if (EncodeBodyFile(*file, encoded.get(), &enc_err)) {
    id = encoded->id;
  } else {
    encoded.reset();
    id = BodyIdOf(*file);
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    One& one = files_[id];
    one.state = State::There;
    one.file = file;
    one.wanted = true;
    one.why.clear();
  }
  Do([this, id, file, encoded = std::move(encoded)] { Write(id, file, encoded); });
  return id;
}

void BodyStore::Write(const std::string& id, std::shared_ptr<const BodyFile> file,
                      std::shared_ptr<const EncodedBodyFile> encoded) {
  const fs::path folder = Work();
  std::string error = "Windows does not let the game write there", written;
  bool done = false;
  if (!folder.empty()) {
    if (encoded && encoded->id == id) done = WriteEncodedBodyFile(folder, *encoded, &error);
    else done = WriteBodyFile(folder, *file, id, &written, &error);
  }
  if (done) {
    std::error_code code;
    Say("movement: " + id + " is written, " + std::to_string(fs::file_size(BodyPathIn(folder, id), code) / 1024) + " KB");
  } else {
    Say("movement: " + id + " was not written: " + error);
  }
  std::lock_guard<std::mutex> lock(mutex_);
  One& one = files_[id];
  if (done) one.path = BodyPathIn(folder, id);
  else one.why = "it could not be written: " + error;
}

void BodyStore::Load(const std::string& id, const fs::path& film) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    One& one = files_[id];
    if (one.file) return;
    if (!one.wanted) {
      one.state = State::Unknown;
      return;
    }
  }
  const fs::path work = Work();
  std::function<fs::path()> other_from;
  std::function<uint64_t()> room;
  size_t cache_limit = kDefaultChunkCacheBytes;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    other_from = other_from_;
    room = room_;
    cache_limit = chunk_cache_bytes_;
  }
  const fs::path other = other_from ? other_from() : fs::path();
  std::vector<fs::path> places;
  if (!film.empty()) places.push_back(BodyPathIn(MovementBeside(film), id));
  if (!work.empty()) places.push_back(BodyPathIn(work, id));
  if (!other.empty()) places.push_back(BodyPathIn(other, id));
  if (!film.empty()) {
    // A film that was given another name still lies beside its movement.
    std::error_code code;
    for (fs::directory_iterator it(film.parent_path(), code), end; !code && it != end; it.increment(code)) {
      std::error_code no_folder;
      if (it->is_directory(no_folder) && EndsWith(Text(it->path().filename()), kMovement)) places.push_back(BodyPathIn(it->path(), id));
    }
  }
  const auto file = std::make_shared<BodyFile>();
  std::string error = "its file is not beside the film, nor in the movement folder";
  fs::path from;
  for (const fs::path& path : places) {
    if (!There(path)) continue;
    std::string why = "there is not enough memory for it";
    std::error_code code;
    const uintmax_t file_bytes = fs::file_size(path, code);
    uint64_t needed_bytes = file_bytes;
    if (!code) {
      // Demand-paged v3 .g6move files only keep root summaries + bounded LRU chunk cache in RAM.
      std::ifstream peek(path, std::ios::binary);
      char magic[8] = {};
      uint32_t ver = 0;
      if (peek.read(magic, sizeof magic) && std::memcmp(magic, "G6DMOVE\n", 8) == 0 &&
          peek.read(reinterpret_cast<char*>(&ver), sizeof ver) && ver == 3) {
        needed_bytes = std::min<uint64_t>(file_bytes, static_cast<uint64_t>(cache_limit) + (16ull << 20));
      }
    }
    try {
      if ((code || !room || needed_bytes <= room()) && ReadBodyFile(path, file.get(), cache_limit, &why)) {
        from = path;
        break;
      }
    } catch (const std::bad_alloc&) {
      file->tracks = {};
      file->pager.reset();
    }
    error = "its file did not open: " + why;
    Say("movement: " + Text(path) + ": " + why);
  }
  if (!from.empty() && !work.empty()) {
    const fs::path in_work = BodyPathIn(work, id);
    if (ShareFile(from, in_work, nullptr)) AddBodyFileFallbackPath(*file, in_work);
  }
  if (!from.empty() && !film.empty()) MarkSaved(id);
  std::lock_guard<std::mutex> lock(mutex_);
  One& one = files_[id];
  if (one.file) return;
  one.state = from.empty() ? State::Missing : State::There;
  one.why = from.empty() ? error : std::string();
  if (from.empty()) return;
  one.path = from;
  one.file = file;
  ++came_;
}

void BodyStore::Want(const std::vector<std::string>& ids, const std::string& film) {
  std::vector<std::string> load;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& [id, one] : files_) {
      one.wanted = std::find(ids.begin(), ids.end(), id) != ids.end();
      if (one.wanted || !one.file || one.path.empty()) continue;
      one.file.reset();
      one.state = State::Unknown;
    }
    for (const std::string& id : ids) {
      if (!IsBodyId(id)) continue;
      One& one = files_[id];
      one.wanted = true;
      if (one.file || one.state == State::Loading) continue;
      one.state = State::Loading;
      load.push_back(id);
    }
  }
  for (const std::string& id : load) {
    Do([this, id, film] {
      try {
        Load(id, film.empty() ? fs::path() : fs::u8path(film));
      } catch (const std::exception& error) {
        // Nobody waits for it for ever.
        std::lock_guard<std::mutex> lock(mutex_);
        files_[id].state = State::Missing;
        files_[id].why = std::string("its file did not open: ") + error.what();
      }
    });
  }
}

std::shared_ptr<const BodyFile> BodyStore::Get(const std::string& id) const {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto found = files_.find(id);
  return found == files_.end() ? nullptr : found->second.file;
}

BodyStore::State BodyStore::StateOf(const std::string& id, std::string* why) const {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto found = files_.find(id);
  if (found == files_.end()) return State::Unknown;
  if (why) *why = found->second.why;
  return found->second.state;
}

bool BodyStore::SaveBeside(const std::string& film, const std::vector<std::string>& ids, std::string* error) {
  if (!ids.empty()) WaitUntilDone();   // a recording that was just made is on its way to the disk
  return PutBeside(film, ids, error);
}

void BodyStore::SaveBesideLater(const std::string& film, const std::vector<std::string>& ids, std::function<void(const std::string&)> failed) {
  Do([this, film, ids, failed = std::move(failed)] {
    std::string error;
    if (PutBeside(film, ids, &error)) return;
    Say("movement: " + error);
    if (failed) failed(error);
  });
}

bool BodyStore::PutBeside(const std::string& film, const std::vector<std::string>& ids, std::string* error) {
  const fs::path beside = MovementBeside(fs::u8path(film));
  std::error_code code;
  const bool had = fs::is_directory(beside, code);
  if (ids.empty() && !had) return true;
  const fs::path work = Work();
  int failed = 0;
  std::string why;
  for (const std::string& id : ids) {
    const fs::path to = BodyPathIn(beside, id);
    std::shared_ptr<const BodyFile> file;
    fs::path known;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      const auto found = files_.find(id);
      if (found != files_.end()) {
        file = found->second.file;
        known = found->second.path;
      }
    }
    const fs::path in_work = work.empty() ? fs::path() : BodyPathIn(work, id);
    MarkSaved(id);
    // The one that was read or written is whole. What only has its name may be half of it.
    std::string own;
    if (There(known) && (known == to || ShareFile(known, to, &own))) {
      if (file) AddBodyFileFallbackPath(*file, to);
      continue;
    }
    if (There(to)) {
      if (file) AddBodyFileFallbackPath(*file, to);
      continue;
    }
    if (There(in_work) && ShareFile(in_work, to, &own)) {
      if (file) AddBodyFileFallbackPath(*file, to);
      continue;
    }
    std::string written;
    if (file && WriteBodyFile(beside, *file, id, &written, &own)) {
      AddBodyFileFallbackPath(*file, to);
      std::lock_guard<std::mutex> lock(mutex_);
      files_[id].path = to;
      continue;
    }
    ++failed;
    why = own.empty() ? "the file with its movement is missing" : own;
  }
  for (const std::string& id : IdsIn(beside)) {
    if (std::find(ids.begin(), ids.end(), id) != ids.end()) continue;
    const fs::path here = BodyPathIn(beside, id);
    const fs::path there = work.empty() ? fs::path() : BodyPathIn(work, id);
    if (there.empty() || !ShareFile(here, there, nullptr)) continue;
    // It may be used again: a film goes back a step, another one was saved over, or an older copy of this one has it.
    MarkSaved(id);
    fs::last_write_time(there, fs::file_time_type::clock::now(), code);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      const auto known = files_.find(id);
      if (known != files_.end()) {
        if (known->second.file) AddBodyFileFallbackPath(*known->second.file, there);
        if (known->second.path == here) known->second.path = there;
      }
    }
    fs::remove(here, code);
  }
  if (fs::is_empty(beside, code) && !code) fs::remove(beside, code);
  if (failed == 0) return true;
  *error = "the real movement of " + std::to_string(failed) + (failed == 1 ? " recording" : " recordings") + " could not be put beside it: " + why;
  return false;
}

void BodyStore::Tidy(const std::vector<fs::path>& homes, int days) {
  Do([this, homes, days] {
    const fs::path work = Work();
    if (work.empty()) return;
    std::error_code code;
    std::vector<fs::path> halves;
    for (fs::directory_iterator it(work, code), end; !code && it != end; it.increment(code)) {
      if (OldHalf(it->path())) halves.push_back(it->path());
    }
    for (const fs::path& half : halves) fs::remove(half, code);
    const auto before = fs::file_time_type::clock::now() - std::chrono::hours(24) * days;
    std::set<std::string> old;
    for (const std::string& id : IdsIn(work)) {
      const auto written = fs::last_write_time(BodyPathIn(work, id), code);
      if (!code && written < before && !There(work / (id + kSaved))) old.insert(id);
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      for (const auto& [id, one] : files_) {
        if (one.wanted) old.erase(id);
      }
    }
    if (old.empty()) return;
    size_t texts = 0;
    for (const fs::path& home : homes) {
      if (!fs::exists(home, code) && !code) continue;
      for (fs::recursive_directory_iterator it(home, fs::directory_options::skip_permission_denied, code), end; !code && it != end; it.increment(code)) {
        if (it.depth() > 3) it.disable_recursion_pending();
        std::error_code no_file;
        if (!it->is_regular_file(no_file)) continue;
        const std::string kind = Text(it->path().extension());
        if (kind == kBodyExtension || kind == kSaved || kind == kSaving || kind == ".mp4" || kind == ".mov" || kind == ".png" || kind == ".exr") continue;
        // A film that cannot be read, or too many of them: any may be named there, and nothing is removed.
        if (++texts > kMostTexts || (!Drop(it->path(), &old) && (kind == ".gta6film" || kind == ".json"))) return;
        if (old.empty()) return;
      }
      if (code) return;
    }
    for (const std::string& id : old) {
      if (fs::remove(BodyPathIn(work, id), code)) Say("movement: " + id + " is removed: no film has used it for " + std::to_string(days) + " days");
    }
  });
}

}  // namespace gta6d
