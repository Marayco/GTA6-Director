#include "core/over_rows.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace gta6d {
namespace {

bool InDll() {
  return reinterpret_cast<HMODULE>(&__ImageBase) != GetModuleHandleW(nullptr);
}

class RowPool {
 public:
  RowPool() = default;
  RowPool(const RowPool&) = delete;
  RowPool& operator=(const RowPool&) = delete;

  ~RowPool() {
    if (!InDll()) {
      Shutdown();
      return;
    }
    // Inside a DLL's static destructor (DllMain DLL_PROCESS_DETACH), the PEB loader lock is held: joining threads
    // would deadlock, and locking mu_ could block if ExitProcess terminated a worker while it held mu_. Clean
    // plugin unloads call ShutdownRowPool() before FreeLibraryAndExitThread so workers_ is already empty here;
    // on abrupt process exit, detaching avoids both loader-lock deadlock and std::terminate.
    for (std::thread& t : workers_) {
      if (t.joinable()) t.detach();
    }
    workers_.clear();
  }

  void Run(uint32_t rows, void* ctx, detail::RowFn fn) {
    std::unique_lock<std::mutex> dispatch(dispatch_mutex_, std::try_to_lock);
    if (!dispatch.owns_lock() || !EnsureStarted()) {
      fn(ctx, 0u, rows);
      return;
    }

    const unsigned active = static_cast<unsigned>(workers_.size());
    const unsigned total = active + 1u;
    const uint32_t each = (rows + total - 1u) / total;
    const uint32_t slice0_end = std::min(rows, each);

    {
      std::lock_guard<std::mutex> lk(mu_);
      fn_ = fn;
      ctx_ = ctx;
      rows_ = rows;
      total_threads_ = total;
      broke_ = nullptr;
      remaining_ = active;
      ++generation_;
    }
    work_cv_.notify_all();

    std::exception_ptr caller_broke;
    if (slice0_end > 0u) {
      try {
        fn(ctx, 0u, slice0_end);
      } catch (...) {
        caller_broke = std::current_exception();
      }
    }

    std::exception_ptr worker_broke;
    {
      std::unique_lock<std::mutex> lk(mu_);
      done_cv_.wait(lk, [this] { return remaining_ == 0u; });
      worker_broke = broke_;
      broke_ = nullptr;
      fn_ = nullptr;
      ctx_ = nullptr;
    }

    if (caller_broke) std::rethrow_exception(caller_broke);
    if (worker_broke) std::rethrow_exception(worker_broke);
  }

  void Shutdown() {
    std::lock_guard<std::mutex> dispatch(dispatch_mutex_);
    std::vector<std::thread> to_join;
    {
      std::lock_guard<std::mutex> lk(mu_);
      if (workers_.empty()) return;
      stop_ = true;
      to_join.swap(workers_);
    }
    work_cv_.notify_all();
    for (std::thread& t : to_join) {
      if (t.joinable()) t.join();
    }
    {
      std::lock_guard<std::mutex> lk(mu_);
      stop_ = false;
      generation_ = 0;
      remaining_ = 0;
      broke_ = nullptr;
      fn_ = nullptr;
      ctx_ = nullptr;
    }
  }

 private:
  // Caller holds dispatch_mutex_.
  bool EnsureStarted() {
    if (!workers_.empty()) return true;
    const unsigned total = std::clamp(std::thread::hardware_concurrency() / 2u, 1u, 6u);
    if (total <= 1u) return false;
    const unsigned want = total - 1u;
    workers_.reserve(want);
    for (unsigned id = 0; id < want; ++id) {
      try {
        workers_.emplace_back([this, id] { WorkerLoop(id); });
      } catch (const std::exception&) {
        break;
      }
    }
    return !workers_.empty();
  }

  void WorkerLoop(unsigned id) {
    uint64_t seen = 0;
    for (;;) {
      detail::RowFn cur_fn = nullptr;
      void* cur_ctx = nullptr;
      uint32_t cur_rows = 0;
      unsigned cur_total = 1;
      {
        std::unique_lock<std::mutex> lk(mu_);
        work_cv_.wait(lk, [this, seen] { return stop_ || generation_ != seen; });
        if (stop_) return;
        seen = generation_;
        cur_fn = fn_;
        cur_ctx = ctx_;
        cur_rows = rows_;
        cur_total = total_threads_;
      }

      const uint32_t each = (cur_rows + cur_total - 1u) / cur_total;
      const uint32_t first = (id + 1u) * each;
      const uint32_t last = std::min(cur_rows, first + each);
      if (first < last) {
        try {
          cur_fn(cur_ctx, first, last);
        } catch (...) {
          std::lock_guard<std::mutex> lk(mu_);
          if (!broke_) broke_ = std::current_exception();
        }
      }

      {
        std::lock_guard<std::mutex> lk(mu_);
        if (--remaining_ == 0u) done_cv_.notify_one();
      }
    }
  }

  std::mutex dispatch_mutex_;
  std::mutex mu_;
  std::condition_variable work_cv_;
  std::condition_variable done_cv_;
  std::vector<std::thread> workers_;
  detail::RowFn fn_ = nullptr;
  void* ctx_ = nullptr;
  uint32_t rows_ = 0;
  unsigned total_threads_ = 1;
  unsigned remaining_ = 0;
  uint64_t generation_ = 0;
  bool stop_ = false;
  std::exception_ptr broke_;
};

std::atomic<bool> g_pool_created{false};

RowPool& Pool() {
  static RowPool pool;
  g_pool_created.store(true, std::memory_order_release);
  return pool;
}

}  // namespace

namespace detail {

void RunOverRows(uint32_t rows, void* ctx, RowFn fn) {
  Pool().Run(rows, ctx, fn);
}

}  // namespace detail

void ShutdownRowPool() {
  if (!g_pool_created.load(std::memory_order_acquire)) return;
  Pool().Shutdown();
}

}  // namespace gta6d
