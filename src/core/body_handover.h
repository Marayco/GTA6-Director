#pragma once

// Two ways to pass large things between the game's threads and the script thread without either waiting for the other.

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace gta6d {

// The latest of what one side writes and the other reads: three of it, one being written, one being read, one on the way.
// A writer that finds another one writing leaves it at that; what was not read before the next came is lost.
template <typename T>
class LatestOf {
 public:
  T& of(int index) { return three_[index]; }   // to prepare all three, before either side is there

  T* Begin() {
    if (writing_.test_and_set(std::memory_order_acquire)) return nullptr;
    return &three_[back_];
  }
  // After Begin gave one. `whole` false: what was written is no good, and the reader never sees it.
  void End(bool whole) {
    if (whole) back_ = static_cast<int>(middle_.exchange(static_cast<uint32_t>(back_) | kFresh, std::memory_order_acq_rel) & 3u);
    writing_.clear(std::memory_order_release);
  }
  // One thread only. Null when nothing new came; what it gives stays as it is until the next call.
  const T* Take() {
    if ((middle_.load(std::memory_order_relaxed) & kFresh) == 0) return nullptr;
    front_ = static_cast<int>(middle_.exchange(static_cast<uint32_t>(front_), std::memory_order_acq_rel) & 3u);
    return &three_[front_];
  }

 private:
  static constexpr uint32_t kFresh = 4;
  T three_[3];
  std::atomic_flag writing_ = ATOMIC_FLAG_INIT;
  int back_ = 0;                        // the writer's, under writing_
  std::atomic<uint32_t> middle_{1};
  int front_ = 2;                       // the reader's
};

// One thing that any number of threads look at while one other thread changes which it is. Looking never waits; the one
// that changes it gets the old ones back once nobody can be looking at them any more.
template <typename T>
class Shown {
 public:
  class Look {
   public:
    explicit Look(Shown* shown) : shown_(shown) {
      shown_->looking_.fetch_add(1, std::memory_order_seq_cst);
      thing_ = shown_->now_.load(std::memory_order_seq_cst);
    }
    ~Look() { shown_->looking_.fetch_sub(1, std::memory_order_seq_cst); }
    Look(const Look&) = delete;
    Look& operator=(const Look&) = delete;
    T* get() const { return thing_; }

   private:
    Shown* shown_;
    T* thing_;
  };

  ~Shown() { Show(nullptr); }

  // The one thread's, all below. Null: there is nothing to look at.
  void Show(std::unique_ptr<T> next) {
    now_.store(next.get(), std::memory_order_seq_cst);
    if (shown_) old_.push_back(std::move(shown_));
    shown_ = std::move(next);
  }
  T* shown() const { return shown_.get(); }
  // One that was shown before and that nobody looks at any more, to be filled again; null when there is none yet.
  std::unique_ptr<T> Spare() {
    // Who comes to look now sees what is shown: nobody looking at one moment means nobody ever again sees an old one.
    if (old_.empty() || looking_.load(std::memory_order_seq_cst) != 0) return nullptr;
    std::unique_ptr<T> spare = std::move(old_.back());
    old_.pop_back();
    return spare;
  }
  // Whether nobody looks at anything that is no longer shown; the old ones are gone then.
  bool Settle() {
    if (looking_.load(std::memory_order_seq_cst) != 0) return old_.empty();
    old_.clear();
    return true;
  }
  size_t old() const { return old_.size(); }

 private:
  std::atomic<T*> now_{nullptr};
  std::atomic<int> looking_{0};
  std::unique_ptr<T> shown_;
  std::vector<std::unique_ptr<T>> old_;
};

}  // namespace gta6d
