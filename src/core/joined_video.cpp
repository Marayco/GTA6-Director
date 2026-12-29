#include "core/joined_video.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <mutex>
#include <thread>
#include <utility>

namespace gta6d {
namespace {

constexpr uint32_t kMostSamples = 48000;   // of one frame, at a frame a second
constexpr double kHalfPi = 1.57079632679489661923;

// A thread of its own that does one thing after another, while the caller waits for each.
class OneThread {
 public:
  OneThread() : thread_([this] { Run(); }) {}
  ~OneThread() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      ends_ = true;
    }
    wake_.notify_all();
    thread_.join();
  }
  void Do(const std::function<void()>& work) {
    std::exception_ptr broke;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      work_ = &work;
      wake_.notify_all();
      wake_.wait(lock, [this] { return work_ == nullptr; });
      broke = std::exchange(broke_, nullptr);
    }
    if (broke) std::rethrow_exception(broke);
  }

 private:
  void Run() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
      wake_.wait(lock, [this] { return ends_ || work_; });
      if (!work_) return;
      const std::function<void()>* work = work_;
      lock.unlock();
      std::exception_ptr broke;
      try {
        (*work)();
      } catch (...) {
        broke = std::current_exception();
      }
      lock.lock();
      broke_ = broke;
      work_ = nullptr;
      wake_.notify_all();
    }
  }

  std::mutex mutex_;
  std::condition_variable wake_;
  const std::function<void()>* work_ = nullptr;
  std::exception_ptr broke_;
  bool ends_ = false;
  std::thread thread_;   // last: it uses the others
};

class FileSink : public JoinSink {
 public:
  FileSink(std::string path, int quality, bool sound) : path_(std::move(path)), quality_(quality), sound_(sound) {}
  ~FileSink() override {
    thread_.Do([this] {
      try {
        std::string ignored;
        if (open_) writer_->Close(&ignored);
      } catch (...) {   // no memory to finish a file that is given up: nothing may leave a destructor
      }
      writer_.reset();
    });
  }
  bool Open(uint32_t width, uint32_t height, int fps, std::string* error) override {
    thread_.Do([&] {
      std::error_code code;
      const std::filesystem::path file = std::filesystem::u8path(path_);
      if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), code);
      VideoOptions options;
      options.bits_per_second = VideoBitrate(width, height, static_cast<uint32_t>(fps), quality_);
      options.hardware = true;
      options.audio = sound_;
      options.keyframe_every = static_cast<uint32_t>(fps);
      writer_ = std::make_unique<VideoWriter>();
      open_ = writer_->Open(file.wstring(), width, height, static_cast<uint32_t>(fps), options, error);
      hardware_ = open_ && writer_->hardware();
    });
    return open_;
  }
  bool Frame(const uint8_t* rgb, uint32_t stride, std::string* error) override {
    bool ok = false;
    thread_.Do([&] {
      ok = writer_ && writer_->Write(rgb, stride, error);
      hardware_ = ok && writer_->hardware();
    });
    return ok;
  }
  bool Sound(const int16_t* pcm, uint32_t samples, std::string* error) override {
    bool ok = false;
    thread_.Do([&] { ok = writer_ && writer_->WriteAudio(pcm, samples, error); });
    return ok;
  }
  bool Close(std::string* error) override {
    bool ok = false;
    thread_.Do([&] {
      ok = open_ && writer_->Close(error);
      open_ = false;
    });
    return ok;
  }
  bool hardware() const override { return hardware_; }

 private:
  std::string path_;
  int quality_ = 1;
  bool sound_ = false;
  bool open_ = false, hardware_ = false;   // written on the thread while the caller waits for it
  std::unique_ptr<VideoWriter> writer_;
  OneThread thread_;
};

}  // namespace

// The frames held back, each with its sound, in a file that goes with this object, or with the process.
class JoinedVideo::Held {
 public:
  explicit Held(std::string folder) : folder_(std::move(folder)) {}
  ~Held() {
    if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
  }

  // Room for `count` frames of this size: false when the disk has none.
  bool Room(size_t bytes, int count, std::string* error) {
    bytes_ = bytes;
    if (file_ != INVALID_HANDLE_VALUE || count <= 0) return true;
    namespace fs = std::filesystem;
    std::error_code code;
    const fs::path folder = folder_.empty() ? fs::temp_directory_path(code) : fs::u8path(folder_);
    fs::create_directories(folder, code);
    const uint64_t wanted = static_cast<uint64_t>(Each()) * static_cast<uint64_t>(count);
    ULARGE_INTEGER free{};
    if (GetDiskFreeSpaceExW(folder.c_str(), &free, nullptr, nullptr) && free.QuadPart < wanted + (256ull << 20)) {
      char text[128];
      std::snprintf(text, sizeof(text), "the crossfade needs %.1f GB on the disk for a while", wanted / 1e9);
      *error = text;
      return false;
    }
    const fs::path file = folder / (L"crossfade " + std::to_wstring(GetCurrentProcessId()) + L" " + std::to_wstring(GetTickCount64()) + L".tmp");
    file_ = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file_ == INVALID_HANDLE_VALUE) {
      *error = "the frames of the crossfade could not be kept in " + folder.u8string();
      return false;
    }
    return true;
  }
  bool Put(int slot, const uint8_t* rgb, uint32_t row, uint32_t rows, uint32_t stride, const int16_t* pcm, uint32_t samples,
           std::string* error) {
    if (!Seek(slot)) return Failed(error);
    if (row == stride) {
      if (!Bytes(true, const_cast<uint8_t*>(rgb), static_cast<size_t>(row) * rows * 3)) return Failed(error);
    } else {
      for (uint32_t y = 0; y < rows; ++y) {
        if (!Bytes(true, const_cast<uint8_t*>(rgb) + static_cast<size_t>(y) * stride * 3, static_cast<size_t>(row) * 3)) return Failed(error);
      }
    }
    samples = std::min(samples, kMostSamples);
    if (!Bytes(true, &samples, sizeof(samples))) return Failed(error);
    if (samples && !Bytes(true, const_cast<int16_t*>(pcm), samples * size_t{4})) return Failed(error);
    return true;
  }
  bool Get(int slot, std::vector<uint8_t>* rgb, std::vector<int16_t>* pcm, std::string* error) {
    rgb->resize(bytes_);
    uint32_t samples = 0;
    if (!Seek(slot) || !Bytes(false, rgb->data(), bytes_) || !Bytes(false, &samples, sizeof(samples)) || samples > kMostSamples) {
      return Failed(error);
    }
    pcm->resize(samples * size_t{2});
    return samples == 0 || Bytes(false, pcm->data(), samples * size_t{4}) || Failed(error);
  }

 private:
  size_t Each() const { return bytes_ + sizeof(uint32_t) + kMostSamples * size_t{4}; }   // slots lie apart by this much
  static bool Failed(std::string* error) {
    const DWORD code = GetLastError();
    *error = code == ERROR_DISK_FULL || code == ERROR_HANDLE_DISK_FULL ? "the disk is full"
                                                                       : "the frames of the crossfade could not be kept";
    return false;
  }
  bool Seek(int slot) {
    LARGE_INTEGER to;
    to.QuadPart = static_cast<LONGLONG>(Each()) * slot;
    return file_ != INVALID_HANDLE_VALUE && SetFilePointerEx(file_, to, nullptr, FILE_BEGIN);
  }
  bool Bytes(bool write, void* data, size_t count) {
    uint8_t* at = static_cast<uint8_t*>(data);
    while (count > 0) {
      const DWORD part = static_cast<DWORD>(std::min<size_t>(count, 16u << 20));
      DWORD done = 0;
      if (!(write ? WriteFile(file_, at, part, &done, nullptr) : ReadFile(file_, at, part, &done, nullptr)) || done == 0) return false;
      at += done;
      count -= done;
    }
    return true;
  }

  std::string folder_;
  size_t bytes_ = 0;
  HANDLE file_ = INVALID_HANDLE_VALUE;
};

double CrossfadeSeconds(double seconds) {
  if (!(seconds >= kLeastCrossfade)) return 0;
  return std::min(seconds, kMostCrossfade);
}

int CrossfadeFrames(double seconds, int fps, int frames) {
  const double wanted = CrossfadeSeconds(seconds) * std::max(0, fps);
  return std::clamp(static_cast<int>(std::lround(wanted)), 0, std::max(0, frames) / 2);
}

int64_t JoinedFrames(const std::vector<int>& frames, const std::vector<double>& seconds, int fps) {
  int64_t all = 0;
  for (size_t i = 0; i < frames.size(); ++i) {
    all += std::max(0, frames[i]);
    if (i == 0) continue;
    const double fade = i < seconds.size() ? seconds[i] : 0;
    all -= std::min(CrossfadeFrames(fade, fps, frames[i - 1]), std::max(0, frames[i]) / 2);
  }
  return all;
}

void MixPicture(const uint8_t* going, const uint8_t* coming, size_t bytes, int k, int count, uint8_t* into) {
  const uint32_t in = static_cast<uint32_t>(std::lround(65536.0 * (k + 1) / (std::max(1, count) + 1)));
  const uint32_t out = 65536u - in;
  for (size_t i = 0; i < bytes; ++i) into[i] = static_cast<uint8_t>((going[i] * out + coming[i] * in + 32768u) >> 16);
}

void MixSound(const int16_t* going, const int16_t* coming, uint32_t samples, int k, int count, int16_t* into) {
  for (uint32_t s = 0; s < samples; ++s) {
    const double at = (k + (s + 0.5) / samples) / std::max(1, count) * kHalfPi;
    const double in = std::sin(at), out = std::cos(at);
    for (int c = 0; c < 2; ++c) {
      const size_t i = size_t{2} * s + static_cast<size_t>(c);
      into[i] = static_cast<int16_t>(std::clamp(std::lround(going[i] * out + coming[i] * in), -32768L, 32767L));
    }
  }
}

std::unique_ptr<JoinSink> JoinIntoFile(const std::string& path, int quality, bool sound) {
  return std::make_unique<FileSink>(path, quality, sound);
}

JoinedVideo::JoinedVideo(std::unique_ptr<JoinSink> sink, bool sound, std::string keep)
    : sink_(std::move(sink)), held_(std::make_unique<Held>(std::move(keep))), sound_(sound) {}

JoinedVideo::~JoinedVideo() = default;

bool JoinedVideo::Out(const uint8_t* rgb, uint32_t stride, const int16_t* pcm, uint32_t samples, std::string* error) {
  if (!sink_->Frame(rgb, stride, error) || (sound_ && samples && !sink_->Sound(pcm, samples, error))) {
    broken_ = true;
    return false;
  }
  ++written_;
  return true;
}

bool JoinedVideo::FlushHeld(int from, int to, std::string* error) {
  for (int slot = from; slot < to; ++slot) {
    if (!held_->Get(slot, &other_, &other_sound_, error)) {
      broken_ = true;
      return false;
    }
    if (!Out(other_.data(), width_, other_sound_.data(), static_cast<uint32_t>(other_sound_.size() / 2), error)) return false;
  }
  return true;
}

bool JoinedVideo::Begin(const JoinScene& scene, std::string* error) {
  if (broken_ || finished_) {
    *error = "the video had to be given up before";
    return false;
  }
  if (scene.width == 0 || scene.height == 0 || scene.fps <= 0 || scene.frames <= 0) {
    *error = "the scene has no picture";
    return false;
  }
  if (begun_ && (scene.width != width_ || scene.height != height_ || scene.fps != fps_)) {
    char text[160];
    std::snprintf(text, sizeof(text), "it is %ux%u at %d frames a second, and the video is %ux%u at %d", scene.width, scene.height,
                  scene.fps, width_, height_, fps_);
    *error = text;
    return false;
  }
  if (begun_ && scene.number == scene_.number) {
    if (scene.frames != scene_.frames) {
      *error = "it has " + std::to_string(scene.frames) + " frames now and had " + std::to_string(scene_.frames);
      return false;
    }
    next_ = 0;
    return true;
  }
  if (scene.number != (begun_ ? scene_.number + 1 : 0) || (begun_ && !SceneWhole())) {
    *error = "the scene before it is not whole";
    return false;
  }
  const int hold = CrossfadeFrames(scene.fade_out, scene.fps, scene.frames);
  if (!held_->Room(static_cast<size_t>(scene.width) * scene.height * 3, hold, error)) return false;
  if (!begun_) {
    if (!sink_->Open(scene.width, scene.height, scene.fps, error)) {
      broken_ = true;
      return false;
    }
    width_ = scene.width;
    height_ = scene.height;
    fps_ = scene.fps;
    start_ = 0;
    silence_.assign((48000 / static_cast<size_t>(fps_) + 1) * 2, 0);
  }
  // Of the frames held back, those before the crossfade go out as they are.
  const int cross = std::min(waiting_, scene.frames / 2);
  if (!FlushHeld(0, waiting_ - cross, error)) return false;
  if (begun_) start_ += scene_.frames - cross;
  cross_ = cross;
  cross_from_ = waiting_ - cross;
  waiting_ = 0;
  hold_ = hold;
  scene_ = scene;
  taken_ = next_ = 0;
  begun_ = true;
  return true;
}

uint32_t JoinedVideo::SamplesAt(int index) const {
  if (!sound_ || !begun_) return 0;
  return static_cast<uint32_t>(SoundBefore(start_ + index + 1, fps_) - SoundBefore(start_ + index, fps_));
}

bool JoinedVideo::Write(const uint8_t* rgb, uint32_t stride, const int16_t* pcm, std::string* error) {
  if (!begun_ || broken_ || finished_ || next_ >= scene_.frames || stride < width_) {
    *error = broken_ ? "the video had to be given up before" : "the scene has more frames than it said";
    return false;
  }
  const int index = next_++;
  if (index < taken_) return true;   // the video has it from the time before
  const uint32_t samples = SamplesAt(index);
  if (!pcm) pcm = silence_.data();
  if (index < cross_) {
    if (!held_->Get(cross_from_ + index, &other_, &other_sound_, error)) {
      broken_ = true;
      return false;
    }
    const size_t row = static_cast<size_t>(width_) * 3;
    mix_.resize(row * height_);
    for (uint32_t y = 0; y < height_; ++y) {
      MixPicture(other_.data() + y * row, rgb + static_cast<size_t>(y) * stride * 3, row, index, cross_, mix_.data() + y * row);
    }
    other_sound_.resize(samples * size_t{2}, 0);
    mix_sound_.resize(samples * size_t{2});
    MixSound(other_sound_.data(), pcm, samples, index, cross_, mix_sound_.data());
    if (!Out(mix_.data(), width_, mix_sound_.data(), samples, error)) return false;
  } else if (index >= scene_.frames - hold_) {
    if (!held_->Put(waiting_, rgb, width_, height_, stride, pcm, samples, error)) {
      broken_ = true;
      return false;
    }
    ++waiting_;
  } else if (!Out(rgb, stride, pcm, samples, error)) {
    return false;
  }
  ++taken_;
  return true;
}

bool JoinedVideo::Finish(std::string* error) {
  if (!begun_ || broken_ || finished_ || !SceneWhole()) {
    *error = "the last scene is not whole";
    return false;
  }
  return FinishHere(error);
}

bool JoinedVideo::FinishHere(std::string* error) {
  if (!begun_ || broken_ || finished_ || written_ + waiting_ + cross_ == 0) {
    *error = "there is nothing of the video";
    return false;
  }
  // The scene before comes to its own end when none of the one it was to cross over to is there.
  if (taken_ == 0 && !FlushHeld(cross_from_, cross_from_ + cross_, error)) return false;
  if (!FlushHeld(0, waiting_, error)) return false;
  waiting_ = 0;
  finished_ = sink_->Close(error);
  if (!finished_) broken_ = true;
  return finished_;
}

}  // namespace gta6d
