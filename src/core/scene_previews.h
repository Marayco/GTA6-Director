#pragma once

// The scenes' previews on disk (core/scene_preview.h), read when the pointer comes to a scene and written when a film
// is saved or its video is made. All of it by a thread of its own: whoever asks, on the thread that draws, gets what
// there is at that moment and asks again in the next frame.

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "core/scene_preview.h"

namespace gta6d {

class ScenePreviews {
 public:
  enum class State { Reading, None, Ready };

  ~ScenePreviews() { Stop(); }

  // The preview of the film in that file, by the film's path; `id` is its own as long as it is this one. One that was
  // written since it was read is read again.
  State Find(const std::string& film, std::shared_ptr<const ScenePreview>* preview, uint64_t* id);
  void Put(const std::string& film, ScenePreview preview);
  // The film was saved under another name: what was seen of it goes with it.
  void Copy(const std::string& from, const std::string& to);
  void Remove(const std::string& film);
  // What waits is still written; nothing more is begun.
  void Stop();

 private:
  struct Known {
    std::string film;
    State state = State::Reading;
    std::shared_ptr<const ScenePreview> preview;
    uint64_t id = 0;
    int64_t written = 0;      // the file's time as it was read
    uint64_t looked = 0;      // when it was last asked for, in ms
  };
  static constexpr size_t kKept = 12;   // some 2 MB each

  Known* Get(const std::string& film);   // with mutex_ held; moved to the front
  void Do(std::function<void()> work);   // with mutex_ held
  void Run();
  void Read(const std::string& film);
  void Write(const std::string& film, std::shared_ptr<const ScenePreview> preview);

  std::mutex mutex_;
  std::condition_variable wake_;
  std::list<Known> known_;               // the one asked for last first
  std::deque<std::function<void()>> work_;
  std::thread thread_;
  bool stopping_ = false;
  uint64_t next_id_ = 1;
};

}  // namespace gta6d
