#pragma once

// A picture's rows worked on by a few threads: an export has the game drawing beside it, so half of the machine's and no
// more than six.

#include <algorithm>
#include <cstdint>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace gta6d {

// `job(first, last)`: rows `first` to `last` (not included). Back when all of them are done. An exception of one of them
// (no memory for its row) is thrown to the caller once the others have ended: left on its thread it would end the game.
template <typename Job>
void OverRows(uint32_t rows, Job job) {
  const unsigned threads = std::clamp(std::thread::hardware_concurrency() / 2u, 1u, 6u);
  if (threads <= 1 || rows < 64) {
    job(0u, rows);
    return;
  }
  std::vector<std::thread> pool;
  pool.reserve(threads);
  std::mutex mutex;
  std::exception_ptr broke;
  const auto part = [&](uint32_t first, uint32_t last) {
    try {
      job(first, last);
    } catch (const std::exception&) {
      std::lock_guard<std::mutex> lock(mutex);
      broke = std::current_exception();
    }
  };
  const uint32_t each = (rows + threads - 1) / threads;
  for (unsigned t = 0; t < threads; ++t) {
    const uint32_t first = t * each, last = std::min(rows, first + each);
    if (first >= last) break;
    try {
      pool.emplace_back([&part, first, last] { part(first, last); });
    } catch (const std::exception&) {   // no thread to be had: the rest here
      part(first, rows);
      break;
    }
  }
  for (std::thread& t : pool) t.join();
  if (broke) std::rethrow_exception(broke);
}

}  // namespace gta6d
