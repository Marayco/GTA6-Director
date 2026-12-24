#include "core/scene_previews.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "core/guarded_work.h"

namespace gta6d {
namespace {

uint64_t Milliseconds() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

// The file's time, 0 when it is not there.
int64_t WrittenAt(const std::filesystem::path& path) {
  std::error_code code;
  const auto at = std::filesystem::last_write_time(path, code);
  return code ? 0 : static_cast<int64_t>(at.time_since_epoch().count());
}

bool Load(const std::filesystem::path& path, ScenePreview* preview) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return false;
  const std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  std::string error;
  return ReadPreview(bytes, preview, &error);
}

}  // namespace

ScenePreviews::Known* ScenePreviews::Get(const std::string& film) {
  for (auto at = known_.begin(); at != known_.end(); ++at) {
    if (at->film != film) continue;
    known_.splice(known_.begin(), known_, at);
    return &known_.front();
  }
  known_.emplace_front();
  known_.front().film = film;
  while (known_.size() > kKept) known_.pop_back();
  return &known_.front();
}

ScenePreviews::State ScenePreviews::Find(const std::string& film, std::shared_ptr<const ScenePreview>* preview, uint64_t* id) {
  if (film.empty()) return State::None;
  std::lock_guard<std::mutex> lock(mutex_);
  Known* known = Get(film);
  const uint64_t now = Milliseconds();
  // Asked every frame while the pointer is there: the disk is looked at when it comes, not each time.
  if (known->looked == 0 || now - known->looked > 1000) Do([this, film] { Read(film); });
  known->looked = now;
  if (known->state == State::Ready) {
    *preview = known->preview;
    *id = known->id;
  }
  return known->state;
}

void ScenePreviews::Put(const std::string& film, ScenePreview preview) {
  if (film.empty() || preview.frames.empty()) return;
  auto kept = std::make_shared<const ScenePreview>(std::move(preview));
  std::lock_guard<std::mutex> lock(mutex_);
  Do([this, film, kept] { Write(film, kept); });
}

void ScenePreviews::Copy(const std::string& from, const std::string& to) {
  if (from.empty() || to.empty() || from == to) return;
  std::lock_guard<std::mutex> lock(mutex_);
  Do([this, from, to] {
    ScenePreview preview;
    if (!Load(std::filesystem::u8path(PreviewPathOf(from)), &preview)) return;
    Write(to, std::make_shared<const ScenePreview>(std::move(preview)));
  });
}

void ScenePreviews::Remove(const std::string& film) {
  if (film.empty()) return;
  std::lock_guard<std::mutex> lock(mutex_);
  Do([this, film] {
    std::error_code ignored;
    std::filesystem::remove(std::filesystem::u8path(PreviewPathOf(film)), ignored);
    std::lock_guard<std::mutex> again(mutex_);
    known_.remove_if([&film](const Known& known) { return known.film == film; });
  });
}

void ScenePreviews::Do(std::function<void()> work) {
  if (stopping_) return;
  work_.push_back(std::move(work));
  // No thread to be had: the work waits, and the next one asked for tries again.
  if (!thread_.joinable()) RunWork([this] { thread_ = std::thread([this] { Run(); }); });
  wake_.notify_one();
}

void ScenePreviews::Run() {
  std::unique_lock<std::mutex> lock(mutex_);
  for (;;) {
    wake_.wait(lock, [this] { return stopping_ || !work_.empty(); });
    if (work_.empty()) return;
    const std::function<void()> work = std::move(work_.front());
    work_.pop_front();
    lock.unlock();
    RunWork(work);   // without the memory for it there is no preview, and no more than that
    lock.lock();
  }
}

void ScenePreviews::Stop() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopping_ = true;
  }
  wake_.notify_one();
  if (thread_.joinable()) thread_.join();
}

void ScenePreviews::Read(const std::string& film) {
  const std::filesystem::path path = std::filesystem::u8path(PreviewPathOf(film));
  const int64_t written = WrittenAt(path);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const Known* known = Get(film);
    if (written && known->state == State::Ready && known->written == written) return;
  }
  ScenePreview preview;
  const bool ok = written && Load(path, &preview);
  auto kept = ok ? std::make_shared<const ScenePreview>(std::move(preview)) : nullptr;
  std::lock_guard<std::mutex> lock(mutex_);
  Known* known = Get(film);
  known->state = ok ? State::Ready : State::None;
  known->preview = std::move(kept);
  known->written = written;
  known->id = next_id_++;
}

void ScenePreviews::Write(const std::string& film, std::shared_ptr<const ScenePreview> preview) {
  const std::filesystem::path path = std::filesystem::u8path(PreviewPathOf(film));
  std::filesystem::path beside = path;
  beside += ".saving";
  std::error_code ignored;
  std::filesystem::create_directories(path.parent_path(), ignored);
  const std::string bytes = PreviewBytes(*preview);
  bool whole = false;
  {
    std::ofstream file(beside, std::ios::binary | std::ios::trunc);
    whole = file.write(bytes.data(), static_cast<std::streamsize>(bytes.size())) && file.flush();
  }
  // One that cannot be written is still shown until the game closes.
  if (whole) std::filesystem::rename(beside, path, ignored);
  else std::filesystem::remove(beside, ignored);
  const int64_t written = WrittenAt(path);
  std::lock_guard<std::mutex> lock(mutex_);
  Known* known = Get(film);
  known->state = State::Ready;
  known->preview = std::move(preview);
  known->written = written;
  known->id = next_id_++;
}

}  // namespace gta6d
