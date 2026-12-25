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
  // The film is not in that file any more, or another one is: what is known of it is read again when it is asked for.
  void Forget(const std::string& film);

  // The scene's picture for a list, and its place on the sheet (core/scene_preview.h). As many are kept as the sheet has places,
  // those not asked for the longest going first.
  State Still(const std::string& film, int* place);
  // The sheet as it is now; `id` is another one each time a picture came to it.
  Bc1Frame StillSheet(uint64_t* id);

  // Does what the thread that draws must not wait for, after what waits already. False, and it is not done, when nothing more is
  // begun.
  bool Work(std::function<void()> work);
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
  struct SmallOne {
    std::string film;         // empty: the place is free
    State state = State::Reading;
    int64_t written = 0;
    uint64_t looked = 0;
  };

  Known* Get(const std::string& film);   // with mutex_ held; moved to the front
  bool Do(std::function<void()> work);   // with mutex_ held
  void Drop(const std::string& film);    // with mutex_ held
  void Run();
  void Read(const std::string& film);
  void Write(const std::string& film, std::shared_ptr<const ScenePreview> preview);
  void ReadStill(const std::string& film, int place);

  std::mutex mutex_;
  std::condition_variable wake_;
  std::list<Known> known_;               // the one asked for last first
  std::deque<std::function<void()>> work_;
  std::thread thread_;
  bool stopping_ = false;
  uint64_t next_id_ = 1;
  SmallOne small_[kStills];
  Bc1Frame sheet_;                       // none until there is a picture on it
  uint64_t sheet_id_ = 0;
};

}  // namespace gta6d
