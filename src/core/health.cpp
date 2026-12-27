#include "core/health.h"

#include <cstdio>
#include <cstring>

#include "core/protocol.h"

namespace gta6d::health {
namespace {

constexpr int kRelays = 8;

// One jump from `at`; 0 for other code.
uintptr_t OneJump(uintptr_t at, const Memory& memory) {
  uint8_t code[16] = {};
  size_t have = sizeof(code);
  while (have && !memory.read(at, code, have)) have = have == sizeof(code) ? 5 : 0;   // the end of a page
  if (have < 5) return 0;
  if (code[0] == 0xE9) {
    int32_t away = 0;
    std::memcpy(&away, code + 1, sizeof(away));
    return at + 5 + away;
  }
  if (code[0] == 0xEB) return at + 2 + static_cast<int8_t>(code[1]);
  if (have < sizeof(code)) return 0;
  const size_t wide = code[0] == 0x48 && code[1] == 0xFF ? 1 : 0;
  if (code[wide] == 0xFF && code[wide + 1] == 0x25) {   // jmp [rip + n]
    int32_t away = 0;
    std::memcpy(&away, code + wide + 2, sizeof(away));
    uint64_t to = 0;
    return memory.read(at + wide + 6 + away, &to, sizeof(to)) ? static_cast<uintptr_t>(to) : 0;
  }
  // mov r64, imm64; jmp r64
  if ((code[0] == 0x48 || code[0] == 0x49) && code[1] >= 0xB8 && code[1] <= 0xBF) {
    const uint8_t reg = code[1] - 0xB8;
    const bool high = code[0] == 0x49;
    const uint8_t* jump = code + 10;
    if (high ? jump[0] == 0x41 && jump[1] == 0xFF && jump[2] == 0xE0 + reg : jump[0] == 0xFF && jump[1] == 0xE0 + reg) {
      uint64_t to = 0;
      std::memcpy(&to, code + 2, sizeof(to));
      return static_cast<uintptr_t>(to);
    }
  }
  return 0;
}

const char* StateName(Is is) { return is == Is::Works ? "works" : is == Is::Off ? "off" : "not tried yet"; }

}  // namespace

uintptr_t LeadsTo(uintptr_t at, const Memory& memory) {
  uintptr_t to = 0;
  for (int i = 0; i < kRelays; ++i) {
    const uintptr_t next = OneJump(at, memory);
    if (!next) break;
    to = at = next;
  }
  return to;
}

Seen LookAt(const Routine& routine, uintptr_t base, bool off, const Memory& memory) {
  Seen seen;
  const uintptr_t at = base + routine.rva;
  const bool known = routine.starts && routine.count;
  if (known) {
    std::vector<uint8_t> there(routine.count);
    if (memory.read(at, there.data(), there.size()) &&
        std::memcmp(there.data(), routine.starts, routine.count) == 0) return seen;
  }
  const uintptr_t to = LeadsTo(at, memory);
  std::string module = to ? memory.module(to) : std::string();
  if (to && !memory.own.empty() && module == memory.own) return seen;
  if (!known && !off && (!to || module == memory.game)) return seen;
  seen.same = false;
  if (to) seen.leads_to = module.empty() ? "no module" : module;
  uint8_t bytes[kSaidBytes] = {};
  size_t have = sizeof(bytes);
  while (have && !memory.read(at, bytes, have)) --have;
  for (size_t i = 0; i < have; ++i) {
    char one[4];
    std::snprintf(one, sizeof(one), i ? " %02X" : "%02X", bytes[i]);
    seen.bytes += one;
  }
  return seen;
}

std::string PartJson(const Part& part, uintptr_t base, const Memory& memory) {
  std::string out = std::string("{\"part\":\"") + protocol::Escape(part.name) + "\",\"state\":\"" + StateName(part.is) + "\"";
  if (!part.why.empty()) out += ",\"why\":\"" + protocol::Escape(part.why) + "\"";
  std::string routines;
  for (const Routine& routine : part.routines) {
    if (!base) break;
    const Seen seen = LookAt(routine, base, part.is == Is::Off, memory);
    if (seen.same) continue;
    char at[32];
    std::snprintf(at, sizeof(at), "game+0x%X", routine.rva);
    routines += std::string(routines.empty() ? "" : ",") + "{\"name\":\"" + protocol::Escape(routine.name) +
                "\",\"at\":\"" + at + "\",\"bytes\":\"" + (seen.bytes.empty() ? "cannot be read" : seen.bytes) + "\"";
    if (!seen.leads_to.empty()) routines += ",\"leads_to\":\"" + protocol::Escape(seen.leads_to) + "\"";
    routines += "}";
  }
  if (!routines.empty()) out += ",\"routines\":[" + routines + "]";
  return out + "}";
}

}  // namespace gta6d::health
