// Which thread the plugin calls the game's natives on (plugin/natives.h Call): one called off the game's script thread is said
// once in the log. The natives here are the test's own, bound as the tick binds the one it has its place in.

#include "plugin/natives.cpp"

#include <cstdarg>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "core/guarded_call.h"

namespace {

std::vector<std::string> g_lines;   // what the log was told
int g_given_back = 0;               // how often a lock was looked at after a fault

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
  g_lines.push_back(text);
}
}  // namespace log
namespace game_image {
const Image& Get() {
  static const Image none;
  return none;
}
}  // namespace game_image
namespace game_lock {
LockSeen Look(Lock) { return {}; }
uint32_t GiveBack(const LockSeen&, Lock) {
  ++g_given_back;
  return 0;
}
}  // namespace game_lock
namespace ui {
std::string HomeFolder() { return {}; }
}  // namespace ui
}  // namespace gta6d

using namespace gta6d;

namespace {

constexpr uint64_t kAdds = 0x1111, kFaults = 0x42BDE8F724C70DB8ull;

void Adds(natives::Context* context) { context->ret[0] = context->args[0] + 1; }
void Faults(natives::Context*) { RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr); }

uint64_t Asked(uint64_t with) {
  const natives::Result result = natives::Call(kAdds, natives::Args().U(with));
  return result.ok ? result.cells[0] : 0;
}

}  // namespace

int main() {
  natives::Rebind(kAdds, reinterpret_cast<uintptr_t>(&Adds));
  natives::Rebind(kFaults, reinterpret_cast<uintptr_t>(&Faults));

  // Inside a script's own call, where they belong, one that faults among them.
  {
    const natives::InScriptCall here;
    CHECK(Asked(4) == 5);
    CHECK(!natives::Call(kFaults).ok && natives::Faults() == 1 && natives::LastFaulted() == kFaults && g_given_back > 0);
    CHECK(!natives::Call(0x2222).ok);   // one the game does not have
  }
  CHECK(g_lines.size() == 1 && g_lines.front().find("faulted") != std::string::npos);
  g_lines.clear();

  // On another thread on purpose, with a script's call under way and without one.
  natives::Result pause;
  {
    const natives::InScriptCall here;
    std::thread([&] { pause = natives::CallFromOutside(kAdds, natives::Args().U(6)); }).join();
    CHECK(pause.ok && pause.cells[0] == 7);
  }
  CHECK(natives::CallFromOutside(kAdds, natives::Args().U(1)).ok);
  CHECK(g_lines.empty());

  // On another thread while a script's call is under way here, as the wreck's fires were put out by whoever switched the camera
  // off: called all the same, and said with its number. Once, however often and on whichever thread.
  {
    const natives::InScriptCall here;
    uint64_t other = 0, again = 0;
    std::thread([&] { other = Asked(9); }).join();
    CHECK(other == 10 && g_lines.size() == 1 && g_lines.front().find("0x0000000000001111") != std::string::npos);
    std::thread([&] { again = Asked(2); }).join();
    CHECK(again == 3 && Asked(3) == 4);
  }
  CHECK(Asked(5) == 6 && g_lines.size() == 1);

  // A tick that faults is over as well: what is called on its thread after that is in no script's call.
  natives::g_said_outside.store(false);
  CHECK(Guarded([] {
    const natives::InScriptCall here;
    RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
  }) != 0);
  CHECK(g_lines.size() == 1 && Asked(7) == 8 && g_lines.size() == 2);
  return test::Finish("natives_tests");
}
