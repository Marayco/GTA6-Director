#pragma once

// A picture's rows worked on by a few threads: an export has the game drawing beside it, so half of the machine's and no
// more than six.

#include <algorithm>
#include <cstdint>
#include <system_error>
#include <thread>
#include <vector>

namespace gta6d {

// `job(first, last)`: rows `first` to `last` (not included). Back when all of them are done.
template <typename Job>
void OverRows(uint32_t rows, Job job) {
  const unsigned threads = std::clamp(std::thread::hardware_concurrency() / 2u, 1u, 6u);
  if (threads <= 1 || rows < 64) {
    job(0u, rows);
    return;
  }
  std::vector<std::thread> pool;
  pool.reserve(threads);
  const uint32_t each = (rows + threads - 1) / threads;
  for (unsigned t = 0; t < threads; ++t) {
    const uint32_t first = t * each, last = std::min(rows, first + each);
    if (first >= last) break;
    try {
      pool.emplace_back([&job, first, last] { job(first, last); });
    } catch (const std::system_error&) {   // no thread to be had: the rest here
      job(first, rows);
      break;
    }
  }
  for (std::thread& t : pool) t.join();
}

}  // namespace gta6d
