#include "core/script_array.h"

#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

// An array as the game makes one: `room` elements of `size` bytes, `count` of them in use.
std::vector<uint8_t> Array(uint32_t count, uint32_t room, uint32_t size) {
  std::vector<uint8_t> out(kScriptArrayHead + static_cast<size_t>(room) * size, 0xCD);
  const uint32_t said[3] = {count, room, size};
  std::memcpy(out.data() + 0x08, said, sizeof said);
  return out;
}

// The count is the count, not the size of an element: read so, never more than 16 people or cars were seen around somebody
// in a full street, and four parts on every car.
void TheCountIsNotTheSize() {
  for (const uint32_t count : {0u, 1u, 15u, 16u, 17u, 31u, 32u}) {
    CHECK(ScriptArrayCount(Array(count, 32, 16).data(), 16, 512) == static_cast<int>(count));
  }
  CHECK(ScriptArrayCount(Array(29, 40, 4).data(), 4, 1024) == 29);
}

// What is not such an array is not read as one.
void OnlyWhatItIs() {
  CHECK(ScriptArrayCount(Array(5, 32, 4).data(), 16, 512) == -1);
  CHECK(ScriptArrayCount(Array(5, 32, 16).data(), 4, 512) == -1);
  CHECK(ScriptArrayCount(Array(5, 32, 0).data(), 16, 512) == -1);
  std::vector<uint8_t> over = Array(4, 4, 16);
  const uint32_t more = 5;
  std::memcpy(over.data() + 0x08, &more, sizeof more);
  CHECK(ScriptArrayCount(over.data(), 16, 512) == -1);
  CHECK(ScriptArrayCount(Array(513, 600, 16).data(), 16, 512) == -1);
}

}  // namespace

int main() {
  TheCountIsNotTheSize();
  OnlyWhatItIs();
  return test::Finish("script_array_tests");
}
