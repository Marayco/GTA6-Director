// What the plugin leaves uncalled while the game's store of script references is nearly full (core/reference_room.h, plugin/natives.cpp):
// with none left the game ends itself. The image here is the test's own, with the game's code and its store where they are read.

#include "plugin/natives.cpp"

#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

#include "check.h"

namespace {

std::vector<std::string> g_lines;   // what the log was told of references
gta6d::game_image::Image g_image;

}  // namespace

// What natives.cpp asks of the rest of the plugin.
namespace gta6d {
namespace log {
void Line(const char* format, ...) {
  char text[256];
  va_list args;
  va_start(args, format);
  std::vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  if (std::string(text).find("references") != std::string::npos) g_lines.push_back(text);
}
}  // namespace log
namespace game_image {
const Image& Get() { return g_image; }
}  // namespace game_image
namespace game_lock {
LockSeen Look(Lock) { return {}; }
uint32_t GiveBack(const LockSeen&, Lock) { return 0; }
}  // namespace game_lock
namespace ui {
std::string HomeFolder() { return {}; }
}  // namespace ui
}  // namespace gta6d

using namespace gta6d;

namespace {

constexpr uint64_t kStartsALine = 0x5CE1AA79C886F927ull, kEndsALine = 0xAEF704E212175383ull, kNeedsNone = 0x1111;

struct Store {
  uint8_t before[0x0C] = {};
  uint32_t room = 1850, used = 0;
} g_store;

int g_calls = 0;
// As the game's: with no place left it ends.
void Takes(natives::Context* context) {
  ++g_calls;
  if (g_store.used >= g_store.room) RaiseException(STATUS_BREAKPOINT, 0, 0, nullptr);
  context->ret[0] = 7;
}

bool Asked(uint64_t native, uint32_t used) {
  g_store.used = used;
  const int before = g_calls;
  const natives::Result result = natives::Call(native);
  CHECK(result.ok == (g_calls != before) && result.cells[0] == (result.ok ? 7u : 0u));
  return result.ok;
}
bool Told(const char* part) { return !g_lines.empty() && g_lines.back().find(part) != std::string::npos; }

}  // namespace

int main() {
  static_assert(offsetof(Store, room) == 0x0C && offsetof(Store, used) == 0x10);
  for (const uint64_t native : {kStartsALine, kEndsALine, kNeedsNone}) natives::Rebind(native, reinterpret_cast<uintptr_t>(&Takes));

  // Where the game's code is not known all is asked for as ever.
  CHECK(Asked(kStartsALine, 1849) && g_lines.empty());

  auto* const image = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x9900000, MEM_RESERVE, PAGE_NOACCESS));
  CHECK(image && VirtualAlloc(image + 0xD3B000, 0x1000, MEM_COMMIT, PAGE_READWRITE) && VirtualAlloc(image + 0x98F8000, 0x1000, MEM_COMMIT, PAGE_READWRITE));
  g_image.base = reinterpret_cast<uintptr_t>(image);
  CHECK(Asked(kStartsALine, 1849) && g_lines.empty());   // another build's code
  std::memcpy(image + natives::kTakesAReference, natives::kTakesAReferenceSo, sizeof natives::kTakesAReferenceSo);
  CHECK(Asked(kStartsALine, 1849) && g_lines.empty());   // no store there yet
  const Store* const store = &g_store;
  std::memcpy(image + natives::kReferences, &store, sizeof store);

  // As full as it was seen on another PC, and with room.
  CHECK(Asked(kStartsALine, 1082) && Asked(kStartsALine, 1749) && g_lines.empty());

  // Nearly full: no more lines are begun, said once. One that was begun is asked for, and what needs none is called.
  CHECK(!Asked(kStartsALine, 1750) && g_lines.size() == 1 && Told("1750 of the game's 1850"));
  CHECK(!Asked(kStartsALine, 1849) && !Asked(kStartsALine, 1799));
  CHECK(Asked(kEndsALine, 1849) && Asked(kNeedsNone, 1849));
  // None left at all: the call that would have faulted is not made.
  CHECK(!Asked(kStartsALine, 1850) && natives::Faults() == 0 && Asked(kNeedsNone, 1849));
  CHECK(!Asked(kStartsALine, 1700) && !natives::RoomToMake() && g_lines.size() == 1);   // a few came free
  // More came free: begun again, said once with how many were left out.
  CHECK(Asked(kStartsALine, 1699) && g_lines.size() == 2 && Told("1699 of the game's 1850") && Told(" 5 were"));
  CHECK(Asked(kStartsALine, 1749) && natives::RoomToMake() && g_lines.size() == 2);
  CHECK(!Asked(kStartsALine, 1760) && g_lines.size() == 3 && Asked(kStartsALine, 400) && Told(" 1 were"));

  VirtualFree(image, 0, MEM_RELEASE);
  return test::Finish("reference_room_tests");
}
