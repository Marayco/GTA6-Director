// What the log says of the memory in use.

#include "check.h"
#include "core/memory_text.h"

using namespace gta6d;

int main() {
  constexpr uint64_t kGiga = 1024ull * 1024 * 1024;
  MemoryNow now;
  CHECK(MemorySaid(now) == "private not known, graphics card not known");
  now.private_bytes = 12 * kGiga + kGiga / 5;
  CHECK(MemorySaid(now) == "12.2 GB private, graphics card not known");
  now.graphics_bytes = 9 * kGiga;
  CHECK(MemorySaid(now) == "12.2 GB private, 9.0 GB on the graphics card");
  now.graphics_budget = 11 * kGiga + kGiga / 2;
  CHECK(MemorySaid(now) == "12.2 GB private, 9.0 GB of 11.5 GB on the graphics card");
  now.handles = 5210;
  CHECK(MemorySaid(now) == "12.2 GB private, 9.0 GB of 11.5 GB on the graphics card, 5210 handles");
  now.references = 380;
  now.most_references = 912;
  now.room_for_references = 1850;
  CHECK(MemorySaid(now) == "12.2 GB private, 9.0 GB of 11.5 GB on the graphics card, 5210 handles, 380 of 1850 references (at most 912)");
  return test::Finish("memory_text_tests");
}
