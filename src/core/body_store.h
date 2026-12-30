#pragma once

// Where the movement files of films are, and those the open film plays, in memory. A recording's file is written into the
// movement folder of the director at once, so an autosave, a film carried over a restart and a queued one find it there;
// a film that is saved gets its own beside it, in "<film> movement", so that the two can be moved together. A file never
// changes, so one that is there under its name is the right one, and where the disk allows it the two folders share it.
// Reading and writing happen on a thread of its own; only saving and closing wait for it.

#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/body_file.h"

namespace gta6d {

// The folder of a film's own movement files: "Night drive.gta6film" has "Night drive movement".
std::filesystem::path MovementBeside(const std::filesystem::path& film);

class BodyStore {
 public:
  enum class State { Unknown, Loading, There, Missing };

  explicit BodyStore(std::function<void(const std::string&)> say = {}) : say_(std::move(say)) {}   // a line for the log
  ~BodyStore() { Close(); }
  BodyStore(const BodyStore&) = delete;
  BodyStore& operator=(const BodyStore&) = delete;

  // Asked for on the store's thread, once, before anything is written or looked for there. `other` is a second movement
  // folder that is only read: where the files went when the game could not write to the first.
  void SetWorkFolder(std::function<std::filesystem::path()> folder, std::function<std::filesystem::path()> other = {});
  // How many bytes a file may have to be read into the memory, asked on the store's thread before each.
  void SetRoom(std::function<uint64_t()> room);
  // Bounded RAM cap for demand-paged v3 chunk LRU caches (defaults to kDefaultChunkCacheBytes = 24 MB).
  void SetChunkCacheLimit(size_t bytes);

  // A new recording: in memory from now on, and written into the movement folder meanwhile. Its name for the film.
  std::string Keep(std::shared_ptr<const BodyFile> file);
  // Those the open film uses, and where that film is (empty: nowhere yet): what is not in memory is looked for beside the
  // film and in the movement folder; what is no longer used leaves the memory, once it is on the disk.
  void Want(const std::vector<std::string>& ids, const std::string& film);
  std::shared_ptr<const BodyFile> Get(const std::string& id) const;
  State StateOf(const std::string& id, std::string* why = nullptr) const;
  bool Busy() const;          // something is still read or written
  uint64_t came() const { return came_; }   // how many it has read: what was worked out without one of them is out of date then
  void WaitUntilDone();

  // Puts the files a film uses beside it, and takes away those there that it no longer uses: a file that is nowhere else
  // goes to the movement folder instead of being lost. False when one could not be put there; the film can be saved
  // all the same, for the movement folder still has it.
  bool SaveBeside(const std::string& film, const std::vector<std::string>& ids, std::string* error);
  // The same on the store's thread, after all it was given before; `failed` is called there when it could not be done.
  void SaveBesideLater(const std::string& film, const std::vector<std::string>& ids, std::function<void(const std::string&)> failed);

  // Removes files of the movement folder that nobody has written to for `days`, that no saved film ever had and that no
  // film or carried film under `homes` names: recordings that were thrown away. A file a film was saved with, or opened
  // with, has an empty "<name>.saved" beside it there and stays, for that film may be in any folder.
  void Tidy(const std::vector<std::filesystem::path>& homes, int days);

  void Close();               // ends the thread, with what it was given done

 private:
  struct One {
    State state = State::Unknown;
    std::shared_ptr<const BodyFile> file;
    std::filesystem::path path;   // where it is on the disk; empty: nowhere yet
    std::string why;
    bool wanted = false;
  };
  void Do(std::function<void()> job);
  bool PutBeside(const std::string& film, const std::vector<std::string>& ids, std::string* error);
  void Run();
  void Load(const std::string& id, const std::filesystem::path& film);
  void Write(const std::string& id, std::shared_ptr<const BodyFile> file,
             std::shared_ptr<const EncodedBodyFile> encoded = nullptr);
  std::filesystem::path Work();
  void MarkSaved(const std::string& id);
  void Say(const std::string& line) const { if (say_) say_(line); }

  std::function<void(const std::string&)> say_;
  mutable std::mutex mutex_;
  std::condition_variable wake_;
  std::condition_variable done_;
  std::deque<std::function<void()>> jobs_;
  bool running_ = false;      // a job, or the wait for one that was just taken
  bool closing_ = false;
  std::thread thread_;
  std::map<std::string, One> files_;
  std::atomic<uint64_t> came_{0};
  std::function<std::filesystem::path()> work_from_;
  std::function<std::filesystem::path()> other_from_;
  std::function<uint64_t()> room_;
  size_t chunk_cache_bytes_ = kDefaultChunkCacheBytes;
  std::filesystem::path work_;
  bool work_known_ = false;
};

// Puts the same file at a second place: one file with two names where the disk can, else a copy. True when it is there.
bool ShareFile(const std::filesystem::path& from, const std::filesystem::path& to, std::string* error);

}  // namespace gta6d
