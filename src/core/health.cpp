#include "core/health.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

#include "core/protocol.h"
#include "core/routine_start.h"

namespace gta6d::health {
namespace {

constexpr int kRelays = 8;

// One jump from `at`; 0 for other code.
uintptr_t OneJump(uintptr_t at, const Memory& memory) {
  uint8_t code[16] = {};
  size_t have = sizeof(code);
  while (have && !memory.read(at, code, have)) have = have == sizeof(code) ? 5 : 0;   // the end of a page
  StartJump jump;
  return have && JumpAt(at, code, have, memory.read, &jump) ? jump.to : 0;
}

// How a routine whose bytes are known begins now, as the part that uses it judges it.
StartIs StartOf(const Routine& routine, uintptr_t at, const Memory& memory) {
  if (routine.count == kStartBytes) {
    uint8_t own[kStartBytes];
    std::memcpy(own, routine.starts, sizeof own);
    const auto runs = [&](uintptr_t to) {
      uint8_t first = 0;
      return memory.read(to, &first, 1);
    };
    return LookAtStart(at, own, memory.read, runs).is;
  }
  std::vector<uint8_t> now(routine.count);
  if (!memory.read(at, now.data(), now.size())) return StartIs::Unread;
  if (std::memcmp(now.data(), routine.starts, routine.count) == 0) return StartIs::Own;
  if (routine.rest_from < 5 || routine.rest_from >= routine.count) return StartIs::Changed;
  const bool hooked = now[0] == 0xE9 &&
                      std::all_of(now.begin() + 5, now.begin() + static_cast<std::ptrdiff_t>(routine.rest_from), [](uint8_t b) { return b == 0x90; }) &&
                      std::memcmp(now.data() + routine.rest_from, routine.starts + routine.rest_from, routine.count - routine.rest_from) == 0;
  return hooked ? StartIs::Hooked : StartIs::Changed;
}

const char* StateName(Is is) { return is == Is::Works ? "works" : is == Is::Off ? "off" : "not tried yet"; }

}  // namespace

bool Verdict::Say(bool works, const std::string& why) {
  if (works && is() == Is::Works) return true;   // asked for in every tick
  std::lock_guard<std::mutex> lock(mutex_);
  why_ = works ? std::string() : why;
  is_.store(works ? Is::Works : Is::Off, std::memory_order_release);
  return works;
}

std::string Verdict::why() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return why_;
}

std::string OffBook::Say(const std::string& part, std::string reason) {
  reason.erase(std::remove(reason.begin(), reason.end(), '\r'), reason.end());
  std::replace(reason.begin(), reason.end(), '\n', ' ');
  std::lock_guard<std::mutex> lock(mutex_);
  std::string& why = why_[part];
  if (why == reason) return {};
  why = std::move(reason);
  return why.empty() ? "works again: " + part : "off: " + part + ": " + why;
}

std::string OffBook::Why(const std::string& part) const {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto at = why_.find(part);
  return at == why_.end() ? std::string() : at->second;
}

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
  const StartIs is = known ? StartOf(routine, at, memory) : StartIs::Changed;
  if (is == StartIs::Own) return seen;
  const uintptr_t to = LeadsTo(at, memory);
  std::string module = to ? memory.module(to) : std::string();
  if (to && !memory.own.empty() && module == memory.own) return seen;
  if (!known && !off && (!to || module == memory.game)) return seen;
  seen.same = false;
  seen.used = is == StartIs::Hooked;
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
    if (seen.used) routines += ",\"used\":true";
    routines += "}";
  }
  if (!routines.empty()) out += ",\"routines\":[" + routines + "]";
  return out + "}";
}

}  // namespace gta6d::health
