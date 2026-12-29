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
constexpr uint64_t kListsPeople = 0x8173B594DC070A03ull, kListsVehicles = 0x05DEF27D30079634ull, kSmokes = 0x98DF1D7AC33CD18Cull;
// A line, a weapon's object, whom the person aims at, what was thrown.
constexpr uint64_t kSingle[] = {kStartsALine, 0x650F4A03C4C6F56Cull, 0xF47CF152597E83EEull, 0x9EFA59526A876795ull};
// Who sits there, whose vehicle, the last one, a shot.
constexpr uint64_t kHeld[] = {0x8F49AC9944BF22DDull, 0xE5D157829F6B52FEull, 0xF4F4E615D069188Dull, 0xEAAB194FB3A80D82ull};

struct Store {
  uint8_t before[0x0C] = {};
  uint32_t room = 1850, used = 0;
} g_store;

int g_calls = 0, g_takes = 0;
// As the game's: with no place left it ends.
void Takes(natives::Context* context) {
  ++g_calls;
  if (g_store.used >= g_store.room) RaiseException(STATUS_BREAKPOINT, 0, 0, nullptr);
  g_store.used += static_cast<uint32_t>(g_takes);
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
  for (const uint64_t native : {kEndsALine, kNeedsNone, kListsPeople, kListsVehicles, kSmokes}) natives::Rebind(native, reinterpret_cast<uintptr_t>(&Takes));
  for (const uint64_t native : kSingle) natives::Rebind(native, reinterpret_cast<uintptr_t>(&Takes));
  for (const uint64_t native : kHeld) natives::Rebind(native, reinterpret_cast<uintptr_t>(&Takes));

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
  CHECK(Asked(kStartsALine, 1082) && Asked(kListsPeople, 1549) && natives::RoomToMake() && !natives::FewReferences() && g_lines.empty());

  // Fewer left: no more lists, which take one for each on them. Said once.
  CHECK(!Asked(kListsPeople, 1550) && !Asked(kListsVehicles, 1550) && !Asked(kSmokes, 1550) && natives::FewReferences());
  CHECK(g_lines.size() == 1 && Told("1550 of the game's 1850") && Told("(1 of 3)"));
  for (const uint64_t native : kSingle) CHECK(Asked(native, 1749));
  CHECK(natives::RoomToMake() && g_lines.size() == 1);

  // Nearly full: no more lines are begun, and nobody is made. One that was begun is asked for, and what needs none is called.
  for (const uint64_t native : kSingle) CHECK(!Asked(native, 1750));
  CHECK(!natives::RoomToMake() && g_lines.size() == 2 && Told("1750 of the game's 1850") && Told("(2 of 3)"));
  CHECK(Asked(kEndsALine, 1849) && Asked(kNeedsNone, 1849));
  // Who sits where is asked to the last.
  for (const uint64_t native : kHeld) CHECK(Asked(native, 1819));
  for (const uint64_t native : kHeld) CHECK(!Asked(native, 1820));
  CHECK(g_lines.size() == 3 && Told("(3 of 3)") && natives::Call(kHeld[0]).left_out && !natives::Call(0x2222).left_out);
  // None left at all: no call that would have faulted is made.
  CHECK(!Asked(kStartsALine, 1850) && !Asked(kHeld[0], 1850) && natives::Faults() == 0);

  // More came free: each step on its own, and only with fifty more than it shut at.
  CHECK(!Asked(kHeld[0], 1770) && Asked(kHeld[0], 1769) && g_lines.size() == 4 && Told("(2 of 3)"));
  CHECK(!Asked(kStartsALine, 1700) && Asked(kStartsALine, 1699) && !Asked(kListsPeople, 1500) && natives::FewReferences() && g_lines.size() == 5);
  CHECK(Asked(kListsPeople, 1499) && !natives::FewReferences() && g_lines.size() == 6 && Told("1499 of the game's 1850") && Told("were left out"));
  CHECK(Asked(kStartsALine, 1549) && g_lines.size() == 6);

  // How many were made for what the plugin asked: not those that came by themselves, nor those that were gone after the call.
  const uint32_t made = natives::ReferencesMade();
  g_takes = 3;
  CHECK(Asked(kListsPeople, 400) && natives::ReferencesMade() == made + 3 && Asked(kNeedsNone, 700) && natives::ReferencesMade() == made + 3);
  g_takes = -3;
  CHECK(Asked(kListsPeople, 400) && natives::ReferencesMade() == made + 3);

  // What was answered while few were left stands for the time in which nothing is asked.
  LastAnswers answers;
  const LastAnswers::Key driver{kHeld[0], 5, 6, -1}, beside{kHeld[0], 5, 6, 0};
  answers.Tell(driver, {7, 8}, false);
  CHECK(answers.Of(driver) == LastAnswers::Reference{});
  answers.Tell(driver, {7, 8}, true);
  answers.Tell(beside, {9, 9}, true);
  CHECK((answers.Of(driver) == LastAnswers::Reference{7, 8}) && (answers.Of(beside) == LastAnswers::Reference{9, 9}));
  answers.Tell(beside, {}, true);   // they got up
  CHECK((answers.Of(driver) == LastAnswers::Reference{7, 8}) && answers.Of(beside) == LastAnswers::Reference{});
  answers.Tell(beside, {}, false);   // there is room again
  CHECK(answers.Of(driver) == LastAnswers::Reference{});

  VirtualFree(image, 0, MEM_RELEASE);
  return test::Finish("reference_room_tests");
}
