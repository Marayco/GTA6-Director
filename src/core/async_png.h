#pragma once

// Bounded multi-threaded PNG sequence writer queue: overlaps WIC/PNG compression across worker
// threads while GPU export capture renders subsequent frames.

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/image_file.h"

namespace gta6d {

class AsyncPngQueue {
 public:
  explicit AsyncPngQueue(size_t workers = 4, size_t max_queued = 8)
      : max_queued_(std::max<size_t>(2, max_queued)) {
    const unsigned hw = std::thread::hardware_concurrency();
    const size_t count = std::clamp<size_t>(workers, 1, hw > 2 ? std::min<size_t>(4, hw / 2) : 2);
    workers_.reserve(count);
    for (size_t i = 0; i < count; ++i) {
      workers_.emplace_back([this] { WorkerLoop(); });
    }
  }

  ~AsyncPngQueue() { StopAndJoin(); }

  AsyncPngQueue(const AsyncPngQueue&) = delete;
  AsyncPngQueue& operator=(const AsyncPngQueue&) = delete;

  bool WriteRgb8(std::wstring path, const uint8_t* rgb, uint32_t width, uint32_t height, uint32_t stride,
                 std::string* error) {
    Job job;
    job.kind = Kind::Rgb8;
    job.path = std::move(path);
    job.width = width;
    job.height = height;
    const size_t row_bytes = static_cast<size_t>(width) * 3;
    job.bytes8 = AcquireBytes8(row_bytes * height);
    for (uint32_t y = 0; y < height; ++y) {
      std::copy_n(rgb + static_cast<size_t>(y) * stride * 3, row_bytes, job.bytes8.data() + static_cast<size_t>(y) * row_bytes);
    }
    return Enqueue(std::move(job), error);
  }

  bool WriteRgb16(std::wstring path, const uint16_t* rgb, uint32_t width, uint32_t height, uint32_t stride,
                  std::string* error) {
    Job job;
    job.kind = Kind::Rgb16;
    job.path = std::move(path);
    job.width = width;
    job.height = height;
    const size_t row_elems = static_cast<size_t>(width) * 3;
    job.words16 = AcquireWords16(row_elems * height);
    for (uint32_t y = 0; y < height; ++y) {
      std::copy_n(rgb + static_cast<size_t>(y) * stride * 3, row_elems, job.words16.data() + static_cast<size_t>(y) * row_elems);
    }
    return Enqueue(std::move(job), error);
  }

  bool WriteCut16(std::wstring path, std::vector<uint16_t> rgba, uint32_t width, uint32_t height, std::string* error) {
    Job job;
    job.kind = Kind::Cut16;
    job.path = std::move(path);
    job.width = width;
    job.height = height;
    job.words16 = std::move(rgba);
    return Enqueue(std::move(job), error);
  }

  bool WriteGrey16(std::wstring path, std::vector<uint16_t> grey, uint32_t width, uint32_t height, std::string* error) {
    Job job;
    job.kind = Kind::Grey16;
    job.path = std::move(path);
    job.width = width;
    job.height = height;
    job.words16 = std::move(grey);
    return Enqueue(std::move(job), error);
  }

  bool Drain(std::string* error) {
    std::unique_lock<std::mutex> lock(mutex_);
    done_cv_.wait(lock, [this] { return queue_.empty() && in_flight_ == 0; });
    if (failed_) {
      if (error) *error = first_error_;
      return false;
    }
    return true;
  }

 private:
  enum class Kind { Rgb8, Rgb16, Cut16, Grey16 };
  struct Job {
    Kind kind = Kind::Rgb8;
    std::wstring path;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> bytes8;
    std::vector<uint16_t> words16;
  };

  bool Enqueue(Job&& job, std::string* error) {
    std::unique_lock<std::mutex> lock(mutex_);
    space_cv_.wait(lock, [this] { return stopping_ || failed_ || queue_.size() < max_queued_; });
    if (failed_) {
      if (error) *error = first_error_;
      return false;
    }
    if (stopping_) {
      if (error) *error = "export cancelled";
      return false;
    }
    queue_.push_back(std::move(job));
    work_cv_.notify_one();
    return true;
  }

  void StopAndJoin() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stopping_ = true;
    }
    work_cv_.notify_all();
    space_cv_.notify_all();
    for (std::thread& t : workers_) {
      if (t.joinable()) t.join();
    }
    workers_.clear();
  }

  void WorkerLoop() {
    for (;;) {
      Job job;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        work_cv_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
        if (stopping_ && queue_.empty()) return;
        job = std::move(queue_.front());
        queue_.pop_front();
        ++in_flight_;
      }
      space_cv_.notify_one();

      std::string err;
      bool ok = true;
      switch (job.kind) {
        case Kind::Rgb8:
          ok = WritePngFile(job.path, job.bytes8.data(), job.width, job.height, job.width, &err);
          break;
        case Kind::Rgb16:
          ok = WritePng16File(job.path, job.words16.data(), job.width, job.height, job.width, &err);
          break;
        case Kind::Cut16:
          ok = WriteCutPng16File(job.path, job.words16.data(), job.width, job.height, job.width, &err);
          break;
        case Kind::Grey16:
          ok = WriteGrey16PngFile(job.path, job.words16.data(), job.width, job.height, job.width, &err);
          break;
      }

      {
        std::lock_guard<std::mutex> lock(mutex_);
        const size_t pool_cap = max_queued_ + workers_.size();
        if (!job.bytes8.empty() && free8_.size() < pool_cap) {
          free8_.push_back(std::move(job.bytes8));
        }
        if (!job.words16.empty() && free16_.size() < pool_cap) {
          free16_.push_back(std::move(job.words16));
        }
        if (!ok && !failed_) {
          failed_ = true;
          first_error_ = err.empty() ? "failed to write PNG frame" : std::move(err);
          queue_.clear();
          space_cv_.notify_all();
        }
        if (--in_flight_ == 0 && queue_.empty()) done_cv_.notify_all();
      }
    }
  }

  std::vector<uint8_t> AcquireBytes8(size_t size) {
    std::vector<uint8_t> buf;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!free8_.empty()) {
        buf = std::move(free8_.back());
        free8_.pop_back();
      }
    }
    buf.resize(size);
    return buf;
  }

  std::vector<uint16_t> AcquireWords16(size_t size) {
    std::vector<uint16_t> buf;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!free16_.empty()) {
        buf = std::move(free16_.back());
        free16_.pop_back();
      }
    }
    buf.resize(size);
    return buf;
  }

  size_t max_queued_ = 8;
  std::mutex mutex_;
  std::condition_variable work_cv_;
  std::condition_variable space_cv_;
  std::condition_variable done_cv_;
  std::deque<Job> queue_;
  std::vector<std::vector<uint8_t>> free8_;
  std::vector<std::vector<uint16_t>> free16_;
  size_t in_flight_ = 0;
  bool stopping_ = false;
  bool failed_ = false;
  std::string first_error_;
  std::vector<std::thread> workers_;
};

}  // namespace gta6d
