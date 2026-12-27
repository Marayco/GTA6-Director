#include "core/routine_start.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace gta6d {
namespace {

constexpr size_t kPatch = 5;         // what a hook on top writes: a jump at the start must be no shorter
constexpr size_t kMostFill = 14;     // after a jump, up to the end of the instruction it cut
constexpr size_t kLeastAfter = 16;   // of the routine's own bytes after it
constexpr size_t kMostJumps = 8;
constexpr uint8_t kThreadBlock[] = {0x65, 0x48, 0x8B, 0x04, 0x25, 0x58, 0x00, 0x00, 0x00};   // mov rax, gs:[58h]

template <typename T>
T ValueAt(const uint8_t* bytes) {
  T value{};
  std::memcpy(&value, bytes, sizeof value);
  return value;
}

// The first byte from `from` on that is not the routine's own, reads of the thread's block left out; kStartBytes for none.
size_t FirstOther(const std::vector<uint8_t>& now, const uint8_t (&own)[kStartBytes], size_t from) {
  size_t may_end = 0;   // up to here the bytes may be others
  for (size_t i = 0; i < kStartBytes; ++i) {
    if (kStartBytes - i >= sizeof kThreadBlock && std::memcmp(own + i, kThreadBlock, sizeof kThreadBlock) == 0) may_end = i + sizeof kThreadBlock;
    if (i >= from && i >= may_end && now[i] != own[i]) return i;
  }
  return kStartBytes;
}

}  // namespace

bool JumpAt(uintptr_t at, const uint8_t* bytes, size_t size, const ReadCode& read, StartJump* out) {
  if (size >= 5 && bytes[0] == 0xE9) {
    *out = {"E9", 5, at + 5 + static_cast<intptr_t>(ValueAt<int32_t>(bytes + 1))};
    return true;
  }
  if (size >= 2 && bytes[0] == 0xEB) {
    *out = {"EB", 2, at + 2 + static_cast<intptr_t>(ValueAt<int8_t>(bytes + 1))};
    return true;
  }
  const size_t wide = size >= 1 && bytes[0] == 0x48 ? 1 : 0;   // the same jump with a prefix that changes nothing
  if (size >= wide + 6 && bytes[wide] == 0xFF && bytes[wide + 1] == 0x25) {
    const size_t own = wide + 6;
    const intptr_t away = ValueAt<int32_t>(bytes + wide + 2);
    const uintptr_t slot = at + own + away;
    uintptr_t to = 0;
    if (!read(slot, &to, sizeof to)) return false;
    // The address is often kept right after the jump, and belongs to it then.
    const bool with_it = away >= 0 && away <= 8;
    *out = {"FF 25", with_it ? own + static_cast<size_t>(away) + sizeof to : own, to, with_it};
    return true;
  }
  if (size >= 13 && (bytes[0] == 0x48 || bytes[0] == 0x49) && bytes[1] >= 0xB8 && bytes[1] <= 0xBF) {
    const uint8_t reg = bytes[1] - 0xB8;
    const bool high = bytes[0] == 0x49;
    const uint8_t* jump = bytes + 10;
    if (high && jump[0] != 0x41) return false;
    if (high) ++jump;
    if (jump[0] != 0xFF || jump[1] != 0xE0 + reg) return false;
    *out = {"mov+jmp", static_cast<size_t>(jump + 2 - bytes), ValueAt<uintptr_t>(bytes + 2), true};
    return true;
  }
  return false;
}

StartLook LookAtStart(uintptr_t at, const uint8_t (&own)[kStartBytes], const ReadCode& read, const MayRun& runs) {
  StartLook look;
  look.now.resize(kStartBytes);
  if (!at || !read(at, look.now.data(), kStartBytes)) {
    look.now.clear();
    return look;
  }
  look.differs = FirstOther(look.now, own, 0);
  if (look.differs >= kOwnStartBytes) {
    look.is = StartIs::Own;
    return look;
  }
  look.is = StartIs::Changed;
  StartJump jump;
  if (!JumpAt(at, look.now.data(), look.now.size(), read, &jump)) return look;
  look.jumps.push_back(jump);
  bool lands = runs(jump.to) && jump.to != at;
  while (lands && look.jumps.size() < kMostJumps) {
    uint8_t next[16] = {};
    const uintptr_t from = look.jumps.back().to;
    if (!read(from, next, sizeof next) || !JumpAt(from, next, sizeof next, read, &jump)) break;
    look.jumps.push_back(jump);
    lands = runs(jump.to) && jump.to != at;
  }
  if (!lands) {
    look.against = "it leads nowhere";
    return look;
  }
  const size_t patched = look.jumps.front().bytes;
  if (patched < kPatch) {
    look.against = "the jump is too short to hook over";
    return look;
  }
  size_t after = patched;
  while (after < patched + kMostFill && after < kStartBytes && look.now[after] != own[after] && (look.now[after] == 0x90 || look.now[after] == 0xCC)) ++after;
  if (kStartBytes - after < kLeastAfter || FirstOther(look.now, own, after) != kStartBytes) {
    look.against = "what comes after the jump is not the routine";
    return look;
  }
  look.is = StartIs::Hooked;
  return look;
}

std::string SayStart(const StartLook& look, const std::function<std::string(uintptr_t)>& place) {
  if (look.is == StartIs::Unread) return "its memory cannot be read";
  std::string out;
  char text[8];
  for (size_t i = 0; i < std::min(kSaidStartBytes, look.now.size()); ++i) {
    std::snprintf(text, sizeof text, i ? " %02X" : "%02X", look.now[i]);
    out += text;
  }
  if (look.is == StartIs::Own) return out + ": its own";
  if (look.jumps.empty()) return out + ": not its own from byte " + std::to_string(look.differs) + " on, and no jump";
  for (size_t i = 0; i < look.jumps.size(); ++i) out += std::string(i ? ", then " : ": a jump (") + (i ? "(" : "") + look.jumps[i].form + ") to " + place(look.jumps[i].to);
  return out + (look.is == StartIs::Hooked ? "; the rest is its own" : std::string("; ") + look.against);
}

}  // namespace gta6d
