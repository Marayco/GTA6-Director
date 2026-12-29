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
  now.made_references = 45;
  const std::string before = "12.2 GB private, 9.0 GB of 11.5 GB on the graphics card, 5210 handles, 380 of 1850 references (at most 912, 45 made for the director)";
  CHECK(MemorySaid(now) == before);
  now.vehicles = 210;
  now.people = 96;
  now.things = 5120;
  CHECK(MemorySaid(now) == before + ", 210 vehicles, 96 people and 5120 things");
  return test::Finish("memory_text_tests");
}
