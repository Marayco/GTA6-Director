#pragma once

// A picture's rows worked on by a few threads: an export has the game drawing beside it, so half of the machine's and no
// more than six. Backed by a persistent worker pool so repeated frames do not pay thread creation and teardown.

#include <cstdint>

namespace gta6d {

namespace detail {
using RowFn = void (*)(void* ctx, uint32_t first, uint32_t last);
void RunOverRows(uint32_t rows, void* ctx, RowFn fn);
}  // namespace detail

// `job(first, last)`: rows `first` to `last` (not included). Back when all of them are done. An exception of one of them
// (no memory for its row) is thrown to the caller once the others have ended: left on its thread it would end the game.
template <typename Job>
void OverRows(uint32_t rows, Job job) {
  if (rows < 64) {
    job(0u, rows);
    return;
  }
  detail::RunOverRows(rows, &job, [](void* ctx, uint32_t first, uint32_t last) {
    (*static_cast<Job*>(ctx))(first, last);
  });
}

// Joins all persistent worker threads. Call before FreeLibraryAndExitThread on plugin unload; a later OverRows call
// safely recreates the pool.
void ShutdownRowPool();

}  // namespace gta6d
